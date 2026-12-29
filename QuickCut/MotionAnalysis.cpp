#include "MotionAnalysis.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>






/* Like ClipRenderer this file is compiled with optimizations in Debug too. */
namespace QuickCut
{
	struct GrayFrames
	{
		int width = 0;
		int height = 0;
		double step = 1.0 / 15.0;
		std::vector<BYTE> pixels;

		int GetCount() const
		{
			return (int)(pixels.size() / ((size_t)width * height));
		}

		const BYTE* GetFrame(int index) const
		{
			return pixels.data() + (size_t)index * width * height;
		}
	};

	static bool StartGrayFrames(const MediaInfo& info, MediaPipeReader& reader, GrayFrames& frames)
	{
		if (info.width <= 0 || info.height <= 0)
			return false;

		frames.width = 240;
		frames.height = std::max(32, (int)std::lround(240.0 * info.height / info.width / 2.0) * 2);
		if (frames.height > 426)
		{
			frames.width = std::max(32, (int)std::lround(426.0 * info.width / info.height / 2.0) * 2);
			frames.height = 426;
		}

		/* Long videos are looked at less often, so their frames still fit into the memory. */
		double frameRate = std::min(15.0, 6000.0 / std::max(1.0, info.durationSeconds));
		frames.step = 1.0 / frameRate;
		wchar_t filter[128] = {};
		swprintf(filter, 128, L"fps=%.6f,scale=%d:%d:flags=area,format=gray", frameRate, frames.width, frames.height);
		return reader.StartFFmpeg(L" -i \"" + info.path + L"\" -an -sn -dn -vf \"" + filter + L"\" -f rawvideo pipe:1");
	}

	/* How different two blocks are. Stops as soon as it's clear that the block isn't the best one. */
	static int CompareBlocks(const BYTE* first, const BYTE* second, int stride, int size, int limit)
	{
		int sum = 0;
		for (int y = 0; y < size && sum < limit; y++)
		{
			for (int x = 0; x < size; x++)
				sum += std::abs(first[x] - second[x]);
			first += stride;
			second += stride;
		}

		return sum;
	}

	struct BlockMove
	{
		float x = 0.0f; // Of the block, from the middle of the picture.
		float y = 0.0f;
		float moveX = 0.0f;
		float moveY = 0.0f;
	};

	static float GetMedian(std::vector<float> values)
	{
		if (values.empty())
			return 0.0f;

		std::nth_element(values.begin(), values.begin() + (std::ptrdiff_t)(values.size() / 2), values.end());
		return values[values.size() / 2];
	}

	/* The place between two pixels where the difference is the smallest. */
	static float GetSubPixel(int before, int middle, int after)
	{
		int curve = before - 2 * middle + after;
		return curve <= 0 ? 0.0f : std::max(-0.5f, std::min(0.5f, 0.5f * (before - after) / curve));
	}

	/* Finds the blocks of a frame in the next one and the movement most of them agree on. Moving people and cars are left out that way. */
	static MotionSample FindMove(const BYTE* from, const BYTE* to, int width, int height)
	{
		const int blockSize = 16;
		const int reach = std::max(6, width / 14);
		std::vector<BlockMove> moves;
		for (int row = 0; row < 7; row++)
		{
			for (int column = 0; column < 10; column++)
			{
				int blockX = reach + 1 + (width - blockSize - reach * 2 - 2) * column / 9;
				int blockY = reach + 1 + (height - blockSize - reach * 2 - 2) * row / 6;
				if (blockY < reach + 1 || blockX < reach + 1)
					continue;

				const BYTE* block = from + (size_t)blockY * width + blockX;
				int low = 255;
				int high = 0;
				for (int y = 0; y < blockSize; y++)
				{
					for (int x = 0; x < blockSize; x++)
					{
						low = std::min(low, (int)block[y * width + x]);
						high = std::max(high, (int)block[y * width + x]);
					}
				}
				if (high - low < 24)
					continue; // Sky and walls look the same everywhere.

				int best = 1 << 30;
				int bestX = 0;
				int bestY = 0;
				auto check = [&](int x, int y)
				{
					int difference = CompareBlocks(block, to + (size_t)(blockY + y) * width + blockX + x, width, blockSize, best);
					if (difference >= best)
						return;

					best = difference;
					bestX = x;
					bestY = y;
				};
				check(0, 0);
				for (int y = -reach; y <= reach; y += 2)
				{
					for (int x = -reach; x <= reach; x += 2)
						check(x, y);
				}
				int roughX = bestX;
				int roughY = bestY;
				for (int y = std::max(-reach, roughY - 1); y <= std::min(reach, roughY + 1); y++)
				{
					for (int x = std::max(-reach, roughX - 1); x <= std::min(reach, roughX + 1); x++)
						check(x, y);
				}
				if (best > blockSize * blockSize * 22)
					continue;

				auto compare = [&](int x, int y) { return CompareBlocks(block, to + (size_t)(blockY + y) * width + blockX + x, width, blockSize, 1 << 30); };
				BlockMove move;
				move.x = blockX + blockSize * 0.5f - width * 0.5f;
				move.y = blockY + blockSize * 0.5f - height * 0.5f;
				move.moveX = bestX + GetSubPixel(compare(bestX - 1, bestY), best, compare(bestX + 1, bestY));
				move.moveY = bestY + GetSubPixel(compare(bestX, bestY - 1), best, compare(bestX, bestY + 1));
				moves.push_back(move);
			}
		}

		MotionSample result;
		if (moves.size() < 4)
			return result;

		std::vector<float> movesX;
		std::vector<float> movesY;
		for (const BlockMove& move : moves)
		{
			movesX.push_back(move.moveX);
			movesY.push_back(move.moveY);
		}
		float moveX = GetMedian(movesX);
		float moveY = GetMedian(movesY);
		float turn = 0.0f;
		for (int pass = 0; pass < 3; pass++)
		{
			float limit = pass == 0 ? 3.0f : 1.2f;
			float sumX = 0.0f;
			float sumY = 0.0f;
			float turned = 0.0f;
			float weight = 0.0f;
			int count = 0;
			for (const BlockMove& move : moves)
			{
				float restX = move.moveX - moveX + turn * move.y;
				float restY = move.moveY - moveY - turn * move.x;
				if (std::hypot(restX, restY) > limit)
					continue;

				sumX += restX;
				sumY += restY;
				turned += move.x * restY - move.y * restX;
				weight += move.x * move.x + move.y * move.y;
				count++;
			}
			if (count < 4)
				break;

			moveX += sumX / count;
			moveY += sumY / count;
			turn += turned / std::max(1.0f, weight);
		}

		result.x = moveX / width;
		result.y = moveY / height;
		result.rotation = turn * 180.0f / 3.14159265f;
		return result;
	}
}




bool QuickCut::FindCameraMotion(const MediaInfo& info, MotionTrack& motion, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress)
{
	MediaPipeReader reader;
	GrayFrames frames;
	if (StartGrayFrames(info, reader, frames) == false)
		return false;

	motion.step = frames.step;
	motion.samples.clear();
	size_t size = (size_t)frames.width * frames.height;
	std::vector<BYTE> previous(size);
	std::vector<BYTE> current(size);
	MotionSample place;
	while (isCanceled == false && reader.Read(current.data(), size))
	{
		if (motion.samples.empty() == false)
		{
			MotionSample move = FindMove(previous.data(), current.data(), frames.width, frames.height);
			place.x += move.x;
			place.y += move.y;
			place.rotation += move.rotation;
		}
		motion.samples.push_back(place);
		previous.swap(current);
		if (onProgress)
			onProgress((float)std::min(1.0, motion.samples.size() * frames.step / std::max(0.1, info.durationSeconds)));
	}

	return isCanceled == false && motion.samples.size() > 1;
}

bool QuickCut::FollowObject(const MediaInfo& info, double seconds, float x, float y, float size, MotionTrack& motion, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress)
{
	MediaPipeReader reader;
	GrayFrames frames;
	if (StartGrayFrames(info, reader, frames) == false)
		return false;

	size_t bytes = (size_t)frames.width * frames.height;
	std::vector<BYTE> read(bytes);
	while (isCanceled == false && reader.Read(read.data(), bytes))
	{
		frames.pixels.insert(frames.pixels.end(), read.begin(), read.end());
		if (onProgress)
			onProgress((float)std::min(1.0, frames.GetCount() * frames.step / std::max(0.1, info.durationSeconds)) * 0.6f);
	}

	int count = frames.GetCount();
	if (isCanceled || count < 1)
		return false;


	/* The object is compared at 20 x 20 points. Its average brightness is taken off, so shadows don't matter much. */
	const int gridCount = 20;
	float side = std::max(10.0f, size * frames.height);
	auto sample = [&frames, side](const BYTE* pixels, float centerX, float centerY, std::vector<float>& values)
	{
		float sum = 0.0f;
		for (int row = 0; row < gridCount; row++)
		{
			for (int column = 0; column < gridCount; column++)
			{
				float sampleX = std::max(0.0f, std::min(frames.width - 1.001f, centerX + ((column + 0.5f) / gridCount - 0.5f) * side));
				float sampleY = std::max(0.0f, std::min(frames.height - 1.001f, centerY + ((row + 0.5f) / gridCount - 0.5f) * side));
				int left = (int)sampleX;
				int top = (int)sampleY;
				float partX = sampleX - left;
				float partY = sampleY - top;
				const BYTE* corner = pixels + (size_t)top * frames.width + left;
				float value = (corner[0] * (1.0f - partX) + corner[1] * partX) * (1.0f - partY) + (corner[frames.width] * (1.0f - partX) + corner[frames.width + 1] * partX) * partY;
				values[(size_t)row * gridCount + column] = value;
				sum += value;
			}
		}
		for (float& value : values)
			value -= sum / values.size();
	};

	motion.step = frames.step;
	motion.samples.assign((size_t)count, { x, y, 0.0f });
	int start = std::max(0, std::min(count - 1, (int)std::lround(seconds / frames.step)));
	std::vector<float> original((size_t)gridCount * gridCount);
	std::vector<float> probe(original.size());
	sample(frames.GetFrame(start), x * frames.width, y * frames.height, original);
	int done = 0;

	for (int direction = -1; direction <= 1; direction += 2)
	{
		std::vector<float> wanted = original;
		float placeX = x * frames.width;
		float placeY = y * frames.height;
		float speedX = 0.0f;
		float speedY = 0.0f;
		for (int i = start + direction; i >= 0 && i < count && isCanceled == false; i += direction)
		{
			const BYTE* pixels = frames.GetFrame(i);
			auto getDifference = [&](float centerX, float centerY)
			{
				sample(pixels, centerX, centerY, probe);
				float sum = 0.0f;
				for (size_t j = 0; j < probe.size(); j++)
					sum += std::fabs(probe[j] - wanted[j]);
				return sum / probe.size();
			};

			float guessX = placeX + speedX;
			float guessY = placeY + speedY;
			float bestX = guessX;
			float bestY = guessY;
			float best = getDifference(guessX, guessY);
			float step = std::max(2.0f, side / 10.0f);
			for (int ring = -5; ring <= 5; ring++)
			{
				for (int column = -5; column <= 5; column++)
				{
					float testX = guessX + column * step;
					float testY = guessY + ring * step;
					if (testX < 0.0f || testY < 0.0f || testX > frames.width || testY > frames.height)
						continue;

					/* A little is added for the distance, so the closest of similar things wins. */
					float difference = getDifference(testX, testY) + std::hypot((float)column, (float)ring) * 0.15f;
					if (difference >= best)
						continue;
					best = difference;
					bestX = testX;
					bestY = testY;
				}
			}
			for (step *= 0.5f; step > 0.12f; step *= 0.5f)
			{
				float middleX = bestX;
				float middleY = bestY;
				for (int ring = -1; ring <= 1; ring++)
				{
					for (int column = -1; column <= 1; column++)
					{
						float difference = getDifference(middleX + column * step, middleY + ring * step);
						if (difference >= best)
							continue;
						best = difference;
						bestX = middleX + column * step;
						bestY = middleY + ring * step;
					}
				}
			}

			if (best < 34.0f)
			{
				speedX = speedX * 0.4f + (bestX - placeX) * 0.6f;
				speedY = speedY * 0.4f + (bestY - placeY) * 0.6f;
				placeX = std::max(0.0f, std::min((float)frames.width, bestX));
				placeY = std::max(0.0f, std::min((float)frames.height, bestY));

				/* The object may turn and change slowly, but never becomes something else completely. */
				sample(pixels, placeX, placeY, probe);
				for (size_t j = 0; j < wanted.size(); j++)
					wanted[j] = wanted[j] * 0.9f + probe[j] * 0.06f + original[j] * 0.04f;
			}
			else
			{
				/* It's hidden: wait for it where it was lost. */
				speedX = 0.0f;
				speedY = 0.0f;
			}

			motion.samples[(size_t)i] = { placeX / frames.width, placeY / frames.height, 0.0f };
			done++;
			if (onProgress)
				onProgress(0.6f + 0.4f * done / count);
		}
	}

	motion = *motion.Smooth(0.35);
	return isCanceled == false;
}
