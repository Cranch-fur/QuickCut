#include "LookPainter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ClipRenderer.h"






namespace QuickCut
{
	static BYTE ToByte(float value)
	{
		return (BYTE)std::max(0.0f, std::min(255.0f, value + 0.5f));
	}

	static int Clamp(int value, int limit)
	{
		return value < 0 ? 0 : value >= limit ? limit - 1 : value;
	}

	/* Calls the function with every pixel, on all cores. */
	template<typename Function>
	static void ForEachPixel(std::vector<BYTE>& pixels, int width, int height, const Function& change)
	{
		BYTE* data = pixels.data();
		ForEachRow(height, [&, data](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				BYTE* pixel = data + (size_t)y * width * 4;
				for (int x = 0; x < width; x++, pixel += 4)
					change(pixel, x, y);
			}
		});
	}

	/* The same, but the function reads from a copy of the picture. */
	template<typename Function>
	static void Rearrange(std::vector<BYTE>& pixels, int width, int height, const Function& getPlace)
	{
		std::vector<BYTE> source = pixels;
		const unsigned int* from = (const unsigned int*)source.data();
		ForEachPixel(pixels, width, height, [&](BYTE* pixel, int x, int y)
		{
			int sourceX = x;
			int sourceY = y;
			getPlace(sourceX, sourceY);
			*(unsigned int*)pixel = from[(size_t)Clamp(sourceY, height) * width + Clamp(sourceX, width)];
		});
	}

	static void ApplyMatrix(std::vector<BYTE>& pixels, int width, int height, const ColorMatrix& matrix)
	{
		/* Tables make it fast enough for every picture of a video. */
		std::vector<int> table(3 * 3 * 256);
		int offsets[3];
		for (int row = 0; row < 3; row++)
		{
			offsets[row] = (int)std::lround(matrix.values[row][3] * 255.0f * 1024.0f) + 512;
			for (int column = 0; column < 3; column++)
			{
				for (int value = 0; value < 256; value++)
					table[(size_t)(row * 3 + column) * 256 + value] = (int)std::lround(matrix.values[row][column] * value * 1024.0f);
			}
		}
		const int* t = table.data();
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int, int)
		{
			int red = pixel[2];
			int green = pixel[1];
			int blue = pixel[0];
			for (int row = 0; row < 3; row++)
			{
				const int* part = t + (size_t)row * 768;
				int value = (part[red] + part[256 + green] + part[512 + blue] + offsets[row]) >> 10;
				pixel[2 - row] = (BYTE)(value < 0 ? 0 : value > 255 ? 255 : value);
			}
		});
	}

	static void AddNoise(std::vector<BYTE>& pixels, int width, int height, float amount, double seconds)
	{
		unsigned int seed = (unsigned int)std::lround(seconds * 1000.0) * 7919u;
		int strength = (int)std::lround(amount);
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
		{
			unsigned int value = ((unsigned int)x * 374761393u) ^ ((unsigned int)y * 668265263u + seed);
			value = (value ^ (value >> 13)) * 1274126177u;
			value ^= value >> 16;
			for (int channel = 0; channel < 3; channel++)
			{
				int noise = (((int)((value >> (channel * 8)) & 0xFF) - 128) * strength) >> 8;
				pixel[channel] = (BYTE)std::max(0, std::min(255, pixel[channel] + noise));
			}
		});
	}

	static void AddVignette(std::vector<BYTE>& pixels, int width, int height, float angle)
	{
		float middleX = width / 2.0f;
		float middleY = height / 2.0f;
		float diagonal = std::sqrt(middleX * middleX + middleY * middleY);
		std::vector<int> shades(1025);
		for (int i = 0; i <= 1024; i++)
			shades[(size_t)i] = (int)(std::pow(std::cos(angle * i / 1024.0f), 4.0f) * 256.0f);
		const int* shade = shades.data();
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
		{
			float distance = std::sqrt((x - middleX) * (x - middleX) + (y - middleY) * (y - middleY)) / diagonal;
			int factor = shade[std::min(1024, (int)(distance * 1024.0f))];
			for (int channel = 0; channel < 3; channel++)
				pixel[channel] = (BYTE)(pixel[channel] * factor >> 8);
		});
	}

	static void ShiftColors(std::vector<BYTE>& pixels, int width, int height, int shift)
	{
		std::vector<BYTE> source = pixels;
		const BYTE* from = source.data();
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
		{
			const BYTE* row = from + (size_t)y * width * 4;
			pixel[2] = row[std::min(width - 1, x + shift) * 4 + 2];
			pixel[0] = row[std::max(0, x - shift) * 4];
		});
	}

	static void DrawLines(std::vector<BYTE>& pixels, int width, int height, int distance, int thickness, float amount)
	{
		int factor = (int)((1.0f - amount) * 256.0f);
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int, int y)
		{
			if (y % distance >= thickness)
				return;
			for (int channel = 0; channel < 3; channel++)
				pixel[channel] = (BYTE)(pixel[channel] * factor >> 8);
		});
	}

	static std::vector<BYTE> GetBlurred(const std::vector<BYTE>& pixels, int width, int height, float sigma)
	{
		std::vector<BYTE> blurred = pixels;
		BlurChannels(blurred, width, height, 4, std::max(1, (int)std::lround(sigma * 1.22f)));
		return blurred;
	}

	/* Replaces every block with its average color, as FFmpeg's pixelize does. */
	static void PixelizeAverage(std::vector<BYTE>& pixels, int width, int height, int block)
	{
		std::vector<BYTE> source = pixels;
		for (int top = 0; top < height; top += block)
		{
			for (int left = 0; left < width; left += block)
			{
				int right = std::min(width, left + block);
				int bottom = std::min(height, top + block);
				int count = (right - left) * (bottom - top);
				int sums[3] = {};
				for (int y = top; y < bottom; y++)
				{
					for (int x = left; x < right; x++)
					{
						const BYTE* pixel = &source[((size_t)y * width + x) * 4];
						for (int channel = 0; channel < 3; channel++)
							sums[channel] += pixel[channel];
					}
				}
				BYTE values[4] = { (BYTE)((sums[0] + count / 2) / count), (BYTE)((sums[1] + count / 2) / count), (BYTE)((sums[2] + count / 2) / count), 255 };
				for (int y = top; y < bottom; y++)
				{
					for (int x = left; x < right; x++)
						std::copy_n(values, 4, &pixels[((size_t)y * width + x) * 4]);
				}
			}
		}
	}

	/* The other direction of ShiftColors: the red moves right and the blue moves left. */
	static void ShiftColorsOpposite(std::vector<BYTE>& pixels, int width, int height, int shift)
	{
		std::vector<BYTE> source = pixels;
		const BYTE* from = source.data();
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
		{
			const BYTE* row = from + (size_t)y * width * 4;
			pixel[2] = row[std::max(0, x - shift) * 4 + 2];
			pixel[0] = row[std::min(width - 1, x + shift) * 4];
		});
	}

	/* Turns the hue around the luma, the same way FFmpeg's hue filter does. */
	static void RotateHue(std::vector<BYTE>& pixels, int width, int height, float angle)
	{
		float cosine = std::cos(angle);
		float sine = std::sin(angle);
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int, int)
		{
			float red = pixel[2];
			float green = pixel[1];
			float blue = pixel[0];
			float luma = 0.299f * red + 0.587f * green + 0.114f * blue;
			float u = 0.564f * (blue - luma);
			float v = 0.713f * (red - luma);
			float nextU = u * cosine - v * sine;
			float nextV = u * sine + v * cosine;
			pixel[2] = ToByte(luma + 1.402f * nextV);
			pixel[1] = ToByte(luma - 0.344136f * nextU - 0.714136f * nextV);
			pixel[0] = ToByte(luma + 1.772f * nextU);
		});
	}

	/* Darkens the picture where it has edges, like edgedetect, negate and multiply in the filter. */
	static void MultiplyEdges(std::vector<BYTE>& pixels, int width, int height, float strength, float unit, float base, float drop)
	{
		std::vector<BYTE> source = GetBlurred(pixels, width, height, 1.0f + unit);
		const BYTE* from = source.data();
		float limit = (base - drop * strength) * std::max(1.0f, std::min(5.0f, 0.6f / unit));
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
		{
			const BYTE* before = from + ((size_t)std::max(0, y - 1) * width + std::max(0, x - 1)) * 4;
			const BYTE* behind = from + ((size_t)std::min(height - 1, y + 1) * width + std::min(width - 1, x + 1)) * 4;
			int edge = std::abs(behind[0] - before[0]) + std::abs(behind[1] - before[1]) + std::abs(behind[2] - before[2]);
			float light = std::max(0.0f, std::min(1.0f, 2.0f - edge / limit));
			for (int channel = 0; channel < 3; channel++)
				pixel[channel] = ToByte(pixel[channel] * light);
		});
	}

	/* A screen blend of the picture and its glowing edges. */
	static void EdgeGlowPixels(std::vector<BYTE>& pixels, int width, int height, float strength, float unit, float opacity, float sigma)
	{
		std::vector<BYTE> source = GetBlurred(pixels, width, height, 1.0f + unit);
		std::vector<BYTE> edges(pixels.size(), 0);
		float limit = (90.0f - 50.0f * strength) * std::max(1.0f, std::min(5.0f, 0.6f / unit));
		const BYTE* from = source.data();
		ForEachPixel(edges, width, height, [=, &edges](BYTE* pixel, int x, int y)
		{
			(void)edges;
			const BYTE* before = from + ((size_t)std::max(0, y - 1) * width + std::max(0, x - 1)) * 4;
			const BYTE* behind = from + ((size_t)std::min(height - 1, y + 1) * width + std::min(width - 1, x + 1)) * 4;
			int edge = std::abs(behind[0] - before[0]) + std::abs(behind[1] - before[1]) + std::abs(behind[2] - before[2]);
			float light = std::max(0.0f, std::min(1.0f, edge / limit - 1.0f));
			pixel[0] = pixel[1] = pixel[2] = ToByte(light * 255.0f);
			pixel[3] = 255;
		});
		std::vector<BYTE> glow = GetBlurred(edges, width, height, sigma);
		const BYTE* other = glow.data();
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
		{
			const BYTE* sample = other + ((size_t)y * width + x) * 4;
			for (int channel = 0; channel < 3; channel++)
			{
				float a = pixel[channel];
				float b = sample[channel];
				float screen = 255.0f - (255.0f - a) * (255.0f - b) / 255.0f;
				pixel[channel] = ToByte(a + (screen - a) * opacity);
			}
		});
	}

	static int PositiveMod(int value, int limit)
	{
		int result = value % limit;
		return result < 0 ? result + limit : result;
	}

	static int WrapIndex(int value, int limit)
	{
		int result = value % limit;
		return result < 0 ? result + limit : result;
	}

	/* A box blur with its own radius on each axis, with the edges repeated like FFmpeg's avgblur. */
	static void BoxBlurSeparable(std::vector<BYTE>& pixels, int width, int height, int horizontalRadius, int verticalRadius)
	{
		horizontalRadius = std::max(0, horizontalRadius);
		verticalRadius = std::max(0, verticalRadius);
		std::vector<BYTE> source = pixels;
		std::vector<BYTE> middle(pixels.size());
		int horizontalCount = horizontalRadius * 2 + 1;
		int verticalCount = verticalRadius * 2 + 1;
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				int sums[3] = {};
				for (int offset = -horizontalRadius; offset <= horizontalRadius; offset++)
				{
					int sampleX = std::max(0, std::min(width - 1, x + offset));
					const BYTE* sample = &source[((size_t)y * width + sampleX) * 4];
					for (int channel = 0; channel < 3; channel++)
						sums[channel] += sample[channel];
				}
				BYTE* target = &middle[((size_t)y * width + x) * 4];
				for (int channel = 0; channel < 3; channel++)
					target[channel] = (BYTE)(sums[channel] / horizontalCount);
				target[3] = 255;
			}
		}
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				int sums[3] = {};
				for (int offset = -verticalRadius; offset <= verticalRadius; offset++)
				{
					int sampleY = std::max(0, std::min(height - 1, y + offset));
					const BYTE* sample = &middle[((size_t)sampleY * width + x) * 4];
					for (int channel = 0; channel < 3; channel++)
						sums[channel] += sample[channel];
				}
				BYTE* target = &pixels[((size_t)y * width + x) * 4];
				for (int channel = 0; channel < 3; channel++)
					target[channel] = (BYTE)(sums[channel] / verticalCount);
				target[3] = 255;
			}
		}
	}

	/* Reads a color between the pixels, with pixel centers on whole numbers. */
	static void SampleBilinear(const BYTE* pixels, int width, int height, float x, float y, float out[3])
	{
		x = std::max(0.0f, std::min((float)(width - 1), x));
		y = std::max(0.0f, std::min((float)(height - 1), y));
		int left = (int)std::floor(x);
		int top = (int)std::floor(y);
		int right = std::min(width - 1, left + 1);
		int bottom = std::min(height - 1, top + 1);
		float partX = x - left;
		float partY = y - top;
		const BYTE* aboveLeft = pixels + ((size_t)top * width + left) * 4;
		const BYTE* aboveRight = pixels + ((size_t)top * width + right) * 4;
		const BYTE* belowLeft = pixels + ((size_t)bottom * width + left) * 4;
		const BYTE* belowRight = pixels + ((size_t)bottom * width + right) * 4;
		for (int channel = 0; channel < 3; channel++)
		{
			float above = aboveLeft[channel] + (aboveRight[channel] - aboveLeft[channel]) * partX;
			float below = belowLeft[channel] + (belowRight[channel] - belowLeft[channel]) * partX;
			out[channel] = above + (below - above) * partY;
		}
	}

	/* The cross-shaped star kernel of the star filter, as a sparse list. */
	struct StarTap
	{
		int dx;
		int dy;
		float weight;
	};

	static const StarTap starTaps[] =
	{
		{ 0, 0, 0.40f },
		{ -1, 0, 0.22f }, { 1, 0, 0.22f }, { 0, -1, 0.22f }, { 0, 1, 0.22f },
		{ -2, 0, 0.12f }, { 2, 0, 0.12f }, { 0, -2, 0.12f }, { 0, 2, 0.12f },
		{ -3, 0, 0.06f }, { 3, 0, 0.06f }, { 0, -3, 0.06f }, { 0, 3, 0.06f },
		{ -4, 0, 0.02f }, { 4, 0, 0.02f }, { 0, -4, 0.02f }, { 0, 4, 0.02f },
		{ -1, -1, 0.04f }, { 1, -1, 0.04f }, { -1, 1, 0.04f }, { 1, 1, 0.04f },
		{ -2, -2, 0.015f }, { 2, -2, 0.015f }, { -2, 2, 0.015f }, { 2, 2, 0.015f },
	};

	static void ConvolveStar(const std::vector<BYTE>& source, std::vector<BYTE>& target, int width, int height)
	{
		target.assign(source.size(), 0);
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				float sums[3] = {};
				for (const StarTap& tap : starTaps)
				{
					int sampleX = std::max(0, std::min(width - 1, x + tap.dx));
					int sampleY = std::max(0, std::min(height - 1, y + tap.dy));
					const BYTE* sample = &source[((size_t)sampleY * width + sampleX) * 4];
					for (int channel = 0; channel < 3; channel++)
						sums[channel] += sample[channel] * tap.weight;
				}
				BYTE* pixel = &target[((size_t)y * width + x) * 4];
				for (int channel = 0; channel < 3; channel++)
					pixel[channel] = ToByte(sums[channel]);
				pixel[3] = 255;
			}
		}
	}

	static void ApplyEffect(LookEffect effect, float strength, double seconds, double music, int width, int height, std::vector<BYTE>& pixels)
	{
		float unit = std::min(width, height) / 1080.0f;
		int shift = std::max(1, (int)std::lround((4.0f + 26.0f * strength) * unit));
		double beat = std::fmod(music, beatSeconds); // Since the last one.
		auto combine = [&](const std::vector<BYTE>& other, const auto& mix)
		{
			const BYTE* from = other.data();
			ForEachPixel(pixels, width, height, [&, from](BYTE* pixel, int x, int y)
			{
				const BYTE* second = from + ((size_t)y * width + x) * 4;
				for (int channel = 0; channel < 3; channel++)
					pixel[channel] = mix((float)pixel[channel], (float)second[channel]);
			});
		};
		switch (effect)
		{
			case LookEffect::Blur: pixels = GetBlurred(pixels, width, height, (2.0f + 34.0f * strength) * unit); break;

			case LookEffect::Glow:
			{
				float opacity = 0.2f + 0.7f * strength;
				combine(GetBlurred(pixels, width, height, 24.0f * unit), [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				break;
			}

			case LookEffect::FilmGrain: AddNoise(pixels, width, height, 8.0f + 52.0f * strength, seconds); break;
			case LookEffect::ColorShift: ShiftColors(pixels, width, height, shift); break;

			case LookEffect::Vhs:
				ShiftColors(pixels, width, height, shift);
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(1.25f).Then(ColorMatrix::Contrast(0.9f)));
				AddNoise(pixels, width, height, 6.0f + 30.0f * strength, seconds);
				DrawLines(pixels, width, height, std::max(3, (int)std::lround(6.0f * unit)), 1, 0.12f + 0.3f * strength);
				break;

			case LookEffect::ScanLines: DrawLines(pixels, width, height, std::max(3, (int)std::lround(8.0f * unit)), std::max(1, (int)std::lround(3.0f * unit)), 0.2f + 0.6f * strength); break;

			case LookEffect::Pixelate:
			{
				int block = std::max(2, (int)std::lround((8.0f + 56.0f * strength) * unit));
				std::vector<BYTE> soft = GetBlurred(pixels, width, height, block * 0.4f);
				pixels.swap(soft);
				Rearrange(pixels, width, height, [block](int& x, int& y) { x = x / block * block + block / 2; y = y / block * block + block / 2; });
				break;
			}

			case LookEffect::Mirror: Rearrange(pixels, width, height, [width](int& x, int&) { x = std::min(x, width - 1 - x); }); break;

			case LookEffect::Sketch:
			case LookEffect::NeonEdges:
			case LookEffect::Emboss:
			{
				std::vector<BYTE> source = effect == LookEffect::Emboss ? pixels : GetBlurred(pixels, width, height, 1.0f + unit);
				const BYTE* from = source.data();
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					const BYTE* before = from + ((size_t)std::max(0, y - 1) * width + std::max(0, x - 1)) * 4;
					const BYTE* behind = from + ((size_t)std::min(height - 1, y + 1) * width + std::min(width - 1, x + 1)) * 4;
					const BYTE* right = from + ((size_t)std::max(0, y - 1) * width + std::min(width - 1, x + 1)) * 4;
					const BYTE* left = from + ((size_t)std::min(height - 1, y + 1) * width + std::max(0, x - 1)) * 4;
					if (effect == LookEffect::Emboss)
					{
						for (int channel = 0; channel < 3; channel++)
							pixel[channel] = ToByte(pixel[channel] + 3.0f * strength * (behind[channel] - before[channel]));
						return;
					}

					int edge = 0;
					for (int channel = 0; channel < 3; channel++)
						edge = std::max(edge, std::abs(behind[channel] - before[channel]) + std::abs(right[channel] - left[channel]));
					if (effect == LookEffect::Sketch)
						pixel[0] = pixel[1] = pixel[2] = (BYTE)std::max(0, std::min(255, 255 - (edge - 30) * 5));
					else
					{
						float light = std::min(1.6f, edge * (0.02f + 0.05f * strength));
						for (int channel = 0; channel < 3; channel++)
							pixel[channel] = ToByte(pixel[channel] * light);
					}
				});
				if (effect == LookEffect::NeonEdges)
					ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(1.7f).Then(ColorMatrix::Contrast(1.2f)));
				break;
			}

			case LookEffect::Negative: ApplyMatrix(pixels, width, height, ColorMatrix::Contrast(-1.0f).Blend(0.75f + 0.25f * strength)); break;

			case LookEffect::Posterize:
			{
				int levels = 7 - (int)std::lround(4.0f * strength);
				ForEachPixel(pixels, width, height, [levels](BYTE* pixel, int, int)
				{
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = (BYTE)(pixel[channel] * levels / 256 * 255 / (levels - 1));
				});
				break;
			}

			case LookEffect::Vignette: AddVignette(pixels, width, height, 0.35f + 0.75f * strength); break;

			case LookEffect::Shake:
			{
				double room = 1.0 - 0.02 - 0.08 * strength;
				double moveX = (width - width * room) / 2.0 * (1.0 + std::sin(seconds * 23.0) * std::cos(seconds * 7.0));
				double moveY = (height - height * room) / 2.0 * (1.0 + std::cos(seconds * 19.0) * std::sin(seconds * 11.0));
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)(x * room + moveX); y = (int)(y * room + moveY); });
				break;
			}

			case LookEffect::OldFilm:
				ApplyMatrix(pixels, width, height, GetLookFilterMatrix(15).Blend(0.4f + 0.6f * strength));
				AddNoise(pixels, width, height, 10.0f + 40.0f * strength, seconds);
				AddVignette(pixels, width, height, 0.4f + 0.6f * strength);
				break;

			case LookEffect::Crisp:
			{
				float amount = 0.5f + 2.5f * strength;
				combine(GetBlurred(pixels, width, height, 1.6f), [amount](float a, float b) { return ToByte(a + (a - b) * amount); });
				break;
			}

			case LookEffect::Fisheye:
			{
				/* Like a lens: the further from the middle, the smaller everything gets. */
				float bend = 0.06f + 0.3f * strength;
				float middleX = width / 2.0f;
				float middleY = height / 2.0f;
				float square = middleX * middleX + middleY * middleY;
				Rearrange(pixels, width, height, [=](int& x, int& y)
				{
					float u = x + 0.5f - middleX;
					float v = y + 0.5f - middleY;
					float factor = (1.0f + bend * (u * u + v * v) / square) / (1.0f + bend);
					x = (int)(middleX + u * factor);
					y = (int)(middleY + v * factor);
				});
				break;
			}

			case LookEffect::Thermal:
			{
				float opacity = 0.4f + 0.6f * strength;
				ForEachPixel(pixels, width, height, [opacity](BYTE* pixel, int, int)
				{
					float value = (pixel[2] * 0.2126f + pixel[1] * 0.7152f + pixel[0] * 0.0722f) / 255.0f;
					float colors[3] = { value < 0.25f ? value * 1.6f : value * 3.0f - 2.0f, value * 2.4f - 0.8f, value * 2.4f };
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = ToByte(pixel[channel] + (std::max(0.0f, std::min(1.0f, colors[channel])) * 255.0f - pixel[channel]) * opacity);
				});
				break;
			}

			case LookEffect::NightVision:
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Gain(0.25f, 1.35f, 0.35f)).Then(ColorMatrix::Offset(0.0f, 0.05f, 0.0f)).Blend(0.5f + 0.5f * strength));
				AddNoise(pixels, width, height, 10.0f + 36.0f * strength, seconds);
				AddVignette(pixels, width, height, 0.6f + 0.5f * strength);
				break;

			case LookEffect::Strobe:
			{
				float light = std::fmod(music, 0.25) < 0.07 ? 0.15f + 0.55f * strength : 0.0f;
				if (light > 0.0f)
					ApplyMatrix(pixels, width, height, ColorMatrix::Offset(light, light, light));
				break;
			}

			case LookEffect::Kaleidoscope:
			{
				int left = (int)(width / 2 * strength);
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = left + std::min(x, width - 1 - x); y = height / 4 + std::min(y, height - 1 - y); });
				break;
			}

			case LookEffect::Letterbox:
			{
				int bar = std::max(1, (int)std::lround(height * (0.04f + 0.14f * strength)));
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int, int y)
				{
					if (y < bar || y >= height - bar)
						pixel[0] = pixel[1] = pixel[2] = 0;
				});
				break;
			}

			case LookEffect::LightTrails:
			{
				float opacity = 0.25f + 0.45f * strength;
				combine(GetBlurred(pixels, width, height, 14.0f * unit), [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				break;
			}

			case LookEffect::Ghost:
			{
				std::vector<BYTE> source = pixels;
				const BYTE* from = source.data();
				int offset = std::max(1, (int)std::lround((8.0f + 40.0f * strength) * unit));
				float opacity = 0.25f + 0.45f * strength;
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					int sampleX = (x - offset + width) % width;
					const BYTE* other = from + ((size_t)y * width + sampleX) * 4;
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = ToByte(pixel[channel] * (1.0f - opacity) + other[channel] * opacity);
				});
				break;
			}

			case LookEffect::Dream:
			{
				float opacity = 0.35f + 0.6f * strength;
				combine(GetBlurred(pixels, width, height, 18.0f * unit), [opacity](float a, float b) { return ToByte(a + std::max(0.0f, b - a) * opacity); });
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(1.1f).Then(ColorMatrix::Offset(0.05f * strength, 0.02f * strength, 0.06f * strength)));
				break;
			}

			case LookEffect::Mogg:
				ApplyMatrix(pixels, width, height, GetMoggMatrix(strength));
				AddVignette(pixels, width, height, 0.45f + 0.5f * strength);
				break;

			case LookEffect::Phonk:
				ApplyMatrix(pixels, width, height, GetPhonkMatrix(strength));
				AddNoise(pixels, width, height, 8.0f + 26.0f * strength, seconds);
				AddVignette(pixels, width, height, 0.5f + 0.4f * strength);
				break;

			case LookEffect::DeepFried:
			{
				float amount = 1.0f + 2.0f * strength;
				std::vector<BYTE> soft = GetBlurred(pixels, width, height, 1.2f);
				const BYTE* from = soft.data();

				/* Only the brightness is sharpened, as in the filter. */
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					const BYTE* other = from + ((size_t)y * width + x) * 4;
					float more = ((pixel[2] - other[2]) * 0.2126f + (pixel[1] - other[1]) * 0.7152f + (pixel[0] - other[0]) * 0.0722f) * amount;
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = ToByte(pixel[channel] + more);
				});
				ApplyMatrix(pixels, width, height, GetDeepFriedMatrix(strength));
				AddNoise(pixels, width, height, 6.0f + 24.0f * strength, seconds);
				break;
			}

			case LookEffect::BeatZoom:
			{
				double zoom = 1.0 + (0.05 + 0.25 * strength) * std::exp(-7.0 * beat);
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)((x + 0.5 - width * 0.5) / zoom + width * 0.5); y = (int)((y + 0.5 - height * 0.5) / zoom + height * 0.5); });
				break;
			}

			case LookEffect::BeatFlash:
			{
				float light = (0.15f + 0.45f * strength) * (float)std::exp(-9.0 * beat);
				ApplyMatrix(pixels, width, height, ColorMatrix::Offset(light, light, light));
				break;
			}

			case LookEffect::BassShake:
			{
				double room = 1.0 - 0.03 - 0.1 * strength;
				double fade = std::exp(-6.0 * beat);
				double moveX = (width - width * room) / 2.0 * (1.0 + std::sin(seconds * 71.0) * fade);
				double moveY = (height - height * room) / 2.0 * (1.0 + std::cos(seconds * 83.0) * fade);
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)(x * room + moveX); y = (int)(y * room + moveY); });
				break;
			}

			case LookEffect::ColorPulse:
				if (beat < 0.2)
					ShiftColors(pixels, width, height, std::max(1, (int)std::lround((4.0f + 26.0f * strength) * (beat < 0.09 ? 1.4f : 0.5f) * unit)));
				break;

			case LookEffect::NegativeFlash:
				if (std::fmod(music, 1.0) < 0.1)
					ApplyMatrix(pixels, width, height, ColorMatrix::Contrast(-1.0f).Blend(0.6f + 0.4f * strength));
				break;

			case LookEffect::GrayBeat:
				if (std::fmod(music, 1.0) < 0.5)
					ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Contrast(1.3f)).Blend(0.4f + 0.6f * strength));
				break;

			case LookEffect::GlitchJumps:
			{
				bool isJumping = std::fmod(seconds * 7.31, 1.0) * std::fmod(seconds * 3.17, 1.0) < 0.14;
				double room = 1.0 - 0.02 - 0.08 * strength;
				double step = std::floor(seconds * 12.0);
				double moveX = (width - width * room) * (0.5 + (isJumping ? std::fmod(step * 0.37, 1.0) - 0.5 : 0.0));
				double moveY = (height - height * room) * (0.5 + (isJumping ? std::fmod(step * 0.61, 1.0) - 0.5 : 0.0));
				if (isJumping)
					ShiftColors(pixels, width, height, shift);
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)(x * room + moveX); y = (int)(y * room + moveY); });
				break;
			}

			case LookEffect::SpeedZoom:
			{
				std::vector<BYTE> source = pixels;
				const BYTE* from = source.data();
				float distance = 0.015f + 0.05f * strength;
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					int sums[3] = {};
					for (int i = 0; i < 5; i++)
					{
						float part = 1.0f - distance * i;
						const BYTE* other = from + ((size_t)Clamp((int)((y + 0.5f - height * 0.5f) * part + height * 0.5f), height) * width + Clamp((int)((x + 0.5f - width * 0.5f) * part + width * 0.5f), width)) * 4;
						for (int channel = 0; channel < 3; channel++)
							sums[channel] += other[channel];
					}
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = (BYTE)(sums[channel] / 5);
				});
				break;
			}

			case LookEffect::ManyScreens:
			{
				int count = GetScreenCount(strength);
				int wide = std::max(1, width / count);
				int high = std::max(1, height / count);
				pixels = GetBlurred(pixels, width, height, count * 0.4f);
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = x % wide * count + count / 2; y = y % high * count + count / 2; });
				break;
			}

			case LookEffect::Strips:
			{
				int high = std::max(1, height / GetScreenCount(strength));
				Rearrange(pixels, width, height, [=](int&, int& y) { y = (height - high) / 2 + y % high; });
				break;
			}

			case LookEffect::Dizzy:
			{
				float widest = 0.02f + 0.08f * strength;
				float more = 1.0f + widest * std::max((float)width / height, (float)height / width) * 1.05f;
				float angle = widest * (float)std::sin(seconds * 2.2);
				float cosine = std::cos(angle) / more;
				float sine = std::sin(angle) / more;
				Rearrange(pixels, width, height, [=](int& x, int& y)
				{
					float u = x + 0.5f - width * 0.5f;
					float v = y + 0.5f - height * 0.5f;
					x = (int)(u * cosine + v * sine + width * 0.5f);
					y = (int)(v * cosine - u * sine + height * 0.5f);
				});
				break;
			}

			case LookEffect::Comic:
			{
				ApplyMatrix(pixels, width, height, GetComicMatrix(strength));
				ForEachPixel(pixels, width, height, [](BYTE* pixel, int, int)
				{
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = (BYTE)(pixel[channel] * 6 / 256 * 51);
				});
				std::vector<BYTE> source = GetBlurred(pixels, width, height, 1.0f + unit);
				const BYTE* from = source.data();
				float limit = (90.0f - 50.0f * strength) * std::max(1.0f, std::min(5.0f, 0.6f / unit)); // Edges are steeper in small pictures.
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					const BYTE* before = from + ((size_t)std::max(0, y - 1) * width + std::max(0, x - 1)) * 4;
					const BYTE* behind = from + ((size_t)std::min(height - 1, y + 1) * width + std::min(width - 1, x + 1)) * 4;
					int edge = std::abs(behind[0] - before[0]) + std::abs(behind[1] - before[1]) + std::abs(behind[2] - before[2]);
					float light = std::max(0.0f, std::min(1.0f, 2.0f - edge / limit));
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = ToByte(pixel[channel] * light);
				});
				break;
			}

			case LookEffect::AngelGlow:
			{
				float opacity = 0.35f + 0.55f * strength;
				combine(GetBlurred(pixels, width, height, 30.0f * unit), [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				ApplyMatrix(pixels, width, height, GetAngelMatrix(strength));
				break;
			}

			case LookEffect::Bloom:
			{
				float opacity = 0.25f + 0.5f * strength;
				combine(GetBlurred(pixels, width, height, 36.0f * unit), [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(1.15f).Then(ColorMatrix::Contrast(1.08f)).Blend(0.4f + 0.6f * strength));
				break;
			}

			case LookEffect::SoftFocus:
			{
				float weight = 0.3f + 0.45f * strength;
				combine(GetBlurred(pixels, width, height, (14.0f + 18.0f * strength) * unit), [weight](float a, float b) { return ToByte(a * (1.0f - weight) + b * weight); });
				break;
			}

			case LookEffect::Orton:
			{
				float opacity = 0.45f + 0.35f * strength;
				combine(GetBlurred(pixels, width, height, 24.0f * unit), [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(1.2f).Then(ColorMatrix::Contrast(1.12f)).Blend(0.4f + 0.6f * strength));
				break;
			}

			case LookEffect::Fog:
			{
				float opacity = 0.25f + 0.35f * strength;
				combine(GetBlurred(pixels, width, height, 32.0f * unit), [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(0.8f).Then(ColorMatrix::Contrast(0.88f)).Then(ColorMatrix::Offset(0.04f + 0.03f * strength, 0.04f + 0.03f * strength, 0.05f + 0.03f * strength)).Blend(0.35f + 0.65f * strength));
				break;
			}

			case LookEffect::ChromaticGlow:
			{
				float opacity = 0.3f + 0.45f * strength;
				std::vector<BYTE> blurred = GetBlurred(pixels, width, height, 18.0f * unit);
				ShiftColors(blurred, width, height, shift);
				combine(blurred, [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				break;
			}

			case LookEffect::TiltShift:
			{
				std::vector<BYTE> blurred = GetBlurred(pixels, width, height, (10.0f + 14.0f * strength) * unit);
				const BYTE* from = blurred.data();
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					float mask = std::pow(std::max(0.0f, std::min(1.0f, (std::fabs((float)y / height - 0.5f) - 0.18f) / 0.32f)), 1.5f);
					const BYTE* other = from + ((size_t)y * width + x) * 4;
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = ToByte(pixel[channel] * (1.0f - mask) + other[channel] * mask);
				});
				break;
			}

			case LookEffect::Spotlight:
			{
				float dark = 0.35f + 0.35f * strength;
				std::vector<BYTE> blurred = GetBlurred(pixels, width, height, 14.0f * unit);
				const BYTE* from = blurred.data();
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					float dx = ((float)x / width - 0.5f) * 2.0f;
					float dy = ((float)y / height - 0.5f) * 2.0f;
					float mask = std::max(0.0f, std::min(1.0f, (std::sqrt(dx * dx + dy * dy) - 0.25f) / 0.65f));
					const BYTE* other = from + ((size_t)y * width + x) * 4;
					float keep = 1.0f - dark * mask;
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = ToByte((pixel[channel] * (1.0f - mask) + other[channel] * mask) * keep);
				});
				break;
			}

			case LookEffect::VerticalMirror:
			{
				std::vector<BYTE> source = pixels;
				int half = height / 2;
				ForEachPixel(pixels, width, height, [=, &source](BYTE* pixel, int x, int y)
				{
					int sampleY = y < half ? y : 2 * half - 1 - y;
					sampleY = std::max(0, std::min(half - 1, sampleY));
					std::copy_n(&source[((size_t)sampleY * width + x) * 4], 4, pixel);
				});
				break;
			}

			case LookEffect::QuadMirror:
			{
				std::vector<BYTE> source = pixels;
				int halfWidth = width / 2;
				int halfHeight = height / 2;
				ForEachPixel(pixels, width, height, [=, &source](BYTE* pixel, int x, int y)
				{
					int sampleX = x < halfWidth ? x : 2 * halfWidth - 1 - x;
					int sampleY = y < halfHeight ? y : 2 * halfHeight - 1 - y;
					sampleX = std::max(0, std::min(halfWidth - 1, sampleX));
					sampleY = std::max(0, std::min(halfHeight - 1, sampleY));
					std::copy_n(&source[((size_t)sampleY * width + sampleX) * 4], 4, pixel);
				});
				break;
			}

			case LookEffect::Mosaic:
			{
				int block = std::max(2, (int)std::lround((10.0f + 34.0f * strength) * unit));
				PixelizeAverage(pixels, width, height, block);
				float keep = 1.0f - (0.25f + 0.35f * strength);
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					if (x % block == 0 || y % block == 0)
					{
						for (int channel = 0; channel < 3; channel++)
							pixel[channel] = ToByte(pixel[channel] * keep);
					}
				});
				break;
			}

			case LookEffect::Prism:
			{
				float opacity = 0.30f + 0.25f * strength;
				std::vector<BYTE> first = pixels;
				std::vector<BYTE> second = pixels;
				ShiftColors(first, width, height, shift);
				ShiftColorsOpposite(second, width, height, shift);
				combine(first, [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				combine(second, [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				break;
			}

			case LookEffect::RadialBlur:
			{
				std::vector<BYTE> source = pixels;
				const BYTE* from = source.data();
				float distance = 0.012f + 0.055f * strength;
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					int sums[3] = {};
					for (int i = 0; i < 7; i++)
					{
						float part = 1.0f - distance * i;
						const BYTE* other = from + ((size_t)Clamp((int)((y + 0.5f - height * 0.5f) * part + height * 0.5f), height) * width + Clamp((int)((x + 0.5f - width * 0.5f) * part + width * 0.5f), width)) * 4;
						for (int channel = 0; channel < 3; channel++)
							sums[channel] += other[channel];
					}
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = (BYTE)(sums[channel] / 7);
				});
				break;
			}

			case LookEffect::InkOutline:
				MultiplyEdges(pixels, width, height, strength, unit, 85.0f, 35.0f);
				break;

			case LookEffect::EdgeGlow:
				EdgeGlowPixels(pixels, width, height, strength, unit, 0.4f + 0.45f * strength, 4.0f * unit);
				break;

			case LookEffect::Charcoal:
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Contrast(1.15f)));
				MultiplyEdges(pixels, width, height, strength, unit, 85.0f, 35.0f);
				AddNoise(pixels, width, height, 8.0f + 18.0f * strength, seconds);
				AddVignette(pixels, width, height, 0.35f + 0.35f * strength);
				break;

			case LookEffect::Watercolor:
			{
				pixels = GetBlurred(pixels, width, height, (1.5f + 2.5f * strength) * unit);
				int levels = 8 - (int)std::lround(3.0f * strength);
				ForEachPixel(pixels, width, height, [levels](BYTE* pixel, int, int)
				{
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = (BYTE)(pixel[channel] * levels / 256 * 255 / (levels - 1));
				});
				MultiplyEdges(pixels, width, height, strength, unit, 95.0f, 40.0f);
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(1.12f).Blend(0.4f + 0.6f * strength));
				break;
			}

			case LookEffect::StainedGlass:
			{
				int block = std::max(2, (int)std::lround((8.0f + 26.0f * strength) * unit));
				PixelizeAverage(pixels, width, height, block);
				MultiplyEdges(pixels, width, height, strength, unit, 95.0f, 40.0f);
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(1.5f).Then(ColorMatrix::Contrast(1.12f)).Blend(0.4f + 0.6f * strength));
				break;
			}

			case LookEffect::Interlace:
				DrawLines(pixels, width, height, 2, 1, 0.2f + 0.45f * strength);
				break;

			case LookEffect::StaticTv:
			{
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Contrast(1.2f)).Blend(0.5f + 0.5f * strength));
				AddNoise(pixels, width, height, 8.0f + 18.0f * strength, seconds);
				int distance = std::max(3, (int)std::lround(4.0f * unit));
				int thickness = std::max(1, (int)std::lround(1.0f * unit));
				DrawLines(pixels, width, height, distance, thickness, 0.2f + 0.25f * strength);
				float offset = (0.03f + 0.04f * strength) * (float)std::sin(seconds * 31.0);
				if (std::fabs(offset) > 0.0001f)
					ApplyMatrix(pixels, width, height, ColorMatrix::Offset(offset, offset, offset));
				break;
			}

			case LookEffect::TrackingError:
			{
				double room = 1.0 - 0.02 - 0.05 * strength;
				double moveX = (width - width * room) / 2.0 * (1.0 + std::sin(seconds * 5.0 + std::sin(seconds * 1.7) * 1.5));
				double moveY = (height - height * room) / 2.0;
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)(x * room + moveX); y = (int)(y * room + moveY); });
				ShiftColors(pixels, width, height, shift);
				AddNoise(pixels, width, height, 5.0f + 15.0f * strength, seconds);
				break;
			}

			case LookEffect::Projector:
			{
				ApplyMatrix(pixels, width, height, GetLookFilterMatrix(15).Blend(0.35f + 0.45f * strength));
				AddNoise(pixels, width, height, 8.0f + 18.0f * strength, seconds);
				AddVignette(pixels, width, height, 0.35f + 0.35f * strength);
				float offset = (0.03f + 0.05f * strength) * (0.5f + 0.5f * (float)std::sin(seconds * 37.0));
				if (std::fabs(offset) > 0.0001f)
					ApplyMatrix(pixels, width, height, ColorMatrix::Offset(offset, offset, offset));
				break;
			}

			case LookEffect::CrtGlow:
			{
				int distance = std::max(3, (int)std::lround(5.0f * unit));
				int thickness = std::max(1, (int)std::lround(2.0f * unit));
				ShiftColors(pixels, width, height, shift);
				DrawLines(pixels, width, height, distance, thickness, 0.22f + 0.3f * strength);
				AddVignette(pixels, width, height, 0.35f + 0.35f * strength);
				float opacity = 0.25f + 0.35f * strength;
				combine(GetBlurred(pixels, width, height, 8.0f * unit), [opacity](float a, float b) { return ToByte(a + (255.0f - (255.0f - a) * (255.0f - b) / 255.0f - a) * opacity); });
				break;
			}

			case LookEffect::FilmStrip:
			{
				int bar = std::max(4, (int)std::lround(height * (0.08f + 0.04f * strength)));
				int holeWidth = std::max(4, (int)std::lround(width * 0.035f));
				int holeHeight = std::max(3, (int)std::lround(bar * 0.42f));
				int holes = std::max(3, std::min(12, (int)std::lround(width / (holeWidth * 2.4f))));
				int holeY = bar / 2 - holeHeight / 2;
				auto fill = [&](int left, int top, int wide, int high, BYTE red, BYTE green, BYTE blue)
				{
					int firstX = std::max(0, left);
					int lastX = std::min(width, left + wide);
					int firstY = std::max(0, top);
					int lastY = std::min(height, top + high);
					for (int y = firstY; y < lastY; y++)
					{
						for (int x = firstX; x < lastX; x++)
						{
							BYTE* pixel = &pixels[((size_t)y * width + x) * 4];
							pixel[0] = blue;
							pixel[1] = green;
							pixel[2] = red;
						}
					}
				};
				fill(0, 0, width, bar, 0, 0, 0);
				fill(0, height - bar, width, bar, 0, 0, 0);
				for (int i = 0; i < holes; i++)
				{
					int holeX = (int)std::lround((i + 0.5) * width / holes - holeWidth / 2.0);
					fill(holeX, holeY, holeWidth, holeHeight, 216, 210, 196);
					fill(holeX, height - bar + holeY, holeWidth, holeHeight, 216, 210, 196);
				}
				break;
			}

			case LookEffect::Polaroid:
			{
				ApplyMatrix(pixels, width, height, ColorMatrix::Saturation(0.85f).Then(ColorMatrix::Gain(1.05f, 1.0f, 0.92f)).Then(ColorMatrix::Offset(0.04f, 0.03f, 0.02f)).Blend(0.35f + 0.65f * strength));
				int side = std::max(4, (int)std::lround(std::min(width, height) * (0.035f + 0.02f * strength)));
				int bottom = std::max(side, (int)std::lround(side * 2.6f));
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					if (x < side || x >= width - side || y < side || y >= height - bottom)
					{
						pixel[0] = 221;
						pixel[1] = 236;
						pixel[2] = 242;
					}
				});
				break;
			}

			case LookEffect::HeartGlow:
			{
				float dark = 0.40f + 0.30f * strength;
				float glow = 0.25f + 0.35f * strength;
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					float ux = ((float)x / width - 0.5f) * (float)width / height * 2.53f;
					float uy = (0.5f - (float)y / height) * 2.53f + 0.12f;
					float radius = ux * ux + uy * uy - 1.0f;
					float inside = radius * radius * radius - ux * ux * uy * uy * uy;
					float mask = std::max(0.0f, std::min(1.0f, -inside * 4.0f));
					float halo = mask * (1.0f - mask) * 4.0f;
					float factor = 1.0f - dark * (1.0f - mask);
					pixel[2] = ToByte(pixel[2] * factor + 255.0f * glow * halo);
					pixel[1] = ToByte(pixel[1] * factor + 70.0f * glow * halo);
					pixel[0] = ToByte(pixel[0] * factor + 150.0f * glow * halo);
				});
				break;
			}

			case LookEffect::Flicker:
			{
				float amount = 0.05f + 0.06f * strength;
				float offset = amount * (float)(std::sin(seconds * 31.0) + 0.4 * std::sin(seconds * 53.0));
				if (std::fabs(offset) > 0.0001f)
					ApplyMatrix(pixels, width, height, ColorMatrix::Offset(offset, offset, offset));
				break;
			}

			case LookEffect::Pulse:
			{
				float contrast = 0.10f + 0.15f * strength;
				float brightness = 0.04f + 0.08f * strength;
				float c = 1.0f + contrast * (float)std::sin(seconds * 3.2 + 0.4);
				float b = brightness * (float)(0.5 + 0.5 * std::sin(seconds * 3.2));
				ApplyMatrix(pixels, width, height, ColorMatrix::Contrast(c).Then(ColorMatrix::Offset(b, b, b)));
				break;
			}

			case LookEffect::Breathing:
			{
				double more = (0.02 + 0.08 * strength) * (0.5 + 0.5 * std::sin(seconds * 2.4));
				double zoom = 1.0 + more;
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)((x + 0.5 - width * 0.5) / zoom + width * 0.5); y = (int)((y + 0.5 - height * 0.5) / zoom + height * 0.5); });
				break;
			}

			case LookEffect::BounceZoom:
			{
				double more = (0.04 + 0.12 * strength) * std::fabs(std::sin(seconds * 3.5));
				double zoom = 1.0 + more;
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)((x + 0.5 - width * 0.5) / zoom + width * 0.5); y = (int)((y + 0.5 - height * 0.5) / zoom + height * 0.5); });
				break;
			}

			case LookEffect::Drift:
			{
				double room = 1.0 - 0.02 - 0.04 * strength;
				double moveX = (width - width * room) / 2.0 * (1.0 + 0.85 * std::sin(seconds * 0.9));
				double moveY = (height - height * room) / 2.0 * (1.0 + 0.5 * std::sin(seconds * 0.6));
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)(x * room + moveX); y = (int)(y * room + moveY); });
				break;
			}

			case LookEffect::Handheld:
			{
				double room = 1.0 - 0.02 - 0.05 * strength;
				double moveX = (width - width * room) / 2.0 * (1.0 + 0.55 * std::sin(seconds * 3.1) + 0.25 * std::sin(seconds * 7.3));
				double moveY = (height - height * room) / 2.0 * (1.0 + 0.5 * std::cos(seconds * 2.7) + 0.3 * std::sin(seconds * 6.1));
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)(x * room + moveX); y = (int)(y * room + moveY); });
				break;
			}

			case LookEffect::KenBurns:
			{
				double more = (0.03 + 0.07 * strength) * (0.5 + 0.5 * std::sin(seconds * 0.8 + 0.6));
				double zoom = 1.0 + more;
				int scaledWidth = 2 * (int)std::floor(width * zoom / 2.0);
				int scaledHeight = 2 * (int)std::floor(height * zoom / 2.0);
				double panX = 0.7 * std::sin(seconds * 0.55 + 0.3);
				double panY = 0.5 * std::sin(seconds * 0.4 + 1.1);
				double left = -scaledWidth * 0.5 * more + scaledWidth * 0.5 * more * panX;
				double top = -scaledHeight * 0.5 * more + scaledHeight * 0.5 * more * panY;
				Rearrange(pixels, width, height, [=](int& x, int& y) { x = (int)((x - left) * width / scaledWidth); y = (int)((y - top) * height / scaledHeight); });
				break;
			}

			case LookEffect::LightLeak:
			{
				float amount = 0.25f + 0.35f * strength;
				double centerX = 0.15 + 0.7 * (0.5 + 0.5 * std::sin(seconds * 0.7));
				double centerY = 0.25 + 0.5 * (0.5 + 0.5 * std::cos(seconds * 0.5));
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					float dx = (float)x / width - (float)centerX;
					float dy = (float)y / height - (float)centerY;
					float glow = (float)std::exp(-(dx * dx * 6.0 + dy * dy * 6.0));
					pixel[2] = ToByte(pixel[2] + 255.0f * amount * glow);
					pixel[1] = ToByte(pixel[1] + 140.0f * amount * glow);
					pixel[0] = ToByte(pixel[0] + 60.0f * amount * glow);
				});
				break;
			}

			case LookEffect::Rainbow:
			{
				float degrees = (40.0f + 90.0f * strength) * (float)std::sin(seconds * 1.6 + 0.8);
				RotateHue(pixels, width, height, degrees * 3.14159265f / 180.0f);
				break;
			}

			case LookEffect::VignettePulse:
			{
				float amount = 0.35f + 0.35f * strength;
				float pulse = (float)(0.5 + 0.5 * std::sin(seconds * 2.2));
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					float dx = ((float)x / width - 0.5f) * 2.0f;
					float dy = ((float)y / height - 0.5f) * 2.0f;
					float shape = std::max(0.0f, std::min(1.0f, (dx * dx + dy * dy) / 2.0f));
					float factor = 1.0f - amount * pulse * shape;
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = ToByte(pixel[channel] * factor);
				});
				break;
			}

			case LookEffect::ScreenRoll:
			{
				int speed = std::max(1, (int)std::lround((0.15f + 0.35f * strength) * height));
				double shiftBy = std::fmod(seconds * speed, (double)height);
				if (shiftBy < 0.0)
					shiftBy += height;
				int rounded = (int)std::floor(shiftBy);
				if (rounded != 0)
				{
					Rearrange(pixels, width, height, [=](int&, int& y)
					{
						int sampleY = (y - rounded) % height;
						if (sampleY < 0)
							sampleY += height;
						y = sampleY;
					});
				}
				break;
			}

			case LookEffect::MotionBlur:
			{
				int radius = std::max(1, (int)std::lround((4.0f + 26.0f * strength) * unit));
				BoxBlurSeparable(pixels, width, height, radius, 1);
				break;
			}

			case LookEffect::VerticalBlur:
			{
				int radius = std::max(1, (int)std::lround((4.0f + 26.0f * strength) * unit));
				BoxBlurSeparable(pixels, width, height, 1, radius);
				break;
			}

			case LookEffect::AnamorphicBloom:
			{
				float threshold = 190.0f - 70.0f * strength;
				float gain = 0.8f + 1.4f * strength;
				int radius = std::max(2, (int)std::lround((22.0f + 52.0f * strength) * unit));
				float opacity = 0.35f + 0.45f * strength;
				std::vector<BYTE> streak(pixels.size());
				for (size_t i = 0; i + 3 < pixels.size(); i += 4)
				{
					streak[i + 2] = ToByte(std::max(0.0f, std::min(255.0f, (pixels[i + 2] - threshold) * gain * 0.30f)));
					streak[i + 1] = ToByte(std::max(0.0f, std::min(255.0f, (pixels[i + 1] - threshold) * gain * 0.65f)));
					streak[i] = ToByte(std::max(0.0f, std::min(255.0f, (pixels[i] - threshold) * gain)));
					streak[i + 3] = 255;
				}
				BoxBlurSeparable(streak, width, height, radius, 1);
				combine(streak, [opacity](float a, float b)
				{
					float screen = 255.0f - (255.0f - a) * (255.0f - b) / 255.0f;
					return ToByte(a + (screen - a) * opacity);
				});
				break;
			}

			case LookEffect::GlassRipple:
			{
				float amplitude = (0.008f + 0.022f * strength) * std::min(width, height);
				float minDim = (float)std::min(width, height);
				float middleX = width * 0.5f;
				float middleY = height * 0.5f;
				float time = (float)seconds;
				std::vector<BYTE> source = pixels;
				const BYTE* from = source.data();
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					float dx0 = (float)x - middleX;
					float dy0 = (float)y - middleY;
					float distance = std::sqrt(dx0 * dx0 + dy0 * dy0);
					float wave = std::sin(distance / minDim * 38.0f - time * 7.0f);
					float moveX = amplitude * wave * dx0 / (distance + 1.0f);
					float moveY = amplitude * wave * dy0 / (distance + 1.0f);
					float sample[3] = {};
					SampleBilinear(from, width, height, (float)x + moveX, (float)y + moveY, sample);
					pixel[0] = ToByte(sample[0]);
					pixel[1] = ToByte(sample[1]);
					pixel[2] = ToByte(sample[2]);
					pixel[3] = 255;
				});
				break;
			}

			case LookEffect::BlockGlitch:
			{
				int block = std::max(8, (int)std::lround(std::min(width, height) * (0.08f + 0.04f * strength)));
				float factor = 0.55f + 0.45f * strength;
				int moment = (int)std::floor(seconds * 12.0);
				int split = std::max(1, (int)std::lround(width * 0.006f * (0.5f + 0.5f * strength)));
				std::vector<BYTE> source = pixels;
				const BYTE* from = source.data();
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					int blockX = x / block;
					int blockY = y / block;
					int shiftX = (int)std::floor((PositiveMod(blockX * 37 + blockY * 17 + moment * 29, 23) - 11) * factor * width * 0.0035f);
					int shiftY = (int)std::floor((PositiveMod(blockX * 13 + blockY * 41 + moment * 19, 17) - 8) * factor * height * 0.0035f);
					int redX = WrapIndex(x + shiftX + split, width);
					int greenX = WrapIndex(x + shiftX, width);
					int blueX = WrapIndex(x + shiftX - split, width);
					int sampleY = WrapIndex(y + shiftY, height);
					pixel[2] = from[((size_t)sampleY * width + redX) * 4 + 2];
					pixel[1] = from[((size_t)sampleY * width + greenX) * 4 + 1];
					pixel[0] = from[((size_t)sampleY * width + blueX) * 4];
					pixel[3] = 255;
				});
				break;
			}

			case LookEffect::RgbDrift:
			{
				int amplitude = std::max(2, (int)std::lround(height * (0.012f + 0.018f * strength)));
				int offset = (int)std::floor(amplitude * std::sin(seconds * 2.3 + 0.9));
				std::vector<BYTE> source = pixels;
				const BYTE* from = source.data();
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					int redY = WrapIndex(y + offset, height);
					int blueY = WrapIndex(y - offset, height);
					pixel[2] = from[((size_t)redY * width + x) * 4 + 2];
					pixel[1] = from[((size_t)y * width + x) * 4 + 1];
					pixel[0] = from[((size_t)blueY * width + x) * 4];
					pixel[3] = 255;
				});
				break;
			}

			case LookEffect::Halftone:
			{
				int cell = std::max(4, (int)std::lround(std::min(width, height) * (0.014f + 0.012f * strength)));
				float half = cell * 0.5f;
				std::vector<BYTE> source = pixels;
				const BYTE* from = source.data();
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					const BYTE* sample = from + ((size_t)y * width + x) * 4;
					float luma = (0.2126f * sample[2] + 0.7152f * sample[1] + 0.0722f * sample[0]) / 255.0f;
					float localX = std::fmod((float)x + half, (float)cell) - half;
					float localY = std::fmod((float)y + half, (float)cell) - half;
					float distance = std::sqrt(localX * localX + localY * localY) / half;
					float radius = 0.64f * std::sqrt(std::max(0.0f, luma));
					float dot = std::max(0.0f, std::min(1.0f, (radius - distance) * 4.0f)) * 255.0f;
					pixel[0] = pixel[1] = pixel[2] = ToByte(dot);
					pixel[3] = 255;
				});
				break;
			}

			case LookEffect::StarFilter:
			{
				float threshold = 135.0f - 45.0f * strength;
				float gain = 0.9f + 1.1f * strength;
				float opacity = 0.55f + 0.35f * strength;
				std::vector<BYTE> bright(pixels.size());
				for (size_t i = 0; i + 3 < pixels.size(); i += 4)
				{
					for (int channel = 0; channel < 3; channel++)
						bright[i + channel] = ToByte(std::max(0.0f, std::min(255.0f, (pixels[i + channel] - threshold) * gain)));
					bright[i + 3] = 255;
				}
				std::vector<BYTE> glow;
				ConvolveStar(bright, glow, width, height);
				combine(glow, [opacity](float a, float b)
				{
					float screen = 255.0f - (255.0f - a) * (255.0f - b) / 255.0f;
					return ToByte(a + (screen - a) * opacity);
				});
				break;
			}

			case LookEffect::LightSweep:
			{
				float amount = 110.0f + 90.0f * strength;
				float time = (float)seconds;
				float position = std::fmod(time * 0.55f + 0.25f, 1.0f);
				if (position < 0.0f)
					position += 1.0f;
				position = position * 1.5f - 0.25f;
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					float diagonal = (float)x / width * 0.75f + (float)y / height * 0.5f;
					float distance = (diagonal - position) / 0.16f;
					float glow = std::exp(-distance * distance);
					pixel[2] = ToByte(std::min(255.0f, pixel[2] + amount * glow));
					pixel[1] = ToByte(std::min(255.0f, pixel[1] + amount * 0.92f * glow));
					pixel[0] = ToByte(std::min(255.0f, pixel[0] + amount * 0.78f * glow));
				});
				break;
			}

			case LookEffect::NeonScan:
			{
				float amount = 90.0f + 110.0f * strength;
				float time = (float)seconds;
				float position = std::fmod(time * 0.42f + 0.15f, 1.0f);
				if (position < 0.0f)
					position += 1.0f;
				float dimAmount = 0.22f * strength;
				ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
				{
					float v = (float)y / height;
					float distance = (v - position) / 0.075f;
					float band = std::exp(-distance * distance);
					float scan = 0.5f + 0.5f * std::sin((float)y * 1.4f + time * 7.0f);
					float dim = 1.0f - dimAmount * scan;
					pixel[2] = ToByte(std::max(0.0f, std::min(255.0f, pixel[2] * dim + 0.20f * amount * band)));
					pixel[1] = ToByte(std::max(0.0f, std::min(255.0f, pixel[1] * dim + 0.85f * amount * band)));
					pixel[0] = ToByte(std::max(0.0f, std::min(255.0f, pixel[0] * dim + amount * band)));
				});
				break;
			}

			default:
				break;
		}
	}
}




void QuickCut::ApplyLookToFrame(const ClipLook& look, double seconds, int width, int height, std::vector<BYTE>& pixels)
{
	if (width < 2 || height < 2 || pixels.size() < (size_t)width * height * 4)
		return;

	if (look.filterIndex > 0 && look.filterStrength > 0.005f)
		ApplyMatrix(pixels, width, height, GetLookFilterMatrix(look.filterIndex).Blend(look.filterStrength));
	for (LookEffect effect : look.effects)
	{
		/* A strength that changes is mixed in the same way as in the filter of a clip. */
		const std::vector<Keyframe>* track = look.effectKeys.GetTrack((int)effect);
		float strength = std::max(0.0f, std::min(1.0f, look.GetStrength(effect, seconds)));
		if (track == nullptr)
		{
			ApplyEffect(effect, strength, seconds, seconds * look.musicSpeed + look.musicStart, width, height, pixels);
			continue;
		}

		float strongest = 0.0f;
		for (const Keyframe& keyframe : *track)
			strongest = std::max(strongest, std::min(1.0f, keyframe.value));
		if (strongest < 0.005f || strength < 0.002f)
			continue;

		std::vector<BYTE> changed = pixels;
		ApplyEffect(effect, strongest, seconds, seconds * look.musicSpeed + look.musicStart, width, height, changed);
		int part = (int)std::lround(strength / strongest * 256.0f);
		const BYTE* from = changed.data();
		ForEachPixel(pixels, width, height, [=](BYTE* pixel, int x, int y)
		{
			const BYTE* other = from + ((size_t)y * width + x) * 4;
			for (int channel = 0; channel < 3; channel++)
				pixel[channel] = (BYTE)(pixel[channel] + ((other[channel] - pixel[channel]) * part >> 8));
		});
	}
}
