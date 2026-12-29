#include "HdrLights.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "ClipRenderer.h"
#include "UpscaleCard.h"






namespace QuickCut
{
	/* Brightens what's close to white, but less when a large part of the surroundings is white too. So a lamp shines and a snowy field isn't blinding. */
	class HighlightConverter : public HdrConverter
	{
	private:
		static constexpr int cellSize = 16;
		static constexpr int curveSize = 4096;

		int width = 0;
		int height = 0;
		int columns = 0;
		int rows = 0;
		std::vector<float> cells;       // How much of every small square is bright, 0 to 1.
		std::array<float, 256> light;   // From the value of a color to its light, 1 = white.
		std::array<float, 256> glow;    // How much a pixel with this brightness is a light.
		std::array<float, curveSize + 2> curve; // The PQ curve times 1023, over the fourth root of the light.

		/* The brightness the eye sees, with a share of the strongest color: a red lamp is a light too. */
		static int GetBrightness(const BYTE* pixel)
		{
			int luma = (pixel[2] * 54 + pixel[1] * 183 + pixel[0] * 19) >> 8;
			int strongest = std::max(pixel[0], std::max(pixel[1], pixel[2]));
			return (luma * 3 + strongest) >> 2;
		}

		void MeasureCells(const std::vector<BYTE>& pixels)
		{
			ForEachRow(rows, [&](int from, int to)
			{
				for (int row = from; row < to; row++)
				{
					for (int column = 0; column < columns; column++)
					{
						float sum = 0.0f;
						int count = 0;
						for (int y = row * cellSize; y < std::min(height, (row + 1) * cellSize); y += 2)
						{
							for (int x = column * cellSize; x < std::min(width, (column + 1) * cellSize); x += 2)
							{
								sum += glow[(size_t)GetBrightness(&pixels[((size_t)y * width + x) * 4])];
								count++;
							}
						}
						cells[(size_t)row * columns + column] = count > 0 ? sum / count : 0.0f;
					}
				}
			});

			/* A wide and soft blur, three passes of a box are close to a bell curve. */
			int radius = std::max(1, std::max(columns, rows) / 16);
			std::vector<float> line;
			auto blur = [&](size_t start, size_t step, int count)
			{
				line.resize((size_t)count);
				for (int i = 0; i < count; i++)
					line[(size_t)i] = cells[start + step * i];
				float sum = 0.0f;
				for (int i = -radius; i <= radius; i++)
					sum += line[(size_t)std::max(0, std::min(count - 1, i))];
				for (int i = 0; i < count; i++)
				{
					cells[start + step * i] = std::max(0.0f, sum / (float)(radius * 2 + 1));
					sum += line[(size_t)std::min(count - 1, i + radius + 1)] - line[(size_t)std::max(0, i - radius)];
				}
			};
			for (int pass = 0; pass < 3; pass++)
			{
				for (int row = 0; row < rows; row++)
					blur((size_t)row * columns, 1, columns);
				for (int column = 0; column < columns; column++)
					blur((size_t)column, (size_t)columns, rows);
			}
		}


	public:
		HighlightConverter(int width, int height) : width(width), height(height), columns((width + cellSize - 1) / cellSize), rows((height + cellSize - 1) / cellSize), cells((size_t)columns * rows)
		{
			for (int i = 0; i < 256; i++)
			{
				float value = (float)i / 255.0f;
				light[(size_t)i] = std::pow(value, 2.2f);
				float part = std::max(0.0f, std::min(1.0f, (value - 0.62f) / 0.38f));
				part = part * part * (3.0f - 2.0f * part);
				glow[(size_t)i] = part * part;
			}
			for (int i = 0; i < (int)curve.size(); i++)
			{
				float root = (float)i / (float)curveSize;
				curve[(size_t)i] = ToPq(root * root * root * root * peakNits) * 1023.0f;
			}
		}

		bool Convert(const std::vector<BYTE>& pixels, std::vector<BYTE>& result) override
		{
			if (pixels.size() < (size_t)width * height * 4)
				return false;

			/* A pattern that hides the steps between two values. */
			static const BYTE pattern[8][8] =
			{
				{ 0, 32, 8, 40, 2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 }, { 12, 44, 4, 36, 14, 46, 6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
				{ 3, 35, 11, 43, 1, 33, 9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 }, { 15, 47, 7, 39, 13, 45, 5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 },
			};

			result.resize((size_t)width * height * 4);
			MeasureCells(pixels);
			const float extra = peakNits / whiteNits - 1.0f;
			const float whitePart = whiteNits / peakNits;
			ForEachRow(height, [&](int from, int to)
			{
				for (int y = from; y < to; y++)
				{
					float cellY = std::max(0.0f, std::min((float)rows - 1.0f, ((float)y + 0.5f) / cellSize - 0.5f));
					int top = (int)cellY;
					const float* upper = &cells[(size_t)top * columns];
					const float* lower = &cells[(size_t)std::min(rows - 1, top + 1) * columns];
					float down = cellY - (float)top;
					const BYTE* source = &pixels[(size_t)y * width * 4];
					UINT32* target = reinterpret_cast<UINT32*>(&result[(size_t)y * width * 4]);
					for (int x = 0; x < width; x++, source += 4)
					{
						float red = light[source[2]];
						float green = light[source[1]];
						float blue = light[source[0]];
						float strength = whitePart;
						float shine = glow[(size_t)GetBrightness(source)];
						if (shine > 0.0f)
						{
							float cellX = std::max(0.0f, std::min((float)columns - 1.0f, ((float)x + 0.5f) / cellSize - 0.5f));
							int left = (int)cellX;
							int right = std::min(columns - 1, left + 1);
							float across = cellX - (float)left;
							float above = upper[left] + (upper[right] - upper[left]) * across;
							float below = lower[left] + (lower[right] - lower[left]) * across;
							float around = std::min(1.0f, (above + (below - above) * down) * 2.0f);
							strength *= 1.0f + extra * shine * (1.0f - 0.85f * around);
						}

						/* The same colors in the wider space. */
						float wide[3] =
						{
							(0.6274f * red + 0.3293f * green + 0.0433f * blue) * strength,
							(0.0691f * red + 0.9195f * green + 0.0114f * blue) * strength,
							(0.0164f * red + 0.0880f * green + 0.8956f * blue) * strength,
						};
						float noise = ((float)pattern[y & 7][x & 7] + 0.5f) / 64.0f;
						UINT32 value = 3u << 30;
						for (int i = 0; i < 3; i++)
						{
							float place = std::sqrt(std::sqrt(std::max(0.0f, std::min(1.0f, wide[i])))) * (float)curveSize;
							int index = (int)place;
							float level = curve[(size_t)index] + (curve[(size_t)index + 1] - curve[(size_t)index]) * (place - (float)index);
							value |= (UINT32)std::max(0, std::min(1023, (int)(level + noise))) << (i * 10);
						}
						target[x] = value;
					}
				}
			});
			return true;
		}
	};
}




/* SMPTE ST 2084. */
float QuickCut::HdrConverter::ToPq(float nits)
{
	float power = std::pow(std::max(0.0f, std::min(1.0f, nits / 10000.0f)), 0.1593017578125f);
	return std::pow((0.8359375f + 18.8515625f * power) / (1.0f + 18.6875f * power), 78.84375f);
}

float QuickCut::HdrConverter::FromPq(float value)
{
	float power = std::pow(std::max(0.0f, std::min(1.0f, value)), 1.0f / 78.84375f);
	return 10000.0f * std::pow(std::max(0.0f, power - 0.8359375f) / (18.8515625f - 18.6875f * power), 1.0f / 0.1593017578125f);
}

std::unique_ptr<QuickCut::HdrConverter> QuickCut::HdrConverter::Create(HdrLights lights, int width, int height, std::wstring& reason)
{
	reason.clear();
	if (lights == HdrLights::Rtx)
		return UpscaleCard::OpenHdr(width, height, reason);

	return std::make_unique<HighlightConverter>(width, height);
}
