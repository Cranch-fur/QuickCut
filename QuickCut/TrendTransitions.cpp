#include "TrendTransitions.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ClipRenderer.h"






namespace QuickCut
{
	static constexpr float pi = 3.14159265f;

	/* A color whose parts go from 0 to 255 and may leave this range on the way. */
	struct Shade
	{
		float red = 0.0f;
		float green = 0.0f;
		float blue = 0.0f;

		Shade operator+(const Shade& other) const { return { red + other.red, green + other.green, blue + other.blue }; }
		Shade operator*(float factor) const { return { red * factor, green * factor, blue * factor }; }
	};

	static float Clamp01(float value)
	{
		return std::max(0.0f, std::min(1.0f, value));
	}

	static float SmoothStep(float from, float to, float value)
	{
		float part = Clamp01((value - from) / (to - from));
		return part * part * (3.0f - 2.0f * part);
	}

	static Shade Mix(const Shade& first, const Shade& second, float part)
	{
		part = Clamp01(part);
		return first * (1.0f - part) + second * part;
	}

	static float GetLight(const Shade& shade)
	{
		return shade.red * 0.2126f + shade.green * 0.7152f + shade.blue * 0.0722f;
	}

	/* The same number for the same place every time, from 0 to 1. */
	static float Scatter(int x, int y, int seed = 0)
	{
		unsigned int value = (unsigned int)x * 374761393u + (unsigned int)y * 668265263u + (unsigned int)seed * 2246822519u;
		value = (value ^ (value >> 13)) * 1274126177u;
		return (float)((value ^ (value >> 16)) & 0xFFFF) / 65535.0f;
	}

	static float Cloud(float x, float y)
	{
		int left = (int)std::floor(x);
		int top = (int)std::floor(y);
		float partX = SmoothStep(0.0f, 1.0f, x - left);
		float partY = SmoothStep(0.0f, 1.0f, y - top);
		float above = Scatter(left, top) + (Scatter(left + 1, top) - Scatter(left, top)) * partX;
		float below = Scatter(left, top + 1) + (Scatter(left + 1, top + 1) - Scatter(left, top + 1)) * partX;
		return above + (below - above) * partY;
	}

	static float Bounce(float part)
	{
		if (part < 0.3636f)
			return 7.5625f * part * part;
		if (part < 0.7273f)
			return 7.5625f * (part - 0.5455f) * (part - 0.5455f) + 0.75f;
		if (part < 0.9091f)
			return 7.5625f * (part - 0.8182f) * (part - 0.8182f) + 0.9375f;
		return 7.5625f * (part - 0.9545f) * (part - 0.9545f) + 0.984375f;
	}




	/* One of the two pictures. The places go from 0 to 1. */
	struct Picture
	{
		const unsigned int* pixels;
		int width;
		int height;

		/* Behind an edge the picture goes on mirrored, so moving it never shows a gap. */
		Shade At(float u, float v) const
		{
			u = std::fabs(u - 2.0f * std::floor(u * 0.5f + 0.5f));
			v = std::fabs(v - 2.0f * std::floor(v * 0.5f + 0.5f));
			unsigned int color = pixels[(size_t)std::min(height - 1, (int)(v * height)) * width + std::min(width - 1, (int)(u * width))];
			return { (float)((color >> 16) & 0xFFu), (float)((color >> 8) & 0xFFu), (float)(color & 0xFFu) };
		}

		/* Between the pixels, for slow movements that would tremble otherwise. */
		Shade Smooth(float u, float v) const
		{
			float x = u * width - 0.5f;
			float y = v * height - 0.5f;
			float left = std::floor(x);
			float top = std::floor(y);
			float stepX = 1.0f / width;
			float stepY = 1.0f / height;
			float firstU = (left + 0.5f) * stepX;
			float firstV = (top + 0.5f) * stepY;
			Shade above = Mix(At(firstU, firstV), At(firstU + stepX, firstV), x - left);
			Shade below = Mix(At(firstU, firstV + stepY), At(firstU + stepX, firstV + stepY), x - left);
			return Mix(above, below, y - top);
		}

		/* Larger around the middle, with rays towards it. */
		Shade Zoomed(float u, float v, float zoom, float blur) const
		{
			float x = (u - 0.5f) / zoom;
			float y = (v - 0.5f) / zoom;
			if (blur < 0.004f)
				return Smooth(x + 0.5f, y + 0.5f);

			Shade sum;
			float start = GetGrain(u, v);
			for (int i = 0; i < 12; i++)
			{
				float scale = 1.0f - blur * (i + start) / 12.0f;
				sum = sum + At(x * scale + 0.5f, y * scale + 0.5f);
			}
			return sum * (1.0f / 12.0f);
		}

		/* Every pixel of a blur starts at another place. Without it the single pictures it's made of would be seen as bands. */
		float GetGrain(float u, float v) const
		{
			return Scatter((int)(u * width), (int)(v * height), 21);
		}

		/* The colors come apart sideways. */
		Shade Split(float u, float v, float distance) const
		{
			return { At(u + distance, v).red, At(u, v).green, At(u - distance, v).blue };
		}

		/* Turned around the upright axis with a little depth, so one side gets narrower. */
		Shade TiltedSide(float u, float v, float angle, float ratio) const
		{
			float x = (u - 0.5f) * ratio;
			float cosine = std::cos(angle);
			float sine = std::sin(angle);
			float denominator = std::max(0.25f, cosine + x * sine / 1.15f);
			float sourceX = x / denominator;
			return Smooth(sourceX / ratio + 0.5f, v);
		}

		/* Turned around the level axis, the top and the bottom get narrower. */
		Shade TiltedUp(float u, float v, float angle) const
		{
			float y = v - 0.5f;
			float cosine = std::cos(angle);
			float sine = std::sin(angle);
			float denominator = std::max(0.25f, cosine + y * sine / 1.15f);
			float sourceY = y / denominator;
			return Smooth(u, sourceY + 0.5f);
		}
	};




	/* Calls the function with the place of every pixel, on all cores. */
	template<typename Function>
	static void Paint(int width, int height, unsigned int* target, const Function& getShade)
	{
		ForEachRow(height, [&](int firstRow, int lastRow)
		{
			for (int y = firstRow; y < lastRow; y++)
			{
				for (int x = 0; x < width; x++)
				{
					Shade shade = getShade((x + 0.5f) / width, (y + 0.5f) / height);
					auto toByte = [](float value) { return (unsigned int)std::max(0.0f, std::min(255.0f, value + 0.5f)); };
					target[(size_t)y * width + x] = 0xFF000000u | (toByte(shade.red) << 16) | (toByte(shade.green) << 8) | toByte(shade.blue);
				}
			}
		});
	}

	/* One of the pieces the first picture falls into. */
	struct Shard
	{
		float centerU;
		float centerV;
		float u;
		float v;
		float cosine;
		float sine;
		float scale;
		bool isLower;
	};

	static float EaseOutCubic(float part)
	{
		part = Clamp01(part);
		float rest = 1.0f - part;
		return 1.0f - rest * rest * rest;
	}

	static float EaseInCubic(float part)
	{
		part = Clamp01(part);
		return part * part * part;
	}

	static float EaseOutBack(float part)
	{
		part = Clamp01(part);
		const float overshoot = 1.70158f;
		const float pull = overshoot + 1.0f;
		float rest = part - 1.0f;
		return 1.0f + pull * rest * rest * rest + overshoot * rest * rest;
	}

	/* A bell-shaped bump around center, 1 at the center. */
	static float Pulse(float value, float center, float width)
	{
		float distance = (value - center) / width;
		return std::exp(-distance * distance);
	}

	static float DistanceToSegment(float px, float py, float ax, float ay, float bx, float by)
	{
		float dx = bx - ax;
		float dy = by - ay;
		float length = dx * dx + dy * dy;
		float part = length > 0.000001f ? Clamp01(((px - ax) * dx + (py - ay) * dy) / length) : 0.0f;
		float cx = ax + dx * part;
		float cy = ay + dy * part;
		return std::sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy));
	}

	/* A small picture made on all cores before the pixels are mixed. Colors are premultiplied by alpha. */
	struct OverlaySample
	{
		Shade color;
		float alpha = 0.0f;
	};

	struct OverlayField
	{
		int width = 0;
		int height = 0;
		std::vector<Shade> colors;
		std::vector<float> alphas;

		void Reset(int newWidth, int newHeight)
		{
			width = std::max(1, newWidth);
			height = std::max(1, newHeight);
			colors.assign((size_t)width * height, Shade{});
			alphas.assign((size_t)width * height, 0.0f);
		}

		void Paint(int x, int y, const Shade& color, float alpha)
		{
			if (x < 0 || x >= width || y < 0 || y >= height || alpha <= 0.0f)
				return;
			alpha = std::min(1.0f, alpha);
			size_t index = (size_t)y * width + x;
			float keep = 1.0f - alpha;
			colors[index] = color * alpha + colors[index] * keep;
			alphas[index] = alpha + alphas[index] * keep;
		}

		void FillRect(int x, int y, int rectWidth, int rectHeight, const Shade& color, float alpha = 1.0f)
		{
			int firstX = std::max(0, x);
			int lastX = std::min(width, x + rectWidth);
			int firstY = std::max(0, y);
			int lastY = std::min(height, y + rectHeight);
			for (int row = firstY; row < lastY; row++)
				for (int column = firstX; column < lastX; column++)
					Paint(column, row, color, alpha);
		}

		OverlaySample Nearest(float u, float v) const
		{
			int x = std::max(0, std::min(width - 1, (int)(u * width)));
			int y = std::max(0, std::min(height - 1, (int)(v * height)));
			size_t index = (size_t)y * width + x;
			return { colors[index], alphas[index] };
		}

		OverlaySample Smooth(float u, float v) const
		{
			float x = u * width - 0.5f;
			float y = v * height - 0.5f;
			int left = (int)std::floor(x);
			int top = (int)std::floor(y);
			float partX = x - left;
			float partY = y - top;
			auto sample = [this](int sx, int sy)
			{
				sx = std::max(0, std::min(width - 1, sx));
				sy = std::max(0, std::min(height - 1, sy));
				size_t index = (size_t)sy * width + sx;
				return OverlaySample{ colors[index], alphas[index] };
			};
			OverlaySample aboveLeft = sample(left, top);
			OverlaySample aboveRight = sample(left + 1, top);
			OverlaySample belowLeft = sample(left, top + 1);
			OverlaySample belowRight = sample(left + 1, top + 1);
			OverlaySample result;
			result.color = Mix(Mix(aboveLeft.color, aboveRight.color, partX), Mix(belowLeft.color, belowRight.color, partX), partY);
			result.alpha = aboveLeft.alpha + (aboveRight.alpha - aboveLeft.alpha) * partX + (belowLeft.alpha - aboveLeft.alpha) * partY + (aboveLeft.alpha - aboveRight.alpha - belowLeft.alpha + belowRight.alpha) * partX * partY;
			return result;
		}
	};

	static Shade Over(const Shade& base, const OverlaySample& top)
	{
		return top.color + base * (1.0f - std::min(1.0f, top.alpha));
	}

	/* The rows of a five by seven letter, for the pixel texts of the game transitions. */
	static const char* GetPixelGlyph(char letter)
	{
		switch (letter)
		{
			case 'A': return ".###." "#...#" "#...#" "#####" "#...#" "#...#" "#...#";
			case 'D': return "####." "#...#" "#...#" "#...#" "#...#" "#...#" "####.";
			case 'E': return "#####" "#...." "#...." "####." "#...." "#...." "#####";
			case 'G': return ".###." "#...#" "#...." "#.###" "#...#" "#...#" ".###.";
			case 'I': return "#####" "..#.." "..#.." "..#.." "..#.." "..#.." "#####";
			case 'L': return "#...." "#...." "#...." "#...." "#...." "#...." "#####";
			case 'M': return "#...#" "##.##" "#.#.#" "#...#" "#...#" "#...#" "#...#";
			case 'N': return "#...#" "##..#" "#.#.#" "#..##" "#...#" "#...#" "#...#";
			case 'O': return ".###." "#...#" "#...#" "#...#" "#...#" "#...#" ".###.";
			case 'R': return "####." "#...#" "#...#" "####." "#.#.." "#..#." "#...#";
			case 'V': return "#...#" "#...#" "#...#" "#...#" "#...#" ".#.#." "..#..";
			default: return "....." "....." "....." "....." "....." "....." ".....";
		}
	}

	struct PixelTextBitmap
	{
		int width = 0;
		int height = 7;
		std::vector<unsigned char> cells;

		explicit PixelTextBitmap(const char* text)
		{
			size_t length = std::strlen(text);
			for (size_t i = 0; i < length; i++)
			{
				width += text[i] == ' ' ? 3 : 5;
				if (i + 1 < length)
					width++;
			}
			cells.assign((size_t)width * height, 0);
			int left = 0;
			for (size_t i = 0; i < length; i++)
			{
				if (text[i] == ' ')
				{
					left += 4;
					continue;
				}
				const char* glyph = GetPixelGlyph(text[i]);
				for (int row = 0; row < height; row++)
					for (int column = 0; column < 5; column++)
						if (glyph[row * 5 + column] == '#')
							cells[(size_t)row * width + left + column] = 1;
				left += 6;
			}
		}

		bool At(int x, int y) const
		{
			return x >= 0 && x < width && y >= 0 && y < height && cells[(size_t)y * width + x] != 0;
		}
	};

	/* The seven 80 x 80 smoke sprites of Minecraft, loaded once from Resources\particles. */
	struct SmokeTexture
	{
		int width = 0;
		int height = 0;
		std::vector<unsigned char> mask;
	};

	static unsigned char MakeFallbackSmoke(int x, int y, int width, int height, int seed)
	{
		float u = (x + 0.5f) / width;
		float v = (y + 0.5f) / height;
		float dx = u - 0.5f;
		float dy = v - 0.5f;
		float distance = std::sqrt(dx * dx + dy * dy) * 2.0f;
		float angle = std::atan2(dy, dx);
		float edge = 0.82f + 0.12f * std::sin(angle * 5.0f + seed * 1.7f) + 0.06f * std::sin(angle * 9.0f - seed);
		if (distance > edge)
			return 0;
		float holes = Scatter(x / 4, y / 4, seed) * 0.55f + Scatter(x / 2, y / 2, seed + 5) * 0.45f;
		return distance < edge - 0.16f || holes > 0.42f ? 255 : 0;
	}

	static const std::vector<SmokeTexture>& GetSmokeTextures()
	{
		static const std::vector<SmokeTexture> textures = []()
		{
			std::vector<SmokeTexture> loaded;
			wchar_t executable[MAX_PATH] = {};
			DWORD length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
			std::wstring folder(executable, length);
			size_t separator = folder.find_last_of(L"\\/");
			folder = separator == std::wstring::npos ? L"" : folder.substr(0, separator + 1);
			for (int i = 1; i <= 7; i++)
			{
				SmokeTexture texture;
				std::wstring path = folder + L"Resources\\particles\\smoke_" + std::to_wstring(i) + L".png";
				Gdiplus::Bitmap bitmap(path.c_str());
				if (bitmap.GetLastStatus() == Gdiplus::Ok && bitmap.GetWidth() > 0 && bitmap.GetHeight() > 0)
				{
					texture.width = (int)bitmap.GetWidth();
					texture.height = (int)bitmap.GetHeight();
					texture.mask.assign((size_t)texture.width * texture.height, 0);
					for (int y = 0; y < texture.height; y++)
					{
						for (int x = 0; x < texture.width; x++)
						{
							Gdiplus::Color color;
							bitmap.GetPixel(x, y, &color);
							int light = (color.GetR() + color.GetG() + color.GetB()) / 3;
							texture.mask[(size_t)y * texture.width + x] = (unsigned char)(color.GetA() * light / 255);
						}
					}
				}
				if (texture.mask.empty())
				{
					texture.width = 40;
					texture.height = 40;
					texture.mask.resize((size_t)texture.width * texture.height);
					for (int y = 0; y < texture.height; y++)
						for (int x = 0; x < texture.width; x++)
							texture.mask[(size_t)y * texture.width + x] = MakeFallbackSmoke(x, y, texture.width, texture.height, i * 17 + 3);
				}
				loaded.push_back(std::move(texture));
			}
			return loaded;
		}();
		return textures;
	}

	/* Bilinear sample of a small float picture, such as the lightning glow. */
	static float SampleField(const std::vector<float>& field, int width, int height, float u, float v)
	{
		float x = u * width - 0.5f;
		float y = v * height - 0.5f;
		int left = (int)std::floor(x);
		int top = (int)std::floor(y);
		float partX = x - left;
		float partY = y - top;
		auto at = [&](int sx, int sy)
		{
			sx = std::max(0, std::min(width - 1, sx));
			sy = std::max(0, std::min(height - 1, sy));
			return field[(size_t)sy * width + sx];
		};
		float above = at(left, top) * (1.0f - partX) + at(left + 1, top) * partX;
		float below = at(left, top + 1) * (1.0f - partX) + at(left + 1, top + 1) * partX;
		return above * (1.0f - partY) + below * partY;
	}

	/* A bright color from a hue that goes round the color wheel, 0 is red, 0.33 green, 0.66 blue. */
	static Shade FromHue(float hue, float saturation = 1.0f, float value = 1.0f)
	{
		hue = hue - std::floor(hue);
		float sector = hue * 6.0f;
		float part = sector - std::floor(sector);
		float low = value * (1.0f - saturation);
		float falling = value * (1.0f - saturation * part);
		float rising = value * (1.0f - saturation * (1.0f - part));
		switch ((int)sector % 6)
		{
			case 0: return { value * 255.0f, rising * 255.0f, low * 255.0f };
			case 1: return { falling * 255.0f, value * 255.0f, low * 255.0f };
			case 2: return { low * 255.0f, value * 255.0f, rising * 255.0f };
			case 3: return { low * 255.0f, falling * 255.0f, value * 255.0f };
			case 4: return { rising * 255.0f, low * 255.0f, value * 255.0f };
			default: return { value * 255.0f, low * 255.0f, falling * 255.0f };
		}
	}

	/* A picture seen through colored glass. */
	static Shade Tint(const Shade& color, const Shade& tint)
	{
		return { color.red * tint.red / 255.0f, color.green * tint.green / 255.0f, color.blue * tint.blue / 255.0f };
	}
}




namespace QuickCut
{
	static float BonusFract(float value)
	{
		return value - std::floor(value);
	}

	/* The hundred fifty bonus transitions: fifteen families of ten variants each. */
	static void PaintBonusTransition(int family, int variant, float p, float eased, float force, float ratio, const Picture& a, const Picture& b, int width, int height, unsigned int* target, int colorVariant = -1)
	{
		const float t = eased;
		const float q = (float)variant;
		const float colorQ = (float)(colorVariant >= 0 ? colorVariant : variant);
		const float phase = q * 0.7f + 0.3f;
		const float maxRadius = std::sqrt(0.25f * ratio * ratio + 0.25f);
		const Shade white = { 255.0f, 255.0f, 255.0f };
		auto paint = [&](const auto& getShade) { Paint(width, height, target, getShade); };
		auto sampleRotated = [&](const Picture& picture, float u, float v, float angle, float zoom, float cx, float cy)
		{
			float x = (u - cx) * ratio;
			float y = v - cy;
			float cosine = std::cos(angle);
			float sine = std::sin(angle);
			float sourceX = (x * cosine - y * sine) / zoom;
			float sourceY = (x * sine + y * cosine) / zoom;
			return picture.Smooth(sourceX / ratio + cx, sourceY + cy);
		};
		auto zoomed = [&](const Picture& picture, float u, float v, float zoom, float blur)
		{
			return picture.Zoomed(u, v, zoom, blur);
		};

		switch (family)
		{
			case 0: // Wipe
				paint([&](float u, float v)
				{
					float x = (u - 0.5f) * ratio;
					float y = v - 0.5f;
					float radius = std::sqrt(x * x + y * y) / maxRadius;
					float coord = u;
					switch (variant)
					{
						case 0: coord = u; break;
						case 1: coord = v; break;
						case 2: coord = (u + v) * 0.5f; break;
						case 3: coord = (u + 1.0f - v) * 0.5f; break;
						case 4: coord = u + 0.10f * std::sin(v * 2.0f * pi); break;
						case 5: coord = radius; break;
						case 6: coord = std::sqrt(u * u + v * v) / 1.41421356f; break;
						case 7: coord = u + 0.08f * std::sin(v * 8.0f * pi); break;
						case 8: coord = (std::floor(u * 6.0f) / 5.0f) * 0.8f + v * 0.2f; break;
						default: coord = 0.5f + std::atan2(y, x) / (2.0f * pi) + 0.2f * radius; break;
					}
					coord = Clamp01(coord);
					float edge = -0.18f + 1.36f * t;
					float part = SmoothStep(edge + 0.07f, edge - 0.07f, coord);
					Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
					float band = Pulse(coord - edge, 0.0f, 0.055f) * force;
					Shade glow = FromHue(0.06f + colorQ * 0.085f, 0.78f, 1.0f);
					return shade + glow * (band * 0.24f) + white * (Pulse(coord - edge, 0.0f, 0.015f) * 0.14f * force);
				});
				break;

			case 1: // Slide
				paint([&](float u, float v)
				{
					float split = 1.0f - t;
					switch (variant)
					{
						case 0: return u < split ? a.Smooth(u + t, v) : b.Smooth(u - split, v);
						case 1: return v < split ? a.Smooth(u, v + t) : b.Smooth(u, v - split);
						case 2:
						{
							float s = (u + v) * 0.5f;
							return s < split ? a.Smooth(u + t, v + t) : b.Smooth(u - split, v - split);
						}
						case 3: return u < split ? a.Smooth(u, v) : b.Smooth(u - split, v);
						case 4: return v < split ? a.Smooth(u, v) : b.Smooth(u, v - split);
						case 5: return Mix(a.Smooth(u - 0.25f * force, v), b.Smooth(u + 0.25f * force, v), t);
						case 6: return v + t < 1.0f ? a.Smooth(u, v + t) : b.Smooth(u, v + t - 1.0f);
						case 7: return u + t < 1.0f ? a.Smooth(u + t, v) : b.Smooth(u + t - 1.0f, v);
						case 8: return Mix(zoomed(a, u, v, 1.0f + 0.3f * t, 0.12f * force), zoomed(b, u, v, 1.3f - 0.3f * t, 0.12f * force), t);
						default: return Mix(sampleRotated(a, u, v, -0.5f * force, 1.0f + 0.1f * force, 0.5f, 0.5f), sampleRotated(b, u, v, 0.5f * force, 1.0f + 0.1f * force, 0.5f, 0.5f), t);
					}
				});
				break;

			case 2: // Zoom
				paint([&](float u, float v)
				{
					float x = (u - 0.5f) * ratio;
					float y = v - 0.5f;
					float radius = std::sqrt(x * x + y * y) / maxRadius;
					switch (variant)
					{
						case 0: return Mix(zoomed(a, u, v, 1.0f + 0.8f * t, 0.15f * force), zoomed(b, u, v, 1.8f - 0.8f * t, 0.15f * force), t);
						case 1: return Mix(zoomed(a, u, v, 1.8f - 0.8f * t, 0.15f * force), zoomed(b, u, v, 1.0f + 0.8f * t, 0.15f * force), t);
						case 2: return Mix(zoomed(a, u, v, 1.0f + 0.35f * force, 0.35f * force), zoomed(b, u, v, 1.0f + 0.35f * force, 0.35f * force), t);
						case 3: return Mix(sampleRotated(a, u, v, (t - 0.5f) * 1.2f, 1.0f + 0.2f * force, 0.5f, 0.5f), sampleRotated(b, u, v, (t - 0.5f) * 1.2f, 1.0f + 0.2f * force, 0.5f, 0.5f), t);
						case 4:
						{
							float part = SmoothStep(1.0f, 0.0f, radius - (t * 2.2f - 1.1f));
							return Mix(zoomed(a, u, v, 1.0f + 0.2f * force, 0.1f * force), zoomed(b, u, v, 1.0f + 0.2f * force, 0.1f * force), part);
						}
						case 5: return Mix(zoomed(a, u, v, 1.0f + 0.25f * force, 0.15f * force), zoomed(b, u, v, 1.0f + 0.25f * force, 0.15f * force), SmoothStep(0.35f, 0.65f, p));
						case 6: return Mix(zoomed(a, u, v, 1.0f + 0.5f * t, 0.1f * force), zoomed(b, u, v, 1.5f - 0.5f * t, 0.1f * force), t);
						case 7:
						{
							float angle = force * 1.4f * std::cos((t - 0.5f) * pi);
							return Mix(sampleRotated(a, u, v, angle, 1.0f + 0.2f * force, 0.5f, 0.5f), sampleRotated(b, u, v, angle, 1.0f + 0.2f * force, 0.5f, 0.5f), t);
						}
						case 8: return Mix(a.Smooth(u / (1.0f + 0.4f * t), v / (1.0f + 0.4f * t)), b.Smooth(u / (1.4f - 0.4f * t), v / (1.4f - 0.4f * t)), t);
						default: return Mix(zoomed(a, u + 0.12f * force, v, 1.0f + 0.2f * force, 0.15f * force), zoomed(b, u - 0.12f * force, v, 1.0f + 0.2f * force, 0.15f * force), t);
					}
				});
				break;

			case 3: // Spin
				paint([&](float u, float v)
				{
					float angle = force * 1.3f;
					float zoom = 1.0f + 0.2f * force;
					float x = (u - 0.5f) * ratio;
					float y = v - 0.5f;
					float radius = std::sqrt(x * x + y * y) / maxRadius;
					switch (variant)
					{
						case 0: return Mix(sampleRotated(a, u, v, angle, 1.0f, 0.5f, 0.5f), sampleRotated(b, u, v, -angle, 1.0f, 0.5f, 0.5f), t);
						case 1: return Mix(sampleRotated(a, u, v, angle, zoom, 0.5f, 0.5f), sampleRotated(b, u, v, -angle, zoom, 0.5f, 0.5f), t);
						case 2: return Mix(sampleRotated(a, u, v, angle, zoom, 0.0f, 0.0f), sampleRotated(b, u, v, -angle, zoom, 1.0f, 1.0f), t);
						case 3:
						{
							Shade sa, sb;
							for (int i = 0; i < 6; i++)
							{
								float part = angle * 1.1f * (i / 5.0f - 0.5f);
								sa = sa + sampleRotated(a, u, v, part, zoom, 0.5f, 0.5f);
								sb = sb + sampleRotated(b, u, v, part, zoom, 0.5f, 0.5f);
							}
							return Mix(sa * (1.0f / 6.0f), sb * (1.0f / 6.0f), t);
						}
						case 4: return Mix(sampleRotated(a, u, v, angle * 1.3f, 1.0f + 0.3f * force, 0.5f, 0.5f), sampleRotated(b, u, v, -angle * 1.3f, 1.0f + 0.3f * force, 0.5f, 0.5f), t);
						case 5:
						{
							float swirl = force * 1.5f * (1.0f - radius);
							return Mix(sampleRotated(a, u, v, swirl, zoom, 0.5f, 0.5f), sampleRotated(b, u, v, -swirl, zoom, 0.5f, 0.5f), t);
						}
						case 6: return Mix(sampleRotated(a, u + 0.15f * force, v, angle, zoom, 0.5f, 0.5f), sampleRotated(b, u - 0.15f * force, v, -angle, zoom, 0.5f, 0.5f), t);
						case 7: return Mix(sampleRotated(a, u, v, angle, 1.0f, 0.5f, 0.5f) * (1.0f - 0.18f * force), sampleRotated(b, u, v, -angle, 1.0f, 0.5f, 0.5f) * (1.0f - 0.18f * force), t);
						case 8: return Mix(sampleRotated(a, u, v, angle, 1.0f + 0.35f * force, 0.5f, 0.5f), sampleRotated(b, u, v, -angle, 1.0f + 0.35f * force, 0.5f, 0.5f), t);
						default: return Mix(sampleRotated(a, u, v, angle * 0.8f, zoom, 0.5f, 0.5f), sampleRotated(b, u, v, angle * 0.8f, zoom, 0.5f, 0.5f), t) + FromHue(colorQ * 0.09f + 0.1f, 0.7f, 1.0f) * (0.08f * force);
					}
				});
				break;

			case 4: // Flip
				paint([&](float u, float v)
				{
					float squeeze = std::max(0.03f, std::fabs(std::cos(pi * t)));
					float blend = SmoothStep(0.25f, 0.75f, t);
					auto flipU = [&](const Picture& picture) { return picture.Smooth(0.5f + (u - 0.5f) / squeeze, v); };
					auto flipV = [&](const Picture& picture) { return picture.Smooth(u, 0.5f + (v - 0.5f) / squeeze); };
					switch (variant)
					{
						case 0: return Mix(flipU(a), flipU(b), blend);
						case 1: return Mix(flipV(a), flipV(b), blend);
						case 2: return Mix(a.Smooth(0.5f + (u - 0.5f) / squeeze, 0.5f + (v - 0.5f) / squeeze), b.Smooth(0.5f + (u - 0.5f) / squeeze, 0.5f + (v - 0.5f) / squeeze), blend);
						case 3: return Mix(zoomed(a, 0.5f + (u - 0.5f) / squeeze, v, 1.0f + 0.15f * force, 0.08f * force), zoomed(b, 0.5f + (u - 0.5f) / squeeze, v, 1.0f + 0.15f * force, 0.08f * force), blend);
						case 4: return Mix(a.Smooth(0.5f + (u - 0.5f) / squeeze + 0.15f * force * (v - 0.5f), v), b.Smooth(0.5f + (u - 0.5f) / squeeze - 0.15f * force * (v - 0.5f), v), blend);
						case 5: return Mix(zoomed(a, 0.5f + (u - 0.5f) / squeeze, v, 1.0f + 0.25f * force, 0.05f * force), zoomed(b, 0.5f + (u - 0.5f) / squeeze, v, 1.0f + 0.25f * force, 0.05f * force), blend);
						case 6:
						{
							float part = SmoothStep(0.25f, 0.75f, t + (u - 0.5f) * 0.5f);
							return Mix(flipU(a), flipU(b), part);
						}
						case 7: return Mix(a.Smooth(0.5f + (u - 0.5f) / squeeze + (u < 0.5f ? -1.0f : 1.0f) * 0.08f * force, v), b.Smooth(0.5f + (u - 0.5f) / squeeze + (u < 0.5f ? -1.0f : 1.0f) * 0.08f * force, v), blend);
						case 8: return Mix(zoomed(a, 0.5f + (u - 0.5f) / squeeze, v, 1.0f, 0.2f * force), zoomed(b, 0.5f + (u - 0.5f) / squeeze, v, 1.0f, 0.2f * force), blend);
						default: return Mix(sampleRotated(a, 0.5f + (u - 0.5f) / squeeze, v, 0.5f * force, 1.0f, 0.5f, 0.5f), sampleRotated(b, 0.5f + (u - 0.5f) / squeeze, v, 0.5f * force, 1.0f, 0.5f, 0.5f), blend);
					}
				});
				break;

			case 5: // Fold
				paint([&](float u, float v)
				{
					auto crease = [&](float line) { return Pulse(line, 0.0f, 0.035f) * force; };
					float waveU = std::sin(v * 2.0f * pi + phase);
					float waveV = std::sin(u * 2.0f * pi + phase);
					Shade shade;
					float foldLine = 0.0f;
					switch (variant)
					{
						case 0: shade = Mix(a.Smooth(u + 0.12f * force * waveU, v), b.Smooth(u - 0.12f * force * waveU, v), t); foldLine = u - t; break;
						case 1: shade = Mix(a.Smooth(u, v + 0.12f * force * waveV), b.Smooth(u, v - 0.12f * force * waveV), t); foldLine = v - t; break;
						case 2:
						{
							float s = (u + v) * 0.5f;
							shade = Mix(a.Smooth(u + 0.10f * force * waveV, v + 0.10f * force * waveU), b.Smooth(u - 0.10f * force * waveV, v - 0.10f * force * waveU), t);
							foldLine = s - t;
							break;
						}
						case 3: shade = Mix(a.Smooth(u + 0.10f * force * std::sin(u * 6.0f * pi + phase), v), b.Smooth(u - 0.10f * force * std::sin(u * 6.0f * pi + phase), v), t); foldLine = std::sin(u * 6.0f * pi) * 0.5f; break;
						case 4: shade = Mix(a.Smooth(u + 0.08f * force * waveU, v + 0.08f * force * waveV), b.Smooth(u - 0.08f * force * waveU, v - 0.08f * force * waveV), t); foldLine = (u + v) * 0.5f - t; break;
						case 5:
						{
							float tri = std::sin((u + v) * 4.0f * pi + phase);
							shade = Mix(a.Smooth(u + 0.12f * force * tri, v - 0.12f * force * tri), b.Smooth(u - 0.12f * force * tri, v + 0.12f * force * tri), t);
							foldLine = (u - v) * 0.5f - (t - 0.5f) * 0.5f;
							break;
						}
						case 6: shade = Mix(a.Smooth(u + 0.12f * force * std::sin(v * 10.0f * pi + p * 4.0f), v), b.Smooth(u - 0.12f * force * std::sin(v * 10.0f * pi + p * 4.0f), v), t); foldLine = std::sin(v * 10.0f * pi) * 0.5f; break;
						case 7:
						{
							float side = (u - 0.5f) * 2.0f;
							shade = Mix(a.Smooth(u + 0.10f * force * side, v), b.Smooth(u - 0.10f * force * side, v), t);
							foldLine = std::fabs(u - 0.5f) - 0.25f * force;
							break;
						}
						case 8:
						{
							float edge = t * 1.4f - 0.2f;
							float coord = u + 0.10f * force * std::sin(v * 2.0f * pi + phase);
							float part = SmoothStep(edge + 0.08f, edge - 0.08f, coord);
							shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
							foldLine = coord - edge;
							break;
						}
						default:
						{
							float turn = (t - 0.5f) * 1.2f + 0.12f * force * waveU;
							shade = Mix(sampleRotated(a, u, v, turn, 1.0f + 0.1f * force, 0.5f, 0.5f), sampleRotated(b, u, v, -turn, 1.0f + 0.1f * force, 0.5f, 0.5f), t);
							foldLine = u - t;
							break;
						}
					}
					float line = crease(foldLine);
					return shade * (1.0f - 0.22f * line) + white * (0.10f * line);
				});
				break;

			case 6: // Blur
				paint([&](float u, float v)
				{
					float blur = 0.28f * force;
					float zoom = 1.0f + 0.15f * force;
					switch (variant)
					{
						case 0: return Mix(zoomed(a, u, v, zoom, blur), zoomed(b, u, v, zoom, 0.0f), t);
						case 1: return Mix(zoomed(a, u, v, 1.0f, blur), zoomed(b, u, v, 1.0f, blur), t);
						case 2:
						{
							float part = SmoothStep(-0.15f, 0.15f, t * 1.4f - 0.2f - u);
							return Mix(zoomed(a, u, v, zoom, blur), zoomed(b, u, v, zoom, blur), part);
						}
						case 3: return Mix(zoomed(a, u, v, 1.0f + 0.1f * force, 0.3f * force), zoomed(b, u, v, 1.0f + 0.1f * force, 0.3f * force), t);
						case 4:
						{
							Shade sa, sb;
							for (int i = 0; i < 5; i++)
							{
								float shift = 0.12f * force * (i / 4.0f - 0.5f);
								sa = sa + a.Smooth(u + shift, v);
								sb = sb + b.Smooth(u + shift, v);
							}
							return Mix(sa * 0.2f, sb * 0.2f, t);
						}
						case 5:
						{
							float d = 0.05f * force;
							Shade sa = { a.At(u + d, v).red, a.At(u, v).green, a.At(u - d, v).blue };
							Shade sb = { b.At(u + d, v).red, b.At(u, v).green, b.At(u - d, v).blue };
							return Mix(sa, sb, t);
						}
						case 6: return Mix(zoomed(a, u, v, 1.0f + 0.1f * force, 0.25f * force), zoomed(b, u, v, 1.0f + 0.1f * force, 0.25f * force), t) + white * (0.10f * force);
						case 7:
						{
							float part = SmoothStep(-0.2f, 0.2f, t * 1.4f - 0.2f - v);
							return Mix(zoomed(a, u, v, zoom, blur), zoomed(b, u, v, zoom, blur), part);
						}
						case 8: return Mix(zoomed(a, u, v, 1.0f + 0.25f * force, 0.3f * force), zoomed(b, u, v, 1.0f + 0.25f * force, 0.3f * force), t);
						default:
						{
							Shade sa, sb;
							for (int i = 0; i < 5; i++)
							{
								float angle = 0.8f * force * (i / 4.0f - 0.5f);
								sa = sa + sampleRotated(a, u, v, angle, 1.0f + 0.1f * force, 0.5f, 0.5f);
								sb = sb + sampleRotated(b, u, v, angle, 1.0f + 0.1f * force, 0.5f, 0.5f);
							}
							return Mix(sa * 0.2f, sb * 0.2f, t);
						}
					}
				});
				break;

			case 7: // Beam
				paint([&](float u, float v)
				{
					float edge = -0.2f + 1.4f * t;
					float x = (u - 0.5f) * ratio;
					float y = v - 0.5f;
					float radius = std::sqrt(x * x + y * y) / maxRadius;
					float angle = std::atan2(y, x);
					Shade color = FromHue(0.05f + colorQ * 0.09f, 0.78f, 1.0f);
					Shade shade;
					switch (variant)
					{
						case 0:
						{
							float part = SmoothStep(edge + 0.08f, edge - 0.08f, u);
							shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
							return shade + color * (Pulse(u - edge, 0.0f, 0.08f) * 0.35f * force) + white * (Pulse(u - edge, 0.0f, 0.02f) * 0.2f * force);
						}
						case 1:
						{
							float coord = (u + v) * 0.5f;
							float part = SmoothStep(edge + 0.08f, edge - 0.08f, coord);
							shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
							return shade + color * (Pulse(coord - edge, 0.0f, 0.08f) * 0.35f * force) + white * (Pulse(coord - edge, 0.0f, 0.02f) * 0.2f * force);
						}
						case 2: return Mix(a.Smooth(u, v), b.Smooth(u, v), t) + white * (Pulse(p, 0.5f, 0.18f) * 0.35f * force);
						case 3:
						{
							float part = SmoothStep(edge + 0.08f, edge - 0.08f, u);
							shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
							return shade + color * (Pulse(u - edge, 0.0f, 0.13f) * 0.4f * force) + white * (Pulse(u - edge, 0.0f, 0.03f) * 0.2f * force);
						}
						case 4:
						{
							float coord = (u + v) * 0.5f;
							float part = SmoothStep(edge + 0.08f, edge - 0.08f, coord);
							shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
							return shade + Shade{ 255.0f, 180.0f, 90.0f } * (Pulse(coord - edge, 0.0f, 0.10f) * 0.38f * force);
						}
						case 5:
						{
							float coord = v;
							float part = SmoothStep(edge + 0.08f, edge - 0.08f, coord);
							shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
							return shade + Shade{ 100.0f, 190.0f, 255.0f } * (Pulse(coord - edge, 0.0f, 0.10f) * 0.38f * force);
						}
						case 6:
						{
							shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							float rays = Pulse(std::sin(angle * 10.0f + p * 6.0f), 1.0f, 0.35f) * force;
							return shade + color * (rays * 0.22f) + white * (Pulse(radius, 0.0f, 0.08f) * 0.25f * force);
						}
						case 7: return Mix(a.Smooth(u, v), b.Smooth(u, v), t) + white * (Pulse(p, 0.5f, 0.12f) * 0.45f * force);
						case 8:
						{
							shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							float ring = Pulse(radius, t * 0.8f, 0.06f) * force;
							return shade + color * (ring * 0.4f) + white * (Pulse(radius, t * 0.8f, 0.02f) * 0.2f * force);
						}
						default:
						{
							shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							float aura = Pulse(radius, 0.0f, 0.5f) * force;
							return shade + color * (aura * 0.22f);
						}
					}
				});
				break;

			case 8: // Wave
				paint([&](float u, float v)
				{
					float x = (u - 0.5f) * ratio;
					float y = v - 0.5f;
					float radius = std::sqrt(x * x + y * y) / maxRadius;
					float edge = -0.2f + 1.4f * t;
					float dx = 0.0f;
					float dy = 0.0f;
					switch (variant)
					{
						case 0:
						{
							float coord = u + 0.10f * force * std::sin(v * 4.0f * pi + p * 5.0f);
							float part = SmoothStep(edge + 0.1f, edge - 0.1f, coord);
							return Mix(a.Smooth(u, v), b.Smooth(u, v), part) + FromHue(0.5f + colorQ * 0.05f, 0.7f, 1.0f) * (Pulse(coord - edge, 0.0f, 0.1f) * 0.18f * force);
						}
						case 1:
						{
							float coord = v + 0.10f * force * std::sin(u * 4.0f * pi + p * 5.0f);
							float part = SmoothStep(edge + 0.1f, edge - 0.1f, coord);
							return Mix(a.Smooth(u, v), b.Smooth(u, v), part) + FromHue(0.5f + colorQ * 0.05f, 0.7f, 1.0f) * (Pulse(coord - edge, 0.0f, 0.1f) * 0.18f * force);
						}
						case 2:
						{
							float ripple = 0.05f * force * std::sin(radius * 18.0f - p * 8.0f);
							dx = ripple * (u - 0.5f) / std::max(0.05f, radius);
							dy = ripple * (v - 0.5f) / std::max(0.05f, radius);
							return Mix(a.Smooth(u + dx, v + dy), b.Smooth(u - dx, v - dy), t);
						}
						case 3: dx = 0.08f * force * std::sin(v * 6.0f * pi + p * 4.0f); dy = 0.08f * force * std::sin(u * 6.0f * pi - p * 4.0f); return Mix(a.Smooth(u + dx, v + dy), b.Smooth(u - dx, v - dy), t);
						case 4: dx = 0.12f * force * std::sin(v * 8.0f * pi + p * 3.0f); dy = 0.10f * force * std::sin(u * 5.0f * pi + p * 5.0f); return Mix(a.Smooth(u + dx, v + dy), b.Smooth(u - dx, v - dy), t);
						case 5: dx = 0.14f * force * std::sin(v * 3.0f * pi + p * 5.0f); return Mix(a.Smooth(u + dx, v), b.Smooth(u - dx, v), t);
						case 6: dy = 0.10f * force * std::sin(u * 7.0f * pi + p * 9.0f); return Mix(a.Smooth(u, v + dy), b.Smooth(u, v - dy), t);
						case 7: dx = 0.08f * force * std::sin(v * 4.0f * pi + p * 4.0f); return Mix(zoomed(a, u + dx, v, 1.0f + 0.25f * force, 0.08f * force), zoomed(b, u - dx, v, 1.0f + 0.25f * force, 0.08f * force), t);
						case 8: dx = 0.10f * force * std::sin(v * 4.0f * pi + p * 5.0f); return Mix(a.Smooth(u + dx + 0.1f * force, v), b.Smooth(u - dx - 0.1f * force, v), t);
						default:
						{
							Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							float bands = Pulse(std::sin(u * 8.0f * pi + v * 4.0f * pi + p * 6.0f), 1.0f, 0.35f) * force;
							return shade + FromHue(0.55f + colorQ * 0.04f, 0.65f, 1.0f) * (bands * 0.16f);
						}
					}
				});
				break;

			case 9: // Tiles
				paint([&](float u, float v)
				{
					int count = 3 + (variant % 4);
					float columns = (float)count;
					float rows = (float)count;
					float fx = u * columns;
					float fy = v * rows;
					int tx = std::max(0, std::min(count - 1, (int)fx));
					int ty = std::max(0, std::min(count - 1, (int)fy));
					float localU = fx - tx;
					float localV = fy - ty;
					float order = 0.5f;
					switch (variant)
					{
						case 0: order = 0.05f + 0.9f * Scatter(tx, ty, 701); break;
						case 1: order = 0.05f + 0.9f * (tx + ty) / std::max(1.0f, columns + rows - 2.0f); break;
						case 2: order = 0.05f + 0.9f * std::sqrt(((tx + 0.5f) / columns - 0.5f) * ((tx + 0.5f) / columns - 0.5f) + ((ty + 0.5f) / rows - 0.5f) * ((ty + 0.5f) / rows - 0.5f)) / 0.70710678f; break;
						case 3: order = 0.05f + 0.9f * Scatter(tx, ty, 703); break;
						case 4: order = 0.05f + 0.9f * Scatter(ty, tx, 705); break;
						case 5: order = 0.08f + 0.84f * (float)((tx + ty) % 2) + 0.04f * Scatter(tx, ty, 707); break;
						case 6:
						{
							int shifted = tx + (ty % 2);
							order = 0.05f + 0.9f * (shifted + ty * 0.5f) / (columns + rows * 0.5f - 0.5f);
							break;
						}
						case 7: order = 0.05f + 0.9f * Scatter(tx / 2, ty / 2, 709); break;
						case 8: order = Clamp01(0.05f + 0.9f * (tx / columns + ty / rows) * 0.5f + 0.06f * std::sin(p * 5.0f + tx + ty)); break;
						default: order = 0.05f + 0.9f * Scatter(tx, ty, 711); break;
					}
					order = Clamp01(order);
					bool useB = order < t;
					float localT = Clamp01((t - order * 0.85f) / 0.15f);
					Shade shade;
					if (variant == 2 || variant == 3 || variant == 9)
					{
						float zoom = 1.0f + 0.12f * force * std::sin(order * pi);
						float cx = (tx + 0.5f) / columns;
						float cy = (ty + 0.5f) / rows;
						if (variant == 9)
						{
							float angle = (useB ? -1.0f : 1.0f) * force * 0.35f;
							shade = Mix(sampleRotated(a, u, v, angle, zoom, cx, cy), sampleRotated(b, u, v, -angle, zoom, cx, cy), localT);
						}
						else
						{
							shade = Mix(zoomed(a, u, v, zoom, 0.04f * force), zoomed(b, u, v, zoom, 0.04f * force), useB ? 1.0f : 0.0f);
							shade = Mix(shade, useB ? b.Smooth(u, v) : a.Smooth(u, v), 0.35f * force);
						}
					}
					else
					{
						shade = useB ? b.Smooth(u, v) : a.Smooth(u, v);
						if (variant == 4 || variant == 8)
						{
							float slide = (1.0f - localT) * 0.15f * force;
							shade = useB ? b.Smooth(u - slide, v) : a.Smooth(u + slide, v);
						}
					}
					float seam = std::max(Pulse(localU, 0.0f, 0.035f) + Pulse(localU, 1.0f, 0.035f), Pulse(localV, 0.0f, 0.035f) + Pulse(localV, 1.0f, 0.035f));
					shade = shade * (1.0f - 0.18f * seam * force) + white * (0.06f * seam * force);
					return shade;
				});
				break;

			case 10: // Glitch
				paint([&](float u, float v)
				{
					float distance = 0.04f * force;
					switch (variant)
					{
						case 0: return Mix(a.Split(u, v, distance), b.Split(u, v, distance), t);
						case 1:
						{
							float band = std::floor(v * 12.0f + phase);
							float shift = (Scatter((int)band, 1, 711) - 0.5f) * 0.2f * force;
							return Mix(a.Smooth(u + shift, v), b.Smooth(u - shift, v), t);
						}
						case 2:
						{
							int bx = (int)(u * 8.0f);
							int by = (int)(v * 6.0f);
							float dx = (Scatter(bx, by, 713) - 0.5f) * 0.25f * force;
							float dy = (Scatter(bx, by, 715) - 0.5f) * 0.15f * force;
							return Mix(a.Smooth(u + dx, v + dy), b.Smooth(u - dx, v - dy), t);
						}
						case 3:
						{
							Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							float line = Pulse(std::sin(v * 80.0f + p * 30.0f), 1.0f, 0.3f) * force;
							return shade * (1.0f - 0.2f * line) + white * (0.12f * line);
						}
						case 4:
						{
							int bx = (int)(u * 12.0f);
							int by = (int)(v * 9.0f);
							Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							Shade noise = FromHue(Scatter(bx, by, 717) + p, 0.8f, 1.0f);
							return shade + noise * ((Scatter(bx, by, 719) * 0.28f) * force);
						}
						case 5:
						{
							float band = std::floor(v * 18.0f + p * 6.0f);
							float shift = (Scatter((int)band, 2, 721) - 0.5f) * 0.3f * force;
							return Mix(a.Smooth(u + shift, v), b.Smooth(u - shift, v), t);
						}
						case 6:
						{
							int bx = (int)(u * 10.0f);
							float shift = (Scatter(bx, 0, 723) - 0.5f) * 0.3f * force;
							Shade shade = Mix(a.Smooth(u + shift, v), b.Smooth(u - shift, v), t);
							float bars = Pulse(std::sin(u * 30.0f + p * 8.0f), 1.0f, 0.25f) * force;
							return shade * (1.0f - 0.15f * bars);
						}
						case 7:
						{
							int bx = (int)(u * 20.0f);
							float shift = (Scatter(bx, 2, 725) - 0.5f) * 0.2f * force;
							return Mix(a.Smooth(u, v + shift), b.Smooth(u, v - shift), t);
						}
						case 8: return Mix(a.Split(u, v, distance * 1.5f), b.Split(u, v, distance * 1.5f), t) + white * (Pulse(p, 0.5f, 0.15f) * 0.25f * force);
						default:
						{
							float jump = (Scatter((int)(p * 12.0f), 3, 727) - 0.5f) * 0.25f * force;
							return Mix(a.Split(u + jump, v, distance), b.Split(u - jump, v, distance), t);
						}
					}
				});
				break;

			case 11: // Burst
				paint([&](float u, float v)
				{
					Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
					float x = (u - 0.5f) * ratio;
					float y = v - 0.5f;
					float angle = std::atan2(y, x);
					if (variant == 9)
					{
						float rays = Pulse(std::sin(angle * 12.0f + p * 4.0f), 1.0f, 0.4f) * force;
						shade = shade + FromHue(0.08f + 0.1f * colorQ, 0.8f, 1.0f) * (rays * 0.18f);
					}
					int count = 18 + variant * 2;
					for (int i = 0; i < count; i++)
					{
						float rayAngle = Scatter(i, variant, 731) * 2.0f * pi + p * 0.8f * ((i % 2) == 0 ? 1.0f : -1.0f);
						float reach = (0.08f + 0.55f * Scatter(i, variant, 733)) * (0.4f + 0.6f * eased);
						float px = std::cos(rayAngle) * reach;
						float py = std::sin(rayAngle) * reach;
						float size = 0.015f + 0.025f * Scatter(i, variant, 735);
						float dx = x - px;
						float dy = y - py;
						float d = std::sqrt(dx * dx + dy * dy);
						float alpha = Pulse(d, 0.0f, size * 2.2f) * force;
						Shade color = variant == 0 ? FromHue(0.12f + 0.1f * Scatter(i, 1, 737), 0.7f, 1.0f) : FromHue(0.02f + 0.75f * Scatter(i, 2, 739), 0.85f, 1.0f);
						shade = shade + color * (alpha * 0.45f) + white * (Pulse(d, 0.0f, size * 0.7f) * 0.35f * force);
					}
					return shade;
				});
				break;

			case 12: // Bloom
				paint([&](float u, float v)
				{
					float x = (u - 0.5f) * ratio;
					float y = v - 0.5f;
					float radius = std::sqrt(x * x + y * y) / maxRadius;
					float angle = std::atan2(y, x);
					Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
					Shade color = FromHue(0.08f + colorQ * 0.09f, 0.72f, 1.0f);
					switch (variant)
					{
						case 0:
						{
							float edge = t * 2.2f - 1.1f;
							float part = SmoothStep(1.0f, 0.0f, radius - edge);
							Shade mixed = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
							return mixed + color * (Pulse(radius - edge, 0.0f, 0.08f) * 0.3f * force) + white * (Pulse(radius - edge, 0.0f, 0.02f) * 0.2f * force);
						}
						case 1:
						{
							float star = Pulse(std::sin(angle * 5.0f + p * 3.0f), 1.0f, 0.3f) * Pulse(radius, 0.4f, 0.35f) * force;
							return shade + color * (star * 0.3f);
						}
						case 2: return shade + color * (Pulse(radius, eased * 0.8f, 0.07f) * 0.4f * force) + white * (Pulse(radius, eased * 0.8f, 0.025f) * 0.2f * force);
						case 3: return shade + white * (Pulse(radius, 0.0f, 0.55f) * 0.2f * force);
						case 4: return shade + color * (Pulse(std::sin(angle * 6.0f + p * 4.0f), 1.0f, 0.35f) * Pulse(radius, 0.35f, 0.25f) * 0.32f * force);
						case 5:
						{
							for (int i = 0; i < 4; i++)
							{
								float cx = (Scatter(i, 1, 741) - 0.5f) * 0.7f * ratio;
								float cy = (Scatter(i, 2, 743) - 0.5f) * 0.7f;
								float d = std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy));
								shade = shade + FromHue(0.1f + 0.2f * i + colorQ * 0.05f, 0.7f, 1.0f) * (Pulse(d, 0.0f, 0.16f) * 0.25f * force);
							}
							return shade;
						}
						case 6:
						{
							for (int i = 0; i < 8; i++)
							{
								float cx = (Scatter(i, 3, 745) - 0.5f) * 0.8f * ratio;
								float cy = (Scatter(i, 4, 747) - 0.5f) * 0.8f;
								float r = 0.06f + 0.07f * Scatter(i, 5, 749);
								float d = std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy));
								shade = shade + FromHue(Scatter(i, 6, 751) * 0.7f + colorQ * 0.04f, 0.55f, 1.0f) * (Pulse(d, 0.0f, r) * 0.22f * force);
							}
							return shade;
						}
						case 7: return shade + Shade{ 255.0f, 190.0f, 110.0f } * (Pulse(radius, 0.0f, 0.32f) * 0.28f * force);
						case 8: return shade + white * (Pulse(p, 0.5f, 0.16f) * 0.35f * force);
						default: return shade + white * (SmoothStep(0.45f, 0.75f, radius) * 0.15f * force) + color * (Pulse(radius, 0.72f, 0.1f) * 0.25f * force);
					}
				});
				break;

			case 13: // Drift
				paint([&](float u, float v)
				{
					float dx = 0.0f;
					float dy = 0.0f;
					float zoom = 1.0f;
					float angle = 0.0f;
					switch (variant)
					{
						case 0: dx = 0.18f * force; break;
						case 1: dx = -0.18f * force; break;
						case 2: dy = 0.18f * force; break;
						case 3: dy = -0.18f * force; break;
						case 4: dx = 0.14f * force; dy = 0.12f * force; break;
						case 5: dx = 0.16f * force * (v - 0.5f) * 2.0f; dy = 0.10f * force * (u - 0.5f) * 2.0f; break;
						case 6: zoom = 1.0f + 0.2f * force; break;
						case 7: angle = 0.5f * force; break;
						case 8: zoom = 1.0f + 0.15f * force; dx = 0.08f * force; break;
						default: dx = 0.12f * force * std::sin(p * 6.0f + v * 3.0f); dy = 0.08f * force * std::cos(p * 5.0f + u * 3.0f); break;
					}
					if (variant == 7)
						return Mix(sampleRotated(a, u, v, angle, 1.0f + 0.1f * force, 0.5f, 0.5f), sampleRotated(b, u, v, -angle, 1.0f + 0.1f * force, 0.5f, 0.5f), t);
					return Mix(zoomed(a, u + dx, v + dy, zoom, 0.04f * force), zoomed(b, u - dx, v - dy, zoom, 0.04f * force), t);
				});
				break;

			default: // Prism
				paint([&](float u, float v)
				{
					float distance = 0.035f * force;
					float x = (u - 0.5f) * ratio;
					float y = v - 0.5f;
					float angle = std::atan2(y, x);
					float edge = -0.2f + 1.4f * t;
					switch (variant)
					{
						case 0: return Mix(a.Split(u, v, distance), b.Split(u, v, distance), t);
						case 1:
						{
							Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							float band = Pulse(std::sin((u + v) * 6.0f - p * 8.0f), 1.0f, 0.5f) * force;
							return shade + FromHue((u + v + p) * 0.8f, 0.7f, 1.0f) * (band * 0.2f);
						}
						case 2:
						{
							float coord = (u + v) * 0.5f;
							float part = SmoothStep(edge + 0.1f, edge - 0.1f, coord);
							Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
							float band = Pulse(coord - edge, 0.0f, 0.12f) * force;
							return shade + FromHue(coord + p, 0.8f, 1.0f) * (band * 0.35f) + white * (Pulse(coord - edge, 0.0f, 0.025f) * 0.15f * force);
						}
						case 3: return Mix(zoomed(a, u + distance, v, 1.0f + 0.1f * force, 0.0f), zoomed(b, u - distance, v, 1.0f + 0.1f * force, 0.0f), t);
						case 4:
						{
							float dx = distance * std::cos(angle);
							float dy = distance * std::sin(angle);
							return Mix(a.Split(u + dx, v + dy, distance), b.Split(u + dx, v + dy, distance), t);
						}
						case 5:
						{
							float off = distance * (std::fabs(BonusFract(u * 2.0f + v * 2.0f) - 0.5f) * 2.0f - 0.5f);
							return Mix(a.Split(u + off, v - off, distance), b.Split(u + off, v - off, distance), t);
						}
						case 6:
						{
							Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							float fringe = SmoothStep(0.2f, 0.5f, std::fabs(u - 0.5f) + std::fabs(v - 0.5f)) * force;
							return shade + FromHue(0.05f + u * 0.7f, 0.8f, 1.0f) * (fringe * 0.14f);
						}
						case 7:
						{
							Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							float ripple = Pulse(std::sin(x * 18.0f + y * 12.0f + p * 8.0f), 1.0f, 0.35f) * force;
							return shade + FromHue(0.55f + colorQ * 0.04f, 0.7f, 1.0f) * (ripple * 0.18f);
						}
						case 8:
						{
							Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), t);
							int fx = (int)(u * 7.0f);
							int fy = (int)(v * 7.0f);
							float facet = Pulse(BonusFract((u + v) * 4.0f + Scatter(fx, fy, 761)), 0.5f, 0.12f) * force;
							return shade + FromHue(0.1f + 0.5f * Scatter(fx, fy, 763), 0.75f, 1.0f) * (facet * 0.16f);
						}
						default:
						{
							Shade shade = Mix(a.Split(u, v, distance * 1.5f), b.Split(u, v, distance * 1.5f), t);
							float bloom = Pulse(std::sqrt(x * x + y * y) / maxRadius, 0.0f, 0.55f) * force;
							return shade + FromHue(0.08f + colorQ * 0.08f, 0.7f, 1.0f) * (bloom * 0.16f);
						}
					}
				});
				break;
		}
	}
}

void QuickCut::MixTrendTransition(LookTransition transition, float progress, int width, int height, const unsigned int* first, const unsigned int* second, unsigned int* target)
{
	const Picture a = { first, width, height };
	const Picture b = { second, width, height };
	const Shade white = { 255.0f, 255.0f, 255.0f };
	const Shade black;
	const float p = Clamp01(progress);
	const float eased = SmoothStep(0.0f, 1.0f, p);
	const float force = 1.0f - std::fabs(p * 2.0f - 1.0f); // Strongest in the middle, nothing at both ends.
	const float ratio = (float)width / height;
	const bool isFirst = p < 0.5f;
	const float half = isFirst ? p * 2.0f : p * 2.0f - 1.0f;   // The part of the picture that's shown now.
	const float rest = 1.0f - half;
	auto paint = [&](const auto& getShade) { Paint(width, height, target, getShade); };

	/* Nothing may be left of the other picture at the ends. */
	if (p <= 0.0f || p >= 1.0f)
	{
		std::copy_n(p <= 0.0f ? first : second, (size_t)width * height, target);
		return;
	}

	switch (transition)
	{
		case LookTransition::WhipLeft:
		case LookTransition::WhipRight:
		case LookTransition::WhipUp:
		case LookTransition::WhipDown:
		{
			/* A strip of four pictures rushes by, the two in the middle are the mirrored ones. */
			bool isSideways = transition == LookTransition::WhipLeft || transition == LookTransition::WhipRight;
			bool isBackwards = transition == LookTransition::WhipRight || transition == LookTransition::WhipDown;
			float place = p < 0.5f ? 16.0f * std::pow(p, 5.0f) : 1.0f - 16.0f * std::pow(1.0f - p, 5.0f);
			float speed = 80.0f * std::pow(std::min(p, 1.0f - p), 4.0f);
			float reach = std::min(0.45f, speed * 0.09f);
			const int sampleCount = reach > 0.02f ? 18 : 1;
			paint([&](float u, float v)
			{
				Shade sum;
				float along = isSideways ? u : v;
				if (isBackwards)
					along = 1.0f - along;
				float start = a.GetGrain(u, v);
				for (int i = 0; i < sampleCount; i++)
				{
					float strip = along + place * 3.0f + reach * ((i + start) / sampleCount - 0.5f);
					float shown = strip < 2.0f ? strip : strip - 3.0f;
					if (isBackwards)
						shown = 1.0f - shown;
					const Picture& picture = strip < 2.0f ? a : b;
					sum = sum + (isSideways ? picture.At(shown, v) : picture.At(u, shown));
				}
				return sum * (1.0f / sampleCount);
			});
			break;
		}

		case LookTransition::SpinBlur:
		{
			float angle = isFirst ? half * half * half * pi : -rest * rest * rest * pi;
			float blur = 0.5f * force * force;
			float zoom = 1.0f + 0.7f * force;
			const Picture& picture = isFirst ? a : b;
			float cosines[13];
			float sines[13];
			for (int i = 0; i < 13; i++)
			{
				cosines[i] = std::cos(angle + blur * (i / 12.0f - 0.5f));
				sines[i] = std::sin(angle + blur * (i / 12.0f - 0.5f));
			}
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio / zoom;
				float y = (v - 0.5f) / zoom;
				Shade sum;
				for (int i = 0; i < 13; i++)
					sum = sum + picture.At((x * cosines[i] - y * sines[i]) / ratio + 0.5f, x * sines[i] + y * cosines[i] + 0.5f);
				return sum * (1.0f / 13.0f);
			});
			break;
		}

		case LookTransition::ZoomPunch:
			paint([&](float u, float v) { return isFirst ? a.Zoomed(u, v, 1.0f + 2.2f * half * half * half, 0.45f * half * half) : b.Zoomed(u, v, 1.0f + 0.6f * rest * rest * rest, 0.3f * rest * rest); });
			break;

		case LookTransition::ZoomPullOut:
			paint([&](float u, float v) { return isFirst ? a.Zoomed(u, v, 1.0f - 0.6f * half * half, 0.35f * half * half) : b.Zoomed(u, v, 1.0f + 1.6f * rest * rest * rest, 0.4f * rest * rest); });
			break;

		case LookTransition::Warp:
		{
			/* Light speed: the middle runs away, the colors come apart towards the edges. */
			float zoom = isFirst ? 1.0f + 5.0f * half * half * half : 1.0f + 3.0f * rest * rest * rest;
			const Picture& picture = isFirst ? a : b;
			paint([&](float u, float v)
			{
				float x = u - 0.5f;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y);
				float bend = 1.0f / (1.0f + force * force * 4.0f * distance);
				float split = 0.07f * force * force;
				Shade red = picture.Zoomed(0.5f + x * bend * (1.0f + split), 0.5f + y * bend * (1.0f + split), zoom, 0.5f * force * force);
				Shade blue = picture.Zoomed(0.5f + x * bend * (1.0f - split), 0.5f + y * bend * (1.0f - split), zoom, 0.5f * force * force);
				float glow = std::exp(-distance * distance * 18.0f) * 190.0f * force * force * force;
				return Shade{ red.red + glow, (red.green + blue.green) * 0.5f + glow, blue.blue + glow };
			});
			break;
		}

		case LookTransition::FlashBang:
		{
			float light = p < 0.3f ? p / 0.3f : std::pow((1.0f - p) / 0.7f, 2.0f);
			light = light * light * 1.05f;
			const Picture& picture = p < 0.3f ? a : b;
			paint([&](float u, float v)
			{
				Shade shade = picture.Zoomed(u, v, 1.0f + 0.12f * light, 0.0f);
				return Mix(shade * (1.0f + light * 1.5f), white, light);
			});
			break;
		}

		case LookTransition::ShakeCut:
		{
			int moment = (int)(p * 14.0f);
			float strength = 0.12f * force;
			float moveX = (Scatter(moment, 1) - 0.5f) * strength;
			float moveY = (Scatter(moment, 2) - 0.5f) * strength * 1.6f;
			float angle = (Scatter(moment, 3) - 0.5f) * 0.16f * force;
			float zoom = 1.0f + 0.25f * force;
			float cosine = std::cos(angle);
			float sine = std::sin(angle);
			const Picture& picture = isFirst ? a : b;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio / zoom;
				float y = (v - 0.5f) / zoom;
				float turnedU = (x * cosine - y * sine) / ratio + 0.5f + moveX;
				float turnedV = x * sine + y * cosine + 0.5f + moveY;
				Shade sum;
				for (int i = 0; i < 5; i++)
					sum = sum + picture.At(turnedU + moveX * i * 0.12f, turnedV + moveY * i * 0.12f);
				return sum * 0.2f;
			});
			break;
		}

		case LookTransition::RgbSplit:
		{
			/* Every color changes at a moment of its own. */
			float distance = 0.09f * force;
			paint([&](float u, float v)
			{
				Shade before = a.Split(u, v, distance);
				Shade behind = b.Split(u, v, -distance);
				return Shade{ before.red + (behind.red - before.red) * SmoothStep(0.25f, 0.5f, p), before.green + (behind.green - before.green) * SmoothStep(0.4f, 0.6f, p), before.blue + (behind.blue - before.blue) * SmoothStep(0.5f, 0.75f, p) };
			});
			break;
		}

		case LookTransition::Mogg:
		{
			/* The first one freezes into cold black and white, the second one hits like a stare. */
			float cold = isFirst ? SmoothStep(0.0f, 0.5f, half) : 1.0f - SmoothStep(0.35f, 1.0f, half);
			float zoom = isFirst ? 1.0f + 0.12f * half : 1.0f + 0.45f * std::pow(rest, 5.0f);
			float light = isFirst ? 0.0f : std::pow(rest, 10.0f);
			float jolt = isFirst ? 0.0f : std::sin(half * 40.0f) * 0.02f * rest * rest * rest;
			const Picture& picture = isFirst ? a : b;
			paint([&](float u, float v)
			{
				Shade shade = picture.Zoomed(u + jolt, v, zoom, isFirst ? 0.0f : 0.15f * rest * rest * rest * rest);
				float gray = (GetLight(shade) - 118.0f) * 1.5f + 96.0f;
				float x = (u - 0.5f) * 1.3f;
				float y = (v - 0.5f) * 1.3f;
				float edge = 1.0f - Clamp01((x * x + y * y) * 1.3f);
				shade = Mix(shade, Shade{ gray * 0.92f, gray * 0.99f, gray * 1.12f } * edge, cold);
				return Mix(shade, white, light);
			});
			break;
		}

		case LookTransition::BassDrop:
		{
			/* Everything is pulled into the dark, then a wave runs through the new picture. */
			paint([&](float u, float v)
			{
				if (isFirst)
				{
					float pull = half * half;
					return a.Zoomed(u, v, 1.0f + 0.35f * pull, 0.2f * pull) * (1.0f - pull * 0.96f);
				}

				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y);
				float wave = (distance - half * 1.3f) / 0.09f;
				float push = std::exp(-wave * wave) * rest;
				float moved = distance > 0.001f ? push * 0.09f / distance : 0.0f;
				Shade shade = b.Smooth(0.5f + (x - x * moved) / ratio, 0.5f + y - y * moved);
				return shade * (0.2f + 0.8f * SmoothStep(0.0f, 0.35f, half)) + white * (push * 0.55f);
			});
			break;
		}

		case LookTransition::StrobeCut:
		{
			/* Both pictures in turn, the second one stays longer every time. */
			static const float cuts[7] = { 0.16f, 0.26f, 0.42f, 0.5f, 0.62f, 0.66f, 1.0f };
			int step = 0;
			while (step < 6 && p >= cuts[step])
				step++;
			bool isSecond = step % 2 == 1 || step == 6;
			float light = step == 3 ? 0.65f : 0.0f;
			const Picture& picture = isSecond ? b : a;
			float zoom = 1.0f + 0.1f * force * (step % 3);
			paint([&](float u, float v) { return Mix(picture.Zoomed(u, v, zoom, 0.0f), white, light); });
			break;
		}

		case LookTransition::NegativeHit:
		{
			/* Four hard looks after each other: negative, black and white, and the same with the next picture. */
			int step = p < 0.2f ? 0 : p < 0.35f ? 1 : p < 0.5f ? 2 : p < 0.65f ? 3 : p < 0.8f ? 4 : 5;
			const Picture& picture = isFirst ? a : b;
			paint([&](float u, float v)
			{
				Shade shade = picture.Zoomed(u, v, 1.0f + 0.2f * force, 0.0f);
				if (step == 1 || step == 4)
					return Shade{ 255.0f - shade.red, 255.0f - shade.green, 255.0f - shade.blue };
				if (step == 2 || step == 3)
				{
					float gray = GetLight(shade) > 110.0f ? 255.0f : 0.0f;
					return step == 2 ? Shade{ gray, gray, gray } : Shade{ 255.0f - gray, (255.0f - gray) * 0.12f, (255.0f - gray) * 0.16f };
				}
				return shade;
			});
			break;
		}

		case LookTransition::Slices:
			paint([&](float u, float v)
			{
				float line = (v + (u - 0.5f) * 0.35f) * 7.0f;
				int slice = (int)std::floor(line);
				float own = Clamp01((p * 1.5f - Scatter(slice, 4) * 0.5f));
				own = own * own * own;
				float moved = u + ((slice & 1) == 0 ? own : -own) * 1.02f;
				if (moved < 0.0f || moved >= 1.0f)
				{
					float edge = std::min(std::fabs(moved), std::fabs(moved - 1.0f));
					return b.At(u, v) * (0.6f + 0.4f * std::max(Clamp01(edge * 9.0f), p * p * p));
				}
				return a.At(moved, v);
			});
			break;

		case LookTransition::LightLeak:
		{
			float swell = std::sin(p * pi);
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.At(u, v), b.At(u, v), SmoothStep(-0.25f, 0.25f, p * 1.5f - 0.25f - u));
				float place = u - (p * 1.9f - 0.45f) + (Cloud(v * 2.0f + 3.0f, p * 3.0f) - 0.5f) * 0.5f;
				float glow = std::exp(-place * place * 9.0f) * swell;
				float core = std::exp(-place * place * 45.0f) * swell;
				return Shade{ shade.red + 300.0f * glow, shade.green + 130.0f * glow + 130.0f * core, shade.blue + 30.0f * glow + 120.0f * core };
			});
			break;
		}

		case LookTransition::FilmRoll:
		{
			/* A strip of film with black bars between its pictures. */
			float moved = (p < 0.5f ? 8.0f * p * p * p * p : 1.0f - 8.0f * std::pow(1.0f - p, 4.0f)) * 4.0f;
			float reach = 0.16f * force;
			float bar = 0.035f * std::min(1.0f, force * 5.0f);
			paint([&](float u, float v)
			{
				Shade sum;
				for (int i = 0; i < 7; i++)
				{
					float strip = v + moved + reach * (i / 6.0f - 0.5f);
					int tile = (int)std::floor(strip);
					float inside = strip - tile;
					if (inside < bar || inside > 1.0f - bar)
						continue;
					sum = sum + (tile <= 0 || tile == 2 ? a : b).At(u, inside);
				}
				return sum * (1.0f / 7.0f);
			});
			break;
		}

		case LookTransition::TapeRewind:
		{
			int moment = (int)(p * 24.0f);
			const Picture& picture = isFirst ? a : b;
			paint([&](float u, float v)
			{
				int line = (int)(v * 90.0f);
				float roll = v + force * force * 2.0f * (isFirst ? p : p - 1.0f);
				float tear = std::exp(-std::pow((v - std::fmod(p * 3.0f, 1.0f)) * 9.0f, 2.0f));
				float moved = ((Scatter(line, moment) - 0.5f) * 0.05f + tear * 0.16f * (Scatter(line, moment, 5) - 0.2f)) * force;
				Shade shade = picture.Split(u + moved, roll, 0.014f * force);
				float gray = GetLight(shade);
				shade = Mix(shade, Shade{ gray * 0.95f, gray, gray * 1.08f }, 0.45f * force);
				float dust = Scatter((int)(u * 160.0f), line, moment) < 0.03f * force + tear * 0.3f * force ? 150.0f : 0.0f;
				return shade * (1.0f - 0.18f * force * (float)(line & 1)) + white * (dust / 255.0f);
			});
			break;
		}

		case LookTransition::TvOff:
		{
			/* The old tube: a line, a dot, and back. */
			float close = isFirst ? half : rest;
			float high = std::max(0.004f, 1.0f - SmoothStep(0.0f, 0.65f, close));
			float wide = std::max(0.004f, 1.0f - SmoothStep(0.6f, 1.0f, close));
			const Picture& picture = isFirst ? a : b;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) / wide;
				float y = (v - 0.5f) / high;
				if (std::fabs(x) > 0.5f || std::fabs(y) > 0.5f)
				{
					float distance = std::max(0.0f, std::fabs(v - 0.5f) - high * 0.5f) * 26.0f + std::max(0.0f, std::fabs(u - 0.5f) - wide * 0.5f) * 14.0f;
					return Shade{ 140.0f, 180.0f, 255.0f } * (std::exp(-distance) * close * 0.7f);
				}
				return Mix(picture.At(x + 0.5f, y + 0.5f), white, close * close * 1.2f);
			});
			break;
		}

		case LookTransition::Shatter:
		{
			/* Triangles that fall out one after the other, from the middle outwards. */
			const int columns = ratio >= 1.0f ? 7 : 4;
			const int rowCount = ratio >= 1.0f ? 4 : 7;
			std::vector<Shard> shards;
			for (int i = 0; i < columns * rowCount * 2; i++)
			{
				int column = i / 2 % columns;
				int row = i / 2 / columns;
				Shard shard;
				shard.isLower = i % 2 == 1;
				shard.centerU = (column + 0.5f) / columns;
				shard.centerV = (row + 0.5f) / rowCount;
				float outU = shard.centerU - 0.5f;
				float outV = shard.centerV - 0.5f;
				float start = std::sqrt(outU * outU + outV * outV) * 0.45f + Scatter(i, 7) * 0.12f;
				float time = Clamp01((p - start) / 0.55f);
				float angle = (Scatter(i, 9) - 0.5f) * 5.0f * time * time;
				shard.u = shard.centerU + outU * time * 0.9f + (Scatter(i, 11) - 0.5f) * time * 0.3f;
				shard.v = shard.centerV - 0.25f * time * Scatter(i, 13) + 1.7f * time * time;
				shard.cosine = std::cos(angle);
				shard.sine = std::sin(angle);
				shard.scale = time < 1.0f ? 1.0f - 0.35f * time : 0.0f;
				shards.push_back(shard);
			}
			paint([&](float u, float v)
			{
				for (size_t i = 0; i < shards.size(); i++)
				{
					const Shard& shard = shards[i];
					if (shard.scale <= 0.0f)
						continue;

					float x = (u - shard.u) * ratio / shard.scale;
					float y = (v - shard.v) / shard.scale;
					float insideU = (x * shard.cosine + y * shard.sine) / ratio * columns + 0.5f;
					float insideV = (y * shard.cosine - x * shard.sine) * rowCount + 0.5f;
					if (insideU < 0.0f || insideU > 1.0f || insideV < 0.0f || insideV > 1.0f || (insideU + insideV > 1.0f) != shard.isLower)
						continue;

					Shade shade = a.At(shard.centerU + (insideU - 0.5f) / columns, shard.centerV + (insideV - 0.5f) / rowCount);
					float turned = std::fabs(shard.sine);
					return shade * (1.0f - 0.3f * turned) + white * (0.16f * turned);
				}
				return b.At(u, v) * (0.55f + 0.45f * eased);
			});
			break;
		}

		case LookTransition::Swirl:
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y);
				float inside = std::max(0.0f, 1.0f - distance / (0.62f * std::max(1.0f, ratio)));
				float angle = inside * inside * 13.0f * force * force * (isFirst ? 1.0f : -1.0f);
				float cosine = std::cos(angle);
				float sine = std::sin(angle);
				float turnedU = (x * cosine - y * sine) / ratio + 0.5f;
				float turnedV = x * sine + y * cosine + 0.5f;
				return Mix(a.Smooth(turnedU, turnedV), b.Smooth(turnedU, turnedV), SmoothStep(0.4f, 0.6f, p));
			});
			break;

		case LookTransition::Ripple:
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y);
				float wave = std::sin(distance * 34.0f - p * 22.0f) * 0.035f * force;
				float movedU = u + (distance > 0.001f ? x / distance / ratio * wave : 0.0f);
				float movedV = v + (distance > 0.001f ? y / distance * wave : 0.0f);
				Shade shade = Mix(a.Smooth(movedU, movedV), b.Smooth(movedU, movedV), SmoothStep(-0.3f, 0.3f, p * 1.9f - 0.4f - distance));
				return shade * (1.0f + wave * 7.0f);
			});
			break;

		case LookTransition::PageTurn:
		{
			/* The page is folded over a slanted line that runs to the left. */
			float fold = 1.2f - 1.4f * eased;
			paint([&](float u, float v)
			{
				float line = fold + (0.5f - v) * 0.3f;
				if (u >= line)
				{
					float shadow = std::exp(-(u - line) * 9.0f) * 0.55f * std::min(1.0f, force * 4.0f);
					return b.At(u, v) * (1.0f - shadow);
				}

				float back = 2.0f * line - u;
				if (back < 1.0f)
				{
					float bend = (line - u) / std::max(0.05f, 1.0f - line);
					return Mix(a.At(back, v), white, 0.62f) * (0.72f + 0.28f * Clamp01(bend * 3.0f));
				}
				return a.At(u, v) * (1.0f - 0.35f * std::exp(-(back - 1.0f) * 12.0f) * std::min(1.0f, force * 4.0f));
			});
			break;
		}

		case LookTransition::Cube:
		{
			float edge = 1.0f - eased;
			float depth = 0.32f * force;
			paint([&](float u, float v)
			{
				bool isLeft = u < edge;
				float inside = isLeft ? u / std::max(0.0001f, edge) : (u - edge) / std::max(0.0001f, 1.0f - edge);
				float nearness = isLeft ? inside : 1.0f - inside;
				float high = 1.0f - depth * (1.0f - nearness);
				float y = (v - 0.5f) / high + 0.5f;
				if (y < 0.0f || y > 1.0f)
					return black;
				float light = 1.0f - 0.65f * (isLeft ? eased : 1.0f - eased);
				return (isLeft ? a : b).At(inside, y) * light;
			});
			break;
		}

		case LookTransition::HeartOpen:
		case LookTransition::StarOpen:
		{
			bool isHeart = transition == LookTransition::HeartOpen;
			float size = p * p * (isHeart ? 1.9f : 2.9f) * std::max(1.0f, std::max(ratio, 1.0f / ratio) * 0.8f) * (ratio < 1.0f ? ratio * 1.4f : 1.0f) + 0.0001f;
			float turned = isHeart ? 0.0f : (1.0f - p) * 1.4f;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio / size;
				float y = (0.5f - v) / size;
				float outside = 0.0f; // Below 0 = inside of the shape.
				if (isHeart)
				{
					x *= 1.25f;
					y = y * 1.25f + 0.12f;
					float lifted = y - std::sqrt(std::fabs(x)) * 0.55f;
					outside = std::sqrt(x * x + lifted * lifted) - 0.8f;
				}
				else
				{
					float angle = std::atan2(x, y) + turned;
					float wedge = std::fabs(std::fmod(angle + 4.0f * pi + pi / 5.0f, 2.0f * pi / 5.0f) - pi / 5.0f) / (pi / 5.0f);
					outside = std::sqrt(x * x + y * y) - (1.0f - 0.58f * std::pow(wedge, 0.7f));
				}
				if (outside < 0.0f)
					return b.At(u, v);
				float border = 0.06f * std::min(1.0f, p * 8.0f) / std::max(0.4f, size);
				return outside < border ? (isHeart ? Shade{ 255.0f, 70.0f, 110.0f } : Shade{ 255.0f, 214.0f, 50.0f }) : a.At(u, v);
			});
			break;
		}

		case LookTransition::Blinds:
			paint([&](float u, float v)
			{
				float strip = u * 9.0f;
				float inside = strip - std::floor(strip);
				float own = SmoothStep(0.0f, 1.0f, Clamp01(p * 1.6f - std::floor(strip) / 9.0f * 0.6f));
				if (inside < own)
					return b.At(u, v);
				return a.At(u, v) * (1.0f - 0.6f * own);
			});
			break;

		case LookTransition::Checkerboard:
		{
			const float cells = 6.0f;
			paint([&](float u, float v)
			{
				float x = u * cells * std::max(1.0f, ratio);
				float y = v * cells / std::min(1.0f, ratio);
				float start = ((std::floor(x) + 0.5f) / (cells * std::max(1.0f, ratio)) + (std::floor(y) + 0.5f) * std::min(1.0f, ratio) / cells) * 0.3f + (((int)x + (int)y) % 2 == 0 ? 0.0f : 0.12f);
				float turn = Clamp01((p - start * 0.75f) / 0.45f);
				float wide = std::fabs(std::cos(turn * pi));
				float inside = x - std::floor(x) - 0.5f;
				if (std::fabs(inside) > wide * 0.5f)
					return black;
				float shownU = (std::floor(x) + 0.5f + inside / std::max(0.01f, wide)) / (cells * std::max(1.0f, ratio));
				return (turn < 0.5f ? a : b).At(shownU, v) * (0.45f + 0.55f * wide);
			});
			break;
		}

		case LookTransition::PaperTear:
		{
			float moved = eased * eased * 0.72f;
			float shown = std::min(1.0f, p * 5.0f);
			paint([&](float u, float v)
			{
				auto getEdge = [](float place) { return 0.5f + (Cloud(place * 5.0f, 1.0f) - 0.5f) * 0.2f + (Cloud(place * 40.0f, 7.0f) - 0.5f) * 0.025f; };
				for (int side = -1; side <= 1; side += 2)
				{
					/* The halves turn a little while they go. */
					float place = u - side * moved - side * (v - 0.5f) * moved * 0.25f;
					float inside = (place - getEdge(v)) * side;
					if (inside < 0.0f || place < 0.0f || place > 1.0f)
						continue;
					float paper = 0.016f + 0.014f * Cloud(v * 60.0f, 3.0f + side);
					return inside < paper * shown ? Shade{ 246.0f, 243.0f, 236.0f } : a.At(place, v);
				}
				float closest = std::min(std::fabs(u - moved - getEdge(v)), std::fabs(u + moved - getEdge(v)));
				return b.At(u, v) * (1.0f - 0.5f * std::exp(-closest * 22.0f) * (1.0f - eased));
			});
			break;
		}

		case LookTransition::AnimeLines:
		{
			int moment = (int)(p * 16.0f);
			const Picture& picture = isFirst ? a : b;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y);
				int ray = (int)((std::atan2(y, x) + pi) * 26.0f);
				float start = 0.16f + 0.5f * Scatter(ray, moment) + 0.7f * (1.0f - std::min(1.0f, force * 2.2f));
				Shade shade = picture.Zoomed(u, v, isFirst ? 1.0f + 0.5f * half * half : 1.0f + 0.5f * rest * rest, 0.12f * force);
				if (Scatter(ray, moment, 3) < 0.55f && distance > start)
					return Scatter(ray, moment, 8) < 0.7f ? white : black;
				return shade;
			});
			break;
		}

		case LookTransition::Ink:
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float cloud = Cloud(u * 4.0f * ratio + 9.0f, v * 4.0f) * 0.6f + Cloud(u * 13.0f * ratio, v * 13.0f + 5.0f) * 0.3f + Cloud(u * 40.0f * ratio, v * 40.0f) * 0.1f;
				float distance = std::sqrt(x * x + y * y) / std::max(1.0f, ratio) + cloud * 0.55f - p * 1.35f + 0.02f;
				if (distance < 0.0f)
					return b.At(u, v);
				return a.At(u, v) * SmoothStep(0.02f, 0.13f, distance);
			});
			break;

		case LookTransition::BounceIn:
		{
			float top = Bounce(p) - 1.0f;
			paint([&](float u, float v)
			{
				float place = v - top;
				return place < 1.0f ? b.At(u, std::max(0.0f, place)) : a.At(u, v) * (1.0f - 0.5f * p);
			});
			break;
		}

		case LookTransition::Aura:
			paint([&](float u, float v)
			{
				/* Violet flames climb from the bottom. */
				float cloud = Cloud(u * 6.0f * ratio, v * 3.5f + p * 4.0f) * 0.65f + Cloud(u * 17.0f * ratio, v * 9.0f + p * 9.0f) * 0.35f;
				float distance = (1.0f - v) + cloud * 0.5f - p * 1.75f + 0.12f;
				Shade shade = distance > 0.0f ? a.At(u, v) : b.At(u, v);
				float glow = std::exp(-distance * distance * (distance > 0.0f ? 40.0f : 260.0f)) * std::min(1.0f, force * 5.0f);
				float core = std::exp(-distance * distance * 900.0f) * std::min(1.0f, force * 5.0f);
				return Shade{ shade.red + 150.0f * glow + 105.0f * core, shade.green + 40.0f * glow + 200.0f * core, shade.blue + 255.0f * glow };
			});
			break;

		case LookTransition::Snapshot:
		{
			/* A flash, and the first picture falls away as a photo. */
			float light = p < 0.12f ? p / 0.12f : std::max(0.0f, 1.0f - (p - 0.12f) / 0.2f);
			float shrink = SmoothStep(0.1f, 0.4f, p);
			float fall = Clamp01((p - 0.5f) / 0.5f);
			float scale = 1.0f - 0.4f * shrink;
			float angle = -0.12f * shrink - 0.5f * fall * fall;
			float top = 1.6f * fall * fall;
			float cosine = std::cos(angle);
			float sine = std::sin(angle);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio / scale;
				float y = (v - 0.5f - top) / scale;
				float insideU = (x * cosine + y * sine) / ratio + 0.5f;
				float insideV = y * cosine - x * sine + 0.5f;
				float frame = 0.05f * shrink;
				Shade shade;
				if (insideU >= 0.0f && insideU <= 1.0f && insideV >= 0.0f && insideV <= 1.0f)
					shade = a.At(insideU, insideV);
				else if (insideU >= -frame / ratio && insideU <= 1.0f + frame / ratio && insideV >= -frame && insideV <= 1.0f + frame * 2.6f)
					shade = { 250.0f, 250.0f, 247.0f };
				else
					shade = b.At(u, v) * (0.5f + 0.5f * SmoothStep(0.4f, 0.9f, p));
				return Mix(shade, white, light * light);
			});
			break;
		}

		/* ---------- Hype, mogg and trend ---------- */

		case LookTransition::Heartbeat:
		{
			const float beat = Pulse(p, 0.22f, 0.075f) + 0.85f * Pulse(p, 0.68f, 0.075f);
			const float zoom = 1.0f + 0.20f * beat;
			const float cutFlash = Pulse(p, 0.5f, 0.028f);
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				const Picture& picture = isFirst ? a : b;
				Shade shade = picture.Zoomed(u, v, zoom, 0.0f);
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				float ring = 0.0f;
				for (int i = 0; i < 2; i++)
				{
					float center = i == 0 ? 0.22f : 0.68f;
					float age = p - center;
					if (age <= 0.0f)
						continue;
					float radius = age * 2.8f;
					float width = 0.045f + age * 0.04f;
					float part = (distance - radius) / width;
					ring += std::exp(-part * part) * std::exp(-age * 5.0f) * (i == 0 ? 1.0f : 0.8f);
				}
				float vignette = SmoothStep(0.25f, 1.0f, distance) * beat;
				shade = shade * (1.0f - 0.18f * vignette);
				shade = shade + Shade{ 255.0f, 40.0f, 95.0f } * (ring * 0.9f);
				return Mix(shade, Shade{ 255.0f, 225.0f, 238.0f }, cutFlash * 0.75f);
			});
			break;
		}

		case LookTransition::PhonkDrift:
		{
			const float place = SmoothStep(0.0f, 1.0f, p);
			const float zoom = 1.0f + 0.10f * force;
			const float shear = 0.10f * force;
			const float split = (0.006f + 0.032f * force) / zoom;
			const float blurReach = 0.045f * force;
			const int samples = force > 0.04f ? 7 : 1;
			const float seamU = 1.0f - place;
			paint([&](float u, float v)
			{
				float leanV = v + (u - 0.5f) * shear;
				Shade sum;
				float start = a.GetGrain(u, v);
				for (int i = 0; i < samples; i++)
				{
					float offset = (i + start) / samples - 0.5f;
					float sampleU = 0.5f + (u - 0.5f + offset * blurReach) / zoom;
					float strip = sampleU + place;
					float atU = strip < 1.0f ? strip : strip - 1.0f;
					atU = std::max(0.0f, std::min(1.0f, atU));
					const Picture& picture = strip < 1.0f ? a : b;
					Shade red = picture.At(atU + split, leanV);
					Shade green = picture.At(atU, leanV);
					Shade blue = picture.At(atU - split, leanV);
					sum = sum + Shade{ red.red, green.green, blue.blue };
				}
				Shade shade = sum * (1.0f / samples);
				float seamPart = (u - seamU) * ratio / 0.10f;
				float seam = std::exp(-seamPart * seamPart) * force;
				shade = shade + Shade{ 190.0f, 25.0f, 95.0f } * (seam * 0.35f);
				float gray = GetLight(shade);
				shade = Mix(shade, Shade{ gray * 1.04f + 10.0f, gray, gray * 1.02f + 10.0f }, 0.18f * force);
				return shade;
			});
			break;
		}

		case LookTransition::Datamosh:
		{
			const int cols = ratio >= 1.0f ? std::max(8, (int)std::lround(16.0f * ratio)) : 16;
			const int rows = ratio >= 1.0f ? 16 : std::max(8, (int)std::lround(16.0f / ratio));
			const float lag = 0.025f * force;
			const int corruptMoment = (int)(p * 18.0f);
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int cx = std::max(0, std::min(cols - 1, (int)gx));
				int cy = std::max(0, std::min(rows - 1, (int)gy));
				float fx = gx - cx;
				float fy = gy - cy;
				float h1 = Scatter(cx, cy, 3);
				float h2 = Scatter(cx, cy, 7);
				float h3 = Scatter(cx, cy, 11);
				float h4 = Scatter(cx, cy, 17);
				float start = 0.16f + h1 * 0.44f;
				float switchPart = SmoothStep(start, start + 0.14f, p);
				float rowTear = (Scatter(cy, (int)(p * 24.0f), 5) - 0.5f) * 0.16f * force * (h2 > 0.72f ? 1.0f : 0.2f);
				float jitterX = (h3 - 0.5f) * 0.06f * force + rowTear;
				float smear = (h4 - 0.5f) * 0.42f * force;
				float av = v + (h2 - 0.5f) * 0.05f * force;
				float au = u + jitterX + smear * (0.4f + 0.6f * fx);
				Shade first = a.At(au, av) * 0.6f + a.At(au - smear * 0.35f, av) * 0.4f;
				first = Shade{ a.At(au + lag, av).red, first.green, a.At(au - lag, av).blue };
				float bu = u + jitterX * 0.5f - smear * (1.0f - switchPart) * 0.8f;
				Shade second = b.At(bu, av);
				second = Shade{ b.At(bu + lag, av).red, second.green, b.At(bu - lag, av).blue };
				Shade shade = Mix(first, second, switchPart);
				float corrupt = Scatter(cx, cy, corruptMoment + 31);
				if (corrupt < 0.035f * force)
					shade = h2 < 0.5f ? Shade{ 240.0f, 245.0f, 255.0f } : Shade{ 0.0f, 0.0f, 0.0f };
				else if (corrupt > 0.975f - 0.02f * force)
					shade = Shade{ 20.0f, 235.0f, 255.0f } * 0.8f + shade * 0.2f;
				float edge = (fx < 0.06f || fx > 0.94f || fy < 0.06f || fy > 0.94f) ? 0.86f : 1.0f;
				return shade * edge;
			});
			break;
		}

		case LookTransition::FlipCut:
		{
			const float angle = SmoothStep(0.0f, 1.0f, p) * pi;
			const float cosine = std::cos(angle);
			const float sine = std::sin(angle);
			const float absCosine = std::max(0.012f, std::fabs(cosine));
			const bool showFirst = cosine > 0.0f;
			const float glint = Pulse(angle, pi * 0.5f, 0.24f);
			const float edgeGlow = Pulse(std::fabs(cosine), 0.0f, 0.12f);
			paint([&](float u, float v)
			{
				float nx = (u - 0.5f) * 2.0f;
				float ny = (v - 0.5f) * 2.0f;
				float insideX = nx / absCosine;
				float perspective = 1.0f + 0.18f * std::fabs(sine) * insideX * (showFirst ? -1.0f : 1.0f);
				float insideY = ny / std::max(0.35f, perspective);
				float backgroundDistance = std::sqrt(nx * nx * 0.6f + ny * ny);
				Shade background = Mix(Shade{ 14.0f, 18.0f, 44.0f }, Shade{ 3.0f, 4.0f, 14.0f }, Clamp01(backgroundDistance * 0.7f));
				background = background + Shade{ 70.0f, 30.0f, 120.0f } * (Pulse(std::fabs(insideX), 1.0f, 0.18f) * 0.25f * edgeGlow);
				if (std::fabs(insideX) > 1.0f || std::fabs(insideY) > 1.0f)
				{
					float rim = Pulse(std::fabs(insideX), 1.0f, 0.04f);
					Shade outside = background + Shade{ 255.0f, 60.0f, 190.0f } * (rim * 0.55f * (0.3f + edgeGlow));
					return Mix(outside, white, glint * 0.4f * std::exp(-nx * nx * 5.0f));
				}
				float pu = 0.5f + insideX * 0.5f;
				float pv = 0.5f + insideY * 0.5f;
				const Picture& picture = showFirst ? a : b;
				Shade shade = picture.Smooth(pu, pv);
				float light = 0.82f + 0.18f * (showFirst ? -insideX : insideX) * std::fabs(sine) + 0.12f * (1.0f - absCosine);
				shade = shade * light;
				if (showFirst == false)
					shade = Shade{ shade.red * 0.96f, shade.green * 0.98f, shade.blue * 1.05f + 4.0f };
				float fold = Pulse(insideX, showFirst ? 1.0f : -1.0f, 0.04f);
				return Mix(shade, white, Clamp01(glint * 0.55f * fold + glint * 0.25f * std::exp(-nx * nx * 30.0f)));
			});
			break;
		}

		case LookTransition::Paparazzi:
		{
			struct Flash
			{
				float x;
				float y;
				float time;
				float radius;
				float strength;
			};
			std::vector<Flash> flashes;
			for (int i = 0; i < 14; i++)
			{
				float time = 0.06f + 0.62f * (i / 13.0f);
				float x = 0.12f + 0.76f * Scatter(i, 1, 31);
				float y = 0.12f + 0.76f * Scatter(i, 2, 31);
				float radius = 0.045f + 0.05f * Scatter(i, 3, 31);
				float strength = 0.55f + 0.45f * Scatter(i, 4, 31);
				if (i == 7)
				{
					time = 0.49f;
					x = 0.5f;
					y = 0.5f;
					radius = 0.22f;
					strength = 1.0f;
				}
				flashes.push_back({ x, y, time, radius, strength });
			}
			const int moment = (int)(p * 60.0f);
			const float shakeX = (Scatter(moment, 7, 41) - 0.5f) * 0.03f * force;
			const float shakeY = (Scatter(moment, 8, 41) - 0.5f) * 0.02f * force;
			const float zoom = 1.0f + 0.05f * force;
			paint([&](float u, float v)
			{
				const Picture& picture = isFirst ? a : b;
				Shade shade = picture.Zoomed(u + shakeX, v + shakeY, zoom, 0.0f);
				float gray = GetLight(shade);
				shade = Mix(shade, Shade{ gray, gray, gray }, 0.12f * force);
				float light = 0.0f;
				for (const Flash& flash : flashes)
				{
					float age = p - flash.time;
					if (age < 0.0f || age > 0.35f)
						continue;
					float x = (u - flash.x) * ratio;
					float y = v - flash.y;
					float distance = std::sqrt(x * x + y * y);
					float radius = flash.radius * (0.8f + 5.0f * age);
					float decay = std::exp(-age * 14.0f) * flash.strength;
					float falloff = std::exp(-distance * distance / (radius * radius) * 2.5f) * decay;
					float core = std::exp(-distance * distance / (0.0025f + 0.01f * age)) * decay;
					float star = (std::exp(-std::fabs(x) / (0.006f + 0.02f * age)) * std::exp(-std::fabs(y) / (0.12f + 0.2f * age)) + std::exp(-std::fabs(y) / (0.006f + 0.02f * age)) * std::exp(-std::fabs(x) / (0.12f + 0.2f * age))) * decay;
					light += falloff * 0.5f + core * 0.7f + star * 0.55f;
				}
				float bloom = std::min(2.0f, light);
				shade = shade * (1.0f + 0.25f * std::min(1.0f, bloom));
				return Mix(shade, Shade{ 255.0f, 250.0f, 240.0f }, Clamp01(bloom * 0.85f));
			});
			break;
		}

		case LookTransition::Shockwave:
		{
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float front = 1.28f * std::pow(p, 0.85f);
			paint([&](float u, float v)
			{
				float dx = (u - 0.5f) * ratio;
				float dy = v - 0.5f;
				float length = std::sqrt(dx * dx + dy * dy);
				float distance = length / halfDiagonal;
				float part = distance - front;
				float ring = Pulse(part, 0.0f, 0.045f);
				float core = Pulse(part, 0.0f, 0.014f);
				float trail = Pulse(part, 0.0f, 0.16f);
				float dirX = dx / std::max(0.001f, length);
				float dirY = dy / std::max(0.001f, length);
				float push = 0.055f * ring / std::max(distance, 0.04f) * 0.6f;
				float pushRed = 0.055f * ring / std::max(distance, 0.04f) * 0.9f;
				float pushBlue = 0.055f * ring / std::max(distance, 0.04f) * 0.3f;
				const Picture& picture = part < 0.0f ? b : a;
				Shade red = picture.Smooth((dx + dirX * pushRed * halfDiagonal) / ratio + 0.5f, dy + dirY * pushRed * halfDiagonal + 0.5f);
				Shade green = picture.Smooth((dx + dirX * push * halfDiagonal) / ratio + 0.5f, dy + dirY * push * halfDiagonal + 0.5f);
				Shade blue = picture.Smooth((dx + dirX * pushBlue * halfDiagonal) / ratio + 0.5f, dy + dirY * pushBlue * halfDiagonal + 0.5f);
				Shade shade = Shade{ red.red, green.green, blue.blue };
				shade = shade * (1.0f - 0.22f * trail * (part > 0.0f ? 1.0f : 0.0f));
				float strength = 0.55f + 0.45f * (1.0f - p);
				shade = shade + white * (core * strength * 0.9f);
				shade = shade + Shade{ 80.0f, 200.0f, 255.0f } * (ring * strength * 0.55f);
				shade = shade + Shade{ 255.0f, 70.0f, 190.0f } * (trail * strength * 0.18f);
				return shade;
			});
			break;
		}

		case LookTransition::PaintPop:
		{
			struct Blob
			{
				float angle;
				float travel;
				float radius;
				float seed;
				Shade color;
			};
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const Shade paints[6] = { { 255.0f, 55.0f, 170.0f }, { 45.0f, 220.0f, 255.0f }, { 255.0f, 220.0f, 50.0f }, { 255.0f, 120.0f, 35.0f }, { 130.0f, 255.0f, 80.0f }, { 170.0f, 80.0f, 255.0f } };
			std::vector<Blob> blobs;
			blobs.push_back({ 0.0f, 0.0f, 0.86f, Scatter(0, 0, 51), paints[0] });
			for (int i = 0; i < 6; i++)
				blobs.push_back({ i * pi / 3.0f + 0.35f, 0.95f + 0.10f * Scatter(i, 5, 51), 0.64f + 0.10f * Scatter(i, 6, 51), Scatter(i, 7, 51), paints[(i + 1) % 6] });
			const float grow = 0.04f + 0.72f * std::pow(p, 1.15f);
			const float travel = 1.05f * std::pow(p, 1.6f);
			const float wobbleAmount = 1.0f - SmoothStep(0.86f, 0.96f, p);
			const float zoom = 1.0f + 0.08f * (1.0f - p);
			paint([&](float u, float v)
			{
				float dx = (u - 0.5f) * ratio / halfDiagonal;
				float dy = (v - 0.5f) / halfDiagonal;
				float best = 1000.0f;
				Shade bestColor;
				for (const Blob& blob : blobs)
				{
					float bx = std::cos(blob.angle) * blob.travel * travel;
					float by = std::sin(blob.angle) * blob.travel * travel;
					float px = dx - bx;
					float py = dy - by;
					float distance = std::sqrt(px * px + py * py);
					float angle = std::atan2(py, px);
					float wobble = 1.0f + wobbleAmount * (0.16f * std::sin(angle * 4.0f + blob.seed * 20.0f + p * 6.0f) + 0.08f * std::sin(angle * 7.0f - p * 10.0f + blob.seed * 9.0f));
					float q = distance / std::max(0.001f, blob.radius * grow * wobble);
					if (q < best)
					{
						best = q;
						bestColor = blob.color;
					}
				}
				if (best < 1.0f)
				{
					Shade shade = b.Zoomed(u, v, zoom, 0.0f);
					float rim = SmoothStep(0.80f, 0.93f, best);
					shade = Mix(shade, Mix(bestColor, white, 0.18f), rim * 0.96f);
					shade = Mix(shade, white, SmoothStep(0.965f, 1.0f, best) * 0.45f);
					return shade;
				}
				Shade shade = a.Zoomed(u, v, 1.0f + 0.04f * force, 0.0f);
				shade = shade * 0.78f;
				float glow = (1.0f - SmoothStep(1.0f, 1.38f, best)) * 0.22f;
				return Mix(shade, bestColor, glow);
			});
			break;
		}

		case LookTransition::LockIn:
		{
			const float barsIn = SmoothStep(0.0f, 0.20f, p);
			const float barsOut = 1.0f - SmoothStep(0.72f, 1.0f, p);
			const float barHeight = 0.17f * barsIn * barsOut;
			const float cutFlash = Pulse(p, 0.5f, 0.045f);
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				if (v < barHeight || v > 1.0f - barHeight)
				{
					float edge = std::min(std::fabs(v - barHeight), std::fabs(v - (1.0f - barHeight)));
					return Shade{ 3.0f, 4.0f, 8.0f } + Shade{ 40.0f, 70.0f, 120.0f } * (Pulse(edge, 0.0f, 0.006f) * 0.6f);
				}
				const Picture& picture = isFirst ? a : b;
				float zoom = isFirst ? 1.0f + 0.07f * SmoothStep(0.0f, 0.5f, p) : 1.0f + 0.16f * std::pow(rest, 3.0f);
				Shade shade = picture.Zoomed(u, v, zoom, isFirst ? 0.0f : 0.25f * rest * rest);
				float gray = GetLight(shade);
				if (isFirst)
				{
					float cold = SmoothStep(0.02f, 0.42f, p);
					float steel = (gray - 128.0f) * 1.45f + 128.0f;
					Shade coldShade{ steel * 0.88f, steel * 0.98f, steel * 1.14f + 8.0f };
					shade = Mix(shade, coldShade, cold * 0.92f) * (1.0f - 0.18f * cold);
				}
				else
				{
					float punch = 1.0f - SmoothStep(0.5f, 0.9f, p);
					float saturation = 1.0f + 0.55f * punch;
					float contrast = 1.0f + 0.35f * punch;
					shade = Mix(Shade{ gray, gray, gray }, shade, saturation);
					shade = Shade{ (shade.red - 128.0f) * contrast + 128.0f, (shade.green - 128.0f) * contrast + 128.0f, (shade.blue - 128.0f) * contrast + 128.0f };
					shade = Shade{ shade.red * 0.95f, shade.green * 0.99f, shade.blue * 1.08f + 4.0f } * (1.0f + 0.08f * punch);
				}
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				shade = shade * (1.0f - 0.22f * distance * distance);
				return Mix(shade, Shade{ 225.0f, 240.0f, 255.0f }, cutFlash * 0.82f);
			});
			break;
		}

		case LookTransition::HypeBeam:
		{
			const float position = -0.35f + p * 2.1f;
			paint([&](float u, float v)
			{
				float along = u * 0.8f + v * 0.6f;
				float part = along - position;
				float glow = Pulse(part, 0.0f, 0.065f);
				float core = Pulse(part, 0.0f, 0.014f);
				float trail = part < 0.0f ? Pulse(part, 0.0f, 0.28f) : 0.0f;
				float shift = 0.05f * glow;
				const Picture& picture = part < 0.0f ? b : a;
				float split = 0.008f * force + 0.045f * glow;
				Shade shade = picture.Split(u + 0.5f * shift, v + 0.5f * shift, split);
				float streak = std::pow(std::max(0.0f, std::sin((u * 0.8f - v * 0.6f) * 90.0f + p * 30.0f)), 12.0f);
				shade = shade + Shade{ 80.0f, 210.0f, 255.0f } * (trail * (0.20f + 0.35f * streak));
				shade = shade + Shade{ 255.0f, 45.0f, 185.0f } * (trail * 0.22f + glow * 0.45f);
				shade = shade + Shade{ 120.0f, 235.0f, 255.0f } * (glow * 0.55f);
				shade = Mix(shade, white, Clamp01(core * 0.95f + trail * 0.08f));
				float outsideBeam = Pulse(part, 0.0f, 0.6f);
				return shade * (0.9f + 0.1f * outsideBeam);
			});
			break;
		}

		case LookTransition::BeatGrid:
		{
			const int cols = ratio >= 1.0f ? 12 : 7;
			const int rows = ratio >= 1.0f ? std::max(4, (int)std::lround(12.0f / ratio)) : 12;
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float beat = Pulse(p, 0.24f, 0.06f) + Pulse(p, 0.76f, 0.06f);
			const float zoom = 1.0f + 0.035f * beat;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int cx = std::max(0, std::min(cols - 1, (int)gx));
				int cy = std::max(0, std::min(rows - 1, (int)gy));
				float fx = gx - cx;
				float fy = gy - cy;
				float cellU = (cx + 0.5f) / cols;
				float cellV = (cy + 0.5f) / rows;
				float dx = (cellU - 0.5f) * ratio / halfDiagonal;
				float dy = (cellV - 0.5f) / halfDiagonal;
				float distance = std::sqrt(dx * dx + dy * dy);
				float start = 0.10f + 0.48f * distance + 0.07f * Scatter(cx, cy, 5);
				float t = Clamp01((p - start) / 0.24f);
				float flip = std::fabs(std::cos(t * pi));
				float flipScale = std::max(0.015f, flip);
				float bounce = 1.0f + 0.10f * std::sin(t * pi);
				float localX = (fx - 0.5f) / flipScale + 0.5f;
				float localY = (fy - 0.5f) / bounce + 0.5f;
				const Picture& picture = t < 0.5f ? a : b;
				float sampleU = 0.5f + ((cx + localX) / cols - 0.5f) / zoom;
				float sampleV = 0.5f + ((cy + localY) / rows - 0.5f) / zoom;
				Shade shade = localX < 0.0f || localX > 1.0f || localY < 0.0f || localY > 1.0f ? Shade{ 5.0f, 6.0f, 14.0f } : picture.At(sampleU, sampleV);
				float border = std::min(std::min(fx, 1.0f - fx), std::min(fy, 1.0f - fy));
				float edge = 1.0f - SmoothStep(0.045f, 0.10f, border);
				float pulseEdge = std::sin(t * pi);
				Shade neon = ((cx + cy) & 1) == 0 ? Shade{ 255.0f, 40.0f, 190.0f } : Shade{ 60.0f, 225.0f, 255.0f };
				shade = Mix(shade, neon, Clamp01(edge * (0.16f * force + 0.75f * pulseEdge)));
				shade = shade + Shade{ 255.0f, 230.0f, 255.0f } * (Pulse(flip, 0.0f, 0.12f) * pulseEdge * 0.25f);
				return shade;
			});
			break;
		}

		/* ---------- Travel ---------- */

		case LookTransition::WindowSeat:
		{
			const float presence = SmoothStep(0.0f, 0.14f, p);
			const float grow = 0.02f + 0.88f * SmoothStep(0.0f, 0.62f, p);
			const float fill = SmoothStep(0.52f, 0.88f, p);
			const float hh0 = 0.5f;
			const float hw0 = 0.65f * hh0 / ratio;
			const float hw = hw0 * grow + 1.75f * fill;
			const float hh = hh0 * grow + 1.75f * fill;
			paint([&](float u, float v)
			{
				float dx = (u - 0.5f) * 2.0f;
				float dy = (v - 0.5f) * 2.0f;
				float q = std::pow(std::pow(std::fabs(dx) / hw, 4.0f) + std::pow(std::fabs(dy) / hh, 4.0f), 0.25f);
				float cloud = Cloud(u * 4.5f * ratio + p * 1.5f, v * 4.5f + 3.0f) * 0.6f + Cloud(u * 11.0f * ratio - p * 2.0f, v * 11.0f + 1.0f) * 0.4f;
				cloud = SmoothStep(0.52f, 0.82f, cloud);
				if (q < 0.93f)
				{
					float insideEffect = (1.0f - fill) * presence;
					float zoom = 1.0f + 0.04f * (1.0f - q) * insideEffect;
					Shade shade = b.Zoomed(u, v, zoom, 0.0f);
					float glare = std::exp(-std::pow(((u - 0.5f) * 0.8f + (v - 0.5f) * 0.6f + 0.12f) / 0.055f, 2.0f)) * 0.10f * (1.0f - fill);
					shade = shade + white * glare;
					float wisp = cloud * Pulse(q, 0.86f, 0.10f) * 0.45f * insideEffect;
					return Mix(shade, white, wisp);
				}
				if (q < 1.0f)
				{
					float vertical = Clamp01(0.5f - dy / (2.0f * hh));
					Shade frame = Shade{ 230.0f, 237.0f, 246.0f } * (0.80f + 0.20f * vertical);
					float innerRim = SmoothStep(0.90f, 0.93f, q) * (1.0f - SmoothStep(0.93f, 0.955f, q));
					frame = frame + white * (innerRim * 0.35f);
					frame = frame * (1.0f - 0.25f * SmoothStep(0.97f, 1.0f, q));
					return Mix(frame, Shade{ 245.0f, 249.0f, 255.0f }, cloud * 0.55f);
				}
				Shade outside = a.Zoomed(u, v, 1.0f + 0.04f * presence, 0.0f);
				float shadow = Pulse(q, 1.0f, 0.10f);
				outside = outside * ((1.0f - 0.34f * presence) * (1.0f - 0.35f * shadow * presence));
				return Mix(outside, Shade{ 205.0f, 220.0f, 238.0f }, cloud * 0.18f * presence * shadow);
			});
			break;
		}

		case LookTransition::Postcard:
		{
			const float marginFraction = 0.045f;
			const float shrink = SmoothStep(0.0f, 0.42f, p);
			const float scaleA = 1.0f - 0.32f * shrink;
			const float angleA = -0.055f * shrink;
			const float centerXA = 0.5f - 0.065f * shrink;
			const float centerYA = 0.5f + 0.025f * shrink;
			const float borderA = marginFraction * scaleA * shrink;
			const float bVisible = SmoothStep(0.22f, 0.34f, p);
			const float enter = SmoothStep(0.28f, 0.62f, p);
			const float fill = SmoothStep(0.62f, 0.95f, p);
			const float scaleB = (0.60f + 0.10f * enter + 0.43f * fill) * bVisible;
			const float angleB = 0.10f * (1.0f - enter) + 0.03f * enter * (1.0f - fill);
			const float centerXB = 0.82f + (0.53f - 0.82f) * enter + (0.5f - 0.53f) * fill;
			const float centerYB = 0.84f + (0.49f - 0.84f) * enter + (0.5f - 0.49f) * fill;
			const float borderScaleB = bVisible * (1.0f - SmoothStep(0.84f, 0.95f, p));
			auto toLocal = [ratio](float u, float v, float centerX, float centerY, float angle, float& localX, float& localY)
			{
				float x = (u - centerX) * ratio;
				float y = v - centerY;
				float cosine = std::cos(angle);
				float sine = std::sin(angle);
				localX = (x * cosine + y * sine) / ratio;
				localY = -x * sine + y * cosine;
			};
			paint([&](float u, float v)
			{
				float grain = Scatter((int)(u * width * 0.25f), (int)(v * height * 0.25f), 9);
				Shade shade = Mix(Shade{ 46.0f, 62.0f, 84.0f }, Shade{ 20.0f, 27.0f, 42.0f }, Clamp01(v * 0.85f));
				shade = shade + Shade{ 90.0f, 72.0f, 50.0f } * ((grain - 0.5f) * 0.10f);
				shade = shade + Shade{ 120.0f, 85.0f, 50.0f } * (std::exp(-((u - 0.15f) * (u - 0.15f) + (v - 0.1f) * (v - 0.1f)) * 4.0f) * 0.18f);

				float localX = 0.0f;
				float localY = 0.0f;
				toLocal(u, v, centerXA, centerYA, angleA, localX, localY);
				float halfA = scaleA * 0.5f;
				float innerHalfUA = halfA - borderA / ratio;
				float innerHalfVA = halfA - borderA;
				float distanceA = std::max(std::fabs(localX) - halfA, std::fabs(localY) - halfA);
				if (distanceA > 0.0f)
					shade = shade * (1.0f - 0.45f * std::exp(-distanceA / 0.035f));
				if (std::fabs(localX) <= halfA && std::fabs(localY) <= halfA)
				{
					if (std::fabs(localX) <= innerHalfUA && std::fabs(localY) <= innerHalfVA)
					{
						float pu = 0.5f + localX / (2.0f * std::max(0.0001f, innerHalfUA));
						float pv = 0.5f + localY / (2.0f * std::max(0.0001f, innerHalfVA));
						shade = a.Smooth(pu, pv);
						float paperShade = 1.0f - 0.12f * Clamp01((localX / halfA) * 0.5f + (localY / halfA) * 0.5f + 0.2f);
						shade = shade * (0.92f + 0.08f * paperShade);
					}
					else
					{
						float edgeDistance = std::min(innerHalfUA - std::fabs(localX), innerHalfVA - std::fabs(localY));
						float innerShadow = std::exp(-std::max(0.0f, -edgeDistance) / 0.02f);
						shade = Shade{ 244.0f, 239.0f, 226.0f } * (1.0f - 0.18f * innerShadow);
					}
				}

				if (scaleB > 0.001f)
				{
					toLocal(u, v, centerXB, centerYB, angleB, localX, localY);
					float halfB = scaleB * 0.5f;
					float borderB = marginFraction * scaleB * borderScaleB;
					float innerHalfUB = halfB - borderB / ratio;
					float innerHalfVB = halfB - borderB;
					float distanceB = std::max(std::fabs(localX) - halfB, std::fabs(localY) - halfB);
					if (distanceB > 0.0f)
						shade = shade * (1.0f - 0.5f * std::exp(-distanceB / 0.045f));
					if (std::fabs(localX) <= halfB && std::fabs(localY) <= halfB)
					{
						if (std::fabs(localX) <= innerHalfUB && std::fabs(localY) <= innerHalfVB)
						{
							float pu = 0.5f + localX / (2.0f * std::max(0.0001f, innerHalfUB));
							float pv = 0.5f + localY / (2.0f * std::max(0.0001f, innerHalfVB));
							shade = b.Smooth(pu, pv);
							float paperShade = 1.0f - 0.10f * Clamp01((localX / halfB) * 0.5f + (localY / halfB) * 0.5f + 0.2f);
							shade = shade * (0.93f + 0.07f * paperShade);
						}
						else
						{
							float edgeDistance = std::min(innerHalfUB - std::fabs(localX), innerHalfVB - std::fabs(localY));
							float innerShadow = std::exp(-std::max(0.0f, -edgeDistance) / 0.02f);
							shade = Shade{ 247.0f, 243.0f, 232.0f } * (1.0f - 0.16f * innerShadow);
						}
					}
				}
				return shade;
			});
			break;
		}

		case LookTransition::RoadTrip:
			paint([&](float u, float v)
			{
				float edge = p * 1.8f - 0.42f + 0.14f * std::sin(v * pi * 1.7f + p * 2.4f) + 0.05f * std::sin(v * pi * 4.6f - p * 4.2f);
				float roadWidth = 0.055f + 0.075f * v;
				float relative = u - edge;
				if (relative < -roadWidth)
				{
					float nearRoad = Pulse(relative + roadWidth, 0.0f, 0.08f);
					return a.At(u, v) * (1.0f - 0.12f * nearRoad);
				}
				if (relative > roadWidth)
				{
					float nearRoad = Pulse(relative - roadWidth, 0.0f, 0.08f);
					return b.At(u, v) * (1.0f - 0.10f * nearRoad);
				}
				float grain = Scatter((int)(relative * width * 0.5f), (int)(v * height * 0.5f), 17);
				Shade asphalt = Shade{ 44.0f, 46.0f, 52.0f } + Shade{ 30.0f, 30.0f, 32.0f } * (grain - 0.5f);
				float edgeLine = 1.0f - SmoothStep(0.005f, 0.010f, std::fabs(std::fabs(relative) - (roadWidth - 0.014f)));
				asphalt = Mix(asphalt, Shade{ 236.0f, 228.0f, 205.0f }, edgeLine * 0.85f);
				float dashPhase = std::fmod(v * 8.0f - p * 2.5f + 20.0f, 1.0f);
				float centerLine = (1.0f - SmoothStep(0.008f, 0.014f, std::fabs(relative))) * (dashPhase < 0.56f ? 1.0f : 0.0f);
				asphalt = Mix(asphalt, Shade{ 250.0f, 200.0f, 70.0f }, centerLine);
				asphalt = asphalt + Shade{ 255.0f, 200.0f, 120.0f } * (Pulse(std::fabs(relative) - roadWidth, 0.0f, 0.012f) * 0.18f);
				return asphalt;
			});
			break;

		case LookTransition::BoardingPass:
		{
			const float eased = SmoothStep(0.0f, 1.0f, p);
			const float move = eased * 0.58f;
			const float topEdge = 0.5f - move;
			const float bottomEdge = 0.5f + move;
			const float band = 0.024f * SmoothStep(0.0f, 0.08f, p) * (1.0f - SmoothStep(0.9f, 1.0f, p));
			const float sideShift = 0.04f * eased;
			const float shadowFade = 1.0f - SmoothStep(0.88f, 0.99f, p);
			paint([&](float u, float v)
			{
				if (v > topEdge && v < bottomEdge)
				{
					Shade shade = b.At(u, v);
					float distance = std::min(v - topEdge, bottomEdge - v);
					return shade * (1.0f - 0.42f * std::exp(-distance / 0.055f) * shadowFade);
				}
				bool isTop = v <= topEdge;
				float sourceV = isTop ? v + move : v - move;
				float sourceU = isTop ? u + sideShift : u - sideShift;
				if (sourceU < 0.0f || sourceU > 1.0f)
					return b.At(u, v);
				float distanceToEdge = isTop ? (topEdge - v) : (v - bottomEdge);
				if (distanceToEdge < band)
				{
					float holePhase = std::fmod(u * 34.0f + 0.35f, 1.0f);
					float inner = distanceToEdge / std::max(band, 0.0001f);
					Shade paper = Shade{ 244.0f, 237.0f, 219.0f } * (0.92f + 0.08f * inner);
					if (inner < 0.24f)
						paper = Shade{ 34.0f, 150.0f, 170.0f };
					if (holePhase < 0.42f && inner > 0.30f && inner < 0.82f)
						paper = Shade{ 24.0f, 26.0f, 34.0f };
					paper = paper * (1.0f - 0.25f * SmoothStep(0.82f, 1.0f, inner));
					return paper;
				}
				Shade shade = a.At(sourceU, sourceV);
				return shade * (1.0f - 0.28f * std::exp(-(distanceToEdge - band) / 0.06f));
			});
			break;
		}

		case LookTransition::PassportStamp:
		{
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float radius = 1.12f * std::pow(p, 0.64f);
			const Shade ink{ 196.0f, 28.0f, 58.0f };
			const Shade inkDark{ 105.0f, 12.0f, 34.0f };
			const float outerInner = radius - 0.062f;
			const float innerInner = radius - 0.095f;
			const float dim = 1.0f - 0.16f * SmoothStep(0.0f, 0.2f, p);
			paint([&](float u, float v)
			{
				float dx = (u - 0.5f) * ratio;
				float dy = v - 0.5f;
				float length = std::sqrt(dx * dx + dy * dy);
				float distance = length / halfDiagonal;
				float angle = std::atan2(dy, dx);
				if (distance < innerInner)
				{
					Shade shade = b.At(u, v);
					float edgeTint = Pulse(distance, innerInner, 0.05f);
					return Mix(shade, ink, 0.16f * edgeTint);
				}
				if (distance < outerInner)
				{
					float noise = Cloud(angle * 6.0f + 5.0f, distance * 50.0f) * 0.7f + Cloud(angle * 16.0f, distance * 80.0f) * 0.3f;
					float inkMask = SmoothStep(0.30f, 0.50f, noise);
					return Mix(a.At(u, v) * dim, inkDark * 1.05f, inkMask);
				}
				if (distance <= radius + 0.006f)
				{
					float segment = std::fmod((angle + pi) / (2.0f * pi) * 34.0f + p * 0.4f + 40.0f, 1.0f);
					float noise = Cloud(angle * 5.0f + 11.0f, distance * 34.0f + 3.0f) * 0.65f + Cloud(angle * 14.0f, distance * 70.0f + 7.0f) * 0.35f;
					float inkMask = SmoothStep(0.28f, 0.45f, noise);
					if (distance > radius - 0.006f)
						inkMask *= segment < 0.62f ? 1.0f : 0.25f;
					if (inkMask <= 0.02f)
						return a.At(u, v) * dim;
					Shade inkShade = Mix(inkDark, ink, Clamp01((distance - outerInner) / 0.062f));
					inkShade = inkShade * (0.85f + 0.25f * noise);
					return Mix(a.At(u, v) * dim, inkShade, inkMask);
				}
				Shade outside = a.At(u, v) * dim;
				return outside * (1.0f - 0.38f * Pulse(distance, radius, 0.09f));
			});
			break;
		}

		case LookTransition::CloudPass:
		{
			const float zoom = 1.0f + 0.05f * std::sin(p * pi);
			const float presence = SmoothStep(0.0f, 0.08f, p);
			const float sweep = p * 2.1f - 0.38f;
			paint([&](float u, float v)
			{
				float sampleU = 0.5f + (u - 0.5f) / zoom;
				float sampleV = 0.5f + (v - 0.5f) / zoom;
				float cloud = Cloud(u * 3.4f * ratio + p * 1.7f, v * 3.4f + 4.0f) * 0.55f + Cloud(u * 7.0f * ratio - p * 2.2f, v * 7.0f + 1.0f) * 0.30f + Cloud(u * 15.0f * ratio + 3.0f, v * 15.0f - p * 3.0f) * 0.15f;
				float part = u + (cloud - 0.5f) * 0.55f - sweep;
				float mask = SmoothStep(0.10f, -0.10f, part);
				Shade shade = Mix(a.At(sampleU, sampleV), b.At(sampleU, sampleV), mask);
				shade = shade * (1.0f - 0.16f * Pulse(part, 0.15f, 0.13f) * presence);
				float mist = Pulse(part, 0.0f, 0.14f) * presence;
				float density = 0.62f + 0.38f * SmoothStep(0.35f, 0.75f, cloud);
				Shade mistColor = Mix(Shade{ 240.0f, 246.0f, 255.0f }, white, Clamp01(cloud * 1.2f - 0.1f));
				shade = Mix(shade, mistColor, Clamp01(mist * density));
				return shade + Shade{ 60.0f, 95.0f, 150.0f } * (mist * (1.0f - cloud) * 0.12f);
			});
			break;
		}

		case LookTransition::OceanWave:
		{
			const float presence = SmoothStep(0.0f, 0.12f, p);
			paint([&](float u, float v)
			{
				float edge = p * 2.0f - 0.62f + 0.14f * std::sin(v * pi * 1.7f + p * 2.4f) + 0.05f * std::sin(v * pi * 4.6f - p * 4.2f);
				float waveWidth = 0.15f + 0.05f * std::sin(v * pi * 3.0f + p * 5.0f);
				float crest = edge + waveWidth;
				float cloud = Cloud(u * 16.0f * ratio - p * 3.0f, v * 16.0f - p * 5.0f) * 0.6f + Cloud(u * 34.0f * ratio + 5.0f, v * 34.0f + p * 4.0f) * 0.4f;
				if (u < edge)
				{
					Shade shade = b.At(u, v);
					float nearWave = Pulse(u, edge, 0.09f);
					return Mix(shade, Shade{ 24.0f, 110.0f, 165.0f }, 0.28f * nearWave);
				}
				if (u <= crest)
				{
					float part = (u - edge) / std::max(0.001f, waveWidth);
					Shade water = Mix(Shade{ 8.0f, 62.0f, 130.0f }, Shade{ 42.0f, 178.0f, 214.0f }, Clamp01(part * 0.85f + (cloud - 0.5f) * 0.35f));
					water = Mix(water, Shade{ 150.0f, 235.0f, 245.0f }, SmoothStep(0.58f, 0.82f, cloud) * 0.35f);
					float foam = Pulse(u, crest - 0.018f, 0.03f) * (0.55f + 0.45f * cloud);
					return Mix(water, Shade{ 242.0f, 250.0f, 255.0f }, Clamp01(foam));
				}
				Shade shade = a.At(u, v);
				float ahead = u - crest;
				float foam = Pulse(ahead, 0.0f, 0.035f) * (0.45f + 0.55f * cloud) * presence;
				float droplets = SmoothStep(0.68f, 0.86f, cloud) * Pulse(ahead, 0.0f, 0.10f) * 0.75f * presence;
				shade = Mix(shade, Shade{ 240.0f, 250.0f, 255.0f }, Clamp01(std::max(foam, droplets)));
				return shade * (1.0f - 0.12f * std::exp(-ahead / 0.12f) * presence);
			});
			break;
		}

		case LookTransition::Sunrise:
		{
			const float zoom = 1.0f + 0.04f * std::sin(p * pi);
			const float dawn = SmoothStep(0.0f, 0.12f, p);
			const float sunFade = SmoothStep(0.0f, 0.12f, p) * (1.0f - SmoothStep(0.84f, 0.985f, p));
			paint([&](float u, float v)
			{
				float horizon = 1.12f - p * 1.52f + 0.055f * std::sin(u * pi * 2.0f + p * 3.0f);
				float sunV = 1.18f - p * 1.38f;
				float sunX = (u - 0.5f) * ratio;
				float sunY = v - sunV;
				float sunDistance = std::sqrt(sunX * sunX + sunY * sunY);
				float sunRadius = 0.13f + 0.015f * std::sin(p * pi * 3.0f);
				float sunDisc = 1.0f - SmoothStep(sunRadius - 0.012f, sunRadius + 0.012f, sunDistance);
				float sunGlow = Pulse(sunDistance, 0.0f, 0.28f + 0.08f * p);
				float mask = SmoothStep(horizon - 0.012f, horizon + 0.012f, v);
				Shade first = a.Zoomed(u, v, zoom, 0.0f);
				float warm = Pulse(v, horizon, 0.30f);
				first = first * (1.0f - 0.28f * SmoothStep(0.0f, 0.55f, p));
				first = Mix(first, Shade{ 255.0f, 135.0f, 75.0f }, 0.36f * warm * dawn * (1.0f - 0.3f * p));
				first = first + Shade{ 255.0f, 120.0f, 55.0f } * (warm * 0.16f * dawn);
				Shade second = b.Zoomed(u, v, zoom, 0.0f);
				float warmth = 1.0f - p;
				second = Shade{ second.red * (1.0f + 0.08f * warmth), second.green * (1.0f + 0.03f * warmth), second.blue * (1.0f - 0.05f * warmth) };
				second = second + Shade{ 255.0f, 150.0f, 80.0f } * (0.12f * warm);
				Shade shade = Mix(first, second, mask);
				shade = shade + Shade{ 255.0f, 165.0f, 75.0f } * (sunGlow * 0.42f * sunFade);
				shade = Mix(shade, Shade{ 255.0f, 244.0f, 200.0f }, sunDisc * 0.95f * sunFade);
				float horizonGlow = Pulse(v, horizon, 0.055f);
				float center = Pulse(u, 0.5f, 0.22f);
				shade = shade + Shade{ 255.0f, 145.0f, 65.0f } * (horizonGlow * 0.45f * (0.5f + 0.5f * center));
				shade = Mix(shade, Shade{ 255.0f, 235.0f, 190.0f }, horizonGlow * center * 0.35f);
				float flare = Pulse(v, sunV, 0.012f) * Pulse(u, 0.5f, 0.34f);
				shade = shade + Shade{ 255.0f, 190.0f, 110.0f } * (flare * 0.35f * sunFade);
				return shade;
			});
			break;
		}

		case LookTransition::CompassSpin:
		{
			const float angle = p * 2.0f * pi;
			const float zoom = 1.0f + 0.26f * std::sin(p * pi);
			const float hud = SmoothStep(0.0f, 0.10f, p) * (1.0f - SmoothStep(0.90f, 1.0f, p));
			const float cutFlash = Pulse(p, 0.5f, 0.035f);
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float cosine = std::cos(angle);
			const float sine = std::sin(angle);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float rotatedX = x * cosine + y * sine;
				float rotatedY = -x * sine + y * cosine;
				const Picture& picture = isFirst ? a : b;
				Shade shade = picture.Smooth(0.5f + rotatedX / zoom / ratio, 0.5f + rotatedY / zoom);
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				if (hud > 0.001f)
				{
					float ring = Pulse(distance, 0.62f, 0.005f);
					float tickAngle = std::atan2(y, x) + angle;
					float sector = (tickAngle + pi) / (2.0f * pi) * 36.0f;
					float nearest = std::floor(sector + 0.5f);
					float tickDelta = std::fabs(sector - nearest) * (2.0f * pi / 36.0f) * 0.62f;
					int tickIndex = ((int)nearest % 36 + 36) % 36;
					bool isMajor = tickIndex % 9 == 0;
					bool isNorth = tickIndex == 0;
					float inner = isMajor ? 0.53f : 0.565f;
					float tick = (1.0f - SmoothStep(0.0f, 0.004f, tickDelta)) * SmoothStep(inner - 0.004f, inner + 0.004f, distance) * (1.0f - SmoothStep(0.596f, 0.604f, distance));
					Shade hudColor = isNorth ? Shade{ 255.0f, 75.0f, 85.0f } : isMajor ? Shade{ 120.0f, 220.0f, 255.0f } : Shade{ 235.0f, 245.0f, 255.0f };
					float lineAlpha = Clamp01(ring * 0.55f + tick * (isMajor ? 0.95f : 0.65f)) * hud;
					float outline = Clamp01(Pulse(distance, 0.62f, 0.011f) * 0.35f + tick * 0.15f) * hud;
					shade = Mix(shade, Shade{ 8.0f, 12.0f, 22.0f }, outline);
					shade = Mix(shade, hudColor, lineAlpha);
				}
				shade = shade * (1.0f - 0.18f * force * distance * distance);
				return Mix(shade, white, cutFlash * 0.82f);
			});
			break;
		}

		case LookTransition::GlobeSpin:
		{
			const float tanHalf = 0.95f;
			const float globe = std::sin(p * pi);
			const float rotation = p * pi;
			paint([&](float u, float v)
			{
				float screenX = (u - 0.5f) * 2.0f * tanHalf;
				float screenAngle = std::atan(screenX);
				float worldAngle = screenAngle + rotation;
				bool isSecondHalf = worldAngle > pi * 0.5f;
				float localAngle = isSecondHalf ? worldAngle - pi : worldAngle;
				float clampedAngle = std::max(-1.45f, std::min(1.45f, localAngle));
				float localU = std::max(0.0f, std::min(1.0f, 0.5f + std::tan(clampedAngle) / (2.0f * tanHalf)));
				float limb = std::max(0.0f, std::cos(clampedAngle));
				float curve = 1.0f - 0.16f * (1.0f - limb) * globe;
				float localV = 0.5f + (v - 0.5f) / std::max(0.7f, curve);
				const Picture& picture = isSecondHalf ? b : a;
				Shade shade = picture.Smooth(localU, localV);
				shade = shade * (1.0f - 0.42f * (1.0f - limb) * globe);
				float seam = Pulse(worldAngle, pi * 0.5f, 0.11f);
				float rim = Pulse(std::fabs(localAngle), pi * 0.5f, 0.10f);
				float atmosphere = Clamp01(seam * 0.85f + rim * 0.45f) * globe;
				shade = shade + Shade{ 65.0f, 150.0f, 255.0f } * (atmosphere * 0.65f);
				shade = shade + Shade{ 180.0f, 230.0f, 255.0f } * (Pulse(worldAngle, pi * 0.5f, 0.035f) * 0.55f * globe);
				return shade;
			});
			break;
		}

		/* ---------- Games ---------- */

		case LookTransition::TntBlast:
		{
			/* Only smoke: a thick bank of Minecraft smoke sprites hides the cut, then drifts up and clears. */
			struct SmokePuff
			{
				float startX;
				float startY;
				float moveX;
				float moveY;
				float size;
				float start;
				float fadeStart;
				float end;
				float rotation;
				float spin;
				float tone;
				float opacity;
				int texture;
				int layer;
			};
			const std::vector<SmokeTexture>& textures = GetSmokeTextures();
			const int fieldWidth = std::max(160, std::min(360, (int)std::lround(width / 6.0f)));
			const int fieldHeight = std::max(90, (int)std::lround(fieldWidth / ratio));
			std::vector<SmokePuff> puffs;

			/* The bank lies across the whole frame, so at the cut no pixel of the old or new picture is left open. */
			const int bankCols = ratio >= 1.0f ? 10 : 6;
			const int bankRows = ratio >= 1.0f ? 6 : 10;
			for (int row = 0; row < bankRows; row++)
			{
				for (int col = 0; col < bankCols; col++)
				{
					int index = (int)puffs.size();
					float fadeStart = 0.68f + 0.08f * Scatter(index, 4, 211);
					SmokePuff puff;
					puff.startX = (col + 0.5f) / bankCols + (Scatter(index, 1, 211) - 0.5f) * 0.20f;
					puff.startY = (row + 0.5f) / bankRows + (Scatter(index, 2, 211) - 0.5f) * 0.20f + 0.08f;
					puff.moveX = (Scatter(index, 6, 211) - 0.5f) * 0.14f;
					puff.moveY = -0.12f - 0.14f * Scatter(index, 7, 211);
					puff.size = 0.72f + 0.26f * Scatter(index, 8, 211);
					puff.start = 0.02f + 0.10f * Scatter(index, 3, 211);
					puff.fadeStart = fadeStart;
					puff.end = std::min(0.98f, fadeStart + 0.18f + 0.06f * Scatter(index, 5, 211));
					puff.rotation = Scatter(index, 9, 211) * 2.0f * pi;
					puff.spin = (Scatter(index, 10, 211) - 0.5f) * 1.4f;
					puff.tone = 0.28f + 0.36f * Scatter(index, 11, 211);
					puff.opacity = 0.92f + 0.08f * Scatter(index, 12, 211);
					puff.texture = 2 + index % 5;
					puff.layer = 0;
					puffs.push_back(puff);
				}
			}

			/* Loose puffs fly away from the middle and from the sides, adding motion and depth. */
			for (int i = 0; i < 84; i++)
			{
				float angle = Scatter(i, 1, 223) * 2.0f * pi;
				float speed = 0.34f + 0.62f * Scatter(i, 2, 223);
				bool fromCenter = i < 56;
				float fadeStart = 0.62f + 0.10f * Scatter(i, 5, 223);
				SmokePuff puff;
				if (fromCenter)
				{
					puff.startX = 0.5f + (Scatter(i, 3, 223) - 0.5f) * 0.26f;
					puff.startY = 0.52f + (Scatter(i, 4, 223) - 0.5f) * 0.26f;
					puff.moveX = std::cos(angle) * speed * (float)fieldHeight / fieldWidth;
					puff.moveY = std::sin(angle) * speed;
				}
				else
				{
					puff.startX = 0.04f + 0.92f * Scatter(i, 3, 223);
					puff.startY = 0.08f + 0.88f * Scatter(i, 4, 223);
					puff.moveX = std::cos(angle) * speed * 0.35f * (float)fieldHeight / fieldWidth;
					puff.moveY = -0.18f - 0.42f * Scatter(i, 13, 223);
				}
				puff.size = 0.40f + 0.30f * Scatter(i, 6, 223);
				puff.start = 0.18f * Scatter(i, 7, 223);
				puff.fadeStart = fadeStart;
				puff.end = std::min(0.98f, fadeStart + 0.18f + 0.07f * Scatter(i, 8, 223));
				puff.rotation = Scatter(i, 9, 223) * 2.0f * pi;
				puff.spin = (Scatter(i, 10, 223) - 0.5f) * 2.6f;
				puff.layer = i % 3 == 0 ? 2 : 1;
				puff.tone = puff.layer == 2 ? 0.52f + 0.46f * Scatter(i, 11, 223) : 0.16f + 0.42f * Scatter(i, 11, 223);
				puff.opacity = 0.80f + 0.20f * Scatter(i, 12, 223);
				puff.texture = 2 + (int)(Scatter(i, 14, 223) * 4.99f);
				puffs.push_back(puff);
			}

			OverlayField field;
			field.Reset(fieldWidth, fieldHeight);
			for (int layer = 0; layer <= 2; layer++)
			{
				for (const SmokePuff& puff : puffs)
				{
					if (puff.layer != layer || p < puff.start || p >= puff.end)
						continue;
					float alpha = puff.opacity * SmoothStep(puff.start, puff.start + 0.12f, p) * (1.0f - SmoothStep(puff.fadeStart, puff.end, p));
					if (alpha <= 0.01f)
						continue;
					const SmokeTexture& texture = textures[(size_t)(puff.texture % (int)textures.size())];
					float growth = 0.42f + 0.58f * EaseOutCubic(Clamp01((p - puff.start) / 0.32f));
					float side = puff.size * fieldHeight * growth;
					if (side < 2.0f)
						continue;
					float centerX = puff.startX * fieldWidth + puff.moveX * fieldHeight * (p - puff.start);
					float centerY = puff.startY * fieldHeight + puff.moveY * fieldHeight * (p - puff.start);
					float rotation = puff.rotation + puff.spin * (p - puff.start);
					float cosine = std::cos(rotation);
					float sine = std::sin(rotation);
					float half = side * 0.5f;
					float gray = 58.0f + 165.0f * puff.tone;
					Shade color{ gray, gray, gray };
					int firstX = std::max(0, (int)std::floor(centerX - half * 1.45f));
					int lastX = std::min(fieldWidth - 1, (int)std::ceil(centerX + half * 1.45f));
					int firstY = std::max(0, (int)std::floor(centerY - half * 1.45f));
					int lastY = std::min(fieldHeight - 1, (int)std::ceil(centerY + half * 1.45f));
					for (int y = firstY; y <= lastY; y++)
					{
						for (int x = firstX; x <= lastX; x++)
						{
							float dx = x + 0.5f - centerX;
							float dy = y + 0.5f - centerY;
							float localX = (dx * cosine + dy * sine) / side + 0.5f;
							float localY = (-dx * sine + dy * cosine) / side + 0.5f;
							if (localX < 0.0f || localX >= 1.0f || localY < 0.0f || localY >= 1.0f)
								continue;
							int tx = std::min(texture.width - 1, (int)(localX * texture.width));
							int ty = std::min(texture.height - 1, (int)(localY * texture.height));
							unsigned char mask = texture.mask[(size_t)ty * texture.width + tx];
							if (mask == 0)
								continue;
							field.Paint(x, y, color, alpha * (mask / 255.0f));
						}
					}
				}
			}
			paint([&](float u, float v)
			{
				const Picture& picture = p < 0.5f ? a : b;
				return Over(picture.At(u, v), field.Nearest(u, v));
			});
			break;
		}

		case LookTransition::TetrisDrop:
		{
			struct BlockCell
			{
				int x;
				int y;
			};
			struct Piece
			{
				BlockCell cells[4];
				Shade color;
				float start;
				float land;
			};
			static const int patterns[4][4][2] =
			{
				{ { 0, 0 }, { 0, 1 }, { 0, 2 }, { 1, 0 } },
				{ { 1, 1 }, { 1, 2 }, { 2, 1 }, { 2, 2 } },
				{ { 2, 0 }, { 3, 0 }, { 3, 1 }, { 3, 2 } },
				{ { 0, 3 }, { 1, 3 }, { 2, 3 }, { 3, 3 } },
			};
			static const Shade palette[7] = { { 0.0f, 220.0f, 235.0f }, { 245.0f, 205.0f, 40.0f }, { 165.0f, 70.0f, 235.0f }, { 80.0f, 220.0f, 90.0f }, { 245.0f, 70.0f, 80.0f }, { 60.0f, 110.0f, 245.0f }, { 250.0f, 140.0f, 40.0f } };
			const int rows = ratio >= 1.0f ? 8 : 4 * std::max(2, (int)std::lround(2.0f / ratio));
			const int cols = ratio >= 1.0f ? 4 * std::max(2, (int)std::lround(2.0f * ratio)) : 8;
			std::vector<Piece> pieces;
			for (int macroRow = 0; macroRow < rows / 4; macroRow++)
			{
				for (int macroCol = 0; macroCol < cols / 4; macroCol++)
				{
					bool mirrored = Scatter(macroCol, macroRow, 61) > 0.5f;
					for (int pieceIndex = 0; pieceIndex < 4; pieceIndex++)
					{
						Piece piece;
						int colorIndex = (int)(Scatter(macroCol * 4 + pieceIndex, macroRow * 4 + 3, 67) * 7.0f) % 7;
						piece.color = palette[colorIndex];
						int baseRow = 0;
						for (int k = 0; k < 4; k++)
						{
							int cellX = patterns[pieceIndex][k][0];
							int cellY = patterns[pieceIndex][k][1];
							if (mirrored)
								cellX = 3 - cellX;
							piece.cells[k] = { macroCol * 4 + cellX, macroRow * 4 + cellY };
							baseRow = std::max(baseRow, macroRow * 4 + cellY);
						}
						float bottomFactor = (rows - 1 - baseRow) / (float)std::max(1, rows - 1);
						piece.land = 0.07f + 0.27f * bottomFactor + 0.035f * pieceIndex + 0.025f * Scatter(macroCol * 7 + pieceIndex, macroRow * 5 + 1, 71);
						piece.start = std::max(0.0f, piece.land - (0.16f + 0.04f * Scatter(macroCol, pieceIndex, 73)));
						pieces.push_back(piece);
					}
				}
			}
			const int sub = 4;
			OverlayField field;
			field.Reset(cols * sub, rows * sub);
			for (const Piece& piece : pieces)
			{
				if (p < piece.start)
					continue;
				float fallPart = 1.0f - Clamp01((p - piece.start) / std::max(0.001f, piece.land - piece.start));
				float offsetCells = -(fallPart * fallPart) * (rows * 0.72f + 4.5f);
				for (int k = 0; k < 4; k++)
				{
					const BlockCell& cell = piece.cells[k];
					float clearTime = 0.55f + (rows - 1 - cell.y) * (0.26f / rows);
					if (p >= clearTime)
						continue;
					int left = cell.x * sub;
					int top = (int)std::lround((cell.y + offsetCells) * sub);
					for (int yy = 0; yy < sub; yy++)
					{
						for (int xx = 0; xx < sub; xx++)
						{
							Shade color = piece.color;
							if (yy == 0 || xx == 0)
								color = color * 1.20f + Shade{ 24.0f, 24.0f, 24.0f };
							if (yy == sub - 1 || xx == sub - 1)
								color = color * 0.68f;
							if (yy == 1 && xx == 1)
								color = color + Shade{ 45.0f, 45.0f, 45.0f };
							field.Paint(left + xx, top + yy, color, 1.0f);
						}
					}
				}
			}
			for (int row = 0; row < rows; row++)
			{
				float clearTime = 0.55f + (rows - 1 - row) * (0.26f / rows);
				if (p >= clearTime)
					continue;
				float flash = SmoothStep(clearTime - 0.05f, clearTime, p);
				if (flash > 0.01f)
					field.FillRect(0, row * sub, cols * sub, sub, Shade{ 245.0f, 250.0f, 255.0f }, flash * 0.85f);
			}
			paint([&](float u, float v)
			{
				const Picture& picture = p < 0.5f ? a : b;
				return Over(picture.At(u, v), field.Nearest(u, v));
			});
			break;
		}

		case LookTransition::PixelRespawn:
		{
			const float blockSize = std::max(2.0f, std::min(width, height) / 36.0f);
			const int cols = std::max(8, (int)std::lround(width / blockSize));
			const int rows = std::max(8, (int)std::lround(height / blockSize));
			const float scanY = std::fmod(p * 2.6f, 1.15f) - 0.075f;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int cx = std::max(0, std::min(cols - 1, (int)gx));
				int cy = std::max(0, std::min(rows - 1, (int)gy));
				float fx = gx - cx;
				float fy = gy - cy;
				float dx = (u - 0.5f) * ratio;
				float dy = v - 0.5f;
				float distance = std::sqrt(dx * dx + dy * dy);
				Shade shade = Mix(Shade{ 10.0f, 16.0f, 36.0f }, Shade{ 3.0f, 5.0f, 14.0f }, Clamp01(distance * 1.4f));
				float grid = (fx < 0.04f || fy < 0.04f) ? 1.0f : 0.0f;
				shade = shade + Shade{ 35.0f, 75.0f, 115.0f } * (grid * 0.22f);
				shade = shade + Shade{ 80.0f, 200.0f, 255.0f } * (Pulse(v, scanY, 0.018f) * 0.45f);
				float h1 = Scatter(cx, cy, 1);
				float h2 = Scatter(cx, cy, 2);
				float h3 = Scatter(cx, cy, 3);
				float aStart = h1 * 0.30f;
				float aPart = Clamp01((p - aStart) / 0.20f);
				if (aPart < 1.0f)
				{
					float rise = aPart * aPart * 0.28f;
					float driftX = (h2 - 0.5f) * 0.10f * aPart;
					float scale = 1.0f - aPart * 0.85f;
					float localX = (fx - 0.5f) / std::max(0.05f, scale) + 0.5f;
					float localY = (fy - 0.5f) / std::max(0.05f, scale) + 0.5f;
					if (localX >= 0.0f && localX <= 1.0f && localY >= 0.0f && localY <= 1.0f)
					{
						Shade piece = a.At((cx + localX) / cols + driftX, (cy + localY) / rows - rise);
						piece = Mix(piece, Shade{ 150.0f, 235.0f, 255.0f }, aPart * 0.35f);
						shade = Mix(shade, piece, 1.0f - SmoothStep(0.72f, 1.0f, aPart));
					}
				}
				float bStart = 0.42f + h3 * 0.20f;
				float bPart = Clamp01((p - bStart) / 0.27f);
				if (bPart > 0.0f)
				{
					float fall = (1.0f - bPart) * (1.0f - bPart) * 0.20f;
					float scale = 0.15f + 0.85f * bPart;
					float localX = (fx - 0.5f) / scale + 0.5f;
					float localY = (fy - 0.5f) / scale + 0.5f;
					if (localX >= 0.0f && localX <= 1.0f && localY >= 0.0f && localY <= 1.0f)
					{
						Shade piece = b.At((cx + localX) / cols, (cy + localY) / rows + fall);
						piece = Mix(Shade{ 130.0f, 235.0f, 255.0f }, piece, Clamp01(bPart * 1.5f));
						shade = Mix(shade, piece, SmoothStep(0.0f, 0.35f, bPart));
					}
				}
				return shade;
			});
			break;
		}

		case LookTransition::GameOver:
		{
			PixelTextBitmap text("GAME OVER");
			const float cell = std::min(0.64f * width / text.width, 0.17f * height / text.height);
			const float textLeft = (width - text.width * cell) * 0.5f;
			const float textTop = (height - text.height * cell) * 0.5f - height * 0.02f;
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float textIn = SmoothStep(0.08f, 0.22f, p);
			const float textOut = 1.0f - SmoothStep(0.66f, 0.78f, p);
			const float textAlpha = textIn * textOut;
			const float textPop = 0.82f + 0.18f * EaseOutBack(textIn);
			const float flicker = 0.82f + 0.18f * (Scatter((int)(p * 60.0f), 3, 101) > 0.35f ? 1.0f : 0.4f);
			paint([&](float u, float v)
			{
				float glitch = Clamp01(1.0f - std::fabs(p - 0.72f) / 0.10f);
				int moment = (int)(p * 36.0f);
				int band = (int)(v * 20.0f);
				float bandShift = (Scatter(band, moment, 111) - 0.5f) * 0.42f * glitch * (Scatter(band, 7, 112) < 0.65f ? 1.0f : 0.25f);
				float split = 0.035f * glitch;
				const Picture& picture = p < 0.72f ? a : b;
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				Shade shade;
				if (p < 0.72f)
				{
					float dark = SmoothStep(0.02f, 0.2f, p);
					shade = picture.Split(u + bandShift, v, split);
					float gray = GetLight(shade);
					shade = Mix(shade, Shade{ gray * 0.72f, gray * 0.86f, gray * 1.05f }, 0.80f * dark);
					shade = shade * (1.0f - 0.52f * dark);
					shade = shade + Shade{ 190.0f, 18.0f, 28.0f } * (SmoothStep(0.3f, 1.0f, distance) * dark * 0.55f);
				}
				else
				{
					float settle = 1.0f - SmoothStep(0.72f, 0.95f, p);
					float zoom = 1.0f + 0.06f * settle;
					shade = picture.Split(0.5f + (u + bandShift - 0.5f) / zoom, 0.5f + (v - 0.5f) / zoom, split);
					float flash = Pulse(p, 0.74f, 0.055f);
					shade = Mix(shade, Shade{ 220.0f, 245.0f, 255.0f }, Clamp01(flash * 0.95f));
					shade = shade + Shade{ 70.0f, 180.0f, 255.0f } * (flash * 0.25f);
				}
				float crt = p < 0.72f ? SmoothStep(0.0f, 0.12f, p) : 1.0f - SmoothStep(0.80f, 0.98f, p);
				float scan = 0.5f + 0.5f * std::sin(v * 180.0f * pi + p * 8.0f);
				shade = shade * (1.0f - 0.16f * crt * (0.5f - scan));
				shade = shade * (1.0f - 0.28f * crt * distance * distance);
				float noise = Scatter((int)(u * width / 4.0f), (int)(v * height / 4.0f), moment + 17);
				if (glitch > 0.02f && noise < 0.08f * glitch)
					shade = noise < 0.04f * glitch ? Shade{ 240.0f, 250.0f, 255.0f } : Shade{ 5.0f, 8.0f, 16.0f };
				if (textAlpha > 0.001f)
				{
					float px = (u * width - textLeft) / cell + bandShift * width / cell;
					float py = (v * height - textTop) / cell;
					float tx = (px - text.width * 0.5f) * textPop + text.width * 0.5f;
					float ty = (py - text.height * 0.5f) * textPop + text.height * 0.5f;
					int gx = (int)std::floor(tx);
					int gy = (int)std::floor(ty);
					if (text.At(gx - 1, gy - 1) || text.At(gx - 1, gy + 1) || text.At(gx + 1, gy - 1) || text.At(gx + 1, gy + 1))
						shade = Mix(shade, Shade{ 20.0f, 4.0f, 8.0f }, 0.72f * textAlpha);
					if (text.At(gx, gy))
					{
						float vertical = Clamp01((gy + 0.5f) / text.height);
						Shade letter = Mix(Shade{ 255.0f, 95.0f, 70.0f }, Shade{ 225.0f, 20.0f, 45.0f }, vertical) * flicker;
						if (text.At(gx - 2, gy))
							shade = Mix(shade, Shade{ 70.0f, 220.0f, 255.0f }, 0.35f * textAlpha);
						shade = Mix(shade, letter, textAlpha);
					}
					else if (text.At(gx - 2, gy))
						shade = Mix(shade, Shade{ 70.0f, 220.0f, 255.0f }, 0.35f * textAlpha);
				}
				return shade;
			});
			break;
		}

		case LookTransition::Portal:
		{
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float radius = 1.36f * std::pow(p, 0.86f);
			const float presence = SmoothStep(0.0f, 0.08f, p);
			paint([&](float u, float v)
			{
				float dx = (u - 0.5f) * ratio;
				float dy = v - 0.5f;
				float length = std::sqrt(dx * dx + dy * dy);
				float distance = length / halfDiagonal;
				float angle = std::atan2(dy, dx);
				if (distance < radius)
				{
					float inside = 1.0f - distance / std::max(0.001f, radius);
					float twist = (1.0f - SmoothStep(0.25f, 0.96f, p)) * 1.9f * std::pow(inside, 1.1f);
					float zoom = 1.0f + 0.08f * inside * (1.0f - SmoothStep(0.55f, 0.96f, p));
					float cosine = std::cos(twist);
					float sine = std::sin(twist);
					float rotatedX = (dx * cosine - dy * sine) / zoom;
					float rotatedY = (dx * sine + dy * cosine) / zoom;
					Shade shade = b.Smooth(0.5f + rotatedX / ratio, 0.5f + rotatedY);
					float vortex = Pulse(inside, 0.0f, 0.20f);
					float spiral = 0.5f + 0.5f * std::sin(angle * 3.0f + (distance - radius) * 28.0f - p * 14.0f + inside * 9.0f);
					Shade portalColor = Mix(Shade{ 90.0f, 60.0f, 255.0f }, Shade{ 60.0f, 225.0f, 255.0f }, spiral);
					shade = shade + portalColor * (vortex * 0.35f * (0.5f + 0.5f * spiral));
					shade = shade + Shade{ 150.0f, 120.0f, 255.0f } * (Pulse(distance, radius, 0.035f) * 0.55f);
					return shade;
				}
				float edgeDistance = distance - radius;
				float twist = 0.65f * (1.0f - p) * std::exp(-edgeDistance / 0.35f) * presence;
				float pull = 1.0f - 0.12f * std::exp(-edgeDistance / 0.28f) * presence;
				float cosine = std::cos(twist);
				float sine = std::sin(twist);
				float rotatedX = dx * pull * cosine - dy * pull * sine;
				float rotatedY = dx * pull * sine + dy * pull * cosine;
				Shade shade = a.Smooth(0.5f + rotatedX / ratio, 0.5f + rotatedY);
				shade = shade * (1.0f - 0.30f * std::exp(-edgeDistance / 0.12f) * presence);
				return shade + Shade{ 70.0f, 190.0f, 255.0f } * (Pulse(edgeDistance, 0.0f, 0.055f) * 0.28f);
			});
			break;
		}

		case LookTransition::Hitmarker:
		{
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float hurt = Pulse(p, 0.5f, 0.15f);
			const float hitAge = p - 0.46f;
			const float hitPulse = hitAge >= 0.0f ? std::exp(-hitAge * 18.0f) : 0.0f;
			const float crossVisible = SmoothStep(0.03f, 0.12f, p) * (1.0f - SmoothStep(0.72f, 0.88f, p));
			const float xVisible = (hitAge >= 0.0f ? SmoothStep(0.0f, 0.015f, hitAge) : 0.0f) * (1.0f - SmoothStep(0.10f, 0.22f, hitAge));
			const float gap = 0.045f - 0.015f * SmoothStep(0.0f, 0.45f, p) + 0.025f * hitPulse;
			const float length = 0.055f;
			const float thickness = 0.0065f;
			const float xGap = 0.028f + 0.018f * hitPulse;
			const float xLength = 0.045f + 0.02f * SmoothStep(0.0f, 0.06f, hitAge);
			const float xThickness = 0.008f;
			const float flash = Pulse(p, 0.5f, 0.035f);
			const int moment = (int)(p * 34.0f);
			const float shake = 0.05f * hurt;
			const float moveX = (Scatter(moment, 1, 121) - 0.5f) * shake;
			const float moveY = (Scatter(moment, 2, 121) - 0.5f) * shake;
			auto bar = [](float along, float across, float barGap, float barLength, float halfThickness)
			{
				float acrossMask = 1.0f - SmoothStep(halfThickness, halfThickness + 0.003f, std::fabs(across));
				float alongMask = SmoothStep(barGap - 0.003f, barGap + 0.001f, std::fabs(along)) * (1.0f - SmoothStep(barGap + barLength, barGap + barLength + 0.003f, std::fabs(along)));
				return acrossMask * alongMask;
			};
			paint([&](float u, float v)
			{
				const Picture& picture = isFirst ? a : b;
				float zoom = isFirst ? 1.0f + 0.16f * SmoothStep(0.0f, 0.5f, p) : 1.0f + 0.12f * (1.0f - SmoothStep(0.5f, 0.9f, p));
				Shade shade = picture.Zoomed(u + moveX, v + moveY, zoom, 0.0f);
				float gray = GetLight(shade);
				shade = Mix(shade, Shade{ gray, gray * 0.92f, gray * 0.92f }, 0.22f * hurt);
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				shade = shade + Shade{ 200.0f, 15.0f, 20.0f } * (SmoothStep(0.3f, 1.0f, distance) * hurt * 0.65f);
				shade = Mix(shade, white, flash * 0.85f);
				float crossMask = std::max(bar(x, y, gap, length, thickness), bar(y, x, gap, length, thickness));
				float diagonalX = (x + y) * 0.70710678f;
				float diagonalY = (x - y) * 0.70710678f;
				float xMask = std::max(bar(diagonalX, diagonalY, xGap, xLength, xThickness), bar(diagonalY, diagonalX, xGap, xLength, xThickness));
				float outline = std::max(std::max(bar(x, y, gap - 0.002f, length + 0.004f, thickness + 0.0035f), bar(y, x, gap - 0.002f, length + 0.004f, thickness + 0.0035f)), std::max(bar(diagonalX, diagonalY, xGap - 0.002f, xLength + 0.004f, xThickness + 0.0035f), bar(diagonalY, diagonalX, xGap - 0.002f, xLength + 0.004f, xThickness + 0.0035f)));
				shade = Mix(shade, Shade{ 10.0f, 10.0f, 16.0f }, Clamp01(outline * 0.55f * std::max(crossVisible, xVisible)));
				shade = Mix(shade, Shade{ 255.0f, 55.0f, 48.0f }, Clamp01(xMask * xVisible));
				shade = Mix(shade, Shade{ 250.0f, 252.0f, 255.0f }, Clamp01(crossMask * crossVisible));
				return Mix(shade, Shade{ 255.0f, 235.0f, 215.0f }, Clamp01(xMask * xVisible * 0.25f * hitPulse));
			});
			break;
		}

		case LookTransition::LevelUp:
		{
			const int cell = std::max(2, (int)std::lround(std::min(width, height) / 96.0f));
			const int fieldWidth = std::max(32, (width + cell - 1) / cell);
			const int fieldHeight = std::max(24, (height + cell - 1) / cell);
			OverlayField field;
			field.Reset(fieldWidth, fieldHeight);
			const Shade orbColors[3] = { { 255.0f, 215.0f, 70.0f }, { 130.0f, 255.0f, 95.0f }, { 100.0f, 225.0f, 255.0f } };
			for (int i = 0; i < 96; i++)
			{
				float start = 0.06f + 0.44f * Scatter(i, 1, 131);
				float duration = 0.30f + 0.12f * Scatter(i, 2, 131);
				float t = (p - start) / duration;
				if (t <= 0.0f || t >= 1.0f)
					continue;
				float x0 = 0.08f + 0.84f * Scatter(i, 3, 131);
				float drift = (Scatter(i, 4, 131) - 0.5f) * 0.28f;
				float swirl = 0.03f + 0.06f * Scatter(i, 5, 131);
				float speed = 0.75f + 0.55f * Scatter(i, 6, 131);
				float x = x0 + drift * t + std::sin(t * 7.0f + i * 1.7f) * swirl;
				float y = 1.08f - t * (0.95f + 0.35f * speed);
				int fx = (int)std::lround(x * fieldWidth);
				int fy = (int)std::lround(y * fieldHeight);
				int size = 1 + (int)(Scatter(i, 7, 131) * 2.99f);
				float alpha = SmoothStep(0.0f, 0.14f, t) * (1.0f - SmoothStep(0.72f, 1.0f, t));
				Shade color = orbColors[i % 3];
				for (int yy = -size; yy < size * 2; yy++)
					for (int xx = -size; xx < size * 2; xx++)
						field.Paint(fx + xx, fy + yy, color, 0.12f * alpha);
				for (int k = 1; k <= 3; k++)
					for (int yy = 0; yy < size; yy++)
						for (int xx = 0; xx < size; xx++)
							field.Paint(fx + xx, fy + k * (size + 1) + yy, color, 0.22f * alpha / k);
				for (int yy = 0; yy < size; yy++)
					for (int xx = 0; xx < size; xx++)
						field.Paint(fx + xx, fy + yy, Mix(color, white, 0.35f), 0.95f * alpha);
			}
			const float flash = Pulse(p, 0.5f, 0.07f);
			const float zoom = 1.0f + 0.05f * Pulse(p, 0.5f, 0.16f);
			const float beamTime = SmoothStep(0.12f, 0.42f, p) * (1.0f - SmoothStep(0.68f, 0.94f, p));
			paint([&](float u, float v)
			{
				const Picture& picture = isFirst ? a : b;
				Shade shade = picture.Zoomed(u, v, zoom, 0.0f);
				float grade = isFirst ? SmoothStep(0.0f, 0.2f, p) : 1.0f - SmoothStep(0.5f, 0.9f, p);
				if (isFirst)
					shade = Mix(shade, Shade{ shade.red * 0.98f, shade.green * 1.04f, shade.blue * 0.92f }, 0.35f * grade);
				else
					shade = Mix(shade, Shade{ shade.red * 1.06f, shade.green * 1.03f, shade.blue * 0.92f }, 0.40f * grade);
				float beam = Pulse(u, 0.5f, 0.055f + 0.03f * SmoothStep(0.2f, 0.5f, p)) * beamTime * (0.65f + 0.35f * (1.0f - v));
				shade = shade + Shade{ 120.0f, 255.0f, 120.0f } * (beam * 0.35f);
				shade = Mix(shade, Shade{ 245.0f, 255.0f, 210.0f }, Clamp01(beam * 0.45f));
				shade = Mix(shade, Shade{ 255.0f, 245.0f, 190.0f }, flash * 0.45f);
				return Over(shade, field.Nearest(u, v));
			});
			break;
		}

		case LookTransition::BossLightning:
		{
			/* A jagged bolt strikes down the middle of a dark stormy frame, flashes at the cut and fades into the new picture. */
			struct BoltSegment
			{
				float x1;
				float y1;
				float x2;
				float y2;
				float weight;
			};
			struct BoltPoint
			{
				float x;
				float y;
			};
			std::vector<BoltSegment> segments;
			auto addBolt = [&](auto&& self, float startX, float startY, float endX, float endY, int steps, float jitter, float weight, int seed, int depth) -> void
			{
				std::vector<BoltPoint> points;
				for (int i = 0; i <= steps; i++)
				{
					float part = i / (float)steps;
					float x = startX + (endX - startX) * part;
					float y = startY + (endY - startY) * part;
					if (i > 0 && i < steps)
					{
						float fade = std::sin(part * pi);
						x += (Scatter(seed, i, 171) - 0.5f) * jitter * 2.0f * fade;
						y += (Scatter(seed, i + 31, 171) - 0.5f) * jitter * 0.35f * fade;
					}
					points.push_back({ x, y });
				}
				for (int i = 0; i < steps; i++)
					segments.push_back({ points[i].x, points[i].y, points[i + 1].x, points[i + 1].y, weight });
				if (depth <= 0)
					return;
				for (int branch = 0; branch < 2; branch++)
				{
					int at = 2 + (int)(Scatter(seed, 50 + branch, 171) * std::max(1, steps - 4));
					if (at < 1 || at >= steps)
						continue;
					float side = branch == 0 ? -1.0f : 1.0f;
					float branchX = points[at].x + side * (0.12f + 0.20f * Scatter(seed, 60 + branch, 171));
					float branchY = std::min(1.08f, points[at].y + 0.20f + 0.22f * Scatter(seed, 70 + branch, 171));
					self(self, points[at].x, points[at].y, branchX, branchY, 4, 0.045f, weight * 0.62f, seed + 13 + branch * 7, depth - 1);
				}
			};
			addBolt(addBolt, 0.52f, -0.06f, 0.47f, 1.06f, 11, 0.075f, 1.0f, 173, 1);

			const int fieldWidth = ratio >= 1.0f ? 480 : std::max(160, (int)std::lround(384.0f * ratio));
			const int fieldHeight = ratio >= 1.0f ? std::max(120, (int)std::lround(fieldWidth / ratio)) : 480;
			std::vector<float> bolt((size_t)fieldWidth * fieldHeight, 0.0f);
			for (int y = 0; y < fieldHeight; y++)
			{
				for (int x = 0; x < fieldWidth; x++)
				{
					float u = (x + 0.5f) / fieldWidth;
					float v = (y + 0.5f) / fieldHeight;
					float px = u * ratio;
					float py = v;
					float value = 0.0f;
					for (const BoltSegment& segment : segments)
					{
						float distance = DistanceToSegment(px, py, segment.x1 * ratio, segment.y1, segment.x2 * ratio, segment.y2);
						float core = Pulse(distance, 0.0f, 0.0045f * segment.weight + 0.002f);
						float glow = Pulse(distance, 0.0f, 0.032f * segment.weight + 0.012f) * 0.34f;
						value = std::max(value, core + glow);
					}
					bolt[(size_t)y * fieldWidth + x] = std::min(1.5f, value);
				}
			}
			const float storm = SmoothStep(0.0f, 0.18f, p) * (1.0f - SmoothStep(0.80f, 0.99f, p));
			const float boltVisible = SmoothStep(0.12f, 0.28f, p) * (1.0f - SmoothStep(0.64f, 0.90f, p));
			const float flicker = 0.72f + 0.28f * std::sin(p * 95.0f + 0.7f) * std::sin(p * 37.0f);
			const float flash = Pulse(p, 0.5f, 0.055f);
			const float zoom = 1.0f + 0.045f * storm;
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				const Picture& picture = isFirst ? a : b;
				Shade shade = picture.Zoomed(u, v, zoom, 0.0f);
				float gray = GetLight(shade);
				shade = Mix(shade, Shade{ gray * 0.55f, gray * 0.68f, gray * 0.95f }, 0.55f * storm);
				shade = shade * (1.0f - 0.32f * storm);
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				shade = shade * (1.0f - 0.25f * storm * distance * distance);
				float glow = SampleField(bolt, fieldWidth, fieldHeight, u, v);
				float glowAmount = Clamp01(glow) * boltVisible * flicker;
				shade = shade + Shade{ 80.0f, 150.0f, 255.0f } * (glowAmount * 0.85f);
				shade = Mix(shade, Shade{ 235.0f, 245.0f, 255.0f }, Clamp01(glowAmount * 1.15f - 0.25f));
				return Mix(shade, Shade{ 235.0f, 245.0f, 255.0f }, Clamp01(flash * 0.94f));
			});
			break;
		}

		case LookTransition::NitroBoost:
		{
			const float boost = std::sin(p * pi);
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float flameFade = SmoothStep(0.0f, 0.12f, p) * (1.0f - SmoothStep(0.88f, 0.99f, p));
			const float cutFlash = Pulse(p, 0.5f, 0.04f);
			const int cell = std::max(2, (int)std::lround(std::min(width, height) / 60.0f));
			const int fieldWidth = std::max(24, (width + cell - 1) / cell);
			const int fieldHeight = std::max(16, (height + cell - 1) / cell);
			OverlayField field;
			field.Reset(fieldWidth, fieldHeight);
			for (int i = 0; i < 56; i++)
			{
				float start = 0.08f + 0.62f * Scatter(i, 1, 141);
				float age = (p - start) / 0.22f;
				if (age <= 0.0f || age >= 1.0f)
					continue;
				float x0 = Scatter(i, 2, 141);
				float y0 = 0.35f + 0.65f * Scatter(i, 3, 141);
				float speed = 0.7f + 0.6f * Scatter(i, 4, 141);
				float x = x0 - age * (0.7f + 0.5f * speed) * 0.9f;
				float y = y0 - age * 0.25f + age * age * 0.35f;
				x = x - std::floor(x);
				if (y < -0.05f || y > 1.05f)
					continue;
				int fx = (int)std::lround(x * fieldWidth);
				int fy = (int)std::lround(y * fieldHeight);
				Shade color = Scatter(i, 5, 141) < 0.5f ? Shade{ 255.0f, 150.0f, 40.0f } : Shade{ 255.0f, 225.0f, 120.0f };
				float alpha = (1.0f - age) * SmoothStep(0.0f, 0.15f, age);
				int length = 1 + (int)(Scatter(i, 6, 141) * 2.0f);
				for (int k = 0; k < length + 1; k++)
				{
					field.Paint(fx + k, fy, color, alpha * (k == 0 ? 1.0f : 0.45f));
					field.Paint(fx + k, fy + 1, color * 0.75f, alpha * (k == 0 ? 0.8f : 0.3f));
				}
			}
			paint([&](float u, float v)
			{
				const Picture& picture = isFirst ? a : b;
				float part = isFirst ? SmoothStep(0.0f, 0.5f, p) : 1.0f - SmoothStep(0.5f, 1.0f, p);
				float zoom = 1.0f + 0.95f * part * part + 0.10f * part;
				float blur = 0.48f * part * part;
				float offsetX = (isFirst ? -0.22f : 0.22f) * part * part;
				float offsetY = (Scatter((int)(p * 24.0f), 3, 151) - 0.5f) * 0.025f * part;
				Shade shade = picture.Zoomed(u + offsetX, v + offsetY, zoom, blur);
				float gray = GetLight(shade);
				shade = Mix(shade, Shade{ shade.red * 0.88f, shade.green * 0.99f, shade.blue * 1.12f }, 0.45f * boost);
				shade = Mix(shade, Shade{ gray, gray, gray }, 0.10f * boost);
				float cloud = Cloud(u * 7.0f * ratio + 3.0f + p * 5.0f, v * 3.6f - p * 7.0f) * 0.6f + Cloud(u * 16.0f * ratio - p * 4.0f, v * 8.0f - p * 10.0f) * 0.4f;
				float flameHeight = 0.25f + 0.28f * boost;
				float flame = SmoothStep(1.0f - flameHeight, 1.02f, v + (cloud - 0.5f) * 0.24f);
				float flamePower = (0.35f + 0.65f * boost) * flame * (0.55f + 0.45f * cloud) * flameFade;
				Shade flameColor = Mix(Shade{ 35.0f, 120.0f, 255.0f }, Shade{ 120.0f, 225.0f, 255.0f }, Clamp01(cloud * 1.3f - 0.15f));
				shade = Mix(shade, flameColor, Clamp01(flamePower * 0.85f));
				float flameCore = SmoothStep(0.62f, 0.9f, cloud) * SmoothStep(0.82f, 1.0f, v) * boost * flameFade;
				shade = Mix(shade, Shade{ 225.0f, 248.0f, 255.0f }, Clamp01(flameCore * 0.75f));
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				shade = shade * (1.0f - 0.25f * boost * distance * distance);
				shade = Over(shade, field.Nearest(u, v));
				return Mix(shade, Shade{ 210.0f, 240.0f, 255.0f }, cutFlash * 0.8f);
			});
			break;
		}

		case LookTransition::LoadingScreen:
		{
			PixelTextBitmap text("LOADING");
			const float cell = std::min(0.46f * width / (text.width + 6.0f), 0.11f * height / text.height);
			const float totalWidth = (text.width + 6.0f) * cell;
			const float textLeft = (width - totalWidth) * 0.5f;
			const float textTop = height * 0.36f - text.height * cell * 0.5f;
			const float ui = SmoothStep(0.02f, 0.12f, p) * (1.0f - SmoothStep(0.74f, 0.82f, p));
			const float progress = Clamp01((p - 0.12f) / 0.62f);
			const float complete = SmoothStep(0.70f, 0.76f, p) * (1.0f - SmoothStep(0.78f, 0.84f, p));
			const int dotCount = (int)(p * 16.0f) % 4;
			const float barLeft = 0.27f;
			const float barTop = 0.61f;
			const float barWidth = 0.46f;
			const float barHeight = 0.055f;
			paint([&](float u, float v)
			{
				if (p >= 0.82f)
				{
					float settle = 1.0f - SmoothStep(0.82f, 0.96f, p);
					float zoom = 1.0f + 0.05f * settle;
					Shade shade = b.At(0.5f + (u - 0.5f) / zoom, 0.5f + (v - 0.5f) / zoom);
					float flash = Pulse(p, 0.83f, 0.05f);
					return Mix(shade, Shade{ 225.0f, 248.0f, 255.0f }, Clamp01(flash * 0.92f));
				}
				Shade shade = a.At(u, v);
				shade = shade * (1.0f - 0.34f * ui);
				shade = Mix(shade, Shade{ 8.0f, 13.0f, 30.0f }, 0.55f * ui);
				float scan = 0.5f + 0.5f * std::sin(v * 180.0f * pi + p * 10.0f);
				shade = shade * (1.0f - 0.15f * ui * (0.5f - scan));
				if (ui <= 0.001f)
					return shade;
				auto letterAt = [&](int x, int y)
				{
					if (text.At(x, y))
						return true;
					for (int k = 0; k < 3; k++)
						if (k < dotCount && x == text.width + 1 + k * 2 && y == text.height - 1)
							return true;
					return false;
				};
				float px = (u * width - textLeft) / cell;
				float py = (v * height - textTop) / cell;
				int gx = (int)std::floor(px);
				int gy = (int)std::floor(py);
				if (letterAt(gx - 1, gy - 1))
					shade = Mix(shade, Shade{ 3.0f, 5.0f, 12.0f }, 0.75f * ui);
				if (letterAt(gx, gy))
				{
					Shade letterColor = Mix(Shade{ 180.0f, 240.0f, 255.0f }, white, Clamp01(complete + 0.2f * std::sin(p * 60.0f)));
					shade = Mix(shade, letterColor, ui);
				}
				if (u >= barLeft && u <= barLeft + barWidth && v >= barTop && v <= barTop + barHeight)
				{
					float lx = (u - barLeft) / barWidth;
					float ly = (v - barTop) / barHeight;
					float border = 0.16f;
					Shade barColor;
					if (lx < border || lx > 1.0f - border || ly < border || ly > 1.0f - border)
						barColor = Mix(Shade{ 150.0f, 225.0f, 255.0f }, white, complete);
					else
					{
						barColor = Shade{ 14.0f, 22.0f, 44.0f };
						float innerLeft = border;
						float innerRight = 1.0f - border;
						float innerWidth = innerRight - innerLeft;
						float fillX = innerLeft + innerWidth * progress;
						if (lx >= innerLeft && lx <= fillX)
						{
							float block = (lx - innerLeft) / innerWidth * 12.0f;
							float fraction = block - std::floor(block);
							if (fraction > 0.10f && fraction < 0.90f)
							{
								float part = Clamp01((lx - innerLeft) / std::max(0.0001f, innerWidth * progress));
								barColor = Mix(Shade{ 90.0f, 220.0f, 255.0f }, Shade{ 140.0f, 255.0f, 150.0f }, part);
								barColor = Mix(barColor, white, complete);
							}
						}
					}
					shade = Mix(shade, barColor, ui);
				}
				return shade;
			});
			break;
		}

		/* ---------- Popular ---------- */

		case LookTransition::CrossZoom:
		{
			const float blend = SmoothStep(0.35f, 0.65f, p);
			const float blur = 0.30f * std::sin(p * pi);
			const float zoomA = 1.0f + 1.35f * p * p;
			const float zoomB = 1.0f + 1.45f * (1.0f - p) * (1.0f - p);
			paint([&](float u, float v)
			{
				Shade first = a.Zoomed(u, v, zoomA, blur * 0.8f);
				Shade second = b.Zoomed(u, v, zoomB, blur);
				return Mix(first, second, blend);
			});
			break;
		}

		case LookTransition::ColorFlash:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float flash = Pulse(p, 0.5f, 0.10f);
			const float zoom = 1.0f + 0.18f * force;
			const Shade flashColor = Mix(Shade{ 255.0f, 40.0f, 190.0f }, Shade{ 40.0f, 220.0f, 255.0f }, SmoothStep(0.42f, 0.58f, p));
			paint([&](float u, float v)
			{
				Shade first = a.Zoomed(u, v, zoom, 0.0f);
				Shade second = b.Zoomed(u, v, zoom, 0.0f);
				Shade shade = Mix(first, second, blend);
				return Mix(shade, flashColor, Clamp01(flash * 0.88f));
			});
			break;
		}

		case LookTransition::ShineSweep:
		{
			const float edge = -0.32f + 1.64f * eased;
			paint([&](float u, float v)
			{
				float coord = u + (v - 0.5f) * 0.32f;
				float part = Clamp01((edge - coord) / 0.014f + 0.5f);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = coord - edge;
				float glow = Pulse(delta, 0.0f, 0.075f);
				float core = Pulse(delta, 0.0f, 0.016f);
				float after = delta < 0.0f ? std::exp(delta * 7.0f) : 0.0f;
				shade = shade * (1.0f + 0.10f * glow);
				shade = shade + Shade{ 190.0f, 225.0f, 255.0f } * (glow * 0.45f) + white * (core * 0.85f);
				return Mix(shade, white, Clamp01(core * 0.8f + after * 0.12f * force));
			});
			break;
		}

		case LookTransition::Aperture:
		{
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float sides = 6.0f;
			const float step = 2.0f * pi / sides;
			const float turn = (1.0f - eased) * 0.7f;
			const float reach = 1.18f * halfDiagonal * eased;
			const float apothem = reach * std::cos(pi / sides);
			const float pixel = 1.5f / height;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float boundary = -10.0f;
				for (int i = 0; i < 6; i++)
				{
					float angle = turn + i * step;
					boundary = std::max(boundary, x * std::cos(angle) + y * std::sin(angle));
				}
				float inside = SmoothStep(apothem + pixel, apothem - pixel, boundary);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), inside);
				float delta = boundary - apothem;
				float rim = Pulse(delta, 0.0f, 0.018f);
				float shadow = delta > 0.0f ? std::exp(-delta * 22.0f) : 0.0f;
				float bladeLine = std::fabs(std::sin((std::atan2(y, x) - turn) * sides * 0.5f));
				float seam = Pulse(bladeLine, 0.0f, 0.06f) * 0.10f * SmoothStep(0.02f, 0.15f, eased) * (1.0f - SmoothStep(0.85f, 1.0f, p));
				shade = shade * (1.0f - 0.38f * shadow) + Shade{ 60.0f, 66.0f, 78.0f } * (seam * (1.0f - inside));
				shade = shade + Shade{ 200.0f, 210.0f, 225.0f } * (rim * 0.55f) + white * (Pulse(delta, 0.0f, 0.006f) * 0.35f);
				return shade;
			});
			break;
		}

		case LookTransition::ShutterSnap:
		{
			const float open = 0.5f * EaseOutCubic(Clamp01(p / 0.82f));
			const float zoom = 1.0f + 0.07f * rest * rest * rest;
			const float presence = SmoothStep(0.0f, 0.08f, p) * (1.0f - SmoothStep(0.90f, 1.0f, p));
			paint([&](float u, float v)
			{
				Shade behind = b.Zoomed(u, v, zoom, 0.0f);
				bool inTop = v < 0.5f - open;
				bool inBottom = v > 0.5f + open;
				if (!inTop && !inBottom)
				{
					float shadow = 0.0f;
					float topEdge = 0.5f - open;
					float bottomEdge = 0.5f + open;
					if (topEdge > 0.0f)
						shadow = std::max(shadow, std::exp(-(v - topEdge) * 26.0f));
					if (bottomEdge < 1.0f)
						shadow = std::max(shadow, std::exp(-(bottomEdge - v) * 26.0f));
					return behind * (1.0f - 0.5f * shadow * presence);
				}
				float edge = inTop ? 0.5f - open : 0.5f + open;
				float toEdge = inTop ? edge - v : v - edge;
				Shade shade = a.Smooth(u, v);
				float band = std::exp(-std::max(0.0f, toEdge) * 28.0f) * presence;
				shade = shade * (1.0f + 0.35f * band) + white * (Pulse(toEdge, 0.0f, 0.012f) * 0.7f * presence) + Shade{ 70.0f, 80.0f, 100.0f } * (band * 0.25f);
				return shade;
			});
			break;
		}

		case LookTransition::DiamondWipe:
		{
			const float maxReach = 0.5f * (ratio + 1.0f) * 1.06f;
			const float reach = maxReach * eased;
			const float turn = (1.0f - eased) * 0.5f;
			const float cosT = std::cos(turn);
			const float sinT = std::sin(turn);
			const float pixel = 2.0f / height;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float rx = x * cosT + y * sinT;
				float ry = -x * sinT + y * cosT;
				float metric = std::fabs(rx) + std::fabs(ry);
				float inside = SmoothStep(reach + pixel, reach - pixel, metric);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), inside);
				float delta = metric - reach;
				float rim = Pulse(delta, 0.0f, 0.016f);
				float inner = Pulse(delta, -0.055f, 0.012f);
				float shadow = delta > 0.0f ? std::exp(-delta * 20.0f) : 0.0f;
				shade = shade * (1.0f - 0.32f * shadow);
				shade = shade + Shade{ 255.0f, 210.0f, 120.0f } * (rim * 0.65f + inner * 0.25f) + white * (Pulse(delta, 0.0f, 0.005f) * 0.5f);
				return shade;
			});
			break;
		}

		case LookTransition::HexGrid:
		{
			const float size = ratio >= 1.0f ? 0.135f : 0.155f;
			const float sqrt3 = std::sqrt(3.0f);
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float q = (sqrt3 / 3.0f * x - y / 3.0f) / size;
				float r = (2.0f / 3.0f * y) / size;
				float cx = q;
				float cz = r;
				float cy = -cx - cz;
				float rx = std::round(cx);
				float ry = std::round(cy);
				float rz = std::round(cz);
				float dx = std::fabs(rx - cx);
				float dy = std::fabs(ry - cy);
				float dz = std::fabs(rz - cz);
				if (dx > dy && dx > dz)
					rx = -ry - rz;
				else if (dy > dz)
					ry = -rx - rz;
				else
					rz = -rx - ry;
				int col = (int)rx;
				int row = (int)rz;
				float centerX = size * sqrt3 * (rx + rz * 0.5f);
				float centerY = size * 1.5f * rz;
				float localX = x - centerX;
				float localY = y - centerY;
				float distance = std::sqrt(centerX * centerX + centerY * centerY) / halfDiagonal;
				float delay = 0.46f * Clamp01(distance) + 0.10f * Scatter(col, row, 131);
				float t = Clamp01((p - delay) / 0.42f);
				float width = std::max(0.03f, std::fabs(std::cos(t * pi)));
				float sampleX = centerX + localX / width;
				float sampleY = centerY + localY;
				const Picture& picture = t < 0.5f ? a : b;
				Shade shade = picture.Smooth(sampleX / ratio + 0.5f, sampleY + 0.5f);
				float gap = 1.0f - width;
				shade = Mix(shade, Shade{ 10.0f, 12.0f, 20.0f }, gap * gap * gap * 0.9f);
				float rim = std::fabs(localX) / (size * sqrt3 * 0.5f);
				float bevel = Pulse(rim, 1.0f, 0.08f) * (1.0f - width);
				shade = shade * (0.86f + 0.14f * width) + Shade{ 140.0f, 190.0f, 255.0f } * (bevel * 0.30f);
				return shade;
			});
			break;
		}

		case LookTransition::TriangleWave:
		{
			const int cols = ratio >= 1.0f ? 10 : 6;
			const int rows = ratio >= 1.0f ? 6 : 10;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				float fx = gx - col;
				float fy = gy - row;
				bool upper = fx + fy < 1.0f;
				float centerX = col + (upper ? 1.0f / 3.0f : 2.0f / 3.0f);
				float centerY = row + (upper ? 1.0f / 3.0f : 2.0f / 3.0f);
				int index = (row * cols + col) * 2 + (upper ? 0 : 1);
				float wave = (col + row * 0.7f) / (cols + rows * 0.7f);
				float delay = 0.46f * wave + 0.10f * Scatter(index, 3, 137);
				float t = Clamp01((p - delay) / 0.42f);
				float squeeze = std::max(0.03f, std::fabs(std::cos(t * pi)));
				float localX = gx - centerX;
				float localY = (gy - centerY) / squeeze;
				float sampleU = (centerX + localX) / cols;
				float sampleV = (centerY + localY) / rows;
				const Picture& picture = t < 0.5f ? a : b;
				Shade shade = picture.Smooth(sampleU, sampleV);
				float fold = 1.0f - squeeze;
				shade = Mix(shade, Shade{ 12.0f, 14.0f, 24.0f }, fold * fold * 0.88f);
				shade = shade + white * (Pulse(squeeze, 0.0f, 0.14f) * 0.30f);
				return shade;
			});
			break;
		}

		case LookTransition::SpiralSwipe:
		{
			const float arms = 3.0f;
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float span = arms + 1.2f;
			const float threshold = p * span;
			const float spin = (1.0f - p) * 1.1f;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				float angle = std::atan2(y, x) + spin;
				float around = (angle + pi) / (2.0f * pi);
				around -= std::floor(around);
				float value = around * arms + 0.35f + distance;
				float delta = value - threshold;
				float inside = SmoothStep(0.025f, -0.025f, delta);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), inside);
				float rim = Pulse(delta, 0.0f, 0.045f);
				float core = Pulse(delta, 0.0f, 0.014f);
				float shadow = delta > 0.0f ? std::exp(-delta * 14.0f) : 0.0f;
				shade = shade * (1.0f - 0.30f * shadow);
				shade = shade + Shade{ 255.0f, 215.0f, 130.0f } * (rim * 0.45f) + white * (core * 0.6f);
				return shade;
			});
			break;
		}

		case LookTransition::Pinwheel:
		{
			const int blades = 10;
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float spin = eased * 1.1f;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				float angle = std::atan2(y, x) + spin;
				float turn = (angle + pi) / (2.0f * pi);
				turn -= std::floor(turn);
				float position = turn * blades;
				int blade = (int)position % blades;
				float local = position - std::floor(position);
				float delay = 0.34f * (blade / (float)blades) + 0.10f * Scatter(blade, 5, 149);
				float t = Clamp01((p - delay) / 0.56f);
				float front = t * 1.5f;
				float inside = SmoothStep(front + 0.02f, front - 0.02f, distance);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), inside);
				float delta = distance - front;
				float rim = Pulse(delta, 0.0f, 0.035f);
				float seam = Pulse(local, 0.0f, 0.035f) + Pulse(local, 1.0f, 0.035f);
				float shadow = delta > 0.0f ? std::exp(-delta * 16.0f) : 0.0f;
				shade = shade * (1.0f - 0.28f * shadow);
				shade = shade + white * (rim * 0.55f) + Shade{ 255.0f, 200.0f, 110.0f } * (rim * 0.35f + seam * 0.20f * inside * (1.0f - t));
				return shade;
			});
			break;
		}

		case LookTransition::StageCurtain:
		{
			const float open = eased;
			const float edge = 0.5f * (1.0f - open);
			const float start = SmoothStep(0.0f, 0.06f, p);
			paint([&](float u, float v)
			{
				Shade behind = b.At(u, v);
				if (u >= edge && u <= 1.0f - edge)
				{
					float distance = std::min(u - edge, 1.0f - edge - u);
					float shadow = std::exp(-distance * 22.0f) * 0.55f * start;
					return behind * (1.0f - shadow);
				}
				bool isLeft = u < 0.5f;
				float original = isLeft ? u + open * 0.5f : u - open * 0.5f;
				float fromInner = isLeft ? 0.5f - original : original - 0.5f;
				float fold = 0.5f + 0.5f * std::sin(original * 46.0f + std::sin(v * 5.0f + original * 9.0f) * 0.8f);
				float deep = fold * fold;
				Shade base = a.Smooth(original, v);
				Shade velvet = Mix(Shade{ 46.0f, 5.0f, 18.0f }, Shade{ 176.0f, 22.0f, 58.0f }, deep);
				float foldLight = 0.74f + 0.26f * deep + 0.10f * Pulse(fold, 1.0f, 0.16f);
				Shade curtain = Mix(base, velvet, 0.82f * start) * (1.0f + start * (foldLight - 1.0f));
				curtain = curtain + Shade{ 255.0f, 120.0f, 150.0f } * (Pulse(fold, 1.0f, 0.16f) * 0.28f * start);
				float hem = SmoothStep(0.055f, 0.0f, fromInner) * start;
				Shade trim = Mix(Shade{ 150.0f, 100.0f, 25.0f }, Shade{ 255.0f, 225.0f, 140.0f }, 0.5f + 0.5f * std::sin(v * 90.0f));
				curtain = Mix(curtain, trim, hem);
				float shadeWave = 0.82f + 0.18f * (1.0f - v) + 0.10f * std::sin(v * 9.0f + original * 15.0f);
				curtain = curtain * (1.0f + start * (shadeWave - 1.0f));
				float drop = SmoothStep(0.10f, 0.0f, fromInner) * start;
				curtain = curtain * (1.0f - 0.35f * drop * (1.0f - hem));
				return curtain;
			});
			break;
		}

		case LookTransition::VenetianTwist:
		{
			const int slats = 8;
			paint([&](float u, float v)
			{
				float line = v * slats;
				int slat = std::min(slats - 1, (int)line);
				float inside = line - std::floor(line);
				float centerV = (slat + 0.5f) / slats;
				float delay = 0.34f * (slat / (float)slats) + 0.05f * Scatter(slat, 3, 157);
				float t = Clamp01((p - delay) / 0.58f);
				float angle = t * pi;
				float cosine = std::cos(angle);
				float width = std::fabs(cosine);
				float scale = std::max(0.035f, width);
				float sampleV = centerV + (v - centerV) / scale;
				const Picture& picture = cosine >= 0.0f ? a : b;
				Shade shade = picture.Smooth(u, sampleV);
				float gap = std::fabs(inside - 0.5f) * 2.0f;
				float groove = SmoothStep(0.86f, 1.0f, gap);
				float light = 0.62f + 0.38f * width;
				shade = shade * light;
				float edge = Pulse(width, 0.0f, 0.10f);
				shade = Mix(shade, Shade{ 12.0f, 12.0f, 16.0f }, groove * 0.75f * (1.0f - width));
				shade = shade + Shade{ 210.0f, 220.0f, 235.0f } * (edge * 0.42f) + white * (Pulse(width, 0.0f, 0.035f) * 0.35f);
				shade = shade * (1.0f - 0.22f * groove * (1.0f - width));
				return shade;
			});
			break;
		}

		case LookTransition::DominoWave:
		{
			const int cols = ratio >= 1.0f ? 8 : 5;
			const int rows = ratio >= 1.0f ? 5 : 8;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				float cellW = 1.0f / cols;
				float cellH = 1.0f / rows;
				float centerV = (row + 0.5f) * cellH;
				float delay = 0.48f * ((col + row) / (float)(cols + rows)) + 0.08f * Scatter(col, row, 163);
				float t = Clamp01((p - delay) / 0.44f);
				float angle = t * pi;
				float cosine = std::cos(angle);
				float scale = std::max(0.04f, std::fabs(cosine));
				float drop = 0.16f * cellH * std::sin(t * pi);
				float sampleV = centerV + (v - centerV - drop) / scale;
				const Picture& picture = cosine >= 0.0f ? a : b;
				Shade shade = picture.Smooth(u, sampleV);
				float localU = gx - col;
				float localV = gy - row;
				float border = std::max(Pulse(localU, 0.0f, 0.025f), Pulse(localU, 1.0f, 0.025f));
				border = std::max(border, std::max(Pulse(localV, 0.0f, 0.025f), Pulse(localV, 1.0f, 0.025f)));
				shade = shade * (0.58f + 0.42f * scale);
				float gap = SmoothStep(0.92f, 1.0f, std::max(std::fabs(localU - 0.5f), std::fabs(localV - 0.5f)) * 2.0f);
				shade = Mix(shade, Shade{ 8.0f, 10.0f, 16.0f }, gap * 0.65f * (1.0f - scale));
				shade = shade + Shade{ 255.0f, 220.0f, 160.0f } * (border * (1.0f - scale) * 0.35f);
				return shade;
			});
			break;
		}

		case LookTransition::TileSwap:
		{
			const int cols = ratio >= 1.0f ? 8 : 5;
			const int rows = ratio >= 1.0f ? 5 : 8;
			const float cellW = 1.0f / cols;
			paint([&](float u, float v)
			{
				int col = std::min(cols - 1, (int)(u * cols));
				int row = std::min(rows - 1, (int)(v * rows));
				float localU = u * cols - col;
				int direction = ((col + row) & 1) == 0 ? 1 : -1;
				float delay = 0.28f * (col / (float)cols) + 0.10f * Scatter(col, row, 167);
				float t = SmoothStep(0.0f, 1.0f, Clamp01((p - delay) / 0.56f));
				float active = SmoothStep(0.0f, 0.08f, t) * (1.0f - SmoothStep(0.92f, 1.0f, t));
				float slide = direction * t * 1.02f;
				float originalU = localU - slide;
				if (originalU >= 0.0f && originalU < 1.0f)
				{
					float sampleU = (col + originalU) * cellW;
					Shade shade = a.Smooth(sampleU, v);
					float edge = std::min(originalU, 1.0f - originalU);
					float rim = std::exp(-edge * 55.0f);
					float shadow = (std::exp(-originalU * 30.0f) * 0.25f + std::exp(-(1.0f - originalU) * 30.0f) * 0.25f) * active;
					shade = shade * (1.0f - shadow) + Shade{ 255.0f, 225.0f, 170.0f } * (rim * 0.28f * active);
					return shade;
				}
				Shade behind = b.Smooth(u, v);
				float nearest = std::min(std::fabs(localU - slide), std::fabs(localU - slide - direction));
				float shadow = std::exp(-nearest * 18.0f) * 0.35f * active;
				return behind * (1.0f - shadow);
			});
			break;
		}

		case LookTransition::GravityDrop:
		{
			const float shift = Bounce(p);
			float slope = 0.0f;
			if (p < 0.3636f)
				slope = 15.125f * p;
			else if (p < 0.7273f)
				slope = 15.125f * (p - 0.5455f);
			else if (p < 0.9091f)
				slope = 15.125f * (p - 0.8182f);
			else
				slope = 15.125f * (p - 0.9545f);
			const float blur = std::min(0.09f, std::fabs(slope) * 0.018f) * Clamp01(force * 3.0f);
			paint([&](float u, float v)
			{
				float place = v - shift;
				if (place < 0.0f)
				{
					Shade sum;
					for (int i = 0; i < 4; i++)
					{
						float offset = (i / 3.0f - 0.5f) * blur;
						sum = sum + b.Smooth(u, place + 1.0f + offset);
					}
					return sum * 0.25f;
				}
				Shade sum;
				for (int i = 0; i < 4; i++)
				{
					float offset = (i / 3.0f - 0.5f) * blur;
					sum = sum + a.Smooth(u, place + offset);
				}
				float seam = std::exp(-place * 32.0f);
				return sum * 0.25f * (1.0f - 0.30f * seam);
			});
			break;
		}

		case LookTransition::ElasticSnap:
		{
			auto elastic = [](float t)
			{
				if (t <= 0.0f)
					return 0.0f;
				if (t >= 1.0f)
					return 1.0f;
				return std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * (2.0f * pi / 3.0f)) + 1.0f;
			};
			const float stretch = std::sin(p * pi);
			const float blend = SmoothStep(0.32f, 0.68f, p);
			const float scaleAX = 1.0f + 0.55f * stretch;
			const float scaleAY = 1.0f - 0.22f * stretch;
			const float grow = elastic(Clamp01((p - 0.18f) / 0.82f));
			const float scaleB = 0.38f + 0.62f * grow;
			const float wobble = 0.05f * std::sin(p * 26.0f) * (1.0f - p) * blend;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade first = a.Smooth(x / scaleAX / ratio + 0.5f, y / scaleAY + 0.5f);
				float bx = x * std::cos(wobble) - y * std::sin(wobble);
				float by = x * std::sin(wobble) + y * std::cos(wobble);
				Shade second = b.Smooth(bx / scaleB / ratio + 0.5f, by / scaleB + 0.5f);
				return Mix(first, second, blend);
			});
			break;
		}

		case LookTransition::Pendulum:
		{
			const float pivotV = -0.06f;
			const float swing = SmoothStep(0.0f, 1.0f, p);
			const float angleA = -pi * swing;
			const float cosA = std::cos(angleA);
			const float sinA = std::sin(angleA);
			const float cardLight = SmoothStep(0.0f, 0.12f, p);
			const float sway = 0.06f * std::exp(-5.0f * rest) * std::sin(rest * 12.0f) * (1.0f - SmoothStep(0.9f, 1.0f, p));
			const float zoomB = 1.0f + 0.10f * rest * rest;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - pivotV;
				float localX = x * cosA + y * sinA;
				float localY = -x * sinA + y * cosA;
				float cardU = localX / ratio + 0.5f;
				float cardV = localY + pivotV;
				if (cardU >= 0.0f && cardU <= 1.0f && cardV >= 0.0f && cardV <= 1.0f)
				{
					Shade shade = a.Smooth(cardU, cardV);
					float border = std::min(std::min(cardU, 1.0f - cardU) * ratio, std::min(cardV, 1.0f - cardV));
					float frame = SmoothStep(0.022f, 0.012f, border);
					shade = Mix(shade, Shade{ 250.0f, 235.0f, 200.0f }, frame * 0.85f * cardLight);
					float light = 0.78f + 0.22f * (cardU * 0.6f + cardV * 0.4f);
					return shade * (1.0f - (1.0f - light) * cardLight);
				}
				float cosB = std::cos(sway);
				float sinB = std::sin(sway);
				float bx = (x * cosB - (v - 0.5f) * sinB) / zoomB;
				float by = (x * sinB + (v - 0.5f) * cosB) / zoomB;
				Shade shade = b.Smooth(bx / ratio + 0.5f, by + 0.5f);
				float gapU = std::max(0.0f, std::max(-cardU, cardU - 1.0f)) * ratio;
				float gapV = std::max(0.0f, std::max(-cardV, cardV - 1.0f));
				float gap = std::sqrt(gapU * gapU + gapV * gapV);
				float shadow = std::exp(-gap * 18.0f) * 0.45f * SmoothStep(0.0f, 0.05f, p);
				return shade * (1.0f - shadow);
			});
			break;
		}

		case LookTransition::CardFlip:
		{
			const float firstTurn = Clamp01(p / 0.55f);
			const float secondTurn = 1.0f - Clamp01((p - 0.45f) / 0.55f);
			const bool showFirst = p < 0.5f;
			const float angle = (showFirst ? firstTurn : secondTurn) * (pi * 0.5f);
			const float scaleY = std::max(0.012f, std::fabs(std::cos(angle)));
			const float depth = std::sin(angle);
			const float cardHalfW = 0.5f * ratio;
			const float cardHalfH = 0.5f;
			const float corner = 0.045f;
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float pixel = 1.5f / height;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade background = Mix(Shade{ 24.0f, 26.0f, 46.0f }, Shade{ 6.0f, 7.0f, 14.0f }, Clamp01(std::sqrt(x * x + y * y) / halfDiagonal));
				background = background + Shade{ 90.0f, 70.0f, 160.0f } * (Pulse(x, 0.0f, 0.5f * ratio) * Pulse(y, 0.0f, 0.28f) * 0.18f);
				float px = x;
				float py = y / scaleY;
				float qx = std::fabs(px) - (cardHalfW - corner);
				float qy = std::fabs(py) - (cardHalfH - corner);
				float outside = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - corner;
				if (outside > pixel)
				{
					float shadow = std::exp(-std::max(0.0f, outside) * 14.0f) * 0.5f * scaleY;
					return background * (1.0f - shadow);
				}
				float edgeShine = 1.0f - scaleY;
				float border = SmoothStep(-0.014f, -0.004f, outside);
				float sampleU = 0.5f + x / (2.0f * cardHalfW);
				float sampleV = 0.5f + py / (2.0f * cardHalfH);
				const Picture& picture = showFirst ? a : b;
				Shade shade = picture.Smooth(sampleU, sampleV);
				float light = 0.72f + 0.28f * scaleY + 0.10f * depth * (showFirst ? -1.0f : 1.0f);
				shade = shade * light;
				shade = Mix(shade, Shade{ 244.0f, 240.0f, 232.0f }, border * 0.9f * edgeShine);
				shade = shade + white * (Pulse(scaleY, 0.0f, 0.05f) * 0.25f * edgeShine);
				return shade;
			});
			break;
		}

		case LookTransition::Carousel:
		{
			const float angle = eased * (pi * 0.5f);
			const float depth = 2.6f;
			const float radius = ratio * depth / (2.0f * depth + ratio);
			const float faceWidth = 2.0f * radius;
			const float faceHeight = (depth - radius) / depth;
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			struct Face
			{
				float theta;
				const Picture* picture;
			};
			const Face faces[2] = { { -angle, &a }, { pi * 0.5f - angle, &b } };
			paint([&](float u, float v)
			{
				float sx = (u - 0.5f) * ratio;
				float sy = v - 0.5f;
				Shade background = Mix(Shade{ 22.0f, 18.0f, 44.0f }, Shade{ 5.0f, 5.0f, 14.0f }, Clamp01(std::sqrt(sx * sx + sy * sy) / halfDiagonal));
				float beam = std::sin((u * 5.0f + v * 2.0f) * pi + p * 4.0f) * 0.5f + 0.5f;
				background = background + Shade{ 70.0f, 40.0f, 130.0f } * (beam * beam * 0.16f);
				for (int i = 0; i < 2; i++)
				{
					float theta = faces[i].theta;
					float cosT = std::cos(theta);
					float sinT = std::sin(theta);
					if (depth * cosT - radius <= 0.0f)
						continue;
					float denominator = depth * cosT - sx * sinT;
					if (denominator <= 0.0001f)
						continue;
					float t = (depth * cosT - radius) / denominator;
					if (t <= 0.0f || t > 4.0f)
						continue;
					float px = t * sx;
					float py = t * sy;
					float pz = depth * (1.0f - t);
					float local = (px - radius * sinT) * cosT - (pz - radius * cosT) * sinT;
					if (std::fabs(local) > faceWidth * 0.5f || std::fabs(py) > faceHeight * 0.5f)
						continue;
					float sampleU = 0.5f + local / faceWidth;
					float sampleV = 0.5f + py / faceHeight;
					Shade shade = faces[i].picture->Smooth(sampleU, sampleV);
					float light = 1.0f - 0.26f * (1.0f - cosT);
					float edge = std::max(std::fabs(local) / (faceWidth * 0.5f), std::fabs(py) / (faceHeight * 0.5f));
					float rim = SmoothStep(0.94f, 1.0f, edge) * std::sin(angle * 2.0f);
					shade = shade * light + Shade{ 255.0f, 210.0f, 230.0f } * (rim * 0.22f);
					return shade;
				}
				return background;
			});
			break;
		}

		case LookTransition::TunnelZoom:
		{
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float zoom = isFirst ? 1.0f + 6.5f * half * half * half : 0.34f + 0.66f * (1.0f - rest * rest);
			const float blur = isFirst ? 0.55f * half * half : 0.45f * rest;
			const Picture& picture = isFirst ? a : b;
			const float glow = isFirst ? half * half * half : rest * rest;
			const float presence = SmoothStep(0.0f, 0.10f, p) * (1.0f - SmoothStep(0.90f, 1.0f, p));
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				float angle = std::atan2(y, x);
				Shade shade = picture.Zoomed(u, v, zoom, blur);
				float rays = std::pow(0.5f + 0.5f * std::sin(angle * 26.0f + std::sin(angle * 5.0f + p * 9.0f) * 2.0f + distance * 6.0f - p * 22.0f), 5.0f);
				float falloff = std::exp(-distance * distance * 3.0f);
				float pulse = 0.55f + 0.45f * std::sin(p * 38.0f + distance * 14.0f);
				Shade light = Mix(Shade{ 80.0f, 180.0f, 255.0f }, white, Clamp01(rays * 0.7f));
				shade = shade * (1.0f - 0.28f * falloff * (1.0f - rays) * presence);
				shade = shade + light * (rays * falloff * (0.30f + 0.35f * pulse) * (0.5f + 0.5f * glow) * presence);
				shade = shade + Shade{ 160.0f, 220.0f, 255.0f } * (Pulse(distance, 0.0f, 0.20f) * (0.35f + 0.65f * glow) * presence);
				return Mix(shade, white, Clamp01(Pulse(distance, 0.0f, 0.06f) * glow * 0.75f * presence));
			});
			break;
		}

		case LookTransition::Hyperspace:
		{
			const float blend = SmoothStep(0.3f, 0.7f, p);
			const float zoomA = 1.0f + 0.55f * p * p;
			const float zoomB = 1.0f + 0.55f * (1.0f - p) * (1.0f - p);
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const int sectors = 48;
			const float sectorSize = 2.0f * pi / sectors;
			const float presence = SmoothStep(0.0f, 0.12f, p) * (1.0f - SmoothStep(0.88f, 1.0f, p));
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y);
				float angle = std::atan2(y, x);
				Shade shade = Mix(a.Zoomed(u, v, zoomA, 0.10f * force), b.Zoomed(u, v, zoomB, 0.10f * force), blend);
				shade = shade * (1.0f - 0.22f * force) + Shade{ 16.0f, 30.0f, 70.0f } * (force * 0.55f);
				int sector = (int)std::floor((angle + pi) / sectorSize);
				if (sector >= sectors)
					sector = sectors - 1;
				float radial = distance / halfDiagonal;
				float streak = 0.0f;
				float streakLight = 0.0f;
				for (int layer = 0; layer < 3; layer++)
				{
					float starAngle = (sector + 0.5f + (Scatter(sector, layer, 181) - 0.5f) * 0.7f) * sectorSize - pi;
					float lateral = (angle - starAngle) * std::max(0.05f, distance);
					float speed = 0.9f + 0.5f * layer;
					float head = std::fmod(Scatter(sector, layer + 7, 181) + p * speed, 1.0f) * 1.15f;
					float tail = std::max(0.0f, head - (0.10f + 0.22f * force + 0.06f * layer));
					if (radial < tail || radial > head)
						continue;
					float width = 0.0035f + 0.004f * layer + 0.006f * force;
					float line = std::exp(-(lateral * lateral) / (width * width));
					float along = Clamp01((radial - tail) / std::max(0.001f, head - tail));
					float fade = (1.0f - along) * SmoothStep(0.0f, 0.12f, along) * std::min(1.0f, head * 4.0f);
					float brightness = line * fade * (0.55f + 0.45f * Scatter(sector, layer + 13, 181));
					streak += brightness;
					streakLight += brightness * (0.75f + 0.25f * Scatter(sector, layer + 19, 181));
				}
				float amount = (1.0f - 0.35f * std::fabs(p * 2.0f - 1.0f)) * presence;
				shade = shade + Mix(Shade{ 130.0f, 190.0f, 255.0f }, white, Clamp01(streakLight)) * (streak * 1.25f * amount);
				shade = shade + Shade{ 90.0f, 150.0f, 255.0f } * (Pulse(distance, 0.0f, 0.12f) * 0.35f * force * presence);
				return shade;
			});
			break;
		}

		case LookTransition::BlackHole:
		{
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float horizon = 1.05f * eased;
			const float twist = 4.2f * force;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float length = std::sqrt(x * x + y * y);
				float r = length / halfDiagonal;
				float inside = SmoothStep(horizon + 0.025f, horizon - 0.025f, r);
				float dir = inside > 0.5f ? -1.0f : 1.0f;
				float angle = twist / (0.25f + r) * dir * 0.55f;
				float cosine = std::cos(angle);
				float sine = std::sin(angle);
				float nearEdge = (r - horizon) / 0.18f;
				float pull = 1.0f - 0.10f * force * std::exp(-nearEdge * nearEdge);
				float sx = (x * cosine - y * sine) * pull;
				float sy = (x * sine + y * cosine) * pull;
				Shade shade = Mix(a.Smooth(sx / ratio + 0.5f, sy + 0.5f), b.Smooth(sx / ratio + 0.5f, sy + 0.5f), inside);
				float delta = r - horizon;
				float ring = Pulse(delta, 0.0f, 0.035f);
				float glow = Pulse(delta, 0.0f, 0.16f);
				float shadow = delta > 0.0f ? std::exp(-delta * 18.0f) : 0.0f;
				shade = shade * (1.0f - 0.55f * shadow);
				float side = std::cos(std::atan2(y, x) - 0.6f + p * 3.0f) * 0.5f + 0.5f;
				Shade hot = Mix(Shade{ 255.0f, 120.0f, 30.0f }, Shade{ 120.0f, 200.0f, 255.0f }, side);
				shade = shade + hot * (glow * 0.55f) + Mix(hot, white, 0.6f) * (ring * 0.85f);
				shade = shade + Shade{ 70.0f, 40.0f, 130.0f } * (Pulse(r, horizon * 0.35f, 0.25f) * inside * 0.30f * force);
				return Mix(shade, white, Clamp01(Pulse(delta, 0.0f, 0.010f) * 0.6f));
			});
			break;
		}

		case LookTransition::DollyZoom:
		{
			const float blend = SmoothStep(0.38f, 0.62f, p);
			const float bend = 0.42f * force;
			const float zoom = 1.0f + 0.16f * force;
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float length = std::sqrt(x * x + y * y);
				float r = length / halfDiagonal;
				float factor = zoom * (1.0f + bend * (r * r - 0.42f));
				float sx = x / factor;
				float sy = y / factor;
				float sampleU = sx / ratio + 0.5f;
				float sampleV = sy + 0.5f;
				Shade shade = Mix(a.Smooth(sampleU, sampleV), b.Smooth(sampleU, sampleV), blend);
				shade = shade * (1.0f - 0.20f * force * r * r);
				shade = shade + Shade{ 90.0f, 150.0f, 255.0f } * (Pulse(r, 0.78f, 0.05f) * force * 0.20f);
				return shade;
			});
			break;
		}

		case LookTransition::Parallax:
		{
			const float blend = SmoothStep(0.32f, 0.68f, p);
			const float shiftA = -0.42f * eased;
			const float shiftB = 0.42f * (1.0f - eased);
			const float zoomA = 1.0f + 0.22f * eased;
			const float zoomB = 1.0f + 0.22f * (1.0f - eased);
			const float tiltA = 0.05f * eased;
			const float tiltB = -0.05f * (1.0f - eased);
			const float blur = 0.35f * force;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade first = a.Zoomed((x - shiftA) / ratio + 0.5f, y + tiltA + 0.5f, zoomA, blur);
				Shade second = b.Zoomed((x - shiftB) / ratio + 0.5f, y + tiltB + 0.5f, zoomB, blur);
				Shade shade = Mix(first, second, blend);
				float edge = std::fabs(u - 0.5f) * 2.0f;
				shade = shade * (1.0f - 0.18f * edge * edge * force);
				return shade;
			});
			break;
		}

		case LookTransition::NeonPulse:
		{
			const float blend = SmoothStep(0.38f, 0.62f, p);
			const float zoom = 1.0f + 0.10f * force;
			const float size = (0.22f + 0.78f * eased) * 1.25f;
			const float halfW = ratio * 0.5f * size;
			const float halfH = 0.5f * size;
			const float corner = 0.18f * std::min(halfW, halfH);
			const float pixel = 1.5f / height;
			const float presence = SmoothStep(0.0f, 0.08f, p) * (1.0f - SmoothStep(0.92f, 1.0f, p));
			const Shade neon = Mix(FromHue(0.90f), FromHue(0.52f), eased);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade first = a.Zoomed(u, v, zoom, 0.0f);
				Shade second = b.Zoomed(u, v, zoom, 0.0f);
				Shade shade = Mix(first, second, blend);
				float qx = std::fabs(x) - (halfW - corner);
				float qy = std::fabs(y) - (halfH - corner);
				float distance = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - corner;
				float core = Pulse(distance, 0.0f, 0.010f + pixel);
				float halo = Pulse(distance, 0.0f, 0.055f);
				float innerLine = Pulse(distance, 0.07f, 0.012f);
				float innerHalo = Pulse(distance, 0.07f, 0.035f);
				float flicker = 0.82f + 0.18f * std::sin(p * 70.0f + u * 14.0f);
				float glow = (core + halo * 0.45f + innerLine * 0.55f + innerHalo * 0.22f) * flicker * presence;
				float scan = 0.5f + 0.5f * std::sin(v * 240.0f * pi + p * 18.0f);
				shade = shade * (1.0f - 0.20f * force * (1.0f - scan));
				shade = shade * (1.0f - 0.25f * halo * force);
				shade = shade + neon * (glow * 0.95f);
				return Mix(shade, white, Clamp01(core * 0.75f * flicker * presence));
			});
			break;
		}

		case LookTransition::LaserScan:
		{
			const float position = -0.22f + 1.44f * eased;
			const float wave = 0.012f * std::sin(p * 22.0f);
			paint([&](float u, float v)
			{
				float line = u + wave * std::sin(v * 8.0f + p * 14.0f);
				float inside = SmoothStep(position + 0.0025f, position - 0.0025f, line);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), inside);
				float delta = line - position;
				float glow = Pulse(delta, 0.0f, 0.055f);
				float halo = Pulse(delta, 0.0f, 0.13f);
				float core = Pulse(delta, 0.0f, 0.006f);
				float after = delta < 0.0f ? std::exp(delta * 16.0f) : 0.0f;
				float scanLine = 0.5f + 0.5f * std::sin(v * 180.0f * pi);
				shade = shade * (1.0f - 0.14f * after * (1.0f - scanLine));
				shade = shade + Shade{ 255.0f, 35.0f, 70.0f } * (glow * 0.85f + halo * 0.28f) + Shade{ 255.0f, 220.0f, 220.0f } * (core * 0.7f);
				return Mix(shade, white, Clamp01(core * 0.85f));
			});
			break;
		}

		case LookTransition::Hologram:
		{
			const float blend = SmoothStep(0.32f, 0.68f, p);
			const int moment = (int)(p * 18.0f);
			const float glitch = force;
			paint([&](float u, float v)
			{
				int line = (int)(v * 86.0f);
				float jitter = (Scatter(line, moment, 191) - 0.5f) * 0.055f * glitch + (Scatter(line, moment + 3, 191) > 0.92f ? (Scatter(line, moment + 5, 191) - 0.5f) * 0.22f * glitch : 0.0f);
				float movedU = u + jitter;
				float split = 0.012f * glitch;
				Shade first = a.Split(movedU, v, split);
				Shade second = b.Split(movedU, v, -split);
				Shade shade = Mix(first, second, blend);
				float gray = GetLight(shade);
				Shade hologram = Shade{ gray * 0.35f, gray * 0.92f, gray * 1.12f } + Shade{ 30.0f, 110.0f, 140.0f } * 0.35f;
				shade = Mix(shade, hologram, 0.55f * glitch);
				float scan = 0.5f + 0.5f * std::sin(v * 210.0f * pi + p * 30.0f);
				shade = shade * (1.0f - 0.28f * glitch * (1.0f - scan));
				float band = Pulse(v - std::fmod(p * 1.4f, 1.0f), 0.0f, 0.05f);
				shade = shade + Shade{ 90.0f, 240.0f, 255.0f } * (band * glitch * 0.45f);
				float tear = Scatter(line, moment + 9, 191) > 0.955f ? 1.0f : 0.0f;
				shade = shade + Shade{ 130.0f, 245.0f, 255.0f } * (tear * glitch * (0.25f + 0.35f * Scatter((int)(u * 40.0f), line, moment)));
				float flicker = 1.0f - 0.10f * force * (0.5f + 0.5f * std::sin(p * 90.0f));
				return shade * flicker;
			});
			break;
		}

		case LookTransition::SignalLoss:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const int moment = (int)(p * 26.0f);
			const float strength = force;
			const int rowCount = 90;
			const float noiseScale = 4.0f;
			paint([&](float u, float v)
			{
				int row = (int)(v * rowCount);
				float tear = (Scatter(row, moment, 197) - 0.5f) * 0.20f * strength * strength;
				float roll = std::fmod(p * 1.6f, 1.0f);
				float bar = Pulse(v, roll, 0.04f);
				float movedU = u + tear + bar * 0.06f * strength;
				Shade first = a.Split(movedU, v, 0.018f * strength);
				Shade second = b.Split(movedU, v, 0.018f * strength);
				Shade shade = Mix(first, second, blend);
				float gray = GetLight(shade);
				shade = Mix(shade, Shade{ gray, gray, gray }, 0.35f * strength);
				int nx = (int)std::floor(u * width / noiseScale);
				int ny = (int)std::floor(v * height / noiseScale);
				float noise = Scatter(nx, ny, moment + 17) - 0.5f;
				float staticAmount = 0.55f * strength + bar * 0.35f * strength;
				shade = shade + Shade{ noise * 240.0f, noise * 240.0f, noise * 250.0f } * staticAmount;
				float snow = Scatter((int)std::floor(u * 260.0f), row, moment + 23);
				if (snow < 0.035f * strength)
					shade = shade + Shade{ 220.0f, 230.0f, 255.0f } * 0.6f;
				shade = shade + white * (bar * strength * 0.25f);
				return shade * (1.0f - 0.18f * strength * (row & 1));
			});
			break;
		}

		case LookTransition::CrtRoll:
		{
			const float roll = eased;
			const float pixel = 1.5f / height;
			const float style = SmoothStep(0.0f, 0.08f, p) * (1.0f - SmoothStep(0.92f, 1.0f, p));
			paint([&](float u, float v)
			{
				float cx = (u - 0.5f) * 2.0f;
				float cy = (v - 0.5f) * 2.0f;
				float r2 = cx * cx * 0.6f + cy * cy * 0.6f;
				float curvedU = Clamp01(0.5f + (u - 0.5f) * (1.0f + 0.075f * r2));
				float curvedV = Clamp01(0.5f + (v - 0.5f) * (1.0f + 0.11f * r2));
				float place = curvedV + roll;
				const Picture* picture;
				float sampleV;
				if (place < 1.0f)
				{
					picture = &a;
					sampleV = place;
				}
				else
				{
					picture = &b;
					sampleV = place - 1.0f;
				}
				const Picture& plainPicture = v + roll < 1.0f ? a : b;
				Shade plain = plainPicture.Smooth(u, v);
				float qx = std::fabs(cx) - 0.75f;
				float qy = std::fabs(cy) - 0.75f;
				float corner = 0.22f;
				float screen = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - corner;
				float mask = SmoothStep(pixel * 2.5f, -pixel * 2.5f, screen);
				if (mask <= 0.001f)
					return Mix(plain, Shade{ 4.0f, 5.0f, 9.0f }, style);
				float split = 0.010f * (0.4f + 0.6f * std::fabs(cy));
				Shade shade = picture->Split(curvedU, sampleV, split);
				float scan = 0.5f + 0.5f * std::sin(v * 260.0f * pi);
				shade = shade * (0.86f + 0.14f * scan);
				float seam = place < 1.0f ? 1.0f - place : place - 1.0f;
				float seamLine = std::exp(-seam * 45.0f);
				shade = shade + Shade{ 150.0f, 200.0f, 255.0f } * (seamLine * 0.35f);
				shade = shade * mask;
				shade = shade + Shade{ 40.0f, 70.0f, 120.0f } * (Pulse(screen, 0.0f, 0.03f) * 0.25f);
				return Mix(plain, shade, style);
			});
			break;
		}

		case LookTransition::PixelSort:
		{
			const int columns = ratio >= 1.0f ? 84 : 48;
			paint([&](float u, float v)
			{
				int col = std::min(columns - 1, (int)(u * columns));
				float delay = 0.26f * Scatter(col, 0, 199) + 0.06f * (col / (float)columns);
				float t = Clamp01((p - delay) / 0.58f);
				bool downward = Scatter(col, 2, 199) < 0.55f;
				float edge = -0.15f + 1.35f * EaseOutCubic(t);
				float along = downward ? v : 1.0f - v;
				float delta = along - edge;
				float inside = SmoothStep(0.012f, -0.012f, delta);
				Shade first = a.Smooth(u, v);
				float sampleAlong = edge + (along - edge) * (0.35f + 0.65f * (1.0f - 0.5f * force));
				Shade smeared = a.Smooth(u, downward ? sampleAlong : 1.0f - sampleAlong);
				float zone = SmoothStep(0.22f, 0.0f, std::fabs(delta)) * (1.0f - inside);
				first = Mix(first, smeared, zone * 0.8f);
				Shade second = b.Smooth(u, v);
				Shade shade = Mix(first, second, inside);
				float glow = Pulse(delta, 0.0f, 0.03f);
				shade = shade + Shade{ 255.0f, 210.0f, 90.0f } * (glow * 0.35f * (1.0f - t));
				float streak = std::exp(-std::fabs(delta) * 22.0f) * (1.0f - inside);
				shade = shade * (1.0f + 0.15f * streak);
				return shade;
			});
			break;
		}

		case LookTransition::Halftone:
		{
			const float cell = 0.085f;
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float pixel = 1.3f / height;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float rx = (x + y) * 0.70710678f / cell;
				float ry = (x - y) * 0.70710678f / cell;
				int cellX = (int)std::floor(rx);
				int cellY = (int)std::floor(ry);
				float fx = rx - cellX - 0.5f;
				float fy = ry - cellY - 0.5f;
				float distance = std::sqrt(fx * fx + fy * fy) * cell;
				float centerX = (cellX + cellY) * 0.70710678f * cell;
				float centerY = (cellX - cellY) * 0.70710678f * cell;
				float diagonal = Clamp01(std::sqrt(centerX * centerX + centerY * centerY) / halfDiagonal);
				float delay = 0.24f * diagonal + 0.08f * Scatter(cellX, cellY, 211);
				float t = Clamp01((p - delay) / 0.64f);
				float radius = cell * 0.82f * t;
				float inside = t <= 0.0f ? 0.0f : (t >= 1.0f ? 1.0f : SmoothStep(radius + pixel, radius - pixel, distance));
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), inside);
				float active = SmoothStep(0.0f, 0.03f, t) * (1.0f - SmoothStep(0.97f, 1.0f, t));
				float edge = Pulse(distance - radius, 0.0f, pixel * 1.8f) * active;
				shade = shade * (1.0f - 0.30f * edge);
				shade = shade + Shade{ 255.0f, 240.0f, 210.0f } * (Pulse(distance - radius, 0.0f, pixel * 0.8f) * 0.18f * (1.0f - t) * active);
				return shade;
			});
			break;
		}

		case LookTransition::CodeRain:
		{
			const int columns = ratio >= 1.0f ? 44 : 28;
			const float glyphRows = 2.0f * columns / ratio;
			const float presence = SmoothStep(0.0f, 0.12f, p) * (1.0f - SmoothStep(0.88f, 1.0f, p));
			paint([&](float u, float v)
			{
				int col = std::min(columns - 1, (int)(u * columns));
				float colX = u * columns - col;
				float delay = 0.22f * Scatter(col, 1, 223);
				float speed = 0.85f + 0.45f * Scatter(col, 2, 223);
				float reach = (-0.10f + 1.35f * Clamp01((eased - delay) / 0.78f)) * speed;
				float head = reach;
				float inside = SmoothStep(head + 0.015f, head - 0.015f, v);
				Shade first = a.Smooth(u, v);
				Shade second = b.Smooth(u, v);
				Shade shade = Mix(first, second, inside);
				float green = 0.0f;
				float trail = head - v;
				if (trail > 0.0f && trail < 0.38f)
				{
					float row = std::floor(v * glyphRows);
					float rowY = v * glyphRows - row;
					float subX = colX * 3.0f;
					float subY = rowY * 5.0f;
					int bitX = (int)subX;
					int bitY = (int)subY;
					float fx = subX - bitX;
					float fy = subY - bitY;
					bool gap = fx > 0.72f || fy > 0.80f;
					int seed = 227 + (int)(p * 10.0f) % 3;
					float bit = Scatter(col * 7 + bitX, (int)row * 11 + bitY, seed);
					float density = (1.0f - trail / 0.38f) * 0.75f + 0.25f;
					if (!gap && bit < density * 0.62f)
						green = (1.0f - trail / 0.38f) * (0.55f + 0.45f * bit);
				}
				float headGlow = Pulse(v, head, 0.016f);
				float tint = 0.45f * (0.35f + 0.65f * force) * (inside > 0.5f ? 1.0f : 0.5f) * presence;
				shade = Mix(shade, Shade{ shade.red * 0.45f, shade.green * 0.85f + 10.0f, shade.blue * 0.55f }, tint);
				shade = shade + Shade{ 60.0f, 255.0f, 110.0f } * (green * 0.85f * (0.5f + 0.5f * force) * presence);
				shade = shade + Shade{ 190.0f, 255.0f, 200.0f } * (headGlow * 0.85f * presence) + Shade{ 40.0f, 200.0f, 90.0f } * (Pulse(v, head, 0.06f) * 0.35f * presence);
				return shade;
			});
			break;
		}

		case LookTransition::BokehDrift:
		{
			const float blend = SmoothStep(0.3f, 0.7f, p);
			const float zoom = 1.0f + 0.06f * std::sin(p * pi);
			const float presence = SmoothStep(0.0f, 0.12f, p) * (1.0f - SmoothStep(0.88f, 1.0f, p));
			struct Disc
			{
				float x;
				float y;
				float radius;
				float driftX;
				float driftY;
				float phase;
				Shade color;
			};
			std::vector<Disc> discs;
			for (int i = 0; i < 12; i++)
			{
				Disc disc;
				disc.x = Scatter(i, 1, 233);
				disc.y = Scatter(i, 2, 233);
				disc.radius = 0.055f + 0.11f * Scatter(i, 3, 233);
				disc.driftX = (Scatter(i, 4, 233) - 0.5f) * 0.25f;
				disc.driftY = -0.15f - 0.25f * Scatter(i, 5, 233);
				disc.phase = Scatter(i, 6, 233) * 2.0f * pi;
				disc.color = FromHue(Scatter(i, 7, 233) * 0.8f + 0.1f, 0.55f, 1.0f);
				discs.push_back(disc);
			}
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				for (const Disc& disc : discs)
				{
					float cx = (disc.x + disc.driftX * p - 0.5f) * ratio;
					float cy = disc.y + disc.driftY * p - 0.5f;
					float radius = disc.radius * (0.85f + 0.25f * std::sin(p * 5.0f + disc.phase));
					float dx = x - cx;
					float dy = y - cy;
					float distance = std::sqrt(dx * dx + dy * dy);
					if (distance > radius)
						continue;
					float part = distance / radius;
					float body = SmoothStep(1.0f, 0.72f, part);
					float rim = Pulse(part, 0.90f, 0.07f);
					float twinkle = 0.45f + 0.55f * (0.5f + 0.5f * std::sin(p * 9.0f + disc.phase));
					float alpha = (body * 0.16f + rim * 0.42f) * twinkle * (0.5f + 0.5f * force) * presence;
					shade = Mix(shade, disc.color, Clamp01(alpha));
					shade = shade + disc.color * (body * 0.10f * twinkle * force * presence);
				}
				return shade;
			});
			break;
		}

		case LookTransition::LensFlare:
		{
			const float blend = SmoothStep(0.35f, 0.65f, p);
			const float zoom = 1.0f + 0.10f * force;
			const float flare = Pulse(p, 0.5f, 0.13f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float distance = std::sqrt(x * x + y * y);
				float core = Pulse(distance, 0.0f, 0.035f);
				float bloom = Pulse(distance, 0.0f, 0.16f);
				float streak = std::exp(-(y * y) / (0.007f * 0.007f)) * std::exp(-(x * x) / (0.55f * 0.55f));
				float streakWide = std::exp(-(y * y) / (0.035f * 0.035f)) * std::exp(-(x * x) / (0.35f * 0.35f));
				float ray = std::exp(-std::fabs(y) / 0.012f) * std::exp(-std::fabs(x) / 0.10f) + std::exp(-std::fabs(x) / 0.012f) * std::exp(-std::fabs(y) / 0.10f);
				float light = (core * 1.1f + bloom * 0.35f + streak * 0.95f + streakWide * 0.35f + ray * 0.35f) * flare;
				shade = shade * (1.0f + 0.22f * flare);
				shade = shade + Mix(Shade{ 120.0f, 190.0f, 255.0f }, white, 0.65f) * light;
				for (int i = 0; i < 3; i++)
				{
					float gcx = (i == 0 ? 0.24f : i == 1 ? -0.20f : 0.11f) * ratio;
					float gcy = i == 0 ? 0.14f : i == 1 ? -0.11f : 0.04f;
					float gdx = x - gcx;
					float gdy = y - gcy;
					float gd = std::sqrt(gdx * gdx + gdy * gdy);
					float gr = 0.035f + 0.03f * i;
					float ghost = SmoothStep(gr, gr * 0.65f, gd) * (0.16f + 0.10f * i);
					float ring = Pulse(gd, gr, gr * 0.12f) * 0.35f;
					Shade ghostColor = i == 0 ? Shade{ 120.0f, 230.0f, 255.0f } : i == 1 ? Shade{ 255.0f, 150.0f, 80.0f } : Shade{ 190.0f, 120.0f, 255.0f };
					shade = shade + ghostColor * ((ghost + ring) * flare * 0.6f);
				}
				return Mix(shade, white, Clamp01(core * flare * 0.85f));
			});
			break;
		}

		case LookTransition::Aurora:
		{
			const float blend = SmoothStep(0.3f, 0.7f, p);
			const float zoom = 1.0f + 0.05f * force;
			const float presence = SmoothStep(0.0f, 0.12f, p) * (1.0f - SmoothStep(0.88f, 1.0f, p));
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float night = 0.55f * force;
				shade = shade * (1.0f - night) + Shade{ 8.0f, 16.0f, 34.0f } * night;
				Shade ribbon;
				for (int i = 0; i < 3; i++)
				{
					float phase = i * 1.7f;
					float center = 0.20f + 0.17f * i + 0.07f * std::sin(u * (3.5f + i * 0.8f) * pi + p * (5.0f + i) + phase);
					float height = 0.14f + 0.05f * i;
					float wave = (v - center) / height;
					float body = std::exp(-wave * wave);
					float curtain = 0.55f + 0.45f * std::sin(u * (60.0f + i * 14.0f) * pi + phase * 3.0f + std::sin(u * 11.0f + p * 6.0f) * 2.0f);
					float rays = SmoothStep(0.25f, 0.9f, curtain);
					float alpha = body * (0.35f + 0.65f * rays) * (0.55f + 0.45f * force) * presence;
					Shade color = i == 0 ? Shade{ 70.0f, 255.0f, 170.0f } : i == 1 ? Shade{ 90.0f, 210.0f, 255.0f } : Shade{ 190.0f, 110.0f, 255.0f };
					ribbon = ribbon + color * alpha;
				}
				shade = shade + ribbon * 0.62f;
				float horizon = SmoothStep(0.85f, 1.0f, v);
				return shade + Shade{ 30.0f, 80.0f, 90.0f } * (horizon * force * 0.25f);
			});
			break;
		}

		case LookTransition::RainbowSweep:
		{
			const float edge = -0.45f + 1.95f * eased;
			const float band = 0.22f;
			paint([&](float u, float v)
			{
				float coord = u + (v - 0.5f) * 0.22f + 0.025f * std::sin(v * 10.0f + p * 9.0f);
				float local = (coord - edge) / band;
				if (local > 1.0f)
					return a.Smooth(u, v);
				if (local < -1.0f)
					return b.Smooth(u, v);
				float hue = 0.55f + local * 0.28f + v * 0.35f + p * 0.25f;
				Shade rainbow = FromHue(hue, 0.85f, 1.0f);
				float gloss = Pulse(local, 0.1f, 0.28f);
				float edgeGlow = std::exp(-std::pow((std::fabs(local) - 1.0f) * 12.0f, 2.0f));
				Shade shade = Mix(rainbow, white, Clamp01(gloss * 0.55f + edgeGlow * 0.35f));
				return shade * (0.85f + 0.15f * std::sin(v * 40.0f + local * 8.0f));
			});
			break;
		}

		case LookTransition::Eclipse:
		{
			const float blend = SmoothStep(0.32f, 0.68f, p);
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float moonRadius = 0.34f * halfDiagonal;
			const float moonX = (1.0f - 2.0f * eased) * 0.95f * ratio;
			const float moonY = 0.03f * halfDiagonal * std::sin(p * pi * 2.0f);
			const float pixel = 1.5f / height;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), blend);
				float sunDistance = std::sqrt(x * x + y * y);
				float moonDistance = std::sqrt((x - moonX) * (x - moonX) + (y - moonY) * (y - moonY));
				float proximity = std::exp(-(moonX * moonX) / (0.55f * ratio * ratio + 0.01f));
				float night = (0.35f + 0.30f * proximity) * force;
				shade = shade * (1.0f - night);
				float corona = std::exp(-std::pow((sunDistance - moonRadius * 0.9f) / (moonRadius * 0.8f), 2.0f)) * proximity;
				float ring = Pulse(moonDistance, moonRadius, 0.035f) * (0.55f + 0.45f * proximity);
				float ringWide = Pulse(moonDistance, moonRadius, 0.14f) * 0.5f * proximity;
				float sunGlow = Pulse(sunDistance, 0.0f, 0.25f) * proximity;
				float insideMoon = SmoothStep(moonRadius + pixel, moonRadius - pixel, moonDistance);
				shade = shade + (Shade{ 255.0f, 210.0f, 140.0f } * (corona * 0.45f + sunGlow * 0.35f) + Shade{ 255.0f, 245.0f, 225.0f } * (ring * 0.95f + ringWide * 0.35f)) * force;
				Shade moon = Mix(Shade{ 5.0f, 6.0f, 14.0f }, Shade{ 18.0f, 16.0f, 30.0f }, Clamp01(moonDistance / moonRadius));
				moon = moon + Shade{ 255.0f, 235.0f, 200.0f } * (Pulse(moonDistance, moonRadius - pixel * 1.5f, pixel * 1.6f) * 0.8f);
				return Mix(shade, moon, insideMoon);
			});
			break;
		}

		case LookTransition::Confetti:
		{
			struct Piece
			{
				float x;
				float y;
				float vx;
				float vy;
				float gravity;
				float angle;
				float spin;
				float width;
				float height;
				float phase;
				Shade color;
			};
			std::vector<Piece> pieces;
			for (int i = 0; i < 44; i++)
			{
				Piece piece;
				bool burst = i < 26;
				float angle = Scatter(i, 1, 241) * 2.0f * pi;
				float speed = 0.35f + 0.55f * Scatter(i, 2, 241);
				if (burst)
				{
					piece.x = 0.5f + (Scatter(i, 3, 241) - 0.5f) * 0.12f;
					piece.y = 0.5f + (Scatter(i, 4, 241) - 0.5f) * 0.12f;
					piece.vx = std::cos(angle) * speed * 0.9f;
					piece.vy = std::sin(angle) * speed * 0.7f - 0.15f;
					piece.gravity = 0.55f + 0.25f * Scatter(i, 5, 241);
				}
				else
				{
					piece.x = Scatter(i, 3, 241);
					piece.y = -0.10f - 0.25f * Scatter(i, 4, 241);
					piece.vx = (Scatter(i, 6, 241) - 0.5f) * 0.35f;
					piece.vy = 0.65f + 0.55f * Scatter(i, 5, 241);
					piece.gravity = 0.05f;
				}
				piece.angle = Scatter(i, 7, 241) * 2.0f * pi;
				piece.spin = (Scatter(i, 8, 241) - 0.5f) * 9.0f;
				piece.width = 0.018f + 0.016f * Scatter(i, 9, 241);
				piece.height = 0.012f + 0.014f * Scatter(i, 10, 241);
				piece.phase = Scatter(i, 11, 241) * 2.0f * pi;
				piece.color = FromHue(Scatter(i, 12, 241), 0.85f, 1.0f);
				pieces.push_back(piece);
			}
			const float blend = SmoothStep(0.32f, 0.68f, p);
			const float zoom = 1.0f + 0.08f * force;
			const float pieceFade = SmoothStep(0.0f, 0.05f, p) * (1.0f - SmoothStep(0.82f, 1.0f, p));
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				for (const Piece& piece : pieces)
				{
					float px = (piece.x + piece.vx * p - 0.5f) * ratio;
					float py = piece.y + piece.vy * p + piece.gravity * p * p - 0.5f;
					float dx = x - px;
					float dy = y - py;
					if (std::fabs(dx) > 0.08f || std::fabs(dy) > 0.08f)
						continue;
					float spin = piece.angle + piece.spin * p;
					float cosine = std::cos(spin);
					float sine = std::sin(spin);
					float lx = dx * cosine + dy * sine;
					float ly = -dx * sine + dy * cosine;
					float flip = std::fabs(std::cos(p * 8.0f + piece.phase));
					float halfW = piece.width;
					float halfH = piece.height * (0.25f + 0.75f * flip);
					if (std::fabs(lx) > halfW || std::fabs(ly) > halfH)
						continue;
					float edge = std::min(halfW - std::fabs(lx), (halfH - std::fabs(ly)) * halfW / std::max(0.001f, halfH));
					float light = 0.72f + 0.28f * flip + 0.12f * (ly / halfH) * (flip > 0.5f ? 1.0f : -1.0f);
					Shade color = piece.color * light + white * (Pulse(edge, 0.0f, 0.0035f) * 0.35f);
					shade = Mix(shade, color, 0.96f * pieceFade);
				}
				return shade;
			});
			break;
		}

		case LookTransition::Fireworks:
		{
			struct Spark
			{
				float x0;
				float y0;
				float dx;
				float dy;
				float speed;
				float size;
			};
			struct Burst
			{
				float x;
				float y;
				float time;
				Shade color;
			};
			const Burst bursts[3] = { { 0.32f, 0.42f, 0.22f, Shade{ 255.0f, 90.0f, 110.0f } }, { 0.68f, 0.36f, 0.40f, Shade{ 90.0f, 200.0f, 255.0f } }, { 0.52f, 0.58f, 0.56f, Shade{ 255.0f, 205.0f, 80.0f } } };
			std::vector<Spark> sparks;
			for (int b = 0; b < 3; b++)
			{
				for (int i = 0; i < 14; i++)
				{
					int id = b * 17 + i;
					float angle = i / 14.0f * 2.0f * pi + Scatter(id, 1, 251) * 0.35f;
					float speed = 0.45f + 0.55f * Scatter(id, 2, 251);
					sparks.push_back({ bursts[b].x, bursts[b].y, std::cos(angle), std::sin(angle), speed, 0.0045f + 0.004f * Scatter(id, 4, 251) });
				}
			}
			const float blend = SmoothStep(0.32f, 0.68f, p);
			const float zoom = 1.0f + 0.07f * force;
			const float endFade = 1.0f - SmoothStep(0.82f, 1.0f, p);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				shade = shade * (1.0f - 0.22f * force);
				for (int b = 0; b < 3; b++)
				{
					float age = p - bursts[b].time;
					if (age > 0.0f && age < 0.22f)
					{
						float bx = (bursts[b].x - 0.5f) * ratio;
						float by = bursts[b].y - 0.5f;
						float d = std::sqrt((x - bx) * (x - bx) + (y - by) * (y - by));
						float flash = std::exp(-d * d / (0.02f + 0.25f * age)) * std::exp(-age * 16.0f);
						shade = shade + bursts[b].color * (flash * 0.8f * endFade);
					}
				}
				for (int b = 0; b < 3; b++)
				{
					float age = p - bursts[b].time;
					if (age <= 0.0f || age > 0.62f)
						continue;
					float fade = Clamp01(1.0f - age / 0.62f);
					float reach = (1.0f - std::exp(-age * 2.6f)) / 2.6f;
					float oldReach = (1.0f - std::exp(-std::max(0.0f, age - 0.045f) * 2.6f)) / 2.6f;
					for (int i = 0; i < 14; i++)
					{
						const Spark& spark = sparks[(size_t)(b * 14 + i)];
						float cx = (spark.x0 - 0.5f) * ratio + spark.dx * spark.speed * reach;
						float cy = spark.y0 - 0.5f + spark.dy * spark.speed * reach + 0.10f * age * age;
						float px = (spark.x0 - 0.5f) * ratio + spark.dx * spark.speed * oldReach;
						float py = spark.y0 - 0.5f + spark.dy * spark.speed * oldReach + 0.10f * std::max(0.0f, age - 0.045f) * std::max(0.0f, age - 0.045f);
						if (x < std::min(px, cx) - 0.04f || x > std::max(px, cx) + 0.04f || y < std::min(py, cy) - 0.04f || y > std::max(py, cy) + 0.04f)
							continue;
						float distance = DistanceToSegment(x, y, px, py, cx, cy);
						float core = Pulse(distance, 0.0f, spark.size);
						float halo = Pulse(distance, 0.0f, spark.size * 4.5f);
						float flicker = 0.75f + 0.25f * std::sin(p * 60.0f + i * 2.3f);
						float amount = (core + halo * 0.35f) * fade * fade * flicker * endFade;
						shade = shade + Mix(bursts[b].color, white, Clamp01(core * 0.75f)) * amount;
					}
				}
				return shade;
			});
			break;
		}

		case LookTransition::Sparkles:
		{
			const float blend = SmoothStep(0.3f, 0.7f, p);
			const float zoom = 1.0f + 0.07f * force;
			const float presence = SmoothStep(0.0f, 0.12f, p) * (1.0f - SmoothStep(0.88f, 1.0f, p));
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float total = 0.0f;
				Shade tint;
				for (int layer = 0; layer < 3; layer++)
				{
					float scale = 5.0f + layer * 3.0f;
					float gx = x * scale + layer * 7.3f;
					float gy = y * scale + layer * 3.1f;
					int cx = (int)std::floor(gx);
					int cy = (int)std::floor(gy);
					float ox = Scatter(cx, cy, 257 + layer * 7) - 0.5f;
					float oy = Scatter(cx, cy, 263 + layer * 7) - 0.5f;
					float dx = gx - cx - 0.5f - ox * 0.7f;
					float dy = gy - cy - 0.5f - oy * 0.7f;
					float phase = Scatter(cx, cy, 269 + layer * 7) * 2.0f * pi;
					float twinkle = 0.5f + 0.5f * std::sin(p * 16.0f + phase);
					float strength = twinkle * twinkle * (0.55f + 0.45f * force) * (1.0f - 0.3f * std::fabs(p * 2.0f - 1.0f)) * presence;
					if (strength < 0.02f)
						continue;
					float size = 0.10f + 0.10f * Scatter(cx, cy, 271 + layer * 7);
					float adx = std::fabs(dx);
					float ady = std::fabs(dy);
					float star = std::exp(-adx / size) * std::exp(-ady / (size * 0.20f)) + std::exp(-ady / size) * std::exp(-adx / (size * 0.20f));
					float core = std::exp(-(dx * dx + dy * dy) / (size * size * 0.08f));
					float value = (star * 0.55f + core * 0.75f) * strength;
					if (value <= 0.01f)
						continue;
					Shade color = layer == 0 ? Shade{ 255.0f, 250.0f, 225.0f } : layer == 1 ? Shade{ 255.0f, 225.0f, 140.0f } : Shade{ 150.0f, 225.0f, 255.0f };
					tint = tint + color * value;
					total += value;
				}
				shade = shade + tint * 0.9f;
				return Mix(shade, white, Clamp01(total * 0.35f));
			});
			break;
		}

		case LookTransition::BubblePop:
		{
			struct Bubble
			{
				float x;
				float y;
				float driftX;
				float driftY;
				float radius;
				float birth;
				float life;
				float hue;
			};
			std::vector<Bubble> bubbles;
			for (int i = 0; i < 14; i++)
			{
				Bubble bubble;
				bubble.x = 0.10f + 0.80f * Scatter(i, 1, 277);
				bubble.y = 0.85f - 0.55f * Scatter(i, 2, 277);
				bubble.driftX = (Scatter(i, 3, 277) - 0.5f) * 0.12f;
				bubble.driftY = -0.18f - 0.20f * Scatter(i, 4, 277);
				bubble.radius = 0.07f + 0.10f * Scatter(i, 5, 277);
				bubble.birth = 0.12f * Scatter(i, 6, 277);
				bubble.life = 0.55f + 0.25f * Scatter(i, 7, 277);
				bubble.hue = Scatter(i, 8, 277);
				bubbles.push_back(bubble);
			}
			const float blend = SmoothStep(0.32f, 0.68f, p);
			const float zoom = 1.0f + 0.05f * force;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				for (const Bubble& bubble : bubbles)
				{
					float age = (p - bubble.birth) / bubble.life;
					if (age <= 0.0f || age >= 1.0f)
						continue;
					float grow = EaseOutBack(Clamp01(age / 0.55f));
					float pop = SmoothStep(0.88f, 1.0f, age);
					float radius = bubble.radius * grow * (1.0f + 0.25f * pop) * (1.0f - pop * pop);
					if (radius <= 0.004f)
						continue;
					float cx = (bubble.x + bubble.driftX * age - 0.5f) * ratio;
					float cy = bubble.y + bubble.driftY * age - 0.5f;
					float dx = x - cx;
					float dy = y - cy;
					float distance = std::sqrt(dx * dx + dy * dy);
					if (distance > radius * 1.15f)
						continue;
					float part = distance / radius;
					float rim = Pulse(part, 0.93f, 0.055f) + Pulse(part, 0.93f, 0.15f) * 0.25f;
					float inside = part < 1.0f ? SmoothStep(1.0f, 0.82f, part) * 0.10f : 0.0f;
					float hue = bubble.hue + part * 0.45f + std::atan2(dy, dx) / (2.0f * pi) * 0.35f + p * 0.4f;
					Shade iridescent = FromHue(hue, 0.55f, 1.0f);
					float specX = dx / radius + 0.38f;
					float specY = dy / radius + 0.42f;
					float specular = std::exp(-(specX * specX + specY * specY) / 0.035f);
					float alpha = (rim * 0.85f + inside + specular * 0.75f) * (1.0f - pop * 0.7f) * (0.55f + 0.45f * force);
					shade = Mix(shade, iridescent, Clamp01(alpha * 0.75f));
					shade = shade + white * (specular * 0.55f + rim * 0.25f);
					if (pop > 0.2f)
					{
						float ring = Pulse(part, 1.0f + pop * 0.5f, 0.08f) * (1.0f - pop);
						shade = shade + iridescent * (ring * 0.45f);
					}
				}
				return shade;
			});
			break;
		}

		case LookTransition::PaintDrip:
		{
			const int lanes = ratio >= 1.0f ? 9 : 5;
			paint([&](float u, float v)
			{
				float lanePos = u * lanes;
				int lane = std::min(lanes - 1, (int)lanePos);
				float local = lanePos - lane;
				float delay = 0.10f * Scatter(lane, 1, 281);
				float t = Clamp01((eased - delay) / 0.90f);
				float side = local * 2.0f - 1.0f;
				float front = -0.22f + 1.50f * t + 0.055f * (1.0f - side * side);
				float paintHeight = 0.13f + 0.05f * Scatter(lane, 2, 281);
				Shade color = FromHue(Scatter(lane, 3, 281) * 0.9f + 0.02f, 0.82f, 1.0f);
				if (v < front - paintHeight)
					return b.Smooth(u, v);
				if (v <= front)
				{
					float band = (v - (front - paintHeight)) / paintHeight;
					float light = 0.78f + 0.22f * std::sin(band * 3.0f * pi + Scatter(lane, 4, 281) * 6.0f);
					Shade paintColor = color * light;
					float gloss = std::exp(-std::pow((local - 0.32f) / 0.10f, 2.0f)) * std::sin(band * pi);
					paintColor = paintColor + white * (gloss * 0.55f);
					float lip = Pulse(v, front, 0.012f);
					paintColor = paintColor * (1.0f - 0.18f * lip) + white * (Pulse(band, 1.0f, 0.12f) * 0.25f);
					return paintColor;
				}
				Shade first = a.Smooth(u, v);
				float shadow = std::exp(-(v - front) * 26.0f);
				return first * (1.0f - 0.35f * shadow);
			});
			break;
		}

		case LookTransition::Tornado:
		{
			const float blend = SmoothStep(0.36f, 0.64f, p);
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float funnelHeight = 1.0f - v * 0.65f;
				float width = 0.10f + 0.34f * funnelHeight;
				float bend = std::exp(-(x * x) / (width * width));
				float angle = force * (0.4f + 3.6f * bend) * (isFirst ? 1.0f : -1.0f) * (0.6f + 0.8f * v);
				float cosine = std::cos(angle);
				float sine = std::sin(angle);
				float sx = (x * cosine - y * sine) * (1.0f + 0.16f * force * bend);
				float sy = (x * sine + y * cosine) * (1.0f - 0.08f * force * bend) + 0.05f * force * bend * std::sin(p * 16.0f + y * 8.0f);
				float sampleU = sx / ratio + 0.5f;
				float sampleV = sy + 0.5f;
				Shade shade = Mix(a.Smooth(sampleU, sampleV), b.Smooth(sampleU, sampleV), blend);
				float r = std::sqrt(x * x + y * y) / halfDiagonal;
				float dust = Cloud(sampleU * 8.0f * ratio + p * 5.0f, sampleV * 5.0f + p * 7.0f);
				float swirl = 0.5f + 0.5f * std::sin(v * 16.0f + angle * 2.0f + p * 20.0f);
				float haze = Clamp01(bend * (0.4f + 0.6f * swirl)) * 0.28f * force;
				shade = Mix(shade, Shade{ 110.0f, 120.0f, 135.0f } * (0.6f + 0.5f * dust), haze);
				return shade * (1.0f - 0.25f * force * (1.0f - bend) * r);
			});
			break;
		}

		case LookTransition::Spotlight:
		{
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float reach = 1.05f * eased;
			const float centerU = 0.5f + 0.10f * std::sin(p * 2.0f * pi);
			const float centerV = 0.5f + 0.05f * std::cos(p * 2.0f * pi);
			const float darken = SmoothStep(0.0f, 0.10f, p);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float dx = (u - centerU) * ratio;
				float dy = v - centerV;
				float distance = std::sqrt(dx * dx + dy * dy) / halfDiagonal;
				float inside = SmoothStep(reach + 0.06f, reach - 0.06f, distance);
				Shade first = a.Zoomed(u, v, 1.0f + 0.06f * force, 0.0f);
				Shade second = b.Zoomed(u, v, 1.0f + 0.04f * rest, 0.0f);
				Shade darkColor{ first.red * 0.20f + 6.0f, first.green * 0.24f + 8.0f, first.blue * 0.34f + 20.0f };
				float vignette = 1.0f - 0.35f * darken * Clamp01(std::sqrt(x * x + y * y) / halfDiagonal);
				darkColor = Mix(first, darkColor, darken) * vignette;
				float warm = 1.0f + 0.14f * force * SmoothStep(reach, reach - 0.22f, distance);
				Shade bright = second * warm;
				Shade shade = Mix(darkColor, bright, inside);
				float ring = Pulse(distance, reach, 0.035f);
				float halo = Pulse(distance, reach, 0.11f);
				shade = shade + Shade{ 255.0f, 228.0f, 170.0f } * ((ring * 0.40f + halo * 0.15f) * force);
				return shade;
			});
			break;
		}

		case LookTransition::DiscoBall:
		{
			const int cols = ratio >= 1.0f ? 10 : 6;
			const int rows = ratio >= 1.0f ? 7 : 10;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				float fx = gx - col - 0.5f;
				float fy = gy - row - 0.5f;
				float centerX = (col + 0.5f) / cols - 0.5f;
				float centerY = (row + 0.5f) / rows - 0.5f;
				float radial = std::sqrt(centerX * centerX * ratio * ratio + centerY * centerY);
				float delay = 0.30f * Clamp01(radial * 1.7f) + 0.14f * Scatter(col, row, 283);
				float t = Clamp01((p - delay) / 0.48f);
				float angle = t * pi;
				float cosine = std::cos(angle);
				float width = std::max(0.04f, std::fabs(cosine));
				float sampleU = (col + 0.5f + fx / width) / cols;
				float sampleV = (row + 0.5f + fy) / rows;
				const Picture& picture = cosine >= 0.0f ? a : b;
				Shade shade = picture.Smooth(sampleU, sampleV);
				float hue = Scatter(col, row, 293) + p * 1.2f + (col + row) * 0.04f;
				Shade mirror = FromHue(hue, 0.65f, 1.0f);
				float tint = 0.42f * force * std::min(1.0f, t * 2.5f);
				shade = Mix(shade, Tint(shade, mirror) * 1.35f, tint);
				float sparkle = Pulse(width, 0.0f, 0.16f) * (0.6f + 0.4f * std::sin(p * 40.0f + Scatter(col, row, 307) * 6.0f));
				float bevel = SmoothStep(0.42f, 0.5f, std::max(std::fabs(fx), std::fabs(fy)));
				shade = shade * (0.55f + 0.45f * width);
				shade = Mix(shade, Shade{ 8.0f, 6.0f, 18.0f }, bevel * 0.7f * (1.0f - width));
				shade = shade + Mix(mirror, white, 0.5f) * (sparkle * 0.75f * (0.4f + 0.6f * force));
				return shade;
			});
			break;
		}

		case LookTransition::FilmLeader:
		{
			const float cut = 0.5f;
			const int moment = (int)(p * 20.0f);
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float start = SmoothStep(0.0f, 0.04f, p);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y);
				float grayNoise = Scatter((int)(u * width), (int)(v * height), 311 + moment) - 0.5f;
				if (p < cut)
				{
					Shade shade = a.Smooth(u, v);
					float gray = GetLight(shade);
					shade = Mix(shade, Shade{ gray * 1.04f + 10.0f, gray * 0.98f + 6.0f, gray * 0.86f + 2.0f }, 0.65f * start);
					float ring = std::max(Pulse(distance, 0.36f * halfDiagonal * 1.55f, 0.012f), Pulse(distance, 0.30f * halfDiagonal * 1.55f, 0.010f));
					float cross = std::max(Pulse(x, 0.0f, 0.006f), Pulse(y, 0.0f, 0.006f));
					float angle = std::atan2(x, -y);
					float sweep = p * 4.0f * pi;
					float behind = sweep - angle;
					behind -= std::floor(behind / (2.0f * pi)) * (2.0f * pi);
					float sector = behind < 0.75f ? 0.28f * start : 0.0f;
					float leader = Clamp01(ring * 0.75f + cross * 0.55f + sector);
					shade = Mix(shade, Shade{ 240.0f, 232.0f, 205.0f }, leader * 0.55f);
					shade = shade + white * (sector * 0.20f);
					shade = shade + Shade{ grayNoise * 90.0f, grayNoise * 90.0f, grayNoise * 80.0f } * start;
					float edge = 1.0f - 0.55f * SmoothStep(0.55f, 1.05f, distance / halfDiagonal) * start;
					shade = shade * edge;
					float preFlash = SmoothStep(0.44f, 0.5f, p);
					return Mix(shade, white, preFlash * preFlash * 0.55f);
				}
				Shade shade = b.Smooth(u, v);
				float flash = 1.0f - SmoothStep(0.5f, 0.66f, p);
				float restPart = Clamp01((p - 0.5f) / 0.5f);
				float ring = std::max(Pulse(distance, 0.36f * halfDiagonal * 1.55f, 0.012f), Pulse(distance, 0.30f * halfDiagonal * 1.55f, 0.010f));
				float cross = std::max(Pulse(x, 0.0f, 0.006f), Pulse(y, 0.0f, 0.006f));
				float fade = (1.0f - restPart) * (1.0f - restPart);
				shade = Mix(shade, Shade{ 240.0f, 232.0f, 205.0f }, (ring * 0.75f + cross * 0.55f) * 0.5f * fade);
				shade = shade + Shade{ grayNoise * 60.0f, grayNoise * 60.0f, grayNoise * 55.0f } * fade;
				return Mix(shade, white, Clamp01(flash * 1.05f));
			});
			break;
		}

		case LookTransition::VignettePulse:
		{
			const float halfDiagonal = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float t = isFirst ? rest : half;
			const float open = std::sqrt(Clamp01(t));
			const float radius = 0.03f + 1.15f * open;
			const float zoom = 1.0f + 0.14f * force;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / halfDiagonal;
				float mask = SmoothStep(radius, radius - 0.14f, distance);
				const Picture& picture = isFirst ? a : b;
				Shade shade = picture.Zoomed(u, v, zoom, 0.0f);
				float delta = distance - radius;
				float ring = Pulse(delta, 0.0f, 0.045f);
				float halo = Pulse(delta, 0.0f, 0.16f);
				Shade color = shade * mask;
				color = color + Shade{ 255.0f, 200.0f, 120.0f } * (ring * 0.45f * open) + Shade{ 120.0f, 70.0f, 200.0f } * (halo * 0.18f * open);
				return color;
			});
			break;
		}

		case LookTransition::RollSpin:
		{
			const float blend = SmoothStep(0.35f, 0.65f, p);
			const float angleA = -0.55f * pi * p * p;
			const float angleB = 0.55f * pi * (1.0f - p) * (1.0f - p);
			const float zoomA = 1.0f + 0.85f * p * p;
			const float zoomB = 1.0f + 0.85f * (1.0f - p) * (1.0f - p);
			const float blur = 0.28f * force;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float cosA = std::cos(angleA);
				float sinA = std::sin(angleA);
				float ax = x * cosA - y * sinA;
				float ay = x * sinA + y * cosA;
				Shade first = a.Zoomed(ax / ratio + 0.5f, ay + 0.5f, zoomA, blur);
				float cosB = std::cos(angleB);
				float sinB = std::sin(angleB);
				float bx = x * cosB - y * sinB;
				float by = x * sinB + y * cosB;
				Shade second = b.Zoomed(bx / ratio + 0.5f, by + 0.5f, zoomB, blur);
				return Mix(first, second, blend);
			});
			break;
		}

		case LookTransition::QuadPush:
		{
			const float push = 0.56f * p;
			const float angle = 0.10f * eased;
			const float zoom = 1.0f + 0.06f * force;
			const float quarter = 0.25f;
			paint([&](float u, float v)
			{
				Shade behind = b.Zoomed(u, v, zoom, 0.0f);
				for (int i = 0; i < 4; i++)
				{
					int cornerX = i & 1;
					int cornerY = (i >> 1) & 1;
					float dirX = cornerX == 0 ? -1.0f : 1.0f;
					float dirY = cornerY == 0 ? -1.0f : 1.0f;
					float baseU = cornerX == 0 ? 0.25f : 0.75f;
					float baseV = cornerY == 0 ? 0.25f : 0.75f;
					float centerU = baseU + dirX * push;
					float centerV = baseV + dirY * push;
					float dx = (u - centerU) * ratio;
					float dy = v - centerV;
					float turn = dirX * dirY * angle;
					float cosine = std::cos(turn);
					float sine = std::sin(turn);
					float localX = (dx * cosine + dy * sine) / ratio;
					float localY = -dx * sine + dy * cosine;
					if (std::fabs(localX) > quarter || std::fabs(localY) > quarter)
						continue;
					Shade shade = a.Smooth(baseU + localX, baseV + localY);
					float edge = std::min(quarter - std::fabs(localX), quarter - std::fabs(localY));
					float rim = SmoothStep(0.012f, 0.004f, edge);
					shade = shade * (1.0f - 0.25f * SmoothStep(0.03f, 0.0f, edge)) + Shade{ 255.0f, 225.0f, 170.0f } * (rim * 0.35f);
					return shade;
				}
				float shadow = 0.0f;
				for (int i = 0; i < 4; i++)
				{
					int cornerX = i & 1;
					int cornerY = (i >> 1) & 1;
					float dirX = cornerX == 0 ? -1.0f : 1.0f;
					float dirY = cornerY == 0 ? -1.0f : 1.0f;
					float centerU = (cornerX == 0 ? 0.25f : 0.75f) + dirX * push;
					float centerV = (cornerY == 0 ? 0.25f : 0.75f) + dirY * push;
					float dx = std::max(0.0f, std::fabs(u - centerU) - quarter);
					float dy = std::max(0.0f, std::fabs(v - centerV) - quarter);
					float distance = std::sqrt(dx * dx + dy * dy);
					shadow = std::max(shadow, std::exp(-distance * 30.0f));
				}
				return behind * (1.0f - 0.45f * shadow * (1.0f - eased * 0.6f));
			});
			break;
		}

		case LookTransition::SmearCut:
		{
			const float blend = SmoothStep(0.35f, 0.65f, p);
			const float offsetA = -0.52f * eased;
			const float offsetB = 0.52f * (1.0f - eased);
			const float stretch = 1.0f + 0.75f * force;
			const float smear = 0.035f * force + 0.015f * std::sin(p * pi);
			paint([&](float u, float v)
			{
				Shade first;
				Shade second;
				for (int i = 0; i < 4; i++)
				{
					float shift = (i / 3.0f - 0.5f) * smear;
					float uA = 0.5f + (u - 0.5f - offsetA + shift) / stretch;
					float uB = 0.5f + (u - 0.5f - offsetB + shift) / stretch;
					first = first + a.Smooth(uA, v);
					second = second + b.Smooth(uB, v);
				}
				first = first * 0.25f;
				second = second * 0.25f;
				Shade shade = Mix(first, second, blend);
				float streak = std::fabs(u - 0.5f - (isFirst ? offsetA : offsetB)) * 2.0f;
				return shade * (1.0f + 0.08f * force * (1.0f - streak));
			});
			break;
		}

		/* ---------- Extras ---------- */

		case LookTransition::RibbonWipe:
		{
			const float edge = -0.35f + 1.7f * eased;
			paint([&](float u, float v)
			{
				float coord = u + 0.18f * (v - 0.5f);
				float part = SmoothStep(edge + 0.055f, edge - 0.055f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = coord - edge;
				float glow = Pulse(delta, 0.0f, 0.07f);
				float line = Pulse(delta, -0.045f, 0.018f);
				float fold = Pulse(delta, 0.05f, 0.02f);
				shade = shade * (1.0f + 0.06f * force * glow);
				shade = shade + Shade{ 255.0f, 214.0f, 160.0f } * (line * 0.35f * force) + Shade{ 40.0f, 24.0f, 10.0f } * (fold * 0.18f * force);
				return shade;
			});
			break;
		}

		case LookTransition::CrossOpen:
		{
			const float bar = 0.03f + 0.55f * eased;
			const float reach = 0.05f + (0.55f + 0.55f * ratio) * eased;
			const float soft = 1.5f / height;
			const float zoom = 1.0f + 0.04f * force;
			paint([&](float u, float v)
			{
				float x = std::fabs(u - 0.5f) * ratio;
				float y = std::fabs(v - 0.5f);
				float inVertical = SmoothStep(bar + soft, bar - soft, x) * SmoothStep(reach + soft, reach - soft, y);
				float inLevel = SmoothStep(bar + soft, bar - soft, y) * SmoothStep(reach + soft, reach - soft, x);
				float part = std::max(inVertical, inLevel);
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), part);
				float rim = std::max(Pulse(x - bar, 0.0f, 0.02f) * SmoothStep(reach, reach - 0.1f, y), Pulse(y - bar, 0.0f, 0.02f) * SmoothStep(reach, reach - 0.1f, x));
				return shade + Shade{ 255.0f, 220.0f, 180.0f } * (rim * 0.25f * force);
			});
			break;
		}

		case LookTransition::XWipe:
		{
			const float arm = 0.03f + (0.42f + 0.58f * ratio) * eased;
			const float reach = 0.05f + (0.55f + 0.5f * ratio) * eased;
			const float soft = 1.5f / height;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float c1 = std::fabs(x + y);
				float c2 = std::fabs(x - y);
				float r = std::sqrt(x * x + y * y);
				float band = std::max(SmoothStep(arm + soft, arm - soft, c1), SmoothStep(arm + soft, arm - soft, c2));
				float part = band * SmoothStep(reach + soft, reach - soft, r);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float edge = std::max(Pulse(c1 - arm, 0.0f, 0.025f), Pulse(c2 - arm, 0.0f, 0.025f)) * SmoothStep(reach, reach - 0.12f, r);
				return shade + Mix(Shade{ 255.0f, 120.0f, 200.0f }, Shade{ 120.0f, 220.0f, 255.0f }, v) * (edge * 0.22f * force);
			});
			break;
		}

		case LookTransition::ChevronWipe:
		{
			const float edge = -0.35f + 1.7f * eased;
			paint([&](float u, float v)
			{
				float coord = u + 0.42f * std::fabs(v - 0.5f);
				float part = SmoothStep(edge + 0.02f, edge - 0.02f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = coord - edge;
				shade = shade + Shade{ 255.0f, 225.0f, 190.0f } * ((Pulse(delta, -0.09f, 0.025f) * 0.25f + Pulse(delta, 0.0f, 0.015f) * 0.3f) * force);
				return shade;
			});
			break;
		}

		case LookTransition::ZigzagWipe:
		{
			const float edge = -0.3f + 1.6f * eased;
			paint([&](float u, float v)
			{
				float zigzag = std::fabs(std::fmod(v * 7.0f, 2.0f) - 1.0f);
				float coord = u + 0.14f * zigzag;
				float part = SmoothStep(edge + 0.025f, edge - 0.025f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				return shade + Shade{ 255.0f, 215.0f, 170.0f } * (Pulse(coord - edge, 0.0f, 0.022f) * 0.35f * force);
			});
			break;
		}

		case LookTransition::WaveWipe:
		{
			const float edge = -0.35f + 1.7f * eased;
			paint([&](float u, float v)
			{
				float coord = u + 0.07f * std::sin(v * 12.0f + p * 4.0f);
				float part = SmoothStep(edge + 0.02f, edge - 0.02f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				return shade + Shade{ 200.0f, 235.0f, 255.0f } * (Pulse(coord - edge, 0.0f, 0.04f) * 0.3f * force);
			});
			break;
		}

		case LookTransition::StepWipe:
		{
			const int cols = 8;
			const int rows = 6;
			const float edge = -0.1f + 1.2f * eased;
			paint([&](float u, float v)
			{
				int col = std::min(cols - 1, (int)(u * cols));
				int row = std::min(rows - 1, (int)(v * rows));
				float order = ((float)col / (cols - 1) + (float)row / (rows - 1)) * 0.5f;
				float part = SmoothStep(edge + 0.04f, edge - 0.04f, order);
				float fx = u * cols - col;
				float fy = v * rows - row;
				float seam = std::max(Pulse(fx, 0.0f, 0.03f) + Pulse(fx, 1.0f, 0.03f), Pulse(fy, 0.0f, 0.03f) + Pulse(fy, 1.0f, 0.03f));
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				shade = shade * (1.0f - 0.12f * force * seam) + Shade{ 255.0f, 220.0f, 180.0f } * (Pulse(order - edge, 0.0f, 0.035f) * 0.22f * force);
				return shade;
			});
			break;
		}

		case LookTransition::CornerWipe:
		{
			const float radius = -0.12f + 1.62f * eased;
			paint([&](float u, float v)
			{
				float distance = std::sqrt(u * u + v * v);
				float part = SmoothStep(radius + 0.015f, radius - 0.015f, distance);
				float delta = distance - radius;
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				shade = shade * (1.0f - 0.18f * force * Pulse(delta, 0.06f, 0.05f));
				return shade + Shade{ 255.0f, 225.0f, 180.0f } * (Pulse(delta, 0.0f, 0.03f) * 0.3f * force);
			});
			break;
		}

		case LookTransition::FanOpen:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float pixel = 1.5f / height;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = 0.5f - v;
				float angle = std::atan2(y, x) + pi;
				float sector = angle / (2.0f * pi) * 8.0f;
				int blade = std::min(7, (int)sector);
				float local = Clamp01((eased - blade * 0.045f) / 0.68f);
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float scale = local * 1.15f - pixel;
				float part = SmoothStep(scale + pixel, scale - pixel, r);
				float seam = Pulse(sector - blade, 0.0f, 0.04f) + Pulse(sector - blade, 1.0f, 0.04f);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				shade = shade * (1.0f - 0.18f * force * seam * part) + Shade{ 255.0f, 230.0f, 190.0f } * (Pulse(r - local * 1.15f, 0.0f, 0.04f) * 0.22f * force);
				return shade;
			});
			break;
		}

		case LookTransition::Accordion:
		{
			const int strips = 8;
			paint([&](float u, float v)
			{
				float position = u * strips;
				int strip = std::min(strips - 1, (int)position);
				float lx = position - strip;
				float phase = Clamp01(eased * 1.5f - 0.25f - (strip / 7.0f) * 0.07f);
				float width = std::max(0.025f, std::fabs(std::cos(phase * pi)));
				float sx = (lx - 0.5f) / width + 0.5f;
				bool isFront = phase < 0.5f;
				bool isInside = sx >= 0.0f && sx <= 1.0f;
				Shade shade;
				if (isInside)
					shade = (isFront ? a : b).Smooth((strip + sx) / strips, v);
				else
					shade = (isFront ? b : a).Smooth((strip + lx) / strips, v);
				shade = shade * (0.78f + 0.22f * width);
				return shade + Shade{ 255.0f, 220.0f, 180.0f } * (Pulse(width, 0.0f, 0.12f) * 0.18f * force);
			});
			break;
		}

		case LookTransition::OrigamiFold:
		{
			const float threshold = -0.05f + 1.15f * eased;
			paint([&](float u, float v)
			{
				float qx = std::min(u, 1.0f - u);
				float qy = std::min(v, 1.0f - v);
				float distance = qx + qy;
				float part = SmoothStep(threshold + 0.012f, threshold - 0.012f, distance);
				float delta = distance - threshold;
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				shade = shade * (1.0f - 0.12f * force * Pulse(delta, 0.05f, 0.04f));
				return shade + Shade{ 255.0f, 230.0f, 190.0f } * (Pulse(delta, 0.0f, 0.025f) * 0.32f * force);
			});
			break;
		}

		case LookTransition::EnvelopeOpen:
		{
			const float threshold = -0.05f + 1.1f * eased;
			paint([&](float u, float v)
			{
				float distance = std::fabs(u - 0.5f) + std::fabs(v - 0.5f);
				float part = SmoothStep(threshold + 0.015f, threshold - 0.015f, distance);
				float delta = distance - threshold;
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				shade = shade * (1.0f - 0.18f * force * Pulse(delta, 0.07f, 0.05f));
				return shade + Shade{ 255.0f, 225.0f, 185.0f } * (Pulse(delta, 0.0f, 0.02f) * 0.3f * force);
			});
			break;
		}

		case LookTransition::PanelSlide:
		{
			const int cols = 4;
			const int rows = 3;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				float lx = gx - col;
				float ly = gy - row;
				float t = Clamp01(eased * 1.35f - row * 0.055f - col * 0.025f);
				bool isSideways = ((col + row) & 1) == 0;
				float shift = 1.08f * t;
				float sx = lx;
				float sy = ly;
				if (isSideways)
					sx += ((col + row) & 2) ? -shift : shift;
				else
					sy += ((col + row) & 2) ? shift : -shift;
				bool isInside = sx >= 0.0f && sx <= 1.0f && sy >= 0.0f && sy <= 1.0f;
				Shade shade = isInside ? a.Smooth((col + sx) / cols, (row + sy) / rows) : b.Smooth(u, v);
				float edge = isSideways ? Pulse(lx, 0.0f, 0.02f) + Pulse(lx, 1.0f, 0.02f) : Pulse(ly, 0.0f, 0.02f) + Pulse(ly, 1.0f, 0.02f);
				shade = shade * (1.0f - 0.12f * force * edge) + Shade{ 255.0f, 220.0f, 180.0f } * (edge * 0.12f * force);
				return shade;
			});
			break;
		}

		case LookTransition::ScrollUnroll:
		{
			const float halfWidth = -0.01f + 0.57f * eased;
			paint([&](float u, float v)
			{
				float distance = std::fabs(u - 0.5f);
				float part = SmoothStep(halfWidth + 0.006f, halfWidth - 0.006f, distance);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = distance - halfWidth;
				float roller = Pulse(delta, 0.0f, 0.022f);
				float shadow = Pulse(delta, 0.04f, 0.04f);
				shade = shade * (1.0f - 0.22f * force * shadow) + Shade{ 245.0f, 225.0f, 190.0f } * (roller * 0.55f * force) + white * (Pulse(delta, 0.0f, 0.007f) * 0.45f * force);
				return shade;
			});
			break;
		}

		case LookTransition::MapFold:
		{
			paint([&](float u, float v)
			{
				float ax = std::fabs(u - 0.5f) * 2.0f;
				float ay = std::fabs(v - 0.5f) * 2.0f;
				int quadrant = (u >= 0.5f ? 1 : 0) + (v >= 0.5f ? 2 : 0);
				float t = Clamp01(eased * 1.28f - 0.05f - quadrant * 0.025f);
				float distance = std::max(ax, ay);
				float part = SmoothStep(t + 0.012f, t - 0.012f, distance) * SmoothStep(0.0f, 0.015f, t);
				float delta = distance - t;
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				shade = shade * (1.0f - 0.10f * force * Pulse(std::fabs(ax - ay), 0.0f, 0.02f) * part);
				return shade + Shade{ 255.0f, 225.0f, 180.0f } * (Pulse(delta, 0.0f, 0.03f) * 0.25f * force);
			});
			break;
		}

		case LookTransition::JigsawSwap:
		{
			const int cols = 6;
			const int rows = 4;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				float lx = gx - col - 0.5f;
				float ly = gy - row - 0.5f;
				float seed = Scatter(col, row, 401);
				float t = Clamp01((eased - seed * 0.28f) / 0.72f);
				float angle = std::atan2(ly, lx);
				float radius = std::sqrt(lx * lx + ly * ly);
				float blob = t * (0.86f + 0.10f * std::sin(angle * 4.0f + seed * 6.28f));
				float part = SmoothStep(blob + 0.02f, blob - 0.02f, radius) * SmoothStep(0.0f, 0.02f, t);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float rim = Pulse(radius - blob, 0.0f, 0.03f);
				shade = shade + Mix(Shade{ 255.0f, 220.0f, 170.0f }, Shade{ 180.0f, 230.0f, 255.0f }, seed) * (rim * 0.3f * force);
				return shade;
			});
			break;
		}

		case LookTransition::BrickWall:
		{
			const int cols = 4;
			const int rows = 7;
			const float edge = -0.1f + 1.2f * eased;
			paint([&](float u, float v)
			{
				float gy = v * rows;
				int row = std::min(rows - 1, (int)gy);
				float ly = gy - row;
				float shifted = u * cols + ((row & 1) ? 0.5f : 0.0f);
				int col = ((int)std::floor(shifted)) % cols;
				if (col < 0)
					col += cols;
				float lx = shifted - std::floor(shifted);
				float seed = Scatter(col, row, 409);
				float order = (float)row / (rows - 1) * 0.72f + seed * 0.22f + (float)col / (cols - 1) * 0.06f;
				float part = SmoothStep(edge + 0.03f, edge - 0.03f, order);
				float seamX = Pulse(lx, 0.0f, 0.035f) + Pulse(lx, 1.0f, 0.035f);
				float seamY = Pulse(ly, 0.0f, 0.05f) + Pulse(ly, 1.0f, 0.05f);
				float mortar = std::max(seamX, seamY);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				shade = shade * (1.0f - 0.20f * force * mortar) + Shade{ 210.0f, 190.0f, 160.0f } * (mortar * 0.06f * force);
				return shade + Shade{ 255.0f, 220.0f, 170.0f } * (Pulse(order - edge, 0.0f, 0.03f) * 0.18f * force);
			});
			break;
		}

		case LookTransition::MosaicBuild:
		{
			const int cols = 8;
			const int rows = 6;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				float lx = gx - col - 0.5f;
				float ly = gy - row - 0.5f;
				float wave = ((float)col / (cols - 1) + (float)row / (rows - 1)) * 0.5f;
				float t = Clamp01(eased * 1.5f - wave * 0.5f);
				float scale = t < 0.5f ? 1.0f - 2.0f * t : 2.0f * t - 1.0f;
				float size = 0.5f * scale;
				float edge = std::max(std::fabs(lx), std::fabs(ly));
				bool isInside = edge <= size;
				bool showB = t >= 0.5f ? isInside : !isInside;
				Shade shade = showB ? b.Smooth(u, v) : a.Smooth(u, v);
				float rim = scale > 0.03f ? Pulse(edge, size, 0.025f) : 0.0f;
				shade = shade * (1.0f - 0.10f * force * Pulse(edge, size + 0.04f, 0.03f));
				return shade + Shade{ 255.0f, 225.0f, 185.0f } * (rim * 0.22f * force);
			});
			break;
		}

		case LookTransition::VoronoiShift:
		{
			const int cols = 7;
			const int rows = 5;
			paint([&](float u, float v)
			{
				float px = u * cols;
				float py = v * rows;
				int baseX = (int)std::floor(px);
				int baseY = (int)std::floor(py);
				float best = 100.0f;
				int bestX = 0;
				int bestY = 0;
				for (int dy = -1; dy <= 1; dy++)
				{
					for (int dx = -1; dx <= 1; dx++)
					{
						int cx = baseX + dx;
						int cy = baseY + dy;
						float sx = cx + 0.15f + 0.7f * Scatter(cx, cy, 421);
						float sy = cy + 0.15f + 0.7f * Scatter(cx, cy, 423);
						float ddx = px - sx;
						float ddy = py - sy;
						float distance = std::sqrt(ddx * ddx + ddy * ddy);
						if (distance < best)
						{
							best = distance;
							bestX = cx;
							bestY = cy;
						}
					}
				}
				float seed = Scatter(bestX, bestY, 425);
				float t = Clamp01((eased - seed * 0.35f) / 0.65f);
				float radius = t * 1.5f;
				float part = SmoothStep(radius + 0.05f, radius - 0.05f, best) * SmoothStep(0.0f, 0.015f, t);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				return shade + Mix(Shade{ 255.0f, 220.0f, 170.0f }, Shade{ 170.0f, 230.0f, 255.0f }, seed) * (Pulse(best - radius, 0.0f, 0.05f) * 0.22f * force);
			});
			break;
		}

		case LookTransition::RingWipe:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float radius = -0.12f + 1.55f * eased;
			const float outer = radius + 0.2f;
			const float presence = SmoothStep(0.04f, 0.16f, eased);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float disc = SmoothStep(radius + 0.012f, radius - 0.012f, r);
				float lead = SmoothStep(outer + 0.012f, outer - 0.012f, r) * (1.0f - SmoothStep(outer - 0.04f, outer - 0.06f, r));
				float part = std::max(disc, lead * presence);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				shade = shade + Shade{ 255.0f, 225.0f, 180.0f } * ((Pulse(r - radius, 0.0f, 0.025f) * 0.35f + Pulse(r - outer, 0.0f, 0.03f) * 0.25f * presence) * force);
				return shade;
			});
			break;
		}

		case LookTransition::ZoomWhip:
		{
			const float blend = SmoothStep(0.38f, 0.62f, p);
			const float offsetA = -0.55f * eased;
			const float offsetB = 0.55f * (1.0f - eased);
			const float zoom = 1.0f + 0.22f * force;
			const float spread = 0.055f * force;
			paint([&](float u, float v)
			{
				Shade first;
				Shade second;
				for (int i = 0; i < 5; i++)
				{
					float step = (i - 2) * 0.25f * spread;
					first = first + a.Zoomed(u - offsetA + step, v, zoom, 0.0f);
					second = second + b.Zoomed(u - offsetB + step, v, zoom, 0.0f);
				}
				return Mix(first * 0.2f, second * 0.2f, blend);
			});
			break;
		}

		case LookTransition::SpinWhip:
		{
			const float blend = SmoothStep(0.38f, 0.62f, p);
			const float angleA = 0.5f * eased;
			const float angleB = -0.5f * (1.0f - eased);
			const float zoom = 1.0f + 0.18f * force;
			const float spread = 0.05f * force;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				Shade first;
				Shade second;
				for (int i = 0; i < 5; i++)
				{
					float turn = (i - 2) * 0.25f * spread;
					float cosineA = std::cos(angleA + turn);
					float sineA = std::sin(angleA + turn);
					first = first + a.Zoomed((x * cosineA - y * sineA) / ratio + 0.5f, x * sineA + y * cosineA + 0.5f, zoom, 0.0f);
					float cosineB = std::cos(angleB - turn);
					float sineB = std::sin(angleB - turn);
					second = second + b.Zoomed((x * cosineB - y * sineB) / ratio + 0.5f, x * sineB + y * cosineB + 0.5f, zoom, 0.0f);
				}
				return Mix(first * 0.2f, second * 0.2f, blend);
			});
			break;
		}

		case LookTransition::FocusPull:
		{
			const float blend = SmoothStep(0.35f, 0.65f, p);
			const float blurA = 0.055f * SmoothStep(0.0f, 0.6f, p);
			const float blurB = 0.055f * SmoothStep(0.0f, 0.6f, 1.0f - p);
			const float zoomA = 1.0f + 0.06f * eased;
			const float zoomB = 1.0f + 0.06f * (1.0f - eased);
			paint([&](float u, float v)
			{
				Shade first = a.Zoomed(u, v, zoomA, 0.0f);
				Shade second = b.Zoomed(u, v, zoomB, 0.0f);
				for (int i = 0; i < 4; i++)
				{
					float angle = i * pi * 0.5f + p * 1.5f;
					float dx = std::cos(angle) * blurA;
					float dy = std::sin(angle) * blurA;
					first = first + a.Zoomed(u + dx, v + dy, zoomA, 0.0f);
					float ex = std::cos(angle) * blurB;
					float ey = std::sin(angle) * blurB;
					second = second + b.Zoomed(u + ex, v + ey, zoomB, 0.0f);
				}
				return Mix(first * 0.2f, second * 0.2f, blend);
			});
			break;
		}

		case LookTransition::DepthPush:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float zoomA = 1.0f + 0.42f * eased;
			const float zoomB = 1.22f - 0.22f * eased;
			const float shiftA = 0.07f * eased;
			const float shiftB = -0.07f * (1.0f - eased);
			paint([&](float u, float v)
			{
				Shade first = a.Zoomed(u, v - shiftA, zoomA, 0.0f);
				Shade second = b.Zoomed(u, v - shiftB, zoomB, 0.0f);
				return Mix(first, second, blend);
			});
			break;
		}

		case LookTransition::PerspectiveTilt:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float tiltA = 0.55f * eased;
			const float tiltB = -0.55f * (1.0f - eased);
			paint([&](float u, float v)
			{
				auto tilted = [&](const Picture& picture, float amount)
				{
					float factor = std::max(0.35f, 1.0f + amount * (v - 0.5f) * 2.0f);
					float sx = (u - 0.5f) / factor + 0.5f;
					float sy = (v - 0.5f) / (1.0f + 0.12f * force) + 0.5f;
					return picture.Smooth(sx, sy);
				};
				Shade shade = Mix(tilted(a, tiltA), tilted(b, tiltB), blend);
				return shade * (1.0f - 0.10f * force * std::fabs(v - 0.5f) * 2.0f);
			});
			break;
		}

		case LookTransition::ThreeDSwing:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float angleA = 0.55f * eased;
			const float angleB = -0.55f * (1.0f - eased);
			paint([&](float u, float v)
			{
				Shade first = a.TiltedSide(u, v, angleA, ratio);
				Shade second = b.TiltedSide(u, v, angleB, ratio);
				Shade shade = Mix(first, second, blend);
				shade = shade * (1.0f - 0.16f * force * std::fabs(u - 0.5f) * 2.0f);
				return shade + white * (Pulse(std::fabs(u - 0.5f), 0.5f, 0.035f) * 0.10f * force);
			});
			break;
		}

		case LookTransition::ThreeDTurn:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float angleA = 0.6f * eased;
			const float angleB = -0.6f * (1.0f - eased);
			paint([&](float u, float v)
			{
				Shade first = a.TiltedUp(u, v, angleA);
				Shade second = b.TiltedUp(u, v, angleB);
				Shade shade = Mix(first, second, blend);
				shade = shade * (1.0f - 0.15f * force * std::fabs(v - 0.5f) * 2.0f);
				return shade + white * (Pulse(std::fabs(v - 0.5f), 0.5f, 0.035f) * 0.10f * force);
			});
			break;
		}

		case LookTransition::PageFlutter:
		{
			const int strips = 12;
			paint([&](float u, float v)
			{
				float position = u * strips;
				int strip = std::min(strips - 1, (int)position);
				float lx = position - strip;
				float t = Clamp01(eased * 1.4f - strip * 0.035f);
				float width = std::max(0.025f, std::fabs(std::cos(t * pi)));
				float wave = 0.05f * std::sin(t * pi) * std::sin(v * pi + strip * 0.7f);
				float sx = (lx - 0.5f) / width + 0.5f;
				bool isFront = t < 0.5f;
				bool isInside = sx >= 0.0f && sx <= 1.0f;
				Shade shade = isInside ? (isFront ? a : b).Smooth((strip + sx) / strips, v + wave) : (isFront ? b : a).Smooth((strip + lx) / strips, v + wave);
				shade = shade * (0.82f + 0.18f * width);
				return shade + Shade{ 255.0f, 225.0f, 185.0f } * (Pulse(width, 0.0f, 0.1f) * 0.18f * force);
			});
			break;
		}

		case LookTransition::RollUp:
		{
			paint([&](float u, float v)
			{
				float position = v + eased;
				float source = position - std::floor(position);
				bool useB = position >= 1.0f;
				Shade shade = useB ? b.Smooth(u, source) : a.Smooth(u, source);
				float fold = std::sin(source * pi);
				shade = shade * (1.0f - 0.28f * force * (1.0f - fold));
				return shade + Shade{ 255.0f, 220.0f, 180.0f } * (Pulse(fold, 0.0f, 0.08f) * 0.12f * force);
			});
			break;
		}

		case LookTransition::CylinderSpin:
		{
			paint([&](float u, float v)
			{
				float position = u + eased;
				float source = position - std::floor(position);
				bool useB = position >= 1.0f;
				Shade shade = useB ? b.Smooth(source, v) : a.Smooth(source, v);
				float fold = std::sin(source * pi);
				shade = shade * (1.0f - 0.32f * force * (1.0f - fold));
				return shade + Shade{ 255.0f, 225.0f, 190.0f } * (Pulse(fold, 0.0f, 0.1f) * 0.12f * force);
			});
			break;
		}

		case LookTransition::Vortex:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float twist = 1.3f * force;
			const float zoomA = 1.0f + 0.35f * eased;
			const float zoomB = 1.0f + 0.35f * (1.0f - eased);
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float angle = std::atan2(y, x);
				float power = twist * (1.0f - 0.55f * r);
				Shade first;
				Shade second;
				for (int i = 0; i < 3; i++)
				{
					float step = (i - 1) * 0.05f * force;
					float cosineA = std::cos(angle + power + step);
					float sineA = std::sin(angle + power + step);
					first = first + a.Zoomed(0.5f + (x * cosineA - y * sineA) / ratio, 0.5f + x * sineA + y * cosineA, zoomA, 0.0f);
					float cosineB = std::cos(angle - power - step);
					float sineB = std::sin(angle - power - step);
					second = second + b.Zoomed(0.5f + (x * cosineB - y * sineB) / ratio, 0.5f + x * sineB + y * cosineB, zoomB, 0.0f);
				}
				return Mix(first * (1.0f / 3.0f), second * (1.0f / 3.0f), blend);
			});
			break;
		}

		case LookTransition::Whirlpool:
		{
			const float edge = eased * 1.1f - 0.05f;
			const float swirl = 0.6f * force;
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float angle = std::atan2(y, x);
				float spiral = (angle / (2.0f * pi) + 0.5f) * 3.0f + r * 2.2f;
				float value = spiral - std::floor(spiral);
				float part = 1.0f - SmoothStep(edge - 0.04f, edge + 0.04f, value);
				float power = swirl * (1.0f - r);
				auto turned = [&](const Picture& picture, float amount)
				{
					float cosine = std::cos(amount);
					float sine = std::sin(amount);
					return picture.Smooth((x * cosine - y * sine) / ratio + 0.5f, x * sine + y * cosine + 0.5f);
				};
				Shade shade = Mix(turned(a, power), turned(b, -power), part);
				return shade + Shade{ 255.0f, 220.0f, 180.0f } * (Pulse(value - edge, 0.0f, 0.04f) * 0.25f * force);
			});
			break;
		}

		case LookTransition::RippleZoom:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float zoomA = 1.0f + 0.28f * eased;
			const float zoomB = 1.0f + 0.28f * (1.0f - eased);
			const float amplitude = 0.055f * force;
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y);
				float rn = r / maxRadius;
				float wave = std::sin(rn * 34.0f - p * 16.0f) * amplitude;
				float dirX = r > 0.00001f ? x / r : 0.0f;
				float dirY = r > 0.00001f ? y / r : 0.0f;
				float du = dirX * wave / ratio;
				float dv = dirY * wave;
				Shade shade = Mix(a.Zoomed(u + du, v + dv, zoomA, 0.0f), b.Zoomed(u - du, v - dv, zoomB, 0.0f), blend);
				return shade + Shade{ 200.0f, 230.0f, 255.0f } * (Pulse(std::sin(rn * 34.0f - p * 16.0f), 1.0f, 0.15f) * 0.10f * force);
			});
			break;
		}

		case LookTransition::LiquidMelt:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			paint([&](float u, float v)
			{
				float wobble = 0.035f * force * (std::sin(u * 18.0f + p * 6.0f) + 0.5f * std::sin(u * 37.0f - p * 9.0f));
				float side = 0.012f * force * std::sin(v * 14.0f + p * 5.0f);
				Shade first = a.Smooth(u + side, v - 0.35f * eased + wobble);
				Shade second = b.Smooth(u - side * 0.5f, v + 0.14f * (1.0f - eased) + wobble * 0.6f);
				Shade shade = Mix(first, second, blend);
				return shade * (1.0f + 0.05f * force * std::sin(u * 25.0f + v * 8.0f));
			});
			break;
		}

		case LookTransition::HeatHaze:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			paint([&](float u, float v)
			{
				float wave = 0.028f * force * (std::sin(u * 24.0f + p * 10.0f) + 0.5f * std::sin(u * 47.0f - v * 8.0f + p * 13.0f));
				Shade shade = Mix(a.Smooth(u, v + wave), b.Smooth(u, v - wave * 0.8f), blend);
				return shade + Shade{ 255.0f, 170.0f, 90.0f } * (0.10f * force * Pulse(v, 0.5f, 0.35f));
			});
			break;
		}

		case LookTransition::GlitchBars:
		{
			const int bars = 12;
			const float threshold = eased * 1.2f - 0.1f;
			const int moment = (int)(p * 12.0f);
			paint([&](float u, float v)
			{
				int bar = std::min(bars - 1, (int)(v * bars));
				bool useB = Scatter(bar, 0, 431) < threshold;
				float shift = (Scatter(bar, moment, 433) - 0.5f) * 0.25f * force;
				float split = 0.022f * force;
				const Picture& picture = useB ? b : a;
				float moved = u + shift;
				Shade red = picture.Smooth(moved + split, v);
				Shade green = picture.Smooth(moved, v);
				Shade blue = picture.Smooth(moved - split, v);
				Shade shade = { red.red, green.green, blue.blue };
				float flicker = 1.0f + 0.12f * force * (Scatter(bar, moment, 435) - 0.5f);
				return shade * flicker;
			});
			break;
		}

		case LookTransition::PixelSwarm:
		{
			const int cols = 18;
			const int rows = 12;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				float lx = gx - col - 0.5f;
				float ly = gy - row - 0.5f;
				float seed = Scatter(col, row, 441);
				float direction = Scatter(col, row, 443);
				float t = Clamp01((eased - seed * 0.35f) / 0.65f);
				float scale = 1.0f - t;
				float dx = std::cos(direction * 2.0f * pi) * t * 0.9f;
				float dy = std::sin(direction * 2.0f * pi) * t * 0.9f;
				float angle = t * (direction - 0.5f) * 3.0f;
				float ox = lx - dx;
				float oy = ly - dy;
				float cosine = std::cos(-angle);
				float sine = std::sin(-angle);
				float rx = ox * cosine - oy * sine;
				float ry = ox * sine + oy * cosine;
				float size = 0.5f * scale;
				bool isInside = std::fabs(rx) <= size && std::fabs(ry) <= size;
				Shade shade = b.Smooth(u, v);
				if (isInside)
					shade = a.Smooth((col + 0.5f + rx / std::max(0.05f, scale)) / cols, (row + 0.5f + ry / std::max(0.05f, scale)) / rows);
				return shade;
			});
			break;
		}

		case LookTransition::PixelRain:
		{
			const int cols = 24;
			const int rows = 18;
			paint([&](float u, float v)
			{
				int col = std::min(cols - 1, (int)(u * cols));
				float speed = 0.82f + 0.3f * Scatter(col, 0, 451);
				float front = -0.18f + 1.5f * Clamp01(eased * speed);
				int row = std::min(rows - 1, (int)(v * rows));
				float blockV = (row + 0.5f) / rows;
				float wobble = (Scatter(col, row, 453) - 0.5f) * 0.09f;
				bool isB = blockV < front + wobble;
				Shade shade = isB ? b.Smooth(u, v) : a.Smooth(u, v);
				shade = shade + Shade{ 120.0f, 220.0f, 255.0f } * (Pulse(blockV - front, 0.0f, 0.08f) * 0.28f * force);
				float fx = u * cols - col;
				float fy = v * rows - row;
				float seam = std::max(Pulse(fx, 0.0f, 0.03f) + Pulse(fx, 1.0f, 0.03f), Pulse(fy, 0.0f, 0.04f) + Pulse(fy, 1.0f, 0.04f));
				return shade * (1.0f - 0.10f * force * seam);
			});
			break;
		}

		case LookTransition::DitherDissolve:
		{
			static const int bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
			paint([&](float u, float v)
			{
				int px = (int)(u * width) / 2;
				int py = (int)(v * height) / 2;
				int index = (px & 3) + ((py & 3) << 2);
				float threshold = (bayer[index] + 0.5f) / 16.0f;
				return threshold < p ? b.Smooth(u, v) : a.Smooth(u, v);
			});
			break;
		}

		case LookTransition::NoiseGate:
		{
			const int moment = (int)(p * 40.0f);
			paint([&](float u, float v)
			{
				int px = (int)(u * width);
				int py = (int)(v * height);
				float noise = Scatter(px, py, 461);
				float noise2 = Scatter(px / 2, py / 2, moment + 7);
				Shade shade = noise < p ? b.Smooth(u, v) : a.Smooth(u, v);
				Shade staticColor = Mix(Shade{ 200.0f, 220.0f, 235.0f }, white, noise2);
				shade = Mix(shade, staticColor, force * (0.10f + 0.10f * noise2));
				return shade * (1.0f - 0.10f * force * (0.5f + 0.5f * std::sin(v * 180.0f * pi + p * 60.0f)));
			});
			break;
		}

		case LookTransition::StaticBurst:
		{
			const float blend = SmoothStep(0.44f, 0.56f, p);
			const int moment = (int)(p * 40.0f);
			paint([&](float u, float v)
			{
				int row = std::min(15, (int)(v * 16.0f));
				float shift = (Scatter(row, moment, 471) - 0.5f) * 0.16f * force;
				float moved = u + shift;
				Shade first = a.Split(moved, v, 0.012f * force);
				Shade second = b.Split(moved, v, -0.012f * force);
				Shade shade = Mix(first, second, blend);
				float band = 0.5f + 0.5f * std::sin(v * 36.0f + p * 24.0f + std::sin(v * 9.0f) * 2.0f);
				float noise = Scatter((int)(u * width * 0.5f), (int)(v * height * 0.5f), moment + 3);
				Shade staticColor = Shade{ 180.0f, 220.0f, 235.0f } + white * (noise * 0.4f);
				shade = Mix(shade, staticColor, force * (0.14f + 0.14f * band));
				return shade * (1.0f - 0.12f * force * (1.0f - band));
			});
			break;
		}

		case LookTransition::ChannelSurf:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			paint([&](float u, float v)
			{
				float roll = std::fmod(v - p * 1.5f + 0.5f + 10.0f, 1.0f);
				float band = Pulse(roll, 0.5f, 0.14f);
				float jump = 0.05f * force * std::sin(p * pi * 6.0f);
				float shift = band * 0.06f * force * std::sin(p * pi * 8.0f);
				float moved = u + shift;
				Shade shade = Mix(a.Smooth(moved, v + jump), b.Smooth(moved, v - jump * 0.5f), blend);
				float noise = Scatter((int)(u * width), (int)(v * height), (int)(p * 30.0f) + 9);
				Shade staticColor = Shade{ 210.0f, 230.0f, 240.0f } + white * (noise * 0.5f);
				shade = Mix(shade, staticColor, band * force * 0.55f);
				shade = shade + white * ((Pulse(roll, 0.36f, 0.02f) + Pulse(roll, 0.64f, 0.02f)) * 0.2f * force);
				return shade;
			});
			break;
		}

		case LookTransition::TickerWipe:
		{
			const float edge = -0.2f + 1.4f * eased;
			paint([&](float u, float v)
			{
				float part = SmoothStep(edge + 0.03f, edge - 0.03f, v);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = v - edge;
				float band = Pulse(delta, 0.0f, 0.09f);
				float segment = std::fmod(u * 10.0f - p * 6.0f + 100.0f, 1.0f);
				Shade ticker = segment < 0.55f ? Shade{ 18.0f, 22.0f, 30.0f } : Shade{ 245.0f, 200.0f, 80.0f };
				shade = Mix(shade, ticker, band * force * 0.85f);
				return shade + white * (Pulse(delta, 0.0f, 0.012f) * 0.25f * force);
			});
			break;
		}

		case LookTransition::FrameDrop:
		{
			const float blend = SmoothStep(0.35f, 0.65f, p);
			const int moment = (int)(p * 14.0f);
			paint([&](float u, float v)
			{
				int row = std::min(11, (int)(v * 12.0f));
				float localP = Clamp01(p + (Scatter(row, moment, 481) - 0.5f) * 0.35f * force);
				float shift = (Scatter(row, moment, 483) - 0.5f) * 0.10f * force;
				float moved = u + shift;
				Shade shade = Mix(a.Smooth(moved, v), b.Smooth(moved, v), localP);
				float fy = v * 12.0f - row;
				float tear = Pulse(fy, 0.0f, 0.05f) + Pulse(fy, 1.0f, 0.05f);
				shade = shade * (1.0f - 0.16f * force * tear) + white * (tear * 0.08f * force);
				return shade;
			});
			break;
		}

		case LookTransition::PrismShift:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float spread = 0.07f * force;
			const float zoom = 1.0f + 0.05f * force;
			paint([&](float u, float v)
			{
				Shade first = { a.Zoomed(u + spread, v, zoom, 0.0f).red, a.Zoomed(u, v, zoom, 0.0f).green, a.Zoomed(u - spread, v, zoom, 0.0f).blue };
				Shade second = { b.Zoomed(u - spread, v, zoom, 0.0f).red, b.Zoomed(u, v, zoom, 0.0f).green, b.Zoomed(u + spread, v, zoom, 0.0f).blue };
				Shade shade = Mix(first, second, blend);
				return shade + Mix(FromHue(0.55f), FromHue(0.85f), u) * (0.12f * force * Pulse(std::fabs(u - 0.5f), 0.45f, 0.15f));
			});
			break;
		}

		case LookTransition::ChromaticSlide:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float offsetA = -0.55f * eased;
			const float offsetB = 0.55f * (1.0f - eased);
			const float spread = 0.035f * force;
			const float lift = 0.08f * force;
			paint([&](float u, float v)
			{
				float uA = u - offsetA + lift * (v - 0.5f);
				float uB = u - offsetB - lift * (v - 0.5f);
				Shade first = { a.Smooth(uA + spread, v).red, a.Smooth(uA, v).green, a.Smooth(uA - spread, v).blue };
				Shade second = { b.Smooth(uB + spread, v).red, b.Smooth(uB, v).green, b.Smooth(uB - spread, v).blue };
				return Mix(first, second, blend);
			});
			break;
		}

		case LookTransition::DataStream:
		{
			const int cols = 28;
			const int rows = 24;
			paint([&](float u, float v)
			{
				int col = std::min(cols - 1, (int)(u * cols));
				float t = Clamp01((eased - 0.12f * Scatter(col, 0, 491)) / 0.88f);
				int row = std::min(rows - 1, (int)(v * rows));
				float blockSeed = Scatter(col, row, 493);
				float front = 1.05f - 1.25f * t + (blockSeed - 0.5f) * 0.10f;
				bool isB = v > front;
				Shade shade = isB ? b.Smooth(u, v) : a.Smooth(u, v);
				float edge = Pulse(v - front, 0.0f, 0.06f) * force;
				Shade trace = Mix(Shade{ 70.0f, 240.0f, 190.0f }, Shade{ 120.0f, 210.0f, 255.0f }, Scatter(col, 0, 495));
				shade = shade + trace * (edge * 0.30f);
				float fx = u * cols - col;
				float seam = Pulse(fx, 0.0f, 0.03f) + Pulse(fx, 1.0f, 0.03f);
				return shade * (1.0f - 0.10f * force * seam);
			});
			break;
		}

		case LookTransition::CircuitTrace:
		{
			const int cols = 12;
			const int rows = 8;
			const float threshold = eased * 1.25f - 0.1f;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				int orderIndex = row * cols + ((row & 1) ? (cols - 1 - col) : col);
				float order = (float)orderIndex / (cols * rows - 1);
				float part = SmoothStep(threshold + 0.03f, threshold - 0.03f, order);
				float fx = gx - col;
				float fy = gy - row;
				float line = std::max(Pulse(fx, 0.0f, 0.04f) + Pulse(fx, 1.0f, 0.04f), Pulse(fy, 0.0f, 0.05f) + Pulse(fy, 1.0f, 0.05f));
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				Shade trace = FromHue(0.45f + 0.35f * Scatter(col, row, 501));
				float frontier = Pulse(order - threshold, 0.0f, 0.08f);
				shade = shade * (1.0f - 0.12f * force * line);
				return shade + trace * (line * 0.35f * force + frontier * 0.20f * force);
			});
			break;
		}

		case LookTransition::RadarSweep:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float sweep = -0.05f + 1.1f * eased;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float angle = std::atan2(y, x) / (2.0f * pi) + 0.5f;
				float part = SmoothStep(sweep + 0.015f, sweep - 0.015f, angle);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = angle - sweep;
				if (delta > 0.5f)
					delta -= 1.0f;
				if (delta < -0.5f)
					delta += 1.0f;
				float beam = Pulse(delta, 0.0f, 0.05f);
				float rings = Pulse(r * 5.0f - std::floor(r * 5.0f), 0.0f, 0.04f);
				shade = shade + Shade{ 80.0f, 255.0f, 160.0f } * ((beam * 0.45f + rings * 0.10f * (1.0f - r)) * force);
				return shade + white * (Pulse(delta, 0.0f, 0.012f) * 0.25f * force);
			});
			break;
		}

		case LookTransition::SonarPulse:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float wave = std::sin(r * 18.0f - eased * 12.0f);
				float value = eased * 1.6f - 0.3f + 0.25f * force * wave;
				float part = SmoothStep(0.0f, 1.0f, value);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				shade = shade + Shade{ 60.0f, 255.0f, 190.0f } * (Pulse(wave, 1.0f, 0.25f) * 0.22f * force * (1.0f - r * 0.5f));
				return shade + Shade{ 120.0f, 220.0f, 255.0f } * (Pulse(r, 0.0f, 0.08f) * 0.25f * force);
			});
			break;
		}

		case LookTransition::OceanSwell:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			paint([&](float u, float v)
			{
				float wave = 0.045f * force * std::sin(u * 8.0f + p * 8.0f) + 0.02f * force * std::sin(u * 17.0f - p * 5.0f);
				Shade first = a.Smooth(u, v + 0.2f * eased + wave);
				Shade second = b.Smooth(u, v - 0.2f * (1.0f - eased) + wave * 0.7f);
				Shade shade = Mix(first, second, blend);
				float foam = Pulse(std::sin(u * 10.0f + p * 6.0f), 1.0f, 0.12f);
				return shade + Shade{ 220.0f, 240.0f, 255.0f } * (foam * 0.16f * force);
			});
			break;
		}

		case LookTransition::WindGust:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			paint([&](float u, float v)
			{
				float sway = 0.025f * force * std::sin(v * 9.0f + p * 10.0f);
				Shade first = a.Smooth(u - 0.22f * eased + sway, v);
				Shade second = b.Smooth(u + 0.12f * (1.0f - eased) - sway, v);
				Shade shade = Mix(first, second, blend);
				float flow = (u - v * 0.4f) * 8.0f - p * 5.0f;
				float streak = Pulse(flow - std::floor(flow), 0.5f, 0.05f) * Pulse(v * 3.0f + p * 2.0f, 0.5f, 0.3f);
				return shade + Shade{ 235.0f, 245.0f, 255.0f } * (streak * 0.18f * force);
			});
			break;
		}

		case LookTransition::Sandstorm:
		{
			const float threshold = eased * 1.3f - 0.15f;
			paint([&](float u, float v)
			{
				float cloud = Cloud(u * 4.0f + eased * 3.0f, v * 3.0f * height / width + 0.5f) * 0.7f + Cloud(u * 9.0f - eased * 2.0f, v * 7.0f * height / width) * 0.3f;
				float part = SmoothStep(-0.15f, 0.15f, threshold - cloud);
				float shift = 0.03f * force * (cloud - 0.5f);
				Shade shade = Mix(a.Smooth(u + shift, v), b.Smooth(u + shift * 0.5f, v), part);
				float edge = Pulse(cloud - threshold, 0.0f, 0.16f);
				return shade + Shade{ 210.0f, 160.0f, 90.0f } * ((0.28f * force * (0.35f + cloud) + edge * 0.25f * force));
			});
			break;
		}

		case LookTransition::SnowDrift:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float zoom = 1.0f + 0.04f * force;
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				for (int layer = 0; layer < 2; layer++)
				{
					int cols = layer == 0 ? 10 : 16;
					int rows = std::max(4, (int)std::lround(cols * (float)height / width));
					float fx = u * cols + eased * (layer == 0 ? 1.2f : 2.4f);
					float fy = v * rows + eased * (layer == 0 ? 1.8f : 3.2f);
					int cellX = (int)std::floor(fx);
					int cellY = (int)std::floor(fy);
					int wrapX = ((cellX % cols) + cols) % cols;
					int wrapY = ((cellY % rows) + rows) % rows;
					float lx = fx - std::floor(fx);
					float ly = fy - std::floor(fy);
					float hx = 0.2f + 0.6f * Scatter(wrapX, wrapY, 511 + layer * 7);
					float hy = 0.2f + 0.6f * Scatter(wrapX, wrapY, 513 + layer * 7);
					float dx = (lx - hx) * rows / cols;
					float dy = ly - hy;
					float distance = std::sqrt(dx * dx + dy * dy);
					float size = layer == 0 ? 0.14f : 0.10f;
					float alpha = SmoothStep(size, 0.0f, distance);
					shade = shade + white * (alpha * force * (layer == 0 ? 0.7f : 0.5f));
				}
				return shade + Shade{ 180.0f, 210.0f, 255.0f } * (0.06f * force * Pulse(v, 0.2f, 0.4f));
			});
			break;
		}

		case LookTransition::RainStreaks:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), blend);
				shade = shade * (1.0f - 0.12f * force * Pulse(v, 0.2f, 0.5f));
				for (int layer = 0; layer < 2; layer++)
				{
					int cols = layer == 0 ? 14 : 22;
					float flow = u * cols + v * (layer == 0 ? 2.0f : 3.0f) - eased * (layer == 0 ? 0.9f : 1.4f);
					int col = (((int)std::floor(flow)) % cols + cols) % cols;
					float fx = flow - std::floor(flow);
					float segment = std::fmod(v * (layer == 0 ? 5.0f : 7.0f) + Scatter(col, 0, 521 + layer) * 3.0f + eased * (layer == 0 ? 1.5f : 2.0f), 1.0f);
					float line = Pulse(fx, 0.5f, 0.06f) * SmoothStep(0.0f, 0.15f, segment) * (1.0f - SmoothStep(0.55f, 0.75f, segment));
					shade = shade + Shade{ 190.0f, 220.0f, 255.0f } * (line * force * (layer == 0 ? 0.35f : 0.25f));
				}
				return shade;
			});
			break;
		}

		case LookTransition::StormFlash:
		{
			const float blend = SmoothStep(0.45f, 0.55f, p);
			const float flash = Pulse(p, 0.5f, 0.07f);
			const float zoom = 1.0f + 0.08f * force;
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float cloud = Cloud(u * 4.0f + 1.0f, v * 3.0f * height / width + p * 2.0f);
				shade = Mix(shade, Shade{ 30.0f, 40.0f, 70.0f } + shade * 0.35f, 0.45f * force * (0.5f + 0.5f * cloud));
				float x = (u - 0.5f) * ratio;
				float boltX = 0.04f * std::sin(v * 26.0f + 1.3f) + 0.02f * std::sin(v * 61.0f);
				float bolt = Pulse(x - boltX, 0.0f, 0.012f) * SmoothStep(0.0f, 0.1f, v) * (1.0f - SmoothStep(0.55f, 0.9f, v));
				float glow = Pulse(x - boltX, 0.0f, 0.10f) * Pulse(v, 0.35f, 0.3f);
				shade = shade + Shade{ 180.0f, 210.0f, 255.0f } * ((bolt * 0.9f + glow * 0.35f) * flash);
				return shade + Shade{ 200.0f, 220.0f, 255.0f } * (flash * 0.35f * force);
			});
			break;
		}

		case LookTransition::FogRoll:
		{
			const float threshold = eased * 1.3f - 0.15f;
			paint([&](float u, float v)
			{
				float cloud = Cloud(u * 3.0f - eased * 4.0f, v * 2.5f * height / width + eased * 1.2f) * 0.7f + Cloud(u * 7.0f + eased * 2.0f, v * 5.0f * height / width - eased * 1.5f) * 0.3f;
				float part = SmoothStep(-0.25f, 0.25f, threshold - cloud);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float fog = Pulse(cloud - threshold, 0.0f, 0.25f);
				return Mix(shade, Shade{ 215.0f, 222.0f, 230.0f }, 0.22f * force * (0.5f + cloud) + fog * 0.25f * force);
			});
			break;
		}

		case LookTransition::CloudWipe:
		{
			const float edge = -0.35f + 1.7f * eased;
			paint([&](float u, float v)
			{
				float puff = (Cloud(v * 4.0f + 2.0f, p * 2.0f) - 0.5f) * 0.35f;
				float coord = u + puff;
				float part = SmoothStep(edge + 0.12f, edge - 0.12f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				return shade + Shade{ 245.0f, 248.0f, 255.0f } * (Pulse(coord - edge, 0.0f, 0.14f) * 0.45f * force);
			});
			break;
		}

		case LookTransition::SunsetGlow:
		{
			const float horizon = 1.1f - 1.2f * eased;
			paint([&](float u, float v)
			{
				float part = SmoothStep(horizon - 0.08f, horizon + 0.08f, v);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float x = (u - 0.5f) * ratio;
				float y = v - horizon;
				float sun = Pulse(std::sqrt(x * x + y * y), 0.0f, 0.10f);
				float glow = Pulse(std::sqrt(x * x * 0.5f + y * y), 0.0f, 0.32f);
				float band = Pulse(y, 0.0f, 0.06f);
				Shade warm = Mix(Shade{ 255.0f, 120.0f, 60.0f }, Shade{ 255.0f, 210.0f, 120.0f }, sun);
				return shade + warm * ((sun * 0.45f + glow * 0.22f + band * 0.12f) * force);
			});
			break;
		}

		case LookTransition::FireflyDrift:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float zoom = 1.0f + 0.04f * force;
			const int cols = 9;
			const int rows = std::max(4, (int)std::lround(9.0f * height / width));
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float fx = u * cols + eased * 1.5f;
				float fy = v * rows - eased * 0.8f + 0.15f * std::sin(u * 7.0f + p * 6.0f);
				int cellX = (int)std::floor(fx);
				int cellY = (int)std::floor(fy);
				int wrapX = ((cellX % cols) + cols) % cols;
				int wrapY = ((cellY % rows) + rows) % rows;
				float lx = fx - std::floor(fx);
				float ly = fy - std::floor(fy);
				float h1 = Scatter(wrapX, wrapY, 531);
				float h2 = Scatter(wrapX, wrapY, 533);
				float h3 = Scatter(wrapX, wrapY, 535);
				float px = 0.15f + 0.7f * h1 + 0.12f * std::sin(p * 8.0f + h2 * 6.28f);
				float py = 0.15f + 0.7f * h2 + 0.12f * std::cos(p * 7.0f + h1 * 6.28f);
				float dx = (lx - px) * rows / cols;
				float dy = ly - py;
				float distance = std::sqrt(dx * dx + dy * dy);
				float core = Pulse(distance, 0.0f, 0.045f);
				float halo = Pulse(distance, 0.0f, 0.16f);
				float twinkle = 0.5f + 0.5f * std::sin(p * 16.0f + h3 * 6.28f);
				Shade color = Mix(Shade{ 210.0f, 255.0f, 120.0f }, Shade{ 255.0f, 230.0f, 120.0f }, h3);
				return shade + color * ((core * 0.9f + halo * 0.35f) * force * twinkle);
			});
			break;
		}

		case LookTransition::PetalFall:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float zoom = 1.0f + 0.04f * force;
			const int cols = 8;
			const int rows = std::max(4, (int)std::lround(cols * (float)height / width));
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float fx = u * cols + eased * 1.2f + 0.15f * std::sin(v * 8.0f + p * 5.0f);
				float fy = v * rows + eased * 2.2f;
				int cellX = (int)std::floor(fx);
				int cellY = (int)std::floor(fy);
				int wrapX = ((cellX % cols) + cols) % cols;
				int wrapY = ((cellY % rows) + rows) % rows;
				float lx = fx - std::floor(fx);
				float ly = fy - std::floor(fy);
				float h1 = Scatter(wrapX, wrapY, 541);
				float h2 = Scatter(wrapX, wrapY, 543);
				float h3 = Scatter(wrapX, wrapY, 545);
				float px = 0.15f + 0.7f * h1 + 0.10f * std::sin(p * 6.0f + h2 * 6.28f);
				float py = 0.15f + 0.7f * h2;
				float dx = (lx - px) * rows / cols;
				float dy = ly - py;
				float angle = h3 * pi + p * 2.0f + h1 * 3.0f;
				float cosine = std::cos(angle);
				float sine = std::sin(angle);
				float rx = dx * cosine - dy * sine;
				float ry = dx * sine + dy * cosine;
				float distance = std::sqrt((rx / 0.11f) * (rx / 0.11f) + (ry / 0.055f) * (ry / 0.055f));
				float petal = SmoothStep(1.0f, 0.55f, distance);
				Shade color = Mix(Shade{ 255.0f, 170.0f, 200.0f }, Shade{ 255.0f, 225.0f, 235.0f }, h2);
				return Mix(shade, color, petal * force * 0.8f);
			});
			break;
		}

		case LookTransition::LeafBlow:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const int cols = 9;
			const int rows = std::max(4, (int)std::lround(cols * (float)height / width));
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), blend);
				float fx = u * cols - eased * 2.0f;
				float fy = v * rows + 0.6f * std::sin(u * 5.0f + p * 4.0f) - eased * 0.5f;
				int cellX = (int)std::floor(fx);
				int cellY = (int)std::floor(fy);
				int wrapX = ((cellX % cols) + cols) % cols;
				int wrapY = ((cellY % rows) + rows) % rows;
				float lx = fx - std::floor(fx);
				float ly = fy - std::floor(fy);
				float h1 = Scatter(wrapX, wrapY, 547);
				float h2 = Scatter(wrapX, wrapY, 549);
				float h3 = Scatter(wrapX, wrapY, 553);
				float px = 0.15f + 0.7f * h1 + 0.12f * std::sin(p * 7.0f + h2 * 6.28f);
				float py = 0.15f + 0.7f * h2;
				float dx = (lx - px) * rows / cols;
				float dy = ly - py;
				float angle = h3 * 2.0f * pi + p * 4.0f + h1 * 5.0f;
				float cosine = std::cos(angle);
				float sine = std::sin(angle);
				float rx = dx * cosine - dy * sine;
				float ry = dx * sine + dy * cosine;
				float shape = SmoothStep(1.0f, 0.75f, std::fabs(rx) / 0.13f + std::fabs(ry) / 0.055f);
				Shade color = Mix(FromHue(0.08f + 0.18f * h2), FromHue(0.25f + 0.10f * h3), h1);
				shade = Mix(shade, color, shape * force * 0.8f);
				float midrib = Pulse(std::fabs(ry), 0.0f, 0.012f) * SmoothStep(0.12f, 0.04f, std::fabs(rx));
				return shade + Shade{ 255.0f, 240.0f, 180.0f } * (midrib * force * 0.25f);
			});
			break;
		}

		case LookTransition::BubblesRise:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float zoom = 1.0f + 0.04f * force;
			const int cols = 8;
			const int rows = std::max(4, (int)std::lround(cols * (float)height / width));
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float fx = u * cols + 0.25f * std::sin(v * 6.0f + p * 4.0f);
				float fy = v * rows + eased * 2.0f;
				int cellX = (int)std::floor(fx);
				int cellY = (int)std::floor(fy);
				int wrapX = ((cellX % cols) + cols) % cols;
				int wrapY = ((cellY % rows) + rows) % rows;
				float lx = fx - std::floor(fx);
				float ly = fy - std::floor(fy);
				float h1 = Scatter(wrapX, wrapY, 557);
				float h2 = Scatter(wrapX, wrapY, 559);
				float h3 = Scatter(wrapX, wrapY, 563);
				float px = 0.2f + 0.6f * h1 + 0.12f * std::sin(p * 7.0f + h2 * 6.28f);
				float py = 0.2f + 0.6f * h2 + 0.1f * std::cos(p * 5.0f + h1 * 5.0f);
				float dx = (lx - px) * rows / cols;
				float dy = ly - py;
				float distance = std::sqrt(dx * dx + dy * dy);
				float radius = 0.10f + 0.05f * h3;
				float body = SmoothStep(radius, radius * 0.75f, distance);
				float rim = Pulse(distance, radius, 0.025f);
				float spec = Pulse(std::sqrt((dx + radius * 0.35f) * (dx + radius * 0.35f) + (dy + radius * 0.35f) * (dy + radius * 0.35f)), 0.0f, radius * 0.18f);
				Shade tint = FromHue(0.52f + 0.25f * h3 + p * 0.2f, 0.5f, 1.0f);
				shade = Mix(shade, tint, body * force * 0.18f);
				return shade + white * ((rim * 0.45f + spec * 0.55f) * force);
			});
			break;
		}

		case LookTransition::SmokeWisp:
		{
			const float boundary = 1.55f - 1.9f * eased;
			paint([&](float u, float v)
			{
				float cloud = Cloud(u * 3.0f + eased * 1.5f, v * 2.0f * height / width - eased * 2.0f);
				float coord = v + 0.25f * (cloud - 0.5f) + 0.08f * std::sin(u * 10.0f + eased * 8.0f);
				float part = SmoothStep(boundary - 0.10f, boundary + 0.10f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float wisp = Pulse(coord - boundary, 0.0f, 0.12f);
				return Mix(shade, Shade{ 205.0f, 215.0f, 225.0f }, wisp * 0.35f * force);
			});
			break;
		}

		case LookTransition::DustPuff:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float edge = -0.35f + 1.65f * eased;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float cloud = Cloud(u * 6.0f + eased * 2.0f, v * 6.0f * height / width + 4.0f);
				float noisyR = r + (cloud - 0.5f) * 0.22f;
				float part = SmoothStep(edge + 0.10f, edge - 0.10f, noisyR);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = noisyR - edge;
				shade = Mix(shade, Shade{ 205.0f, 175.0f, 130.0f }, Pulse(delta, 0.0f, 0.12f) * 0.40f * force);
				return shade + Shade{ 255.0f, 225.0f, 180.0f } * (Pulse(delta, 0.0f, 0.03f) * 0.15f * force);
			});
			break;
		}

		case LookTransition::ColorBars:
		{
			static const Shade bars[7] = {
				{ 255.0f, 255.0f, 255.0f }, { 255.0f, 255.0f, 0.0f }, { 0.0f, 255.0f, 255.0f }, { 0.0f, 255.0f, 0.0f },
				{ 255.0f, 0.0f, 255.0f }, { 255.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 255.0f },
			};
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float alpha = 0.65f * Pulse(p, 0.5f, 0.2f);
			const float zoom = 1.0f + 0.05f * force;
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float position = v * 7.0f;
				int bar = std::min(6, (int)position);
				float local = position - bar;
				Shade barColor = bars[bar] * (0.85f + 0.15f * (1.0f - local));
				return Mix(shade, barColor, Clamp01(alpha));
			});
			break;
		}

		case LookTransition::RainbowCurtain:
		{
			paint([&](float u, float v)
			{
				int col = std::min(9, (int)(u * 10.0f));
				float lx = u * 10.0f - col;
				float speed = 0.8f + 0.3f * Scatter(col, 0, 551);
				float front = -0.15f + 1.5f * Clamp01(eased * speed);
				float edge = front + 0.04f * std::sin(lx * 2.0f * pi + col * 1.7f);
				float part = SmoothStep(edge + 0.015f, edge - 0.015f, v);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float fold = 0.5f + 0.5f * std::sin(lx * 2.0f * pi);
				shade = shade * (1.0f - 0.12f * force * (1.0f - part) * fold);
				shade = shade * (1.0f - 0.14f * force * part * (1.0f - fold));
				float delta = v - edge;
				Shade hue = FromHue((float)col / 10.0f + p * 0.4f + lx * 0.1f, 0.85f, 1.0f);
				return shade + hue * ((Pulse(delta, 0.0f, 0.03f) * 0.45f + Pulse(delta, 0.0f, 0.09f) * 0.18f) * force);
			});
			break;
		}

		case LookTransition::LightBeams:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float zoom = 1.0f + 0.06f * force;
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float dx = x + ratio * 0.5f;
				float dy = y + 0.5f;
				float angle = std::atan2(dy, dx);
				float r = std::sqrt(dx * dx + dy * dy);
				float beams = Pulse(std::sin(angle * 12.0f + p * 5.0f), 1.0f, 0.35f) * Pulse(std::sin(angle * 5.0f - p * 3.0f + 1.0f), 1.0f, 0.4f);
				Shade beamColor = Mix(Shade{ 255.0f, 225.0f, 170.0f }, Shade{ 180.0f, 225.0f, 255.0f }, v);
				return shade + beamColor * (beams * force * 0.22f * std::exp(-r * 1.1f));
			});
			break;
		}

		case LookTransition::GlowBloom:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float zoom = 1.0f + 0.15f * force;
			const float bloom = Pulse(p, 0.5f, 0.16f);
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float d = std::sqrt(x * x + y * y) / maxRadius;
				float glow = bloom * (0.25f + 0.55f * Pulse(d, 0.0f, 0.55f));
				shade = shade * (1.0f + 0.15f * bloom) + Shade{ 255.0f, 235.0f, 200.0f } * (glow * 0.55f);
				return Mix(shade, white, Clamp01(Pulse(d, 0.0f, 0.16f) * bloom * 0.5f));
			});
			break;
		}

		case LookTransition::StarburstFlash:
		{
			const float blend = SmoothStep(0.44f, 0.56f, p);
			const float zoom = 1.0f + 0.12f * force;
			const float flash = Pulse(p, 0.5f, 0.1f);
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float d = std::sqrt(x * x + y * y) / maxRadius;
				float angle = std::atan2(y, x);
				float rays = std::pow(std::fabs(std::cos(angle * 6.0f + p * 4.0f)), 10.0f);
				float star = rays * SmoothStep(1.0f, 0.0f, d) * flash;
				float core = Pulse(d, 0.0f, 0.10f) * flash;
				shade = shade * (1.0f + 0.15f * flash * force) + Shade{ 255.0f, 230.0f, 170.0f } * (star * 0.55f);
				return shade + white * (core * 0.65f);
			});
			break;
		}

		case LookTransition::LensBlink:
		{
			const float blend = SmoothStep(0.45f, 0.55f, p);
			const float openHalf = 0.55f - 0.39f * force;
			paint([&](float u, float v)
			{
				float visible = SmoothStep(openHalf + 0.03f, openHalf - 0.03f, std::fabs(v - 0.5f));
				Shade image = Mix(a.Smooth(u, v), b.Smooth(u, v), blend);
				Shade shade = Mix(black, image, visible);
				return shade + Shade{ 180.0f, 200.0f, 225.0f } * (Pulse(std::fabs(v - 0.5f), openHalf, 0.018f) * 0.35f * force);
			});
			break;
		}

		case LookTransition::DuotoneFade:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), blend);
				float light = GetLight(shade) / 255.0f;
				Shade tint = Mix(Shade{ 20.0f, 30.0f, 80.0f }, Shade{ 255.0f, 120.0f, 200.0f }, Clamp01(light));
				return Mix(shade, tint, 0.65f * force);
			});
			break;
		}

		case LookTransition::SolarFlip:
		{
			const float blend = SmoothStep(0.45f, 0.55f, p);
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), blend);
				auto solar = [](float channel) { return 255.0f * std::fabs(std::sin(channel / 255.0f * pi)); };
				Shade flipped = { solar(shade.red), solar(shade.green), solar(shade.blue) };
				shade = Mix(shade, flipped, 0.75f * force);
				return shade + Shade{ 255.0f, 160.0f, 60.0f } * (0.10f * force * Pulse(p, 0.5f, 0.2f));
			});
			break;
		}

		case LookTransition::SpectrumRipple:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float angle = std::atan2(y, x);
				float wave = std::sin(r * 20.0f - p * 12.0f + angle * 2.0f);
				float value = eased * 1.6f - 0.3f + 0.22f * force * wave;
				float part = SmoothStep(0.0f, 1.0f, value);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float hue = r * 1.2f + angle / (2.0f * pi) + p * 0.6f + 10.0f;
				hue = hue - std::floor(hue);
				return shade + FromHue(hue, 0.85f, 1.0f) * (Pulse(wave, 1.0f, 0.3f) * 0.25f * force);
			});
			break;
		}

		case LookTransition::NeonGrid:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float zoom = 1.0f + 0.04f * force;
			const float horizon = 0.42f;
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float grid = 0.0f;
				if (v > horizon)
				{
					float depth = 1.0f / (v - horizon + 0.06f);
					float gx = u * depth * 2.5f + depth * 0.5f;
					float gy = depth * 1.8f - eased * 4.0f;
					float fx = gx - std::floor(gx);
					float fy = gy - std::floor(gy);
					float lineX = SmoothStep(0.07f, 0.0f, std::min(fx, 1.0f - fx));
					float lineY = SmoothStep(0.09f, 0.0f, std::min(fy, 1.0f - fy));
					grid = std::max(lineX, lineY) * SmoothStep(horizon, horizon + 0.12f, v);
				}
				Shade neon = Mix(FromHue(0.55f), FromHue(0.88f), u);
				shade = shade * (1.0f - 0.18f * force * SmoothStep(horizon, horizon + 0.15f, v));
				return shade + neon * (grid * force * 0.45f);
			});
			break;
		}

		case LookTransition::StarIris:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float angle = std::atan2(y, x);
				float star = (0.8f + 0.2f * std::cos(angle * 6.0f + p * 3.0f)) * eased * 1.8f;
				float part = SmoothStep(star + 0.015f, star - 0.015f, r);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float rim = Pulse(r - star, 0.0f, 0.03f) * SmoothStep(0.0f, 0.05f, eased) * (1.0f - SmoothStep(0.95f, 1.0f, eased));
				return shade + Shade{ 255.0f, 225.0f, 170.0f } * (rim * 0.45f * force);
			});
			break;
		}

		case LookTransition::DiamondGrid:
		{
			const int cols = 8;
			const int rows = 6;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				float lx = gx - col - 0.5f;
				float ly = gy - row - 0.5f;
				float diamond = std::fabs(lx) + std::fabs(ly);
				float seed = Scatter(col, row, 561);
				float t = Clamp01((eased - seed * 0.3f) / 0.7f);
				float radius = t * 1.05f;
				float part = SmoothStep(radius + 0.02f, radius - 0.02f, diamond) * SmoothStep(0.0f, 0.02f, t);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				return shade + Mix(Shade{ 255.0f, 220.0f, 170.0f }, Shade{ 180.0f, 225.0f, 255.0f }, seed) * (Pulse(diamond - radius, 0.0f, 0.04f) * 0.25f * force);
			});
			break;
		}

		case LookTransition::TriangleTiles:
		{
			const int cols = 8;
			const int rows = 6;
			paint([&](float u, float v)
			{
				float gx = u * cols;
				float gy = v * rows;
				int col = std::min(cols - 1, (int)gx);
				int row = std::min(rows - 1, (int)gy);
				float lx = gx - col;
				float ly = gy - row;
				bool isLower = lx + ly > 1.0f;
				float cx = isLower ? 2.0f / 3.0f : 1.0f / 3.0f;
				float cy = isLower ? 2.0f / 3.0f : 1.0f / 3.0f;
				float seed = Scatter(col * 2 + (isLower ? 1 : 0), row, 571);
				float t = Clamp01((eased - seed * 0.35f) / 0.64f);
				float scale = std::max(0.001f, t);
				float sx = (lx - cx) / scale + cx;
				float sy = (ly - cy) / scale + cy;
				bool isInside = isLower ? (sx <= 1.0f && sy <= 1.0f && sx + sy >= 1.0f) : (sx >= 0.0f && sy >= 0.0f && sx + sy <= 1.0f);
				bool isB = isInside && t > 0.0f;
				return isB ? b.Smooth(u, v) : a.Smooth(u, v);
			});
			break;
		}

		case LookTransition::HexSpin:
		{
			const int cols = 8;
			const int rows = std::max(4, (int)std::lround(cols * (float)height / width * 0.9f));
			paint([&](float u, float v)
			{
				float gy = v * rows;
				int row = std::min(rows - 1, (int)gy);
				float ly = gy - row - 0.5f;
				float gx = u * cols + ((row & 1) ? 0.5f : 0.0f);
				int col = (int)std::floor(gx);
				float lx = gx - col - 0.5f;
				float seed = Scatter(col, row, 581);
				float t = Clamp01((eased - seed * 0.3f) / 0.7f);
				float angle = (1.0f - t) * 0.9f * (seed > 0.5f ? 1.0f : -1.0f);
				float cosine = std::cos(angle);
				float sine = std::sin(angle);
				float rx = lx * cosine - ly * sine;
				float ry = lx * sine + ly * cosine;
				float hex = std::max(std::fabs(rx), std::fabs(ry) * 0.866f + std::fabs(rx) * 0.5f);
				float radius = t * 0.72f;
				float part = SmoothStep(radius + 0.02f, radius - 0.02f, hex) * SmoothStep(0.0f, 0.02f, t);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				return shade + Mix(Shade{ 255.0f, 220.0f, 170.0f }, Shade{ 160.0f, 230.0f, 255.0f }, seed) * (Pulse(hex - radius, 0.0f, 0.035f) * 0.25f * force);
			});
			break;
		}

		case LookTransition::SpiralTiles:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float angle = std::atan2(y, x) / (2.0f * pi) + 0.5f;
				float ringPos = r * 4.0f;
				int ring = std::min(3, (int)ringPos);
				float localR = ringPos - ring;
				int sectorCount = 6 + ring * 2;
				float sectorPos = angle * sectorCount + ring * 0.35f + eased * 0.3f;
				int sector = ((int)std::floor(sectorPos) % sectorCount + sectorCount) % sectorCount;
				float localA = sectorPos - std::floor(sectorPos);
				float seed = Scatter(ring * 31 + sector, ring, 591);
				float t = Clamp01((eased - seed * 0.3f) / 0.7f);
				float dx = (localR - 0.5f) * 2.0f;
				float dy = (localA - 0.5f) * 2.0f;
				float cellDistance = std::sqrt(dx * dx + dy * dy);
				float radius = t * 1.5f;
				float part = SmoothStep(radius + 0.06f, radius - 0.06f, cellDistance) * SmoothStep(0.0f, 0.03f, t);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				return shade + Mix(Shade{ 255.0f, 215.0f, 170.0f }, Shade{ 170.0f, 225.0f, 255.0f }, seed) * (Pulse(cellDistance - radius, 0.0f, 0.06f) * 0.22f * force);
			});
			break;
		}

		case LookTransition::ConcentricRings:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float ringPos = r * 7.0f;
				int ring = std::min(6, (int)ringPos);
				float local = ringPos - ring;
				float t = Clamp01(eased * 1.6f - ring * 0.08f);
				float part = SmoothStep(t + 0.02f, t - 0.02f, local) * SmoothStep(0.0f, 0.02f, t);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float seam = Pulse(local, 0.0f, 0.03f) + Pulse(local, 1.0f, 0.03f);
				shade = shade * (1.0f - 0.10f * force * seam);
				Shade tint = Mix(Shade{ 255.0f, 220.0f, 170.0f }, Shade{ 170.0f, 225.0f, 255.0f }, (float)ring / 6.0f);
				return shade + tint * (Pulse(local - t, 0.0f, 0.04f) * 0.22f * force);
			});
			break;
		}

		case LookTransition::TargetZoom:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float radius = -0.12f + 1.55f * eased;
			const float zoomA = 1.0f + 0.45f * eased;
			const float zoomB = 1.0f + 0.30f * (1.0f - eased);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float part = SmoothStep(radius + 0.012f, radius - 0.012f, r);
				Shade shade = Mix(a.Zoomed(u, v, zoomA, 0.0f), b.Zoomed(u, v, zoomB, 0.0f), part);
				float rings = Pulse(r * 6.0f - std::floor(r * 6.0f), 0.0f, 0.04f);
				float cross = Pulse(x, 0.0f, 0.008f) * SmoothStep(0.25f, 0.15f, std::fabs(y)) + Pulse(y, 0.0f, 0.008f) * SmoothStep(0.25f, 0.15f, std::fabs(x));
				shade = shade + Mix(Shade{ 255.0f, 80.0f, 80.0f }, white, 0.3f) * (Pulse(r - radius, 0.0f, 0.025f) * 0.4f * force);
				return shade + Shade{ 255.0f, 235.0f, 200.0f } * ((rings * 0.10f + cross * 0.25f) * force);
			});
			break;
		}

		case LookTransition::BannerUnroll:
		{
			const float front = -0.12f + 1.38f * eased;
			paint([&](float u, float v)
			{
				float edge = front + 0.06f * std::cos((u - 0.5f) * 2.0f * pi);
				float part = SmoothStep(edge + 0.02f, edge - 0.02f, v);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = v - edge;
				float fold = std::sin(u * 6.0f * pi + p * 2.0f);
				shade = shade * (1.0f - 0.10f * force * part * (0.5f + 0.5f * fold));
				Shade gold = Mix(Shade{ 255.0f, 205.0f, 90.0f }, Shade{ 255.0f, 240.0f, 180.0f }, 0.5f + 0.5f * std::sin(u * 8.0f * pi));
				return shade + gold * (Pulse(delta, 0.0f, 0.022f) * 0.55f * force);
			});
			break;
		}

		case LookTransition::FlagWave:
		{
			const float boundary = -0.15f + 1.35f * eased;
			paint([&](float u, float v)
			{
				float wave = 0.06f * std::sin(u * 10.0f - p * 8.0f) + 0.03f * std::sin(u * 23.0f + p * 5.0f);
				float coord = u + wave * force;
				float part = SmoothStep(boundary + 0.04f, boundary - 0.04f, coord);
				float cloth = v + wave * 0.5f * force;
				Shade shade = Mix(a.Smooth(u, cloth), b.Smooth(u, cloth), part);
				shade = shade * (1.0f - 0.10f * force * std::sin(u * 18.0f - p * 10.0f + v * 4.0f));
				return shade + Shade{ 255.0f, 225.0f, 185.0f } * (Pulse(coord - boundary, 0.0f, 0.035f) * 0.25f * force);
			});
			break;
		}

		case LookTransition::PaperPlane:
		{
			const float presence = SmoothStep(0.0f, 0.08f, p) * (1.0f - SmoothStep(0.92f, 1.0f, p));
			const float blend = SmoothStep(0.45f, 0.55f, p);
			const float zoom = 1.0f + 0.05f * force;
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float planeX = -0.15f + 1.3f * eased;
				float planeY = 0.70f - 0.40f * eased + 0.05f * std::sin(p * pi * 2.0f);
				float X = (u - planeX) * ratio;
				float Y = v - planeY;
				float size = 0.11f;
				float noseX = size * 1.3f;
				float backX = -size;
				float half = size * 0.55f;
				auto cross = [&](float x1, float y1, float x2, float y2) { return (x2 - x1) * (Y - y1) - (y2 - y1) * (X - x1); };
				float c1 = cross(noseX, 0.0f, backX, -half);
				float c2 = cross(backX, -half, backX, half);
				float c3 = cross(backX, half, noseX, 0.0f);
				bool isInside = (c1 <= 0.0f && c2 <= 0.0f && c3 <= 0.0f) || (c1 >= 0.0f && c2 >= 0.0f && c3 >= 0.0f);
				float pathV = 0.70f - 0.40f * (u + 0.15f) / 1.3f;
				float behind = 1.0f - SmoothStep(planeX - 0.45f, planeX, u);
				float trail = Pulse(v - pathV, 0.0f, 0.025f) * behind * presence;
				shade = shade + white * (trail * 0.35f);
				if (isInside)
				{
					float side = Y > 0.0f ? 0.0f : 1.0f;
					Shade paper = Mix(Shade{ 240.0f, 246.0f, 255.0f }, Shade{ 170.0f, 192.0f, 218.0f }, side);
					float crease = Pulse(Y, 0.0f, size * 0.06f);
					paper = Mix(paper, Shade{ 90.0f, 110.0f, 140.0f }, crease * 0.55f);
					shade = Mix(shade, paper, presence);
				}
				return shade;
			});
			break;
		}

		case LookTransition::Streamers:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float zoom = 1.0f + 0.05f * force;
			const float presence = SmoothStep(0.0f, 0.12f, p) * (1.0f - SmoothStep(0.88f, 1.0f, p));
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float taper = SmoothStep(0.0f, 0.15f, u) * (1.0f - SmoothStep(0.85f, 1.0f, u));
				for (int i = 0; i < 6; i++)
				{
					float phase = i * 1.7f;
					float curve = 0.15f + 0.14f * i + 0.11f * std::sin(u * 7.0f * (0.7f + 0.1f * i) + p * 9.0f + phase);
					float width = 0.025f + 0.008f * std::sin(u * 12.0f + p * 6.0f + phase);
					float line = Pulse(v - curve, 0.0f, width);
					Shade color = FromHue((float)i / 6.0f + p * 0.5f + u * 0.2f, 0.85f, 1.0f);
					shade = shade + color * (line * taper * presence * 0.55f);
					shade = shade + white * (Pulse(v - curve, 0.0f, width * 0.25f) * taper * presence * 0.3f);
				}
				return shade;
			});
			break;
		}

		case LookTransition::FilmFlicker:
		{
			const float blend = SmoothStep(0.44f, 0.56f, p);
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float flicker = 0.12f * force * std::sin(p * 60.0f + u * 4.0f);
				float weaveX = 0.012f * force * std::sin(p * 40.0f + 1.0f);
				float weaveY = 0.015f * force * std::cos(p * 33.0f);
				float uu = u + weaveX;
				float vv = v + weaveY;
				Shade shade = Mix(a.Smooth(uu, vv), b.Smooth(uu, vv), blend);
				shade = shade * (1.0f + flicker);
				for (int i = 0; i < 3; i++)
				{
					float scratch = std::fmod(Scatter(i, (int)(p * 24.0f), 601) * 0.8f + 0.1f + 0.02f * std::sin(p * 20.0f + i) + 10.0f, 1.0f);
					shade = shade + white * (Pulse(uu, scratch, 0.004f) * force * 0.22f);
				}
				int px = (int)(u * width);
				int py = (int)(v * height);
				float grain = (Scatter(px, py, (int)(p * 48.0f) + 11) - 0.5f) * 0.28f * force * 255.0f;
				shade = shade + Shade{ grain, grain, grain };
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float vig = Pulse(std::sqrt(x * x + y * y) / maxRadius, 1.0f, 0.45f);
				return shade * (1.0f - 0.22f * force * vig);
			});
			break;
		}

		case LookTransition::DollyRoll:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float angle = 0.55f * std::sin(p * 2.0f * pi);
			const float zoom = 1.0f + 0.25f * force;
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float cosine = std::cos(angle);
				float sine = std::sin(angle);
				float rx = x * cosine - y * sine;
				float ry = x * sine + y * cosine;
				Shade shade = Mix(a.Zoomed(rx / ratio + 0.5f, ry + 0.5f, zoom, 0.0f), b.Zoomed(rx / ratio + 0.5f, ry + 0.5f, zoom, 0.0f), blend);
				return shade * (1.0f - 0.12f * force * Pulse(std::sqrt(x * x + y * y) / maxRadius, 1.0f, 0.35f));
			});
			break;
		}

		case LookTransition::MiniatureTilt:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float zoom = 1.0f + 0.06f * force;
			paint([&](float u, float v)
			{
				float edgeBlur = force * SmoothStep(0.18f, 0.45f, std::fabs(v - 0.5f));
				Shade first;
				Shade second;
				for (int i = -2; i <= 2; i++)
				{
					float dv = i * 0.02f * edgeBlur;
					first = first + a.Zoomed(u, v + dv, zoom, 0.0f);
					second = second + b.Zoomed(u, v + dv, zoom, 0.0f);
				}
				Shade shade = Mix(first * 0.2f, second * 0.2f, blend);
				return shade * (1.0f + 0.08f * force * Pulse(std::fabs(v - 0.5f), 0.0f, 0.2f));
			});
			break;
		}

		case LookTransition::LensCap:
		{
			const float blend = SmoothStep(0.45f, 0.55f, p);
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const float radius = 1.08f - 0.68f * force;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y) / maxRadius;
				float part = SmoothStep(radius + 0.012f, radius - 0.012f, r);
				Shade image = Mix(a.Smooth(u, v), b.Smooth(u, v), blend);
				Shade shade = Mix(black, image, part);
				shade = shade + Shade{ 190.0f, 210.0f, 235.0f } * (Pulse(r - radius, 0.0f, 0.02f) * 0.4f * force);
				float glint = Pulse(x + 0.12f, 0.0f, 0.05f) * Pulse(y + 0.12f, 0.0f, 0.08f) * part * force;
				return shade + white * (glint * 0.15f);
			});
			break;
		}

		case LookTransition::SplitDiopter:
		{
			const float boundary = 1.15f - 1.3f * eased;
			paint([&](float u, float v)
			{
				float band = Pulse(v - boundary, 0.0f, 0.14f);
				float warp = 1.0f + 0.18f * band;
				float uu = 0.5f + (u - 0.5f) / warp;
				float part = SmoothStep(boundary - 0.10f, boundary + 0.10f, v);
				Shade shade = Mix(a.Smooth(uu, v), b.Smooth(uu, v), part);
				shade = shade * (1.0f - 0.10f * force * Pulse(v - boundary, 0.05f, 0.05f));
				return shade + Shade{ 220.0f, 235.0f, 255.0f } * (Pulse(v - boundary, 0.0f, 0.018f) * 0.35f * force);
			});
			break;
		}

		case LookTransition::ShutterDrag:
		{
			const float blend = SmoothStep(0.38f, 0.62f, p);
			const float trailA = 0.22f * eased;
			const float trailB = 0.22f * (1.0f - eased);
			paint([&](float u, float v)
			{
				Shade first;
				Shade second;
				for (int i = 0; i < 5; i++)
				{
					float step = (i - 2) * 0.25f;
					first = first + a.Zoomed(u + step * trailA, v, 1.0f, 0.0f);
					second = second + b.Zoomed(u + step * trailB, v, 1.0f, 0.0f);
				}
				Shade shade = Mix(first * 0.2f, second * 0.2f, blend);
				return shade + Shade{ 255.0f, 230.0f, 190.0f } * (0.08f * force * Pulse(u, 0.5f, 0.4f));
			});
			break;
		}

		case LookTransition::DoubleExposure:
		{
			const float blend = SmoothStep(0.35f, 0.65f, p);
			const float zoom = 1.0f + 0.04f * force;
			paint([&](float u, float v)
			{
				Shade first = a.Zoomed(u, v, zoom, 0.0f);
				Shade second = b.Zoomed(u, v, zoom, 0.0f);
				Shade base = Mix(first, second, blend);
				Shade screen = { 255.0f - (255.0f - first.red) * (255.0f - second.red) / 255.0f, 255.0f - (255.0f - first.green) * (255.0f - second.green) / 255.0f, 255.0f - (255.0f - first.blue) * (255.0f - second.blue) / 255.0f };
				return Mix(base, screen, 0.8f * force);
			});
			break;
		}

		case LookTransition::FeatherWipe:
		{
			const float edge = -0.4f + 1.8f * eased;
			paint([&](float u, float v)
			{
				float coord = u + 0.04f * std::sin(v * 12.0f + p * 3.0f);
				float part = SmoothStep(edge + 0.25f, edge - 0.25f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float band = Pulse(coord - edge, 0.0f, 0.22f);
				float feathers = 0.5f + 0.5f * std::sin(v * 60.0f + u * 20.0f + p * 8.0f);
				return shade + Shade{ 255.0f, 245.0f, 230.0f } * (band * feathers * 0.10f * force);
			});
			break;
		}

		case LookTransition::NeonTrail:
		{
			const float edge = -0.35f + 1.7f * eased;
			paint([&](float u, float v)
			{
				float coord = u + 0.12f * std::sin(v * 3.0f * pi + p * 6.0f);
				float part = SmoothStep(edge + 0.012f, edge - 0.012f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = coord - edge;
				float glow = Pulse(delta, 0.0f, 0.07f);
				float core = Pulse(delta, 0.0f, 0.015f);
				Shade neon = Mix(FromHue(0.55f), FromHue(0.88f), v);
				return shade + neon * (glow * 0.45f * force) + white * (core * 0.6f * force);
			});
			break;
		}

		case LookTransition::KaleidoFold:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float fold = force;
			const float turn = 0.35f * force;
			const float sector = 2.0f * pi / 6.0f;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float r = std::sqrt(x * x + y * y);
				float angle = std::atan2(y, x);
				auto folded = [&](const Picture& picture, float rotation)
				{
					float base = angle + rotation;
					float local = std::fmod(base, sector);
					if (local < 0.0f)
						local += sector;
					float mirror = base - local + (sector * 0.5f - std::fabs(local - sector * 0.5f));
					float finalAngle = base + (mirror - base) * fold;
					float radius = r * (1.0f - 0.25f * fold);
					return picture.Smooth(std::cos(finalAngle) * radius / ratio + 0.5f, std::sin(finalAngle) * radius + 0.5f);
				};
				Shade shade = Mix(folded(a, turn), folded(b, -turn), blend);
				float local = std::fmod(angle + p * 2.0f, sector);
				if (local < 0.0f)
					local += sector;
				float wedge = Pulse(local, 0.0f, 0.06f) + Pulse(local, sector, 0.06f);
				return shade + Shade{ 255.0f, 220.0f, 180.0f } * (wedge * 0.18f * force);
			});
			break;
		}

		case LookTransition::BokehBloom:
		{
			const float blend = SmoothStep(0.4f, 0.6f, p);
			const float zoom = 1.0f + 0.08f * force;
			const float presence = SmoothStep(0.0f, 0.12f, p) * (1.0f - SmoothStep(0.88f, 1.0f, p));
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Zoomed(u, v, zoom, 0.0f), b.Zoomed(u, v, zoom, 0.0f), blend);
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				for (int i = 0; i < 10; i++)
				{
					float angle = i * 2.399963f + 0.4f * std::sin(p * 3.0f + i);
					float distance = (0.08f + 0.28f * Scatter(i, 0, 611)) * eased;
					float cx = std::cos(angle) * distance;
					float cy = std::sin(angle) * distance;
					float radius = 0.06f + 0.07f * Scatter(i, 1, 613);
					float dx = x - cx;
					float dy = y - cy;
					float d = std::sqrt(dx * dx + dy * dy);
					float body = SmoothStep(radius, radius * 0.75f, d);
					float rim = Pulse(d, radius, radius * 0.12f);
					float alpha = (body * 0.18f + rim * 0.35f) * presence * force;
					Shade color = FromHue(Scatter(i, 2, 615) * 0.7f + 0.05f + p * 0.2f, 0.55f, 1.0f);
					shade = Mix(shade, color, Clamp01(alpha));
					shade = shade + color * (body * 0.08f * presence * force);
				}
				return shade;
			});
			break;
		}

		case LookTransition::GhostEcho:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float echo = 0.22f * force;
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), blend);
				for (int i = 1; i <= 3; i++)
				{
					float shift = i * 0.07f;
					float weight = echo * (1.0f - i * 0.22f);
					Shade ghostA = Mix(a.Smooth(u - shift, v), Shade{ 120.0f, 220.0f, 255.0f }, 0.45f);
					Shade ghostB = Mix(b.Smooth(u + shift, v), Shade{ 255.0f, 140.0f, 210.0f }, 0.45f);
					shade = Mix(shade, ghostA, weight);
					shade = Mix(shade, ghostB, weight);
				}
				return shade;
			});
			break;
		}

		case LookTransition::GlowWipe:
		{
			const float edge = -0.3f + 1.6f * eased;
			paint([&](float u, float v)
			{
				float coord = u + 0.05f * std::sin(v * 9.0f + p * 3.0f);
				float part = SmoothStep(edge + 0.02f, edge - 0.02f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = coord - edge;
				float glow = Pulse(delta, 0.0f, 0.11f);
				float core = Pulse(delta, 0.0f, 0.02f);
				Shade warm = Mix(Shade{ 255.0f, 160.0f, 60.0f }, Shade{ 255.0f, 240.0f, 200.0f }, core);
				shade = shade * (1.0f - 0.15f * force * Pulse(delta, 0.08f, 0.05f));
				return shade + warm * (glow * 0.4f * force) + white * (core * 0.55f * force);
			});
			break;
		}

		case LookTransition::RibbonTwist:
		{
			const float edge = -0.35f + 1.7f * eased;
			paint([&](float u, float v)
			{
				float twist = v * 2.0f * pi + p * 4.0f;
				float coord = u + 0.10f * std::sin(twist);
				float part = SmoothStep(edge + 0.03f, edge - 0.03f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = coord - edge;
				float ribbon = Pulse(delta, 0.0f, 0.09f) * force;
				float side = 0.5f + 0.5f * std::sin(v * 6.0f * pi + p * 3.0f);
				Shade ribbonColor = Mix(FromHue(0.08f + 0.25f * v + p * 0.3f), FromHue(0.55f + 0.2f * v), side);
				shade = shade * (1.0f - 0.12f * force * Pulse(delta, 0.06f, 0.04f));
				return shade + ribbonColor * (ribbon * 0.35f) + white * (Pulse(delta, 0.0f, 0.02f) * 0.25f * force);
			});
			break;
		}

		/* The hundred fifty bonus transitions, grouped in fifteen families. */
		case LookTransition::AmberWipe: PaintBonusTransition(0, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaWipe: PaintBonusTransition(0, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralWipe: PaintBonusTransition(0, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldWipe: PaintBonusTransition(0, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoWipe: PaintBonusTransition(0, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacWipe: PaintBonusTransition(0, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaWipe: PaintBonusTransition(0, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalWipe: PaintBonusTransition(0, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyWipe: PaintBonusTransition(0, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletWipe: PaintBonusTransition(0, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberSlide: PaintBonusTransition(1, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaSlide: PaintBonusTransition(1, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralSlide: PaintBonusTransition(1, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldSlide: PaintBonusTransition(1, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoSlide: PaintBonusTransition(1, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacSlide: PaintBonusTransition(1, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaSlide: PaintBonusTransition(1, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalSlide: PaintBonusTransition(1, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubySlide: PaintBonusTransition(1, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletSlide: PaintBonusTransition(1, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberZoom: PaintBonusTransition(2, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaZoom: PaintBonusTransition(2, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralZoom: PaintBonusTransition(2, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldZoom: PaintBonusTransition(2, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoZoom: PaintBonusTransition(2, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacZoom: PaintBonusTransition(2, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaZoom: PaintBonusTransition(2, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalZoom: PaintBonusTransition(2, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyZoom: PaintBonusTransition(2, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletZoom: PaintBonusTransition(2, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberSpin: PaintBonusTransition(3, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaSpin: PaintBonusTransition(3, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralSpin: PaintBonusTransition(3, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldSpin: PaintBonusTransition(3, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoSpin: PaintBonusTransition(3, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacSpin: PaintBonusTransition(3, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaSpin: PaintBonusTransition(3, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalSpin: PaintBonusTransition(3, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubySpin: PaintBonusTransition(3, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletSpin: PaintBonusTransition(3, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberFlip: PaintBonusTransition(4, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaFlip: PaintBonusTransition(4, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralFlip: PaintBonusTransition(4, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldFlip: PaintBonusTransition(4, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoFlip: PaintBonusTransition(4, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacFlip: PaintBonusTransition(4, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaFlip: PaintBonusTransition(4, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalFlip: PaintBonusTransition(4, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyFlip: PaintBonusTransition(4, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletFlip: PaintBonusTransition(4, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberFold: PaintBonusTransition(5, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaFold: PaintBonusTransition(5, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralFold: PaintBonusTransition(5, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldFold: PaintBonusTransition(5, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoFold: PaintBonusTransition(5, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacFold: PaintBonusTransition(5, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaFold: PaintBonusTransition(5, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalFold: PaintBonusTransition(5, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyFold: PaintBonusTransition(5, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletFold: PaintBonusTransition(5, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberBlur: PaintBonusTransition(6, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaBlur: PaintBonusTransition(6, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralBlur: PaintBonusTransition(6, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldBlur: PaintBonusTransition(6, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoBlur: PaintBonusTransition(6, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacBlur: PaintBonusTransition(6, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaBlur: PaintBonusTransition(6, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalBlur: PaintBonusTransition(6, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyBlur: PaintBonusTransition(6, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletBlur: PaintBonusTransition(6, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberBeam: PaintBonusTransition(7, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaBeam: PaintBonusTransition(7, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralBeam: PaintBonusTransition(7, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldBeam: PaintBonusTransition(7, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoBeam: PaintBonusTransition(7, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacBeam: PaintBonusTransition(7, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaBeam: PaintBonusTransition(7, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalBeam: PaintBonusTransition(7, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyBeam: PaintBonusTransition(7, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletBeam: PaintBonusTransition(7, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberWave: PaintBonusTransition(8, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaWave: PaintBonusTransition(8, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralWave: PaintBonusTransition(8, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldWave: PaintBonusTransition(8, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoWave: PaintBonusTransition(8, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacWave: PaintBonusTransition(8, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaWave: PaintBonusTransition(8, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalWave: PaintBonusTransition(8, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyWave: PaintBonusTransition(8, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletWave: PaintBonusTransition(8, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberTiles: PaintBonusTransition(9, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaTiles: PaintBonusTransition(9, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralTiles: PaintBonusTransition(9, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldTiles: PaintBonusTransition(9, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoTiles: PaintBonusTransition(9, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacTiles: PaintBonusTransition(9, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaTiles: PaintBonusTransition(9, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalTiles: PaintBonusTransition(9, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyTiles: PaintBonusTransition(9, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletTiles: PaintBonusTransition(9, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberGlitch: PaintBonusTransition(10, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaGlitch: PaintBonusTransition(10, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralGlitch: PaintBonusTransition(10, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldGlitch: PaintBonusTransition(10, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoGlitch: PaintBonusTransition(10, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacGlitch: PaintBonusTransition(10, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaGlitch: PaintBonusTransition(10, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalGlitch: PaintBonusTransition(10, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyGlitch: PaintBonusTransition(10, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletGlitch: PaintBonusTransition(10, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberBurst: PaintBonusTransition(11, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaBurst: PaintBonusTransition(11, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralBurst: PaintBonusTransition(11, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldBurst: PaintBonusTransition(11, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoBurst: PaintBonusTransition(11, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacBurst: PaintBonusTransition(11, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaBurst: PaintBonusTransition(11, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalBurst: PaintBonusTransition(11, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyBurst: PaintBonusTransition(11, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletBurst: PaintBonusTransition(11, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberBloom: PaintBonusTransition(12, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaBloom: PaintBonusTransition(12, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralBloom: PaintBonusTransition(12, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldBloom: PaintBonusTransition(12, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoBloom: PaintBonusTransition(12, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacBloom: PaintBonusTransition(12, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaBloom: PaintBonusTransition(12, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalBloom: PaintBonusTransition(12, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyBloom: PaintBonusTransition(12, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletBloom: PaintBonusTransition(12, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberDrift: PaintBonusTransition(13, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaDrift: PaintBonusTransition(13, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralDrift: PaintBonusTransition(13, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldDrift: PaintBonusTransition(13, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoDrift: PaintBonusTransition(13, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacDrift: PaintBonusTransition(13, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaDrift: PaintBonusTransition(13, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalDrift: PaintBonusTransition(13, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyDrift: PaintBonusTransition(13, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletDrift: PaintBonusTransition(13, 9, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AmberPrism: PaintBonusTransition(14, 0, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::AquaPrism: PaintBonusTransition(14, 1, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::CoralPrism: PaintBonusTransition(14, 2, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::EmeraldPrism: PaintBonusTransition(14, 3, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::IndigoPrism: PaintBonusTransition(14, 4, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::LilacPrism: PaintBonusTransition(14, 5, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::MagentaPrism: PaintBonusTransition(14, 6, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::OpalPrism: PaintBonusTransition(14, 7, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::RubyPrism: PaintBonusTransition(14, 8, p, eased, force, ratio, a, b, width, height, target); break;
		case LookTransition::VioletPrism: PaintBonusTransition(14, 9, p, eased, force, ratio, a, b, width, height, target); break;

		/* ---------- Modern transitions ---------- */

		case LookTransition::LiquidGlass:
		{
			const float edge = -0.45f + 1.9f * eased;
			paint([&](float u, float v)
			{
				float coord = u + 0.35f * (v - 0.5f);
				float delta = coord - edge;
				float part = SmoothStep(0.12f, -0.12f, delta);
				float bend = 0.05f * force * Pulse(delta, 0.0f, 0.20f);
				float warp = std::sin(v * 14.0f + p * 5.0f) * bend;
				Shade first = a.Smooth(u + warp * 0.45f, v + warp * 0.35f);
				Shade second = b.Smooth(u - warp, v + warp * 0.6f);
				Shade shade = Mix(first, second, part);
				float glow = Pulse(delta, 0.0f, 0.055f) * force;
				float shadeEdge = Pulse(delta, 0.075f, 0.055f) * force;
				shade = shade * (1.0f - 0.14f * shadeEdge);
				return shade + Mix(Shade{ 170.0f, 225.0f, 255.0f }, white, Pulse(delta, 0.0f, 0.02f)) * (glow * 0.38f);
			});
			break;
		}

		case LookTransition::LumaWipe:
		{
			const float threshold = 1.15f - 1.3f * eased;
			paint([&](float u, float v)
			{
				Shade first = a.Smooth(u, v);
				Shade second = b.Smooth(u, v);
				float score = 0.35f * (GetLight(first) / 255.0f) + 0.25f * (GetLight(second) / 255.0f) + 0.40f * u;
				float part = SmoothStep(threshold - 0.06f, threshold + 0.06f, score);
				Shade shade = Mix(first, second, part);
				float edge = Pulse(score - threshold, 0.0f, 0.07f) * force;
				shade = shade * (1.0f - 0.10f * edge);
				return shade + Mix(Shade{ 255.0f, 190.0f, 90.0f }, white, Pulse(score - threshold, 0.0f, 0.025f)) * (edge * 0.42f);
			});
			break;
		}

		case LookTransition::EchoTrail:
		{
			const float blend = SmoothStep(0.25f, 0.75f, p);
			paint([&](float u, float v)
			{
				Shade shade = Mix(a.Smooth(u + 0.10f * eased, v), b.Smooth(u - 0.10f * (1.0f - eased), v), blend);
				for (int i = 1; i <= 4; i++)
				{
					float shift = i * 0.06f * eased;
					float weight = 0.26f * force * (1.0f - i * 0.18f);
					Shade ghostA = Mix(a.Smooth(u + shift, v), Shade{ 110.0f, 220.0f, 255.0f }, 0.35f);
					Shade ghostB = Mix(b.Smooth(u - shift, v), Shade{ 255.0f, 130.0f, 205.0f }, 0.35f);
					shade = Mix(shade, ghostA, weight * (1.0f - blend * 0.4f));
					shade = Mix(shade, ghostB, weight * (0.6f + blend * 0.4f));
				}
				return shade;
			});
			break;
		}

		case LookTransition::ZoomGlitch:
		{
			const float blend = SmoothStep(0.42f, 0.58f, p);
			const float zoom = 1.0f + 0.10f * force;
			const int moment = (int)(p * 10.0f);
			paint([&](float u, float v)
			{
				int slice = std::min(13, (int)(v * 14.0f));
				float shift = (Scatter(slice, moment, 701) - 0.5f) * 0.16f * force;
				float split = 0.020f * force;
				float sampleU = (u - 0.5f) / zoom + 0.5f + shift;
				float sampleV = (v - 0.5f) / zoom + 0.5f;
				Shade first = { a.Smooth(sampleU + split, sampleV).red, a.Smooth(sampleU, sampleV).green, a.Smooth(sampleU - split, sampleV).blue };
				Shade second = { b.Smooth(sampleU + split, sampleV).red, b.Smooth(sampleU, sampleV).green, b.Smooth(sampleU - split, sampleV).blue };
				Shade shade = Mix(first, second, blend);
				float jump = Pulse(Scatter(slice, moment, 703), 0.5f, 0.10f) * force;
				return shade + white * (jump * 0.10f);
			});
			break;
		}

		case LookTransition::PrismCurtain:
		{
			const int strips = 9;
			paint([&](float u, float v)
			{
				float position = u * strips;
				int strip = std::min(strips - 1, (int)position);
				float lx = position - strip;
				float phase = Clamp01(eased * 1.4f - 0.2f - (strip / (float)(strips - 1)) * 0.12f);
				float width = std::max(0.03f, std::fabs(std::cos(phase * pi)));
				float sx = (lx - 0.5f) / width + 0.5f;
				bool isFront = phase < 0.5f;
				bool isInside = sx >= 0.0f && sx <= 1.0f;
				Shade shade;
				if (isInside)
				{
					float sampleU = (strip + sx) / strips;
					float sampleV = v + 0.03f * std::sin(sampleU * 9.0f + p * 4.0f) * force;
					shade = (isFront ? a : b).Smooth(sampleU, sampleV);
				}
				else
					shade = (isFront ? b : a).Smooth((strip + lx) / strips, v);
				float prism = (1.0f - width) * force;
				Shade color = FromHue(0.50f + 0.35f * (strip / (float)(strips - 1)) + 0.18f * v + 0.12f * p, 0.75f, 1.0f);
				shade = shade * (0.80f + 0.20f * width);
				return shade + color * (prism * 0.32f) + white * (Pulse(lx, 0.5f, 0.03f) * prism * 0.16f);
			});
			break;
		}

		case LookTransition::KineticPush:
		{
			const float seamEdge = -0.10f + 1.20f * eased;
			paint([&](float u, float v)
			{
				float seam = u * 0.60f + v * 0.40f;
				float part = SmoothStep(seamEdge + 0.04f, seamEdge - 0.04f, seam);
				float move = 0.35f * eased;
				float skew = 0.10f * force;
				float smear = 0.035f * force;
				Shade first;
				Shade second;
				for (int i = 0; i < 3; i++)
				{
					float offset = (i - 1) * smear;
					first = first + a.Smooth(u + move + skew * (v - 0.5f) + offset, v + move + offset);
					second = second + b.Smooth(u - (1.0f - eased) * 0.35f - skew * (v - 0.5f) + offset, v - (1.0f - eased) * 0.35f + offset);
				}
				first = first * (1.0f / 3.0f);
				second = second * (1.0f / 3.0f);
				Shade shade = Mix(first, second, part);
				float line = Pulse(seam - seamEdge, 0.0f, 0.05f) * force;
				return shade + Mix(Shade{ 255.0f, 170.0f, 90.0f }, Shade{ 110.0f, 220.0f, 255.0f }, v) * (line * 0.25f);
			});
			break;
		}

		case LookTransition::DreamDissolve:
		{
			const float blend = SmoothStep(0.15f, 0.85f, p);
			paint([&](float u, float v)
			{
				float x = u - 0.5f;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) + 0.15f;
				float wave = 0.035f * force * std::sin(distance * 22.0f - p * 7.0f);
				float movedU = u + x / distance * wave;
				float movedV = v + y / distance * wave;
				float soft = 0.010f * force;
				Shade first = (a.Smooth(movedU, movedV) + a.Smooth(movedU + soft, movedV) + a.Smooth(movedU, movedV + soft)) * (1.0f / 3.0f);
				Shade second = (b.Smooth(movedU, movedV) + b.Smooth(movedU + soft, movedV) + b.Smooth(movedU, movedV + soft)) * (1.0f / 3.0f);
				Shade shade = Mix(first, second, blend);
				Shade glow = Mix(a.Smooth(u, v), b.Smooth(u, v), blend);
				float center = Pulse(distance, 0.15f, 0.45f) * force;
				return shade + glow * (0.10f * force) + Mix(Shade{ 255.0f, 220.0f, 245.0f }, Shade{ 190.0f, 230.0f, 255.0f }, u) * (center * 0.10f);
			});
			break;
		}

		case LookTransition::InkBloom:
		{
			const float threshold = -0.55f + 1.75f * eased;
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / maxRadius;
				float cloud = Cloud(u * 6.0f + 3.0f, v * 6.0f + p * 1.5f) * 0.55f + Cloud(u * 15.0f - p * 2.0f, v * 15.0f + 4.0f) * 0.30f + Cloud(u * 3.0f + 7.0f, v * 3.0f - p) * 0.15f;
				float field = distance - cloud * 0.35f;
				float part = SmoothStep(threshold + 0.07f, threshold - 0.07f, field);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float edge = Pulse(field - threshold, 0.0f, 0.06f) * force;
				Shade sheen = FromHue(0.55f + 0.25f * cloud + 0.20f * p, 0.75f, 1.0f);
				shade = shade * (1.0f - 0.30f * edge) + sheen * (edge * 0.20f);
				return shade;
			});
			break;
		}

		case LookTransition::LightSpeed:
		{
			const float blend = SmoothStep(0.30f, 0.70f, p);
			paint([&](float u, float v)
			{
				float zoomA = 1.0f + 0.45f * eased;
				float zoomB = 1.0f + 0.45f * (1.0f - eased);
				float blur = 0.08f * force;
				Shade first = a.Zoomed(u, v, zoomA, blur);
				Shade second = b.Zoomed(u, v, zoomB, blur);
				Shade shade = Mix(first, second, blend);
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / (0.5f * std::sqrt(ratio * ratio + 1.0f));
				float angle = std::atan2(y, x);
				float rays = std::pow(std::fabs(std::sin(angle * 22.0f + distance * 9.0f - p * 5.0f)), 10.0f) * distance * force;
				return shade + Shade{ 150.0f, 215.0f, 255.0f } * (rays * 0.28f);
			});
			break;
		}

		case LookTransition::PixelMelt:
		{
			const int columns = 18;
			paint([&](float u, float v)
			{
				int column = std::min(columns - 1, (int)(u * columns));
				float localU = u * columns - column;
				float start = Scatter(column, 0, 711) * 0.25f;
				float t = Clamp01((eased - start) / 0.75f);
				float front = -0.15f + 1.35f * t;
				float part = SmoothStep(front + 0.035f, front - 0.035f, v);
				float sway = 0.012f * std::sin(v * 26.0f + column * 1.7f + p * 5.0f) * force;
				Shade first = a.Smooth(u + sway, v - 0.45f * t);
				Shade second = b.Smooth(u + sway * 0.5f, v + 0.08f * (1.0f - t));
				Shade shade = Mix(first, second, part);
				float drip = Pulse(v - front, 0.0f, 0.055f) * force;
				shade = shade * (1.0f - 0.10f * force * std::max(Pulse(localU, 0.0f, 0.04f), Pulse(localU, 1.0f, 0.04f)));
				return shade + Mix(Shade{ 255.0f, 190.0f, 100.0f }, Shade{ 160.0f, 230.0f, 255.0f }, 0.5f + 0.5f * std::sin(v * 9.0f + column)) * (drip * 0.30f) + white * (Pulse(v - front, 0.0f, 0.018f) * 0.20f * force);
			});
			break;
		}

		case LookTransition::CrystalWipe:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			const int sectors = 14;
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / maxRadius;
				float angle = std::atan2(y, x) + pi;
				float sectorPosition = angle / (2.0f * pi) * sectors;
				int sector = std::min(sectors - 1, (int)sectorPosition);
				float local = sectorPosition - sector;
				float reach = eased * 1.35f - 0.20f + 0.15f * Scatter(sector, 0, 731);
				reach += 0.06f * (0.5f - std::fabs(local - 0.5f) * 2.0f) * force;
				float part = SmoothStep(reach + 0.012f, reach - 0.012f, distance);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float edge = Pulse(distance - reach, 0.0f, 0.045f) * force;
				float seam = std::max(Pulse(local, 0.0f, 0.035f), Pulse(local, 1.0f, 0.035f)) * SmoothStep(0.02f, 0.12f, distance) * force;
				Shade color = FromHue(0.50f + 0.30f * Scatter(sector, 1, 733) + 0.20f * p, 0.72f, 1.0f);
				shade = shade * (1.0f - 0.10f * seam) * (1.0f + 0.05f * force * part * (local - 0.5f) * 2.0f);
				return shade + color * (edge * 0.34f) + white * (Pulse(distance - reach, 0.0f, 0.015f) * 0.22f * force);
			});
			break;
		}

		case LookTransition::NeonOrbit:
		{
			const float maxRadius = 0.5f * std::sqrt(ratio * ratio + 1.0f);
			paint([&](float u, float v)
			{
				float x = (u - 0.5f) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / maxRadius;
				float angle = std::atan2(y, x);
				float radius = -0.10f + 1.25f * eased + 0.035f * std::sin(angle * 3.0f + p * 6.0f);
				float part = SmoothStep(radius + 0.015f, radius - 0.015f, distance);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float delta = distance - radius;
				float glow = Pulse(delta, 0.0f, 0.075f) * force;
				float core = Pulse(delta, 0.0f, 0.018f) * force;
				Shade neon = FromHue(0.52f + 0.18f * std::sin(p * 4.0f + angle * 2.0f), 0.85f, 1.0f);
				float orbitAngle = p * 4.0f * pi + 0.5f;
				float around = std::remainder(angle - orbitAngle, 2.0f * pi);
				float comet = Pulse(around, 0.0f, 0.42f) * Pulse(delta, 0.0f, 0.06f) * force;
				shade = shade * (1.0f - 0.08f * glow);
				return shade + neon * (glow * 0.42f) + white * (core * 0.36f + comet * 0.35f);
			});
			break;
		}

		case LookTransition::FocusSplit:
		{
			const float seam = -0.15f + 1.30f * eased;
			paint([&](float u, float v)
			{
				float part = SmoothStep(seam + 0.035f, seam - 0.035f, u);
				float focus = Pulse(u - seam, 0.0f, 0.14f) * force;
				float offset = 0.045f * focus;
				Shade first = (a.Smooth(u + offset, v + 0.03f * eased) + a.Smooth(u - offset, v + 0.03f * eased) + a.Smooth(u, v + 0.03f * eased)) * (1.0f / 3.0f);
				Shade second = (b.Smooth(u + offset, v - 0.03f * (1.0f - eased)) + b.Smooth(u - offset, v - 0.03f * (1.0f - eased)) + b.Smooth(u, v - 0.03f * (1.0f - eased))) * (1.0f / 3.0f);
				Shade shade = Mix(first, second, part);
				float glow = Pulse(u - seam, 0.0f, 0.09f) * force;
				float line = Pulse(u - seam, 0.0f, 0.022f) * force;
				shade = shade * (1.0f - 0.12f * force * Pulse(u - seam - 0.055f, 0.0f, 0.035f));
				return shade + Mix(Shade{ 120.0f, 225.0f, 255.0f }, white, Pulse(u - seam, 0.0f, 0.02f)) * (glow * 0.25f + line * 0.45f);
			});
			break;
		}

		case LookTransition::CometSweep:
		{
			const float head = -0.20f + 1.40f * eased;
			paint([&](float u, float v)
			{
				float coord = (u + v) * 0.5f;
				float part = SmoothStep(head + 0.05f, head - 0.05f, coord);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float dx = u - head;
				float dy = v - head;
				float along = -(dx + dy) * 0.7071f;
				float perpendicular = (dx - dy) * 0.7071f;
				float tail = along > -0.03f ? std::exp(-perpendicular * perpendicular / (0.0012f + 0.0045f * std::max(0.0f, along))) * std::exp(-std::max(0.0f, along) * 6.5f) : 0.0f;
				float core = std::exp(-(dx * dx + dy * dy) / 0.0010f);
				float glow = (tail * 0.55f + core * 0.9f) * force;
				Shade cometColor = Mix(Shade{ 255.0f, 170.0f, 80.0f }, Shade{ 170.0f, 230.0f, 255.0f }, Pulse(along, 0.0f, 0.25f));
				shade = shade * (1.0f - 0.08f * force * std::exp(-std::fabs(perpendicular) * 30.0f));
				return shade + cometColor * (glow * 0.45f) + white * (core * force * 0.5f);
			});
			break;
		}

		case LookTransition::SoftGlitch:
		{
			const float blend = SmoothStep(0.38f, 0.62f, p);
			const int moment = (int)(p * 8.0f);
			const int columns = 14;
			const int rows = 10;
			paint([&](float u, float v)
			{
				int column = std::min(columns - 1, (int)(u * columns));
				int row = std::min(rows - 1, (int)(v * rows));
				float shiftX = (Scatter(column, row, moment + 751) - 0.5f) * 0.075f * force;
				float shiftY = (Scatter(column, row, moment + 753) - 0.5f) * 0.045f * force;
				float split = 0.016f * force * (0.4f + 0.6f * Scatter(column, row, moment + 755));
				float sampleU = u + shiftX;
				float sampleV = v + shiftY;
				Shade first = { a.Smooth(sampleU + split, sampleV).red, a.Smooth(sampleU, sampleV).green, a.Smooth(sampleU - split, sampleV).blue };
				Shade second = { b.Smooth(sampleU + split, sampleV).red, b.Smooth(sampleU, sampleV).green, b.Smooth(sampleU - split, sampleV).blue };
				Shade shade = Mix(first, second, blend);
				float scan = 0.5f + 0.5f * std::sin(v * 150.0f + p * 22.0f);
				shade = shade * (1.0f + 0.045f * force * scan);
				float blockX = u * columns - column;
				float blockY = v * rows - row;
				float seam = std::max(Pulse(blockX, 0.0f, 0.03f) + Pulse(blockX, 1.0f, 0.03f), Pulse(blockY, 0.0f, 0.03f) + Pulse(blockY, 1.0f, 0.03f));
				return shade * (1.0f - 0.05f * force * seam);
			});
			break;
		}

		case LookTransition::EchoZoom:
		{
			const float blend = SmoothStep(0.30f, 0.70f, p);
			paint([&](float u, float v)
			{
				float zoomA = 1.0f + 0.45f * eased;
				float zoomB = 1.0f - 0.35f * (1.0f - eased);
				Shade first = a.Smooth((u - 0.5f) / zoomA + 0.5f, (v - 0.5f) / zoomA + 0.5f);
				Shade second = b.Smooth((u - 0.5f) / zoomB + 0.5f, (v - 0.5f) / zoomB + 0.5f);
				Shade shade = Mix(first, second, blend);
				for (int i = 1; i <= 3; i++)
				{
					float zoom = 1.0f - i * 0.10f * force;
					float weight = 0.20f * force * (1.0f - i * 0.18f);
					float sampleU = (u - 0.5f) / zoom + 0.5f;
					float sampleV = (v - 0.5f) / zoom + 0.5f;
					Shade echoA = Mix(a.Smooth(sampleU, sampleV), Shade{ 120.0f, 215.0f, 255.0f }, 0.30f);
					Shade echoB = Mix(b.Smooth(sampleU, sampleV), Shade{ 255.0f, 150.0f, 210.0f }, 0.30f);
					shade = Mix(shade, echoA, weight * (1.0f - blend * 0.5f));
					shade = Mix(shade, echoB, weight * (0.5f + blend * 0.5f));
				}
				return shade;
			});
			break;
		}

		case LookTransition::PrismSlice:
		{
			const int slices = 10;
			paint([&](float u, float v)
			{
				float coord = (u * 0.7f + v * 0.3f) * slices;
				int slice = std::min(slices - 1, (int)coord);
				float local = coord - slice;
				float threshold = 0.12f + 0.76f * Scatter(slice, 0, 761);
				float part = SmoothStep(threshold - 0.08f, threshold + 0.08f, eased);
				float slide = 0.07f * force * (Scatter(slice, 0, 763) - 0.5f) * part * (1.0f - part) * 4.0f;
				float spread = 0.020f * force * (0.4f + 0.6f * part);
				float sampleU = u + slide;
				float sampleV = v - slide * 0.6f;
				Shade first = { a.Smooth(sampleU + spread, sampleV).red, a.Smooth(sampleU, sampleV).green, a.Smooth(sampleU - spread, sampleV).blue };
				Shade second = { b.Smooth(sampleU + spread, sampleV).red, b.Smooth(sampleU, sampleV).green, b.Smooth(sampleU - spread, sampleV).blue };
				Shade shade = Mix(first, second, part);
				float seam = std::max(Pulse(local, 0.0f, 0.035f), Pulse(local, 1.0f, 0.035f)) * force;
				Shade color = FromHue(0.52f + 0.35f * Scatter(slice, 0, 765) + 0.15f * p, 0.80f, 1.0f);
				shade = shade * (1.0f - 0.12f * seam);
				return shade + color * (seam * 0.28f) + white * (Pulse(local, 0.5f, 0.015f) * force * 0.05f);
			});
			break;
		}

		case LookTransition::HoloScan:
		{
			const float beam = -0.10f + 1.20f * eased;
			paint([&](float u, float v)
			{
				float part = SmoothStep(beam + 0.035f, beam - 0.035f, v);
				float spread = 0.020f * force * (0.3f + 0.7f * part);
				Shade second = { b.Smooth(u + spread, v).red, b.Smooth(u, v).green, b.Smooth(u - spread, v).blue };
				Shade shade = Mix(a.Smooth(u, v), second, part);
				float scan = 0.5f + 0.5f * std::sin(v * 110.0f + p * 35.0f);
				shade = shade * (1.0f - 0.05f * force * scan + 0.06f * force * scan * part);
				float glow = Pulse(v - beam, 0.0f, 0.055f) * force;
				float line = Pulse(v - beam, 0.0f, 0.014f) * force;
				shade = shade * (1.0f - 0.10f * force * Pulse(v - beam - 0.055f, 0.0f, 0.04f));
				return shade + Shade{ 110.0f, 235.0f, 255.0f } * (glow * 0.42f) + white * (line * 0.42f);
			});
			break;
		}

		case LookTransition::Starfall:
		{
			const float edge = -0.15f + 1.30f * eased;
			paint([&](float u, float v)
			{
				float wave = 0.06f * std::sin(u * 9.0f + p * 3.0f) + 0.03f * std::sin(u * 23.0f - p * 5.0f);
				float front = edge + wave;
				float part = SmoothStep(front + 0.04f, front - 0.04f, v);
				Shade shade = Mix(a.Smooth(u, v), b.Smooth(u, v), part);
				float glow = 0.0f;
				for (int i = 0; i < 12; i++)
				{
					float starX = Scatter(i, 0, 771);
					float speed = 0.65f + 0.75f * Scatter(i, 1, 773);
					float starY = std::fmod(eased * speed + Scatter(i, 2, 775), 1.0f);
					float dx = (u - starX) * ratio;
					float dy = starY - v;
					float head = std::exp(-(dx * dx + dy * dy) / 0.0006f);
					float tail = dy > 0.0f ? std::exp(-dx * dx / 0.0005f) * std::exp(-dy * 5.0f) : 0.0f;
					glow += head + tail * 0.55f;
				}
				glow *= force * 0.35f;
				float edgeGlow = Pulse(v - front, 0.0f, 0.055f) * force;
				return shade + Shade{ 255.0f, 235.0f, 190.0f } * (glow + edgeGlow * 0.25f) + white * (Pulse(v - front, 0.0f, 0.015f) * 0.20f * force);
			});
			break;
		}

		case LookTransition::GlassLens:
		{
			const float lens = -0.02f + 1.27f * eased;
			const float soft = 1.5f / height;
			paint([&](float u, float v)
			{
				float centerX = 0.5f + 0.04f * std::sin(p * pi);
				float x = (u - centerX) * ratio;
				float y = v - 0.5f;
				float distance = std::sqrt(x * x + y * y) / (0.5f * std::sqrt(ratio * ratio + 1.0f));
				float part = SmoothStep(lens + soft, lens - soft, distance);
				float zoom = 1.0f - 0.22f * force;
				float sampleU = centerX + (u - centerX) * zoom;
				float sampleV = 0.5f + (v - 0.5f) * zoom;
				float fringe = 0.025f * force * Pulse(distance - lens, 0.0f, 0.10f);
				Shade lensB = { b.Smooth(sampleU + fringe, sampleV).red, b.Smooth(sampleU, sampleV).green, b.Smooth(sampleU - fringe, sampleV).blue };
				Shade shade = Mix(a.Smooth(u, v), lensB, part);
				float rim = Pulse(distance - lens, 0.0f, 0.035f) * force;
				float innerShadow = Pulse(distance - lens, -0.045f, 0.035f) * force;
				shade = shade * (1.0f - 0.16f * innerShadow);
				Shade rimColor = Mix(Shade{ 120.0f, 225.0f, 255.0f }, white, Pulse(distance - lens, 0.0f, 0.012f));
				return shade + rimColor * (rim * 0.45f) + white * (Pulse(distance - lens, 0.0f, 0.012f) * 0.25f * force);
			});
			break;
		}

		/* EXTRA_CASES */

		default:
			paint([&](float u, float v) { return Mix(a.At(u, v), b.At(u, v), p); });
			break;
	}
}
