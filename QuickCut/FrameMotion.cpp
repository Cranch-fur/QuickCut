#include "FrameMotion.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "ClipRenderer.h"






void QuickCut::MotionFinder::Reset()
{
	hasLast = false;
}

/* The mean difference of a block. Parts of a pixel are read between the pixels. Stops when it's already worse than the limit. */
float QuickCut::MotionFinder::Compare(const Level& first, const Level& second, int x, int y, float moveX, float moveY, float limit)
{
	const int size = MotionField::blockSize;
	int wide = std::min(size, first.width - x);
	int high = std::min(size, first.height - y);
	float placeX = std::max(0.0f, std::min((float)(second.width - wide), x + moveX));
	float placeY = std::max(0.0f, std::min((float)(second.height - high), y + moveY));
	int left = (int)placeX;
	int top = (int)placeY;
	int partX = (int)((placeX - left) * 16.0f);
	int partY = (int)((placeY - top) * 16.0f);
	int stop = (int)(limit * wide * high);
	int sum = 0;
	for (int row = 0; row < high; row++)
	{
		const BYTE* a = &first.light[(size_t)(y + row) * first.width + x];
		const BYTE* b = &second.light[(size_t)(top + row) * second.width + left];
		if (partX == 0 && partY == 0)
		{
			for (int column = 0; column < wide; column++)
				sum += std::abs((int)a[column] - (int)b[column]);
		}
		else
		{
			const BYTE* c = &second.light[(size_t)std::min(second.height - 1, top + row + 1) * second.width + left];
			int right = left + wide < second.width ? 1 : 0;
			for (int column = 0; column < wide; column++)
			{
				int above = b[column] * (16 - partX) + b[column + (column + 1 < wide ? 1 : right)] * partX;
				int below = c[column] * (16 - partX) + c[column + (column + 1 < wide ? 1 : right)] * partX;
				sum += std::abs((int)a[column] - ((above * (16 - partY) + below * partY + 128) >> 8));
			}
		}
		if (sum > stop)
			return limit + 1.0f;
	}
	return (float)sum / (wide * high);
}

void QuickCut::MotionFinder::Find(const std::vector<BYTE>& pixels, int width, int height, MotionField& field)
{
	const int size = MotionField::blockSize;
	for (int i = 0; i < levelCount; i++)
		std::swap(current[i], last[i]);

	/* The brightness, and three copies of half the size of the one before. */
	current[0].width = width;
	current[0].height = height;
	current[0].light.resize((size_t)width * height);
	ForEachRow(height, [&](int from, int to)
	{
		for (int y = from; y < to; y++)
		{
			const BYTE* pixel = &pixels[(size_t)y * width * 4];
			BYTE* light = &current[0].light[(size_t)y * width];
			for (int x = 0; x < width; x++, pixel += 4)
				light[x] = (BYTE)((pixel[2] * 54 + pixel[1] * 183 + pixel[0] * 19) >> 8);
		}
	});
	for (int i = 1; i < levelCount; i++)
	{
		const Level& source = current[i - 1];
		Level& smaller = current[i];
		smaller.width = std::max(size, source.width / 2);
		smaller.height = std::max(size, source.height / 2);
		smaller.light.resize((size_t)smaller.width * smaller.height);
		for (int y = 0; y < smaller.height; y++)
		{
			const BYTE* above = &source.light[(size_t)std::min(source.height - 1, y * 2) * source.width];
			const BYTE* below = &source.light[(size_t)std::min(source.height - 1, y * 2 + 1) * source.width];
			for (int x = 0; x < smaller.width; x++)
			{
				int left = std::min(source.width - 1, x * 2);
				int right = std::min(source.width - 1, x * 2 + 1);
				smaller.light[(size_t)y * smaller.width + x] = (BYTE)((above[left] + above[right] + below[left] + below[right] + 2) >> 2);
			}
		}
	}

	field.columns = (width + size - 1) / size;
	field.rows = (height + size - 1) / size;
	size_t count = (size_t)field.columns * field.rows;
	field.x.assign(count, 0.0f);
	field.y.assign(count, 0.0f);
	field.uncertainty.assign(count, 0.0f);
	field.isCut = false;
	bool isFirst = hasLast == false || last[0].width != width || last[0].height != height;
	hasLast = true;
	if (isFirst)
	{
		field.isCut = true;
		field.uncertainty.assign(count, 1.0f);
		return;
	}


	/* From the smallest copy to the picture itself. Every level starts with what the level before has found around the block. */
	std::vector<float> oldX;
	std::vector<float> oldY;
	int oldColumns = 0;
	int oldRows = 0;
	for (int i = levelCount - 1; i >= 0; i--)
	{
		const Level& now = current[i];
		const Level& before = last[i];
		int columns = (now.width + size - 1) / size;
		int rows = (now.height + size - 1) / size;
		std::vector<float> foundX((size_t)columns * rows);
		std::vector<float> foundY((size_t)columns * rows);
		std::vector<float> errors((size_t)columns * rows);
		ForEachRow(rows, [&](int from, int to)
		{
			for (int row = from; row < to; row++)
			{
				for (int column = 0; column < columns; column++)
				{
					int x = column * size;
					int y = row * size;
					float bestX = 0.0f;
					float bestY = 0.0f;
					float best = Compare(now, before, x, y, 0.0f, 0.0f, 255.0f);
					best = std::max(0.0f, best - 0.6f); // What doesn't move is preferred, noise would let it tremble otherwise.
					auto test = [&](float moveX, float moveY)
					{
						float error = Compare(now, before, x, y, moveX, moveY, best);
						if (error < best)
							best = error, bestX = moveX, bestY = moveY;
					};

					if (i == levelCount - 1)
					{
						for (int stepY = -6; stepY <= 6; stepY++)
						{
							for (int stepX = -8; stepX <= 8; stepX++)
								test((float)stepX, (float)stepY);
						}
					}
					else
					{
						static const int around[5][2] = { { 0, 0 }, { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
						for (const int* place : around)
						{
							int oldColumn = std::max(0, std::min(oldColumns - 1, column / 2 + place[0]));
							int oldRow = std::max(0, std::min(oldRows - 1, row / 2 + place[1]));
							size_t index = (size_t)oldRow * oldColumns + oldColumn;
							test(oldX[index] * 2.0f, oldY[index] * 2.0f);
						}
						for (int round = 0; round < 2; round++)
						{
							float centerX = bestX;
							float centerY = bestY;
							for (int step = 0; step < 9; step++)
								test(centerX + step % 3 - 1, centerY + step / 3 - 1);
							if (centerX == bestX && centerY == bestY)
								break;
						}
					}
					if (i == 0)
					{
						for (float part : { 0.5f, 0.25f })
						{
							float centerX = bestX;
							float centerY = bestY;
							for (int step = 0; step < 9; step++)
								test(centerX + (step % 3 - 1) * part, centerY + (step / 3 - 1) * part);
						}
					}

					size_t index = (size_t)row * columns + column;
					foundX[index] = bestX;
					foundY[index] = bestY;
					errors[index] = best;
				}
			}
		});

		/* A single block that goes its own way is a mistake: the middle one of its neighbors replaces it. */
		oldX.resize(foundX.size());
		oldY.resize(foundY.size());
		for (int row = 0; row < rows; row++)
		{
			for (int column = 0; column < columns; column++)
			{
				float valuesX[9];
				float valuesY[9];
				int number = 0;
				for (int stepY = -1; stepY <= 1; stepY++)
				{
					for (int stepX = -1; stepX <= 1; stepX++)
					{
						size_t index = (size_t)std::max(0, std::min(rows - 1, row + stepY)) * columns + std::max(0, std::min(columns - 1, column + stepX));
						valuesX[number] = foundX[index];
						valuesY[number++] = foundY[index];
					}
				}
				std::nth_element(valuesX, valuesX + 4, valuesX + 9);
				std::nth_element(valuesY, valuesY + 4, valuesY + 9);
				size_t index = (size_t)row * columns + column;
				bool isAlone = std::fabs(foundX[index] - valuesX[4]) + std::fabs(foundY[index] - valuesY[4]) > 1.5f;
				oldX[index] = isAlone ? valuesX[4] : foundX[index];
				oldY[index] = isAlone ? valuesY[4] : foundY[index];
				if (i == 0 && isAlone)
					errors[index] = Compare(now, before, column * size, row * size, oldX[index], oldY[index], 255.0f);
			}
		}
		oldColumns = columns;
		oldRows = rows;
		if (i == 0)
		{
			field.x = oldX;
			field.y = oldY;
			double sum = 0.0;
			for (size_t index = 0; index < count; index++)
			{
				field.uncertainty[index] = std::max(0.0f, std::min(1.0f, (errors[index] - 5.0f) / 18.0f));
				sum += errors[index];
			}
			field.isCut = sum / count > 22.0;
		}
	}
}
