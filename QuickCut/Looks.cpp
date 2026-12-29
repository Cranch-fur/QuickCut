#include "Looks.h"
#include "ClipRenderer.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iterator>

#include "LookPainter.h"
#include "TrendTransitions.h"






namespace QuickCut
{
	struct LookFilterInfo
	{
		const wchar_t* name;
		ColorMatrix matrix;
		int category; // An index of GetLookFilterCategories.
	};

	static ColorMatrix GetBonusTint(int variant)
	{
		static const float tints[10][3] =
		{
			{ 1.12f, 1.02f, 0.86f }, // Amber
			{ 0.88f, 1.05f, 1.12f }, // Aqua
			{ 1.14f, 0.92f, 0.90f }, // Coral
			{ 0.90f, 1.12f, 0.92f }, // Emerald
			{ 0.92f, 0.94f, 1.16f }, // Indigo
			{ 1.04f, 0.94f, 1.12f }, // Lilac
			{ 1.12f, 0.90f, 1.08f }, // Magenta
			{ 0.96f, 1.06f, 1.08f }, // Opal
			{ 1.16f, 0.88f, 0.92f }, // Ruby
			{ 1.02f, 0.92f, 1.14f }, // Violet
		};
		const float* tint = tints[(size_t)((variant % 10 + 10) % 10)];
		return ColorMatrix::Gain(tint[0], tint[1], tint[2]);
	}

	/* The eighty-one ultra colors are spread around the color wheel. */
	static ColorMatrix GetMegaTint(int colorIndex)
	{
		float hue = std::fmod((float)colorIndex * 0.61803399f + 0.07f, 1.0f);
		if (hue < 0.0f) hue += 1.0f;
		float red = std::fabs(hue * 6.0f - 3.0f) - 1.0f;
		float green = 2.0f - std::fabs(hue * 6.0f - 2.0f);
		float blue = 2.0f - std::fabs(hue * 6.0f - 4.0f);
		red = 0.45f + 0.55f * std::max(0.0f, std::min(1.0f, red));
		green = 0.45f + 0.55f * std::max(0.0f, std::min(1.0f, green));
		blue = 0.45f + 0.55f * std::max(0.0f, std::min(1.0f, blue));
		return ColorMatrix::Gain(0.76f + 0.48f * red, 0.76f + 0.48f * green, 0.76f + 0.48f * blue);
	}

	static ColorMatrix ClampBonusMatrix(ColorMatrix matrix)
	{
		for (int row = 0; row < 3; row++)
			for (int column = 0; column < 4; column++)
				matrix.values[row][column] = std::max(-2.0f, std::min(2.0f, matrix.values[row][column]));
		return matrix;
	}

	/* The hundred bonus filters are color matrices built from ten families and ten color tints. */
	static ColorMatrix GetBonusFilterMatrix(int family, int variant)
	{
		using M = ColorMatrix;
		M tint = GetBonusTint(variant);
		M matrix;
		switch (family)
		{
			case 0: matrix = M::Saturation(0.9f).Then(M::Contrast(1.04f)).Then(tint).Then(M::Offset(0.03f, 0.02f, 0.03f)); break; // Mood
			case 1: matrix = M::Contrast(0.8f).Then(M::Saturation(0.85f)).Then(tint).Then(M::Offset(0.08f, 0.07f, 0.09f)); break; // Dream
			case 2: matrix = M::Contrast(1.15f).Then(M::Saturation(0.82f)).Then(tint).Then(M::Offset(0.02f, 0.02f, 0.03f)); break; // Film
			case 3: matrix = M::Saturation(1.45f).Then(M::Contrast(1.18f)).Then(M::Gain(tint.values[0][0] * 1.08f, tint.values[1][1] * 1.08f, tint.values[2][2] * 1.08f)); break; // Neon
			case 4: matrix = M::Contrast(0.72f).Then(M::Saturation(0.8f)).Then(M::Offset(0.14f, 0.13f, 0.14f)).Then(tint); break; // Pastel
			case 5: matrix = M::Saturation(0.75f).Then(tint).Then(M::Offset(0.06f, 0.05f, 0.03f)).Then(M::Contrast(0.95f)); break; // Retro
			case 6: matrix = M::Saturation(1.55f).Then(M::Contrast(1.12f)).Then(tint); break; // Vivid
			case 7: matrix = M::Contrast(0.82f).Then(M::Saturation(0.88f)).Then(M::Offset(0.06f, 0.055f, 0.05f)).Then(tint); break; // Matte
			case 8: matrix = M::Contrast(1.12f).Then(M::Saturation(0.92f)).Then(tint).Then(M::Offset(-0.02f, 0.0f, 0.03f)); break; // Cinema
			default: matrix = M::Saturation(0.15f).Then(M::Contrast(1.1f)).Then(tint); break; // Mono
		}
		return ClampBonusMatrix(matrix);
	}

	/* The eight hundred ten ultra filters: ten families and eighty-one colors each. */
	static ColorMatrix GetMegaFilterMatrix(int family, int colorIndex)
	{
		using M = ColorMatrix;
		M tint = GetMegaTint(colorIndex);
		M matrix;
		switch (family)
		{
			case 0: matrix = M::Saturation(0.9f).Then(M::Contrast(1.04f)).Then(tint).Then(M::Offset(0.03f, 0.02f, 0.03f)); break; // Mood
			case 1: matrix = M::Contrast(0.8f).Then(M::Saturation(0.85f)).Then(tint).Then(M::Offset(0.08f, 0.07f, 0.09f)); break; // Dream
			case 2: matrix = M::Contrast(1.15f).Then(M::Saturation(0.82f)).Then(tint).Then(M::Offset(0.02f, 0.02f, 0.03f)); break; // Film
			case 3: matrix = M::Saturation(1.45f).Then(M::Contrast(1.18f)).Then(M::Gain(tint.values[0][0] * 1.08f, tint.values[1][1] * 1.08f, tint.values[2][2] * 1.08f)); break; // Neon
			case 4: matrix = M::Contrast(0.72f).Then(M::Saturation(0.8f)).Then(M::Offset(0.14f, 0.13f, 0.14f)).Then(tint); break; // Pastel
			case 5: matrix = M::Saturation(0.75f).Then(tint).Then(M::Offset(0.06f, 0.05f, 0.03f)).Then(M::Contrast(0.95f)); break; // Retro
			case 6: matrix = M::Saturation(1.55f).Then(M::Contrast(1.12f)).Then(tint); break; // Vivid
			case 7: matrix = M::Contrast(0.82f).Then(M::Saturation(0.88f)).Then(M::Offset(0.06f, 0.055f, 0.05f)).Then(tint); break; // Matte
			case 8: matrix = M::Contrast(1.12f).Then(M::Saturation(0.92f)).Then(tint).Then(M::Offset(-0.02f, 0.0f, 0.03f)); break; // Cinema
			default: matrix = M::Saturation(0.15f).Then(M::Contrast(1.1f)).Then(tint); break; // Mono
		}
		return ClampBonusMatrix(matrix);
	}

	/* The filters are color matrices, so FFmpeg and the small pictures calculate exactly the same. */
	static const std::vector<LookFilterInfo>& GetLookFilters()
	{
		using M = ColorMatrix;
		static const std::vector<LookFilterInfo> filters =
		{
			{ L"No filter", M(), 0 },
			{ L"Vivid", M::Saturation(1.45f).Then(M::Contrast(1.12f)), 1 },
			{ L"Warm", M::Gain(1.12f, 1.02f, 0.86f).Then(M::Saturation(1.1f)), 1 },
			{ L"Cool", M::Gain(0.88f, 1.0f, 1.16f), 1 },
			{ L"Golden hour", M::Gain(1.2f, 1.03f, 0.72f).Then(M::Offset(0.03f, 0.015f, 0.0f)).Then(M::Saturation(1.12f)), 2 },
			{ L"Sunset", M::Gain(1.22f, 0.9f, 0.86f).Then(M::Offset(0.02f, 0.0f, 0.05f)).Then(M::Contrast(1.06f)), 2 },
			{ L"Cinema", M::Gain(1.06f, 0.99f, 0.93f).Then(M::Offset(-0.03f, 0.0f, 0.045f)).Then(M::Contrast(1.12f)).Then(M::Saturation(0.92f)), 2 },
			{ L"Teal", M::Gain(0.94f, 1.04f, 1.06f).Then(M::Offset(-0.05f, 0.03f, 0.04f)).Then(M::Contrast(1.08f)), 2 },
			{ L"Vintage", M::Saturation(0.72f).Then(M::Gain(1.05f, 0.97f, 0.8f)).Then(M::Offset(0.05f, 0.035f, 0.05f)), 3 },
			{ L"Faded", M::Contrast(0.76f).Then(M::Saturation(0.78f)).Then(M::Offset(0.05f, 0.05f, 0.06f)), 3 },
			{ L"Matte", M::Contrast(0.85f).Then(M::Offset(0.05f, 0.045f, 0.04f)), 2 },
			{ L"Rose", M::Gain(1.1f, 0.94f, 1.0f).Then(M::Offset(0.04f, 0.0f, 0.03f)), 1 },
			{ L"Forest", M::Gain(0.93f, 1.08f, 0.88f).Then(M::Contrast(1.06f)).Then(M::Saturation(1.08f)), 1 },
			{ L"Ocean", M::Gain(0.8f, 1.02f, 1.14f).Then(M::Offset(0.0f, 0.02f, 0.04f)).Then(M::Saturation(1.12f)), 1 },
			{ L"Night", M::Saturation(0.55f).Then(M::Gain(0.52f, 0.62f, 0.95f)), 2 },
			{ L"Sepia", M{ { { 0.393f, 0.769f, 0.189f, 0.0f }, { 0.349f, 0.686f, 0.168f, 0.0f }, { 0.272f, 0.534f, 0.131f, 0.0f } } }, 3 },
			{ L"Mono", M::Saturation(0.0f), 4 },
			{ L"Noir", M::Saturation(0.0f).Then(M::Contrast(1.45f)), 4 },
			{ L"Silver", M::Saturation(0.0f).Then(M::Contrast(0.9f)).Then(M::Offset(0.05f, 0.06f, 0.08f)), 4 },
			{ L"Clear", M::Contrast(1.1f).Then(M::Saturation(1.08f)).Then(M::Offset(0.02f, 0.02f, 0.025f)), 1 },
			{ L"Portrait", M::Gain(1.05f, 1.01f, 0.97f).Then(M::Contrast(0.95f)).Then(M::Offset(0.03f, 0.022f, 0.02f)), 1 },
			{ L"Food", M::Gain(1.09f, 1.03f, 0.9f).Then(M::Saturation(1.28f)).Then(M::Contrast(1.05f)), 1 },
			{ L"Autumn", M{ { { 1.12f, 0.12f, 0.0f, 0.0f }, { 0.08f, 0.9f, 0.0f, 0.0f }, { 0.0f, 0.08f, 0.78f, 0.0f } } }, 1 },
			{ L"Spring", M::Gain(1.02f, 1.07f, 0.98f).Then(M::Saturation(1.12f)).Then(M::Offset(0.03f, 0.04f, 0.03f)), 1 },
			{ L"Winter", M::Saturation(0.72f).Then(M::Gain(0.93f, 1.0f, 1.12f)).Then(M::Offset(0.02f, 0.03f, 0.05f)), 1 },
			{ L"Blockbuster", M{ { { 1.18f, -0.04f, -0.06f, -0.02f }, { -0.02f, 1.04f, 0.0f, -0.01f }, { -0.12f, 0.1f, 1.06f, 0.03f } } }, 2 },
			{ L"Cyberpunk", M{ { { 1.08f, 0.0f, 0.2f, 0.0f }, { -0.04f, 0.86f, 0.12f, 0.0f }, { 0.08f, 0.1f, 1.2f, 0.05f } } }, 1 },
			{ L"Emerald", M::Gain(0.86f, 1.07f, 0.98f).Then(M::Offset(-0.02f, 0.02f, 0.02f)).Then(M::Contrast(1.1f)), 1 },
			{ L"Lavender", M::Gain(1.02f, 0.94f, 1.1f).Then(M::Contrast(0.92f)).Then(M::Offset(0.04f, 0.02f, 0.06f)), 1 },
			{ L"Polaroid", M{ { { 1.04f, 0.04f, 0.0f, 0.03f }, { 0.02f, 0.98f, 0.02f, 0.03f }, { 0.0f, 0.06f, 0.8f, 0.09f } } }, 3 },
			{ L"Kodachrome", M{ { { 1.13f, -0.08f, -0.02f, 0.01f }, { -0.05f, 1.08f, -0.03f, 0.0f }, { -0.02f, -0.1f, 1.1f, 0.0f } } }, 3 },
			{ L"Copper", M::Saturation(0.0f).Then(M::Gain(1.16f, 0.96f, 0.76f)).Then(M::Contrast(1.08f)), 3 },
			{ L"Moonlight", M::Saturation(0.35f).Then(M::Gain(0.74f, 0.86f, 1.12f)).Then(M::Contrast(1.12f)), 2 },
			{ L"Mogger", M::Saturation(0.12f).Then(M::Gain(0.94f, 1.0f, 1.12f)).Then(M::Contrast(1.42f)).Then(M::Offset(-0.05f, -0.045f, -0.03f)), 1 },
			{ L"Phonk red", M::Saturation(0.0f).Then(M::Contrast(1.35f)).Then(M::Gain(1.28f, 0.2f, 0.22f)), 1 },
			{ L"Dark aura", M::Saturation(0.55f).Then(M::Gain(0.86f, 0.72f, 1.2f)).Then(M::Contrast(1.2f)).Then(M::Offset(-0.03f, -0.05f, 0.03f)), 1 },
			{ L"Hype", M::Saturation(1.7f).Then(M::Contrast(1.25f)), 1 },
			{ L"Y2K", M::Saturation(1.2f).Then(M::Gain(1.05f, 0.98f, 1.12f)).Then(M::Contrast(1.18f)).Then(M::Offset(0.07f, 0.05f, 0.09f)), 1 },
			{ L"Old money", M::Saturation(0.68f).Then(M::Gain(1.06f, 1.0f, 0.88f)).Then(M::Contrast(0.96f)).Then(M::Offset(0.02f, 0.015f, 0.0f)), 1 },
			{ L"Vaporwave", M{ { { 0.95f, 0.05f, 0.25f, 0.06f }, { 0.0f, 0.78f, 0.2f, 0.0f }, { 0.15f, 0.2f, 0.95f, 0.1f } } }, 1 },
			{ L"Bubblegum", M::Gain(1.1f, 0.86f, 1.0f).Then(M::Offset(0.08f, 0.02f, 0.07f)).Then(M::Saturation(1.2f)), 1 },
			{ L"Green code", M::Saturation(0.25f).Then(M::Gain(0.6f, 1.12f, 0.7f)).Then(M::Contrast(1.2f)), 1 },
			{ L"Orange and teal", M{ { { 1.25f, -0.02f, -0.08f, -0.01f }, { 0.0f, 1.0f, 0.02f, 0.0f }, { -0.22f, 0.14f, 1.08f, 0.05f } } }, 2 },
			{ L"Dark city", M::Saturation(0.5f).Then(M::Gain(0.78f, 0.9f, 0.98f)).Then(M::Contrast(1.25f)).Then(M::Offset(-0.05f, -0.03f, -0.02f)), 2 },
			{ L"Dark academia", M::Saturation(0.62f).Then(M::Gain(1.0f, 0.86f, 0.66f)).Then(M::Contrast(1.1f)), 2 },
			{ L"Pastel", M::Saturation(0.8f).Then(M::Contrast(0.72f)).Then(M::Offset(0.13f, 0.11f, 0.12f)), 1 },
			{ L"Toxic", M{ { { 0.8f, 0.2f, 0.0f, 0.0f }, { 0.1f, 1.15f, 0.0f, 0.02f }, { 0.0f, 0.1f, 0.5f, 0.0f } } }, 1 },
			{ L"Infrared", M{ { { 0.1f, 1.15f, 0.0f, 0.02f }, { 0.75f, 0.1f, 0.05f, 0.0f }, { 0.45f, 0.1f, 0.5f, 0.0f } } }, 1 },
			{ L"Blueprint", M::Saturation(0.0f).Then(M::Contrast(1.2f)).Then(M::Gain(0.35f, 0.6f, 1.15f)).Then(M::Offset(0.0f, 0.03f, 0.18f)), 4 },
			/* The fifty new filters of the category "Popular". */
			{ L"Sakura", M{ { { 0.8342f, 0.1251f, 0.0126f, 0.12f }, { 0.0331f, 0.8197f, 0.0112f, 0.085f }, { 0.0351f, 0.1182f, 0.7647f, 0.105f } } }, 5 },
			{ L"Matcha", M{ { { 0.8197f, 0.0922f, 0.0093f, 0.07f }, { 0.0299f, 0.9657f, 0.0102f, 0.075f }, { 0.0229f, 0.0772f, 0.6707f, 0.05f } } }, 5 },
			{ L"Mocha", M{ { { 0.8402f, 0.2571f, 0.026f, 0.02f }, { 0.0665f, 0.8885f, 0.0226f, 0.008f }, { 0.058f, 0.1952f, 0.5996f, -0.002f } } }, 5 },
			{ L"Caramel", M{ { { 1.1827f, 0.044f, 0.0044f, -0.02f }, { 0.0108f, 1.0007f, 0.0037f, -0.03f }, { 0.0087f, 0.0294f, 0.7827f, -0.04f } } }, 5 },
			{ L"Peach", M{ { { 1.1054f, -0.0307f, -0.0031f, 0.085f }, { -0.0075f, 0.8937f, -0.0026f, 0.06f }, { -0.0072f, -0.0242f, 0.8774f, 0.06f } } }, 5 },
			{ L"Coral", M{ { { 1.4154f, -0.1898f, -0.0192f, 0.015f }, { -0.0438f, 0.9946f, -0.0149f, -0.02f }, { -0.0418f, -0.1407f, 1.077f, -0.01f } } }, 5 },
			{ L"Mint", M{ { { 0.8402f, -0.0118f, -0.0012f, 0.03f }, { -0.0044f, 1.0399f, -0.0015f, 0.075f }, { -0.0039f, -0.0132f, 0.9383f, 0.06f } } }, 5 },
			{ L"Lemon", M{ { { 1.3431f, -0.1801f, -0.0182f, -0.01f }, { -0.0566f, 1.2854f, -0.0192f, -0.005f }, { -0.0333f, -0.1122f, 0.8583f, -0.03f } } }, 5 },
			{ L"Berry", M{ { { 1.3313f, -0.1501f, -0.0152f, -0.02f }, { -0.0328f, 0.902f, -0.0112f, -0.05f }, { -0.0463f, -0.1558f, 1.4121f, -0.005f } } }, 5 },
			{ L"Lilac", M{ { { 0.8724f, 0.0533f, 0.0054f, 0.065f }, { 0.0145f, 0.8355f, 0.0049f, 0.045f }, { 0.0184f, 0.062f, 1.0026f, 0.09f } } }, 5 },
			{ L"Sky", M{ { { 0.9167f, -0.0493f, -0.005f, 0.02f }, { -0.017f, 1.0224f, -0.0058f, 0.04f }, { -0.0193f, -0.065f, 1.2212f, 0.07f } } }, 5 },
			{ L"Denim", M{ { { 0.7601f, 0.114f, 0.0115f, -0.03f }, { 0.0388f, 0.9632f, 0.0132f, -0.02f }, { 0.0463f, 0.1557f, 1.0076f, 0.005f } } }, 5 },
			{ L"Sage", M{ { { 0.5924f, 0.2474f, 0.025f, 0.085f }, { 0.0798f, 0.8315f, 0.0271f, 0.09f }, { 0.0735f, 0.2474f, 0.5439f, 0.085f } } }, 5 },
			{ L"Olive", M{ { { 0.8937f, 0.1517f, 0.0153f, 0.005f }, { 0.0451f, 1.0004f, 0.0153f, 0.005f }, { 0.0327f, 0.1101f, 0.6268f, -0.02f } } }, 5 },
			{ L"Sand", M{ { { 0.6686f, 0.2593f, 0.0262f, 0.11f }, { 0.0713f, 0.7865f, 0.0242f, 0.1f }, { 0.0611f, 0.2055f, 0.4895f, 0.085f } } }, 5 },
			{ L"Clay", M{ { { 0.9721f, 0.1094f, 0.011f, 0.075f }, { 0.0249f, 0.8027f, 0.0085f, 0.05f }, { 0.0238f, 0.0799f, 0.6943f, 0.055f } } }, 5 },
			{ L"Rust", M{ { { 1.1827f, 0.044f, 0.0044f, -0.015f }, { 0.0094f, 0.873f, 0.0032f, -0.04f }, { 0.0078f, 0.0263f, 0.7003f, -0.04f } } }, 5 },
			{ L"Burgundy", M{ { { 1.2248f, 0.0456f, 0.0046f, -0.105f }, { 0.0073f, 0.6777f, 0.0025f, -0.14f }, { 0.0082f, 0.0277f, 0.739f, -0.125f } } }, 5 },
			{ L"Plum", M{ { { 1.0114f, 0.0376f, 0.0038f, -0.02f }, { 0.0088f, 0.817f, 0.003f, -0.06f }, { 0.0126f, 0.0425f, 1.1321f, -0.01f } } }, 5 },
			{ L"Indigo", M{ { { 0.8424f, 0.0f, 0.0f, -0.025f }, { 0.0f, 0.8856f, 0.0f, -0.03f }, { 0.0f, 0.0f, 1.2744f, 0.02f } } }, 5 },
			{ L"Cobalt", M{ { { 0.9391f, -0.0736f, -0.0074f, -0.05f }, { -0.0264f, 1.0693f, -0.009f, -0.035f }, { -0.0351f, -0.118f, 1.5281f, 0.0f } } }, 5 },
			{ L"Turquoise", M{ { { 0.8582f, -0.0569f, -0.0057f, -0.01f }, { -0.0234f, 1.133f, -0.008f, 0.025f }, { -0.023f, -0.0773f, 1.1815f, 0.025f } } }, 5 },
			{ L"Aqua", M{ { { 0.8985f, -0.0913f, -0.0092f, -0.025f }, { -0.04f, 1.2296f, -0.0136f, 0.01f }, { -0.0429f, -0.1442f, 1.447f, 0.03f } } }, 5 },
			{ L"Mauve", M{ { { 0.8096f, 0.1541f, 0.0156f, 0.075f }, { 0.0395f, 0.7919f, 0.0134f, 0.05f }, { 0.044f, 0.148f, 0.7488f, 0.065f } } }, 5 },
			{ L"Blush", M{ { { 1.045f, 0.0f, 0.0f, 0.08f }, { 0.0f, 0.855f, 0.0f, 0.045f }, { 0.0f, 0.0f, 0.931f, 0.07f } } }, 5 },
			{ L"Champagne", M{ { { 0.994f, 0.1119f, 0.0113f, 0.055f }, { 0.0315f, 1.0162f, 0.0107f, 0.05f }, { 0.0245f, 0.0824f, 0.7163f, 0.03f } } }, 5 },
			{ L"Espresso", M{ { { 0.9666f, 0.2483f, 0.0251f, -0.16f }, { 0.062f, 0.9585f, 0.0211f, -0.15f }, { 0.0502f, 0.1689f, 0.6242f, -0.14f } } }, 5 },
			{ L"Charcoal", M{ { { 0.4252f, 0.557f, 0.0562f, -0.11f }, { 0.1731f, 0.8537f, 0.0588f, -0.105f }, { 0.1806f, 0.6076f, 0.3445f, -0.1f } } }, 5 },
			{ L"Ivory", M{ { { 0.6917f, 0.2682f, 0.0271f, 0.09f }, { 0.0782f, 0.8634f, 0.0266f, 0.085f }, { 0.0752f, 0.2529f, 0.6025f, 0.08f } } }, 5 },
			{ L"Honey", M{ { { 1.2435f, -0.1121f, -0.0113f, 0.045f }, { -0.0321f, 1.1231f, -0.0109f, 0.03f }, { -0.0202f, -0.0681f, 0.7683f, 0.0f } } }, 5 },
			{ L"Amber", M{ { { 1.4154f, -0.111f, -0.0112f, 0.005f }, { -0.027f, 1.0962f, -0.0092f, -0.01f }, { -0.0178f, -0.06f, 0.7775f, -0.03f } } }, 5 },
			{ L"Cinnamon", M{ { { 1.3948f, -0.1094f, -0.011f, -0.01f }, { -0.0237f, 0.9605f, -0.008f, -0.03f }, { -0.0193f, -0.0649f, 0.8402f, -0.04f } } }, 5 },
			{ L"Maple", M{ { { 1.6647f, -0.2731f, -0.0276f, -0.03f }, { -0.0563f, 1.0214f, -0.0191f, -0.05f }, { -0.0419f, -0.141f, 0.8869f, -0.05f } } }, 5 },
			{ L"Cocoa", M{ { { 0.8104f, 0.3143f, 0.0317f, -0.055f }, { 0.0782f, 0.8629f, 0.0265f, -0.07f }, { 0.0667f, 0.2245f, 0.5348f, -0.08f } } }, 5 },
			{ L"Cream", M{ { { 0.8075f, 0.1211f, 0.0122f, 0.17f }, { 0.0347f, 0.8607f, 0.0118f, 0.16f }, { 0.0283f, 0.0952f, 0.6158f, 0.135f } } }, 5 },
			{ L"Cotton candy", M{ { { 0.9475f, -0.0326f, -0.0033f, 0.14f }, { -0.0086f, 0.8199f, -0.0029f, 0.115f }, { -0.0101f, -0.0338f, 0.9899f, 0.155f } } }, 5 },
			{ L"Neon pink", M{ { { 1.8609f, -0.4049f, -0.0409f, -0.045f }, { -0.0829f, 1.0854f, -0.0281f, -0.08f }, { -0.1006f, -0.3385f, 1.6223f, -0.045f } } }, 5 },
			{ L"Acid", M{ { { 1.6683f, -0.428f, -0.0432f, -0.055f }, { -0.1406f, 1.5107f, -0.0477f, -0.04f }, { -0.0873f, -0.2935f, 1.2016f, -0.07f } } }, 5 },
			{ L"Matrix", M{ { { 0.0753f, 0.2532f, 0.0256f, -0.09f }, { 0.301f, 1.0127f, 0.1022f, -0.055f }, { 0.1129f, 0.3798f, 0.0383f, -0.09f } } }, 5 },
			{ L"Steel", M{ { { 0.5334f, 0.3701f, 0.0374f, -0.06f }, { 0.1244f, 0.8973f, 0.0423f, -0.05f }, { 0.1388f, 0.467f, 0.5814f, -0.035f } } }, 5 },
			{ L"Frost", M{ { { 0.6679f, 0.1716f, 0.0173f, 0.025f }, { 0.0619f, 0.9574f, 0.021f, 0.045f }, { 0.0692f, 0.2329f, 0.8607f, 0.065f } } }, 5 },
			{ L"Heat", M{ { { 1.9592f, -0.4098f, -0.0414f, -0.05f }, { -0.0731f, 1.0027f, -0.0248f, -0.08f }, { -0.0581f, -0.1955f, 0.9728f, -0.08f } } }, 5 },
			{ L"Dusk", M{ { { 1.1628f, -0.0164f, -0.0017f, 0.02f }, { -0.0037f, 0.8742f, -0.0013f, -0.03f }, { -0.005f, -0.0167f, 1.1876f, 0.045f } } }, 5 },
			{ L"Dawn", M{ { { 1.1729f, -0.0481f, -0.0049f, 0.055f }, { -0.0133f, 1.0578f, -0.0045f, 0.045f }, { -0.0105f, -0.0352f, 0.8656f, 0.025f } } }, 5 },
			{ L"Twilight", M{ { { 0.7742f, 0.1161f, 0.0117f, -0.03f }, { 0.0328f, 0.814f, 0.0112f, -0.05f }, { 0.0488f, 0.1643f, 1.0629f, 0.015f } } }, 5 },
			{ L"Midnight", M{ { { 0.5823f, 0.2432f, 0.0245f, -0.165f }, { 0.0829f, 0.8639f, 0.0282f, -0.155f }, { 0.1148f, 0.3862f, 0.849f, -0.095f } } }, 5 },
			{ L"Jungle", M{ { { 0.9584f, -0.1184f, -0.012f, -0.075f }, { -0.0548f, 1.3614f, -0.0186f, -0.05f }, { -0.0352f, -0.1184f, 0.9816f, -0.075f } } }, 5 },
			{ L"Desert", M{ { { 1.0549f, 0.1187f, 0.012f, 0.025f }, { 0.0316f, 1.0185f, 0.0107f, 0.01f }, { 0.0241f, 0.0812f, 0.7058f, -0.01f } } }, 5 },
			{ L"Coastal", M{ { { 1.0332f, -0.0556f, -0.0056f, -0.02f }, { -0.0191f, 1.1488f, -0.0065f, -0.015f }, { -0.0187f, -0.063f, 1.1834f, 0.0f } } }, 5 },
			{ L"Film 400", M{ { { 0.7445f, 0.1576f, 0.0159f, 0.08f }, { 0.0468f, 0.8553f, 0.0159f, 0.105f }, { 0.0413f, 0.139f, 0.6296f, 0.095f } } }, 5 },
			/* The hundred bonus filters of the category "Bonus". */
			{ L"Amber mood", GetBonusFilterMatrix(0, 0), 6 },
			{ L"Aqua mood", GetBonusFilterMatrix(0, 1), 6 },
			{ L"Coral mood", GetBonusFilterMatrix(0, 2), 6 },
			{ L"Emerald mood", GetBonusFilterMatrix(0, 3), 6 },
			{ L"Indigo mood", GetBonusFilterMatrix(0, 4), 6 },
			{ L"Lilac mood", GetBonusFilterMatrix(0, 5), 6 },
			{ L"Magenta mood", GetBonusFilterMatrix(0, 6), 6 },
			{ L"Opal mood", GetBonusFilterMatrix(0, 7), 6 },
			{ L"Ruby mood", GetBonusFilterMatrix(0, 8), 6 },
			{ L"Violet mood", GetBonusFilterMatrix(0, 9), 6 },
			{ L"Amber dream", GetBonusFilterMatrix(1, 0), 6 },
			{ L"Aqua dream", GetBonusFilterMatrix(1, 1), 6 },
			{ L"Coral dream", GetBonusFilterMatrix(1, 2), 6 },
			{ L"Emerald dream", GetBonusFilterMatrix(1, 3), 6 },
			{ L"Indigo dream", GetBonusFilterMatrix(1, 4), 6 },
			{ L"Lilac dream", GetBonusFilterMatrix(1, 5), 6 },
			{ L"Magenta dream", GetBonusFilterMatrix(1, 6), 6 },
			{ L"Opal dream", GetBonusFilterMatrix(1, 7), 6 },
			{ L"Ruby dream", GetBonusFilterMatrix(1, 8), 6 },
			{ L"Violet dream", GetBonusFilterMatrix(1, 9), 6 },
			{ L"Amber film", GetBonusFilterMatrix(2, 0), 6 },
			{ L"Aqua film", GetBonusFilterMatrix(2, 1), 6 },
			{ L"Coral film", GetBonusFilterMatrix(2, 2), 6 },
			{ L"Emerald film", GetBonusFilterMatrix(2, 3), 6 },
			{ L"Indigo film", GetBonusFilterMatrix(2, 4), 6 },
			{ L"Lilac film", GetBonusFilterMatrix(2, 5), 6 },
			{ L"Magenta film", GetBonusFilterMatrix(2, 6), 6 },
			{ L"Opal film", GetBonusFilterMatrix(2, 7), 6 },
			{ L"Ruby film", GetBonusFilterMatrix(2, 8), 6 },
			{ L"Violet film", GetBonusFilterMatrix(2, 9), 6 },
			{ L"Amber neon", GetBonusFilterMatrix(3, 0), 6 },
			{ L"Aqua neon", GetBonusFilterMatrix(3, 1), 6 },
			{ L"Coral neon", GetBonusFilterMatrix(3, 2), 6 },
			{ L"Emerald neon", GetBonusFilterMatrix(3, 3), 6 },
			{ L"Indigo neon", GetBonusFilterMatrix(3, 4), 6 },
			{ L"Lilac neon", GetBonusFilterMatrix(3, 5), 6 },
			{ L"Magenta neon", GetBonusFilterMatrix(3, 6), 6 },
			{ L"Opal neon", GetBonusFilterMatrix(3, 7), 6 },
			{ L"Ruby neon", GetBonusFilterMatrix(3, 8), 6 },
			{ L"Violet neon", GetBonusFilterMatrix(3, 9), 6 },
			{ L"Amber pastel", GetBonusFilterMatrix(4, 0), 6 },
			{ L"Aqua pastel", GetBonusFilterMatrix(4, 1), 6 },
			{ L"Coral pastel", GetBonusFilterMatrix(4, 2), 6 },
			{ L"Emerald pastel", GetBonusFilterMatrix(4, 3), 6 },
			{ L"Indigo pastel", GetBonusFilterMatrix(4, 4), 6 },
			{ L"Lilac pastel", GetBonusFilterMatrix(4, 5), 6 },
			{ L"Magenta pastel", GetBonusFilterMatrix(4, 6), 6 },
			{ L"Opal pastel", GetBonusFilterMatrix(4, 7), 6 },
			{ L"Ruby pastel", GetBonusFilterMatrix(4, 8), 6 },
			{ L"Violet pastel", GetBonusFilterMatrix(4, 9), 6 },
			{ L"Amber retro", GetBonusFilterMatrix(5, 0), 6 },
			{ L"Aqua retro", GetBonusFilterMatrix(5, 1), 6 },
			{ L"Coral retro", GetBonusFilterMatrix(5, 2), 6 },
			{ L"Emerald retro", GetBonusFilterMatrix(5, 3), 6 },
			{ L"Indigo retro", GetBonusFilterMatrix(5, 4), 6 },
			{ L"Lilac retro", GetBonusFilterMatrix(5, 5), 6 },
			{ L"Magenta retro", GetBonusFilterMatrix(5, 6), 6 },
			{ L"Opal retro", GetBonusFilterMatrix(5, 7), 6 },
			{ L"Ruby retro", GetBonusFilterMatrix(5, 8), 6 },
			{ L"Violet retro", GetBonusFilterMatrix(5, 9), 6 },
			{ L"Amber vivid", GetBonusFilterMatrix(6, 0), 6 },
			{ L"Aqua vivid", GetBonusFilterMatrix(6, 1), 6 },
			{ L"Coral vivid", GetBonusFilterMatrix(6, 2), 6 },
			{ L"Emerald vivid", GetBonusFilterMatrix(6, 3), 6 },
			{ L"Indigo vivid", GetBonusFilterMatrix(6, 4), 6 },
			{ L"Lilac vivid", GetBonusFilterMatrix(6, 5), 6 },
			{ L"Magenta vivid", GetBonusFilterMatrix(6, 6), 6 },
			{ L"Opal vivid", GetBonusFilterMatrix(6, 7), 6 },
			{ L"Ruby vivid", GetBonusFilterMatrix(6, 8), 6 },
			{ L"Violet vivid", GetBonusFilterMatrix(6, 9), 6 },
			{ L"Amber matte", GetBonusFilterMatrix(7, 0), 6 },
			{ L"Aqua matte", GetBonusFilterMatrix(7, 1), 6 },
			{ L"Coral matte", GetBonusFilterMatrix(7, 2), 6 },
			{ L"Emerald matte", GetBonusFilterMatrix(7, 3), 6 },
			{ L"Indigo matte", GetBonusFilterMatrix(7, 4), 6 },
			{ L"Lilac matte", GetBonusFilterMatrix(7, 5), 6 },
			{ L"Magenta matte", GetBonusFilterMatrix(7, 6), 6 },
			{ L"Opal matte", GetBonusFilterMatrix(7, 7), 6 },
			{ L"Ruby matte", GetBonusFilterMatrix(7, 8), 6 },
			{ L"Violet matte", GetBonusFilterMatrix(7, 9), 6 },
			{ L"Amber cinema", GetBonusFilterMatrix(8, 0), 6 },
			{ L"Aqua cinema", GetBonusFilterMatrix(8, 1), 6 },
			{ L"Coral cinema", GetBonusFilterMatrix(8, 2), 6 },
			{ L"Emerald cinema", GetBonusFilterMatrix(8, 3), 6 },
			{ L"Indigo cinema", GetBonusFilterMatrix(8, 4), 6 },
			{ L"Lilac cinema", GetBonusFilterMatrix(8, 5), 6 },
			{ L"Magenta cinema", GetBonusFilterMatrix(8, 6), 6 },
			{ L"Opal cinema", GetBonusFilterMatrix(8, 7), 6 },
			{ L"Ruby cinema", GetBonusFilterMatrix(8, 8), 6 },
			{ L"Violet cinema", GetBonusFilterMatrix(8, 9), 6 },
			{ L"Amber mono", GetBonusFilterMatrix(9, 0), 6 },
			{ L"Aqua mono", GetBonusFilterMatrix(9, 1), 6 },
			{ L"Coral mono", GetBonusFilterMatrix(9, 2), 6 },
			{ L"Emerald mono", GetBonusFilterMatrix(9, 3), 6 },
			{ L"Indigo mono", GetBonusFilterMatrix(9, 4), 6 },
			{ L"Lilac mono", GetBonusFilterMatrix(9, 5), 6 },
			{ L"Magenta mono", GetBonusFilterMatrix(9, 6), 6 },
			{ L"Opal mono", GetBonusFilterMatrix(9, 7), 6 },
			{ L"Ruby mono", GetBonusFilterMatrix(9, 8), 6 },
			{ L"Violet mono", GetBonusFilterMatrix(9, 9), 6 },

			/* The eight hundred ten ultra filters of the category "Ultra". */
			{ L"Vivid mood", GetMegaFilterMatrix(0, 0), 7 },
			{ L"Warmth mood", GetMegaFilterMatrix(0, 1), 7 },
			{ L"Cool mood", GetMegaFilterMatrix(0, 2), 7 },
			{ L"Golden hour mood", GetMegaFilterMatrix(0, 3), 7 },
			{ L"Sunset mood", GetMegaFilterMatrix(0, 4), 7 },
			{ L"Cinema mood", GetMegaFilterMatrix(0, 5), 7 },
			{ L"Teal mood", GetMegaFilterMatrix(0, 6), 7 },
			{ L"Vintage mood", GetMegaFilterMatrix(0, 7), 7 },
			{ L"Faded mood", GetMegaFilterMatrix(0, 8), 7 },
			{ L"Matte mood", GetMegaFilterMatrix(0, 9), 7 },
			{ L"Rose mood", GetMegaFilterMatrix(0, 10), 7 },
			{ L"Forest mood", GetMegaFilterMatrix(0, 11), 7 },
			{ L"Sea mood", GetMegaFilterMatrix(0, 12), 7 },
			{ L"Night mood", GetMegaFilterMatrix(0, 13), 7 },
			{ L"Sepia mood", GetMegaFilterMatrix(0, 14), 7 },
			{ L"Mono mood", GetMegaFilterMatrix(0, 15), 7 },
			{ L"Noir mood", GetMegaFilterMatrix(0, 16), 7 },
			{ L"Silver mood", GetMegaFilterMatrix(0, 17), 7 },
			{ L"Clear mood", GetMegaFilterMatrix(0, 18), 7 },
			{ L"Autumn mood", GetMegaFilterMatrix(0, 19), 7 },
			{ L"Spring mood", GetMegaFilterMatrix(0, 20), 7 },
			{ L"Winter mood", GetMegaFilterMatrix(0, 21), 7 },
			{ L"Cyberpunk mood", GetMegaFilterMatrix(0, 22), 7 },
			{ L"Lavender mood", GetMegaFilterMatrix(0, 23), 7 },
			{ L"Copper mood", GetMegaFilterMatrix(0, 24), 7 },
			{ L"Moonlight mood", GetMegaFilterMatrix(0, 25), 7 },
			{ L"Bubblegum mood", GetMegaFilterMatrix(0, 26), 7 },
			{ L"Pastel mood", GetMegaFilterMatrix(0, 27), 7 },
			{ L"Sakura mood", GetMegaFilterMatrix(0, 28), 7 },
			{ L"Matcha mood", GetMegaFilterMatrix(0, 29), 7 },
			{ L"Mocha mood", GetMegaFilterMatrix(0, 30), 7 },
			{ L"Caramel mood", GetMegaFilterMatrix(0, 31), 7 },
			{ L"Peach mood", GetMegaFilterMatrix(0, 32), 7 },
			{ L"Mint mood", GetMegaFilterMatrix(0, 33), 7 },
			{ L"Lemon mood", GetMegaFilterMatrix(0, 34), 7 },
			{ L"Berry mood", GetMegaFilterMatrix(0, 35), 7 },
			{ L"Sky mood", GetMegaFilterMatrix(0, 36), 7 },
			{ L"Denim mood", GetMegaFilterMatrix(0, 37), 7 },
			{ L"Sage mood", GetMegaFilterMatrix(0, 38), 7 },
			{ L"Olive mood", GetMegaFilterMatrix(0, 39), 7 },
			{ L"Sand mood", GetMegaFilterMatrix(0, 40), 7 },
			{ L"Clay mood", GetMegaFilterMatrix(0, 41), 7 },
			{ L"Rust mood", GetMegaFilterMatrix(0, 42), 7 },
			{ L"Burgundy mood", GetMegaFilterMatrix(0, 43), 7 },
			{ L"Plum mood", GetMegaFilterMatrix(0, 44), 7 },
			{ L"Cobalt mood", GetMegaFilterMatrix(0, 45), 7 },
			{ L"Turquoise mood", GetMegaFilterMatrix(0, 46), 7 },
			{ L"Mauve mood", GetMegaFilterMatrix(0, 47), 7 },
			{ L"Blush mood", GetMegaFilterMatrix(0, 48), 7 },
			{ L"Champagne mood", GetMegaFilterMatrix(0, 49), 7 },
			{ L"Espresso mood", GetMegaFilterMatrix(0, 50), 7 },
			{ L"Charcoal mood", GetMegaFilterMatrix(0, 51), 7 },
			{ L"Ivory mood", GetMegaFilterMatrix(0, 52), 7 },
			{ L"Honey mood", GetMegaFilterMatrix(0, 53), 7 },
			{ L"Cinnamon mood", GetMegaFilterMatrix(0, 54), 7 },
			{ L"Maple mood", GetMegaFilterMatrix(0, 55), 7 },
			{ L"Cocoa mood", GetMegaFilterMatrix(0, 56), 7 },
			{ L"Cream mood", GetMegaFilterMatrix(0, 57), 7 },
			{ L"Cotton candy mood", GetMegaFilterMatrix(0, 58), 7 },
			{ L"Neon pink mood", GetMegaFilterMatrix(0, 59), 7 },
			{ L"Steel mood", GetMegaFilterMatrix(0, 60), 7 },
			{ L"Frost mood", GetMegaFilterMatrix(0, 61), 7 },
			{ L"Heat mood", GetMegaFilterMatrix(0, 62), 7 },
			{ L"Dusk mood", GetMegaFilterMatrix(0, 63), 7 },
			{ L"Dawn mood", GetMegaFilterMatrix(0, 64), 7 },
			{ L"Twilight mood", GetMegaFilterMatrix(0, 65), 7 },
			{ L"Midnight mood", GetMegaFilterMatrix(0, 66), 7 },
			{ L"Jungle mood", GetMegaFilterMatrix(0, 67), 7 },
			{ L"Desert mood", GetMegaFilterMatrix(0, 68), 7 },
			{ L"Coastal mood", GetMegaFilterMatrix(0, 69), 7 },
			{ L"Blockbuster mood", GetMegaFilterMatrix(0, 70), 7 },
			{ L"Polaroid mood", GetMegaFilterMatrix(0, 71), 7 },
			{ L"Kodachrome mood", GetMegaFilterMatrix(0, 72), 7 },
			{ L"Vaporwave mood", GetMegaFilterMatrix(0, 73), 7 },
			{ L"Blueprint mood", GetMegaFilterMatrix(0, 74), 7 },
			{ L"Acid mood", GetMegaFilterMatrix(0, 75), 7 },
			{ L"Matrix mood", GetMegaFilterMatrix(0, 76), 7 },
			{ L"Portrait mood", GetMegaFilterMatrix(0, 77), 7 },
			{ L"Old money mood", GetMegaFilterMatrix(0, 78), 7 },
			{ L"Dark academia mood", GetMegaFilterMatrix(0, 79), 7 },
			{ L"Orange and teal mood", GetMegaFilterMatrix(0, 80), 7 },
			{ L"Vivid dream", GetMegaFilterMatrix(1, 0), 7 },
			{ L"Warmth dream", GetMegaFilterMatrix(1, 1), 7 },
			{ L"Cool dream", GetMegaFilterMatrix(1, 2), 7 },
			{ L"Golden hour dream", GetMegaFilterMatrix(1, 3), 7 },
			{ L"Sunset dream", GetMegaFilterMatrix(1, 4), 7 },
			{ L"Cinema dream", GetMegaFilterMatrix(1, 5), 7 },
			{ L"Teal dream", GetMegaFilterMatrix(1, 6), 7 },
			{ L"Vintage dream", GetMegaFilterMatrix(1, 7), 7 },
			{ L"Faded dream", GetMegaFilterMatrix(1, 8), 7 },
			{ L"Matte dream", GetMegaFilterMatrix(1, 9), 7 },
			{ L"Rose dream", GetMegaFilterMatrix(1, 10), 7 },
			{ L"Forest dream", GetMegaFilterMatrix(1, 11), 7 },
			{ L"Sea dream", GetMegaFilterMatrix(1, 12), 7 },
			{ L"Night dream", GetMegaFilterMatrix(1, 13), 7 },
			{ L"Sepia dream", GetMegaFilterMatrix(1, 14), 7 },
			{ L"Mono dream", GetMegaFilterMatrix(1, 15), 7 },
			{ L"Noir dream", GetMegaFilterMatrix(1, 16), 7 },
			{ L"Silver dream", GetMegaFilterMatrix(1, 17), 7 },
			{ L"Clear dream", GetMegaFilterMatrix(1, 18), 7 },
			{ L"Autumn dream", GetMegaFilterMatrix(1, 19), 7 },
			{ L"Spring dream", GetMegaFilterMatrix(1, 20), 7 },
			{ L"Winter dream", GetMegaFilterMatrix(1, 21), 7 },
			{ L"Cyberpunk dream", GetMegaFilterMatrix(1, 22), 7 },
			{ L"Lavender dream", GetMegaFilterMatrix(1, 23), 7 },
			{ L"Copper dream", GetMegaFilterMatrix(1, 24), 7 },
			{ L"Moonlight dream", GetMegaFilterMatrix(1, 25), 7 },
			{ L"Bubblegum dream", GetMegaFilterMatrix(1, 26), 7 },
			{ L"Pastel dream", GetMegaFilterMatrix(1, 27), 7 },
			{ L"Sakura dream", GetMegaFilterMatrix(1, 28), 7 },
			{ L"Matcha dream", GetMegaFilterMatrix(1, 29), 7 },
			{ L"Mocha dream", GetMegaFilterMatrix(1, 30), 7 },
			{ L"Caramel dream", GetMegaFilterMatrix(1, 31), 7 },
			{ L"Peach dream", GetMegaFilterMatrix(1, 32), 7 },
			{ L"Mint dream", GetMegaFilterMatrix(1, 33), 7 },
			{ L"Lemon dream", GetMegaFilterMatrix(1, 34), 7 },
			{ L"Berry dream", GetMegaFilterMatrix(1, 35), 7 },
			{ L"Sky dream", GetMegaFilterMatrix(1, 36), 7 },
			{ L"Denim dream", GetMegaFilterMatrix(1, 37), 7 },
			{ L"Sage dream", GetMegaFilterMatrix(1, 38), 7 },
			{ L"Olive dream", GetMegaFilterMatrix(1, 39), 7 },
			{ L"Sand dream", GetMegaFilterMatrix(1, 40), 7 },
			{ L"Clay dream", GetMegaFilterMatrix(1, 41), 7 },
			{ L"Rust dream", GetMegaFilterMatrix(1, 42), 7 },
			{ L"Burgundy dream", GetMegaFilterMatrix(1, 43), 7 },
			{ L"Plum dream", GetMegaFilterMatrix(1, 44), 7 },
			{ L"Cobalt dream", GetMegaFilterMatrix(1, 45), 7 },
			{ L"Turquoise dream", GetMegaFilterMatrix(1, 46), 7 },
			{ L"Mauve dream", GetMegaFilterMatrix(1, 47), 7 },
			{ L"Blush dream", GetMegaFilterMatrix(1, 48), 7 },
			{ L"Champagne dream", GetMegaFilterMatrix(1, 49), 7 },
			{ L"Espresso dream", GetMegaFilterMatrix(1, 50), 7 },
			{ L"Charcoal dream", GetMegaFilterMatrix(1, 51), 7 },
			{ L"Ivory dream", GetMegaFilterMatrix(1, 52), 7 },
			{ L"Honey dream", GetMegaFilterMatrix(1, 53), 7 },
			{ L"Cinnamon dream", GetMegaFilterMatrix(1, 54), 7 },
			{ L"Maple dream", GetMegaFilterMatrix(1, 55), 7 },
			{ L"Cocoa dream", GetMegaFilterMatrix(1, 56), 7 },
			{ L"Cream dream", GetMegaFilterMatrix(1, 57), 7 },
			{ L"Cotton candy dream", GetMegaFilterMatrix(1, 58), 7 },
			{ L"Neon pink dream", GetMegaFilterMatrix(1, 59), 7 },
			{ L"Steel dream", GetMegaFilterMatrix(1, 60), 7 },
			{ L"Frost dream", GetMegaFilterMatrix(1, 61), 7 },
			{ L"Heat dream", GetMegaFilterMatrix(1, 62), 7 },
			{ L"Dusk dream", GetMegaFilterMatrix(1, 63), 7 },
			{ L"Dawn dream", GetMegaFilterMatrix(1, 64), 7 },
			{ L"Twilight dream", GetMegaFilterMatrix(1, 65), 7 },
			{ L"Midnight dream", GetMegaFilterMatrix(1, 66), 7 },
			{ L"Jungle dream", GetMegaFilterMatrix(1, 67), 7 },
			{ L"Desert dream", GetMegaFilterMatrix(1, 68), 7 },
			{ L"Coastal dream", GetMegaFilterMatrix(1, 69), 7 },
			{ L"Blockbuster dream", GetMegaFilterMatrix(1, 70), 7 },
			{ L"Polaroid dream", GetMegaFilterMatrix(1, 71), 7 },
			{ L"Kodachrome dream", GetMegaFilterMatrix(1, 72), 7 },
			{ L"Vaporwave dream", GetMegaFilterMatrix(1, 73), 7 },
			{ L"Blueprint dream", GetMegaFilterMatrix(1, 74), 7 },
			{ L"Acid dream", GetMegaFilterMatrix(1, 75), 7 },
			{ L"Matrix dream", GetMegaFilterMatrix(1, 76), 7 },
			{ L"Portrait dream", GetMegaFilterMatrix(1, 77), 7 },
			{ L"Old money dream", GetMegaFilterMatrix(1, 78), 7 },
			{ L"Dark academia dream", GetMegaFilterMatrix(1, 79), 7 },
			{ L"Orange and teal dream", GetMegaFilterMatrix(1, 80), 7 },
			{ L"Vivid film", GetMegaFilterMatrix(2, 0), 7 },
			{ L"Warmth film", GetMegaFilterMatrix(2, 1), 7 },
			{ L"Cool film", GetMegaFilterMatrix(2, 2), 7 },
			{ L"Golden hour film", GetMegaFilterMatrix(2, 3), 7 },
			{ L"Sunset film", GetMegaFilterMatrix(2, 4), 7 },
			{ L"Cinema film", GetMegaFilterMatrix(2, 5), 7 },
			{ L"Teal film", GetMegaFilterMatrix(2, 6), 7 },
			{ L"Vintage film", GetMegaFilterMatrix(2, 7), 7 },
			{ L"Faded film", GetMegaFilterMatrix(2, 8), 7 },
			{ L"Matte film", GetMegaFilterMatrix(2, 9), 7 },
			{ L"Rose film", GetMegaFilterMatrix(2, 10), 7 },
			{ L"Forest film", GetMegaFilterMatrix(2, 11), 7 },
			{ L"Sea film", GetMegaFilterMatrix(2, 12), 7 },
			{ L"Night film", GetMegaFilterMatrix(2, 13), 7 },
			{ L"Sepia film", GetMegaFilterMatrix(2, 14), 7 },
			{ L"Mono film", GetMegaFilterMatrix(2, 15), 7 },
			{ L"Noir film", GetMegaFilterMatrix(2, 16), 7 },
			{ L"Silver film", GetMegaFilterMatrix(2, 17), 7 },
			{ L"Clear film", GetMegaFilterMatrix(2, 18), 7 },
			{ L"Autumn film", GetMegaFilterMatrix(2, 19), 7 },
			{ L"Spring film", GetMegaFilterMatrix(2, 20), 7 },
			{ L"Winter film", GetMegaFilterMatrix(2, 21), 7 },
			{ L"Cyberpunk film", GetMegaFilterMatrix(2, 22), 7 },
			{ L"Lavender film", GetMegaFilterMatrix(2, 23), 7 },
			{ L"Copper film", GetMegaFilterMatrix(2, 24), 7 },
			{ L"Moonlight film", GetMegaFilterMatrix(2, 25), 7 },
			{ L"Bubblegum film", GetMegaFilterMatrix(2, 26), 7 },
			{ L"Pastel film", GetMegaFilterMatrix(2, 27), 7 },
			{ L"Sakura film", GetMegaFilterMatrix(2, 28), 7 },
			{ L"Matcha film", GetMegaFilterMatrix(2, 29), 7 },
			{ L"Mocha film", GetMegaFilterMatrix(2, 30), 7 },
			{ L"Caramel film", GetMegaFilterMatrix(2, 31), 7 },
			{ L"Peach film", GetMegaFilterMatrix(2, 32), 7 },
			{ L"Mint film", GetMegaFilterMatrix(2, 33), 7 },
			{ L"Lemon film", GetMegaFilterMatrix(2, 34), 7 },
			{ L"Berry film", GetMegaFilterMatrix(2, 35), 7 },
			{ L"Sky film", GetMegaFilterMatrix(2, 36), 7 },
			{ L"Denim film", GetMegaFilterMatrix(2, 37), 7 },
			{ L"Sage film", GetMegaFilterMatrix(2, 38), 7 },
			{ L"Olive film", GetMegaFilterMatrix(2, 39), 7 },
			{ L"Sand film", GetMegaFilterMatrix(2, 40), 7 },
			{ L"Clay film", GetMegaFilterMatrix(2, 41), 7 },
			{ L"Rust film", GetMegaFilterMatrix(2, 42), 7 },
			{ L"Burgundy film", GetMegaFilterMatrix(2, 43), 7 },
			{ L"Plum film", GetMegaFilterMatrix(2, 44), 7 },
			{ L"Cobalt film", GetMegaFilterMatrix(2, 45), 7 },
			{ L"Turquoise film", GetMegaFilterMatrix(2, 46), 7 },
			{ L"Mauve film", GetMegaFilterMatrix(2, 47), 7 },
			{ L"Blush film", GetMegaFilterMatrix(2, 48), 7 },
			{ L"Champagne film", GetMegaFilterMatrix(2, 49), 7 },
			{ L"Espresso film", GetMegaFilterMatrix(2, 50), 7 },
			{ L"Charcoal film", GetMegaFilterMatrix(2, 51), 7 },
			{ L"Ivory film", GetMegaFilterMatrix(2, 52), 7 },
			{ L"Honey film", GetMegaFilterMatrix(2, 53), 7 },
			{ L"Cinnamon film", GetMegaFilterMatrix(2, 54), 7 },
			{ L"Maple film", GetMegaFilterMatrix(2, 55), 7 },
			{ L"Cocoa film", GetMegaFilterMatrix(2, 56), 7 },
			{ L"Cream film", GetMegaFilterMatrix(2, 57), 7 },
			{ L"Cotton candy film", GetMegaFilterMatrix(2, 58), 7 },
			{ L"Neon pink film", GetMegaFilterMatrix(2, 59), 7 },
			{ L"Steel film", GetMegaFilterMatrix(2, 60), 7 },
			{ L"Frost film", GetMegaFilterMatrix(2, 61), 7 },
			{ L"Heat film", GetMegaFilterMatrix(2, 62), 7 },
			{ L"Dusk film", GetMegaFilterMatrix(2, 63), 7 },
			{ L"Dawn film", GetMegaFilterMatrix(2, 64), 7 },
			{ L"Twilight film", GetMegaFilterMatrix(2, 65), 7 },
			{ L"Midnight film", GetMegaFilterMatrix(2, 66), 7 },
			{ L"Jungle film", GetMegaFilterMatrix(2, 67), 7 },
			{ L"Desert film", GetMegaFilterMatrix(2, 68), 7 },
			{ L"Coastal film", GetMegaFilterMatrix(2, 69), 7 },
			{ L"Blockbuster film", GetMegaFilterMatrix(2, 70), 7 },
			{ L"Polaroid film", GetMegaFilterMatrix(2, 71), 7 },
			{ L"Kodachrome film", GetMegaFilterMatrix(2, 72), 7 },
			{ L"Vaporwave film", GetMegaFilterMatrix(2, 73), 7 },
			{ L"Blueprint film", GetMegaFilterMatrix(2, 74), 7 },
			{ L"Acid film", GetMegaFilterMatrix(2, 75), 7 },
			{ L"Matrix film", GetMegaFilterMatrix(2, 76), 7 },
			{ L"Portrait film", GetMegaFilterMatrix(2, 77), 7 },
			{ L"Old money film", GetMegaFilterMatrix(2, 78), 7 },
			{ L"Dark academia film", GetMegaFilterMatrix(2, 79), 7 },
			{ L"Orange and teal film", GetMegaFilterMatrix(2, 80), 7 },
			{ L"Vivid neon", GetMegaFilterMatrix(3, 0), 7 },
			{ L"Warmth neon", GetMegaFilterMatrix(3, 1), 7 },
			{ L"Cool neon", GetMegaFilterMatrix(3, 2), 7 },
			{ L"Golden hour neon", GetMegaFilterMatrix(3, 3), 7 },
			{ L"Sunset neon", GetMegaFilterMatrix(3, 4), 7 },
			{ L"Cinema neon", GetMegaFilterMatrix(3, 5), 7 },
			{ L"Teal neon", GetMegaFilterMatrix(3, 6), 7 },
			{ L"Vintage neon", GetMegaFilterMatrix(3, 7), 7 },
			{ L"Faded neon", GetMegaFilterMatrix(3, 8), 7 },
			{ L"Matte neon", GetMegaFilterMatrix(3, 9), 7 },
			{ L"Rose neon", GetMegaFilterMatrix(3, 10), 7 },
			{ L"Forest neon", GetMegaFilterMatrix(3, 11), 7 },
			{ L"Sea neon", GetMegaFilterMatrix(3, 12), 7 },
			{ L"Night neon", GetMegaFilterMatrix(3, 13), 7 },
			{ L"Sepia neon", GetMegaFilterMatrix(3, 14), 7 },
			{ L"Mono neon", GetMegaFilterMatrix(3, 15), 7 },
			{ L"Noir neon", GetMegaFilterMatrix(3, 16), 7 },
			{ L"Silver neon", GetMegaFilterMatrix(3, 17), 7 },
			{ L"Clear neon", GetMegaFilterMatrix(3, 18), 7 },
			{ L"Autumn neon", GetMegaFilterMatrix(3, 19), 7 },
			{ L"Spring neon", GetMegaFilterMatrix(3, 20), 7 },
			{ L"Winter neon", GetMegaFilterMatrix(3, 21), 7 },
			{ L"Cyberpunk neon", GetMegaFilterMatrix(3, 22), 7 },
			{ L"Lavender neon", GetMegaFilterMatrix(3, 23), 7 },
			{ L"Copper neon", GetMegaFilterMatrix(3, 24), 7 },
			{ L"Moonlight neon", GetMegaFilterMatrix(3, 25), 7 },
			{ L"Bubblegum neon", GetMegaFilterMatrix(3, 26), 7 },
			{ L"Pastel neon", GetMegaFilterMatrix(3, 27), 7 },
			{ L"Sakura neon", GetMegaFilterMatrix(3, 28), 7 },
			{ L"Matcha neon", GetMegaFilterMatrix(3, 29), 7 },
			{ L"Mocha neon", GetMegaFilterMatrix(3, 30), 7 },
			{ L"Caramel neon", GetMegaFilterMatrix(3, 31), 7 },
			{ L"Peach neon", GetMegaFilterMatrix(3, 32), 7 },
			{ L"Mint neon", GetMegaFilterMatrix(3, 33), 7 },
			{ L"Lemon neon", GetMegaFilterMatrix(3, 34), 7 },
			{ L"Berry neon", GetMegaFilterMatrix(3, 35), 7 },
			{ L"Sky neon", GetMegaFilterMatrix(3, 36), 7 },
			{ L"Denim neon", GetMegaFilterMatrix(3, 37), 7 },
			{ L"Sage neon", GetMegaFilterMatrix(3, 38), 7 },
			{ L"Olive neon", GetMegaFilterMatrix(3, 39), 7 },
			{ L"Sand neon", GetMegaFilterMatrix(3, 40), 7 },
			{ L"Clay neon", GetMegaFilterMatrix(3, 41), 7 },
			{ L"Rust neon", GetMegaFilterMatrix(3, 42), 7 },
			{ L"Burgundy neon", GetMegaFilterMatrix(3, 43), 7 },
			{ L"Plum neon", GetMegaFilterMatrix(3, 44), 7 },
			{ L"Cobalt neon", GetMegaFilterMatrix(3, 45), 7 },
			{ L"Turquoise neon", GetMegaFilterMatrix(3, 46), 7 },
			{ L"Mauve neon", GetMegaFilterMatrix(3, 47), 7 },
			{ L"Blush neon", GetMegaFilterMatrix(3, 48), 7 },
			{ L"Champagne neon", GetMegaFilterMatrix(3, 49), 7 },
			{ L"Espresso neon", GetMegaFilterMatrix(3, 50), 7 },
			{ L"Charcoal neon", GetMegaFilterMatrix(3, 51), 7 },
			{ L"Ivory neon", GetMegaFilterMatrix(3, 52), 7 },
			{ L"Honey neon", GetMegaFilterMatrix(3, 53), 7 },
			{ L"Cinnamon neon", GetMegaFilterMatrix(3, 54), 7 },
			{ L"Maple neon", GetMegaFilterMatrix(3, 55), 7 },
			{ L"Cocoa neon", GetMegaFilterMatrix(3, 56), 7 },
			{ L"Cream neon", GetMegaFilterMatrix(3, 57), 7 },
			{ L"Cotton candy neon", GetMegaFilterMatrix(3, 58), 7 },
			{ L"Neon pink neon", GetMegaFilterMatrix(3, 59), 7 },
			{ L"Steel neon", GetMegaFilterMatrix(3, 60), 7 },
			{ L"Frost neon", GetMegaFilterMatrix(3, 61), 7 },
			{ L"Heat neon", GetMegaFilterMatrix(3, 62), 7 },
			{ L"Dusk neon", GetMegaFilterMatrix(3, 63), 7 },
			{ L"Dawn neon", GetMegaFilterMatrix(3, 64), 7 },
			{ L"Twilight neon", GetMegaFilterMatrix(3, 65), 7 },
			{ L"Midnight neon", GetMegaFilterMatrix(3, 66), 7 },
			{ L"Jungle neon", GetMegaFilterMatrix(3, 67), 7 },
			{ L"Desert neon", GetMegaFilterMatrix(3, 68), 7 },
			{ L"Coastal neon", GetMegaFilterMatrix(3, 69), 7 },
			{ L"Blockbuster neon", GetMegaFilterMatrix(3, 70), 7 },
			{ L"Polaroid neon", GetMegaFilterMatrix(3, 71), 7 },
			{ L"Kodachrome neon", GetMegaFilterMatrix(3, 72), 7 },
			{ L"Vaporwave neon", GetMegaFilterMatrix(3, 73), 7 },
			{ L"Blueprint neon", GetMegaFilterMatrix(3, 74), 7 },
			{ L"Acid neon", GetMegaFilterMatrix(3, 75), 7 },
			{ L"Matrix neon", GetMegaFilterMatrix(3, 76), 7 },
			{ L"Portrait neon", GetMegaFilterMatrix(3, 77), 7 },
			{ L"Old money neon", GetMegaFilterMatrix(3, 78), 7 },
			{ L"Dark academia neon", GetMegaFilterMatrix(3, 79), 7 },
			{ L"Orange and teal neon", GetMegaFilterMatrix(3, 80), 7 },
			{ L"Vivid pastel", GetMegaFilterMatrix(4, 0), 7 },
			{ L"Warmth pastel", GetMegaFilterMatrix(4, 1), 7 },
			{ L"Cool pastel", GetMegaFilterMatrix(4, 2), 7 },
			{ L"Golden hour pastel", GetMegaFilterMatrix(4, 3), 7 },
			{ L"Sunset pastel", GetMegaFilterMatrix(4, 4), 7 },
			{ L"Cinema pastel", GetMegaFilterMatrix(4, 5), 7 },
			{ L"Teal pastel", GetMegaFilterMatrix(4, 6), 7 },
			{ L"Vintage pastel", GetMegaFilterMatrix(4, 7), 7 },
			{ L"Faded pastel", GetMegaFilterMatrix(4, 8), 7 },
			{ L"Matte pastel", GetMegaFilterMatrix(4, 9), 7 },
			{ L"Rose pastel", GetMegaFilterMatrix(4, 10), 7 },
			{ L"Forest pastel", GetMegaFilterMatrix(4, 11), 7 },
			{ L"Sea pastel", GetMegaFilterMatrix(4, 12), 7 },
			{ L"Night pastel", GetMegaFilterMatrix(4, 13), 7 },
			{ L"Sepia pastel", GetMegaFilterMatrix(4, 14), 7 },
			{ L"Mono pastel", GetMegaFilterMatrix(4, 15), 7 },
			{ L"Noir pastel", GetMegaFilterMatrix(4, 16), 7 },
			{ L"Silver pastel", GetMegaFilterMatrix(4, 17), 7 },
			{ L"Clear pastel", GetMegaFilterMatrix(4, 18), 7 },
			{ L"Autumn pastel", GetMegaFilterMatrix(4, 19), 7 },
			{ L"Spring pastel", GetMegaFilterMatrix(4, 20), 7 },
			{ L"Winter pastel", GetMegaFilterMatrix(4, 21), 7 },
			{ L"Cyberpunk pastel", GetMegaFilterMatrix(4, 22), 7 },
			{ L"Lavender pastel", GetMegaFilterMatrix(4, 23), 7 },
			{ L"Copper pastel", GetMegaFilterMatrix(4, 24), 7 },
			{ L"Moonlight pastel", GetMegaFilterMatrix(4, 25), 7 },
			{ L"Bubblegum pastel", GetMegaFilterMatrix(4, 26), 7 },
			{ L"Pastel pastel", GetMegaFilterMatrix(4, 27), 7 },
			{ L"Sakura pastel", GetMegaFilterMatrix(4, 28), 7 },
			{ L"Matcha pastel", GetMegaFilterMatrix(4, 29), 7 },
			{ L"Mocha pastel", GetMegaFilterMatrix(4, 30), 7 },
			{ L"Caramel pastel", GetMegaFilterMatrix(4, 31), 7 },
			{ L"Peach pastel", GetMegaFilterMatrix(4, 32), 7 },
			{ L"Mint pastel", GetMegaFilterMatrix(4, 33), 7 },
			{ L"Lemon pastel", GetMegaFilterMatrix(4, 34), 7 },
			{ L"Berry pastel", GetMegaFilterMatrix(4, 35), 7 },
			{ L"Sky pastel", GetMegaFilterMatrix(4, 36), 7 },
			{ L"Denim pastel", GetMegaFilterMatrix(4, 37), 7 },
			{ L"Sage pastel", GetMegaFilterMatrix(4, 38), 7 },
			{ L"Olive pastel", GetMegaFilterMatrix(4, 39), 7 },
			{ L"Sand pastel", GetMegaFilterMatrix(4, 40), 7 },
			{ L"Clay pastel", GetMegaFilterMatrix(4, 41), 7 },
			{ L"Rust pastel", GetMegaFilterMatrix(4, 42), 7 },
			{ L"Burgundy pastel", GetMegaFilterMatrix(4, 43), 7 },
			{ L"Plum pastel", GetMegaFilterMatrix(4, 44), 7 },
			{ L"Cobalt pastel", GetMegaFilterMatrix(4, 45), 7 },
			{ L"Turquoise pastel", GetMegaFilterMatrix(4, 46), 7 },
			{ L"Mauve pastel", GetMegaFilterMatrix(4, 47), 7 },
			{ L"Blush pastel", GetMegaFilterMatrix(4, 48), 7 },
			{ L"Champagne pastel", GetMegaFilterMatrix(4, 49), 7 },
			{ L"Espresso pastel", GetMegaFilterMatrix(4, 50), 7 },
			{ L"Charcoal pastel", GetMegaFilterMatrix(4, 51), 7 },
			{ L"Ivory pastel", GetMegaFilterMatrix(4, 52), 7 },
			{ L"Honey pastel", GetMegaFilterMatrix(4, 53), 7 },
			{ L"Cinnamon pastel", GetMegaFilterMatrix(4, 54), 7 },
			{ L"Maple pastel", GetMegaFilterMatrix(4, 55), 7 },
			{ L"Cocoa pastel", GetMegaFilterMatrix(4, 56), 7 },
			{ L"Cream pastel", GetMegaFilterMatrix(4, 57), 7 },
			{ L"Cotton candy pastel", GetMegaFilterMatrix(4, 58), 7 },
			{ L"Neon pink pastel", GetMegaFilterMatrix(4, 59), 7 },
			{ L"Steel pastel", GetMegaFilterMatrix(4, 60), 7 },
			{ L"Frost pastel", GetMegaFilterMatrix(4, 61), 7 },
			{ L"Heat pastel", GetMegaFilterMatrix(4, 62), 7 },
			{ L"Dusk pastel", GetMegaFilterMatrix(4, 63), 7 },
			{ L"Dawn pastel", GetMegaFilterMatrix(4, 64), 7 },
			{ L"Twilight pastel", GetMegaFilterMatrix(4, 65), 7 },
			{ L"Midnight pastel", GetMegaFilterMatrix(4, 66), 7 },
			{ L"Jungle pastel", GetMegaFilterMatrix(4, 67), 7 },
			{ L"Desert pastel", GetMegaFilterMatrix(4, 68), 7 },
			{ L"Coastal pastel", GetMegaFilterMatrix(4, 69), 7 },
			{ L"Blockbuster pastel", GetMegaFilterMatrix(4, 70), 7 },
			{ L"Polaroid pastel", GetMegaFilterMatrix(4, 71), 7 },
			{ L"Kodachrome pastel", GetMegaFilterMatrix(4, 72), 7 },
			{ L"Vaporwave pastel", GetMegaFilterMatrix(4, 73), 7 },
			{ L"Blueprint pastel", GetMegaFilterMatrix(4, 74), 7 },
			{ L"Acid pastel", GetMegaFilterMatrix(4, 75), 7 },
			{ L"Matrix pastel", GetMegaFilterMatrix(4, 76), 7 },
			{ L"Portrait pastel", GetMegaFilterMatrix(4, 77), 7 },
			{ L"Old money pastel", GetMegaFilterMatrix(4, 78), 7 },
			{ L"Dark academia pastel", GetMegaFilterMatrix(4, 79), 7 },
			{ L"Orange and teal pastel", GetMegaFilterMatrix(4, 80), 7 },
			{ L"Vivid retro", GetMegaFilterMatrix(5, 0), 7 },
			{ L"Warmth retro", GetMegaFilterMatrix(5, 1), 7 },
			{ L"Cool retro", GetMegaFilterMatrix(5, 2), 7 },
			{ L"Golden hour retro", GetMegaFilterMatrix(5, 3), 7 },
			{ L"Sunset retro", GetMegaFilterMatrix(5, 4), 7 },
			{ L"Cinema retro", GetMegaFilterMatrix(5, 5), 7 },
			{ L"Teal retro", GetMegaFilterMatrix(5, 6), 7 },
			{ L"Vintage retro", GetMegaFilterMatrix(5, 7), 7 },
			{ L"Faded retro", GetMegaFilterMatrix(5, 8), 7 },
			{ L"Matte retro", GetMegaFilterMatrix(5, 9), 7 },
			{ L"Rose retro", GetMegaFilterMatrix(5, 10), 7 },
			{ L"Forest retro", GetMegaFilterMatrix(5, 11), 7 },
			{ L"Sea retro", GetMegaFilterMatrix(5, 12), 7 },
			{ L"Night retro", GetMegaFilterMatrix(5, 13), 7 },
			{ L"Sepia retro", GetMegaFilterMatrix(5, 14), 7 },
			{ L"Mono retro", GetMegaFilterMatrix(5, 15), 7 },
			{ L"Noir retro", GetMegaFilterMatrix(5, 16), 7 },
			{ L"Silver retro", GetMegaFilterMatrix(5, 17), 7 },
			{ L"Clear retro", GetMegaFilterMatrix(5, 18), 7 },
			{ L"Autumn retro", GetMegaFilterMatrix(5, 19), 7 },
			{ L"Spring retro", GetMegaFilterMatrix(5, 20), 7 },
			{ L"Winter retro", GetMegaFilterMatrix(5, 21), 7 },
			{ L"Cyberpunk retro", GetMegaFilterMatrix(5, 22), 7 },
			{ L"Lavender retro", GetMegaFilterMatrix(5, 23), 7 },
			{ L"Copper retro", GetMegaFilterMatrix(5, 24), 7 },
			{ L"Moonlight retro", GetMegaFilterMatrix(5, 25), 7 },
			{ L"Bubblegum retro", GetMegaFilterMatrix(5, 26), 7 },
			{ L"Pastel retro", GetMegaFilterMatrix(5, 27), 7 },
			{ L"Sakura retro", GetMegaFilterMatrix(5, 28), 7 },
			{ L"Matcha retro", GetMegaFilterMatrix(5, 29), 7 },
			{ L"Mocha retro", GetMegaFilterMatrix(5, 30), 7 },
			{ L"Caramel retro", GetMegaFilterMatrix(5, 31), 7 },
			{ L"Peach retro", GetMegaFilterMatrix(5, 32), 7 },
			{ L"Mint retro", GetMegaFilterMatrix(5, 33), 7 },
			{ L"Lemon retro", GetMegaFilterMatrix(5, 34), 7 },
			{ L"Berry retro", GetMegaFilterMatrix(5, 35), 7 },
			{ L"Sky retro", GetMegaFilterMatrix(5, 36), 7 },
			{ L"Denim retro", GetMegaFilterMatrix(5, 37), 7 },
			{ L"Sage retro", GetMegaFilterMatrix(5, 38), 7 },
			{ L"Olive retro", GetMegaFilterMatrix(5, 39), 7 },
			{ L"Sand retro", GetMegaFilterMatrix(5, 40), 7 },
			{ L"Clay retro", GetMegaFilterMatrix(5, 41), 7 },
			{ L"Rust retro", GetMegaFilterMatrix(5, 42), 7 },
			{ L"Burgundy retro", GetMegaFilterMatrix(5, 43), 7 },
			{ L"Plum retro", GetMegaFilterMatrix(5, 44), 7 },
			{ L"Cobalt retro", GetMegaFilterMatrix(5, 45), 7 },
			{ L"Turquoise retro", GetMegaFilterMatrix(5, 46), 7 },
			{ L"Mauve retro", GetMegaFilterMatrix(5, 47), 7 },
			{ L"Blush retro", GetMegaFilterMatrix(5, 48), 7 },
			{ L"Champagne retro", GetMegaFilterMatrix(5, 49), 7 },
			{ L"Espresso retro", GetMegaFilterMatrix(5, 50), 7 },
			{ L"Charcoal retro", GetMegaFilterMatrix(5, 51), 7 },
			{ L"Ivory retro", GetMegaFilterMatrix(5, 52), 7 },
			{ L"Honey retro", GetMegaFilterMatrix(5, 53), 7 },
			{ L"Cinnamon retro", GetMegaFilterMatrix(5, 54), 7 },
			{ L"Maple retro", GetMegaFilterMatrix(5, 55), 7 },
			{ L"Cocoa retro", GetMegaFilterMatrix(5, 56), 7 },
			{ L"Cream retro", GetMegaFilterMatrix(5, 57), 7 },
			{ L"Cotton candy retro", GetMegaFilterMatrix(5, 58), 7 },
			{ L"Neon pink retro", GetMegaFilterMatrix(5, 59), 7 },
			{ L"Steel retro", GetMegaFilterMatrix(5, 60), 7 },
			{ L"Frost retro", GetMegaFilterMatrix(5, 61), 7 },
			{ L"Heat retro", GetMegaFilterMatrix(5, 62), 7 },
			{ L"Dusk retro", GetMegaFilterMatrix(5, 63), 7 },
			{ L"Dawn retro", GetMegaFilterMatrix(5, 64), 7 },
			{ L"Twilight retro", GetMegaFilterMatrix(5, 65), 7 },
			{ L"Midnight retro", GetMegaFilterMatrix(5, 66), 7 },
			{ L"Jungle retro", GetMegaFilterMatrix(5, 67), 7 },
			{ L"Desert retro", GetMegaFilterMatrix(5, 68), 7 },
			{ L"Coastal retro", GetMegaFilterMatrix(5, 69), 7 },
			{ L"Blockbuster retro", GetMegaFilterMatrix(5, 70), 7 },
			{ L"Polaroid retro", GetMegaFilterMatrix(5, 71), 7 },
			{ L"Kodachrome retro", GetMegaFilterMatrix(5, 72), 7 },
			{ L"Vaporwave retro", GetMegaFilterMatrix(5, 73), 7 },
			{ L"Blueprint retro", GetMegaFilterMatrix(5, 74), 7 },
			{ L"Acid retro", GetMegaFilterMatrix(5, 75), 7 },
			{ L"Matrix retro", GetMegaFilterMatrix(5, 76), 7 },
			{ L"Portrait retro", GetMegaFilterMatrix(5, 77), 7 },
			{ L"Old money retro", GetMegaFilterMatrix(5, 78), 7 },
			{ L"Dark academia retro", GetMegaFilterMatrix(5, 79), 7 },
			{ L"Orange and teal retro", GetMegaFilterMatrix(5, 80), 7 },
			{ L"Vivid vivid", GetMegaFilterMatrix(6, 0), 7 },
			{ L"Warmth vivid", GetMegaFilterMatrix(6, 1), 7 },
			{ L"Cool vivid", GetMegaFilterMatrix(6, 2), 7 },
			{ L"Golden hour vivid", GetMegaFilterMatrix(6, 3), 7 },
			{ L"Sunset vivid", GetMegaFilterMatrix(6, 4), 7 },
			{ L"Cinema vivid", GetMegaFilterMatrix(6, 5), 7 },
			{ L"Teal vivid", GetMegaFilterMatrix(6, 6), 7 },
			{ L"Vintage vivid", GetMegaFilterMatrix(6, 7), 7 },
			{ L"Faded vivid", GetMegaFilterMatrix(6, 8), 7 },
			{ L"Matte vivid", GetMegaFilterMatrix(6, 9), 7 },
			{ L"Rose vivid", GetMegaFilterMatrix(6, 10), 7 },
			{ L"Forest vivid", GetMegaFilterMatrix(6, 11), 7 },
			{ L"Sea vivid", GetMegaFilterMatrix(6, 12), 7 },
			{ L"Night vivid", GetMegaFilterMatrix(6, 13), 7 },
			{ L"Sepia vivid", GetMegaFilterMatrix(6, 14), 7 },
			{ L"Mono vivid", GetMegaFilterMatrix(6, 15), 7 },
			{ L"Noir vivid", GetMegaFilterMatrix(6, 16), 7 },
			{ L"Silver vivid", GetMegaFilterMatrix(6, 17), 7 },
			{ L"Clear vivid", GetMegaFilterMatrix(6, 18), 7 },
			{ L"Autumn vivid", GetMegaFilterMatrix(6, 19), 7 },
			{ L"Spring vivid", GetMegaFilterMatrix(6, 20), 7 },
			{ L"Winter vivid", GetMegaFilterMatrix(6, 21), 7 },
			{ L"Cyberpunk vivid", GetMegaFilterMatrix(6, 22), 7 },
			{ L"Lavender vivid", GetMegaFilterMatrix(6, 23), 7 },
			{ L"Copper vivid", GetMegaFilterMatrix(6, 24), 7 },
			{ L"Moonlight vivid", GetMegaFilterMatrix(6, 25), 7 },
			{ L"Bubblegum vivid", GetMegaFilterMatrix(6, 26), 7 },
			{ L"Pastel vivid", GetMegaFilterMatrix(6, 27), 7 },
			{ L"Sakura vivid", GetMegaFilterMatrix(6, 28), 7 },
			{ L"Matcha vivid", GetMegaFilterMatrix(6, 29), 7 },
			{ L"Mocha vivid", GetMegaFilterMatrix(6, 30), 7 },
			{ L"Caramel vivid", GetMegaFilterMatrix(6, 31), 7 },
			{ L"Peach vivid", GetMegaFilterMatrix(6, 32), 7 },
			{ L"Mint vivid", GetMegaFilterMatrix(6, 33), 7 },
			{ L"Lemon vivid", GetMegaFilterMatrix(6, 34), 7 },
			{ L"Berry vivid", GetMegaFilterMatrix(6, 35), 7 },
			{ L"Sky vivid", GetMegaFilterMatrix(6, 36), 7 },
			{ L"Denim vivid", GetMegaFilterMatrix(6, 37), 7 },
			{ L"Sage vivid", GetMegaFilterMatrix(6, 38), 7 },
			{ L"Olive vivid", GetMegaFilterMatrix(6, 39), 7 },
			{ L"Sand vivid", GetMegaFilterMatrix(6, 40), 7 },
			{ L"Clay vivid", GetMegaFilterMatrix(6, 41), 7 },
			{ L"Rust vivid", GetMegaFilterMatrix(6, 42), 7 },
			{ L"Burgundy vivid", GetMegaFilterMatrix(6, 43), 7 },
			{ L"Plum vivid", GetMegaFilterMatrix(6, 44), 7 },
			{ L"Cobalt vivid", GetMegaFilterMatrix(6, 45), 7 },
			{ L"Turquoise vivid", GetMegaFilterMatrix(6, 46), 7 },
			{ L"Mauve vivid", GetMegaFilterMatrix(6, 47), 7 },
			{ L"Blush vivid", GetMegaFilterMatrix(6, 48), 7 },
			{ L"Champagne vivid", GetMegaFilterMatrix(6, 49), 7 },
			{ L"Espresso vivid", GetMegaFilterMatrix(6, 50), 7 },
			{ L"Charcoal vivid", GetMegaFilterMatrix(6, 51), 7 },
			{ L"Ivory vivid", GetMegaFilterMatrix(6, 52), 7 },
			{ L"Honey vivid", GetMegaFilterMatrix(6, 53), 7 },
			{ L"Cinnamon vivid", GetMegaFilterMatrix(6, 54), 7 },
			{ L"Maple vivid", GetMegaFilterMatrix(6, 55), 7 },
			{ L"Cocoa vivid", GetMegaFilterMatrix(6, 56), 7 },
			{ L"Cream vivid", GetMegaFilterMatrix(6, 57), 7 },
			{ L"Cotton candy vivid", GetMegaFilterMatrix(6, 58), 7 },
			{ L"Neon pink vivid", GetMegaFilterMatrix(6, 59), 7 },
			{ L"Steel vivid", GetMegaFilterMatrix(6, 60), 7 },
			{ L"Frost vivid", GetMegaFilterMatrix(6, 61), 7 },
			{ L"Heat vivid", GetMegaFilterMatrix(6, 62), 7 },
			{ L"Dusk vivid", GetMegaFilterMatrix(6, 63), 7 },
			{ L"Dawn vivid", GetMegaFilterMatrix(6, 64), 7 },
			{ L"Twilight vivid", GetMegaFilterMatrix(6, 65), 7 },
			{ L"Midnight vivid", GetMegaFilterMatrix(6, 66), 7 },
			{ L"Jungle vivid", GetMegaFilterMatrix(6, 67), 7 },
			{ L"Desert vivid", GetMegaFilterMatrix(6, 68), 7 },
			{ L"Coastal vivid", GetMegaFilterMatrix(6, 69), 7 },
			{ L"Blockbuster vivid", GetMegaFilterMatrix(6, 70), 7 },
			{ L"Polaroid vivid", GetMegaFilterMatrix(6, 71), 7 },
			{ L"Kodachrome vivid", GetMegaFilterMatrix(6, 72), 7 },
			{ L"Vaporwave vivid", GetMegaFilterMatrix(6, 73), 7 },
			{ L"Blueprint vivid", GetMegaFilterMatrix(6, 74), 7 },
			{ L"Acid vivid", GetMegaFilterMatrix(6, 75), 7 },
			{ L"Matrix vivid", GetMegaFilterMatrix(6, 76), 7 },
			{ L"Portrait vivid", GetMegaFilterMatrix(6, 77), 7 },
			{ L"Old money vivid", GetMegaFilterMatrix(6, 78), 7 },
			{ L"Dark academia vivid", GetMegaFilterMatrix(6, 79), 7 },
			{ L"Orange and teal vivid", GetMegaFilterMatrix(6, 80), 7 },
			{ L"Vivid matte", GetMegaFilterMatrix(7, 0), 7 },
			{ L"Warmth matte", GetMegaFilterMatrix(7, 1), 7 },
			{ L"Cool matte", GetMegaFilterMatrix(7, 2), 7 },
			{ L"Golden hour matte", GetMegaFilterMatrix(7, 3), 7 },
			{ L"Sunset matte", GetMegaFilterMatrix(7, 4), 7 },
			{ L"Cinema matte", GetMegaFilterMatrix(7, 5), 7 },
			{ L"Teal matte", GetMegaFilterMatrix(7, 6), 7 },
			{ L"Vintage matte", GetMegaFilterMatrix(7, 7), 7 },
			{ L"Faded matte", GetMegaFilterMatrix(7, 8), 7 },
			{ L"Matte matte", GetMegaFilterMatrix(7, 9), 7 },
			{ L"Rose matte", GetMegaFilterMatrix(7, 10), 7 },
			{ L"Forest matte", GetMegaFilterMatrix(7, 11), 7 },
			{ L"Sea matte", GetMegaFilterMatrix(7, 12), 7 },
			{ L"Night matte", GetMegaFilterMatrix(7, 13), 7 },
			{ L"Sepia matte", GetMegaFilterMatrix(7, 14), 7 },
			{ L"Mono matte", GetMegaFilterMatrix(7, 15), 7 },
			{ L"Noir matte", GetMegaFilterMatrix(7, 16), 7 },
			{ L"Silver matte", GetMegaFilterMatrix(7, 17), 7 },
			{ L"Clear matte", GetMegaFilterMatrix(7, 18), 7 },
			{ L"Autumn matte", GetMegaFilterMatrix(7, 19), 7 },
			{ L"Spring matte", GetMegaFilterMatrix(7, 20), 7 },
			{ L"Winter matte", GetMegaFilterMatrix(7, 21), 7 },
			{ L"Cyberpunk matte", GetMegaFilterMatrix(7, 22), 7 },
			{ L"Lavender matte", GetMegaFilterMatrix(7, 23), 7 },
			{ L"Copper matte", GetMegaFilterMatrix(7, 24), 7 },
			{ L"Moonlight matte", GetMegaFilterMatrix(7, 25), 7 },
			{ L"Bubblegum matte", GetMegaFilterMatrix(7, 26), 7 },
			{ L"Pastel matte", GetMegaFilterMatrix(7, 27), 7 },
			{ L"Sakura matte", GetMegaFilterMatrix(7, 28), 7 },
			{ L"Matcha matte", GetMegaFilterMatrix(7, 29), 7 },
			{ L"Mocha matte", GetMegaFilterMatrix(7, 30), 7 },
			{ L"Caramel matte", GetMegaFilterMatrix(7, 31), 7 },
			{ L"Peach matte", GetMegaFilterMatrix(7, 32), 7 },
			{ L"Mint matte", GetMegaFilterMatrix(7, 33), 7 },
			{ L"Lemon matte", GetMegaFilterMatrix(7, 34), 7 },
			{ L"Berry matte", GetMegaFilterMatrix(7, 35), 7 },
			{ L"Sky matte", GetMegaFilterMatrix(7, 36), 7 },
			{ L"Denim matte", GetMegaFilterMatrix(7, 37), 7 },
			{ L"Sage matte", GetMegaFilterMatrix(7, 38), 7 },
			{ L"Olive matte", GetMegaFilterMatrix(7, 39), 7 },
			{ L"Sand matte", GetMegaFilterMatrix(7, 40), 7 },
			{ L"Clay matte", GetMegaFilterMatrix(7, 41), 7 },
			{ L"Rust matte", GetMegaFilterMatrix(7, 42), 7 },
			{ L"Burgundy matte", GetMegaFilterMatrix(7, 43), 7 },
			{ L"Plum matte", GetMegaFilterMatrix(7, 44), 7 },
			{ L"Cobalt matte", GetMegaFilterMatrix(7, 45), 7 },
			{ L"Turquoise matte", GetMegaFilterMatrix(7, 46), 7 },
			{ L"Mauve matte", GetMegaFilterMatrix(7, 47), 7 },
			{ L"Blush matte", GetMegaFilterMatrix(7, 48), 7 },
			{ L"Champagne matte", GetMegaFilterMatrix(7, 49), 7 },
			{ L"Espresso matte", GetMegaFilterMatrix(7, 50), 7 },
			{ L"Charcoal matte", GetMegaFilterMatrix(7, 51), 7 },
			{ L"Ivory matte", GetMegaFilterMatrix(7, 52), 7 },
			{ L"Honey matte", GetMegaFilterMatrix(7, 53), 7 },
			{ L"Cinnamon matte", GetMegaFilterMatrix(7, 54), 7 },
			{ L"Maple matte", GetMegaFilterMatrix(7, 55), 7 },
			{ L"Cocoa matte", GetMegaFilterMatrix(7, 56), 7 },
			{ L"Cream matte", GetMegaFilterMatrix(7, 57), 7 },
			{ L"Cotton candy matte", GetMegaFilterMatrix(7, 58), 7 },
			{ L"Neon pink matte", GetMegaFilterMatrix(7, 59), 7 },
			{ L"Steel matte", GetMegaFilterMatrix(7, 60), 7 },
			{ L"Frost matte", GetMegaFilterMatrix(7, 61), 7 },
			{ L"Heat matte", GetMegaFilterMatrix(7, 62), 7 },
			{ L"Dusk matte", GetMegaFilterMatrix(7, 63), 7 },
			{ L"Dawn matte", GetMegaFilterMatrix(7, 64), 7 },
			{ L"Twilight matte", GetMegaFilterMatrix(7, 65), 7 },
			{ L"Midnight matte", GetMegaFilterMatrix(7, 66), 7 },
			{ L"Jungle matte", GetMegaFilterMatrix(7, 67), 7 },
			{ L"Desert matte", GetMegaFilterMatrix(7, 68), 7 },
			{ L"Coastal matte", GetMegaFilterMatrix(7, 69), 7 },
			{ L"Blockbuster matte", GetMegaFilterMatrix(7, 70), 7 },
			{ L"Polaroid matte", GetMegaFilterMatrix(7, 71), 7 },
			{ L"Kodachrome matte", GetMegaFilterMatrix(7, 72), 7 },
			{ L"Vaporwave matte", GetMegaFilterMatrix(7, 73), 7 },
			{ L"Blueprint matte", GetMegaFilterMatrix(7, 74), 7 },
			{ L"Acid matte", GetMegaFilterMatrix(7, 75), 7 },
			{ L"Matrix matte", GetMegaFilterMatrix(7, 76), 7 },
			{ L"Portrait matte", GetMegaFilterMatrix(7, 77), 7 },
			{ L"Old money matte", GetMegaFilterMatrix(7, 78), 7 },
			{ L"Dark academia matte", GetMegaFilterMatrix(7, 79), 7 },
			{ L"Orange and teal matte", GetMegaFilterMatrix(7, 80), 7 },
			{ L"Vivid cinema", GetMegaFilterMatrix(8, 0), 7 },
			{ L"Warmth cinema", GetMegaFilterMatrix(8, 1), 7 },
			{ L"Cool cinema", GetMegaFilterMatrix(8, 2), 7 },
			{ L"Golden hour cinema", GetMegaFilterMatrix(8, 3), 7 },
			{ L"Sunset cinema", GetMegaFilterMatrix(8, 4), 7 },
			{ L"Cinema cinema", GetMegaFilterMatrix(8, 5), 7 },
			{ L"Teal cinema", GetMegaFilterMatrix(8, 6), 7 },
			{ L"Vintage cinema", GetMegaFilterMatrix(8, 7), 7 },
			{ L"Faded cinema", GetMegaFilterMatrix(8, 8), 7 },
			{ L"Matte cinema", GetMegaFilterMatrix(8, 9), 7 },
			{ L"Rose cinema", GetMegaFilterMatrix(8, 10), 7 },
			{ L"Forest cinema", GetMegaFilterMatrix(8, 11), 7 },
			{ L"Sea cinema", GetMegaFilterMatrix(8, 12), 7 },
			{ L"Night cinema", GetMegaFilterMatrix(8, 13), 7 },
			{ L"Sepia cinema", GetMegaFilterMatrix(8, 14), 7 },
			{ L"Mono cinema", GetMegaFilterMatrix(8, 15), 7 },
			{ L"Noir cinema", GetMegaFilterMatrix(8, 16), 7 },
			{ L"Silver cinema", GetMegaFilterMatrix(8, 17), 7 },
			{ L"Clear cinema", GetMegaFilterMatrix(8, 18), 7 },
			{ L"Autumn cinema", GetMegaFilterMatrix(8, 19), 7 },
			{ L"Spring cinema", GetMegaFilterMatrix(8, 20), 7 },
			{ L"Winter cinema", GetMegaFilterMatrix(8, 21), 7 },
			{ L"Cyberpunk cinema", GetMegaFilterMatrix(8, 22), 7 },
			{ L"Lavender cinema", GetMegaFilterMatrix(8, 23), 7 },
			{ L"Copper cinema", GetMegaFilterMatrix(8, 24), 7 },
			{ L"Moonlight cinema", GetMegaFilterMatrix(8, 25), 7 },
			{ L"Bubblegum cinema", GetMegaFilterMatrix(8, 26), 7 },
			{ L"Pastel cinema", GetMegaFilterMatrix(8, 27), 7 },
			{ L"Sakura cinema", GetMegaFilterMatrix(8, 28), 7 },
			{ L"Matcha cinema", GetMegaFilterMatrix(8, 29), 7 },
			{ L"Mocha cinema", GetMegaFilterMatrix(8, 30), 7 },
			{ L"Caramel cinema", GetMegaFilterMatrix(8, 31), 7 },
			{ L"Peach cinema", GetMegaFilterMatrix(8, 32), 7 },
			{ L"Mint cinema", GetMegaFilterMatrix(8, 33), 7 },
			{ L"Lemon cinema", GetMegaFilterMatrix(8, 34), 7 },
			{ L"Berry cinema", GetMegaFilterMatrix(8, 35), 7 },
			{ L"Sky cinema", GetMegaFilterMatrix(8, 36), 7 },
			{ L"Denim cinema", GetMegaFilterMatrix(8, 37), 7 },
			{ L"Sage cinema", GetMegaFilterMatrix(8, 38), 7 },
			{ L"Olive cinema", GetMegaFilterMatrix(8, 39), 7 },
			{ L"Sand cinema", GetMegaFilterMatrix(8, 40), 7 },
			{ L"Clay cinema", GetMegaFilterMatrix(8, 41), 7 },
			{ L"Rust cinema", GetMegaFilterMatrix(8, 42), 7 },
			{ L"Burgundy cinema", GetMegaFilterMatrix(8, 43), 7 },
			{ L"Plum cinema", GetMegaFilterMatrix(8, 44), 7 },
			{ L"Cobalt cinema", GetMegaFilterMatrix(8, 45), 7 },
			{ L"Turquoise cinema", GetMegaFilterMatrix(8, 46), 7 },
			{ L"Mauve cinema", GetMegaFilterMatrix(8, 47), 7 },
			{ L"Blush cinema", GetMegaFilterMatrix(8, 48), 7 },
			{ L"Champagne cinema", GetMegaFilterMatrix(8, 49), 7 },
			{ L"Espresso cinema", GetMegaFilterMatrix(8, 50), 7 },
			{ L"Charcoal cinema", GetMegaFilterMatrix(8, 51), 7 },
			{ L"Ivory cinema", GetMegaFilterMatrix(8, 52), 7 },
			{ L"Honey cinema", GetMegaFilterMatrix(8, 53), 7 },
			{ L"Cinnamon cinema", GetMegaFilterMatrix(8, 54), 7 },
			{ L"Maple cinema", GetMegaFilterMatrix(8, 55), 7 },
			{ L"Cocoa cinema", GetMegaFilterMatrix(8, 56), 7 },
			{ L"Cream cinema", GetMegaFilterMatrix(8, 57), 7 },
			{ L"Cotton candy cinema", GetMegaFilterMatrix(8, 58), 7 },
			{ L"Neon pink cinema", GetMegaFilterMatrix(8, 59), 7 },
			{ L"Steel cinema", GetMegaFilterMatrix(8, 60), 7 },
			{ L"Frost cinema", GetMegaFilterMatrix(8, 61), 7 },
			{ L"Heat cinema", GetMegaFilterMatrix(8, 62), 7 },
			{ L"Dusk cinema", GetMegaFilterMatrix(8, 63), 7 },
			{ L"Dawn cinema", GetMegaFilterMatrix(8, 64), 7 },
			{ L"Twilight cinema", GetMegaFilterMatrix(8, 65), 7 },
			{ L"Midnight cinema", GetMegaFilterMatrix(8, 66), 7 },
			{ L"Jungle cinema", GetMegaFilterMatrix(8, 67), 7 },
			{ L"Desert cinema", GetMegaFilterMatrix(8, 68), 7 },
			{ L"Coastal cinema", GetMegaFilterMatrix(8, 69), 7 },
			{ L"Blockbuster cinema", GetMegaFilterMatrix(8, 70), 7 },
			{ L"Polaroid cinema", GetMegaFilterMatrix(8, 71), 7 },
			{ L"Kodachrome cinema", GetMegaFilterMatrix(8, 72), 7 },
			{ L"Vaporwave cinema", GetMegaFilterMatrix(8, 73), 7 },
			{ L"Blueprint cinema", GetMegaFilterMatrix(8, 74), 7 },
			{ L"Acid cinema", GetMegaFilterMatrix(8, 75), 7 },
			{ L"Matrix cinema", GetMegaFilterMatrix(8, 76), 7 },
			{ L"Portrait cinema", GetMegaFilterMatrix(8, 77), 7 },
			{ L"Old money cinema", GetMegaFilterMatrix(8, 78), 7 },
			{ L"Dark academia cinema", GetMegaFilterMatrix(8, 79), 7 },
			{ L"Orange and teal cinema", GetMegaFilterMatrix(8, 80), 7 },
			{ L"Vivid mono", GetMegaFilterMatrix(9, 0), 7 },
			{ L"Warmth mono", GetMegaFilterMatrix(9, 1), 7 },
			{ L"Cool mono", GetMegaFilterMatrix(9, 2), 7 },
			{ L"Golden hour mono", GetMegaFilterMatrix(9, 3), 7 },
			{ L"Sunset mono", GetMegaFilterMatrix(9, 4), 7 },
			{ L"Cinema mono", GetMegaFilterMatrix(9, 5), 7 },
			{ L"Teal mono", GetMegaFilterMatrix(9, 6), 7 },
			{ L"Vintage mono", GetMegaFilterMatrix(9, 7), 7 },
			{ L"Faded mono", GetMegaFilterMatrix(9, 8), 7 },
			{ L"Matte mono", GetMegaFilterMatrix(9, 9), 7 },
			{ L"Rose mono", GetMegaFilterMatrix(9, 10), 7 },
			{ L"Forest mono", GetMegaFilterMatrix(9, 11), 7 },
			{ L"Sea mono", GetMegaFilterMatrix(9, 12), 7 },
			{ L"Night mono", GetMegaFilterMatrix(9, 13), 7 },
			{ L"Sepia mono", GetMegaFilterMatrix(9, 14), 7 },
			{ L"Mono mono", GetMegaFilterMatrix(9, 15), 7 },
			{ L"Noir mono", GetMegaFilterMatrix(9, 16), 7 },
			{ L"Silver mono", GetMegaFilterMatrix(9, 17), 7 },
			{ L"Clear mono", GetMegaFilterMatrix(9, 18), 7 },
			{ L"Autumn mono", GetMegaFilterMatrix(9, 19), 7 },
			{ L"Spring mono", GetMegaFilterMatrix(9, 20), 7 },
			{ L"Winter mono", GetMegaFilterMatrix(9, 21), 7 },
			{ L"Cyberpunk mono", GetMegaFilterMatrix(9, 22), 7 },
			{ L"Lavender mono", GetMegaFilterMatrix(9, 23), 7 },
			{ L"Copper mono", GetMegaFilterMatrix(9, 24), 7 },
			{ L"Moonlight mono", GetMegaFilterMatrix(9, 25), 7 },
			{ L"Bubblegum mono", GetMegaFilterMatrix(9, 26), 7 },
			{ L"Pastel mono", GetMegaFilterMatrix(9, 27), 7 },
			{ L"Sakura mono", GetMegaFilterMatrix(9, 28), 7 },
			{ L"Matcha mono", GetMegaFilterMatrix(9, 29), 7 },
			{ L"Mocha mono", GetMegaFilterMatrix(9, 30), 7 },
			{ L"Caramel mono", GetMegaFilterMatrix(9, 31), 7 },
			{ L"Peach mono", GetMegaFilterMatrix(9, 32), 7 },
			{ L"Mint mono", GetMegaFilterMatrix(9, 33), 7 },
			{ L"Lemon mono", GetMegaFilterMatrix(9, 34), 7 },
			{ L"Berry mono", GetMegaFilterMatrix(9, 35), 7 },
			{ L"Sky mono", GetMegaFilterMatrix(9, 36), 7 },
			{ L"Denim mono", GetMegaFilterMatrix(9, 37), 7 },
			{ L"Sage mono", GetMegaFilterMatrix(9, 38), 7 },
			{ L"Olive mono", GetMegaFilterMatrix(9, 39), 7 },
			{ L"Sand mono", GetMegaFilterMatrix(9, 40), 7 },
			{ L"Clay mono", GetMegaFilterMatrix(9, 41), 7 },
			{ L"Rust mono", GetMegaFilterMatrix(9, 42), 7 },
			{ L"Burgundy mono", GetMegaFilterMatrix(9, 43), 7 },
			{ L"Plum mono", GetMegaFilterMatrix(9, 44), 7 },
			{ L"Cobalt mono", GetMegaFilterMatrix(9, 45), 7 },
			{ L"Turquoise mono", GetMegaFilterMatrix(9, 46), 7 },
			{ L"Mauve mono", GetMegaFilterMatrix(9, 47), 7 },
			{ L"Blush mono", GetMegaFilterMatrix(9, 48), 7 },
			{ L"Champagne mono", GetMegaFilterMatrix(9, 49), 7 },
			{ L"Espresso mono", GetMegaFilterMatrix(9, 50), 7 },
			{ L"Charcoal mono", GetMegaFilterMatrix(9, 51), 7 },
			{ L"Ivory mono", GetMegaFilterMatrix(9, 52), 7 },
			{ L"Honey mono", GetMegaFilterMatrix(9, 53), 7 },
			{ L"Cinnamon mono", GetMegaFilterMatrix(9, 54), 7 },
			{ L"Maple mono", GetMegaFilterMatrix(9, 55), 7 },
			{ L"Cocoa mono", GetMegaFilterMatrix(9, 56), 7 },
			{ L"Cream mono", GetMegaFilterMatrix(9, 57), 7 },
			{ L"Cotton candy mono", GetMegaFilterMatrix(9, 58), 7 },
			{ L"Neon pink mono", GetMegaFilterMatrix(9, 59), 7 },
			{ L"Steel mono", GetMegaFilterMatrix(9, 60), 7 },
			{ L"Frost mono", GetMegaFilterMatrix(9, 61), 7 },
			{ L"Heat mono", GetMegaFilterMatrix(9, 62), 7 },
			{ L"Dusk mono", GetMegaFilterMatrix(9, 63), 7 },
			{ L"Dawn mono", GetMegaFilterMatrix(9, 64), 7 },
			{ L"Twilight mono", GetMegaFilterMatrix(9, 65), 7 },
			{ L"Midnight mono", GetMegaFilterMatrix(9, 66), 7 },
			{ L"Jungle mono", GetMegaFilterMatrix(9, 67), 7 },
			{ L"Desert mono", GetMegaFilterMatrix(9, 68), 7 },
			{ L"Coastal mono", GetMegaFilterMatrix(9, 69), 7 },
			{ L"Blockbuster mono", GetMegaFilterMatrix(9, 70), 7 },
			{ L"Polaroid mono", GetMegaFilterMatrix(9, 71), 7 },
			{ L"Kodachrome mono", GetMegaFilterMatrix(9, 72), 7 },
			{ L"Vaporwave mono", GetMegaFilterMatrix(9, 73), 7 },
			{ L"Blueprint mono", GetMegaFilterMatrix(9, 74), 7 },
			{ L"Acid mono", GetMegaFilterMatrix(9, 75), 7 },
			{ L"Matrix mono", GetMegaFilterMatrix(9, 76), 7 },
			{ L"Portrait mono", GetMegaFilterMatrix(9, 77), 7 },
			{ L"Old money mono", GetMegaFilterMatrix(9, 78), 7 },
			{ L"Dark academia mono", GetMegaFilterMatrix(9, 79), 7 },
			{ L"Orange and teal mono", GetMegaFilterMatrix(9, 80), 7 },
		};

		return filters;
	}

	static std::wstring Number(float value)
	{
		wchar_t buffer[32] = {};
		swprintf(buffer, 32, L"%.4f", value);
		return buffer;
	}

	static float Clamp01(float value)
	{
		return std::max(0.0f, std::min(1.0f, value));
	}

	static BYTE ToByte(float value)
	{
		return (BYTE)std::max(0.0f, std::min(255.0f, value + 0.5f));
	}

	static float SmoothStep(float from, float to, float value)
	{
		float t = Clamp01((value - from) / (to - from));
		return t * t * (3.0f - 2.0f * t);
	}

	static std::wstring BuildMatrixFilter(const ColorMatrix& matrix)
	{
		static const wchar_t* const names[3] = { L"r", L"g", L"b" };
		std::wstring filter = L"colorchannelmixer=";
		for (int row = 0; row < 3; row++)
		{
			for (int column = 0; column < 4; column++)
			{
				/* The picture is opaque, so the factor of alpha is an offset. */
				float value = std::max(-2.0f, std::min(2.0f, matrix.values[row][column]));
				filter += (row + column > 0 ? L":" : L"") + std::wstring(names[row]) + (column < 3 ? names[column] : L"a") + L"=" + Number(value);
			}
		}

		return filter;
	}
}




QuickCut::ClipLook::ClipLook()
{
	effectStrengths.fill(0.6f);
}

bool QuickCut::ClipLook::HasEffect(LookEffect effect) const
{
	return std::find(effects.begin(), effects.end(), effect) != effects.end();
}

void QuickCut::ClipLook::ToggleEffect(LookEffect effect)
{
	auto found = std::find(effects.begin(), effects.end(), effect);
	if (found != effects.end())
		effects.erase(found);
	else
		effects.push_back(effect);
}

float QuickCut::ClipLook::GetStrength(LookEffect effect, double seconds) const
{
	return effectKeys.GetValue((int)effect, seconds, effectStrengths[(size_t)effect]);
}

/* With keyframes there's one at this moment afterwards. */
void QuickCut::ClipLook::SetStrength(LookEffect effect, double seconds, float strength)
{
	if (effectKeys.HasTrack((int)effect))
		effectKeys.Set((int)effect, seconds, strength);
	else
		effectStrengths[(size_t)effect] = strength;
}

QuickCut::ClipLook QuickCut::ClipLook::At(double seconds) const
{
	ClipLook look = *this;
	look.shownSeconds = seconds;
	if (effectKeys.IsEmpty())
		return look;

	/* The strongest moment stays in the track, because the filter is made for it. */
	look.effectKeys.Clear();
	for (LookEffect effect : effects)
	{
		const std::vector<Keyframe>* track = effectKeys.GetTrack((int)effect);
		if (track == nullptr)
			continue;

		float strongest = 0.0f;
		for (const Keyframe& keyframe : *track)
			strongest = std::max(strongest, keyframe.value);
		look.effectKeys.Set((int)effect, 0.0, GetStrength(effect, seconds));
		look.effectKeys.SetEasing((int)effect, 0.0, KeyframeEasing::Hold);
		look.effectKeys.Set((int)effect, 100000.0, strongest);
	}
	return look;
}

/* The transition isn't a part of the clip's own picture. */
bool QuickCut::ClipLook::ChangesPicture() const
{
	return (filterIndex > 0 && filterStrength > 0.005f) || effects.empty() == false;
}




QuickCut::ColorMatrix QuickCut::ColorMatrix::Then(const ColorMatrix& next) const
{
	ColorMatrix result;
	for (int row = 0; row < 3; row++)
	{
		for (int column = 0; column < 4; column++)
		{
			result.values[row][column] = column == 3 ? next.values[row][3] : 0.0f;
			for (int i = 0; i < 3; i++)
				result.values[row][column] += next.values[row][i] * values[i][column];
		}
	}

	return result;
}

QuickCut::ColorMatrix QuickCut::ColorMatrix::Blend(float strength) const
{
	ColorMatrix result;
	for (int row = 0; row < 3; row++)
	{
		for (int column = 0; column < 4; column++)
			result.values[row][column] += (values[row][column] - result.values[row][column]) * strength;
	}

	return result;
}

QuickCut::ColorMatrix QuickCut::ColorMatrix::Saturation(float amount)
{
	static const float weights[3] = { 0.2126f, 0.7152f, 0.0722f };
	ColorMatrix result;
	for (int row = 0; row < 3; row++)
	{
		for (int column = 0; column < 3; column++)
			result.values[row][column] = weights[column] * (1.0f - amount) + (row == column ? amount : 0.0f);
	}

	return result;
}

QuickCut::ColorMatrix QuickCut::ColorMatrix::Gain(float red, float green, float blue)
{
	ColorMatrix result;
	result.values[0][0] = red;
	result.values[1][1] = green;
	result.values[2][2] = blue;
	return result;
}

QuickCut::ColorMatrix QuickCut::ColorMatrix::Offset(float red, float green, float blue)
{
	ColorMatrix result;
	result.values[0][3] = red;
	result.values[1][3] = green;
	result.values[2][3] = blue;
	return result;
}

QuickCut::ColorMatrix QuickCut::ColorMatrix::Contrast(float amount)
{
	float offset = 0.5f * (1.0f - amount);
	return Gain(amount, amount, amount).Then(Offset(offset, offset, offset));
}




int QuickCut::GetLookFilterCount()
{
	return (int)GetLookFilters().size();
}

const wchar_t* QuickCut::GetLookFilterName(int index)
{
	return GetLookFilters()[std::max(0, std::min(GetLookFilterCount() - 1, index))].name;
}

QuickCut::ColorMatrix QuickCut::GetLookFilterMatrix(int index)
{
	return GetLookFilters()[(size_t)std::max(0, std::min(GetLookFilterCount() - 1, index))].matrix;
}

const wchar_t* QuickCut::GetLookEffectName(LookEffect effect)
{
	static const wchar_t* const names[(int)LookEffect::Count] = { L"Blur", L"Glow", L"Film grain", L"Color shift", L"VHS", L"Scan lines", L"Pixelate", L"Mirror", L"Sketch", L"Negative", L"Posterize", L"Vignette", L"Shake", L"Old film", L"Crisp", L"Fisheye", L"Thermal camera", L"Neon edges", L"Emboss", L"Night vision", L"Strobe", L"Light trails", L"Ghost", L"Kaleidoscope", L"Letterbox", L"Dream", L"Mogg", L"Phonk", L"Deep fried", L"Beat zoom", L"Beat flash", L"Bass shake", L"Color pulse", L"Negative flash", L"Gray beat", L"Glitch jumps", L"Speed zoom", L"Many screens", L"Strips", L"Dizzy", L"Comic", L"Angel glow", L"Bloom", L"Soft focus", L"Orton", L"Fog", L"Chromatic glow", L"Tilt-shift", L"Spotlight", L"Vertical mirror", L"Quad mirror", L"Mosaic", L"Prism", L"Radial blur", L"Ink outline", L"Edge glow", L"Charcoal", L"Watercolor", L"Stained glass", L"Interlace", L"Static TV", L"Tracking error", L"Projector", L"CRT glow", L"Film strip", L"Polaroid", L"Heart glow", L"Flicker", L"Pulse", L"Breathing", L"Bounce zoom", L"Drift", L"Handheld", L"Ken Burns", L"Light leak", L"Rainbow", L"Vignette pulse", L"Screen roll", L"Motion blur", L"Vertical blur", L"Anamorphic bloom", L"Glass ripple", L"Block glitch", L"RGB drift", L"Halftone", L"Star filter", L"Light sweep", L"Neon scan" };
	return names[(int)effect];
}

const wchar_t* QuickCut::GetLookTransitionName(LookTransition transition)
{
	static const wchar_t* const names[(int)LookTransition::Count] = { L"No transition", L"Fade", L"Through black", L"Through white", L"Wipe left", L"Wipe right", L"Wipe up", L"Wipe down", L"Slide left", L"Slide right", L"Slide up", L"Slide down", L"Circle open", L"Circle close", L"Zoom through", L"Dissolve", L"Pixels", L"Clock", L"Soft left", L"Soft right", L"Squeeze sideways", L"Squeeze down", L"Doors open", L"Doors close", L"Diagonal", L"Cover", L"Reveal", L"Blur through", L"Gray", L"Glitch", L"Burn", L"Whip left", L"Whip right", L"Whip up", L"Whip down", L"Spin blur", L"Zoom punch", L"Zoom pull-out", L"Warp", L"Flashbang", L"Shake cut", L"RGB split", L"Mogg", L"Bass drop", L"Strobe cut", L"Negative hit", L"Slices", L"Light leak", L"Film roll", L"Tape rewind", L"TV off", L"Shatter", L"Swirl", L"Ripple", L"Page turn", L"Cube", L"Heart open", L"Star open", L"Blinds", L"Checkerboard", L"Paper tear", L"Anime lines", L"Ink", L"Bounce", L"Aura", L"Snapshot", L"Heartbeat", L"Phonk drift", L"Datamosh", L"Flip cut", L"Paparazzi", L"Shockwave", L"Paint pop", L"Lock in", L"Hype beam", L"Beat grid", L"Window seat", L"Postcard", L"Road trip", L"Boarding pass", L"Passport stamp", L"Cloud pass", L"Ocean wave", L"Sunrise", L"Compass spin", L"Globe spin", L"TNT blast", L"Tetris drop", L"Pixel respawn", L"Game over", L"Portal", L"Hitmarker", L"Level up", L"Boss lightning", L"Nitro boost", L"Loading screen", L"Cross zoom", L"Color flash", L"Shine sweep", L"Aperture", L"Shutter snap", L"Diamond wipe", L"Hex grid", L"Triangle wave", L"Spiral swipe", L"Pinwheel", L"Stage curtain", L"Venetian twist", L"Domino wave", L"Tile swap", L"Gravity drop", L"Elastic snap", L"Pendulum", L"Card flip", L"Carousel", L"Tunnel zoom", L"Hyperspace", L"Black hole", L"Dolly zoom", L"Parallax", L"Neon pulse", L"Laser scan", L"Hologram", L"Signal loss", L"CRT roll", L"Pixel sort", L"Halftone", L"Code rain", L"Bokeh drift", L"Lens flare", L"Aurora", L"Rainbow sweep", L"Eclipse", L"Confetti", L"Fireworks", L"Sparkles", L"Bubble pop", L"Paint drip", L"Tornado", L"Spotlight", L"Disco ball", L"Film leader", L"Vignette pulse", L"Roll spin", L"Quad push", L"Smear cut", L"Ribbon wipe", L"Cross open", L"X wipe", L"Chevron wipe", L"Zigzag wipe", L"Wave wipe", L"Step wipe", L"Corner wipe", L"Fan open", L"Accordion", L"Origami fold", L"Envelope open", L"Panel slide", L"Scroll unroll", L"Map fold", L"Jigsaw swap", L"Brick wall", L"Mosaic build", L"Voronoi shift", L"Ring wipe", L"Zoom whip", L"Spin whip", L"Focus pull", L"Depth push", L"Perspective tilt", L"3D swing", L"3D turn", L"Page flutter", L"Roll up", L"Cylinder spin", L"Vortex", L"Whirlpool", L"Ripple zoom", L"Liquid melt", L"Heat haze", L"Glitch bars", L"Pixel swarm", L"Pixel rain", L"Dither dissolve", L"Noise gate", L"Static burst", L"Channel surf", L"Ticker wipe", L"Frame drop", L"Prism shift", L"Chromatic slide", L"Data stream", L"Circuit trace", L"Radar sweep", L"Sonar pulse", L"Ocean swell", L"Wind gust", L"Sandstorm", L"Snow drift", L"Rain streaks", L"Storm flash", L"Fog roll", L"Cloud wipe", L"Sunset glow", L"Firefly drift", L"Petal fall", L"Leaf blow", L"Bubbles rise", L"Smoke wisp", L"Dust puff", L"Color bars", L"Rainbow curtain", L"Light beams", L"Glow bloom", L"Starburst flash", L"Lens blink", L"Duotone fade", L"Solar flip", L"Spectrum ripple", L"Neon grid", L"Star iris", L"Diamond grid", L"Triangle tiles", L"Hex spin", L"Spiral tiles", L"Concentric rings", L"Target zoom", L"Banner unroll", L"Flag wave", L"Paper plane", L"Streamers", L"Film flicker", L"Dolly roll", L"Miniature tilt", L"Lens cap", L"Split diopter", L"Shutter drag", L"Double exposure", L"Feather wipe", L"Neon trail", L"Kaleido fold", L"Bokeh bloom", L"Ghost echo", L"Glow wipe", L"Ribbon twist", L"Amber wipe", L"Aqua wipe", L"Coral wipe", L"Emerald wipe", L"Indigo wipe", L"Lilac wipe", L"Magenta wipe", L"Opal wipe", L"Ruby wipe", L"Violet wipe", L"Amber slide", L"Aqua slide", L"Coral slide", L"Emerald slide", L"Indigo slide", L"Lilac slide", L"Magenta slide", L"Opal slide", L"Ruby slide", L"Violet slide", L"Amber zoom", L"Aqua zoom", L"Coral zoom", L"Emerald zoom", L"Indigo zoom", L"Lilac zoom", L"Magenta zoom", L"Opal zoom", L"Ruby zoom", L"Violet zoom", L"Amber spin", L"Aqua spin", L"Coral spin", L"Emerald spin", L"Indigo spin", L"Lilac spin", L"Magenta spin", L"Opal spin", L"Ruby spin", L"Violet spin", L"Amber flip", L"Aqua flip", L"Coral flip", L"Emerald flip", L"Indigo flip", L"Lilac flip", L"Magenta flip", L"Opal flip", L"Ruby flip", L"Violet flip", L"Amber fold", L"Aqua fold", L"Coral fold", L"Emerald fold", L"Indigo fold", L"Lilac fold", L"Magenta fold", L"Opal fold", L"Ruby fold", L"Violet fold", L"Amber blur", L"Aqua blur", L"Coral blur", L"Emerald blur", L"Indigo blur", L"Lilac blur", L"Magenta blur", L"Opal blur", L"Ruby blur", L"Violet blur", L"Amber beam", L"Aqua beam", L"Coral beam", L"Emerald beam", L"Indigo beam", L"Lilac beam", L"Magenta beam", L"Opal beam", L"Ruby beam", L"Violet beam", L"Amber wave", L"Aqua wave", L"Coral wave", L"Emerald wave", L"Indigo wave", L"Lilac wave", L"Magenta wave", L"Opal wave", L"Ruby wave", L"Violet wave", L"Amber tiles", L"Aqua tiles", L"Coral tiles", L"Emerald tiles", L"Indigo tiles", L"Lilac tiles", L"Magenta tiles", L"Opal tiles", L"Ruby tiles", L"Violet tiles", L"Amber glitch", L"Aqua glitch", L"Coral glitch", L"Emerald glitch", L"Indigo glitch", L"Lilac glitch", L"Magenta glitch", L"Opal glitch", L"Ruby glitch", L"Violet glitch", L"Amber burst", L"Aqua burst", L"Coral burst", L"Emerald burst", L"Indigo burst", L"Lilac burst", L"Magenta burst", L"Opal burst", L"Ruby burst", L"Violet burst", L"Amber bloom", L"Aqua bloom", L"Coral bloom", L"Emerald bloom", L"Indigo bloom", L"Lilac bloom", L"Magenta bloom", L"Opal bloom", L"Ruby bloom", L"Violet bloom", L"Amber drift", L"Aqua drift", L"Coral drift", L"Emerald drift", L"Indigo drift", L"Lilac drift", L"Magenta drift", L"Opal drift", L"Ruby drift", L"Violet drift", L"Amber prism", L"Aqua prism", L"Coral prism", L"Emerald prism", L"Indigo prism", L"Lilac prism", L"Magenta prism", L"Opal prism", L"Ruby prism", L"Violet prism", L"Liquid glass", L"Luma wipe", L"Echo trail", L"Zoom glitch", L"Prism curtain", L"Kinetic push", L"Dream dissolve", L"Ink bloom", L"Light speed", L"Pixel melt", L"Crystal wipe", L"Neon orbit", L"Focus split", L"Comet sweep", L"Soft glitch", L"Echo zoom", L"Prism slice", L"Holo scan", L"Starfall", L"Glass lens" };
	return names[(int)transition];
}

const std::vector<const wchar_t*>& QuickCut::GetLookFilterCategories()
{
	static const std::vector<const wchar_t*> names = { L"All", L"Colorful", L"Like in the cinema", L"Retro", L"One color", L"Popular", L"Bonus", L"Ultra" };
	return names;
}

const std::vector<const wchar_t*>& QuickCut::GetLookEffectCategories()
{
	static const std::vector<const wchar_t*> names = { L"All", L"On the beat", L"Light and glitch", L"Picture", L"Retro", L"Popular", L"Modern" };
	return names;
}

const std::vector<const wchar_t*>& QuickCut::GetLookTransitionCategories()
{
	static const std::vector<const wchar_t*> names = { L"All", L"Basic", L"Movement", L"Shapes", L"Light and glitch", L"Hype/Mogg/Trend", L"Travel", L"Games", L"Popular", L"Extras", L"Bonus", L"Modern" };
	return names;
}

int QuickCut::GetLookFilterCategory(int index)
{
	return GetLookFilters()[(size_t)std::max(0, std::min(GetLookFilterCount() - 1, index))].category;
}

int QuickCut::GetLookEffectCategory(LookEffect effect)
{
	static const int categories[(int)LookEffect::Count] =
	{
		3, 2, 4, 2, 4, 4, 3, 3, 3, 2, 3, 4, 1, 4, 3, 3, 2, 2, 3, 2, 
		1, 2, 2, 3, 3, 2, 4, 4, 3, 1, 1, 1, 1, 1, 1, 2, 1, 3, 3, 2, 
		3, 3, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 
		5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 
		6, 6, 6, 6, 6, 6, 6, 6
	};
	return categories[(int)effect];
}

int QuickCut::GetLookTransitionCategory(LookTransition transition)
{
	static const int categories[(int)LookTransition::Count] =
	{
		0, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 2, 1, 4, 3, 1, 1, 
		2, 2, 3, 3, 1, 2, 2, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 4, 
		2, 4, 5, 5, 4, 4, 3, 4, 2, 4, 4, 3, 4, 4, 2, 2, 3, 3, 3, 3, 
		3, 4, 3, 2, 4, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 
		6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 
		8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 
		8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 
		8, 8, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 
		9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 
		9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 
		9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 
		9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 
		9, 9, 9, 9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 
		10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 
		10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 
		10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 
		10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 
		10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 
		10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 
		10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 
		11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11
	};
	return categories[(int)transition];
}

bool QuickCut::IsBeatEffect(LookEffect effect)
{
	switch (effect)
	{
		case LookEffect::Strobe:
		case LookEffect::BeatZoom:
		case LookEffect::BeatFlash:
		case LookEffect::BassShake:
		case LookEffect::ColorPulse:
		case LookEffect::NegativeFlash:
		case LookEffect::GrayBeat:
			return true;

		default:
			return false;
	}
}

bool QuickCut::IsMovingEffect(LookEffect effect)
{
	switch (effect)
	{
		case LookEffect::FilmGrain:
		case LookEffect::Vhs:
		case LookEffect::Shake:
		case LookEffect::OldFilm:
		case LookEffect::NightVision:
		case LookEffect::Strobe:
		case LookEffect::Phonk:
		case LookEffect::BeatZoom:
		case LookEffect::BeatFlash:
		case LookEffect::BassShake:
		case LookEffect::ColorPulse:
		case LookEffect::NegativeFlash:
		case LookEffect::GrayBeat:
		case LookEffect::GlitchJumps:
		case LookEffect::Dizzy:
		case LookEffect::StaticTv:
		case LookEffect::TrackingError:
		case LookEffect::Projector:
		case LookEffect::Flicker:
		case LookEffect::Pulse:
		case LookEffect::Breathing:
		case LookEffect::BounceZoom:
		case LookEffect::Drift:
		case LookEffect::Handheld:
		case LookEffect::KenBurns:
		case LookEffect::LightLeak:
		case LookEffect::Rainbow:
		case LookEffect::VignettePulse:
		case LookEffect::ScreenRoll:
		case LookEffect::GlassRipple:
		case LookEffect::BlockGlitch:
		case LookEffect::RgbDrift:
		case LookEffect::LightSweep:
		case LookEffect::NeonScan: return true;
		default: return false;
	}
}

std::wstring QuickCut::GetTransitionFilterName(LookTransition transition)
{
	static const wchar_t* const names[(int)LookTransition::Count] = { L"fade", L"fade", L"fadeblack", L"fadewhite", L"wipeleft", L"wiperight", L"wipeup", L"wipedown", L"slideleft", L"slideright", L"slideup", L"slidedown", L"circleopen", L"circleclose", L"zoomin" };
	return transition < LookTransition::Dissolve ? names[(int)transition] : L"fade";
}




namespace QuickCut
{
	/* How much of the effect is seen at which time, for the filter with this name. */
	static std::wstring BuildMixCommands(const ClipLook& look, LookEffect effect, float strongest, const std::wstring& target)
	{
		const std::vector<Keyframe>& track = *look.effectKeys.GetTrack((int)effect);
		std::vector<double> times = { 0.0 };
		for (size_t i = 0; i < track.size(); i++)
		{
			times.push_back(track[i].seconds);
			if (i + 1 == track.size() || track[i].easing == KeyframeEasing::Hold || track[i].value == track[i + 1].value)
				continue;

			int count = (int)std::max(2.0, std::min(90.0, (track[i + 1].seconds - track[i].seconds) * 25.0));
			for (int step = 1; step < count; step++)
				times.push_back(track[i].seconds + (track[i + 1].seconds - track[i].seconds) * step / count);
		}
		std::sort(times.begin(), times.end());

		std::wstring commands;
		double last = -1.0;
		for (double time : times)
		{
			if (time < 0.0 || time - last < 0.001)
				continue;

			float part = Clamp01(look.GetStrength(effect, time) / strongest);
			commands += (commands.empty() ? L"" : L";") + Number((float)time) + L" " + target + L" weights " + Number(1.0f - part) + L"\\\\ " + Number(part);
			last = time;
		}
		return commands;
	}
}

QuickCut::ColorMatrix QuickCut::GetMoggMatrix(float strength)
{
	return ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Gain(0.93f, 1.0f, 1.13f)).Then(ColorMatrix::Contrast(1.5f)).Then(ColorMatrix::Offset(-0.05f, -0.05f, -0.04f)).Blend(0.5f + 0.5f * strength);
}

QuickCut::ColorMatrix QuickCut::GetPhonkMatrix(float strength)
{
	return ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Contrast(1.6f)).Then(ColorMatrix::Gain(1.25f, 0.24f, 0.3f)).Blend(0.45f + 0.55f * strength);
}

QuickCut::ColorMatrix QuickCut::GetDeepFriedMatrix(float strength)
{
	return ColorMatrix::Saturation(1.4f + 1.2f * strength).Then(ColorMatrix::Contrast(1.2f + 0.6f * strength)).Then(ColorMatrix::Gain(1.15f, 0.98f, 0.75f));
}

QuickCut::ColorMatrix QuickCut::GetComicMatrix(float strength)
{
	return ColorMatrix::Saturation(1.2f + 0.7f * strength).Then(ColorMatrix::Contrast(1.15f));
}

QuickCut::ColorMatrix QuickCut::GetAngelMatrix(float strength)
{
	return ColorMatrix::Saturation(0.8f).Then(ColorMatrix::Offset(0.04f + 0.05f * strength, 0.03f + 0.04f * strength, 0.05f + 0.05f * strength));
}

/* Two, three or four beside each other. */
int QuickCut::GetScreenCount(float strength)
{
	return 2 + (int)std::lround(std::max(0.0f, std::min(1.0f, strength)) * 2.0f);
}

std::wstring QuickCut::BuildLookFilter(const ClipLook& look, int width, int height, const std::wstring& name)
{
	if (look.ChangesPicture() == false)
		return L"";

	std::wstring chain = L"format=rgba";
	auto add = [&chain](const std::wstring& filter) { chain += L"," + filter; };
	std::wstring size = std::to_wstring(width) + L":" + std::to_wstring(height);
	float unit = (float)std::min(width, height) / 1080.0f; // The strengths are made for 1080p, other sizes look the same this way.

	/* A picture from the middle of the clip has to be at the same point of a movement as in the exported video. */
	std::wstring time = look.shownSeconds > 0.0005 ? L"(t+" + Number((float)look.shownSeconds) + L")" : L"t";
	std::wstring music = look.musicSpeed == 1.0f && look.musicStart == 0.0f ? time : L"(" + time + L"*" + Number(look.musicSpeed) + L"+" + Number(look.musicStart) + L")";
	std::wstring beat = L"mod(" + music + L"," + Number((float)beatSeconds) + L")";
	std::wstring blendTime = look.shownSeconds > 0.0005 ? L"(T+" + Number((float)look.shownSeconds) + L")" : L"T";


	if (look.filterIndex > 0 && look.filterStrength > 0.005f)
		add(BuildMatrixFilter(GetLookFilters()[std::min(look.filterIndex, GetLookFilterCount() - 1)].matrix.Blend(look.filterStrength)));


	int branch = 0;
	for (LookEffect effect : look.effects)
	{
		std::wstring label = name + L"x" + std::to_wstring(branch++);
		float strength = Clamp01(look.effectStrengths[(size_t)effect]);

		/* A strength that changes: the effect is made for its strongest moment and mixed with the picture without it. */
		const std::vector<Keyframe>* track = look.effectKeys.GetTrack((int)effect);
		if (track != nullptr)
		{
			strength = 0.0f;
			for (const Keyframe& keyframe : *track)
				strength = std::max(strength, Clamp01(keyframe.value));
			if (strength < 0.005f)
				continue;

			add(L"sendcmd=c='" + BuildMixCommands(look, effect, strength, L"mix@" + label) + L"',split[" + label + L"m][" + label + L"n];[" + label + L"n]null");
		}
		std::wstring shift = std::to_wstring(std::max(1, (int)std::lround((4.0f + 26.0f * strength) * unit)));

		switch (effect)
		{
			case LookEffect::Blur:
				add(L"gblur=sigma=" + Number((2.0f + 34.0f * strength) * unit));
				break;

			case LookEffect::Glow:
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number(24.0f * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(0.2f + 0.7f * strength));
				add(L"format=rgba");
				break;

			case LookEffect::FilmGrain:
				add(L"noise=alls=" + std::to_wstring((int)(8.0f + 52.0f * strength)) + L":allf=t+u");
				break;

			case LookEffect::ColorShift:
				add(L"rgbashift=rh=-" + shift + L":bh=" + shift);
				break;

			case LookEffect::Vhs:
				add(L"rgbashift=rh=-" + shift + L":bh=" + shift);
				add(BuildMatrixFilter(ColorMatrix::Saturation(1.25f).Then(ColorMatrix::Contrast(0.9f))));
				add(L"noise=alls=" + std::to_wstring((int)(6.0f + 30.0f * strength)) + L":allf=t");
				add(L"drawgrid=x=-2:w=iw+4:h=" + std::to_wstring(std::max(3, (int)std::lround(6.0f * unit))) + L":t=1:color=black@" + Number(0.12f + 0.3f * strength));
				break;

			case LookEffect::ScanLines:
				add(L"drawgrid=x=-9:w=iw+18:h=" + std::to_wstring(std::max(3, (int)std::lround(8.0f * unit))) + L":t=" + std::to_wstring(std::max(1, (int)std::lround(3.0f * unit))) + L":color=black@" + Number(0.2f + 0.6f * strength));
				break;

			case LookEffect::Pixelate:
			{
				int block = std::max(2, (int)std::lround((8.0f + 56.0f * strength) * unit));
				add(L"pixelize=w=" + std::to_wstring(block) + L":h=" + std::to_wstring(block));
				break;
			}

			case LookEffect::Mirror:
				add(L"crop=" + std::to_wstring(width / 2) + L":ih:0:0,split[" + label + L"a][" + label + L"b];[" + label + L"b]hflip[" + label + L"c];[" + label + L"a][" + label + L"c]hstack");
				add(L"scale=" + size);
				break;

			case LookEffect::Sketch:
				add(L"format=gray,edgedetect=low=0.06:high=0.2,negate,format=rgba");
				break;

			case LookEffect::Negative:
				add(BuildMatrixFilter(ColorMatrix::Contrast(-1.0f).Blend(0.75f + 0.25f * strength)));
				break;

			case LookEffect::Posterize:
			{
				int levels = 7 - (int)std::lround(4.0f * strength);
				std::wstring step = L"'trunc(val*" + std::to_wstring(levels) + L"/256)*255/" + std::to_wstring(levels - 1) + L"'";
				add(L"lutrgb=r=" + step + L":g=" + step + L":b=" + step);
				break;
			}

			case LookEffect::Vignette:
				add(L"vignette=angle=" + Number(0.35f + 0.75f * strength));
				break;

			case LookEffect::Shake:
			{
				std::wstring room = Number(1.0f - 0.02f - 0.08f * strength);
				add(L"crop=w='iw*" + room + L"':h='ih*" + room + L"':x='(iw-ow)/2*(1+sin(" + time + L"*23)*cos(" + time + L"*7))':y='(ih-oh)/2*(1+cos(" + time + L"*19)*sin(" + time + L"*11))'");
				add(L"scale=" + size);
				break;
			}

			case LookEffect::OldFilm:
				add(BuildMatrixFilter(GetLookFilters()[15].matrix.Blend(0.4f + 0.6f * strength)));
				add(L"noise=alls=" + std::to_wstring((int)(10.0f + 40.0f * strength)) + L":allf=t+u");
				add(L"vignette=angle=" + Number(0.4f + 0.6f * strength));
				break;

			case LookEffect::Crisp:
				add(L"format=yuv444p,unsharp=lx=7:ly=7:la=" + Number(0.5f + 2.5f * strength) + L":cx=3:cy=3:ca=0,format=rgba");
				break;

			case LookEffect::Fisheye:
			{
				/* The middle gets larger. The filter works outwards, so only the part that's filled afterwards is kept. */
				float bend = 0.06f + 0.3f * strength;
				float room = 1.0f / (1.0f + bend);
				add(L"lenscorrection=k1=" + Number(bend / (room * room)) + L":k2=0:i=bilinear,crop=iw*" + Number(room) + L":ih*" + Number(room) + L",scale=" + size);
				break;
			}

			case LookEffect::Thermal:
				add(L"format=gray,gblur=sigma=" + Number(4.0f * unit) + L",format=yuv444p,pseudocolor=preset=heat:opacity=" + Number(0.4f + 0.6f * strength) + L",format=rgba");
				break;

			case LookEffect::NeonEdges:
				add(L"format=gbrp,edgedetect=mode=colormix:low=" + Number(0.16f - 0.12f * strength) + L":high=" + Number(0.36f - 0.24f * strength) + L",format=rgba");
				add(BuildMatrixFilter(ColorMatrix::Saturation(1.7f).Then(ColorMatrix::Contrast(1.2f))));
				break;

			case LookEffect::Emboss:
			{
				std::wstring matrix = L"-" + Number(2.0f * strength) + L" -" + Number(strength) + L" 0 -" + Number(strength) + L" 1 " + Number(strength) + L" 0 " + Number(strength) + L" " + Number(2.0f * strength);
				add(L"convolution=0m='" + matrix + L"':1m='" + matrix + L"':2m='" + matrix + L"':3m='0 0 0 0 1 0 0 0 0'");
				break;
			}

			case LookEffect::NightVision:
				add(BuildMatrixFilter(ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Gain(0.25f, 1.35f, 0.35f)).Then(ColorMatrix::Offset(0.0f, 0.05f, 0.0f)).Blend(0.5f + 0.5f * strength)));
				add(L"noise=alls=" + std::to_wstring((int)(10.0f + 36.0f * strength)) + L":allf=t");
				add(L"vignette=angle=" + Number(0.6f + 0.5f * strength));
				break;

			case LookEffect::Strobe:
				add(L"format=yuv444p,eq=eval=frame:brightness='" + Number(0.15f + 0.55f * strength) + L"*lt(mod(" + music + L",0.25),0.07)',format=rgba");
				break;

			case LookEffect::LightTrails:
				add(L"format=gbrp,lagfun=decay=" + Number(0.86f + 0.12f * strength) + L",format=rgba");
				break;

			case LookEffect::Ghost:
				add(L"tmix=frames=" + std::to_wstring(3 + (int)(9.0f * strength)));
				break;

			case LookEffect::Kaleidoscope:
				add(L"crop=" + std::to_wstring(width / 2) + L":" + std::to_wstring(height / 2) + L":" + std::to_wstring((int)(width / 2 * strength)) + L":" + std::to_wstring(height / 4) + L",split[" + label + L"a][" + label + L"b];[" + label + L"b]hflip[" + label + L"c];[" + label + L"a][" + label + L"c]hstack,split[" + label + L"d][" + label + L"e];[" + label + L"e]vflip[" + label + L"f];[" + label + L"d][" + label + L"f]vstack");
				add(L"scale=" + size);
				break;

			case LookEffect::Letterbox:
			{
				std::wstring bar = std::to_wstring(std::max(1, (int)std::lround(height * (0.04f + 0.14f * strength))));
				add(L"drawbox=x=0:y=0:w=iw:h=" + bar + L":color=black:t=fill,drawbox=x=0:y=ih-" + bar + L":w=iw:h=" + bar + L":color=black:t=fill");
				break;
			}

			case LookEffect::Dream:
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number(18.0f * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=lighten:all_opacity=" + Number(0.35f + 0.6f * strength));
				add(L"format=rgba");
				add(BuildMatrixFilter(ColorMatrix::Saturation(1.1f).Then(ColorMatrix::Offset(0.05f * strength, 0.02f * strength, 0.06f * strength))));
				break;

			case LookEffect::Mogg:
				add(BuildMatrixFilter(GetMoggMatrix(strength)));
				add(L"vignette=angle=" + Number(0.45f + 0.5f * strength));
				break;

			case LookEffect::Phonk:
				add(BuildMatrixFilter(GetPhonkMatrix(strength)));
				add(L"noise=alls=" + std::to_wstring((int)(8.0f + 26.0f * strength)) + L":allf=t+u");
				add(L"vignette=angle=" + Number(0.5f + 0.4f * strength));
				break;

			case LookEffect::DeepFried:
				add(L"format=yuv444p,unsharp=lx=7:ly=7:la=" + Number(1.0f + 2.0f * strength) + L":cx=3:cy=3:ca=0,format=rgba");
				add(BuildMatrixFilter(GetDeepFriedMatrix(strength)));
				add(L"noise=alls=" + std::to_wstring((int)(6.0f + 24.0f * strength)) + L":allf=t+u");
				break;

			case LookEffect::BeatZoom:
			{
				/* The enlarged picture lies above the other one, its size changes with every frame. */
				std::wstring more = Number(0.05f + 0.25f * strength) + L"*exp(-7*" + beat + L")";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]scale=w='2*trunc(iw*(1+" + more + L")/2)':h='2*trunc(ih*(1+" + more + L")/2)':eval=frame[" + label + L"c];[" + label + L"a][" + label + L"c]overlay=x='-W*0.5*" + more + L"':y='-H*0.5*" + more + L"':format=rgb,format=rgba");
				break;
			}

			case LookEffect::BeatFlash:
				add(L"format=yuv444p,eq=eval=frame:brightness='" + Number(0.15f + 0.45f * strength) + L"*exp(-9*" + beat + L")',format=rgba");
				break;

			case LookEffect::BassShake:
			{
				std::wstring room = Number(1.0f - 0.03f - 0.1f * strength);
				add(L"crop=w='iw*" + room + L"':h='ih*" + room + L"':x='(iw-ow)/2*(1+sin(" + time + L"*71)*exp(-6*" + beat + L"))':y='(ih-oh)/2*(1+cos(" + time + L"*83)*exp(-6*" + beat + L"))'");
				add(L"scale=" + size);
				break;
			}

			case LookEffect::ColorPulse:
			{
				/* A strong and a weaker one behind it. */
				std::wstring weak = std::to_wstring(std::max(1, (int)std::lround((4.0f + 26.0f * strength) * 0.5f * unit)));
				std::wstring strong = std::to_wstring(std::max(1, (int)std::lround((4.0f + 26.0f * strength) * 1.4f * unit)));
				add(L"rgbashift=rh=-" + strong + L":bh=" + strong + L":enable='lt(" + beat + L",0.09)'");
				add(L"rgbashift=rh=-" + weak + L":bh=" + weak + L":enable='between(" + beat + L",0.09,0.2)'");
				break;
			}

			case LookEffect::NegativeFlash:
				add(BuildMatrixFilter(ColorMatrix::Contrast(-1.0f).Blend(0.6f + 0.4f * strength)) + L":enable='lt(mod(" + music + L",1),0.1)'");
				break;

			case LookEffect::GrayBeat:
				add(BuildMatrixFilter(ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Contrast(1.3f)).Blend(0.4f + 0.6f * strength)) + L":enable='lt(mod(" + music + L",1),0.5)'");
				break;

			case LookEffect::GlitchJumps:
			{
				std::wstring jump = L"lt(mod(" + time + L"*7.31,1)*mod(" + time + L"*3.17,1),0.14)";
				std::wstring room = Number(1.0f - 0.02f - 0.08f * strength);
				add(L"rgbashift=rh=-" + shift + L":bh=" + shift + L":gv=" + std::to_wstring(std::max(1, (int)std::lround(8.0f * strength * unit))) + L":enable='" + jump + L"'");
				add(L"crop=w='iw*" + room + L"':h='ih*" + room + L"':x='(iw-ow)*(0.5+(mod(floor(" + time + L"*12)*0.37,1)-0.5)*" + jump + L")':y='(ih-oh)*(0.5+(mod(floor(" + time + L"*12)*0.61,1)-0.5)*" + jump + L")'");
				add(L"scale=" + size);
				break;
			}

			case LookEffect::SpeedZoom:
			{
				/* Five sizes of the picture together look like a rush forwards. */
				std::wstring branches = L"split=5[" + label + L"0]";
				std::wstring made;
				std::wstring all = L"[" + label + L"0]";
				for (int i = 1; i < 5; i++)
				{
					std::wstring own = label + std::to_wstring(i);
					std::wstring part = Number(1.0f - (0.015f + 0.05f * strength) * i);
					branches += L"[" + own + L"a]";
					made += L";[" + own + L"a]crop=iw*" + part + L":ih*" + part + L",scale=" + size + L"[" + own + L"]";
					all += L"[" + own + L"]";
				}
				add(branches + made + L";" + all + L"mix=inputs=5,format=rgba");
				break;
			}

			case LookEffect::ManyScreens:
			{
				int count = GetScreenCount(strength);
				std::wstring firstNames;
				std::wstring secondNames;
				for (int i = 0; i < count; i++)
				{
					firstNames += L"[" + label + L"h" + std::to_wstring(i) + L"]";
					secondNames += L"[" + label + L"v" + std::to_wstring(i) + L"]";
				}
				add(L"scale=" + std::to_wstring(std::max(2, width / count)) + L":" + std::to_wstring(std::max(2, height / count)) + L",split=" + std::to_wstring(count) + firstNames + L";" + firstNames + L"hstack=inputs=" + std::to_wstring(count) + L",split=" + std::to_wstring(count) + secondNames + L";" + secondNames + L"vstack=inputs=" + std::to_wstring(count));
				add(L"scale=" + size);
				break;
			}

			case LookEffect::Strips:
			{
				int count = GetScreenCount(strength);
				std::wstring names;
				for (int i = 0; i < count; i++)
					names += L"[" + label + L"v" + std::to_wstring(i) + L"]";
				int high = std::max(2, height / count);
				add(L"crop=iw:" + std::to_wstring(high) + L":0:" + std::to_wstring((height - high) / 2) + L",split=" + std::to_wstring(count) + names + L";" + names + L"vstack=inputs=" + std::to_wstring(count));
				add(L"scale=" + size);
				break;
			}

			case LookEffect::Dizzy:
			{
				/* It has to be larger, so no corner is seen while it sways. */
				float angle = 0.02f + 0.08f * strength;
				float more = 1.0f + angle * std::max((float)width / height, (float)height / width) * 1.05f;
				add(L"scale=" + std::to_wstring((int)(width * more / 2.0f) * 2) + L":" + std::to_wstring((int)(height * more / 2.0f) * 2) + L",rotate=a='" + Number(angle) + L"*sin(" + time + L"*2.2)':ow=" + std::to_wstring(width) + L":oh=" + std::to_wstring(height));
				break;
			}

			case LookEffect::Comic:
				add(BuildMatrixFilter(GetComicMatrix(strength)));
				add(L"lutrgb=r='trunc(val*6/256)*51':g='trunc(val*6/256)*51':b='trunc(val*6/256)*51'");
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]format=gray,edgedetect=low=" + Number(0.14f - 0.08f * strength) + L":high=" + Number(0.3f - 0.15f * strength) + L",negate,format=rgba[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=multiply,format=rgba");
				break;

			case LookEffect::AngelGlow:
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number(30.0f * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(0.35f + 0.55f * strength));
				add(L"format=rgba");
				add(BuildMatrixFilter(GetAngelMatrix(strength)));
				break;

			case LookEffect::Bloom:
			{
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number(36.0f * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(0.25f + 0.5f * strength));
				add(L"format=rgba");
				add(BuildMatrixFilter(ColorMatrix::Saturation(1.15f).Then(ColorMatrix::Contrast(1.08f)).Blend(0.4f + 0.6f * strength)));
				break;
			}

			case LookEffect::SoftFocus:
			{
				float weight = 0.3f + 0.45f * strength;
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number((14.0f + 18.0f * strength) * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=normal:all_opacity=" + Number(1.0f - weight) + L",format=rgba");
				break;
			}

			case LookEffect::Orton:
			{
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number(24.0f * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(0.45f + 0.35f * strength));
				add(L"format=rgba");
				add(BuildMatrixFilter(ColorMatrix::Saturation(1.2f).Then(ColorMatrix::Contrast(1.12f)).Blend(0.4f + 0.6f * strength)));
				break;
			}

			case LookEffect::Fog:
			{
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number(32.0f * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(0.25f + 0.35f * strength));
				add(L"format=rgba");
				add(BuildMatrixFilter(ColorMatrix::Saturation(0.8f).Then(ColorMatrix::Contrast(0.88f)).Then(ColorMatrix::Offset(0.04f + 0.03f * strength, 0.04f + 0.03f * strength, 0.05f + 0.03f * strength)).Blend(0.35f + 0.65f * strength)));
				break;
			}

			case LookEffect::ChromaticGlow:
			{
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number(18.0f * unit) + L",rgbashift=rh=-" + shift + L":bh=" + shift + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(0.3f + 0.45f * strength) + L",format=rgba");
				break;
			}

			case LookEffect::TiltShift:
			{
				std::wstring mask = L"pow(clip((abs(Y/H-0.5)-0.18)/0.32,0,1),1.5)";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number((10.0f + 14.0f * strength) * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_expr='A*(1-" + mask + L")+B*" + mask + L"':c3_expr='A',format=rgba");
				break;
			}

			case LookEffect::Spotlight:
			{
				float dark = 0.35f + 0.35f * strength;
				std::wstring mask = L"clip((sqrt(pow((X/W-0.5)*2,2)+pow((Y/H-0.5)*2,2))-0.25)/0.65,0,1)";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number(14.0f * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_expr='(A*(1-" + mask + L")+B*" + mask + L")*(1-" + Number(dark) + L"*" + mask + L")':c3_expr='A',format=rgba");
				break;
			}

			case LookEffect::VerticalMirror:
				add(L"crop=iw:ih/2:0:0,split[" + label + L"a][" + label + L"b];[" + label + L"b]vflip[" + label + L"c];[" + label + L"a][" + label + L"c]vstack,scale=" + size);
				break;

			case LookEffect::QuadMirror:
				add(L"crop=iw/2:ih/2:0:0,split=4[" + label + L"a][" + label + L"b][" + label + L"c][" + label + L"d];[" + label + L"b]hflip[" + label + L"b1];[" + label + L"c]vflip[" + label + L"c1];[" + label + L"d]hflip,vflip[" + label + L"d1];[" + label + L"a][" + label + L"b1]hstack[" + label + L"t];[" + label + L"c1][" + label + L"d1]hstack[" + label + L"u];[" + label + L"t][" + label + L"u]vstack,scale=" + size);
				break;

			case LookEffect::Mosaic:
			{
				int block = std::max(2, (int)std::lround((10.0f + 34.0f * strength) * unit));
				add(L"pixelize=w=" + std::to_wstring(block) + L":h=" + std::to_wstring(block) + L",drawgrid=x=0:y=0:w=" + std::to_wstring(block) + L":h=" + std::to_wstring(block) + L":t=1:color=black@" + Number(0.25f + 0.35f * strength));
				break;
			}

			case LookEffect::Prism:
			{
				float opacity = 0.30f + 0.25f * strength;
				add(L"split=3[" + label + L"a][" + label + L"b][" + label + L"c];[" + label + L"b]rgbashift=rh=-" + shift + L":bh=" + shift + L"[" + label + L"b1];[" + label + L"c]rgbashift=rh=" + shift + L":bh=-" + shift + L"[" + label + L"c1];[" + label + L"a][" + label + L"b1]blend=all_mode=screen:all_opacity=" + Number(opacity) + L"[" + label + L"m];[" + label + L"m][" + label + L"c1]blend=all_mode=screen:all_opacity=" + Number(opacity) + L",format=rgba");
				break;
			}

			case LookEffect::RadialBlur:
			{
				std::wstring branches = L"split=7[" + label + L"0]";
				std::wstring made;
				std::wstring all = L"[" + label + L"0]";
				for (int i = 1; i < 7; i++)
				{
					std::wstring own = label + std::to_wstring(i);
					std::wstring part = Number(1.0f - (0.012f + 0.055f * strength) * i);
					branches += L"[" + own + L"a]";
					made += L";[" + own + L"a]crop=iw*" + part + L":ih*" + part + L",scale=" + size + L"[" + own + L"]";
					all += L"[" + own + L"]";
				}
				add(branches + made + L";" + all + L"mix=inputs=7,format=rgba");
				break;
			}

			case LookEffect::InkOutline:
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]format=gray,edgedetect=low=" + Number(0.05f + 0.02f * strength) + L":high=" + Number(0.18f + 0.08f * strength) + L",negate,format=rgba[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=multiply,format=rgba");
				break;

			case LookEffect::EdgeGlow:
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]format=gray,edgedetect=low=0.06:high=0.2,gblur=sigma=" + Number(4.0f * unit) + L",format=rgba[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(0.4f + 0.45f * strength) + L",format=rgba");
				break;

			case LookEffect::Charcoal:
				add(BuildMatrixFilter(ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Contrast(1.15f))));
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]format=gray,edgedetect=low=0.07:high=0.22,negate,format=rgba[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=multiply,format=rgba");
				add(L"noise=alls=" + std::to_wstring((int)(8.0f + 18.0f * strength)) + L":allf=t+u");
				add(L"vignette=angle=" + Number(0.35f + 0.35f * strength));
				break;

			case LookEffect::Watercolor:
			{
				int levels = 8 - (int)std::lround(3.0f * strength);
				std::wstring step = L"'trunc(val*" + std::to_wstring(levels) + L"/256)*255/" + std::to_wstring(levels - 1) + L"'";
				add(L"format=rgba,gblur=sigma=" + Number((1.5f + 2.5f * strength) * unit));
				add(L"lutrgb=r=" + step + L":g=" + step + L":b=" + step);
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]format=gray,edgedetect=low=0.06:high=0.2,negate,format=rgba[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=multiply,format=rgba");
				add(BuildMatrixFilter(ColorMatrix::Saturation(1.12f).Blend(0.4f + 0.6f * strength)));
				break;
			}

			case LookEffect::StainedGlass:
			{
				int block = std::max(2, (int)std::lround((8.0f + 26.0f * strength) * unit));
				add(L"pixelize=w=" + std::to_wstring(block) + L":h=" + std::to_wstring(block) + L",format=rgba");
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]format=gray,edgedetect=low=0.04:high=0.12,negate,format=rgba[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=multiply,format=rgba");
				add(BuildMatrixFilter(ColorMatrix::Saturation(1.5f).Then(ColorMatrix::Contrast(1.12f)).Blend(0.4f + 0.6f * strength)));
				break;
			}

			case LookEffect::Interlace:
				add(L"drawgrid=x=-9:w=iw+18:h=2:t=1:color=black@" + Number(0.2f + 0.45f * strength));
				break;

			case LookEffect::StaticTv:
			{
				int distance = std::max(3, (int)std::lround(4.0f * unit));
				int thickness = std::max(1, (int)std::lround(1.0f * unit));
				add(BuildMatrixFilter(ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Contrast(1.2f)).Blend(0.5f + 0.5f * strength)));
				add(L"noise=alls=" + std::to_wstring((int)(8.0f + 18.0f * strength)) + L":allf=t+u");
				add(L"drawgrid=x=-9:w=iw+18:h=" + std::to_wstring(distance) + L":t=" + std::to_wstring(thickness) + L":color=black@" + Number(0.2f + 0.25f * strength));
				add(L"format=yuv444p,eq=eval=frame:brightness='" + Number(0.03f + 0.04f * strength) + L"*sin(" + time + L"*31)',format=rgba");
				break;
			}

			case LookEffect::TrackingError:
			{
				float room = 1.0f - 0.02f - 0.05f * strength;
				add(L"crop=w='iw*" + Number(room) + L"':h='ih*" + Number(room) + L"':x='(iw-ow)/2*(1+sin(" + time + L"*5+sin(" + time + L"*1.7)*1.5))':y='(ih-oh)/2'");
				add(L"scale=" + size);
				add(L"rgbashift=rh=-" + shift + L":bh=" + shift);
				add(L"noise=alls=" + std::to_wstring((int)(5.0f + 15.0f * strength)) + L":allf=t+u");
				break;
			}

			case LookEffect::Projector:
				add(BuildMatrixFilter(GetLookFilters()[15].matrix.Blend(0.35f + 0.45f * strength)));
				add(L"noise=alls=" + std::to_wstring((int)(8.0f + 18.0f * strength)) + L":allf=t+u");
				add(L"vignette=angle=" + Number(0.35f + 0.35f * strength));
				add(L"format=yuv444p,eq=eval=frame:brightness='" + Number(0.03f + 0.05f * strength) + L"*(0.5+0.5*sin(" + time + L"*37))',format=rgba");
				break;

			case LookEffect::CrtGlow:
			{
				int distance = std::max(3, (int)std::lround(5.0f * unit));
				int thickness = std::max(1, (int)std::lround(2.0f * unit));
				add(L"format=rgba,rgbashift=rh=-" + shift + L":bh=" + shift);
				add(L"drawgrid=x=-9:w=iw+18:h=" + std::to_wstring(distance) + L":t=" + std::to_wstring(thickness) + L":color=black@" + Number(0.22f + 0.3f * strength));
				add(L"vignette=angle=" + Number(0.35f + 0.35f * strength));
				add(L"format=rgba");
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]gblur=sigma=" + Number(8.0f * unit) + L"[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(0.25f + 0.35f * strength) + L",format=rgba");
				break;
			}

			case LookEffect::FilmStrip:
			{
				int bar = std::max(4, (int)std::lround(height * (0.08f + 0.04f * strength)));
				int holeWidth = std::max(4, (int)std::lround(width * 0.035f));
				int holeHeight = std::max(3, (int)std::lround(bar * 0.42f));
				int holes = std::max(3, std::min(12, (int)std::lround(width / (holeWidth * 2.4f))));
				int holeY = bar / 2 - holeHeight / 2;
				std::wstring filter = L"drawbox=x=0:y=0:w=iw:h=" + std::to_wstring(bar) + L":color=black:t=fill,drawbox=x=0:y=ih-" + std::to_wstring(bar) + L":w=iw:h=" + std::to_wstring(bar) + L":color=black:t=fill";
				for (int i = 0; i < holes; i++)
				{
					int holeX = (int)std::lround((i + 0.5) * width / holes - holeWidth / 2.0);
					filter += L",drawbox=x=" + std::to_wstring(holeX) + L":y=" + std::to_wstring(holeY) + L":w=" + std::to_wstring(holeWidth) + L":h=" + std::to_wstring(holeHeight) + L":color=0xD8D2C4:t=fill";
					filter += L",drawbox=x=" + std::to_wstring(holeX) + L":y=" + std::to_wstring(height - bar + holeY) + L":w=" + std::to_wstring(holeWidth) + L":h=" + std::to_wstring(holeHeight) + L":color=0xD8D2C4:t=fill";
				}
				add(filter);
				break;
			}

			case LookEffect::Polaroid:
			{
				int side = std::max(4, (int)std::lround(std::min(width, height) * (0.035f + 0.02f * strength)));
				int bottom = std::max(side, (int)std::lround(side * 2.6f));
				add(BuildMatrixFilter(ColorMatrix::Saturation(0.85f).Then(ColorMatrix::Gain(1.05f, 1.0f, 0.92f)).Then(ColorMatrix::Offset(0.04f, 0.03f, 0.02f)).Blend(0.35f + 0.65f * strength)));
				add(L"drawbox=x=0:y=0:w=iw:h=" + std::to_wstring(side) + L":color=0xF2ECDD:t=fill,drawbox=x=0:y=ih-" + std::to_wstring(bottom) + L":w=iw:h=" + std::to_wstring(bottom) + L":color=0xF2ECDD:t=fill,drawbox=x=0:y=0:w=" + std::to_wstring(side) + L":h=ih:color=0xF2ECDD:t=fill,drawbox=x=iw-" + std::to_wstring(side) + L":y=0:w=" + std::to_wstring(side) + L":h=ih:color=0xF2ECDD:t=fill");
				break;
			}

			case LookEffect::HeartGlow:
			{
				float dark = 0.40f + 0.30f * strength;
				float glow = 0.25f + 0.35f * strength;
				std::wstring ux = L"((X/W-0.5)*(W/H)*2.53)";
				std::wstring uy = L"((0.5-Y/H)*2.53+0.12)";
				std::wstring inside = L"(pow(" + ux + L"*" + ux + L"+" + uy + L"*" + uy + L"-1,3)-" + ux + L"*" + ux + L"*" + uy + L"*" + uy + L"*" + uy + L")";
				std::wstring mask = L"clip(-" + inside + L"*4,0,1)";
				std::wstring halo = L"(" + mask + L"*(1-" + mask + L")*4)";
				std::wstring factor = L"(1-" + Number(dark) + L"*(1-" + mask + L"))";
				std::wstring red = L"A*" + factor + L"+" + Number(255.0f * glow) + L"*" + halo;
				std::wstring green = L"A*" + factor + L"+" + Number(70.0f * glow) + L"*" + halo;
				std::wstring blue = L"A*" + factor + L"+" + Number(150.0f * glow) + L"*" + halo;
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"a][" + label + L"b]blend=c2_expr='" + red + L"':c0_expr='" + green + L"':c1_expr='" + blue + L"':c3_expr='A',format=rgba");
				break;
			}

			case LookEffect::Flicker:
			{
				float amount = 0.05f + 0.06f * strength;
				add(L"format=yuv444p,eq=eval=frame:brightness='" + Number(amount) + L"*(sin(" + time + L"*31)+0.4*sin(" + time + L"*53))',format=rgba");
				break;
			}

			case LookEffect::Pulse:
			{
				float contrast = 0.10f + 0.15f * strength;
				float brightness = 0.04f + 0.08f * strength;
				add(L"format=yuv444p,eq=eval=frame:contrast='1+" + Number(contrast) + L"*sin(" + time + L"*3.2+0.4)':brightness='" + Number(brightness) + L"*(0.5+0.5*sin(" + time + L"*3.2))',format=rgba");
				break;
			}

			case LookEffect::Breathing:
			{
				std::wstring more = Number(0.02f + 0.08f * strength) + L"*(0.5+0.5*sin(" + time + L"*2.4))";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]scale=w='2*trunc(iw*(1+" + more + L")/2)':h='2*trunc(ih*(1+" + more + L")/2)':eval=frame[" + label + L"c];[" + label + L"a][" + label + L"c]overlay=x='-W*0.5*" + more + L"':y='-H*0.5*" + more + L"':format=rgb,format=rgba");
				break;
			}

			case LookEffect::BounceZoom:
			{
				std::wstring more = Number(0.04f + 0.12f * strength) + L"*abs(sin(" + time + L"*3.5))";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]scale=w='2*trunc(iw*(1+" + more + L")/2)':h='2*trunc(ih*(1+" + more + L")/2)':eval=frame[" + label + L"c];[" + label + L"a][" + label + L"c]overlay=x='-W*0.5*" + more + L"':y='-H*0.5*" + more + L"':format=rgb,format=rgba");
				break;
			}

			case LookEffect::Drift:
			{
				float room = 1.0f - 0.02f - 0.04f * strength;
				add(L"crop=w='iw*" + Number(room) + L"':h='ih*" + Number(room) + L"':x='(iw-ow)/2*(1+0.85*sin(" + time + L"*0.9))':y='(ih-oh)/2*(1+0.5*sin(" + time + L"*0.6))'");
				add(L"scale=" + size);
				break;
			}

			case LookEffect::Handheld:
			{
				float room = 1.0f - 0.02f - 0.05f * strength;
				add(L"crop=w='iw*" + Number(room) + L"':h='ih*" + Number(room) + L"':x='(iw-ow)/2*(1+0.55*sin(" + time + L"*3.1)+0.25*sin(" + time + L"*7.3))':y='(ih-oh)/2*(1+0.5*cos(" + time + L"*2.7)+0.3*sin(" + time + L"*6.1))'");
				add(L"scale=" + size);
				break;
			}

			case LookEffect::KenBurns:
			{
				std::wstring more = Number(0.03f + 0.07f * strength) + L"*(0.5+0.5*sin(" + time + L"*0.8+0.6))";
				std::wstring panX = L"W*0.5*" + more + L"*0.7*sin(" + time + L"*0.55+0.3)";
				std::wstring panY = L"H*0.5*" + more + L"*0.5*sin(" + time + L"*0.4+1.1)";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]scale=w='2*trunc(iw*(1+" + more + L")/2)':h='2*trunc(ih*(1+" + more + L")/2)':eval=frame[" + label + L"c];[" + label + L"a][" + label + L"c]overlay=x='-W*0.5*" + more + L"+" + panX + L"':y='-H*0.5*" + more + L"+" + panY + L"':format=rgb,format=rgba");
				break;
			}

			case LookEffect::LightLeak:
			{
				float amount = 0.25f + 0.35f * strength;
				std::wstring cx = L"(0.15+0.7*(0.5+0.5*sin(" + blendTime + L"*0.7)))";
				std::wstring cy = L"(0.25+0.5*(0.5+0.5*cos(" + blendTime + L"*0.5)))";
				std::wstring glow = L"exp(-(pow(X/W-" + cx + L",2)*6+pow(Y/H-" + cy + L",2)*6))";
				std::wstring red = L"clip(A+" + Number(255.0f * amount) + L"*" + glow + L",0,255)";
				std::wstring green = L"clip(A+" + Number(140.0f * amount) + L"*" + glow + L",0,255)";
				std::wstring blue = L"clip(A+" + Number(60.0f * amount) + L"*" + glow + L",0,255)";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"a][" + label + L"b]blend=c2_expr='" + red + L"':c0_expr='" + green + L"':c1_expr='" + blue + L"':c3_expr='A',format=rgba");
				break;
			}

			case LookEffect::Rainbow:
			{
				float angle = 40.0f + 90.0f * strength;
				add(L"hue=h='" + Number(angle) + L"*sin(" + time + L"*1.6+0.8)'");
				break;
			}

			case LookEffect::VignettePulse:
			{
				float amount = 0.35f + 0.35f * strength;
				std::wstring pulse = L"(0.5+0.5*sin(" + blendTime + L"*2.2))";
				std::wstring shape = L"clip((pow((X/W-0.5)*2,2)+pow((Y/H-0.5)*2,2))/2,0,1)";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"a][" + label + L"b]blend=all_expr='A*(1-" + Number(amount) + L"*" + pulse + L"*" + shape + L")':c3_expr='A',format=rgba");
				break;
			}

			case LookEffect::ScreenRoll:
			{
				int speed = std::max(1, (int)std::lround((0.15f + 0.35f * strength) * height));
				std::wstring shiftExpr = L"mod(" + time + L"*" + std::to_wstring(speed) + L",H)";
				add(L"split=3[" + label + L"a][" + label + L"b][" + label + L"c];[" + label + L"a][" + label + L"b]overlay=x=0:y='" + shiftExpr + L"'[" + label + L"m];[" + label + L"m][" + label + L"c]overlay=x=0:y='" + shiftExpr + L"-H',format=rgba");
				break;
			}

			case LookEffect::MotionBlur:
			{
				int radius = std::max(1, (int)std::lround((4.0f + 26.0f * strength) * unit));
				add(L"avgblur=sizeX=" + std::to_wstring(radius) + L":sizeY=1");
				break;
			}

			case LookEffect::VerticalBlur:
			{
				int radius = std::max(1, (int)std::lround((4.0f + 26.0f * strength) * unit));
				add(L"avgblur=sizeX=1:sizeY=" + std::to_wstring(radius));
				break;
			}

			case LookEffect::AnamorphicBloom:
			{
				float threshold = 190.0f - 70.0f * strength;
				float gain = 0.8f + 1.4f * strength;
				int radius = std::max(2, (int)std::lround((22.0f + 52.0f * strength) * unit));
				float opacity = 0.35f + 0.45f * strength;
				std::wstring red = L"clip((val-" + Number(threshold) + L")*" + Number(gain * 0.30f) + L",0,255)";
				std::wstring green = L"clip((val-" + Number(threshold) + L")*" + Number(gain * 0.65f) + L",0,255)";
				std::wstring blue = L"clip((val-" + Number(threshold) + L")*" + Number(gain) + L",0,255)";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]lutrgb=r='" + red + L"':g='" + green + L"':b='" + blue + L"',avgblur=sizeX=" + std::to_wstring(radius) + L":sizeY=1[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(opacity) + L",format=rgba");
				break;
			}

			case LookEffect::GlassRipple:
			{
				float amplitude = (0.008f + 0.022f * strength) * std::min(width, height);
				std::wstring dist = L"sqrt(pow(X-W/2,2)+pow(Y-H/2,2))";
				std::wstring wave = L"sin(" + dist + L"/" + Number((float)std::min(width, height)) + L"*38-" + blendTime + L"*7)";
				std::wstring dx = Number(amplitude) + L"*" + wave + L"*(X-W/2)/(" + dist + L"+1)";
				std::wstring dy = Number(amplitude) + L"*" + wave + L"*(Y-H/2)/(" + dist + L"+1)";
				add(L"format=rgba,geq=r='r(X+" + dx + L",Y+" + dy + L")':g='g(X+" + dx + L",Y+" + dy + L")':b='b(X+" + dx + L",Y+" + dy + L")':a='alpha(X,Y)'");
				break;
			}

			case LookEffect::BlockGlitch:
			{
				int block = std::max(8, (int)std::lround(std::min(width, height) * (0.08f + 0.04f * strength)));
				float factor = 0.55f + 0.45f * strength;
				std::wstring moment = L"floor(" + blendTime + L"*12)";
				std::wstring bx = L"floor(X/" + std::to_wstring(block) + L")";
				std::wstring by = L"floor(Y/" + std::to_wstring(block) + L")";
				std::wstring sx = L"floor((mod(" + bx + L"*37+" + by + L"*17+" + moment + L"*29,23)-11)*" + Number(factor) + L"*W*0.0035)";
				std::wstring sy = L"floor((mod(" + bx + L"*13+" + by + L"*41+" + moment + L"*19,17)-8)*" + Number(factor) + L"*H*0.0035)";
				int split = std::max(1, (int)std::lround(width * 0.006f * (0.5f + 0.5f * strength)));
				add(L"format=rgba,geq=r='r(mod(X+" + sx + L"+" + std::to_wstring(split) + L",W),mod(Y+" + sy + L",H))':g='g(mod(X+" + sx + L",W),mod(Y+" + sy + L",H))':b='b(mod(X+" + sx + L"-" + std::to_wstring(split) + L",W),mod(Y+" + sy + L",H))':a='alpha(X,Y)':i=nearest");
				break;
			}

			case LookEffect::RgbDrift:
			{
				int amplitude = std::max(2, (int)std::lround(height * (0.012f + 0.018f * strength)));
				std::wstring offset = L"floor(" + std::to_wstring(amplitude) + L"*sin(" + blendTime + L"*2.3+0.9))";
				add(L"format=rgba,geq=r='r(X,mod(Y+" + offset + L",H))':g='g(X,Y)':b='b(X,mod(Y-" + offset + L",H))':a='alpha(X,Y)':i=nearest");
				break;
			}

			case LookEffect::Halftone:
			{
				int cell = std::max(4, (int)std::lround(std::min(width, height) * (0.014f + 0.012f * strength)));
				std::wstring half = Number(cell * 0.5f);
				std::wstring cx = L"mod(X+" + half + L"," + std::to_wstring(cell) + L")-" + half;
				std::wstring cy = L"mod(Y+" + half + L"," + std::to_wstring(cell) + L")-" + half;
				std::wstring dist = L"sqrt((" + cx + L")*(" + cx + L")+(" + cy + L")*(" + cy + L"))/" + half;
				std::wstring luma = L"((0.2126*r(X,Y)+0.7152*g(X,Y)+0.0722*b(X,Y))/255)";
				std::wstring dot = L"clip((0.64*sqrt(" + luma + L")-" + dist + L")*4,0,1)*255";
				add(L"format=rgba,geq=r='" + dot + L"':g='" + dot + L"':b='" + dot + L"':a='alpha(X,Y)':i=nearest");
				break;
			}

			case LookEffect::StarFilter:
			{
				float threshold = 135.0f - 45.0f * strength;
				float gain = 0.9f + 1.1f * strength;
				float opacity = 0.55f + 0.35f * strength;
				std::wstring bright = L"clip((val-" + Number(threshold) + L")*" + Number(gain) + L",0,255)";
				std::wstring kernel = L"0 0 0 0 0.020 0 0 0 0 0 0 0 0 0.060 0 0 0 0 0 0 0.015 0 0.120 0 0.015 0 0 0 0 0.040 0.220 0.040 0 0 0 0.020 0.060 0.120 0.220 0.400 0.220 0.120 0.060 0.020 0 0 0 0.040 0.220 0.040 0 0 0 0 0 0.015 0 0.120 0 0.015 0 0 0 0 0 0 0 0.060 0 0 0 0 0 0 0 0 0.020 0 0 0 0";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"b]lutrgb=r='" + bright + L"':g='" + bright + L"':b='" + bright + L"',convolution=0m='" + kernel + L"':1m='" + kernel + L"':2m='" + kernel + L"':3m='0 0 0 0 1 0 0 0 0':0rdiv=1:1rdiv=1:2rdiv=1[" + label + L"c];[" + label + L"a][" + label + L"c]blend=all_mode=screen:all_opacity=" + Number(opacity) + L",format=rgba");
				break;
			}

			case LookEffect::LightSweep:
			{
				float amount = 110.0f + 90.0f * strength;
				std::wstring position = L"(mod(" + blendTime + L"*0.55+0.25,1)*1.5-0.25)";
				std::wstring diagonal = L"(X/W*0.75+Y/H*0.5)";
				std::wstring glow = L"exp(-pow((" + diagonal + L"-" + position + L")/0.16,2))";
				std::wstring red = L"clip(A+" + Number(amount) + L"*" + glow + L",0,255)";
				std::wstring green = L"clip(A+" + Number(amount * 0.92f) + L"*" + glow + L",0,255)";
				std::wstring blue = L"clip(A+" + Number(amount * 0.78f) + L"*" + glow + L",0,255)";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"a][" + label + L"b]blend=c2_expr='" + red + L"':c0_expr='" + green + L"':c1_expr='" + blue + L"':c3_expr='A',format=rgba");
				break;
			}

			case LookEffect::NeonScan:
			{
				float amount = 90.0f + 110.0f * strength;
				std::wstring position = L"(mod(" + blendTime + L"*0.42+0.15,1))";
				std::wstring band = L"exp(-pow((Y/H-" + position + L")/0.075,2))";
				std::wstring scan = L"(0.5+0.5*sin(Y*1.4+" + blendTime + L"*7))";
				std::wstring dim = L"(1-" + Number(0.22f * strength) + L"*" + scan + L")";
				std::wstring red = L"clip(A*" + dim + L"+" + Number(0.20f * amount) + L"*" + band + L",0,255)";
				std::wstring green = L"clip(A*" + dim + L"+" + Number(0.85f * amount) + L"*" + band + L",0,255)";
				std::wstring blue = L"clip(A*" + dim + L"+" + Number(amount) + L"*" + band + L",0,255)";
				add(L"split[" + label + L"a][" + label + L"b];[" + label + L"a][" + label + L"b]blend=c2_expr='" + red + L"':c0_expr='" + green + L"':c1_expr='" + blue + L"':c3_expr='A',format=rgba");
				break;
			}

			default:
				break;
		}

		if (track != nullptr)
			add(L"format=rgba[" + label + L"o];[" + label + L"m][" + label + L"o]mix@" + label + L"=inputs=2:weights='0 1',format=rgba");
	}

	return chain;
}




namespace QuickCut
{
	static void ApplyMatrix(const ColorMatrix& matrix, std::vector<BYTE>& pixels)
	{
		for (size_t i = 0; i + 3 < pixels.size(); i += 4)
		{
			float red = pixels[i + 2];
			float green = pixels[i + 1];
			float blue = pixels[i];
			for (int row = 0; row < 3; row++)
				pixels[i + 2 - row] = ToByte(matrix.values[row][0] * red + matrix.values[row][1] * green + matrix.values[row][2] * blue + matrix.values[row][3] * 255.0f);
		}
	}

	/* Two passes of a box blur, which is close enough to a soft one. */
	static void BlurPixels(int width, int height, int radius, std::vector<BYTE>& pixels)
	{
		std::vector<BYTE> source;
		for (int pass = 0; pass < 4; pass++)
		{
			source = pixels;
			bool isHorizontal = pass % 2 == 0;
			for (int y = 0; y < height; y++)
			{
				for (int x = 0; x < width; x++)
				{
					int sums[3] = {};
					for (int offset = -radius; offset <= radius; offset++)
					{
						int sampleX = isHorizontal ? std::max(0, std::min(width - 1, x + offset)) : x;
						int sampleY = isHorizontal ? y : std::max(0, std::min(height - 1, y + offset));
						const BYTE* sample = &source[((size_t)sampleY * width + sampleX) * 4];
						for (int channel = 0; channel < 3; channel++)
							sums[channel] += sample[channel];
					}

					for (int channel = 0; channel < 3; channel++)
						pixels[((size_t)y * width + x) * 4 + channel] = (BYTE)(sums[channel] / (radius * 2 + 1));
				}
			}
		}
	}

	static void AddNoise(float amount, std::vector<BYTE>& pixels)
	{
		unsigned int seed = 7;
		for (size_t i = 0; i + 3 < pixels.size(); i += 4)
		{
			seed = seed * 1103515245u + 12345u;
			float noise = ((float)((seed >> 16) & 0xFF) / 127.5f - 1.0f) * amount;
			for (int channel = 0; channel < 3; channel++)
				pixels[i + channel] = ToByte(pixels[i + channel] + noise);
		}
	}

	static void AddVignette(int width, int height, float angle, std::vector<BYTE>& pixels)
	{
		float diagonal = std::sqrt((float)(width * width + height * height)) / 2.0f;
		ForEachRow(height, [=, &pixels](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				for (int x = 0; x < width; x++)
				{
					float distance = std::sqrt((x - width / 2.0f) * (x - width / 2.0f) + (y - height / 2.0f) * (y - height / 2.0f)) / diagonal;
					float shade = std::cos(angle * distance);
					shade = shade * shade;
					shade = shade * shade;
					BYTE* pixel = &pixels[((size_t)y * width + x) * 4];
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = ToByte(pixel[channel] * shade);
				}
			}
		});
	}

	/* The same for every core; the full pictures of an export are far too large for one thread. */
	static void ApplyMatrixFast(const ColorMatrix& matrix, int width, int height, std::vector<BYTE>& pixels)
	{
		ForEachRow(height, [&](int first, int last)
		{
			for (size_t i = (size_t)first * width * 4; i < (size_t)last * width * 4 && i + 3 < pixels.size(); i += 4)
			{
				float red = pixels[i + 2];
				float green = pixels[i + 1];
				float blue = pixels[i];
				for (int row = 0; row < 3; row++)
					pixels[i + 2 - row] = ToByte(matrix.values[row][0] * red + matrix.values[row][1] * green + matrix.values[row][2] * blue + matrix.values[row][3] * 255.0f);
			}
		});
	}

	static void AddNoiseFast(float amount, int width, int height, std::vector<BYTE>& pixels)
	{
		ForEachRow(height, [=, &pixels](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				unsigned int seed = (unsigned int)y * 9781u + 7u;
				for (int x = 0; x < width; x++)
				{
					seed = seed * 1103515245u + 12345u;
					float noise = ((float)((seed >> 16) & 0xFF) / 127.5f - 1.0f) * amount;
					BYTE* pixel = &pixels[((size_t)y * width + x) * 4];
					for (int channel = 0; channel < 3; channel++)
						pixel[channel] = ToByte(pixel[channel] + noise);
				}
			}
		});
	}

	static void DarkenLines(int width, int height, int distance, float amount, std::vector<BYTE>& pixels)
	{
		for (int y = 0; y < height; y += distance)
		{
			for (int x = 0; x < width * 4; x++)
			{
				if (x % 4 != 3)
					pixels[(size_t)y * width * 4 + x] = ToByte(pixels[(size_t)y * width * 4 + x] * (1.0f - amount));
			}
		}
	}

	static void ShiftColors(int width, int height, int shift, std::vector<BYTE>& pixels)
	{
		std::vector<BYTE> source = pixels;
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				size_t row = (size_t)y * width;
				pixels[(row + x) * 4 + 2] = source[(row + std::min(width - 1, x + shift)) * 4 + 2];
				pixels[(row + x) * 4] = source[(row + std::max(0, x - shift)) * 4];
			}
		}
	}

	static void ApplyEffectToPixels(LookEffect effect, float strength, int width, int height, std::vector<BYTE>& pixels)
	{
		std::vector<BYTE> source;
		switch (effect)
		{
			case LookEffect::Blur:
				BlurPixels(width, height, 1 + (int)(3.0f * strength), pixels);
				break;

			case LookEffect::Glow:
				source = pixels;
				BlurPixels(width, height, 3, source);
				for (size_t i = 0; i < pixels.size(); i++)
				{
					if (i % 4 == 3)
						continue;

					float screen = 255.0f - (255.0f - pixels[i]) * (255.0f - source[i]) / 255.0f;
					pixels[i] = ToByte(pixels[i] + (screen - pixels[i]) * (0.2f + 0.7f * strength));
				}
				break;

			case LookEffect::FilmGrain:
				AddNoiseFast(12.0f + 46.0f * strength, width, height, pixels);
				break;

			case LookEffect::ColorShift:
				ShiftColors(width, height, 1 + (int)(4.0f * strength), pixels);
				break;

			case LookEffect::Vhs:
				ShiftColors(width, height, 1 + (int)(3.0f * strength), pixels);
				ApplyMatrix(ColorMatrix::Saturation(1.25f).Then(ColorMatrix::Contrast(0.9f)), pixels);
				AddNoise(6.0f + 24.0f * strength, pixels);
				DarkenLines(width, height, 3, 0.15f + 0.2f * strength, pixels);
				break;

			case LookEffect::ScanLines:
				DarkenLines(width, height, 3, 0.2f + 0.6f * strength, pixels);
				break;

			case LookEffect::Pixelate:
			{
				int block = 3 + (int)(8.0f * strength);
				source = pixels;
				for (int y = 0; y < height; y++)
				{
					for (int x = 0; x < width; x++)
					{
						int sampleX = std::min(width - 1, x / block * block + block / 2);
						int sampleY = std::min(height - 1, y / block * block + block / 2);
						std::copy_n(&source[((size_t)sampleY * width + sampleX) * 4], 4, &pixels[((size_t)y * width + x) * 4]);
					}
				}
				break;
			}

			case LookEffect::Mirror:
				for (int y = 0; y < height; y++)
				{
					for (int x = width / 2; x < width; x++)
						std::copy_n(&pixels[((size_t)y * width + (width - 1 - x)) * 4], 4, &pixels[((size_t)y * width + x) * 4]);
				}
				break;

			case LookEffect::Sketch:
				ApplyMatrix(ColorMatrix::Saturation(0.0f), pixels);
				source = pixels;
				for (int y = 0; y < height; y++)
				{
					for (int x = 0; x < width; x++)
					{
						size_t index = ((size_t)y * width + x) * 4;
						int right = source[((size_t)y * width + std::min(width - 1, x + 1)) * 4];
						int below = source[((size_t)std::min(height - 1, y + 1) * width + x) * 4];
						BYTE value = ToByte(255.0f - 7.0f * (std::abs(right - source[index]) + std::abs(below - source[index])));
						pixels[index] = pixels[index + 1] = pixels[index + 2] = value;
					}
				}
				break;

			case LookEffect::Negative:
				ApplyMatrix(ColorMatrix::Contrast(-1.0f).Blend(0.75f + 0.25f * strength), pixels);
				break;

			case LookEffect::Posterize:
			{
				int levels = 7 - (int)std::lround(4.0f * strength);
				for (size_t i = 0; i < pixels.size(); i++)
				{
					if (i % 4 != 3)
						pixels[i] = (BYTE)(pixels[i] * levels / 256 * 255 / (levels - 1));
				}
				break;
			}

			case LookEffect::Vignette:
				AddVignette(width, height, 0.35f + 0.75f * strength, pixels);
				break;

			case LookEffect::Shake:
				/* A still picture can't shake, two pictures beside each other look like it. */
				source = pixels;
				for (int y = 0; y < height; y++)
				{
					for (int x = 0; x < width; x++)
					{
						size_t moved = ((size_t)std::min(height - 1, y + 3) * width + std::min(width - 1, x + 5)) * 4;
						for (int channel = 0; channel < 3; channel++)
							pixels[((size_t)y * width + x) * 4 + channel] = (BYTE)((source[((size_t)y * width + x) * 4 + channel] + source[moved + channel]) / 2);
					}
				}
				break;

			case LookEffect::OldFilm:
				ApplyMatrixFast(GetLookFilters()[15].matrix.Blend(0.4f + 0.6f * strength), width, height, pixels);
				AddNoiseFast(10.0f + 30.0f * strength, width, height, pixels);
				AddVignette(width, height, 0.4f + 0.6f * strength, pixels);
				break;

			case LookEffect::Crisp:
				source = pixels;
				BlurPixels(width, height, 1, source);
				for (size_t i = 0; i < pixels.size(); i++)
					pixels[i] = i % 4 == 3 ? pixels[i] : ToByte(pixels[i] + (pixels[i] - source[i]) * (0.8f + 2.4f * strength));
				break;

			case LookEffect::Fisheye:
				source = pixels;
				for (int y = 0; y < height; y++)
				{
					for (int x = 0; x < width; x++)
					{
						float cx = (x + 0.5f) / width * 2.0f - 1.0f;
						float cy = (y + 0.5f) / height * 2.0f - 1.0f;
						float factor = (0.62f + 0.38f * (cx * cx + cy * cy) * 0.5f) / 0.95f;
						int sampleX = std::max(0, std::min(width - 1, (int)((cx * factor + 1.0f) * 0.5f * width)));
						int sampleY = std::max(0, std::min(height - 1, (int)((cy * factor + 1.0f) * 0.5f * height)));
						std::copy_n(&source[((size_t)sampleY * width + sampleX) * 4], 4, &pixels[((size_t)y * width + x) * 4]);
					}
				}
				break;

			case LookEffect::Thermal:
				ApplyMatrix(ColorMatrix::Saturation(0.0f), pixels);
				for (size_t i = 0; i + 3 < pixels.size(); i += 4)
				{
					float value = pixels[i] / 255.0f;
					pixels[i + 2] = ToByte(255.0f * Clamp01(value * 2.4f));
					pixels[i + 1] = ToByte(255.0f * Clamp01(value * 2.4f - 0.8f));
					pixels[i] = ToByte(255.0f * Clamp01(value < 0.25f ? value * 1.6f : value * 3.0f - 2.0f));
				}
				break;

			case LookEffect::NeonEdges:
			case LookEffect::Emboss:
				source = pixels;
				for (int y = 0; y < height; y++)
				{
					for (int x = 0; x < width; x++)
					{
						size_t index = ((size_t)y * width + x) * 4;
						size_t before = ((size_t)std::max(0, y - 1) * width + std::max(0, x - 1)) * 4;
						size_t behind = ((size_t)std::min(height - 1, y + 1) * width + std::min(width - 1, x + 1)) * 4;
						int edge = 0;
						for (int channel = 0; channel < 3; channel++)
							edge = std::max(edge, std::abs(source[behind + channel] - source[before + channel]));
						for (int channel = 0; channel < 3; channel++)
							pixels[index + channel] = effect == LookEffect::Emboss ? ToByte(source[index + channel] + 2.0f * strength * (source[behind + channel] - source[before + channel])) : ToByte(source[index + channel] * std::min(1.0f, edge / 40.0f) * 1.5f);
					}
				}
				break;

			case LookEffect::NightVision:
				ApplyMatrix(ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Gain(0.25f, 1.35f, 0.35f)).Blend(0.5f + 0.5f * strength), pixels);
				AddNoise(10.0f + 26.0f * strength, pixels);
				AddVignette(width, height, 0.6f + 0.5f * strength, pixels);
				break;

			case LookEffect::Strobe:
				ApplyMatrix(ColorMatrix::Offset(0.1f + 0.35f * strength, 0.1f + 0.35f * strength, 0.1f + 0.35f * strength), pixels);
				break;

			case LookEffect::LightTrails:
			case LookEffect::Ghost:
				source = pixels;
				for (int y = 0; y < height; y++)
				{
					for (int x = 0; x < width; x++)
					{
						size_t index = ((size_t)y * width + x) * 4;
						for (int step = 1; step <= 3; step++)
						{
							const BYTE* sample = &source[((size_t)y * width + std::max(0, x - step * 5)) * 4];
							for (int channel = 0; channel < 3; channel++)
								pixels[index + channel] = effect == LookEffect::Ghost ? ToByte(pixels[index + channel] * 0.72f + sample[channel] * 0.28f) : std::max(pixels[index + channel], ToByte(sample[channel] * (1.0f - step * 0.12f)));
						}
					}
				}
				break;

			case LookEffect::Kaleidoscope:
				source = pixels;
				for (int y = 0; y < height; y++)
				{
					for (int x = 0; x < width; x++)
					{
						int sampleX = (int)(width / 2 * strength) + std::min(x, width - 1 - x);
						int sampleY = height / 4 + std::min(y, height - 1 - y);
						std::copy_n(&source[((size_t)std::min(height - 1, sampleY) * width + std::min(width - 1, sampleX)) * 4], 4, &pixels[((size_t)y * width + x) * 4]);
					}
				}
				break;

			case LookEffect::Letterbox:
			{
				int bar = std::max(1, (int)std::lround(height * (0.04f + 0.14f * strength)));
				for (int y = 0; y < height; y++)
				{
					for (int x = 0; (y < bar || y >= height - bar) && x < width; x++)
						pixels[((size_t)y * width + x) * 4] = pixels[((size_t)y * width + x) * 4 + 1] = pixels[((size_t)y * width + x) * 4 + 2] = 0;
				}
				break;
			}

			case LookEffect::Dream:
				source = pixels;
				BlurPixels(width, height, 3, source);
				for (size_t i = 0; i < pixels.size(); i++)
					pixels[i] = i % 4 == 3 ? pixels[i] : ToByte(pixels[i] + std::max(0, source[i] - pixels[i]) * (0.35f + 0.6f * strength));
				ApplyMatrix(ColorMatrix::Saturation(1.1f).Then(ColorMatrix::Offset(0.05f, 0.02f, 0.06f)), pixels);
				break;

			default:
			{
				/* The newer ones look right in any size, so there's nothing of their own for small pictures. */
				ClipLook look;
				look.effects.push_back(effect);
				look.effectStrengths[(size_t)effect] = strength;
				ApplyLookToFrame(look, 0.03, width, height, pixels);
				break;
			}
		}
	}
}

bool QuickCut::IsCardLookEffect(LookEffect effect)
{
	switch (effect)
	{
		case LookEffect::FilmGrain:
		case LookEffect::Vignette:
		case LookEffect::OldFilm:
		case LookEffect::NightVision:
		case LookEffect::Mogg:
		case LookEffect::Phonk:
			return true;

		default:
			return false;
	}
}

bool QuickCut::GetCardLookParts(const ClipLook& look, double seconds, ColorMatrix& matrix, float& grain, float& vignette)
{
	matrix = ColorMatrix();
	grain = 0.0f;
	vignette = 0.0f;
	if (look.filterIndex > 0 && look.filterStrength > 0.005f)
		matrix = matrix.Then(GetLookFilters()[(size_t)std::min(look.filterIndex, GetLookFilterCount() - 1)].matrix.Blend(look.filterStrength));

	for (LookEffect effect : look.effects)
	{
		float strength = Clamp01(look.GetStrength(effect, seconds));
		switch (effect)
		{
			case LookEffect::FilmGrain:
				grain += (8.0f + 52.0f * strength) / 255.0f;
				break;

			case LookEffect::Vignette:
				vignette += 0.35f + 0.75f * strength;
				break;

			case LookEffect::OldFilm:
				matrix = matrix.Then(GetLookFilters()[15].matrix.Blend(0.4f + 0.6f * strength));
				grain += (10.0f + 40.0f * strength) / 255.0f;
				vignette += 0.4f + 0.6f * strength;
				break;

			case LookEffect::NightVision:
				matrix = matrix.Then(ColorMatrix::Saturation(0.0f).Then(ColorMatrix::Gain(0.25f, 1.35f, 0.35f)).Then(ColorMatrix::Offset(0.0f, 0.05f, 0.0f)).Blend(0.5f + 0.5f * strength));
				grain += (10.0f + 36.0f * strength) / 255.0f;
				vignette += 0.6f + 0.5f * strength;
				break;

			case LookEffect::Mogg:
				matrix = matrix.Then(GetMoggMatrix(strength));
				vignette += 0.45f + 0.5f * strength;
				break;

			case LookEffect::Phonk:
				matrix = matrix.Then(GetPhonkMatrix(strength));
				grain += (8.0f + 26.0f * strength) / 255.0f;
				vignette += 0.5f + 0.4f * strength;
				break;

			default:
				return false;
		}
	}
	return true;
}

void QuickCut::ApplyLookToPixels(const ClipLook& look, int width, int height, std::vector<BYTE>& pixels)
{
	if (width <= 0 || height <= 0 || pixels.size() < (size_t)width * height * 4)
		return;

	if (look.filterIndex > 0)
		ApplyMatrixFast(GetLookFilters()[std::min(look.filterIndex, GetLookFilterCount() - 1)].matrix.Blend(look.filterStrength), width, height, pixels);

	for (LookEffect effect : look.effects)
		ApplyEffectToPixels(effect, Clamp01(look.effectStrengths[(size_t)effect]), width, height, pixels);
}




namespace QuickCut
{
	/* The same number for the same place every time, from 0 to 1. */
	static float Scatter(int x, int y, int seed = 0)
	{
		unsigned int value = (unsigned int)x * 374761393u + (unsigned int)y * 668265263u + (unsigned int)seed * 2246822519u;
		value = (value ^ (value >> 13)) * 1274126177u;
		return (float)((value ^ (value >> 16)) & 0xFFFF) / 65535.0f;
	}

	/* Clouds, for edges that don't look like a ruler was used. */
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

	/* The transitions that aren't FFmpeg's. The progress runs from 0 to 1. */
	static void MixDrawnTransition(LookTransition transition, float progress, int width, int height, const unsigned int* first, const unsigned int* second, unsigned int* target)
	{
		auto mix = [](unsigned int a, unsigned int b, float amount)
		{
			int weight = (int)(Clamp01(amount) * 256.0f); // Of the second one.
			unsigned int redBlue = (((a & 0xFF00FFu) * (256 - weight) + (b & 0xFF00FFu) * weight) >> 8) & 0xFF00FFu;
			unsigned int green = (((a >> 8) & 0xFFu) * (256 - weight) + ((b >> 8) & 0xFFu) * weight) & 0x00FF00u;
			return 0xFF000000u | redBlue | green;
		};
		auto at = [width, height](const unsigned int* pixels, int x, int y) { return pixels[(size_t)std::max(0, std::min(height - 1, y)) * width + std::max(0, std::min(width - 1, x))]; };
		auto scale = [](unsigned int color, float amount)
		{
			unsigned int result = 0xFF000000u;
			for (int shift = 0; shift < 24; shift += 8)
				result |= (unsigned int)ToByte(((color >> shift) & 0xFFu) * amount) << shift;
			return result;
		};
		float eased = SmoothStep(0.0f, 1.0f, progress);
		int block = std::max(1, (int)std::lround(std::min(width, height) * 0.12f * (1.0f - std::fabs(progress * 2.0f - 1.0f))));

		ForEachRow(height, [&](int firstRow, int lastRow)
		{
		for (int y = firstRow; y < lastRow; y++)
		{
			float v = (y + 0.5f) / height;
			for (int x = 0; x < width; x++)
			{
				float u = (x + 0.5f) / width;
				size_t index = (size_t)y * width + x;
				unsigned int a = first[index];
				unsigned int b = second[index];
				unsigned int result = b;
				switch (transition)
				{
					case LookTransition::Dissolve: result = Scatter(x, y) < progress ? b : a; break;
					case LookTransition::Pixels: result = mix(at(first, x / block * block + block / 2, y / block * block + block / 2), at(second, x / block * block + block / 2, y / block * block + block / 2), (progress - 0.35f) / 0.3f); break;

					case LookTransition::Clock:
					{
						float angle = std::atan2(u - 0.5f, (0.5f - v) * height / width) / 6.2831853f;
						result = mix(a, b, (progress * 1.02f - (angle < 0.0f ? angle + 1.0f : angle)) * 80.0f + 0.5f);
						break;
					}

					case LookTransition::SoftLeft: result = mix(a, b, (progress * 1.4f - (1.0f - u)) / 0.4f); break;
					case LookTransition::SoftRight: result = mix(a, b, (progress * 1.4f - u) / 0.4f); break;

					case LookTransition::SqueezeSideways:
					{
						float place = (u - 0.5f) / std::max(0.0001f, 1.0f - eased) + 0.5f;
						result = place < 0.0f || place > 1.0f ? b : at(first, (int)(place * width), y);
						break;
					}

					case LookTransition::SqueezeDown:
					{
						float place = 1.0f - (1.0f - v) / std::max(0.0001f, 1.0f - eased);
						result = place < 0.0f ? b : at(first, x, (int)(place * height));
						break;
					}

					case LookTransition::DoorsOpen:
					{
						int moved = (int)(eased * width * 0.5f);
						result = u < 0.5f ? (x + moved < width / 2 ? at(first, x + moved, y) : b) : (x - moved >= width / 2 ? at(first, x - moved, y) : b);
						break;
					}

					case LookTransition::DoorsClose:
					{
						int moved = (int)((1.0f - eased) * width * 0.5f);
						result = u < 0.5f ? (x < width / 2 - moved ? at(second, x + moved, y) : a) : (x >= width / 2 + moved ? at(second, x - moved, y) : a);
						break;
					}

					case LookTransition::Diagonal: result = mix(a, b, (progress * 2.12f - (u + v)) / 0.12f); break;

					case LookTransition::Cover:
					{
						int offset = (int)((1.0f - eased) * width);
						result = x >= offset ? at(second, x - offset, y) : scale(a, 1.0f - 0.45f * eased);
						break;
					}

					case LookTransition::Reveal:
					{
						int offset = (int)(eased * width);
						result = x < width - offset ? at(first, x + offset, y) : scale(b, 0.55f + 0.45f * eased);
						break;
					}

					case LookTransition::BlurThrough:
					{
						/* A few samples in a row are enough while everything rushes by. */
						int reach = (int)(width * 0.16f * (1.0f - std::fabs(progress * 2.0f - 1.0f)));
						unsigned int sums[3] = {};
						for (int step = -6; step <= 6; step++)
						{
							unsigned int color = mix(at(first, x + reach * step / 6, y), at(second, x + reach * step / 6, y), (progress - 0.3f) / 0.4f);
							for (int channel = 0; channel < 3; channel++)
								sums[channel] += (color >> (channel * 8)) & 0xFFu;
						}
						result = 0xFF000000u | (sums[0] / 13) | ((sums[1] / 13) << 8) | ((sums[2] / 13) << 16);
						break;
					}

					case LookTransition::Gray:
					{
						unsigned int color = mix(a, b, progress);
						unsigned int light = (((color >> 16) & 0xFFu) * 54 + ((color >> 8) & 0xFFu) * 183 + (color & 0xFFu) * 19) >> 8;
						result = mix(color, 0xFF000000u | light * 0x010101u, 1.6f - 3.2f * std::fabs(progress - 0.5f));
						break;
					}

					case LookTransition::Glitch:
					{
						/* Stripes jump sideways and the colors come apart, twelve times on the way. */
						int moment = (int)(progress * 12.0f);
						int stripe = (int)(v * 18.0f);
						float force = 1.0f - std::fabs(progress * 2.0f - 1.0f);
						int moved = Scatter(stripe, moment, 3) < 0.55f * force ? (int)((Scatter(stripe, moment, 5) - 0.5f) * width * 0.3f * force) : 0;
						int split = (int)(width * 0.018f * force);
						const unsigned int* source = Scatter(stripe, moment, 9) < progress ? second : first;
						result = (at(source, x + moved, y) & 0xFF00FF00u) | (at(source, x + moved + split, y) & 0xFF0000u) | (at(source, x + moved - split, y) & 0xFFu);
						break;
					}

					case LookTransition::Burn:
					{
						float cloud = Cloud(u * 5.0f, v * 5.0f * height / width) * 0.7f + Cloud(u * 17.0f, v * 17.0f * height / width) * 0.3f;
						float distance = cloud - (progress * 1.3f - 0.15f);
						result = distance > 0.0f ? scale(a, Clamp01(distance / 0.12f)) : b;
						if (std::fabs(distance) < 0.05f)
							result = mix(result, 0xFFFF9A28u, 1.0f - std::fabs(distance) / 0.05f);
						break;
					}

					default:
						break;
				}
				target[index] = result | 0xFF000000u;
			}
		}
		});
	}
}

void QuickCut::MixTransition(LookTransition transition, float progress, int width, int height, const std::vector<BYTE>& from, const std::vector<BYTE>& to, std::vector<BYTE>& mixed)
{
	size_t size = (size_t)width * height * 4;
	mixed.resize(size);
	if (from.size() < size || to.size() < size)
		return;

	/* The same formulas as in FFmpeg's xfade, where the progress runs from 1 to 0. */
	float left = 1.0f - Clamp01(progress);
	const unsigned int* first = (const unsigned int*)from.data();
	const unsigned int* second = (const unsigned int*)to.data();
	unsigned int* target = (unsigned int*)mixed.data();

	auto mixPixel = [](unsigned int a, unsigned int b, float amount)
	{
		int weight = (int)(Clamp01(amount) * 256.0f);
		unsigned int redBlue = (((a & 0xFF00FFu) * weight + (b & 0xFF00FFu) * (256 - weight)) >> 8) & 0xFF00FFu;
		unsigned int green = (((a >> 8) & 0xFFu) * weight + ((b >> 8) & 0xFFu) * (256 - weight)) & 0x00FF00u;
		return 0xFF000000u | redBlue | green;
	};

	if (transition >= firstTrendTransition)
	{
		MixTrendTransition(transition, 1.0f - left, width, height, first, second, target);
		return;
	}
	if (transition >= LookTransition::Dissolve)
	{
		MixDrawnTransition(transition, 1.0f - left, width, height, first, second, target);
		return;
	}

	ForEachRow(height, [&](int firstRow, int lastRow)
	{
	for (int y = firstRow; y < lastRow; y++)
	{
		for (int x = 0; x < width; x++)
		{
			size_t index = (size_t)y * width + x;
			unsigned int a = first[index];
			unsigned int b = second[index];
			unsigned int result = b;

			switch (transition)
			{
				case LookTransition::Fade:
					result = mixPixel(a, b, left);
					break;

				case LookTransition::ThroughBlack:
				case LookTransition::ThroughWhite:
				{
					/* Halfway is the cut, where only the middle color is seen. */
					unsigned int middle = transition == LookTransition::ThroughBlack ? 0xFF000000u : 0xFFFFFFFFu;
					float progress = 1.0f - left;
					if (progress < 0.5f)
						result = mixPixel(a, middle, 1.0f - progress * 2.0f);
					else
						result = mixPixel(b, middle, progress * 2.0f - 1.0f);
					break;
				}

				case LookTransition::WipeLeft: result = x > width * left ? b : a; break;
				case LookTransition::WipeRight: result = x > width * (1.0f - left) ? a : b; break;
				case LookTransition::WipeUp: result = y > height * left ? b : a; break;
				case LookTransition::WipeDown: result = y > height * (1.0f - left) ? a : b; break;

				case LookTransition::SlideLeft:
				case LookTransition::SlideRight:
				{
					int offset = (int)(left * width);
					if (transition == LookTransition::SlideLeft)
						result = x >= offset ? second[index - offset] : first[index - offset + width];
					else
						result = x < width - offset ? second[index + offset] : first[index - (width - offset)];
					break;
				}

				case LookTransition::SlideUp:
				case LookTransition::SlideDown:
				{
					int offset = (int)(left * height);
					if (transition == LookTransition::SlideUp)
						result = y >= offset ? second[(size_t)(y - offset) * width + x] : first[(size_t)(y - offset + height) * width + x];
					else
						result = y < height - offset ? second[(size_t)(y + offset) * width + x] : first[(size_t)(y - (height - offset)) * width + x];
					break;
				}

				case LookTransition::CircleOpen:
				case LookTransition::CircleClose:
				{
					float radius = std::sqrt((float)(width / 2 * (width / 2) + height / 2 * (height / 2)));
					float distance = std::sqrt((float)((x - width / 2) * (x - width / 2) + (y - height / 2) * (y - height / 2))) / radius;
					if (transition == LookTransition::CircleOpen)
						result = mixPixel(a, b, SmoothStep(0.0f, 1.0f, distance + (left - 0.5f) * 3.0f));
					else
						result = mixPixel(b, a, SmoothStep(0.0f, 1.0f, distance + (0.5f - left) * 3.0f));
					break;
				}

				case LookTransition::ZoomIn:
				{
					float zoom = SmoothStep(0.5f, 1.0f, left);
					int sampleX = (int)std::lround((zoom * ((float)x / width - 0.5f) + 0.5f) * (width - 1));
					int sampleY = (int)std::lround((zoom * ((float)y / height - 0.5f) + 0.5f) * (height - 1));
					result = mixPixel(first[(size_t)std::max(0, std::min(height - 1, sampleY)) * width + std::max(0, std::min(width - 1, sampleX))], b, SmoothStep(0.0f, 0.5f, left));
					break;
				}

				default:
					break;
			}

			target[index] = result | 0xFF000000u;
		}
	}
	});
}
