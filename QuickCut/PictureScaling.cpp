#include "PictureScaling.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ClipRenderer.h"






/*
	ScalePictureFsr1 and SharpenPicture follow the steps EASU and RCAS of AMD FidelityFX Super Resolution 1.0:
	Copyright (c) 2021 Advanced Micro Devices, Inc., published under the MIT license.
	SharpenPictureCas follows CasFilter of AMD FidelityFX CAS, with the better diagonals and without its scaling:
	Copyright (c) 2017-2019 Advanced Micro Devices, Inc., published under the MIT license.
*/
namespace QuickCut
{
	static float GetWeight(ScalingKernel kernel, float distance)
	{
		distance = std::fabs(distance);
		switch (kernel)
		{
			case ScalingKernel::Bilinear: return std::max(0.0f, 1.0f - distance);

			case ScalingKernel::Bicubic:
				/* Catmull-Rom. */
				if (distance < 1.0f)
					return (1.5f * distance - 2.5f) * distance * distance + 1.0f;
				return distance < 2.0f ? ((-0.5f * distance + 2.5f) * distance - 4.0f) * distance + 2.0f : 0.0f;

			default:
			{
				if (distance < 0.0001f)
					return 1.0f;
				if (distance >= 3.0f)
					return 0.0f;
				float angle = 3.14159265f * distance;
				return 3.0f * std::sin(angle) * std::sin(angle / 3.0f) / (angle * angle);
			}
		}
	}

	/* For every pixel of the new row or column: the first one it's made of, and how much of each. */
	struct ScalingTable
	{
		int count = 0;
		std::vector<int> first;
		std::vector<short> weights;
	};

	static ScalingTable CreateTable(ScalingKernel kernel, int from, int to)
	{
		/* When it gets smaller, everything that falls into a pixel counts. */
		float reach = kernel == ScalingKernel::Bilinear ? 1.0f : kernel == ScalingKernel::Bicubic ? 2.0f : 3.0f;
		float scale = (float)from / to;
		float stretch = std::max(1.0f, scale);
		ScalingTable table;
		table.count = (int)std::ceil(reach * stretch) * 2;
		table.first.resize((size_t)to);
		table.weights.resize((size_t)to * table.count);
		std::vector<float> parts((size_t)table.count);
		for (int i = 0; i < to; i++)
		{
			float center = (i + 0.5f) * scale - 0.5f;
			int first = (int)std::floor(center) - table.count / 2 + 1;
			float sum = 0.0f;
			for (int k = 0; k < table.count; k++)
			{
				parts[(size_t)k] = GetWeight(kernel, (first + k - center) / stretch);
				sum += parts[(size_t)k];
			}
			table.first[(size_t)i] = first;
			int left = 4096;
			for (int k = 0; k < table.count; k++)
			{
				int part = (int)std::lround(parts[(size_t)k] / sum * 4096.0f);
				table.weights[(size_t)i * table.count + k] = (short)part;
				left -= part;
			}
			table.weights[(size_t)i * table.count + table.count / 2 - 1] += (short)left;
		}
		return table;
	}

	static BYTE ToByte(float value)
	{
		return (BYTE)std::max(0.0f, std::min(255.0f, value + 0.5f));
	}
}




void QuickCut::ScalePicture(ScalingKernel kernel, const std::vector<BYTE>& source, int sourceWidth, int sourceHeight, std::vector<BYTE>& target, int width, int height)
{
	target.resize((size_t)width * height * 4);
	if (kernel == ScalingKernel::Nearest)
	{
		const unsigned int* from = (const unsigned int*)source.data();
		unsigned int* to = (unsigned int*)target.data();
		ForEachRow(height, [=](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				const unsigned int* row = from + (size_t)((long long)(2 * y + 1) * sourceHeight / (2 * height)) * sourceWidth;
				for (int x = 0; x < width; x++)
					to[(size_t)y * width + x] = row[(long long)(2 * x + 1) * sourceWidth / (2 * width)];
			}
		});
		return;
	}

	/* First the rows, then the columns. The values between them keep a few more bits. */
	ScalingTable across = CreateTable(kernel, sourceWidth, width);
	ScalingTable down = CreateTable(kernel, sourceHeight, height);
	std::vector<short> between((size_t)width * sourceHeight * 4);
	ForEachRow(sourceHeight, [&](int first, int last)
	{
		for (int y = first; y < last; y++)
		{
			const BYTE* row = &source[(size_t)y * sourceWidth * 4];
			short* to = &between[(size_t)y * width * 4];
			for (int x = 0; x < width; x++, to += 4)
			{
				const short* weights = &across.weights[(size_t)x * across.count];
				int sums[4] = {};
				for (int k = 0; k < across.count; k++)
				{
					const BYTE* pixel = row + std::max(0, std::min(sourceWidth - 1, across.first[(size_t)x] + k)) * 4;
					for (int channel = 0; channel < 4; channel++)
						sums[channel] += pixel[channel] * weights[k];
				}
				for (int channel = 0; channel < 4; channel++)
					to[channel] = (short)((sums[channel] + 128) >> 8);
			}
		}
	});
	ForEachRow(height, [&](int first, int last)
	{
		std::vector<int> sums((size_t)width * 4);
		for (int y = first; y < last; y++)
		{
			std::fill(sums.begin(), sums.end(), 1 << 15);
			for (int k = 0; k < down.count; k++)
			{
				int weight = down.weights[(size_t)y * down.count + k];
				if (weight == 0)
					continue;
				const short* row = &between[(size_t)std::max(0, std::min(sourceHeight - 1, down.first[(size_t)y] + k)) * width * 4];
				int* sum = sums.data();
				for (int i = 0; i < width * 4; i++)
					sum[i] += row[i] * weight;
			}
			BYTE* to = &target[(size_t)y * width * 4];
			for (int i = 0; i < width * 4; i++)
				to[i] = (BYTE)std::max(0, std::min(255, sums[(size_t)i] >> 16));
		}
	});
}

void QuickCut::ScalePicture(ScalingKernel kernel, const std::vector<unsigned short>& source, int sourceWidth, int sourceHeight, std::vector<unsigned short>& target, int width, int height)
{
	target.resize((size_t)width * height * 4);
	if (kernel == ScalingKernel::Nearest)
	{
		ForEachRow(height, [&](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				const unsigned short* row = &source[(size_t)((long long)(2 * y + 1) * sourceHeight / (2 * height)) * sourceWidth * 4];
				for (int x = 0; x < width; x++)
					std::memcpy(&target[((size_t)y * width + x) * 4], row + (long long)(2 * x + 1) * sourceWidth / (2 * width) * 4, 8);
			}
		});
		return;
	}

	ScalingTable across = CreateTable(kernel, sourceWidth, width);
	ScalingTable down = CreateTable(kernel, sourceHeight, height);
	std::vector<float> between((size_t)width * sourceHeight * 4);
	ForEachRow(sourceHeight, [&](int first, int last)
	{
		for (int y = first; y < last; y++)
		{
			const unsigned short* row = &source[(size_t)y * sourceWidth * 4];
			float* to = &between[(size_t)y * width * 4];
			for (int x = 0; x < width; x++, to += 4)
			{
				const short* weights = &across.weights[(size_t)x * across.count];
				for (int k = 0; k < across.count; k++)
				{
					const unsigned short* pixel = row + std::max(0, std::min(sourceWidth - 1, across.first[(size_t)x] + k)) * 4;
					float weight = weights[k] / 4096.0f;
					for (int channel = 0; channel < 4; channel++)
						to[channel] += pixel[channel] * weight;
				}
			}
		}
	});
	ForEachRow(height, [&](int first, int last)
	{
		std::vector<float> sums((size_t)width * 4);
		for (int y = first; y < last; y++)
		{
			std::fill(sums.begin(), sums.end(), 0.5f);
			for (int k = 0; k < down.count; k++)
			{
				float weight = down.weights[(size_t)y * down.count + k] / 4096.0f;
				const float* row = &between[(size_t)std::max(0, std::min(sourceHeight - 1, down.first[(size_t)y] + k)) * width * 4];
				for (int i = 0; i < width * 4; i++)
					sums[(size_t)i] += row[i] * weight;
			}
			unsigned short* to = &target[(size_t)y * width * 4];
			for (int i = 0; i < width * 4; i++)
				to[i] = (unsigned short)std::max(0.0f, std::min(65535.0f, sums[(size_t)i]));
		}
	});
}

void QuickCut::ScalePictureFsr1(const std::vector<BYTE>& source, int sourceWidth, int sourceHeight, std::vector<BYTE>& target, int width, int height)
{
	struct Color
	{
		float parts[3];
		float light;
	};

	target.resize((size_t)width * height * 4);
	float scaleX = (float)sourceWidth / width;
	float scaleY = (float)sourceHeight / height;
	ForEachRow(height, [&](int firstRow, int lastRow)
	{
		for (int y = firstRow; y < lastRow; y++)
		{
			float placeY = (y + 0.5f) * scaleY - 0.5f;
			int top = (int)std::floor(placeY);
			float partY = placeY - top;
			for (int x = 0; x < width; x++)
			{
				float placeX = (x + 0.5f) * scaleX - 0.5f;
				int left = (int)std::floor(placeX);
				float partX = placeX - left;

				/*
					The pixels around, without the corners:
					  0 1
					2 3 4 5
					6 7 8 9
					  a b
				*/
				static const int places[12][2] = { { 0, -1 }, { 1, -1 }, { -1, 0 }, { 0, 0 }, { 1, 0 }, { 2, 0 }, { -1, 1 }, { 0, 1 }, { 1, 1 }, { 2, 1 }, { 0, 2 }, { 1, 2 } };
				Color colors[12];
				for (int i = 0; i < 12; i++)
				{
					const BYTE* pixel = &source[((size_t)std::max(0, std::min(sourceHeight - 1, top + places[i][1])) * sourceWidth + std::max(0, std::min(sourceWidth - 1, left + places[i][0]))) * 4];
					for (int channel = 0; channel < 3; channel++)
						colors[i].parts[channel] = pixel[channel] / 255.0f;
					colors[i].light = colors[i].parts[0] * 0.5f + colors[i].parts[2] * 0.5f + colors[i].parts[1];
				}

				/* The direction of the edge and how clear it is, from the four pixels in the middle. */
				float directionX = 0.0f;
				float directionY = 0.0f;
				float length = 0.0f;
				auto look = [&](float weight, int above, int before, int center, int behind, int below)
				{
					float right = colors[behind].light - colors[center].light;
					float leftSide = colors[center].light - colors[before].light;
					float change = colors[behind].light - colors[before].light;
					float part = std::max(std::fabs(right), std::fabs(leftSide));
					part = part > 0.0f ? std::min(1.0f, std::fabs(change) / part) : 0.0f;
					directionX += change * weight;
					length += part * part * weight;
					float down = colors[below].light - colors[center].light;
					float up = colors[center].light - colors[above].light;
					change = colors[below].light - colors[above].light;
					part = std::max(std::fabs(down), std::fabs(up));
					part = part > 0.0f ? std::min(1.0f, std::fabs(change) / part) : 0.0f;
					directionY += change * weight;
					length += part * part * weight;
				};
				look((1.0f - partX) * (1.0f - partY), 0, 2, 3, 4, 7);
				look(partX * (1.0f - partY), 1, 3, 4, 5, 8);
				look((1.0f - partX) * partY, 3, 6, 7, 8, 10);
				look(partX * partY, 4, 7, 8, 9, 11);

				float square = directionX * directionX + directionY * directionY;
				if (square < 1.0f / 32768.0f)
					directionX = 1.0f, directionY = 0.0f;
				else
				{
					float inverse = 1.0f / std::sqrt(square);
					directionX *= inverse;
					directionY *= inverse;
				}
				length *= 0.5f;
				length *= length;
				float stretch = 1.0f / std::max(std::fabs(directionX), std::fabs(directionY));
				float lengthX = 1.0f + (stretch - 1.0f) * length;
				float lengthY = 1.0f - 0.5f * length;
				float lobe = 0.5f + (0.21f - 0.5f) * length;
				float limit = 1.0f / lobe;

				/* A small window along the edge. */
				float sums[3] = {};
				float weightSum = 0.0f;
				for (int i = 0; i < 12; i++)
				{
					float offsetX = places[i][0] - partX;
					float offsetY = places[i][1] - partY;
					float along = (offsetX * directionX + offsetY * directionY) * lengthX;
					float beside = (offsetY * directionX - offsetX * directionY) * lengthY;
					float distance = std::min(limit, along * along + beside * beside);
					float base = 0.4f * distance - 1.0f;
					float window = lobe * distance - 1.0f;
					base = 1.5625f * base * base - 0.5625f;
					float weight = base * window * window;
					for (int channel = 0; channel < 3; channel++)
						sums[channel] += colors[i].parts[channel] * weight;
					weightSum += weight;
				}

				BYTE* to = &target[((size_t)y * width + x) * 4];
				for (int channel = 0; channel < 3; channel++)
				{
					float darkest = std::min(std::min(colors[3].parts[channel], colors[4].parts[channel]), std::min(colors[7].parts[channel], colors[8].parts[channel]));
					float brightest = std::max(std::max(colors[3].parts[channel], colors[4].parts[channel]), std::max(colors[7].parts[channel], colors[8].parts[channel]));
					to[channel] = ToByte(std::max(darkest, std::min(brightest, sums[channel] / weightSum)) * 255.0f);
				}
				to[3] = source[((size_t)std::max(0, std::min(sourceHeight - 1, (int)std::lround(placeY))) * sourceWidth + std::max(0, std::min(sourceWidth - 1, (int)std::lround(placeX)))) * 4 + 3];
			}
		}
	});
}

void QuickCut::SharpenPicture(std::vector<BYTE>& pixels, int width, int height, float sharpness)
{
	if (sharpness < 0.01f)
		return;

	std::vector<BYTE> source = pixels;
	float strength = std::pow(2.0f, -2.0f * (1.0f - std::min(1.0f, sharpness)));
	ForEachRow(height, [&](int first, int last)
	{
		for (int y = first; y < last; y++)
		{
			const BYTE* above = &source[(size_t)std::max(0, y - 1) * width * 4];
			const BYTE* row = &source[(size_t)y * width * 4];
			const BYTE* below = &source[(size_t)std::min(height - 1, y + 1) * width * 4];
			for (int x = 0; x < width; x++)
			{
				int before = std::max(0, x - 1) * 4;
				int here = x * 4;
				int behind = std::min(width - 1, x + 1) * 4;
				float lobe = -1.0f;
				float sums[3];
				for (int channel = 0; channel < 3; channel++)
				{
					float b = above[here + channel] / 255.0f;
					float d = row[before + channel] / 255.0f;
					float f = row[behind + channel] / 255.0f;
					float h = below[here + channel] / 255.0f;
					float darkest = std::min(std::min(b, d), std::min(f, h));
					float brightest = std::max(std::max(b, d), std::max(f, h));
					sums[channel] = b + d + f + h;
					float lowest = brightest > 0.0f ? darkest / (4.0f * brightest) : 0.0f;
					float highest = darkest < 1.0f ? (1.0f - brightest) / (4.0f * darkest - 4.0f) : 0.0f;
					lobe = std::max(lobe, std::max(-lowest, highest));
				}
				lobe = std::max(-0.1875f, std::min(lobe, 0.0f)) * strength;
				BYTE* to = &pixels[(size_t)y * width * 4 + here];
				for (int channel = 0; channel < 3; channel++)
					to[channel] = ToByte((lobe * sums[channel] + row[here + channel] / 255.0f) / (4.0f * lobe + 1.0f) * 255.0f);
			}
		}
	});
}

void QuickCut::SharpenPictureCas(std::vector<BYTE>& pixels, int width, int height, float sharpness)
{
	if (sharpness < 0.01f)
		return;

	/* The filter wants light, not the values of a screen. The square is close enough and every value finds its way back. */
	float light[256];
	for (int i = 0; i < 256; i++)
		light[i] = (i / 255.0f) * (i / 255.0f);

	/* The weakest step of CAS is already visible, so the first quarter of the way fades it in. */
	sharpness = std::min(1.0f, sharpness);
	float strength = std::min(1.0f, sharpness * 4.0f);
	float peak = -1.0f / (8.0f - 3.0f * sharpness);
	std::vector<BYTE> source = pixels;
	ForEachRow(height, [&](int first, int last)
	{
		for (int y = first; y < last; y++)
		{
			const BYTE* rows[3] = { &source[(size_t)std::max(0, y - 1) * width * 4], &source[(size_t)y * width * 4], &source[(size_t)std::min(height - 1, y + 1) * width * 4] };
			for (int x = 0; x < width; x++)
			{
				int columns[3] = { std::max(0, x - 1) * 4, x * 4, std::min(width - 1, x + 1) * 4 };

				/* Green stands for all three, that's where most of the brightness is. The cross counts twice, the corners once. */
				float a = light[rows[0][columns[0] + 1]], b = light[rows[0][columns[1] + 1]], c = light[rows[0][columns[2] + 1]];
				float d = light[rows[1][columns[0] + 1]], e = light[rows[1][columns[1] + 1]], f = light[rows[1][columns[2] + 1]];
				float g = light[rows[2][columns[0] + 1]], h = light[rows[2][columns[1] + 1]], i = light[rows[2][columns[2] + 1]];
				float darkest = std::min(std::min(std::min(d, e), std::min(f, b)), h);
				float brightest = std::max(std::max(std::max(d, e), std::max(f, b)), h);
				darkest += std::min(std::min(std::min(a, c), std::min(g, i)), darkest);
				brightest += std::max(std::max(std::max(a, c), std::max(g, i)), brightest);
				if (brightest <= 0.0f)
					continue;

				float room = std::max(0.0f, std::min(1.0f, std::min(darkest, 2.0f - brightest) / brightest));
				float weight = std::sqrt(room) * peak;
				float scale = 1.0f / (1.0f + 4.0f * weight);
				BYTE* to = &pixels[((size_t)y * width + x) * 4];
				for (int channel = 0; channel < 3; channel++)
				{
					int before = rows[1][columns[1] + channel];
					float around = light[rows[0][columns[1] + channel]] + light[rows[1][columns[0] + channel]] + light[rows[1][columns[2] + channel]] + light[rows[2][columns[1] + channel]];
					float value = std::sqrt(std::max(0.0f, std::min(1.0f, (around * weight + light[before]) * scale))) * 255.0f;
					to[channel] = ToByte(before + (value - before) * strength);
				}
			}
		}
	});
}
