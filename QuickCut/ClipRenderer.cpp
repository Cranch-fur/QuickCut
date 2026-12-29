#include "ClipRenderer.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

#include "GraphicsCard.h"






/* This file goes through every pixel of the video. The project compiles it with optimizations in Debug too. */
namespace QuickCut
{
	static inline float Clamp01(float value)
	{
		return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
	}

	static inline BYTE ToByte(float value)
	{
		return (BYTE)(value <= 0.0f ? 0.0f : value >= 255.0f ? 255.0f : value + 0.5f);
	}

	static inline float SmoothStep(float from, float to, float value)
	{
		float t = Clamp01((value - from) / (to - from));
		return t * t * (3.0f - 2.0f * t);
	}

	static inline unsigned int Hash(unsigned int value)
	{
		value ^= value >> 16;
		value *= 0x45D9F3Bu;
		value ^= value >> 16;
		value *= 0x45D9F3Bu;
		return value ^ (value >> 16);
	}

	static inline float Luma(const BYTE* pixel)
	{
		return 0.0722f * pixel[0] + 0.7152f * pixel[1] + 0.2126f * pixel[2];
	}

	static void ToHsl(const float color[3], float& hue, float& saturation, float& lightness)
	{
		float high = std::max(color[0], std::max(color[1], color[2]));
		float low = std::min(color[0], std::min(color[1], color[2]));
		float range = high - low;
		lightness = (high + low) * 0.5f;
		hue = 0.0f;
		saturation = 0.0f;
		if (range < 0.00001f)
			return;

		saturation = range / std::max(0.00001f, 1.0f - std::fabs(2.0f * lightness - 1.0f));
		if (high == color[0])
			hue = 60.0f * (color[1] - color[2]) / range;
		else if (high == color[1])
			hue = 120.0f + 60.0f * (color[2] - color[0]) / range;
		else
			hue = 240.0f + 60.0f * (color[0] - color[1]) / range;
		if (hue < 0.0f)
			hue += 360.0f;
	}

	static void FromHsl(float hue, float saturation, float lightness, float color[3])
	{
		float chroma = (1.0f - std::fabs(2.0f * lightness - 1.0f)) * saturation;
		for (int i = 0; i < 3; i++)
		{
			float position = std::fmod(hue / 60.0f + 6.0f - i * 2.0f, 6.0f);
			float part = Clamp01(std::fabs(position - 3.0f) - 1.0f);
			color[i] = lightness + chroma * (part - 0.5f);
		}
	}

	/* How much a color looks like skin, from 0 to 1. */
	static inline float GetSkinPart(float red, float green, float blue)
	{
		float cb = 128.0f - 0.1687f * red - 0.3313f * green + 0.5f * blue;
		float cr = 128.0f + 0.5f * red - 0.4187f * green - 0.0813f * blue;
		return SmoothStep(130.0f, 140.0f, cr) * (1.0f - SmoothStep(172.0f, 184.0f, cr)) * SmoothStep(72.0f, 84.0f, cb) * (1.0f - SmoothStep(124.0f, 132.0f, cb));
	}

	static inline float BlendChannel(BlendMode mode, float below, float above)
	{
		switch (mode)
		{
			case BlendMode::Darken: return std::min(below, above);
			case BlendMode::Multiply: return below * above;
			case BlendMode::ColorBurn: return above <= 0.0f ? (below >= 1.0f ? 1.0f : 0.0f) : 1.0f - std::min(1.0f, (1.0f - below) / above);
			case BlendMode::Lighten: return std::max(below, above);
			case BlendMode::Screen: return below + above - below * above;
			case BlendMode::ColorDodge: return above >= 1.0f ? (below <= 0.0f ? 0.0f : 1.0f) : std::min(1.0f, below / (1.0f - above));
			case BlendMode::Overlay: return below < 0.5f ? 2.0f * below * above : 1.0f - 2.0f * (1.0f - below) * (1.0f - above);
			case BlendMode::SoftLight: return (1.0f - 2.0f * above) * below * below + 2.0f * above * below;
			case BlendMode::HardLight: return above < 0.5f ? 2.0f * below * above : 1.0f - 2.0f * (1.0f - below) * (1.0f - above);
			case BlendMode::Difference: return std::fabs(below - above);
			default: return above;
		}
	}
}




void QuickCut::BlurChannels(std::vector<BYTE>& pixels, int width, int height, int channels, int radius)
{
	if (radius < 1 || width < 2 || height < 2)
		return;

	std::vector<BYTE> passed(pixels.size());
	for (int pass = 0; pass < 2; pass++)
	{
		const BYTE* source = pixels.data();
		BYTE* target = passed.data();
		int reach = std::min(radius, width - 1);
		ForEachRow(height, [=](int first, int last)
		{
			int divisor = reach * 2 + 1;
			for (int y = first; y < last; y++)
			{
				const BYTE* from = source + (size_t)y * width * channels;
				BYTE* to = target + (size_t)y * width * channels;
				for (int channel = 0; channel < channels; channel++)
				{
					int sum = from[channel] * (reach + 1);
					for (int x = 1; x <= reach; x++)
						sum += from[x * channels + channel];
					for (int x = 0; x < width; x++)
					{
						to[x * channels + channel] = (BYTE)(sum / divisor);
						sum += from[std::min(width - 1, x + reach + 1) * channels + channel] - from[std::max(0, x - reach) * channels + channel];
					}
				}
			}
		});

		source = passed.data();
		target = pixels.data();
		reach = std::min(radius, height - 1);
		int rowBytes = width * channels;
		ForEachRow(rowBytes, [=](int first, int last)
		{
			int divisor = reach * 2 + 1;
			std::vector<int> sums((size_t)(last - first));
			int* sum = sums.data();
			for (int y = -reach; y <= reach; y++)
			{
				const BYTE* row = source + (size_t)std::max(0, y) * rowBytes;
				for (int x = first; x < last; x++)
					sum[x - first] += row[x];
			}
			for (int y = 0; y < height; y++)
			{
				BYTE* to = target + (size_t)y * rowBytes;
				const BYTE* added = source + (size_t)std::min(height - 1, y + reach + 1) * rowBytes;
				const BYTE* removed = source + (size_t)std::max(0, y - reach) * rowBytes;
				for (int x = first; x < last; x++)
				{
					to[x] = (BYTE)(sum[x - first] / divisor);
					sum[x - first] += added[x] - removed[x];
				}
			}
		});
	}
}




namespace
{
	/* A few threads that stay alive: the picture is gone through row by row many times for every frame. */
	class RowPool
	{
	private:
		std::mutex callMutex;
		std::mutex mutex;
		std::condition_variable wake;
		std::condition_variable finished;
		const std::function<void(int, int)>* process = nullptr;
		int rowCount = 0;
		int parts = 0;
		int next = 0;
		int active = 0;
		bool isStopping = false;
		std::vector<std::thread> workers;

		void Work()
		{
			for (;;)
			{
				int index = 0;
				{
					std::unique_lock<std::mutex> lock(mutex);
					wake.wait(lock, [this]() { return isStopping || (process != nullptr && next < parts); });
					if (isStopping)
						return;
					index = next++;
					active++;
				}
				(*process)((int)((long long)rowCount * index / parts), (int)((long long)rowCount * (index + 1) / parts));
				{
					std::lock_guard<std::mutex> lock(mutex);
					active--;
					if (active == 0 && next >= parts)
						finished.notify_all();
				}
			}
		}

	public:
		RowPool()
		{
			int count = std::max(1, std::min(8, (int)std::thread::hardware_concurrency()));
			for (int i = 1; i < count; i++)
				workers.emplace_back([this]() { Work(); });
		}

		void Run(int count, int rows, const std::function<void(int, int)>& work)
		{
			if (count <= 1)
			{
				work(0, rows);
				return;
			}

			std::lock_guard<std::mutex> callLock(callMutex);
			{
				std::lock_guard<std::mutex> lock(mutex);
				process = &work;
				rowCount = rows;
				parts = count;
				next = 0;
				active = 0;
			}
			wake.notify_all();
			for (;;)
			{
				int index = -1;
				{
					std::unique_lock<std::mutex> lock(mutex);
					if (next < parts)
					{
						index = next++;
						active++;
					}
					else
					{
						finished.wait(lock, [this]() { return next >= parts && active == 0; });
						break;
					}
				}
				work((int)((long long)rows * index / parts), (int)((long long)rows * (index + 1) / parts));
				{
					std::lock_guard<std::mutex> lock(mutex);
					active--;
					if (active == 0 && next >= parts)
						finished.notify_all();
				}
			}
			{
				std::lock_guard<std::mutex> lock(mutex);
				process = nullptr;
			}
		}
	};

	RowPool& GetRowPool()
	{
		static RowPool* pool = new RowPool();
		return *pool;
	}
}

void QuickCut::ForEachRow(int rowCount, const std::function<void(int, int)>& process)
{
	static const int coreCount = std::max(1, std::min(8, (int)std::thread::hardware_concurrency()));
	int parts = std::min(coreCount, rowCount / 32);
	if (parts <= 1)
	{
		process(0, rowCount);
		return;
	}

	GetRowPool().Run(parts, rowCount, process);
}




/* The darkest and brightest parts of every color channel become black and white, half of the way per channel so a wanted tone isn't lost. */
QuickCut::ColorBalance QuickCut::FindAutoBalance(int width, int height, const std::vector<BYTE>& pixels)
{
	ColorBalance balance;
	size_t count = (size_t)width * height;
	if (count == 0 || pixels.size() < count * 4)
		return balance;

	std::vector<size_t> counts(3 * 256, 0);
	for (size_t i = 0; i < count; i++)
	{
		for (int channel = 0; channel < 3; channel++)
			counts[(size_t)channel * 256 + pixels[i * 4 + 2 - channel]]++;
	}

	float lows[3] = {};
	float highs[3] = {};
	for (int channel = 0; channel < 3; channel++)
	{
		size_t limit = count / 100;
		size_t sum = 0;
		int low = 0;
		while (low < 255 && (sum += counts[(size_t)channel * 256 + low]) <= limit)
			low++;
		sum = 0;
		int high = 255;
		while (high > 0 && (sum += counts[(size_t)channel * 256 + high]) <= limit)
			high--;
		lows[channel] = low / 255.0f;
		highs[channel] = high / 255.0f;
	}

	float commonLow = std::min(lows[0], std::min(lows[1], lows[2]));
	float commonHigh = std::max(highs[0], std::max(highs[1], highs[2]));
	for (int channel = 0; channel < 3; channel++)
	{
		float low = std::min(0.25f, (lows[channel] + commonLow) * 0.5f);
		float high = std::max(0.35f, (highs[channel] + commonHigh) * 0.5f);
		balance.gains[channel] = std::min(2.2f, 0.97f / std::max(0.05f, high - low));
		balance.offsets[channel] = 0.01f - low * balance.gains[channel];
	}

	return balance;
}

/* The same average color and contrast in every channel as in the other picture. */
QuickCut::ColorBalance QuickCut::FindMatchBalance(const std::vector<BYTE>& pixels, const std::vector<BYTE>& reference)
{
	auto measure = [](const std::vector<BYTE>& picture, float means[3], float deviations[3])
	{
		size_t count = std::max((size_t)1, picture.size() / 4);
		for (int channel = 0; channel < 3; channel++)
		{
			double sum = 0.0;
			double squares = 0.0;
			for (size_t i = 0; i + 3 < picture.size(); i += 4)
			{
				double value = picture[i + 2 - channel] / 255.0;
				sum += value;
				squares += value * value;
			}
			means[channel] = (float)(sum / count);
			deviations[channel] = (float)std::sqrt(std::max(0.0, squares / count - (sum / count) * (sum / count)));
		}
	};

	float means[3] = {};
	float deviations[3] = {};
	float wantedMeans[3] = {};
	float wantedDeviations[3] = {};
	measure(pixels, means, deviations);
	measure(reference, wantedMeans, wantedDeviations);

	ColorBalance balance;
	for (int channel = 0; channel < 3; channel++)
	{
		balance.gains[channel] = std::max(0.4f, std::min(2.5f, wantedDeviations[channel] / std::max(0.02f, deviations[channel])));
		balance.offsets[channel] = wantedMeans[channel] - means[channel] * balance.gains[channel];
	}
	return balance;
}




void QuickCut::ClipRenderer::UpdateColorGrid(const ClipSettings& settings, double seconds, const ColorMatrix* lookMatrix)
{
	std::vector<float> key;
	if (lookMatrix != nullptr)
	{
		/* A look of the clip comes before its own colors, as it did in the decoder's filter before. */
		for (int row = 0; row < 3; row++)
		{
			for (int column = 0; column < 4; column++)
				key.push_back(lookMatrix->values[row][column]);
		}
	}
	auto get = [&](ClipProperty property, bool isUsed) { float value = isUsed ? settings.Get(property, seconds) : 0.0f; key.push_back(value); return value; };
	float autoStrength = get(ClipProperty::AutoStrength, settings.isAutoColored) / 100.0f;
	float matchStrength = get(ClipProperty::MatchStrength, settings.isMatched) / 100.0f;
	float lutStrength = get(ClipProperty::LutStrength, settings.isLutUsed && settings.lut != nullptr) / 100.0f;
	float temperature = get(ClipProperty::Temperature, settings.isAdjusted) / 100.0f;
	float tint = get(ClipProperty::Tint, settings.isAdjusted) / 100.0f;
	float saturation = get(ClipProperty::Saturation, settings.isAdjusted) / 100.0f;
	float exposure = get(ClipProperty::Exposure, settings.isAdjusted) / 100.0f;
	float contrast = get(ClipProperty::Contrast, settings.isAdjusted) / 100.0f;
	float highlights = get(ClipProperty::Highlights, settings.isAdjusted) / 100.0f;
	float shadows = get(ClipProperty::Shadows, settings.isAdjusted) / 100.0f;
	float whites = get(ClipProperty::Whites, settings.isAdjusted) / 100.0f;
	float blacks = get(ClipProperty::Blacks, settings.isAdjusted) / 100.0f;
	float brilliance = get(ClipProperty::Brilliance, settings.isAdjusted) / 100.0f;
	float fade = get(ClipProperty::Fade, settings.isAdjusted) / 100.0f;
	float colors[24] = {};
	bool hasColors = false;
	for (int i = 0; i < 24; i++)
	{
		colors[i] = get((ClipProperty)((int)ClipProperty::HueFirst + i), settings.isHslUsed) / 100.0f;
		hasColors = hasColors || std::fabs(colors[i]) > 0.001f;
	}
	key.push_back(settings.isSkinProtected ? 1.0f : 0.0f);
	for (int i = 0; i < 3; i++)
	{
		key.insert(key.end(), { settings.autoBalance.gains[i], settings.autoBalance.offsets[i], settings.matchBalance.gains[i], settings.matchBalance.offsets[i] });
	}
	for (const CurvePoints& curve : settings.curves)
	{
		key.push_back(-1.0f);
		for (const std::pair<float, float>& point : curve)
		{
			if (settings.areCurvesUsed)
				key.insert(key.end(), { point.first, point.second });
		}
	}

	const ColorLut* lut = lutStrength > 0.0f ? settings.lut.get() : nullptr;
	if (key == colorKey && lut == colorLut && colorGrid.empty() == false)
		return;

	colorKey = key;
	colorLut = lut;
	colorGrid.resize((size_t)gridSize * gridSize * gridSize * 3);


	/* The curves are looked up in tables, calculating them for every color would take too long. */
	const int tableSize = 1024;
	std::vector<float> tables[4];
	for (int i = 0; i < 4; i++)
	{
		if (settings.areCurvesUsed == false || settings.curves[i].empty())
			continue;

		for (int j = 0; j <= tableSize; j++)
			tables[i].push_back(Clamp01(GetCurveValue(settings.curves[i], (float)j / tableSize)));
	}
	auto lookUp = [&tables](int table, float value)
	{
		return tables[table].empty() ? value : tables[table][(size_t)(Clamp01(value) * tableSize + 0.5f)];
	};

	float gain = std::pow(2.0f, exposure * 1.5f);
	float slope = 1.0f + contrast * (contrast > 0.0f ? 0.8f : 0.6f);
	float warmth = temperature * 0.22f;
	float shift = tint * 0.16f;
	float gains[3] = { gain * (1.0f + warmth + shift * 0.5f), gain * (1.0f - shift), gain * (1.0f - warmth + shift * 0.5f) };
	auto bump = [](float value, float center, float width) { float distance = (value - center) / width; return std::exp(-distance * distance); };

	ForEachRow(gridSize * 32, [&](int firstRow, int lastRow)
	{
		for (int blue = firstRow / 32; blue < lastRow / 32; blue++)
		{
			for (int green = 0; green < gridSize; green++)
			{
				for (int red = 0; red < gridSize; red++)
				{
					float color[3] = { red / (gridSize - 1.0f), green / (gridSize - 1.0f), blue / (gridSize - 1.0f) };
					if (lookMatrix != nullptr)
					{
						float before[3] = { color[0], color[1], color[2] };
						for (int i = 0; i < 3; i++)
							color[i] = Clamp01(lookMatrix->values[i][0] * before[0] + lookMatrix->values[i][1] * before[1] + lookMatrix->values[i][2] * before[2] + lookMatrix->values[i][3]);
					}
					for (int i = 0; i < 3; i++)
					{
						color[i] += (Clamp01(color[i] * settings.autoBalance.gains[i] + settings.autoBalance.offsets[i]) - color[i]) * autoStrength;
						color[i] += (Clamp01(color[i] * settings.matchBalance.gains[i] + settings.matchBalance.offsets[i]) - color[i]) * matchStrength;

						float value = Clamp01((color[i] * gains[i] - 0.5f) * slope + 0.5f);
						value += shadows * 0.16f * bump(value, 0.25f, 0.2f) + highlights * 0.16f * bump(value, 0.75f, 0.2f);
						value += whites * 0.2f * value * value * value + blacks * 0.2f * (1.0f - value) * (1.0f - value) * (1.0f - value);
						value += brilliance * (0.13f * bump(value, 0.3f, 0.25f) - 0.05f * bump(value, 0.85f, 0.15f));
						color[i] = Clamp01(value + (0.14f + value * 0.74f - value) * fade);
					}

					float gray = 0.2126f * color[0] + 0.7152f * color[1] + 0.0722f * color[2];
					for (float& value : color)
						value = Clamp01(gray + (value - gray) * (1.0f + saturation));

					if (hasColors)
					{
						/* Every hue lies between two of the eight colors and gets a share of the changes of both. */
						static const float hues[9] = { 0.0f, 30.0f, 60.0f, 120.0f, 180.0f, 225.0f, 270.0f, 315.0f, 360.0f };
						float hue = 0.0f;
						float colorfulness = 0.0f;
						float lightness = 0.0f;
						ToHsl(color, hue, colorfulness, lightness);
						int index = 0;
						while (index < 7 && hue >= hues[index + 1])
							index++;
						float part = Clamp01((hue - hues[index]) / (hues[index + 1] - hues[index]));
						int next = (index + 1) % 8;
						float amount = SmoothStep(0.02f, 0.25f, colorfulness);
						hue += (colors[index] * (1.0f - part) + colors[next] * part) * 30.0f * amount;
						colorfulness = Clamp01(colorfulness * (1.0f + (colors[8 + index] * (1.0f - part) + colors[8 + next] * part)));
						lightness = Clamp01(lightness + (colors[16 + index] * (1.0f - part) + colors[16 + next] * part) * 0.3f * amount);
						FromHsl(std::fmod(hue + 360.0f, 360.0f), colorfulness, lightness, color);
					}

					for (int i = 0; i < 3; i++)
						color[i] = Clamp01(lookUp(i + 1, lookUp(0, color[i])));

					if (lut != nullptr)
					{
						float result[3] = {};
						float position[3] = {};
						int base[3] = {};
						for (int i = 0; i < 3; i++)
						{
							position[i] = color[i] * (lut->size - 1);
							base[i] = std::min(lut->size - 2, (int)position[i]);
							position[i] -= base[i];
						}
						for (int corner = 0; corner < 8; corner++)
						{
							float weight = (corner & 1 ? position[0] : 1.0f - position[0]) * (corner & 2 ? position[1] : 1.0f - position[1]) * (corner & 4 ? position[2] : 1.0f - position[2]);
							size_t entry = (((size_t)(base[2] + (corner >> 2 & 1)) * lut->size + base[1] + (corner >> 1 & 1)) * lut->size + base[0] + (corner & 1)) * 3;
							for (int i = 0; i < 3; i++)
								result[i] += lut->values[entry + i] * weight;
						}

						float strength = lutStrength;
						if (settings.isSkinProtected)
							strength *= 1.0f - 0.7f * GetSkinPart(color[0] * 255.0f, color[1] * 255.0f, color[2] * 255.0f);
						for (int i = 0; i < 3; i++)
							color[i] += (Clamp01(result[i]) - color[i]) * strength;
					}

					float* target = &colorGrid[(((size_t)blue * gridSize + green) * gridSize + red) * 3];
					for (int i = 0; i < 3; i++)
						target[i] = color[i] * 255.0f;
				}
			}
		}
	});
}

/* Every color lies in one of six pyramids of its cell, so four points of the grid are enough. Colors that don't change stay exact. */
void QuickCut::ClipRenderer::ApplyColorGrid(BYTE* pixels, int width, int height) const
{
	int bases[256] = {};
	float parts[256] = {};
	for (int i = 0; i < 256; i++)
	{
		float position = i * (gridSize - 1) / 255.0f;
		bases[i] = std::min(gridSize - 2, (int)position);
		parts[i] = position - bases[i];
	}

	const float* grid = colorGrid.data();
	const int redStep = 3;
	const int greenStep = gridSize * 3;
	const int blueStep = gridSize * gridSize * 3;
	ForEachRow(height, [&](int first, int last)
	{
		for (BYTE* pixel = pixels + (size_t)first * width * 4; pixel < pixels + (size_t)last * width * 4; pixel += 4)
		{
			float red = parts[pixel[2]];
			float green = parts[pixel[1]];
			float blue = parts[pixel[0]];
			const float* corner = grid + bases[pixel[2]] * redStep + bases[pixel[1]] * greenStep + bases[pixel[0]] * blueStep;
			const float* end = corner + redStep + greenStep + blueStep;
			int firstStep = 0;
			int secondStep = 0;
			float high = 0.0f;
			float middle = 0.0f;
			float low = 0.0f;
			if (red >= green)
			{
				if (green >= blue) { firstStep = redStep; secondStep = redStep + greenStep; high = red; middle = green; low = blue; }
				else if (red >= blue) { firstStep = redStep; secondStep = redStep + blueStep; high = red; middle = blue; low = green; }
				else { firstStep = blueStep; secondStep = blueStep + redStep; high = blue; middle = red; low = green; }
			}
			else
			{
				if (red >= blue) { firstStep = greenStep; secondStep = greenStep + redStep; high = green; middle = red; low = blue; }
				else if (green >= blue) { firstStep = greenStep; secondStep = greenStep + blueStep; high = green; middle = blue; low = red; }
				else { firstStep = blueStep; secondStep = blueStep + greenStep; high = blue; middle = green; low = red; }
			}

			for (int i = 0; i < 3; i++)
			{
				float value = corner[i] * (1.0f - high) + corner[firstStep + i] * (high - middle) + corner[secondStep + i] * (middle - low) + end[i] * low;
				pixel[2 - i] = (BYTE)(value + 0.5f);
			}
		}
	});
}

/* Sharpness, clarity, grain and vignette look at more than one pixel, so they aren't a part of the grid. */
void QuickCut::ClipRenderer::ApplyDetails(const ClipSettings& settings, double seconds, int width, int height, unsigned int seed)
{
	if (settings.isAdjusted == false)
		return;

	float unit = std::min(width, height) / 1080.0f;
	float sharpness = settings.Get(ClipProperty::Sharpness, seconds) / 100.0f;
	float clarity = settings.Get(ClipProperty::Clarity, seconds) / 100.0f;
	float grain = settings.Get(ClipProperty::Grain, seconds) / 100.0f;
	float vignette = settings.Get(ClipProperty::Vignette, seconds) / 100.0f;
	if (sharpness < -0.004f)
		BlurChannels(changed, width, height, 4, std::max(1, (int)std::lround(-sharpness * 9.0f * unit)));

	BYTE* pixels = changed.data();
	auto addDetail = [&](int radius, float amount, bool isForMiddle)
	{
		plane.resize((size_t)width * height);
		BYTE* lumas = plane.data();
		ForEachRow(height, [=](int first, int last)
		{
			for (size_t i = (size_t)first * width; i < (size_t)last * width; i++)
				lumas[i] = (BYTE)Luma(pixels + i * 4);
		});
		blurred = plane;
		BlurChannels(blurred, width, height, 1, radius);
		const BYTE* soft = blurred.data();
		ForEachRow(height, [=](int first, int last)
		{
			for (size_t i = (size_t)first * width; i < (size_t)last * width; i++)
			{
				float luma = lumas[i];
				float detail = (luma - soft[i]) * amount;
				if (isForMiddle)
					detail *= 1.0f - std::fabs(luma - 128.0f) / 160.0f;
				for (int channel = 0; channel < 3; channel++)
					pixels[i * 4 + channel] = ToByte(pixels[i * 4 + channel] + detail);
			}
		});
	};
	if (clarity > 0.004f)
		addDetail(std::max(2, (int)std::lround(28.0f * unit)), clarity * 0.9f, true);
	if (sharpness > 0.004f)
		addDetail(std::max(1, (int)std::lround(1.6f * unit)), sharpness * 2.2f, false);

	if (std::fabs(vignette) < 0.004f && grain < 0.004f)
		return;

	float centerX = width * 0.5f;
	float centerY = height * 0.5f;
	float diagonal = centerX * centerX + centerY * centerY;
	int grainSize = std::max(1, (int)std::lround(1.4f * unit));
	ForEachRow(height, [=](int first, int last)
	{
		for (int y = first; y < last; y++)
		{
			for (int x = 0; x < width; x++)
			{
				BYTE* pixel = pixels + ((size_t)y * width + x) * 4;
				float distance = ((x - centerX) * (x - centerX) + (y - centerY) * (y - centerY)) / diagonal;
				float shade = distance * distance * (3.0f - 2.0f * distance);
				float noise = 0.0f;
				if (grain > 0.004f)
					noise = ((float)(Hash((unsigned int)(x / grainSize) + (unsigned int)(y / grainSize) * 8191u + seed * 131071u) & 0xFFu) / 127.5f - 1.0f) * grain * 34.0f;
				for (int channel = 0; channel < 3; channel++)
				{
					float value = pixel[channel];
					value = vignette > 0.0f ? value * (1.0f - vignette * 0.95f * shade) : value + (255.0f - value) * -vignette * 0.85f * shade;
					pixel[channel] = ToByte(value + noise);
				}
			}
		}
	});
}

void QuickCut::ClipRenderer::ApplyColors(const ClipSettings& settings, double seconds, int width, int height, unsigned int seed)
{
	if (settings.ChangesColors() == false)
		return;

	bool isMaskUsed = settings.isColorMasked && settings.colorMask.IsUsed();
	changed = picture;
	UpdateColorGrid(settings, seconds);
	ApplyColorGrid(changed.data(), width, height);
	ApplyDetails(settings, seconds, width, height, seed);
	if (isMaskUsed == false)
	{
		picture.swap(changed);
		return;
	}

	const BYTE* mask = UpdateMask(colorMask, settings.colorMask, settings, ClipProperty::ColorMaskX, seconds, width, height).data();
	const BYTE* from = changed.data();
	BYTE* to = picture.data();
	ForEachRow(height, [=](int first, int last)
	{
		for (size_t i = (size_t)first * width; i < (size_t)last * width; i++)
		{
			int part = mask[i] + (mask[i] >> 7);
			for (int channel = 0; channel < 3; channel++)
				to[i * 4 + channel] = (BYTE)(to[i * 4 + channel] + ((from[i * 4 + channel] - to[i * 4 + channel]) * part >> 8));
		}
	});
}

/* Skin is found by its color. Small differences are smoothed away, edges stay. */
void QuickCut::ClipRenderer::ApplyRetouch(const ClipSettings& settings, double seconds, int width, int height)
{
	float smoothing = settings.isRetouched ? settings.Get(ClipProperty::SkinSmoothing, seconds) / 100.0f : 0.0f;
	float brightness = settings.isRetouched ? settings.Get(ClipProperty::SkinBrightness, seconds) / 100.0f : 0.0f;
	float warmth = settings.isRetouched ? settings.Get(ClipProperty::SkinWarmth, seconds) / 100.0f : 0.0f;
	if (smoothing < 0.004f && brightness < 0.004f && std::fabs(warmth) < 0.004f)
		return;

	changed = picture;
	BlurChannels(changed, width, height, 4, std::max(1, (int)std::lround(7.0f * std::min(width, height) / 1080.0f)));
	const BYTE* soft = changed.data();
	BYTE* pixels = picture.data();
	ForEachRow(height, [=](int first, int last)
	{
		for (size_t i = (size_t)first * width; i < (size_t)last * width; i++)
		{
			BYTE* pixel = pixels + i * 4;
			const BYTE* around = soft + i * 4;
			float skin = GetSkinPart(around[2], around[1], around[0]);
			if (skin <= 0.0f)
				continue;

			float part = skin * smoothing * (1.0f - SmoothStep(14.0f, 42.0f, std::fabs(Luma(pixel) - Luma(around))));
			for (int channel = 0; channel < 3; channel++)
			{
				float value = pixel[channel] + (around[channel] - pixel[channel]) * part;
				value += (255.0f - value) * brightness * 0.28f * skin;
				value += (channel == 2 ? 16.0f : channel == 0 ? -16.0f : 2.0f) * warmth * skin;
				pixel[channel] = ToByte(value);
			}
		}
	});
}

/* Everything with nearly the key's color disappears, whatever its brightness. */
bool QuickCut::ClipRenderer::ApplyKey(const ClipSettings& settings, double seconds, int width, int height)
{
	if (settings.isKeyed == false)
		return false;

	float red = settings.keyColor.R();
	float green = settings.keyColor.G();
	float blue = settings.keyColor.B();
	float keyCb = -0.1687f * red - 0.3313f * green + 0.5f * blue;
	float keyCr = 0.5f * red - 0.4187f * green - 0.0813f * blue;
	float keyLuma = std::max(1.0f, 0.2126f * red + 0.7152f * green + 0.0722f * blue);
	float inner = settings.Get(ClipProperty::KeyStrength, seconds) * 1.3f;
	float outer = inner * 1.35f + 8.0f;
	float shadow = settings.Get(ClipProperty::KeyShadow, seconds) / 100.0f;
	int strongest = green >= red && green >= blue ? 1 : blue >= red ? 0 : 2;
	bool isColorful = std::hypot(keyCb, keyCr) > 20.0f;
	BYTE* pixels = picture.data();
	ForEachRow(height, [=](int first, int last)
	{
		for (size_t i = (size_t)first * width; i < (size_t)last * width; i++)
		{
			BYTE* pixel = pixels + i * 4;
			float cb = -0.1687f * pixel[2] - 0.3313f * pixel[1] + 0.5f * pixel[0];
			float cr = 0.5f * pixel[2] - 0.4187f * pixel[1] - 0.0813f * pixel[0];
			float distance = std::hypot(cb - keyCb, cr - keyCr);
			if (distance >= outer * 2.0f)
				continue;

			float part = SmoothStep(inner, outer, distance);
			float luma = Luma(pixel);

			/* The key shines on what's in front of it, so its strongest channel is held back near the edges. */
			if (isColorful)
			{
				int other = std::max(pixel[(strongest + 1) % 3], pixel[(strongest + 2) % 3]);
				if (pixel[strongest] > other)
					pixel[strongest] = (BYTE)(other + (pixel[strongest] - other) * SmoothStep(outer, outer * 2.0f, distance));
			}

			/* Darker places of the key are a shadow that can fall on the new background. */
			float dark = shadow * SmoothStep(0.05f, 0.8f, 1.0f - luma / keyLuma) * (1.0f - part);
			if (dark > part)
			{
				pixel[0] = pixel[1] = pixel[2] = 0;
				part = dark;
			}
			pixel[3] = (BYTE)(pixel[3] * part + 0.5f);
		}
	});
	return true;
}




void QuickCut::AddMaskPath(MaskShape shape, const std::wstring& text, float rounding, const Gdiplus::RectF& bounds, Gdiplus::GraphicsPath& path)
{
	float x = bounds.X;
	float y = bounds.Y;
	float width = std::max(1.0f, bounds.Width);
	float height = std::max(1.0f, bounds.Height);
	switch (shape)
	{
		case MaskShape::Circle:
			path.AddEllipse(x, y, width, height);
			return;

		case MaskShape::Star:
		{
			Gdiplus::PointF points[10];
			for (int i = 0; i < 10; i++)
			{
				float radius = i % 2 == 0 ? 0.5f : 0.2f;
				float angle = (i * 36.0f - 90.0f) * 3.14159265f / 180.0f;
				points[i] = Gdiplus::PointF(x + width * (0.5f + std::cos(angle) * radius), y + height * (0.5f + std::sin(angle) * radius));
			}
			path.AddPolygon(points, 10);
			return;
		}

		case MaskShape::Heart:
			path.AddBezier(x + width * 0.5f, y + height * 0.27f, x + width * 0.4f, y - height * 0.06f, x, y + height * 0.02f, x, y + height * 0.35f);
			path.AddBezier(x, y + height * 0.35f, x, y + height * 0.62f, x + width * 0.3f, y + height * 0.78f, x + width * 0.5f, y + height);
			path.AddBezier(x + width * 0.5f, y + height, x + width * 0.7f, y + height * 0.78f, x + width, y + height * 0.62f, x + width, y + height * 0.35f);
			path.AddBezier(x + width, y + height * 0.35f, x + width, y + height * 0.02f, x + width * 0.6f, y - height * 0.06f, x + width * 0.5f, y + height * 0.27f);
			path.CloseFigure();
			return;

		case MaskShape::Text:
		{
			/* The text is stretched to fill the rectangle. */
			Gdiplus::GraphicsPath letters;
			Gdiplus::FontFamily arial(L"Arial");
			Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
			format.SetAlignment(Gdiplus::StringAlignmentCenter);
			letters.AddString(text.empty() ? L" " : text.c_str(), -1, arial.IsAvailable() ? &arial : Gdiplus::FontFamily::GenericSansSerif(), Gdiplus::FontStyleBold, 100.0f, Gdiplus::PointF(0.0f, 0.0f), &format);
			Gdiplus::RectF size;
			letters.GetBounds(&size);
			if (size.Width < 1.0f || size.Height < 1.0f)
				return;

			Gdiplus::Matrix matrix(width / size.Width, 0.0f, 0.0f, height / size.Height, x - size.X * width / size.Width, y - size.Y * height / size.Height);
			letters.Transform(&matrix);
			path.AddPath(&letters, FALSE);
			return;
		}

		default:
		{
			float radius = shape == MaskShape::Rectangle ? std::min(width, height) * 0.5f * Clamp01(rounding) : 0.0f;
			if (radius < 0.5f)
			{
				path.AddRectangle(bounds);
				return;
			}
			path.AddArc(x, y, radius * 2.0f, radius * 2.0f, 180.0f, 90.0f);
			path.AddArc(x + width - radius * 2.0f, y, radius * 2.0f, radius * 2.0f, 270.0f, 90.0f);
			path.AddArc(x + width - radius * 2.0f, y + height - radius * 2.0f, radius * 2.0f, radius * 2.0f, 0.0f, 90.0f);
			path.AddArc(x, y + height - radius * 2.0f, radius * 2.0f, radius * 2.0f, 90.0f, 90.0f);
			path.CloseFigure();
			return;
		}
	}
}

/* Widths and heights of masks are parts of the picture's height, positions are measured from its middle. */
const std::vector<BYTE>& QuickCut::ClipRenderer::UpdateMask(MaskPlane& mask, const MaskSettings& settings, const ClipSettings& values, ClipProperty first, double seconds, int width, int height)
{
	std::vector<float> key = { (float)settings.shape, settings.isInverted ? 1.0f : 0.0f, (float)width, (float)height };
	float numbers[7] = {};
	for (int i = 0; i < 7; i++)
	{
		numbers[i] = values.Get((ClipProperty)((int)first + i), seconds);
		key.push_back(numbers[i]);
	}
	if (key == mask.key && settings.text == mask.text && settings.strokes == mask.strokes && mask.pixels.size() == (size_t)width * height)
		return mask.pixels;

	mask.key = key;
	mask.text = settings.text;
	mask.strokes = settings.strokes;
	mask.pixels.assign((size_t)width * height, 0);

	std::vector<BYTE> canvas((size_t)width * height * 4, 0);
	{
		Gdiplus::Bitmap bitmap(width, height, width * 4, PixelFormat32bppRGB, canvas.data());
		Gdiplus::Graphics graphics(&bitmap);
		graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		graphics.TranslateTransform(width * (0.5f + numbers[0] / 100.0f), height * (0.5f + numbers[1] / 100.0f));
		graphics.RotateTransform(numbers[4]);

		float maskWidth = numbers[2] / 100.0f * height;
		float maskHeight = numbers[3] / 100.0f * height;
		float reach = (float)(width + height) * 3.0f;
		Gdiplus::RectF bounds(-maskWidth * 0.5f, -maskHeight * 0.5f, maskWidth, maskHeight);
		if (settings.shape == MaskShape::Split)
			bounds = Gdiplus::RectF(-reach, 0.0f, reach * 2.0f, reach);
		else if (settings.shape == MaskShape::Filmstrip)
			bounds = Gdiplus::RectF(-reach, -maskHeight * 0.5f, reach * 2.0f, maskHeight);

		if (settings.shape == MaskShape::Brush && settings.strokes != nullptr)
			PaintBrushStrokes(graphics, *settings.strokes, (float)width, (float)height);
		else if (settings.shape != MaskShape::Brush)
		{
			Gdiplus::GraphicsPath path;
			AddMaskPath(settings.shape, settings.text, numbers[6] / 100.0f, bounds, path);
			Gdiplus::SolidBrush white(Gdiplus::Color(255, 255, 255, 255));
			graphics.FillPath(&white, &path);
		}
		graphics.Flush();
	}
	for (size_t i = 0; i < mask.pixels.size(); i++)
		mask.pixels[i] = canvas[i * 4];

	BlurChannels(mask.pixels, width, height, 1, (int)std::lround(numbers[5] / 100.0f * height * 0.14f));
	if (settings.isInverted)
	{
		for (BYTE& value : mask.pixels)
			value = (BYTE)(255 - value);
	}
	return mask.pixels;
}




void QuickCut::ClipRenderer::PaintBackground(const ClipSettings& settings, const std::vector<BYTE>& source, int sourceWidth, int sourceHeight, int width, int height, std::vector<BYTE>& canvas)
{
	if (settings.background != ClipBackground::Blur)
	{
		Color color = settings.backgroundColor;
		BYTE bytes[4] = { (BYTE)color.B(), (BYTE)color.G(), (BYTE)color.R(), 255 };
		unsigned int pixel = 0;
		std::memcpy(&pixel, bytes, 4);
		std::fill((unsigned int*)canvas.data(), (unsigned int*)canvas.data() + (size_t)width * height, pixel);
		return;
	}

	/* A small picture is blurred, enlarging it makes it even softer. */
	int smallWidth = std::max(2, width / 10);
	int smallHeight = std::max(2, height / 10);
	std::vector<BYTE> reduced((size_t)smallWidth * smallHeight * 4);
	float scale = std::min((float)sourceWidth / smallWidth, (float)sourceHeight / smallHeight);
	for (int y = 0; y < smallHeight; y++)
	{
		for (int x = 0; x < smallWidth; x++)
		{
			int sourceX = std::max(0, std::min(sourceWidth - 1, (int)(sourceWidth * 0.5f + (x + 0.5f - smallWidth * 0.5f) * scale)));
			int sourceY = std::max(0, std::min(sourceHeight - 1, (int)(sourceHeight * 0.5f + (y + 0.5f - smallHeight * 0.5f) * scale)));
			std::memcpy(&reduced[((size_t)y * smallWidth + x) * 4], &source[((size_t)sourceY * sourceWidth + sourceX) * 4], 4);
		}
	}
	BlurChannels(reduced, smallWidth, smallHeight, 4, std::max(2, smallHeight / 14));

	const BYTE* from = reduced.data();
	BYTE* to = canvas.data();
	ForEachRow(height, [=](int first, int last)
	{
		for (int y = first; y < last; y++)
		{
			float sourceY = std::max(0.0f, std::min(smallHeight - 1.001f, (y + 0.5f) * smallHeight / height - 0.5f));
			int row = (int)sourceY;
			float partY = sourceY - row;
			for (int x = 0; x < width; x++)
			{
				float sourceX = std::max(0.0f, std::min(smallWidth - 1.001f, (x + 0.5f) * smallWidth / width - 0.5f));
				int column = (int)sourceX;
				float partX = sourceX - column;
				const BYTE* corner = from + ((size_t)row * smallWidth + column) * 4;
				BYTE* pixel = to + ((size_t)y * width + x) * 4;
				for (int channel = 0; channel < 3; channel++)
				{
					float top = corner[channel] + (corner[4 + channel] - corner[channel]) * partX;
					float bottom = corner[smallWidth * 4 + channel] + (corner[smallWidth * 4 + 4 + channel] - corner[smallWidth * 4 + channel]) * partX;
					pixel[channel] = (BYTE)((top + (bottom - top) * partY) * 0.72f);
				}
				pixel[3] = 255;
			}
		}
	});
}

/* Goes back from every pixel of the canvas to its place in the picture. Transparent pixels are already multiplied with their alpha. */
void QuickCut::ClipRenderer::PaintPicture(const ClipPlacement& placement, const AnimationState& animation, float opacity, BlendMode mode, bool hasAlpha, int sourceWidth, int sourceHeight, int width, int height, std::vector<BYTE>& canvas, std::vector<BYTE>* covered)
{
	float targetWidth = placement.width * width;
	float targetHeight = placement.height * height;
	if (std::fabs(targetWidth) < 0.5f || std::fabs(targetHeight) < 0.5f || opacity <= 0.002f)
		return;

	/* Small pictures are made from halves, otherwise most pixels would be skipped and the edges flicker. */
	while (std::fabs(targetWidth) < sourceWidth * 0.55f && std::fabs(targetHeight) < sourceHeight * 0.55f && sourceWidth > 8 && sourceHeight > 8)
	{
		int halfWidth = sourceWidth / 2;
		int halfHeight = sourceHeight / 2;
		changed.resize((size_t)halfWidth * halfHeight * 4);
		const BYTE* from = picture.data();
		BYTE* to = changed.data();
		int stride = sourceWidth * 4;
		ForEachRow(halfHeight, [=](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				const BYTE* row = from + (size_t)y * 2 * stride;
				for (int x = 0; x < halfWidth * 4; x++)
				{
					int left = x / 4 * 8 + x % 4;
					to[(size_t)y * halfWidth * 4 + x] = (BYTE)((row[left] + row[left + 4] + row[left + stride] + row[left + stride + 4] + 2) / 4);
				}
			}
		});
		picture.swap(changed);
		sourceWidth = halfWidth;
		sourceHeight = halfHeight;
	}

	float angle = -placement.rotation * 3.14159265f / 180.0f;
	float cosine = std::cos(angle);
	float sine = std::sin(angle);
	float centerX = placement.centerX * width;
	float centerY = placement.centerY * height;
	float scaleX = sourceWidth / targetWidth;
	float scaleY = sourceHeight / targetHeight;
	bool isMovedOnly = std::fabs(sine) < 0.00001f && cosine > 0.0f && std::fabs(scaleX - 1.0f) < 0.0005f && std::fabs(scaleY - 1.0f) < 0.0005f;
	bool isCovering = isMovedOnly && std::fabs(centerX - width * 0.5f) < 0.01f && std::fabs(centerY - height * 0.5f) < 0.01f && sourceWidth == width && sourceHeight == height;
	bool isWiped = animation.wipe < 0.999f;
	if (isCovering && hasAlpha == false && opacity > 0.998f && mode == BlendMode::Normal && isWiped == false && animation.tear <= 0.0f)
	{
		std::memcpy(canvas.data(), picture.data(), (size_t)width * height * 4);
		if (covered != nullptr)
			std::fill_n(covered->data(), (size_t)width * height, (BYTE)255);
		return;
	}

	const BYTE* source = picture.data();
	BYTE* target = canvas.data();
	int strength = (int)std::lround(opacity * 256.0f);
	ForEachRow(height, [=](int first, int last)
	{
		auto fetch = [=](int x, int y) -> const BYTE*
		{
			static const BYTE nothing[4] = {};
			return x < 0 || y < 0 || x >= sourceWidth || y >= sourceHeight ? nothing : source + ((size_t)y * sourceWidth + x) * 4;
		};

		for (int y = first; y < last; y++)
		{
			float tear = 0.0f;
			if (animation.tear > 0.0f)
			{
				unsigned int stripe = Hash((unsigned int)(y * 16 / std::max(1, height)) * 97u + (unsigned int)(animation.seed + 7.0f) * 1013u);
				if (stripe % 3 != 0)
					tear = ((float)(stripe >> 8 & 0xFFu) / 127.5f - 1.0f) * animation.tear * width;
			}

			float dx = 0.5f - centerX + tear;
			float dy = y + 0.5f - centerY;
			float startX = (dx * cosine - dy * sine) * scaleX + sourceWidth * 0.5f - 0.5f;
			float startY = (dx * sine + dy * cosine) * scaleY + sourceHeight * 0.5f - 0.5f;
			float stepX = cosine * scaleX;
			float stepY = sine * scaleY;

			/* Only the part of the row that can hit the picture. */
			float from = 0.0f;
			float to = (float)width;
			auto limit = [&from, &to](float start, float step, float size)
			{
				if (std::fabs(step) < 0.000001f)
				{
					if (start < -1.0f || start > size)
						to = -1.0f;
					return;
				}
				float a = (-1.0f - start) / step;
				float b = (size - start) / step;
				from = std::max(from, std::min(a, b));
				to = std::min(to, std::max(a, b));
			};
			limit(startX, stepX, (float)sourceWidth);
			limit(startY, stepY, (float)sourceHeight);
			int firstX = std::max(0, (int)std::floor(from));
			int lastX = std::min(width, (int)std::ceil(to) + 1);

			BYTE* pixel = target + ((size_t)y * width + std::max(0, firstX)) * 4;
			for (int x = firstX; x < lastX; x++, pixel += 4)
			{
				float sourceX = startX + stepX * x;
				float sourceY = startY + stepY * x;
				if (sourceX <= -1.0f || sourceY <= -1.0f || sourceX >= sourceWidth || sourceY >= sourceHeight)
					continue;

				int column = (int)(sourceX + 1.0f) - 1;
				int row = (int)(sourceY + 1.0f) - 1;
				int partX = (int)((sourceX - column) * 256.0f);
				int partY = (int)((sourceY - row) * 256.0f);
				const BYTE* a = nullptr;
				const BYTE* b = nullptr;
				const BYTE* c = nullptr;
				const BYTE* d = nullptr;
				if (column >= 0 && row >= 0 && column + 1 < sourceWidth && row + 1 < sourceHeight)
				{
					a = source + ((size_t)row * sourceWidth + column) * 4;
					b = a + 4;
					c = a + (size_t)sourceWidth * 4;
					d = c + 4;
				}
				else
				{
					a = fetch(column, row);
					b = fetch(column + 1, row);
					c = fetch(column, row + 1);
					d = fetch(column + 1, row + 1);
				}

				int color[4] = {};
				int weightA = (256 - partX) * (256 - partY);
				int weightB = partX * (256 - partY);
				int weightC = (256 - partX) * partY;
				int weightD = partX * partY;
				for (int channel = 0; channel < 4; channel++)
					color[channel] = (a[channel] * weightA + b[channel] * weightB + c[channel] * weightC + d[channel] * weightD + 32768) >> 16;

				int amount = strength;
				if (isWiped)
				{
					float u = (sourceX + 0.5f) / sourceWidth;
					float v = (sourceY + 0.5f) / sourceHeight;
					float position = u;
					if (animation.wipeShape == 1)
						position = v;
					else if (animation.wipeShape == 2)
						position = std::hypot((u - 0.5f) * sourceWidth, (v - 0.5f) * sourceHeight) / (0.5f * std::hypot((float)sourceWidth, (float)sourceHeight));
					else if (animation.wipeShape == 3)
						position = v * 8.0f - std::floor(v * 8.0f);
					else if (animation.wipeShape == 4)
						position = std::fabs(u - 0.5f) * 2.0f;
					amount = (int)(amount * Clamp01((animation.wipe * 1.04f - position) / 0.04f));
					if (amount <= 0)
						continue;
				}

				if (mode == BlendMode::Normal)
				{
					int cover = 65536 - color[3] * amount * 257 / 256;
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = (BYTE)std::min(255, (color[channel] * amount * 256 + pixel[channel] * cover + 32768) >> 16);
					if (covered != nullptr && color[3] * amount > 256)
						(*covered)[(size_t)y * width + x] = 255;
					continue;
				}

				float alpha = color[3] / 255.0f;
				if (alpha <= 0.0f)
					continue;
				if (covered != nullptr)
					(*covered)[(size_t)y * width + x] = 255;
				float cover = alpha * amount / 256.0f;
				for (int channel = 0; channel < 3; channel++)
				{
					float below = pixel[channel] / 255.0f;
					float mixed = BlendChannel(mode, below, Clamp01(color[channel] / 255.0f / alpha));
					pixel[channel] = ToByte((below + (mixed - below) * cover) * 255.0f);
				}
			}
		}
	});
}

	static bool IsIdentityMatrix(const QuickCut::ColorMatrix& matrix)
	{
		for (int row = 0; row < 3; row++)
		{
			for (int column = 0; column < 4; column++)
			{
				float expected = row == column ? 1.0f : 0.0f;
				if (std::fabs(matrix.values[row][column] - expected) > 0.00001f)
					return false;
			}
		}
		return true;
	}

	/* The same steps as below on the graphics card. False when there's something it doesn't know, or when it failed. */
	bool QuickCut::ClipRenderer::PaintOnCard(const ClipSettings& settings, const AnimationState& animation, const ClipPlacement& placement, float opacity, double localSeconds, double sourceSeconds, int sourceWidth, int sourceHeight, const std::vector<BYTE>& source, int width, int height, std::vector<BYTE>& canvas, const ClipLook* look, bool sourceIsOpaque)
{
	bool isRetouching = settings.isRetouched && (settings.Get(ClipProperty::SkinSmoothing, localSeconds) >= 0.4f || settings.Get(ClipProperty::SkinBrightness, localSeconds) >= 0.4f || std::fabs(settings.Get(ClipProperty::SkinWarmth, localSeconds)) >= 0.4f);
	bool isSpecial = animation.colorShift * sourceWidth >= 0.5f || animation.flash > 0.002f || animation.blur > 0.0005f || animation.tear > 0.0f || animation.wipe < 0.999f;
	if (isRetouching || isSpecial || settings.background == ClipBackground::Blur)
		return false;

	/* Old film, grain and vignette are slow in FFmpeg's filters at full size; the card draws them in the same pass as the colors. */
	ColorMatrix lookMatrix;
	float lookGrain = 0.0f;
	float lookVignette = 0.0f;
	bool hasLook = look != nullptr && look->ChangesPicture() && GetCardLookParts(*look, localSeconds, lookMatrix, lookGrain, lookVignette);
	bool hasLookMatrix = hasLook && IsIdentityMatrix(lookMatrix) == false;
	bool hasLookFinish = hasLook && (lookGrain >= 0.004f || std::fabs(lookVignette) >= 0.004f);

	/* Copying a picture that isn't changed is always faster here. */
	bool isMasked = settings.isMasked && settings.mask.IsUsed();
	bool isMoved = std::fabs(placement.rotation) > 0.0001f || std::fabs(placement.width * width - sourceWidth) > 0.5f || std::fabs(placement.height * height - sourceHeight) > 0.5f;
	bool isColored = settings.ChangesColors() || hasLookMatrix;
	if (isMasked == false && isMoved == false && isColored == false && settings.isKeyed == false && settings.isBlended == false && hasLookFinish == false)
		return false;

	CardTask task;
	task.lookGrain = lookGrain;
	task.lookVignette = lookVignette;
	task.source = source.data();
	task.sourceWidth = sourceWidth;
	task.sourceHeight = sourceHeight;
	task.isMirrored = settings.isMirrored;
	if (settings.isKeyed)
	{
		float red = settings.keyColor.R();
		float green = settings.keyColor.G();
		float blue = settings.keyColor.B();
		task.isKeyed = true;
		task.key[0] = -0.1687f * red - 0.3313f * green + 0.5f * blue;
		task.key[1] = 0.5f * red - 0.4187f * green - 0.0813f * blue;
		task.key[2] = std::max(1.0f, 0.2126f * red + 0.7152f * green + 0.0722f * blue);
		task.key[3] = settings.Get(ClipProperty::KeyStrength, localSeconds) * 1.3f;
		task.key[4] = task.key[3] * 1.35f + 8.0f;
		task.key[5] = settings.Get(ClipProperty::KeyShadow, localSeconds) / 100.0f;
		task.key[6] = green >= red && green >= blue ? 1.0f : blue >= red ? 2.0f : 0.0f;
		task.key[7] = std::hypot(task.key[0], task.key[1]) > 20.0f ? 1.0f : 0.0f;
	}
	if (isColored)
	{
		UpdateColorGrid(settings, localSeconds, hasLookMatrix ? &lookMatrix : nullptr);
		task.grid = colorGrid.data();
		task.gridSize = gridSize;
		if (settings.isAdjusted)
		{
			float unit = std::min(sourceWidth, sourceHeight) / 1080.0f;
			float sharpness = settings.Get(ClipProperty::Sharpness, localSeconds) / 100.0f;
			float clarity = settings.Get(ClipProperty::Clarity, localSeconds) / 100.0f;
			task.vignette = settings.Get(ClipProperty::Vignette, localSeconds) / 100.0f;
			task.grain = settings.Get(ClipProperty::Grain, localSeconds) / 100.0f;
			task.grainSize = std::max(1, (int)std::lround(1.4f * unit));
			task.seed = (unsigned int)std::lround(sourceSeconds * 60.0);
			if (sharpness < -0.004f)
				task.softRadius = std::max(1, (int)std::lround(-sharpness * 9.0f * unit));
			if (clarity > 0.004f)
			{
				task.clarityRadius = std::max(2, (int)std::lround(28.0f * unit));
				task.clarity = clarity * 0.9f;
			}
			if (sharpness > 0.004f)
			{
				task.sharpRadius = std::max(1, (int)std::lround(1.6f * unit));
				task.sharpness = sharpness * 2.2f;
			}
		}
		if (settings.isColorMasked && settings.colorMask.IsUsed())
			task.colorMask = UpdateMask(colorMask, settings.colorMask, settings, ClipProperty::ColorMaskX, localSeconds, sourceWidth, sourceHeight).data();
	}
	if (isMasked)
		task.mask = UpdateMask(pictureMask, settings.mask, settings, ClipProperty::MaskX, localSeconds, sourceWidth, sourceHeight).data();
	task.crop[0] = (int)std::lround(settings.crop[0] / 100.0f * sourceWidth);
	task.crop[1] = (int)std::lround(settings.crop[1] / 100.0f * sourceHeight);
	task.crop[2] = sourceWidth - (int)std::lround(settings.crop[2] / 100.0f * sourceWidth);
	task.crop[3] = sourceHeight - (int)std::lround(settings.crop[3] / 100.0f * sourceHeight);
	task.centerX = placement.centerX * width;
	task.centerY = placement.centerY * height;
	task.width = placement.width * width;
	task.height = placement.height * height;
	task.rotation = placement.rotation;
	task.opacity = opacity;
	task.blendMode = settings.isBlended ? (int)settings.blendMode : 0;
	task.coversCanvas = sourceIsOpaque && settings.isKeyed == false && isMasked == false && settings.IsCropped() == false && opacity >= 0.999f && task.blendMode == 0
		&& std::fabs(placement.rotation) <= 0.001f && placement.centerX - placement.width * 0.5f <= 0.0005f && placement.centerX + placement.width * 0.5f >= 0.9995f
		&& placement.centerY - placement.height * 0.5f <= 0.0005f && placement.centerY + placement.height * 0.5f >= 0.9995f;

	if (settings.background != ClipBackground::None)
		PaintBackground(settings, source, sourceWidth, sourceHeight, width, height, canvas);
	if (card->Paint(task, width, height, canvas))
		return true;

	card = nullptr;
	GraphicsCard::GiveUp();
	return false;
}

int QuickCut::ClipRenderer::CountMoments(const ClipSettings& settings, double localSeconds, double sourceSeconds, double durationSeconds, float pictureAspect, int width, int height)
{
	double half = GetShutterSeconds(settings) * 0.5;
	if (half <= 0.0)
		return 1;

	/* The way of the corners. The file stands still meanwhile, so a stabilized picture isn't blurred by what was taken out of it. */
	auto getCorners = [&](double seconds, float (&corners)[8])
	{
		ClipPlacement placement = GetClipPlacement(settings, std::max(0.0, std::min(durationSeconds, seconds)), sourceSeconds, durationSeconds, pictureAspect, (float)width / height);
		float angle = placement.rotation * 3.14159265f / 180.0f;
		for (int i = 0; i < 4; i++)
		{
			float x = placement.width * width * (i % 2 == 0 ? -0.5f : 0.5f);
			float y = placement.height * height * (i < 2 ? -0.5f : 0.5f);
			corners[i * 2] = placement.centerX * width + x * std::cos(angle) - y * std::sin(angle);
			corners[i * 2 + 1] = placement.centerY * height + x * std::sin(angle) + y * std::cos(angle);
		}
	};
	float before[8];
	float now[8];
	float behind[8];
	getCorners(localSeconds - half, before);
	getCorners(localSeconds, now);
	getCorners(localSeconds + half, behind);
	float longest = 0.0f;
	for (int i = 0; i < 8; i += 2)
		longest = std::max(longest, std::hypot(now[i] - before[i], now[i + 1] - before[i + 1]) + std::hypot(behind[i] - now[i], behind[i + 1] - now[i + 1]));
	return longest < 1.5f ? 1 : std::max(3, std::min(32, (int)std::ceil(longest / 3.0f)));
}

/* Paints the clip at several moments while the shutter is open. Their average is what a camera would see. */
void QuickCut::ClipRenderer::PaintMoments(int count, const ClipSettings& settings, bool hasAlpha, double localSeconds, double sourceSeconds, double durationSeconds, int sourceWidth, int sourceHeight, int width, int height, std::vector<BYTE>& canvas, std::vector<BYTE>* covered)
{
	double shutter = GetShutterSeconds(settings);
	size_t size = (size_t)width * height * 4;
	exposure.assign(size, 0);
	sharp = picture;
	for (int i = 0; i < count; i++)
	{
		double seconds = std::max(0.0, std::min(durationSeconds, localSeconds + ((i + 0.5) / count - 0.5) * shutter));
		AnimationState animation = GetAnimationState(settings, seconds, durationSeconds);
		ClipPlacement placement = GetClipPlacement(settings, seconds, sourceSeconds, durationSeconds, (float)sourceWidth / sourceHeight, (float)width / height);
		float opacity = Clamp01(animation.opacity * (settings.isBlended ? settings.Get(ClipProperty::Opacity, seconds) / 100.0f : 1.0f));
		moment = canvas;
		PaintPicture(placement, animation, opacity, settings.isBlended ? settings.blendMode : BlendMode::Normal, hasAlpha, sourceWidth, sourceHeight, width, height, moment, covered);
		if (picture.size() != sharp.size())
			picture = sharp;

		const BYTE* from = moment.data();
		unsigned short* to = exposure.data();
		ForEachRow(height, [=](int first, int last)
		{
			for (size_t at = (size_t)first * width * 4; at < (size_t)last * width * 4; at++)
				to[at] = (unsigned short)(to[at] + from[at]);
		});
	}

	const unsigned short* from = exposure.data();
	BYTE* to = canvas.data();
	unsigned int factor = (65536u + (unsigned int)count / 2) / (unsigned int)count;
	ForEachRow(height, [=](int first, int last)
	{
		for (size_t at = (size_t)first * width * 4; at < (size_t)last * width * 4; at++)
			to[at] = (BYTE)std::min(255u, (from[at] * factor + 32768u) >> 16);
	});
}

void QuickCut::ClipRenderer::Render(const ClipSettings& settings, double localSeconds, double sourceSeconds, double durationSeconds, int sourceWidth, int sourceHeight, const std::vector<BYTE>& source, int width, int height, std::vector<BYTE>& canvas, bool sourceIsOpaque, const ClipLook* look, std::vector<BYTE>* covered)
{
	size_t sourceBytes = (size_t)std::max(0, sourceWidth) * std::max(0, sourceHeight) * 4;
	if (width <= 0 || height <= 0 || sourceBytes == 0 || source.size() < sourceBytes || canvas.size() < (size_t)width * height * 4)
		return;

	/* A video that fills the canvas and isn't changed at all is just its picture. */
	if (look == nullptr && sourceIsOpaque && sourceWidth == width && sourceHeight == height && settings.ChangesPicture() == false)
	{
		std::memcpy(canvas.data(), source.data(), sourceBytes);
		if (covered != nullptr)
			std::fill_n(covered->data(), (size_t)width * height, (BYTE)255);
		return;
	}

	AnimationState animation = GetAnimationState(settings, localSeconds, durationSeconds);
	float opacity = Clamp01(animation.opacity * (settings.isBlended ? settings.Get(ClipProperty::Opacity, localSeconds) / 100.0f : 1.0f));
	ClipPlacement placement = GetClipPlacement(settings, localSeconds, sourceSeconds, durationSeconds, (float)sourceWidth / sourceHeight, (float)width / height);
	int moments = std::min(longestExposure, CountMoments(settings, localSeconds, sourceSeconds, durationSeconds, (float)sourceWidth / sourceHeight, width, height));
	if (covered == nullptr && card != nullptr && moments < 2 && PaintOnCard(settings, animation, placement, opacity, localSeconds, sourceSeconds, sourceWidth, sourceHeight, source, width, height, canvas, look, sourceIsOpaque))
		return;

	picture.assign(source.begin(), source.begin() + (std::ptrdiff_t)sourceBytes);
	if (look != nullptr && look->ChangesPicture())
	{
		/* The decoder didn't apply the look because the card was meant to; it does it now in pixels. */
		ClipLook atTime = look->At(localSeconds);
		for (LookEffect effect : atTime.effects)
			atTime.effectStrengths[(size_t)effect] = Clamp01(look->GetStrength(effect, localSeconds));
		ApplyLookToPixels(atTime, sourceWidth, sourceHeight, picture);
	}
	if (settings.isMirrored)
	{
		unsigned int* mirrored = (unsigned int*)picture.data();
		ForEachRow(sourceHeight, [=](int first, int last)
		{
			for (int y = first; y < last; y++)
				std::reverse(mirrored + (size_t)y * sourceWidth, mirrored + (size_t)(y + 1) * sourceWidth);
		});
	}
	ApplyRetouch(settings, localSeconds, sourceWidth, sourceHeight);
	bool isKeyed = ApplyKey(settings, localSeconds, sourceWidth, sourceHeight);
	ApplyColors(settings, localSeconds, sourceWidth, sourceHeight, (unsigned int)std::lround(sourceSeconds * 60.0));

	if (settings.background != ClipBackground::None)
	{
		PaintBackground(settings, picture, sourceWidth, sourceHeight, width, height, canvas);
		if (covered != nullptr)
			std::fill_n(covered->data(), (size_t)width * height, (BYTE)255);
	}

	int shift = (int)std::lround(animation.colorShift * sourceWidth);
	if (shift > 0 || animation.flash > 0.002f)
	{
		int flash = (int)(Clamp01(animation.flash) * 256.0f);
		BYTE* target = picture.data();
		ForEachRow(sourceHeight, [=](int first, int last)
		{
			std::vector<BYTE> copy((size_t)sourceWidth * 4);
			for (int y = first; y < last; y++)
			{
				BYTE* row = target + (size_t)y * sourceWidth * 4;
				std::memcpy(copy.data(), row, copy.size());
				const BYTE* from = copy.data();
				for (int x = 0; x < sourceWidth; x++)
				{
					BYTE* pixel = row + x * 4;
					pixel[2] = from[std::min(sourceWidth - 1, x + shift) * 4 + 2];
					pixel[0] = from[std::max(0, x - shift) * 4];
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = (BYTE)(pixel[channel] + ((255 - pixel[channel]) * flash >> 8));
				}
			}
		});
	}

	bool isMasked = settings.isMasked && settings.mask.IsUsed();
	const BYTE* mask = isMasked ? UpdateMask(pictureMask, settings.mask, settings, ClipProperty::MaskX, localSeconds, sourceWidth, sourceHeight).data() : nullptr;
	BYTE* pixels = picture.data();
	int cropLeft = (int)std::lround(settings.crop[0] / 100.0f * sourceWidth);
	int cropTop = (int)std::lround(settings.crop[1] / 100.0f * sourceHeight);
	int cropRight = sourceWidth - (int)std::lround(settings.crop[2] / 100.0f * sourceWidth);
	int cropBottom = sourceHeight - (int)std::lround(settings.crop[3] / 100.0f * sourceHeight);
	if (settings.IsCropped())
	{
		ForEachRow(sourceHeight, [=](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				BYTE* row = pixels + (size_t)y * sourceWidth * 4;
				if (y < cropTop || y >= cropBottom || cropRight <= cropLeft)
				{
					std::memset(row, 0, (size_t)sourceWidth * 4);
					continue;
				}
				std::memset(row, 0, (size_t)std::max(0, cropLeft) * 4);
				std::memset(row + (size_t)cropRight * 4, 0, (size_t)std::max(0, sourceWidth - cropRight) * 4);
			}
		});
	}
	std::vector<char> transparentRows((size_t)sourceHeight, 0);
	char* transparent = transparentRows.data();
	ForEachRow(sourceHeight, [=](int first, int last)
	{
		for (int y = first; y < last; y++)
		{
			int lowest = 255;
			for (size_t i = (size_t)y * sourceWidth; i < (size_t)(y + 1) * sourceWidth; i++)
			{
				BYTE* pixel = pixels + i * 4;
				int alpha = pixel[3];
				if (mask != nullptr)
					alpha = (alpha * mask[i] + 127) / 255;
				if (alpha == 255)
					continue;

				lowest = std::min(lowest, alpha);
				pixel[3] = (BYTE)alpha;
				for (int channel = 0; channel < 3; channel++)
					pixel[channel] = (BYTE)((pixel[channel] * alpha + 127) / 255);
			}
			transparent[y] = lowest < 255;
		}
	});
	bool hasAlpha = isKeyed || isMasked || std::find(transparentRows.begin(), transparentRows.end(), 1) != transparentRows.end();

	if (animation.blur > 0.0005f)
		BlurChannels(picture, sourceWidth, sourceHeight, 4, std::max(1, (int)std::lround(animation.blur * sourceHeight)));

	if (moments > 1)
		PaintMoments(moments, settings, hasAlpha, localSeconds, sourceSeconds, durationSeconds, sourceWidth, sourceHeight, width, height, canvas, covered);
	else
		PaintPicture(placement, animation, opacity, settings.isBlended ? settings.blendMode : BlendMode::Normal, hasAlpha, sourceWidth, sourceHeight, width, height, canvas, covered);
}
