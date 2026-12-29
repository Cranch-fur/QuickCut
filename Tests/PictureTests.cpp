#include "Tests.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "ClipRenderer.h"
#include "EditorLibrary.h"
#include "GraphicsCard.h"
#include "Language.h"
#include "LookPainter.h"
#include "PreviewCache.h"
#include "ReadyLooks.h"
#include "PictureScaling.h"
#include "TrendTexts.h"
#include "Upscaler.h"






namespace QuickCut::Tests
{
	static constexpr int width = 640;
	static constexpr int height = 360;

	/* Two gradients, squares and a green corner. */
	static std::vector<BYTE> MakePicture()
	{
		std::vector<BYTE> pixels((size_t)width * height * 4);
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				BYTE* pixel = &pixels[((size_t)y * width + x) * 4];
				bool isGreen = x > 440 && y > 220;
				pixel[0] = isGreen ? 20 : (BYTE)(x * 255 / width);
				pixel[1] = isGreen ? 200 : (BYTE)(y * 255 / height);
				pixel[2] = isGreen ? 30 : (x / 31 + y / 27) % 2 == 0 ? 200 : 40;
				pixel[3] = 255;
			}
		}
		return pixels;
	}

	static std::vector<BYTE> Render(const ClipSettings& settings, const std::vector<BYTE>& source, GraphicsCard* card = nullptr)
	{
		ClipRenderer renderer;
		renderer.card = card;
		std::vector<BYTE> canvas(source.size(), 90);
		renderer.Render(settings, 0.5, 0.5, 4.0, width, height, source, width, height, canvas);
		return canvas;
	}

	static ClipSettings MakeSettings(ClipProperty property, float value)
	{
		ClipSettings settings;
		settings.isAdjusted = true;
		settings.Set(property, 0.0, value);
		return settings;
	}

	static const BYTE* GetPixel(const std::vector<BYTE>& pixels, int x, int y)
	{
		return &pixels[((size_t)y * width + x) * 4];
	}

	static void TestRenderer(const std::vector<BYTE>& source)
	{
		Check(Render(ClipSettings(), source) == source, "a clip without settings isn't changed");

		std::vector<BYTE> gray = Render(MakeSettings(ClipProperty::Saturation, -100.0f), source);
		const BYTE* pixel = GetPixel(gray, 300, 100);
		Check(std::abs(pixel[0] - pixel[1]) < 3 && std::abs(pixel[1] - pixel[2]) < 3, "no saturation is gray");

		ClipSettings settings;
		settings.Set(ClipProperty::Rotation, 0.0, 180.0f);
		std::vector<BYTE> turned = Render(settings, source);
		Check(std::abs(GetPixel(turned, 100, 60)[0] - GetPixel(source, 539, 299)[0]) < 3, "turned around");

		settings = ClipSettings();
		settings.mask.shape = MaskShape::Circle;
		std::vector<BYTE> masked = Render(settings, source);
		Check(GetPixel(masked, 5, 5)[0] == 90 && std::abs(GetPixel(masked, 320, 180)[0] - GetPixel(source, 320, 180)[0]) < 2, "a round mask");

		/* A line through the middle with a gap in it. */
		settings.mask.shape = MaskShape::Brush;
		Check(Render(settings, source) == source, "as long as nothing is painted, everything stays");
		std::shared_ptr<std::vector<BrushStroke>> strokes = std::make_shared<std::vector<BrushStroke>>();
		strokes->push_back({ false, 0.2f, { { 0.1f, 0.5f }, { 0.9f, 0.5f } } });
		strokes->push_back({ true, 0.1f, { { 0.5f, 0.5f } } });
		settings.mask.strokes = strokes;
		masked = Render(settings, source);
		Check(GetPixel(masked, 320, 40)[0] == 90 && GetPixel(masked, 320, 180)[0] == 90 && std::abs(GetPixel(masked, 200, 180)[0] - GetPixel(source, 200, 180)[0]) < 2, "a painted mask with something erased");

		settings = ClipSettings();
		settings.isKeyed = true;
		settings.keyColor = Color::FromArgb(255, 30, 200, 20);
		std::vector<BYTE> keyed = Render(settings, source);
		Check(std::abs(GetPixel(keyed, 600, 340)[1] - 90) < 4 && std::abs(GetPixel(keyed, 100, 60)[0] - GetPixel(source, 100, 60)[0]) < 4, "the green is transparent");

		/* Where a clip paints nothing, the player marks the canvas as empty for its checkerboard. */
		ClipRenderer coverRenderer;
		std::vector<BYTE> covered((size_t)width * height, 0);
		coverRenderer.Render(settings, 0.5, 0.5, 4.0, width, height, source, width, height, keyed, false, nullptr, &covered);
		Check(covered[(size_t)340 * width + 600] == 0 && covered[(size_t)60 * width + 100] == 255, "the keyed out green is an empty area");

		settings = ClipSettings();
		settings.Set(ClipProperty::ScaleX, 0.0, 50.0f);
		settings.Set(ClipProperty::ScaleY, 0.0, 50.0f);
		std::vector<BYTE> smaller(source.size(), 0);
		std::fill(covered.begin(), covered.end(), (BYTE)0);
		coverRenderer.Render(settings, 0.5, 0.5, 4.0, width, height, source, width, height, smaller, false, nullptr, &covered);
		Check(covered[(size_t)180 * width + 320] == 255 && covered[0] == 0, "a smaller clip leaves the corners empty");

		settings = ClipSettings();
		std::vector<BYTE> whole(source.size(), 0);
		std::fill(covered.begin(), covered.end(), (BYTE)0);
		coverRenderer.Render(settings, 0.5, 0.5, 4.0, width, height, source, width, height, whole, false, nullptr, &covered);
		Check(std::all_of(covered.begin(), covered.end(), [](BYTE value) { return value == 255; }), "a full clip leaves nothing empty");
	}

	/* The player may only use the card when it shows the same as the exported video. */
	static void TestCard(const std::vector<BYTE>& source)
	{
		GraphicsCard card;
		if (card.Open() == false)
		{
			std::printf("    There's no graphics card for this test.\n");
			return;
		}

		std::vector<std::pair<std::string, ClipSettings>> cases =
		{
			{ "contrast", MakeSettings(ClipProperty::Contrast, 40.0f) },
			{ "less sharpness", MakeSettings(ClipProperty::Sharpness, -60.0f) },
			{ "sharpness", MakeSettings(ClipProperty::Sharpness, 60.0f) },
			{ "clarity", MakeSettings(ClipProperty::Clarity, 60.0f) },
			{ "vignette", MakeSettings(ClipProperty::Vignette, 60.0f) },
			{ "grain", MakeSettings(ClipProperty::Grain, 60.0f) },
		};
		ClipSettings moved;
		moved.Set(ClipProperty::ScaleX, 0.0, 70.0f);
		moved.Set(ClipProperty::ScaleY, 0.0, 70.0f);
		moved.Set(ClipProperty::Rotation, 0.0, 17.0f);
		moved.isMirrored = true;
		cases.push_back({ "place", moved });
		ClipSettings keyed;
		keyed.isKeyed = true;
		keyed.mask.shape = MaskShape::Heart;
		cases.push_back({ "color key and mask", keyed });
		for (int mode = 0; mode < (int)BlendMode::Count; mode++)
		{
			ClipSettings blended;
			blended.blendMode = (BlendMode)mode;
			blended.Set(ClipProperty::Opacity, 0.0, 80.0f);
			cases.push_back({ "blend mode " + std::to_string(mode), blended });
		}
		for (const std::pair<std::string, ClipSettings>& entry : cases)
		{
			double difference = GetDifference(Render(entry.second, source), Render(entry.second, source, &card));
			Check(difference < 1.0, "the same on the graphics card: " + entry.first, difference);
		}
	}

	/* Adjustment layers draw the looks themselves, clips leave them to FFmpeg. Both have to look alike. */
	static void TestMotionBlur()
	{
		/* A white square on black that moves to the right, half as wide as the video every second. */
		const int side = 200;
		std::vector<BYTE> white((size_t)side * side * 4, 255);
		ClipSettings settings;
		settings.Set(ClipProperty::ScaleX, 0.0, 30.0f);
		settings.Set(ClipProperty::ScaleY, 0.0, 30.0f);
		settings.ToggleKeyframe(ClipProperty::PositionX, 0.0);
		settings.Set(ClipProperty::PositionX, 0.0, -50.0f);
		settings.ToggleKeyframe(ClipProperty::PositionX, 1.0);
		settings.Set(ClipProperty::PositionX, 1.0, 50.0f);
		int widths[2] = {};
		double sums[2] = {};
		for (int i = 0; i < 2; i++)
		{
			settings.isMotionBlurred = i == 1;
			settings.motionBlur = 100.0f;
			std::vector<BYTE> canvas((size_t)640 * 360 * 4, 0);
			ClipRenderer renderer;
			renderer.Render(settings, 0.5, 0.5, 1.0, side, side, white, 640, 360, canvas);
			const BYTE* row = &canvas[(size_t)180 * 640 * 4];
			for (int x = 0; x < 640; x++)
			{
				widths[i] += row[x * 4] > 4 && row[x * 4] < 251 ? 1 : 0;
				sums[i] += row[x * 4];
			}
		}
		Check(widths[0] <= 4 && widths[1] > 12, "a moving edge gets soft", widths[1]);
		Check(sums[0] > 0.0 && std::fabs(sums[1] / sums[0] - 1.0) < 0.02, "it keeps its brightness", sums[1] / sums[0]);

		settings.keyframes.Clear();
		std::vector<BYTE> results[2];
		for (int i = 0; i < 2; i++)
		{
			settings.isMotionBlurred = i == 1;
			results[i].assign((size_t)640 * 360 * 4, 0);
			ClipRenderer renderer;
			renderer.Render(settings, 0.5, 0.5, 1.0, side, side, white, 640, 360, results[i]);
		}
		Check(results[0] == results[1], "nothing changes while it stands still");

		settings.isMotionBlurred = true;
		settings.speed = 4.0f;
		Check(BuildClipTimeFilter(settings, 4.0, 0.0).find(L"tmix") != std::wstring::npos, "a fast clip mixes its pictures");
		settings.speed = 0.5f;
		Check(BuildClipTimeFilter(settings, 4.0, 0.0).find(L"tmix") == std::wstring::npos, "a slow clip doesn't");
	}

	/* A gradient with more steps than 8 bits have, on its way through the upscaler. */
	static void TestDeepColors()
	{
		std::vector<unsigned short> pixels((size_t)320 * 180 * 4, 65535);
		for (int i = 0; i < 320 * 180; i++)
		{
			for (int channel = 0; channel < 3; channel++)
				pixels[(size_t)i * 4 + channel] = (unsigned short)(20000 + i % 320 * 16);
		}
		ClipSettings settings;
		settings.upscaler = UpscaleMethod::Fsr1;
		settings.upscaleSharpness = 60.0f;
		FrameEnhancer(settings, 320, 180, 640, 360, 30.0).Enhance(pixels);
		std::set<unsigned short> steps;
		double worst = 0.0;
		for (int x = 8; x < 632; x++)
		{
			unsigned short value = pixels[((size_t)100 * 640 + x) * 4 + 1];
			steps.insert(value);
			worst = std::max(worst, std::fabs(value - (20000.0 + ((x + 0.5) / 2.0 - 0.5) * 16.0)));
		}
		Check(pixels.size() == (size_t)640 * 360 * 4 && steps.size() > 500, "HDR keeps its fine steps", (double)steps.size());
		Check(worst < 40.0, "and its colors", worst);
	}

	static void TestLooks()
	{
		const MediaInfo& info = GetVideo()->info;
		MediaDecodedFrame plain;
		DecodeMediaFrame(info.path, info, 1.0, width, height, plain);
		for (LookEffect effect : { LookEffect::Negative, LookEffect::Blur, LookEffect::Mirror })
		{
			ClipLook look;
			look.effects = { effect };
			MediaDecodedFrame decoded;
			DecodeMediaFrame(info.path, info, 1.0, width, height, decoded, nullptr, true, &look);
			std::vector<BYTE> painted = plain.pixels;
			ApplyLookToFrame(look, 0.0, width, height, painted);
			double difference = GetDifference(decoded.pixels, painted);
			Check(difference < 11.0 && GetDifference(plain.pixels, decoded.pixels) > 1.0, "effect " + std::to_string((int)effect), difference);
		}

		/* The ones that move have to be at the same point in the filter and on a layer, also in the middle of a clip. */
		for (int i = (int)LookEffect::Mogg; i < (int)LookEffect::Count; i++)
		{
			for (double seconds : { 0.0, 0.8 })
			{
				ClipLook look;
				look.effects = { (LookEffect)i };
				MediaDecodedFrame decoded;
				ClipLook shown = look.At(seconds);
				bool isDecoded = DecodeMediaFrame(info.path, info, 1.0, width, height, decoded, nullptr, true, &shown);
				std::vector<BYTE> painted = plain.pixels;
				ApplyLookToFrame(look, seconds, width, height, painted);
				double difference = isDecoded ? GetDifference(decoded.pixels, painted) : 255.0;
				Check(difference < (i == (int)LookEffect::DeepFried ? 22.0 : 14.0), "trending effect " + std::to_string(i) + " at " + std::to_string(seconds), difference);
			}
		}

		/* The effects are real picture effects now: every one changes the frame, and many of them move. */
		int movingEffects = 0;
		std::set<std::wstring> effectNames;
		for (int i = 0; i < (int)LookEffect::Count; i++)
		{
			effectNames.insert(GetLookEffectName((LookEffect)i));
			if (IsMovingEffect((LookEffect)i))
				movingEffects++;
			ClipLook look;
			look.effects = { (LookEffect)i };
			double strongestChange = 0.0;
			for (double seconds : { 0.02, 0.12, 0.3, 0.55, 0.8 })
			{
				std::vector<BYTE> painted = plain.pixels;
				ApplyLookToFrame(look, seconds, width, height, painted);
				strongestChange = std::max(strongestChange, GetDifference(plain.pixels, painted));
			}
			Check(strongestChange > 0.5, "effect changes the picture " + std::to_string(i), strongestChange);
		}
		Check((int)LookEffect::Count == 88, "eighty-eight real effects without color grade padding", (double)LookEffect::Count);
		Check((int)effectNames.size() == (int)LookEffect::Count, "every effect has its own name", (double)effectNames.size());
		Check(movingEffects >= 25, "many effects animate the footage", (double)movingEffects);

		std::vector<BYTE> from((size_t)160 * 90 * 4, 200);
		std::vector<BYTE> to((size_t)160 * 90 * 4, 30);
		std::vector<BYTE> mixed;
		for (size_t i = 3; i < from.size(); i += 4)
			from[i] = to[i] = 255;
		for (int i = 1; i < (int)LookTransition::Count; i++)
		{
			MixTransition((LookTransition)i, 0.0f, 160, 90, from, to, mixed);
			bool isStartGood = GetDifference(mixed, from) < 3.0;
			MixTransition((LookTransition)i, 1.0f, 160, 90, from, to, mixed);
			Check(isStartGood && GetDifference(mixed, to) < 3.0, "both ends of transition " + std::to_string(i), GetDifference(mixed, to));
		}

		/* Every new genre transition is seen in the middle, not just the first or the second picture. */
		for (int i = (int)LookTransition::Heartbeat; i < (int)LookTransition::Count; i++)
		{
			MixTransition((LookTransition)i, 0.5f, 160, 90, from, to, mixed);
			double fromMiddle = GetDifference(mixed, from);
			double toMiddle = GetDifference(mixed, to);
			Check(fromMiddle > 2.0 && toMiddle > 2.0, "middle of genre transition " + std::to_string(i), std::min(fromMiddle, toMiddle));
		}

		/* TNT is only smoke: at the cut it has to hide both pictures. Paint Pop has to keep its paint until the end. */
		MixTransition(LookTransition::TntBlast, 0.5f, 160, 90, from, to, mixed);
		double smokeFrom = GetDifference(mixed, from);
		double smokeTo = GetDifference(mixed, to);
		Check(smokeFrom > 20.0 && smokeTo > 20.0, "TNT smoke covers the cut", std::min(smokeFrom, smokeTo));
		MixTransition(LookTransition::PaintPop, 0.9f, 160, 90, from, to, mixed);
		Check(GetDifference(mixed, to) > 2.0, "paint is still in the frame at 90%", GetDifference(mixed, to));

		/* The same on a tall screen, where many of them work with the other side of the frame. */
		std::vector<BYTE> tallFrom((size_t)90 * 160 * 4, 200);
		std::vector<BYTE> tallTo((size_t)90 * 160 * 4, 30);
		std::vector<BYTE> tallMixed;
		for (size_t i = 3; i < tallFrom.size(); i += 4)
			tallFrom[i] = tallTo[i] = 255;
		for (int i = (int)LookTransition::Heartbeat; i < (int)LookTransition::Count; i++)
		{
			MixTransition((LookTransition)i, 0.0f, 90, 160, tallFrom, tallTo, tallMixed);
			bool isStartGood = GetDifference(tallMixed, tallFrom) < 3.0;
			MixTransition((LookTransition)i, 1.0f, 90, 160, tallFrom, tallTo, tallMixed);
			bool isEndGood = GetDifference(tallMixed, tallTo) < 3.0;
			MixTransition((LookTransition)i, 0.5f, 90, 160, tallFrom, tallTo, tallMixed);
			double fromMiddle = GetDifference(tallMixed, tallFrom);
			double toMiddle = GetDifference(tallMixed, tallTo);
			Check(isStartGood && isEndGood && fromMiddle > 2.0 && toMiddle > 2.0, "tall screen transition " + std::to_string(i), std::min(fromMiddle, toMiddle));
		}

		int genreCounts[3] = {};
		int popularCount = 0;
		int extrasCount = 0;
		int bonusTransitionCount = 0;
		int modernTransitionCount = 0;
		std::set<std::wstring> transitionNames;
		for (int i = 1; i < (int)LookTransition::Count; i++)
		{
			transitionNames.insert(GetLookTransitionName((LookTransition)i));
			int category = GetLookTransitionCategory((LookTransition)i);
			if (category >= 5 && category <= 7)
				genreCounts[category - 5]++;
			if (category == 8)
				popularCount++;
			if (category == 9)
				extrasCount++;
			if (category == 10)
				bonusTransitionCount++;
			if (category == 11)
				modernTransitionCount++;
		}
		Check(genreCounts[0] == 12 && genreCounts[1] == 10 && genreCounts[2] == 10, "transitions in each genre group", genreCounts[0] * 100 + genreCounts[1] * 10 + genreCounts[2]);
		Check(popularCount == 50, "fifty popular transitions", popularCount);
		Check(extrasCount == 100, "one hundred extra transitions", extrasCount);
		Check(bonusTransitionCount == 150, "one hundred fifty bonus transitions", bonusTransitionCount);
		Check(modernTransitionCount == 20, "twenty modern transitions", modernTransitionCount);
		Check((int)LookTransition::Count - 1 == 415, "four hundred fifteen distinct transitions without repeated color copies", (double)LookTransition::Count - 1);
		Check((int)transitionNames.size() == (int)LookTransition::Count - 1, "every transition has its own name", (double)transitionNames.size());

		/* The popular effects are a curated set, not hundreds of color grades. */
		int popularEffects = 0;
		int modernEffects = 0;
		for (int i = 0; i < (int)LookEffect::Count; i++)
		{
			if (GetLookEffectCategory((LookEffect)i) == 5)
				popularEffects++;
			if (GetLookEffectCategory((LookEffect)i) == 6)
				modernEffects++;
		}
		Check(popularEffects == 36, "thirty-six curated popular effects", popularEffects);
		Check(modernEffects == 10, "ten modern effects", modernEffects);

		/* The new filters have their own group, every one changes the picture and FFmpeg draws it like the pixel routine. */
		int popularFilters = 0;
		int bonusFilters = 0;
		int ultraFilters = 0;
		std::set<std::wstring> filterNames;
		std::set<std::vector<float>> filterMatrices;
		for (int i = 1; i < GetLookFilterCount(); i++)
		{
			filterNames.insert(GetLookFilterName(i));
			if (GetLookFilterCategory(i) == 5)
				popularFilters++;
			if (GetLookFilterCategory(i) == 6)
				bonusFilters++;
			if (GetLookFilterCategory(i) == 7)
				ultraFilters++;
		}
		Check(popularFilters == 50, "fifty popular filters", popularFilters);
		Check(bonusFilters == 100, "one hundred bonus filters", bonusFilters);
		Check(ultraFilters == 810, "eight hundred ten ultra filters", ultraFilters);
		Check(GetLookFilterCount() > 1000, "more than one thousand filters", (double)GetLookFilterCount());
		Check((int)filterNames.size() == GetLookFilterCount() - 1, "every filter has its own name", (double)filterNames.size());
		MediaDecodedFrame smallPlain;
		DecodeMediaFrame(info.path, info, 1.0, 320, 180, smallPlain);
		for (int i = 1; i < GetLookFilterCount(); i++)
		{
			ColorMatrix matrix = GetLookFilterMatrix(i);
			std::vector<float> values;
			bool areValuesGood = true;
			for (int row = 0; row < 3; row++)
			{
				for (int column = 0; column < 4; column++)
				{
					values.push_back(matrix.values[row][column]);
					areValuesGood = areValuesGood && std::isfinite(matrix.values[row][column]) && std::fabs(matrix.values[row][column]) <= 2.0f;
				}
			}
			filterMatrices.insert(values);
			if (GetLookFilterCategory(i) != 5)
				continue;
			Check(areValuesGood, "filter values are in range " + std::to_string(i), values[0]);
			ClipLook look;
			look.filterIndex = i;
			std::vector<BYTE> painted = plain.pixels;
			ApplyLookToFrame(look, 0.0, width, height, painted);
			double difference = GetDifference(plain.pixels, painted);
			Check(difference > 1.0, "popular filter is seen " + std::to_string(i), difference);

			MediaDecodedFrame decoded;
			bool isDecoded = DecodeMediaFrame(info.path, info, 1.0, 320, 180, decoded, nullptr, true, &look);
			std::vector<BYTE> smallPainted = smallPlain.pixels;
			ApplyLookToFrame(look, 0.0, 320, 180, smallPainted);
			double parity = isDecoded ? GetDifference(decoded.pixels, smallPainted) : 255.0;
			Check(parity < 10.0, "popular filter matches FFmpeg " + std::to_string(i), parity);
		}
		Check((int)filterMatrices.size() == GetLookFilterCount() - 1, "every filter has its own colors", (double)filterMatrices.size());

		/* The popular transitions have to start and end smoothly, without a visible jump in their first and last frames. */
		for (int i = (int)LookTransition::CrossZoom; i < (int)LookTransition::Count; i++)
		{
			MixTransition((LookTransition)i, 0.002f, 160, 90, from, to, mixed);
			double startGap = GetDifference(mixed, from);
			MixTransition((LookTransition)i, 0.998f, 160, 90, from, to, mixed);
			double endGap = GetDifference(mixed, to);
			Check(startGap < 6.0 && endGap < 6.0, "smooth ends of popular transition " + std::to_string(i), std::max(startGap, endGap));
		}
	}
}




namespace QuickCut::Tests
{
	static void TestPresets()
	{
		auto hasTrending = [](const std::vector<const wchar_t*>& names)
		{
			for (const wchar_t* name : names)
				if (std::wstring(name) == L"Trending")
					return true;
			return false;
		};
		Check(!hasTrending(GetLookTransitionCategories()) && !hasTrending(GetLookEffectCategories()) && !hasTrending(GetLookFilterCategories()) && !hasTrending(GetClipAnimationCategories()), "there is no Trending category");

		std::vector<std::wstring> favorites = { L"effect3", L"effect6000", L"text5000", L"effectx", L"effect-2", L"effect", L"effect12x", L"filter7", L"effect9999999", L"effect0005", L"transition0" };
		Check(GetFavoriteIds(favorites, L"effect") == std::set<int>({ 3, 5, 6000 }), "favorites are read by the kind and the tile number");
		Check(GetFavoriteIds(favorites, L"filter") == std::set<int>({ 7 }) && GetFavoriteIds(favorites, L"text") == std::set<int>({ 5000 }) && GetFavoriteIds(favorites, L"transition") == std::set<int>({ 0 }), "favorites of every tab are kept apart");
		Check(GetFavoriteIds({ L"anim5", L"anim500", L"animation9" }, L"anim") == std::set<int>({ 5, 500 }), "favorites of the animations are read by the tile number");
		Check(GetFavoriteIds(favorites, L"").empty() && GetFavoriteIds({}, L"effect").empty(), "no kind or no favorites means none");

		std::set<std::wstring> templateNames;
		int appliedTemplates = 0;
		for (int i = 0; i < (int)GetTrendTexts().size(); i++)
		{
			templateNames.insert(GetTrendTexts()[(size_t)i].name);
			TimelineItem item;
			ApplyTrendText(item, i);
			if (item.text.empty() == false)
				appliedTemplates++;
		}
		Check((int)GetTrendTexts().size() + (int)GetTextStyles().size() > 1000, "more than one thousand ready text templates", (double)(GetTrendTexts().size() + GetTextStyles().size()));
		Check((int)templateNames.size() == (int)GetTrendTexts().size(), "every ready text template has its own name", (double)templateNames.size());
		Check(appliedTemplates == (int)GetTrendTexts().size(), "every ready text template can be applied", appliedTemplates);
		Check(GetTrendTextCategories().size() == 20, "twenty real groups of ready texts", (double)GetTrendTextCategories().size());
		std::map<int, int> templatesPerGroup;
		bool hasDifferentRussianTexts = true;
		for (int i = 17; i < (int)GetTrendTexts().size(); i++)
		{
			templatesPerGroup[GetTrendTextCategory(i)]++;
			const TrendTextInfo& info = GetTrendTexts()[(size_t)i];
			hasDifferentRussianTexts = hasDifferentRussianTexts && info.nameRu != nullptr && std::wstring(info.nameRu) != info.name;
		}
		bool everyGroupHasFifty = templatesPerGroup.size() == 20;
		for (const auto& group : templatesPerGroup)
			everyGroupHasFifty = everyGroupHasFifty && group.second == 50;
		Check(everyGroupHasFifty, "fifty different phrases in every text group", (double)templatesPerGroup.size());
		Check(hasDifferentRussianTexts, "generated ready texts have real Russian wording");
		Check(GetTextStyles().size() == 12, "twelve basic text styles", (double)GetTextStyles().size());

		bool areGroupsGood = true;
		for (int i = 1; i < (int)LookTransition::Count; i++)
			areGroupsGood = areGroupsGood && GetLookTransitionCategory((LookTransition)i) > 0 && GetLookTransitionCategory((LookTransition)i) < (int)GetLookTransitionCategories().size();
		for (int i = 0; i < (int)LookEffect::Count; i++)
			areGroupsGood = areGroupsGood && GetLookEffectCategory((LookEffect)i) > 0 && GetLookEffectCategory((LookEffect)i) < (int)GetLookEffectCategories().size();
		for (int i = 1; i < GetLookFilterCount(); i++)
			areGroupsGood = areGroupsGood && GetLookFilterCategory(i) > 0 && GetLookFilterCategory(i) < (int)GetLookFilterCategories().size();
		Check(areGroupsGood, "every preset is in a group");

		/* At its end an animation leaves the clip where it was. */
		for (int i = 1; i < (int)GetClipAnimations(ClipAnimationKind::In).size(); i++)
		{
			AnimationState state = GetAnimationPart(ClipAnimationKind::In, i, 1.0f);
			double left = std::fabs(state.x) + std::fabs(state.y) + std::fabs(state.scaleX - 1.0f) + std::fabs(state.scaleY - 1.0f) + std::fabs(state.rotation) + std::fabs(1.0f - state.opacity) + state.flash + state.blur;
			Check(left < 0.01, "the end of animation " + std::to_string(i), left);
		}

		/* Animations for the start and the end: more than 1000 of each, and a combo plays one of them in and out. */
		const std::vector<ClipAnimationInfo>& inAnimations = GetClipAnimations(ClipAnimationKind::In);
		const std::vector<ClipAnimationInfo>& outAnimations = GetClipAnimations(ClipAnimationKind::Out);
		const std::vector<ClipAnimationInfo>& comboAnimations = GetClipAnimations(ClipAnimationKind::Combo);
		Check((int)inAnimations.size() > 1000 && (int)outAnimations.size() > 1000 && (int)comboAnimations.size() > 1000, "more than one thousand animations for In, Out and Combo", (double)inAnimations.size());
		std::set<std::wstring> animationNames;
		bool areAnimationsGood = inAnimations.size() == outAnimations.size() && inAnimations.size() == comboAnimations.size();
		for (int i = 0; i < (int)inAnimations.size(); i++)
		{
			animationNames.insert(inAnimations[(size_t)i].name);
			areAnimationsGood = areAnimationsGood && std::wstring(outAnimations[(size_t)i].name) == inAnimations[(size_t)i].name && std::wstring(comboAnimations[(size_t)i].name) == inAnimations[(size_t)i].name;
			areAnimationsGood = areAnimationsGood && (i == 0 || (inAnimations[(size_t)i].category > 0 && inAnimations[(size_t)i].category < (int)GetClipAnimationCategories().size()));
		}
		Check(areAnimationsGood, "In, Out and Combo have the same animations in the same groups");
		Check((int)animationNames.size() == (int)inAnimations.size(), "every animation has its own name", (double)animationNames.size());
		std::set<std::vector<float>> animationMotions;
		for (int i = 33; i < (int)inAnimations.size(); i++)
		{
			std::vector<float> signature;
			for (float part : { 0.2f, 0.45f, 0.7f })
			{
				AnimationState state = GetAnimationPart(ClipAnimationKind::In, i, part);
				signature.insert(signature.end(), { state.x, state.y, state.scaleX, state.scaleY, state.rotation, state.opacity, state.blur, state.flash, state.colorShift, state.tear, state.wipe, (float)state.wipeShape });
			}
			animationMotions.insert(signature);
		}
		Check((int)animationMotions.size() == (int)inAnimations.size() - 33, "every generated animation moves differently", (double)animationMotions.size());

		bool hasOldLoop = false;
		for (const ClipAnimationInfo& info : comboAnimations)
		{
			std::wstring name = info.name;
			if (name == L"Float" || name == L"Slow zoom in" || name == L"Heartbeat" || name == L"Beat zoom" || name == L"Tilt on the beat")
				hasOldLoop = true;
		}
		Check(!hasOldLoop, "the old Loop animations are gone");

		std::vector<int> favoriteOrder = GetClipAnimationOrder(ClipAnimationKind::In, 0, { 500, 10, 1032 });
		Check(favoriteOrder.size() == inAnimations.size() && favoriteOrder[0] == 0 && favoriteOrder[1] == 10 && favoriteOrder[2] == 500 && favoriteOrder[3] == 1032, "favorites come first in the animation list");
		std::vector<int> groupOrder = GetClipAnimationOrder(ClipAnimationKind::Combo, 1, { 300, 50 });
		Check(groupOrder.size() > 3 && groupOrder[0] == 0 && groupOrder[1] == 50 && groupOrder[2] == 300, "favorites come first inside an animation group");

		std::wstring previousLanguage = Language::GetCode();
		bool wasAutomatic = Language::IsAutomatic();
		Language::Set(L"en", false);
		std::vector<int> fadeOrder = GetClipAnimationOrder(ClipAnimationKind::In, 0, {}, L"fade");
		Check(fadeOrder.size() == 2 && fadeOrder[0] == 0 && fadeOrder[1] == 1, "the search finds an animation by its name");
		std::vector<int> slideRightOrder = GetClipAnimationOrder(ClipAnimationKind::In, 0, { 41 }, L"slide right");
		bool areSlideRight = slideRightOrder.size() == 21 && slideRightOrder[0] == 0 && slideRightOrder[1] == 41 && slideRightOrder[2] == 4 &&
			std::find(slideRightOrder.begin(), slideRightOrder.end(), 33) != slideRightOrder.end() && std::find(slideRightOrder.begin(), slideRightOrder.end(), 34) == slideRightOrder.end();
		for (int index : slideRightOrder)
			areSlideRight = areSlideRight && (index == 0 || index == 4 || (index >= 33 && index < 83));
		Check(areSlideRight, "every word of the search has to match and favorites stay first");
		Language::Set(L"ru", false);
		std::vector<int> russianOrder = GetClipAnimationOrder(ClipAnimationKind::Combo, 0, {}, L"\u0441\u043a\u043e\u043b\u044c\u0436\u0435\u043d\u0438\u0435 \u0432\u043f\u0440\u0430\u0432\u043e");
		bool hasRussianSlide = russianOrder.size() == 20 && std::find(russianOrder.begin(), russianOrder.end(), 33) != russianOrder.end();
		for (int index : russianOrder)
			hasRussianSlide = hasRussianSlide && (index == 0 || (index >= 33 && index < 83));
		Check(hasRussianSlide, "the search finds Russian names");
		std::vector<int> englishInRussian = GetClipAnimationOrder(ClipAnimationKind::Out, 0, {}, L"slide right");
		Check(englishInRussian.size() == 21 && std::find(englishInRussian.begin(), englishInRussian.end(), 4) != englishInRussian.end() && std::find(englishInRussian.begin(), englishInRussian.end(), 33) != englishInRussian.end(), "English names are found in another language");
		std::vector<int> nothing = GetClipAnimationOrder(ClipAnimationKind::In, 0, {}, L"nothing like this");
		Check(nothing.size() == 1 && nothing[0] == 0, "only None stays when nothing matches");
		Language::Set(wasAutomatic ? Language::automaticCode : previousLanguage, false);

		Check(IsLibraryNameFound(L"Liquid glass", L"", L"glass") && IsLibraryNameFound(L"Liquid glass", L"", L"LIQUID GLASS") && IsLibraryNameFound(L"Liquid glass", L"", L"liquid  glass"), "the library search matches every word in any case");
		Check(IsLibraryNameFound(L"\u0416\u0438\u0434\u043a\u043e\u0435 \u0441\u0442\u0435\u043a\u043b\u043e", L"Liquid glass", L"liquid") && IsLibraryNameFound(L"\u0416\u0438\u0434\u043a\u043e\u0435 \u0441\u0442\u0435\u043a\u043b\u043e", L"Liquid glass", L"\u0421\u0422\u0415\u041a\u041b\u041e"), "the library search finds English and Russian names");
		Check(IsLibraryNameFound(L"Liquid glass", L"", L"liquid gold") == false && IsLibraryNameFound(L"Liquid glass", L"", L"   ") && IsLibraryNameFound(L"Liquid glass", L"", L""), "the library search needs every word and accepts an empty search");

		int comboIndex = 50;
		ClipSettings combo;
		combo.animations[0] = comboIndex;
		combo.animations[1] = comboIndex;
		combo.animationSeconds[0] = 0.5f;
		combo.animationSeconds[1] = 0.5f;
		AnimationState comboStart = GetAnimationState(combo, 0.1, 4.0);
		AnimationState expectedIn = GetAnimationPart(ClipAnimationKind::In, comboIndex, 0.2f);
		AnimationState comboEnd = GetAnimationState(combo, 3.9, 4.0);
		AnimationState expectedOut = GetAnimationPart(ClipAnimationKind::Out, comboIndex, 0.2f);
		AnimationState comboMiddle = GetAnimationState(combo, 2.0, 4.0);
		auto isSame = [](const AnimationState& a, const AnimationState& b)
		{
			return std::fabs(a.scaleX - b.scaleX) < 0.001f && std::fabs(a.scaleY - b.scaleY) < 0.001f && std::fabs(a.x - b.x) < 0.001f && std::fabs(a.y - b.y) < 0.001f &&
				std::fabs(a.rotation - b.rotation) < 0.01f && std::fabs(a.opacity - b.opacity) < 0.001f && std::fabs(a.blur - b.blur) < 0.001f && std::fabs(a.flash - b.flash) < 0.001f &&
				std::fabs(a.colorShift - b.colorShift) < 0.001f && std::fabs(a.tear - b.tear) < 0.001f && std::fabs(a.wipe - b.wipe) < 0.001f;
		};
		Check(isSame(comboStart, expectedIn) && isSame(comboEnd, expectedOut), "a combo plays the animation in at the start and out at the end");
		Check(std::fabs(comboMiddle.scaleX - 1.0f) < 0.001f && std::fabs(comboMiddle.x) < 0.001f && std::fabs(comboMiddle.opacity - 1.0f) < 0.001f, "a combo leaves the middle of the clip still");
		ClipSettings oldLoop = combo;
		oldLoop.animations[0] = oldLoop.animations[1] = 0;
		oldLoop.animations[2] = 5;
		AnimationState loopState = GetAnimationState(oldLoop, 0.1, 4.0);
		Check(std::fabs(loopState.scaleX - 1.0f) < 0.001f && std::fabs(loopState.x) < 0.001f && std::fabs(loopState.rotation) < 0.001f, "the old loop slot does nothing");

		for (int i = 0; i < (int)GetReadyLooks().size(); i++)
		{
			ClipLook look;
			ClipSettings settings;
			settings.animations[1] = 3;
			ApplyReadyLook(i, look, settings);
			bool isApplied = FindReadyLook(look) == i && look.ChangesPicture();
			bool hasAnimations = (std::wstring(GetReadyLooks()[(size_t)i].animationIn) == L"None") == (settings.animations[0] == 0);
			bool hasFilter = (std::wstring(GetReadyLooks()[(size_t)i].filter) == L"No filter") == (look.filterIndex == 0);
			ApplyReadyLook((i + 1) % (int)GetReadyLooks().size(), look, settings);
			bool isReplaced = FindReadyLook(look) == (i + 1) % (int)GetReadyLooks().size();
			RemoveReadyLook(look, settings);
			Check(isApplied && hasAnimations && hasFilter && isReplaced && look.ChangesPicture() == false && settings.animations[0] == 0 && settings.animations[1] == 3 && settings.animations[2] == 0, "ready look " + std::to_string(i));
		}
	}
}




namespace QuickCut::Tests
{
	/* A soft pattern whose colors are known at every place, so it can be made in any size. It moves by whole and by parts of pixels. */
	static std::vector<BYTE> MakePattern(int patternWidth, int patternHeight, float moveX, float moveY)
	{
		std::vector<BYTE> pixels((size_t)patternWidth * patternHeight * 4, 255);
		for (int y = 0; y < patternHeight; y++)
		{
			for (int x = 0; x < patternWidth; x++)
			{
				float u = (x + 0.5f) / patternWidth * 320.0f + moveX;
				float v = (y + 0.5f) / patternHeight * 180.0f + moveY;
				float value = std::sin(u * 0.21f + std::sin(v * 0.05f) * 3.0f) * std::cos(v * 0.17f + std::sin(u * 0.031f) * 4.0f);
				BYTE* pixel = &pixels[((size_t)y * patternWidth + x) * 4];
				pixel[0] = (BYTE)(128.0f + 90.0f * value);
				pixel[1] = (BYTE)(128.0f - 70.0f * value);
				pixel[2] = (BYTE)(128.0f + 100.0f * value * value);
			}
		}
		return pixels;
	}

	static void TestUpscaling()
	{
		std::vector<BYTE> source = MakePattern(320, 180, 0.0f, 0.0f);
		std::vector<BYTE> large = MakePattern(640, 360, 0.0f, 0.0f);
		std::vector<BYTE> result;
		double limits[4] = { 9.0, 3.0, 2.0, 2.0 };
		for (int i = 0; i < 4; i++)
		{
			ScalePicture((ScalingKernel)i, source, 320, 180, result, 640, 360);
			Check(GetDifference(result, large) < limits[i], "scaling " + std::to_string(i), GetDifference(result, large));
			ScalePicture((ScalingKernel)i, large, 640, 360, result, 640, 360);
			Check(GetDifference(result, large) < 0.6, "scaling to the same size " + std::to_string(i), GetDifference(result, large));
		}
		ScalePictureFsr1(source, 320, 180, result, 640, 360);
		Check(GetDifference(result, large) < 3.0, "FSR 1", GetDifference(result, large));
		SharpenPicture(result, 640, 360, 1.0f);
		Check(GetDifference(result, large) < 8.0, "sharpening keeps the picture", GetDifference(result, large));

		/* CAS: a flat picture stays as it is, a soft edge gets steeper with every step, and one that's as strong as possible isn't touched. */
		std::vector<BYTE> flat(64 * 64 * 4, 119);
		std::vector<BYTE> sharpened = flat;
		SharpenPictureCas(sharpened, 64, 64, 1.0f);
		Check(sharpened == flat, "CAS keeps a flat picture");
		std::vector<BYTE> edge(64 * 64 * 4);
		std::vector<BYTE> hard(64 * 64 * 4);
		for (int i = 0; i < 64 * 64 * 4; i++)
		{
			int x = i / 4 % 64;
			edge[i] = (BYTE)(x < 31 ? 80 : x > 32 ? 160 : x == 31 ? 100 : 140);
			hard[i] = (BYTE)(x < 32 ? 0 : 255);
		}
		int last = 40;
		for (float sharpness : { 0.1f, 0.5f, 1.0f })
		{
			sharpened = edge;
			SharpenPictureCas(sharpened, 64, 64, sharpness);
			const BYTE* row = &sharpened[32 * 64 * 4];
			Check(row[32 * 4] - row[31 * 4] > last, "CAS sharpens an edge", row[32 * 4] - row[31 * 4]);
			last = row[32 * 4] - row[31 * 4];
		}
		const BYTE* around = &sharpened[32 * 64 * 4];
		Check(around[30 * 4] == 69 && around[31 * 4] == 93 && around[32 * 4] == 143 && around[33 * 4] == 171, "CAS gives the values of AMD's formula", around[31 * 4]);
		sharpened = hard;
		SharpenPictureCas(sharpened, 64, 64, 1.0f);
		Check(sharpened == hard, "CAS spares a hard edge");
		sharpened = large;
		SharpenPictureCas(sharpened, 640, 360, 1.0f);
		Check(GetDifference(sharpened, large) > 0.3 && GetDifference(sharpened, large) < 8.0, "CAS keeps the picture", GetDifference(sharpened, large));

		/* What's 2.5 pixels further right and 1.5 higher in this picture was further left and lower before. */
		MotionFinder finder;
		MotionField field;
		finder.Find(source, 320, 180, field);
		Check(field.isCut, "the first picture has no motion");
		finder.Find(MakePattern(320, 180, -2.5f, 1.5f), 320, 180, field);
		std::vector<float> across = field.x;
		std::vector<float> down = field.y;
		std::nth_element(across.begin(), across.begin() + across.size() / 2, across.end());
		std::nth_element(down.begin(), down.begin() + down.size() / 2, down.end());
		Check(field.isCut == false && IsClose(across[across.size() / 2], -2.5, 0.3) && IsClose(down[down.size() / 2], 1.5, 0.3), "motion", across[across.size() / 2]);
		std::vector<BYTE> noise(source.size());
		for (size_t i = 0; i < noise.size(); i++)
			noise[i] = (BYTE)((i * 2654435761u) >> 13);
		finder.Find(noise, 320, 180, field);
		Check(field.isCut, "a cut is found");

		/* The size a clip is decoded in. */
		ClipSettings settings;
		int width = 0;
		int height = 0;
		Check(FrameEnhancer::GetSourceSize(settings, 1280, 720, 3840, 2160, width, height) == false, "nothing without a method");
		settings.upscaleSharpness = 80.0f;
		Check(settings.IsEnhanced() && FrameEnhancer::GetSourceSize(settings, 1280, 720, 640, 360, width, height) && width == 640 && height == 360, "sharpening without a method", width);
		for (PictureSharpener sharpener : { PictureSharpener::Rcas, PictureSharpener::Cas })
		{
			settings.sharpener = sharpener;
			std::vector<BYTE> wanted = large;
			if (sharpener == PictureSharpener::Cas)
				SharpenPictureCas(wanted, 640, 360, 0.8f);
			else
				SharpenPicture(wanted, 640, 360, 0.8f);
			std::vector<BYTE> pixels = large;
			FrameEnhancer(settings, 640, 360, 640, 360, 30.0).Enhance(pixels);
			Check(pixels == wanted && pixels != large, "only sharpened", (double)(int)sharpener);
		}
		settings.sharpener = PictureSharpener::Rcas;
		settings.upscaleSharpness = 0.0f;
		settings.upscaler = UpscaleMethod::Fsr1;
		Check(FrameEnhancer::GetSourceSize(settings, 1280, 720, 3840, 2160, width, height) && width == 1280 && height == 720, "the size of the file", width);
		Check(FrameEnhancer::GetSourceSize(settings, 3840, 2160, 1920, 1080, width, height) == false, "a large clip stays as it is");
		settings.upscaleInput = UpscaleInput::Performance;
		Check(FrameEnhancer::GetSourceSize(settings, 3840, 2160, 1920, 1080, width, height) && width == 960 && height == 540, "half of the size", width);
		settings.areFramesGenerated = true;
		Check(FrameEnhancer::CanDouble(settings, 30.0, 1.0, 60.0) && FrameEnhancer::CanDouble(settings, 29.97, 1.0, 59.94) && FrameEnhancer::CanDouble(settings, 30.0, 1.0, 30.0) == false && FrameEnhancer::CanDouble(settings, 60.0, 1.0, 60.0) == false, "when frames can be generated");

		/* The player never makes a clip smaller than itself for an upscaler: that only blurs it. */
		{
			ClipSettings probe;
			probe.upscaler = UpscaleMethod::Fsr2;
			probe.upscaleInput = UpscaleInput::Quality;
			int sourceWidth = 0;
			int sourceHeight = 0;
			Check(FrameEnhancer::GetPreviewSourceSize(probe, 1920, 1080, 1024, 576, sourceWidth, sourceHeight) && sourceWidth == 1024 && sourceHeight == 576, "the preview keeps its size with FSR", sourceWidth);
			probe.upscaler = UpscaleMethod::Dlss;
			Check(FrameEnhancer::GetPreviewSourceSize(probe, 1920, 1080, 1024, 576, sourceWidth, sourceHeight) && sourceWidth == 1024 && sourceHeight == 576, "the preview keeps its size with DLSS", sourceWidth);
			probe.upscaleInput = UpscaleInput::Auto;
			Check(FrameEnhancer::GetPreviewSourceSize(probe, 1920, 1080, 1024, 576, sourceWidth, sourceHeight) == false, "nothing to do for a large file in the preview");
		}

		/* The paused picture of the player with FSR and DLSS stays close to the plain one. */
		{
			std::shared_ptr<MediaAsset> big = MakeMedia(L"big.mp4", L"-f lavfi -i testsrc2=s=1920x1080:r=25:d=1 -c:v libx264 -preset veryfast -pix_fmt yuv420p");
			const MediaInfo& bigInfo = big->info;
			MediaDecodedFrame plain;
			DecodeMediaFrame(bigInfo.path, bigInfo, 0.5, 1024, 576, plain);
			for (UpscaleMethod method : { UpscaleMethod::Fsr2, UpscaleMethod::Dlss })
			{
				for (UpscaleInput input : { UpscaleInput::Native, UpscaleInput::Quality, UpscaleInput::Performance })
				{
					ClipSettings probe;
					probe.upscaler = method;
					probe.upscaleInput = input;
					MediaDecodedFrame shown;
					bool ok = DecodeMediaFrame(bigInfo.path, bigInfo, 0.5, 1024, 576, shown, nullptr, true, nullptr, &probe);
					Check(ok && shown.width == 1024 && shown.height == 576 && GetDifference(plain.pixels, shown.pixels) < 10.0, "a sharp paused picture with an upscaler " + std::to_string((int)method) + " " + std::to_string((int)input), ok ? GetDifference(plain.pixels, shown.pixels) : 255.0);
				}
			}
		}

		/* Without a card everything still has to end in a picture of the right size. */
		for (int i = 1; i < (int)UpscaleMethod::Count; i++)
		{
			ClipSettings chosen;
			chosen.upscaler = (UpscaleMethod)i;
			std::vector<BYTE> pixels = source;
			FrameEnhancer enhancer(chosen, 320, 180, 640, 360, 30.0);
			enhancer.Enhance(pixels);
			Check(pixels.size() == large.size() && GetDifference(pixels, large) < 12.0, "enhancer " + std::to_string(i), GetDifference(pixels, large));
		}
		FrameDoubler doubler(320, 180, 30.0);
		std::vector<BYTE> between;
		bool isFirst = doubler.Double(source, between) == false;
		Check(isFirst && doubler.Double(MakePattern(320, 180, 1.0f, 0.0f), between) && between.size() == source.size() && GetDifference(between, source) < 20.0, "a picture between two others");

		/* In the player and in a paused picture. */
		const MediaInfo& info = GetVideo()->info;
		ClipSettings chosen;
		chosen.upscaler = UpscaleMethod::Lanczos;
		chosen.upscaleInput = UpscaleInput::Performance;
		MediaDecodedFrame plain;
		MediaDecodedFrame enlarged;
		bool isDecoded = DecodeMediaFrame(info.path, info, 1.0, info.width, info.height, plain) && DecodeMediaFrame(info.path, info, 1.0, info.width, info.height, enlarged, nullptr, true, nullptr, &chosen);
		Check(isDecoded && enlarged.width == plain.width && enlarged.height == plain.height && GetDifference(plain.pixels, enlarged.pixels) < 12.0, "an enlarged picture of a video", GetDifference(plain.pixels, enlarged.pixels));

		MediaFrameStream stream;
		int count = 0;
		chosen.areFramesGenerated = true;
		if (stream.Start(info.path, info, 0.0, info.width, info.height, 60, nullptr, &chosen, 0.0, 2.0))
		{
			for (int i = 0; i < 400 && count < 20; i++)
			{
				MediaDecodedFrame frame;
				if (stream.Take(count / 60.0, frame))
				{
					count++;
					if (frame.width != plain.width || frame.pixels.size() != plain.pixels.size())
						count = 1000;
				}
				else
					Sleep(10);
			}
		}
		stream.Stop();
		Check(count == 20, "a stream with enlarged and generated pictures", count);
	}

	/* What's kept for the player, and what's drawn for it in the background. */
	static void TestPreviewCache(const std::vector<BYTE>& source)
	{
		size_t full = PreviewCache::GetMemoryForPreset(0);
		size_t lots = PreviewCache::GetMemoryForPreset(1);
		size_t medium = PreviewCache::GetMemoryForPreset(2);
		size_t little = PreviewCache::GetMemoryForPreset(3);
		Check(full >= lots && lots >= medium && medium >= little && little > 0 && full > 0, "the cache presets from full to little");

		PreviewCache cache;
		cache.SetFormat(width, height, 10);
		cache.Store(12, L"a", source, width, height);
		cache.Store(13, L"a", source, width, height);
		PreviewCache::Frame kept = cache.Get(12, 1);
		Check(kept != nullptr && kept->width == width && GetDifference(kept->pixels, source) < 8.0, "a picture of the preview cache", kept != nullptr ? GetDifference(kept->pixels, source) : -1.0);
		Check(cache.Has(12) && cache.Has(11) == false && cache.FindMissing(12, 40) == 14 && cache.FindMissing(12, 13) == 13, "what the preview cache has");
		Check(cache.GetParts().size() == 1 && IsClose(cache.GetParts()[0].first, 1.2) && IsClose(cache.GetParts()[0].second, 1.4), "the line of the preview cache");
		Check(cache.GetIndex(0.3) == 3 && cache.GetIndex(1.95) == 19, "the pictures of the preview cache by their times");
		cache.Store(14, L"a", source, width / 2, height);
		cache.Check(1, L"a");
		Check(cache.Has(12) && cache.Has(14) == false, "an unchanged second stays in the preview cache");
		cache.Check(1, L"b");
		Check(cache.Has(12) == false && cache.Get(12, 0) == nullptr && cache.GetParts().empty(), "a changed second leaves the preview cache");

		/* A picture made for the old key can't come back after the second was checked for a new one. */
		cache.Store(11, L"old", source, width, height);
		Check(cache.Has(11) == false, "a picture of an old key is left out");
		cache.Store(11, L"b", source, width, height);
		Check(cache.Has(11), "a picture of the current key stays");
		for (int i = 0; i < 5; i++)
			cache.Add(20 + i, L"c", source, width, height);
		for (int i = 0; i < 200 && cache.FindMissing(20, 25) < 25; i++)
			Sleep(10);
		Check(cache.FindMissing(20, 25) == 25, "pictures compressed beside the player", (double)cache.FindMissing(20, 25));
		cache.SetFormat(width, height, 25);
		Check(cache.GetParts().empty(), "another rate empties the preview cache");

		/* Two clips with a transition between them, beginning in the middle of the first one. */
		std::shared_ptr<PreviewFiller::Job> job = std::make_shared<PreviewFiller::Job>();
		job->scene.clips = { MakeClip(1, GetVideo(), 0.0, 1.0, 2.0), MakeClip(2, GetVideo(), 2.0, 5.0, 2.0) };
		job->scene.clips[1].look.transition = LookTransition::Fade;
		job->scene.clips[1].look.transitionSeconds = 0.8f;
		job->from = 30;
		job->to = 70;
		job->width = width;
		job->height = height;
		job->frameRate = 25;
		for (long long second = 0; second < 4; second++)
			job->keys[second] = L"k";
		auto request = [&](int id, double local)
		{
			SceneVisual visual;
			job->scene.GetVisual(id, visual);
			FrameRequest wanted;
			wanted.info = visual.asset->info;
			wanted.settings = *visual.settings;
			wanted.look = *visual.look;
			wanted.seconds = visual.ToFile(local);
			wanted.maxWidth = width;
			wanted.maxHeight = height;
			return wanted;
		};
		job->sources[1] = { request(1, 1.2), request(1, 1.96), 1.2, 25 };
		job->sources[2] = { request(2, 0.0), request(2, 1.96), 2.0, 25 };
		PreviewFiller filler(cache);
		filler.Start(job);
		for (int i = 0; i < 1500 && filler.IsWorking(); i++)
			Sleep(10);
		Check(filler.IsWorking() == false && cache.FindMissing(30, 70) == 70, "pictures drawn in the background", (double)cache.FindMissing(30, 70));
		for (long long index : { 30ll, 41ll, 55ll, 69ll })
		{
			std::map<int, MediaDecodedFrame> frames;
			std::vector<BYTE> canvas;
			SceneRenderer renderer;
			renderer.Render(job->scene, index / 25.0 + 0.0008, width, height, [&](const SceneVisual& visual, double time) -> const MediaDecodedFrame*
			{
				FrameRequest wanted = request(visual.id, time - visual.startSeconds);
				DecodeMediaFrame(wanted.info.path, wanted.info, wanted.seconds, width, height, frames[visual.id], nullptr, true, &wanted.look, &wanted.settings);
				return &frames[visual.id];
			}, canvas);
			PreviewCache::Frame drawn = cache.Get(index, 0);
			double difference = drawn != nullptr ? GetDifference(drawn->pixels, canvas) : 255.0;
			Check(difference < 10.0, "a background picture is the one of the player at " + std::to_string(index), difference);
		}
	}
}




void QuickCut::Tests::TestPictures()
{
	std::vector<BYTE> source = MakePicture();
	TestRenderer(source);
	TestCard(source);
	TestMotionBlur();
	TestDeepColors();
	TestLooks();
	TestPresets();
	TestUpscaling();
	TestPreviewCache(source);
}
