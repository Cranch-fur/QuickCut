#include "ClipSettings.h"
#include "Language.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <cwctype>

#include <shlobj.h>






namespace QuickCut
{
	static const float pi = 3.14159265f;

	static float Clamp01(float value)
	{
		return std::max(0.0f, std::min(1.0f, value));
	}

	static std::wstring Number(double value)
	{
		wchar_t buffer[48] = {};
		swprintf(buffer, 48, L"%.5f", value);
		return buffer;
	}

	static ClipProperty Offset(ClipProperty property, int offset)
	{
		return (ClipProperty)((int)property + offset);
	}

	static bool ReadTextFile(const std::wstring& path, std::string& bytes, size_t maximumBytes)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		std::vector<char> buffer(65536);
		DWORD count = 0;
		while (bytes.size() < maximumBytes && ReadFile(file, buffer.data(), (DWORD)buffer.size(), &count, nullptr) && count > 0)
			bytes.append(buffer.data(), count);
		CloseHandle(file);
		return true;
	}

	/* An expression for FFmpeg that goes through the points in straight lines. The search for the right piece is a tree, so it stays fast with many points. */
	static std::wstring BuildLines(const std::vector<std::pair<double, double>>& points, size_t first, size_t last, const std::wstring& variable)
	{
		if (last - first <= 1)
		{
			double width = points[last].first - points[first].first;
			double slope = width > 0.000001 ? (points[last].second - points[first].second) / width : 0.0;
			return L"(" + Number(points[first].second) + L"+(" + variable + L"-" + Number(points[first].first) + L")*(" + Number(slope) + L"))";
		}

		size_t middle = (first + last) / 2;
		return L"if(lt(" + variable + L"," + Number(points[middle].first) + L")," + BuildLines(points, first, middle, variable) + L"," + BuildLines(points, middle, last, variable) + L")";
	}

	static float ToGain(float decibels)
	{
		return decibels <= -59.9f ? 0.0f : std::pow(10.0f, decibels / 20.0f);
	}
}




const QuickCut::ClipPropertyInfo& QuickCut::GetClipPropertyInfo(ClipProperty property)
{
	static const std::vector<ClipPropertyInfo> infos = []()
	{
		std::vector<ClipPropertyInfo> list =
		{
			{ L"Scale", 1.0f, 500.0f, 100.0f, 1.0f, 0, L"%" },
			{ L"Height", 1.0f, 500.0f, 100.0f, 1.0f, 0, L"%" },
			{ L"X", -200.0f, 200.0f, 0.0f, 1.0f, 1, L"" },
			{ L"Y", -200.0f, 200.0f, 0.0f, 1.0f, 1, L"" },
			{ L"Rotate", -3600.0f, 3600.0f, 0.0f, 1.0f, 1, L"\u00B0" },
			{ L"Opacity", 0.0f, 100.0f, 100.0f, 1.0f, 0, L"%" },

			{ L"Strength", 0.0f, 100.0f, 20.0f, 1.0f, 0, L"" },
			{ L"Shadow", 0.0f, 100.0f, 0.0f, 1.0f, 0, L"" },

			{ L"X", -100.0f, 100.0f, 0.0f, 1.0f, 1, L"" },
			{ L"Y", -100.0f, 100.0f, 0.0f, 1.0f, 1, L"" },
			{ L"Width", 1.0f, 200.0f, 50.0f, 1.0f, 0, L"" },
			{ L"Height", 1.0f, 200.0f, 50.0f, 1.0f, 0, L"" },
			{ L"Rotate", -3600.0f, 3600.0f, 0.0f, 1.0f, 1, L"\u00B0" },
			{ L"Feather", 0.0f, 100.0f, 0.0f, 1.0f, 0, L"" },
			{ L"Rounding", 0.0f, 100.0f, 0.0f, 1.0f, 0, L"" },

			{ L"Smooth skin", 0.0f, 100.0f, 0.0f, 1.0f, 0, L"" },
			{ L"Brighten skin", 0.0f, 100.0f, 0.0f, 1.0f, 0, L"" },
			{ L"Skin tone", -100.0f, 100.0f, 0.0f, 1.0f, 0, L"" },

			{ L"Volume", -60.0f, 20.0f, 0.0f, 0.5f, 1, L" dB" },

			{ L"Strength", 0.0f, 100.0f, 80.0f, 1.0f, 0, L"" },
			{ L"Strength", 0.0f, 100.0f, 80.0f, 1.0f, 0, L"" },
			{ L"Strength", 0.0f, 100.0f, 100.0f, 1.0f, 0, L"" },
		};

		static const wchar_t* const names[] = { L"Temperature", L"Tint", L"Saturation", L"Exposure", L"Contrast", L"Highlights", L"Shadows", L"Whites", L"Blacks", L"Brilliance" };
		for (const wchar_t* name : names)
			list.push_back({ name, -100.0f, 100.0f, 0.0f, 1.0f, 0, L"" });
		list.push_back({ L"Sharpness", -100.0f, 100.0f, 0.0f, 1.0f, 0, L"" });
		list.push_back({ L"Clarity", 0.0f, 100.0f, 0.0f, 1.0f, 0, L"" });
		list.push_back({ L"Grain", 0.0f, 100.0f, 0.0f, 1.0f, 0, L"" });
		list.push_back({ L"Fade", 0.0f, 100.0f, 0.0f, 1.0f, 0, L"" });
		list.push_back({ L"Vignette", -100.0f, 100.0f, 0.0f, 1.0f, 0, L"" });

		for (const wchar_t* name : { L"Hue", L"Saturation", L"Brightness" })
		{
			for (int i = 0; i < 8; i++)
				list.push_back({ name, -100.0f, 100.0f, 0.0f, 1.0f, 0, L"" });
		}

		for (int i = 0; i < 7; i++)
			list.push_back(list[(size_t)ClipProperty::MaskX + i]);
		return list;
	}();

	return infos[(size_t)property];
}




const std::vector<const wchar_t*>& QuickCut::GetClipAnimationCategories()
{
	static const std::vector<const wchar_t*> names = { L"All", L"Basic", L"Light and glitch", L"Masks", L"3D", L"Vibration" };
	return names;
}

namespace
{
	/* The first 33 entries are hand made, the rest are 20 families of 50 distinct variations each. */
	constexpr int baseAnimationCount = 33;
	constexpr int megaFamilyCount = 20;
	constexpr int megaVariations = 50;

	const wchar_t* const megaFamilyNames[megaFamilyCount] =
	{
		L"Slide", L"Whip", L"Zoom", L"Spin", L"Pop", L"Swing", L"Drop",
		L"Bounce", L"Shake", L"Pulse", L"Jitter",
		L"Flip", L"Tilt", L"Twirl", L"Orbit",
		L"Blur", L"Flash", L"Glitch", L"Prism",
		L"Shutter",
	};
	/* Basic, Vibration, 3D, Light and glitch, Masks. */
	const int megaFamilyCategories[megaFamilyCount] = { 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 4, 4, 4, 4, 2, 2, 2, 2, 3 };
	const wchar_t* const megaDirectionNames[8] = { L"Right", L"Left", L"Up", L"Down", L"Up-right", L"Up-left", L"Down-right", L"Down-left" };
	const float megaDirectionX[8] = { 1.0f, -1.0f, 0.0f, 0.0f, 0.7071f, -0.7071f, 0.7071f, -0.7071f };
	const float megaDirectionY[8] = { 0.0f, 0.0f, -1.0f, 1.0f, -0.7071f, -0.7071f, 0.7071f, 0.7071f };
	const wchar_t* const megaModifierNames[7] = { L"Soft", L"Sharp", L"Wide", L"Tight", L"Elastic", L"Snap", L"Drift" };
}

const std::vector<QuickCut::ClipAnimationInfo>& QuickCut::GetClipAnimations(ClipAnimationKind kind)
{
	/* In, Out and Combo use the same list: Out runs the animation backwards and a Combo plays it in and out. */
	static const std::vector<ClipAnimationInfo> parts = []()
	{
		std::vector<ClipAnimationInfo> list =
		{
			{ L"None", 0 }, { L"Fade", 1 }, { L"Zoom in", 1 }, { L"Zoom out", 1 }, { L"Slide right", 1 }, { L"Slide left", 1 }, { L"Slide up", 1 }, { L"Slide down", 1 },
			{ L"Turn", 1 }, { L"Spin", 1 }, { L"Drop", 1 }, { L"Pop", 1 }, { L"Blur", 2 }, { L"Flash", 2 }, { L"Glitch", 2 }, { L"Color split", 2 }, { L"Flicker", 2 },
			{ L"Wipe right", 3 }, { L"Wipe down", 3 }, { L"Circle", 3 }, { L"Blinds", 3 }, { L"Open", 3 },
			{ L"Flip sideways", 4 }, { L"Flip over", 4 }, { L"Swing", 4 }, { L"Shake", 5 }, { L"Rattle", 5 },
			{ L"Slam", 1 }, { L"Whip", 1 }, { L"Punch", 1 }, { L"Roll", 1 }, { L"Stare", 1 }, { L"Beam in", 1 },
		};
		static std::array<std::wstring, megaFamilyCount * megaVariations> names;
		for (int family = 0; family < megaFamilyCount; family++)
		{
			for (int variant = 0; variant < megaVariations; variant++)
			{
				size_t index = (size_t)(family * megaVariations + variant);
				int direction = variant % 8;
				int modifier = variant / 8;
				names[index] = std::wstring(megaFamilyNames[family]) + L" \u00B7 " + megaDirectionNames[direction] + L" \u00B7 " + megaModifierNames[modifier];
				list.push_back({ names[index].c_str(), megaFamilyCategories[family] });
			}
		}
		return list;
	}();
	return parts;
}

std::wstring QuickCut::GetClipAnimationDisplayName(int index)
{
	const std::vector<ClipAnimationInfo>& list = GetClipAnimations(ClipAnimationKind::In);
	index = std::max(0, std::min((int)list.size() - 1, index));
	if (index < baseAnimationCount)
		return Tr(list[(size_t)index].name);

	if (Language::GetCode() != L"ru")
		return list[(size_t)index].name;

	static const wchar_t* const families[megaFamilyCount] =
	{
		L"\u0421\u043a\u043e\u043b\u044c\u0436\u0435\u043d\u0438\u0435", L"\u0425\u043b\u044b\u0441\u0442", L"\u041d\u0430\u0435\u0437\u0434", L"\u0412\u0440\u0430\u0449\u0435\u043d\u0438\u0435", L"\u041f\u0440\u044b\u0436\u043e\u043a", L"\u041c\u0430\u044f\u0442\u043d\u0438\u043a", L"\u041f\u0430\u0434\u0435\u043d\u0438\u0435",
		L"\u041e\u0442\u0441\u043a\u043e\u043a", L"\u0422\u0440\u044f\u0441\u043a\u0430", L"\u041f\u0443\u043b\u044c\u0441", L"\u0414\u0440\u043e\u0436\u044c",
		L"\u041f\u0435\u0440\u0435\u0432\u043e\u0440\u043e\u0442", L"\u041d\u0430\u043a\u043b\u043e\u043d", L"\u041a\u0440\u0443\u0436\u0435\u043d\u0438\u0435", L"\u041e\u0440\u0431\u0438\u0442\u0430",
		L"\u0420\u0430\u0437\u043c\u044b\u0442\u0438\u0435", L"\u0412\u0441\u043f\u044b\u0448\u043a\u0430", L"\u0413\u043b\u044e\u043a", L"\u041f\u0440\u0438\u0437\u043c\u0430",
		L"\u0417\u0430\u0442\u0432\u043e\u0440",
	};
	static const wchar_t* const directions[8] = { L"\u0412\u043f\u0440\u0430\u0432\u043e", L"\u0412\u043b\u0435\u0432\u043e", L"\u0412\u0432\u0435\u0440\u0445", L"\u0412\u043d\u0438\u0437", L"\u0412\u0432\u0435\u0440\u0445-\u0432\u043f\u0440\u0430\u0432\u043e", L"\u0412\u0432\u0435\u0440\u0445-\u0432\u043b\u0435\u0432\u043e", L"\u0412\u043d\u0438\u0437-\u0432\u043f\u0440\u0430\u0432\u043e", L"\u0412\u043d\u0438\u0437-\u0432\u043b\u0435\u0432\u043e" };
	static const wchar_t* const modifiers[7] = { L"\u041c\u044f\u0433\u043a\u043e", L"\u0420\u0435\u0437\u043a\u043e", L"\u0428\u0438\u0440\u043e\u043a\u043e", L"\u0423\u0437\u043a\u043e", L"\u0423\u043f\u0440\u0443\u0433\u043e", L"\u0425\u043b\u0451\u0441\u0442\u043a\u043e", L"\u041f\u043b\u0430\u0432\u043d\u043e" };
	int mega = index - baseAnimationCount;
	int family = mega / megaVariations;
	int variant = mega % megaVariations;
	return std::wstring(families[family]) + L" \u00B7 " + directions[variant % 8] + L" \u00B7 " + modifiers[variant / 8];
}

std::vector<int> QuickCut::GetClipAnimationOrder(ClipAnimationKind kind, int category, const std::set<int>& favorites)
{
	return GetClipAnimationOrder(kind, category, favorites, L"");
}

bool QuickCut::IsClipAnimationFound(int index, const std::wstring& search)
{
	const std::vector<ClipAnimationInfo>& animations = GetClipAnimations(ClipAnimationKind::In);
	if (index < 0 || index >= (int)animations.size())
		return false;

	auto toLowerCase = [](std::wstring text)
	{
		if (text.empty() == false)
			CharLowerBuffW(text.data(), (DWORD)text.size());
		return text;
	};
	std::wstring localized = toLowerCase(GetClipAnimationDisplayName(index));
	std::wstring original = toLowerCase(animations[(size_t)index].name);
	size_t position = 0;
	while (position < search.size())
	{
		while (position < search.size() && std::iswspace(search[position]) != 0)
			position++;
		size_t start = position;
		while (position < search.size() && std::iswspace(search[position]) == 0)
			position++;
		if (position == start)
			continue;

		std::wstring word = toLowerCase(search.substr(start, position - start));
		if (localized.find(word) == std::wstring::npos && original.find(word) == std::wstring::npos)
			return false;
	}
	return true;
}

std::vector<int> QuickCut::GetClipAnimationOrder(ClipAnimationKind kind, int category, const std::set<int>& favorites, const std::wstring& search)
{
	const std::vector<ClipAnimationInfo>& animations = GetClipAnimations(kind);
	std::vector<int> order;
	std::vector<int> favoriteOrder;
	std::vector<int> rest;
	for (int i = 0; i < (int)animations.size(); i++)
	{
		if (i > 0 && category > 0 && animations[(size_t)i].category != category)
			continue;
		if (i > 0 && IsClipAnimationFound(i, search) == false)
			continue;

		if (i == 0)
			order.push_back(i);
		else if (favorites.count(i) > 0)
			favoriteOrder.push_back(i);
		else
			rest.push_back(i);
	}
	order.insert(order.end(), favoriteOrder.begin(), favoriteOrder.end());
	order.insert(order.end(), rest.begin(), rest.end());
	return order;
}

/* The state of an animation that brings a picture in, at a part of its time from 0 to 1. Out runs it backwards and a combo is the same one in and out. */
QuickCut::AnimationState QuickCut::GetAnimationPart(ClipAnimationKind kind, int index, float part)
{
	AnimationState state;
	const std::vector<ClipAnimationInfo>& list = GetClipAnimations(kind);
	if (index <= 0 || index >= (int)list.size())
		return state;

	part = Clamp01(part);
	float step = std::floor(part * 12.0f);
	auto random = [step](float seed) { float value = std::sin(step * 12.9898f + seed * 78.233f) * 43758.5453f; return value - std::floor(value); };
	state.seed = step;

	float slow = ApplyEasing(KeyframeEasing::EaseOut, part);
	float left = 1.0f - slow;
	float rest = 1.0f - part;

	if (index >= baseAnimationCount)
	{
		int mega = index - baseAnimationCount;
		int family = mega / megaVariations;
		int variant = mega % megaVariations;
		int direction = variant % 8;
		int modifier = variant / 8;
		float dx = megaDirectionX[direction];
		float dy = megaDirectionY[direction];
		float sign = direction % 2 == 0 ? 1.0f : -1.0f;
		float amp = modifier == 0 ? 0.85f : modifier == 1 ? 1.15f : modifier == 2 ? 1.55f : modifier == 3 ? 0.55f : modifier == 4 ? 1.0f : modifier == 5 ? 1.3f : 1.4f;
		float l = (modifier == 1 || modifier == 5) ? std::pow(1.0f - part, 5.0f) : left;
		float raw = 1.0f - part;
		float elastic = modifier == 4 ? std::sin(part * pi * 4.0f) * raw : 0.0f;
		float blurBase = modifier == 0 ? 0.018f : modifier == 6 ? 0.03f : 0.0f;
		float fade = (modifier == 1 || modifier == 2 || modifier == 3) ? 1.0f : Clamp01(part * (modifier == 0 ? 1.7f : 2.5f));
		float fallbackX = dx == 0.0f ? sign : dx;
		float fallbackY = dy == 0.0f ? sign * 0.5f : dy;

		switch (family)
		{
			case 0: // Slide: enters from one of eight directions with its own timing and weight.
			{
				state.x = dx * amp * l;
				state.y = dy * amp * l;
				state.opacity = fade;
				state.blur = blurBase * l;
				if (modifier == 2)
					state.scaleX = state.scaleY = 1.0f + 0.25f * l;
				else if (modifier == 3)
					state.scaleX = state.scaleY = 1.0f - 0.2f * l;
				else if (modifier == 4)
				{
					state.x -= dx * 0.2f * elastic;
					state.y -= dy * 0.2f * elastic;
				}
				else if (modifier == 5)
					state.rotation = sign * 14.0f * l;
				else if (modifier == 6)
				{
					state.rotation = sign * 8.0f * l;
					state.blur = 0.025f * l;
				}
				break;
			}

			case 1: // Whip: a stretched, blurred rush into place.
			{
				state.x = dx * 1.9f * l;
				state.y = dy * 1.9f * l;
				state.rotation = sign * (12.0f + 8.0f * amp) * l;
				state.scaleX = 1.0f + 0.3f * l;
				state.scaleY = 1.0f - 0.12f * l;
				state.blur = (0.03f + blurBase) * l;
				state.opacity = fade;
				if (modifier == 4)
				{
					state.x -= dx * 0.25f * elastic;
					state.y -= dy * 0.25f * elastic;
				}
				break;
			}

			case 2: // Zoom: grows or shrinks while drifting in from the chosen side.
			{
				float startScale = modifier == 1 || modifier == 5 ? 0.25f : modifier == 2 ? 1.7f : modifier == 3 ? 0.6f : modifier == 0 ? 0.8f : 0.35f;
				state.scaleX = state.scaleY = startScale + (1.0f - startScale) * slow + 0.06f * elastic;
				state.x = dx * 0.35f * amp * l;
				state.y = dy * 0.35f * amp * l;
				state.opacity = fade;
				state.blur = blurBase * l;
				if (modifier == 5)
					state.rotation = sign * 10.0f * l;
				break;
			}

			case 3: // Spin: turns in with a spring.
			{
				state.rotation = sign * (120.0f + 50.0f * amp) * l;
				state.scaleX = state.scaleY = std::max(0.05f, 1.0f - 0.55f * l + 0.1f * elastic);
				state.x = dx * 0.3f * l;
				state.y = dy * 0.3f * l;
				state.opacity = fade;
				state.blur = blurBase * l;
				break;
			}

			case 4: // Pop: overshoots its size with a small twist.
			{
				float back = modifier == 4 ? std::sin(part * pi * 4.0f) * raw : 0.0f;
				state.scaleX = state.scaleY = std::max(0.05f, 1.0f - (0.55f + 0.12f * (modifier % 3)) * l + 0.22f * back);
				state.rotation = sign * (8.0f + 6.0f * modifier) * l;
				state.x = dx * 0.15f * l;
				state.y = dy * 0.15f * l;
				state.opacity = Clamp01(part * 3.0f);
				state.flash = modifier == 0 ? 0.25f * l : 0.0f;
				break;
			}

			case 5: // Swing: comes in on a pendulum.
			{
				float swing = std::cos(part * pi * 0.5f);
				state.rotation = sign * (28.0f + 10.0f * amp) * swing + sign * 6.0f * elastic;
				state.x = dx * 0.5f * amp * l;
				state.y = dy * 0.3f * l;
				state.scaleX = 1.0f - 0.15f * swing;
				state.scaleY = 1.0f - 0.05f * swing;
				state.opacity = fade;
				break;
			}

			case 6: // Drop: falls from above and settles with a small squash.
			{
				float fall = std::pow(raw, 1.6f);
				float bounce = std::fabs(std::sin(part * pi * 3.0f)) * raw;
				state.y = -(1.1f * amp) * fall + dy * 0.15f * l + 0.12f * bounce;
				state.x = dx * 0.4f * l;
				state.scaleX = 1.0f + 0.18f * bounce;
				state.scaleY = 1.0f - 0.2f * bounce;
				state.rotation = sign * 10.0f * l;
				state.opacity = modifier == 1 ? 1.0f : Clamp01(part * 3.0f);
				break;
			}

			case 7: // Bounce: hops in with decaying squashes.
			{
				float hops = std::fabs(std::cos(part * pi * (2.0f + (float)(modifier % 3)))) * raw;
				state.y = -amp * 0.6f * hops + dy * 0.1f * l;
				state.x = dx * 0.25f * amp * hops;
				state.scaleX = 1.0f + 0.2f * hops;
				state.scaleY = 1.0f - 0.22f * hops;
				state.rotation = sign * (8.0f + 3.0f * modifier) * hops;
				state.opacity = fade;
				break;
			}

			case 8: // Shake: a decaying directional tremble.
			{
				float frequency = 9.0f + 2.0f * (float)(modifier % 4);
				float wave = std::sin(part * pi * frequency) * raw;
				state.x = fallbackX * amp * 0.22f * wave;
				state.y = fallbackY * amp * 0.16f * std::cos(part * pi * (frequency + 1.0f)) * raw;
				state.rotation = sign * (6.0f + 2.0f * modifier) * wave;
				state.opacity = fade;
				break;
			}

			case 9: // Pulse: rhythmic zoom beats that fade out.
			{
				float frequency = 3.0f + (float)(modifier % 4);
				float wave = std::cos(part * pi * frequency) * raw;
				state.scaleX = state.scaleY = 1.0f + amp * 0.28f * wave;
				state.x = dx * 0.08f * wave;
				state.y = dy * 0.08f * wave;
				state.opacity = fade;
				state.flash = (modifier == 0 || modifier == 5) ? 0.25f * raw * raw : 0.0f;
				break;
			}

			case 10: // Jitter: quick random offsets like a camera that can't settle.
			{
				state.x = fallbackX * (0.35f + 0.65f * random(11.0f + modifier)) * 0.35f * amp * raw;
				state.y = fallbackY * (0.35f + 0.65f * random(21.0f + modifier)) * 0.28f * amp * raw;
				state.rotation = sign * (0.35f + 0.65f * random(31.0f + modifier)) * 24.0f * raw;
				state.scaleX = state.scaleY = 1.0f + (random(41.0f) - 0.5f) * 0.15f * raw;
				state.opacity = fade;
				state.tear = (modifier == 5 || modifier == 6) ? 0.04f * raw : 0.0f;
				break;
			}

			case 11: // Flip: turns around its horizontal or vertical axis.
			{
				float turn = std::cos(part * pi * 0.5f);
				bool flipX = direction % 2 == 0 || modifier == 3;
				bool flipY = direction % 2 != 0 || modifier == 3;
				if (flipX)
					state.scaleX = 0.04f + 0.96f * (1.0f - turn);
				if (flipY)
					state.scaleY = 0.04f + 0.96f * (1.0f - turn);
				state.rotation = sign * 15.0f * l;
				state.x = dx * 0.35f * l;
				state.y = dy * 0.2f * l;
				state.blur = blurBase * l;
				state.opacity = fade;
				break;
			}

			case 12: // Tilt: leans in from one side, squashing the matching axis.
			{
				state.rotation = sign * (30.0f + 8.0f * modifier) * l + 10.0f * elastic;
				bool compressX = direction % 2 == 0;
				state.scaleX = 1.0f - (compressX ? 0.35f : 0.12f) * l;
				state.scaleY = 1.0f - (compressX ? 0.12f : 0.35f) * l;
				state.x = dx * 0.3f * l;
				state.y = dy * 0.3f * l;
				state.opacity = fade;
				break;
			}

			case 13: // Twirl: turns one or two full circles while growing.
			{
				float turns = 1.0f + 0.5f * (float)(modifier % 3);
				state.rotation = sign * 360.0f * turns * l;
				state.scaleX = state.scaleY = std::max(0.05f, 1.0f - 0.7f * l);
				state.x = std::cos(part * pi * 2.0f * turns) * 0.3f * l * fallbackX;
				state.y = std::sin(part * pi * 2.0f * turns) * 0.3f * l * fallbackY;
				state.blur = 0.02f * l;
				state.opacity = fade;
				break;
			}

			case 14: // Orbit: swings around the frame before landing in the middle.
			{
				float angle = raw * pi * 2.0f;
				float radius = 0.35f * amp;
				state.x = std::sin(angle) * radius * fallbackX;
				state.y = (1.0f - std::cos(angle)) * radius * fallbackY * 0.6f;
				state.rotation = sign * angle * 14.0f;
				state.scaleX = state.scaleY = 1.0f - 0.25f * raw;
				state.opacity = fade;
				break;
			}

			case 15: // Blur: a soft, blurred approach.
			{
				state.blur = (0.025f + 0.02f * amp) * l + 0.01f * std::fabs(elastic);
				state.x = dx * 0.45f * l;
				state.y = dy * 0.35f * l;
				state.scaleX = state.scaleY = 1.0f + 0.12f * amp * l;
				state.rotation = sign * 6.0f * l;
				state.opacity = fade;
				break;
			}

			case 16: // Flash: a bright hit that settles.
			{
				state.flash = Clamp01((0.45f + 0.25f * amp) * std::pow(l, 1.4f));
				state.scaleX = state.scaleY = 1.0f + 0.22f * amp * l;
				state.x = dx * 0.15f * l;
				state.y = dy * 0.15f * l;
				state.colorShift = 0.02f * l;
				state.rotation = sign * 5.0f * l;
				state.opacity = fade;
				break;
			}

			case 17: // Glitch: torn stripes and split colors that repair themselves.
			{
				state.tear = (0.035f + 0.025f * amp) * l * (0.55f + 0.45f * std::fabs(std::sin(part * pi * (5.0f + modifier))));
				state.colorShift = (0.025f + 0.015f * amp) * l;
				state.x = dx * 0.35f * l + (random(7.0f) - 0.5f) * 0.1f * raw;
				state.y = dy * 0.2f * l;
				state.rotation = sign * 4.0f * l;
				state.opacity = fade;
				state.flash = modifier == 0 ? 0.15f * raw * raw : 0.0f;
				break;
			}

			case 18: // Prism: rainbow edges and a sideways slide.
			{
				state.colorShift = (0.03f + 0.025f * amp) * l;
				state.x = dx * 0.55f * l + std::sin(part * pi * (3.0f + modifier * 0.5f)) * 0.08f * raw;
				state.y = dy * 0.35f * l;
				state.rotation = sign * (8.0f + 3.0f * modifier) * l;
				state.scaleX = state.scaleY = 1.0f - 0.15f * l;
				state.opacity = fade;
				state.flash = modifier == 6 ? 0.2f * l * l : 0.0f;
				break;
			}

			default: // Shutter: opens through one of five masks.
			{
				state.wipe = std::pow(part, 0.75f + 0.08f * modifier);
				state.wipeShape = (direction + modifier) % 5;
				state.scaleX = state.scaleY = 1.0f + (0.08f + 0.05f * (modifier % 3)) * l;
				state.x = dx * 0.14f * l;
				state.y = dy * 0.1f * l;
				state.rotation = sign * (5.0f + 2.0f * modifier) * l;
				state.blur = blurBase * l;
				state.flash = modifier == 6 ? 0.15f * l : 0.0f;
				break;
			}
		}
		return state;
	}

	std::wstring name = list[(size_t)index].name;
	if (name == L"Fade")
		state.opacity = part;
	else if (name == L"Zoom in")
	{
		state.scaleX = state.scaleY = 0.3f + 0.7f * slow;
		state.opacity = Clamp01(part * 2.5f);
	}
	else if (name == L"Zoom out")
	{
		state.scaleX = state.scaleY = 1.0f + 0.8f * left;
		state.opacity = Clamp01(part * 2.5f);
	}
	else if (name == L"Slide right")
		state.x = -left;
	else if (name == L"Slide left")
		state.x = left;
	else if (name == L"Slide up")
		state.y = left;
	else if (name == L"Slide down")
		state.y = -left;
	else if (name == L"Turn")
	{
		state.rotation = -90.0f * left;
		state.opacity = Clamp01(part * 2.0f);
	}
	else if (name == L"Spin")
	{
		state.rotation = -360.0f * left;
		state.scaleX = state.scaleY = std::max(0.01f, slow);
	}
	else if (name == L"Drop")
	{
		/* Falls, and bounces twice. */
		float height = part < 0.5f ? 1.0f - 4.0f * part * part : part < 0.8f ? 0.16f - std::pow((part - 0.65f) / 0.15f, 2.0f) * 0.16f : 0.03f - std::pow((part - 0.9f) / 0.1f, 2.0f) * 0.03f;
		state.y = -std::max(0.0f, height);
	}
	else if (name == L"Pop")
	{
		float swing = 1.0f + 2.7f * std::pow(part - 1.0f, 3.0f) + 1.7f * std::pow(part - 1.0f, 2.0f);
		state.scaleX = state.scaleY = std::max(0.01f, swing);
	}
	else if (name == L"Blur")
	{
		state.blur = 0.06f * left;
		state.opacity = Clamp01(part * 3.0f);
	}
	else if (name == L"Flash")
		state.flash = 1.0f - part;
	else if (name == L"Glitch")
	{
		state.tear = part < 1.0f && random(1.0f) > 0.3f ? 0.12f * (1.0f - part) : 0.0f;
		state.colorShift = 0.03f * (1.0f - part);
	}
	else if (name == L"Color split")
		state.colorShift = 0.06f * left;
	else if (name == L"Flicker")
		state.opacity = part >= 1.0f || random(3.0f) < part + 0.25f ? 1.0f : 0.15f;
	else if (name == L"Wipe right" || name == L"Wipe down" || name == L"Circle" || name == L"Blinds" || name == L"Open")
	{
		state.wipe = part;
		state.wipeShape = name == L"Wipe right" ? 0 : name == L"Wipe down" ? 1 : name == L"Circle" ? 2 : name == L"Blinds" ? 3 : 4;
	}
	else if (name == L"Flip sideways")
		state.scaleX = std::sin(slow * pi * 0.5f);
	else if (name == L"Flip over")
		state.scaleY = std::sin(slow * pi * 0.5f);
	else if (name == L"Swing")
	{
		state.scaleX = std::cos((1.0f - part) * (1.0f - part) * 3.0f * pi);
		state.opacity = Clamp01(part * 4.0f);
	}
	else if (name == L"Shake" || name == L"Rattle")
	{
		float strength = (name == L"Shake" ? 0.04f : 0.08f) * (1.0f - part);
		state.x = std::sin(part * 14.0f * pi) * strength;
		state.y = name == L"Rattle" ? std::sin(part * 18.0f * pi) * strength : 0.0f;
		state.rotation = name == L"Rattle" ? std::sin(part * 16.0f * pi) * 100.0f * strength : 0.0f;
	}
	else if (name == L"Slam")
	{
		/* Comes from the viewer, hits, and trembles for a moment. */
		state.scaleX = state.scaleY = 1.0f + 1.8f * std::pow(rest, 5.0f);
		state.opacity = Clamp01(part * 7.0f);
		state.x = std::sin(part * 46.0f) * 0.03f * rest * rest;
		state.y = std::cos(part * 39.0f) * 0.03f * rest * rest;
		state.flash = 0.7f * std::pow(rest, 6.0f);
	}
	else if (name == L"Whip")
	{
		state.x = 1.25f * std::pow(rest, 4.0f);
		state.scaleX = 1.0f + 0.5f * std::pow(rest, 3.0f);
		state.blur = 0.05f * std::pow(rest, 3.0f);
	}
	else if (name == L"Punch")
	{
		float swing = std::exp(-5.0f * part) * std::cos(part * 16.0f) * rest;
		state.scaleX = state.scaleY = std::max(0.01f, 1.0f - swing);
	}
	else if (name == L"Roll")
	{
		state.rotation = -200.0f * left;
		state.x = -1.2f * left;
		state.blur = 0.03f * left;
	}
	else if (name == L"Stare")
	{
		/* A slow push towards the face. */
		state.scaleX = state.scaleY = 1.0f + 0.3f * rest;
		state.flash = 0.9f * std::pow(rest, 12.0f);
	}
	else if (name == L"Beam in")
	{
		state.scaleX = 0.02f + 0.98f * Clamp01(part * 1.6f - 0.6f) * Clamp01(part * 1.6f - 0.6f);
		state.scaleY = 1.0f + 0.6f * rest * rest;
		state.flash = rest;
		state.opacity = Clamp01(part * 5.0f);
		if (part >= 1.0f)
			state.scaleX = 1.0f;
	}

	return state;
}

QuickCut::AnimationState QuickCut::GetAnimationState(const ClipSettings& settings, double localSeconds, double durationSeconds)
{
	AnimationState result;
	auto add = [&result](const AnimationState& state)
	{
		result.scaleX *= state.scaleX;
		result.scaleY *= state.scaleY;
		result.x += state.x;
		result.y += state.y;
		result.rotation += state.rotation;
		result.opacity *= state.opacity;
		result.blur += state.blur;
		result.flash = std::max(result.flash, state.flash);
		result.colorShift += state.colorShift;
		result.tear += state.tear;
		result.seed += state.seed;
		if (state.wipe < result.wipe)
		{
			result.wipe = state.wipe;
			result.wipeShape = state.wipeShape;
		}
	};

	/* A combo tile sets both the In and the Out slot, so there's nothing to add for a loop here. */
	double inSeconds = std::min((double)settings.animationSeconds[0], durationSeconds);
	if (settings.animations[0] > 0 && localSeconds < inSeconds)
		add(GetAnimationPart(ClipAnimationKind::In, settings.animations[0], (float)(localSeconds / inSeconds)));

	double outSeconds = std::min((double)settings.animationSeconds[1], durationSeconds);
	double left = durationSeconds - localSeconds;
	if (settings.animations[1] > 0 && left < outSeconds)
		add(GetAnimationPart(ClipAnimationKind::Out, settings.animations[1], (float)(std::max(0.0, left) / outSeconds)));

	return result;
}




QuickCut::MotionSample QuickCut::MotionTrack::GetSample(double seconds) const
{
	if (samples.empty())
		return MotionSample();

	double position = std::max(0.0, std::min((double)samples.size() - 1.0, seconds / step));
	size_t index = (size_t)position;
	const MotionSample& from = samples[index];
	const MotionSample& to = samples[std::min(samples.size() - 1, index + 1)];
	float part = (float)(position - index);
	return { from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part, from.rotation + (to.rotation - from.rotation) * part };
}

std::shared_ptr<const QuickCut::MotionTrack> QuickCut::MotionTrack::Smooth(double windowSeconds) const
{
	std::shared_ptr<MotionTrack> result = std::make_shared<MotionTrack>(*this);
	int radius = std::max(1, (int)std::lround(windowSeconds / step));
	int count = (int)samples.size();
	for (int i = 0; i < count; i++)
	{
		/* The window gets narrower at both ends, so it stays in balance around the sample. */
		int reach = std::min(radius, std::min(i, count - 1 - i));
		float sum = 0.0f;
		MotionSample average;
		for (int offset = -reach; offset <= reach; offset++)
		{
			float weight = 0.5f + 0.5f * std::cos(pi * offset / (reach + 1.0f));
			const MotionSample& sample = samples[(size_t)(i + offset)];
			average.x += sample.x * weight;
			average.y += sample.y * weight;
			average.rotation += sample.rotation * weight;
			sum += weight;
		}
		result->samples[(size_t)i] = { average.x / sum, average.y / sum, average.rotation / sum };
	}

	return result;
}




/* Reads the usual .cube files with a table of three dimensions. */
std::shared_ptr<const QuickCut::ColorLut> QuickCut::LoadColorLut(const std::wstring& path)
{
	std::string text;
	if (ReadTextFile(path, text, 64u * 1024 * 1024) == false)
		return nullptr;

	std::shared_ptr<ColorLut> lut = std::make_shared<ColorLut>();
	lut->path = path;
	lut->name = path.substr(path.find_last_of(L"\\/") + 1);
	lut->name = lut->name.substr(0, lut->name.find_last_of(L'.'));

	size_t position = 0;
	while (position < text.size())
	{
		size_t end = std::min(text.find('\n', position), text.size());
		std::string line = text.substr(position, end - position);
		position = end + 1;
		size_t start = line.find_first_not_of(" \t\r");
		if (start == std::string::npos || line[start] == '#')
			continue;

		line = line.substr(start);
		if (line.compare(0, 11, "LUT_3D_SIZE") == 0)
		{
			lut->size = std::atoi(line.c_str() + 11);
			if (lut->size < 2 || lut->size > 129)
				return nullptr;
			lut->values.reserve((size_t)lut->size * lut->size * lut->size * 3);
			continue;
		}

		const char* cursor = line.c_str();
		float numbers[3] = {};
		int count = 0;
		for (; count < 3; count++)
		{
			char* next = nullptr;
			numbers[count] = std::strtof(cursor, &next);
			if (next == cursor)
				break;
			cursor = next;
		}
		if (count == 3 && lut->size > 0)
			lut->values.insert(lut->values.end(), numbers, numbers + 3);
	}

	return lut->size > 0 && lut->values.size() == (size_t)lut->size * lut->size * lut->size * 3 ? lut : nullptr;
}




QuickCut::ClipSettings::ClipSettings()
{
	for (int i = 0; i < (int)ClipProperty::Count; i++)
		values[(size_t)i] = GetClipPropertyInfo((ClipProperty)i).defaultValue;
}

float QuickCut::ClipSettings::Get(ClipProperty property, double seconds) const
{
	if (property == ClipProperty::ScaleY && isScaleUniform)
		property = ClipProperty::ScaleX;
	const ClipPropertyInfo& info = GetClipPropertyInfo(property);
	return keyframes.GetLimitedValue((int)property, seconds, values[(size_t)property], info.minimum, info.maximum);
}

bool QuickCut::ClipSettings::IsSilent() const
{
	return isSoundChanged && keyframes.GetTrack((int)ClipProperty::Volume) == nullptr && Get(ClipProperty::Volume, 0.0) <= GetClipPropertyInfo(ClipProperty::Volume).minimum;
}

/* A value with keyframes gets one at this time, others change for the whole clip. */
void QuickCut::ClipSettings::Set(ClipProperty property, double seconds, float value)
{
	const ClipPropertyInfo& info = GetClipPropertyInfo(property);
	value = std::max(info.minimum, std::min(info.maximum, value));
	if (keyframes.HasTrack((int)property))
		keyframes.Set((int)property, seconds, value);
	else
		values[(size_t)property] = value;
}

/* The last keyframe leaves its value behind. */
void QuickCut::ClipSettings::ToggleKeyframe(ClipProperty property, double seconds)
{
	float value = Get(property, seconds);
	if (keyframes.HasKeyframe((int)property, seconds) == false)
	{
		keyframes.Set((int)property, seconds, value);
		return;
	}

	keyframes.Remove((int)property, seconds);
	if (keyframes.HasTrack((int)property) == false)
		values[(size_t)property] = value;
}

void QuickCut::ClipSettings::Reset(ClipProperty property)
{
	keyframes.RemoveTrack((int)property);
	values[(size_t)property] = GetClipPropertyInfo(property).defaultValue;
}

bool QuickCut::ClipSettings::IsDefault(ClipProperty property) const
{
	return keyframes.HasTrack((int)property) == false && std::fabs(values[(size_t)property] - GetClipPropertyInfo(property).defaultValue) < 0.005f;
}

bool QuickCut::ClipSettings::AreDefault(ClipProperty first, ClipProperty last) const
{
	for (int i = (int)first; i <= (int)last; i++)
	{
		if (IsDefault((ClipProperty)i) == false)
			return false;
	}

	return true;
}

bool QuickCut::ClipSettings::ChangesColors() const
{
	bool hasCurves = areCurvesUsed && (curves[0].empty() == false || curves[1].empty() == false || curves[2].empty() == false || curves[3].empty() == false);
	bool hasHsl = isHslUsed && AreDefault(ClipProperty::HueFirst, Offset(ClipProperty::ColorMaskX, -1)) == false;
	bool isChanged = isAdjusted && AreDefault(ClipProperty::Temperature, ClipProperty::Vignette) == false;
	return isAutoColored || isMatched || (isLutUsed && lut != nullptr) || isChanged || hasHsl || hasCurves;
}

bool QuickCut::ClipSettings::ChangesPicture() const
{
	bool isMoved = AreDefault(ClipProperty::ScaleX, ClipProperty::Rotation) == false;
	bool isCovering = isBlended && (blendMode != BlendMode::Normal || IsDefault(ClipProperty::Opacity) == false);
	bool isRetouching = isRetouched && AreDefault(ClipProperty::SkinSmoothing, ClipProperty::SkinWarmth) == false;
	bool isAnimated = animations[0] > 0 || animations[1] > 0;
	bool isFollowing = (isStabilized && motion != nullptr) || (isTracked && track != nullptr);
	return isMirrored || IsCropped() || isMoved || isCovering || background != ClipBackground::None || isKeyed || (isMasked && mask.IsUsed()) || isRetouching || isAnimated || isFollowing || ChangesColors();
}

bool QuickCut::ClipSettings::IsCropped() const
{
	return crop[0] > 0.01f || crop[1] > 0.01f || crop[2] > 0.01f || crop[3] > 0.01f;
}

bool QuickCut::ClipSettings::ChangesTime() const
{
	return speedCurve != SpeedCurve::None || std::fabs(speed - 1.0f) > 0.0005f;
}

bool QuickCut::ClipSettings::ChangesSound() const
{
	bool isLevelChanged = isSoundChanged && (IsDefault(ClipProperty::Volume) == false || fadeInSeconds > 0.01f || fadeOutSeconds > 0.01f);
	return isLevelChanged || IsEqualized() || isNormalized || isVoiceEnhanced || isNoiseReduced || separation != VoiceSeparation::None || channels != SoundChannels::Unchanged || voice != VoiceEffect::None || ChangesTime();
}

bool QuickCut::ClipSettings::IsEqualized() const
{
	return isEqualized && std::any_of(equalizer.begin(), equalizer.end(), [](float gain) { return std::fabs(gain) > 0.05f; });
}

int QuickCut::GetEqualizerFrequency(int band)
{
	static const int frequencies[equalizerBandCount] = { 31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
	return frequencies[std::max(0, std::min(equalizerBandCount - 1, band))];
}

namespace QuickCut
{
	struct EqualizerPreset
	{
		const wchar_t* name;
		std::array<float, equalizerBandCount> gains;
	};

	static const std::vector<EqualizerPreset>& GetEqualizerPresetList()
	{
		static const std::vector<EqualizerPreset> presets =
		{
			{ L"Flat", {} },
			{ L"More bass", { 6.0f, 6.0f, 5.0f, 2.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f } },
			{ L"Less bass", { -12.0f, -9.0f, -5.0f, -2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f } },
			{ L"More treble", { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f, 4.0f, 6.0f, 6.0f } },
			{ L"Less treble", { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -2.0f, -5.0f, -8.0f, -10.0f } },
			{ L"Clear speech", { -12.0f, -9.0f, -3.0f, -2.0f, 0.0f, 1.5f, 3.5f, 4.0f, 2.0f, 0.0f } },
			{ L"Warm voice", { -6.0f, -2.0f, 3.0f, 3.0f, 1.0f, 0.0f, 0.0f, -1.0f, -2.0f, -3.0f } },
			{ L"Music", { 4.0f, 3.5f, 2.0f, 0.0f, -1.5f, -1.5f, 0.0f, 2.0f, 3.5f, 4.0f } },
			{ L"Room for a voice", { 0.0f, 0.0f, 0.0f, -2.0f, -4.0f, -5.0f, -5.0f, -4.0f, -1.0f, 0.0f } },
		};
		return presets;
	}
}

std::vector<const wchar_t*> QuickCut::GetEqualizerPresets()
{
	std::vector<const wchar_t*> names;
	for (const EqualizerPreset& preset : GetEqualizerPresetList())
		names.push_back(preset.name);
	return names;
}

std::array<float, QuickCut::equalizerBandCount> QuickCut::GetEqualizerPreset(int index)
{
	const std::vector<EqualizerPreset>& presets = GetEqualizerPresetList();
	return presets[(size_t)std::max(0, std::min((int)presets.size() - 1, index))].gains;
}

bool QuickCut::MaskSettings::IsUsed() const
{
	return shape != MaskShape::None && (shape != MaskShape::Brush || (strokes != nullptr && strokes->empty() == false));
}

void QuickCut::PaintBrushStrokes(Gdiplus::Graphics& graphics, const std::vector<BrushStroke>& strokes, float width, float height)
{
	for (const BrushStroke& stroke : strokes)
	{
		if (stroke.points.empty())
			continue;

		BYTE tone = stroke.isErasing ? 0 : 255;
		float size = std::max(1.0f, stroke.size * height);
		std::vector<Gdiplus::PointF> points;
		for (const std::pair<float, float>& point : stroke.points)
			points.push_back(Gdiplus::PointF((point.first - 0.5f) * width, (point.second - 0.5f) * height));

		/* A line without a length wouldn't be drawn at all. */
		Gdiplus::SolidBrush brush(Gdiplus::Color(255, tone, tone, tone));
		graphics.FillEllipse(&brush, points.front().X - size * 0.5f, points.front().Y - size * 0.5f, size, size);
		if (points.size() < 2)
			continue;

		Gdiplus::Pen pen(Gdiplus::Color(255, tone, tone, tone), size);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);

		/* One after the other, so there's a round end at every point and never a sharp corner. */
		for (size_t i = 0; i + 1 < points.size(); i++)
		{
			if (std::hypot(points[i + 1].X - points[i].X, points[i + 1].Y - points[i].Y) > 0.01f)
				graphics.DrawLine(&pen, points[i], points[i + 1]);
		}
	}
}

void QuickCut::ClipSettings::TakeChanges(const ClipSettings& before, const ClipSettings& after, double beforeSeconds, double seconds)
{
	for (int i = 0; i < (int)ClipProperty::Count; i++)
	{
		ClipProperty property = (ClipProperty)i;
		float value = after.Get(property, beforeSeconds);
		if (before.keyframes.HasTrack(i) != after.keyframes.HasTrack(i))
		{
			if (after.keyframes.HasTrack(i) == false)
				keyframes.RemoveTrack(i);
			else if (keyframes.HasKeyframe(i, seconds) == false)
				ToggleKeyframe(property, seconds);
			Set(property, seconds, value);
		}
		else if (before.Get(property, beforeSeconds) != value)
			Set(property, seconds, value);
	}
	for (int i = 0; i < 4; i++)
	{
		if (before.crop[i] != after.crop[i])
			crop[i] = after.crop[i];
		if (before.curves[i] != after.curves[i])
			curves[i] = after.curves[i];
	}
	for (size_t i = 0; i < equalizer.size(); i++)
	{
		if (before.equalizer[i] != after.equalizer[i])
			equalizer[i] = after.equalizer[i];
	}
	for (int i = 0; i < 3; i++)
	{
		if (before.animations[i] != after.animations[i])
			animations[i] = after.animations[i];
		if (before.animationSeconds[i] != after.animationSeconds[i])
			animationSeconds[i] = after.animationSeconds[i];
	}
	auto takeMask = [](MaskSettings& mask, const MaskSettings& old, const MaskSettings& changed)
	{
		if (old.shape != changed.shape)
			mask.shape = changed.shape;
		if (old.isInverted != changed.isInverted)
			mask.isInverted = changed.isInverted;
		if (old.text != changed.text)
			mask.text = changed.text;
		if (old.strokes != changed.strokes)
			mask.strokes = changed.strokes;
	};
	takeMask(mask, before.mask, after.mask);
	takeMask(colorMask, before.colorMask, after.colorMask);

	auto take = [&](auto member)
	{
		if ((before.*member == after.*member) == false)
			this->*member = after.*member;
	};
	take(&ClipSettings::isDisabled);
	take(&ClipSettings::isMirrored);
	take(&ClipSettings::isScaleUniform);
	take(&ClipSettings::isBlended);
	take(&ClipSettings::blendMode);
	take(&ClipSettings::background);
	take(&ClipSettings::backgroundColor);
	take(&ClipSettings::stabilization);
	take(&ClipSettings::isMotionBlurred);
	take(&ClipSettings::motionBlur);
	take(&ClipSettings::isDenoised);
	take(&ClipSettings::upscaler);
	take(&ClipSettings::upscaleInput);
	take(&ClipSettings::upscaleModel);
	take(&ClipSettings::sharpener);
	take(&ClipSettings::upscaleSharpness);
	take(&ClipSettings::areFramesGenerated);
	take(&ClipSettings::isDeflickered);
	take(&ClipSettings::isKeyed);
	take(&ClipSettings::keyColor);
	take(&ClipSettings::isMasked);
	take(&ClipSettings::isRetouched);
	take(&ClipSettings::isSoundChanged);
	take(&ClipSettings::fadeInSeconds);
	take(&ClipSettings::fadeOutSeconds);
	take(&ClipSettings::isDucked);
	take(&ClipSettings::duckDecibels);
	take(&ClipSettings::isEqualized);
	take(&ClipSettings::isNormalized);
	take(&ClipSettings::isVoiceEnhanced);
	take(&ClipSettings::isNoiseReduced);
	take(&ClipSettings::separation);
	take(&ClipSettings::channels);
	take(&ClipSettings::voice);
	take(&ClipSettings::speed);
	take(&ClipSettings::isPitchChanged);
	take(&ClipSettings::speedCurve);
	take(&ClipSettings::speedPoints);
	take(&ClipSettings::slowMotion);
	take(&ClipSettings::isLutUsed);
	take(&ClipSettings::lut);
	take(&ClipSettings::isSkinProtected);
	take(&ClipSettings::isAdjusted);
	take(&ClipSettings::isHslUsed);
	take(&ClipSettings::areCurvesUsed);
	take(&ClipSettings::isColorMasked);
}

void QuickCut::ClipSettings::CopyColors(const ClipSettings& source)
{
	for (int i = (int)ClipProperty::LutStrength; i < (int)ClipProperty::Count; i++)
	{
		keyframes.RemoveTrack(i);
		values[(size_t)i] = source.values[(size_t)i];
		const std::vector<Keyframe>* track = source.keyframes.GetTrack(i);
		if (track == nullptr)
			continue;

		for (const Keyframe& keyframe : *track)
		{
			keyframes.Set(i, keyframe.seconds, keyframe.value);
			keyframes.SetEasing(i, keyframe.seconds, keyframe.easing, keyframe.curve);
		}
	}

	isLutUsed = source.isLutUsed;
	lut = source.lut;
	isSkinProtected = source.isSkinProtected;
	isAdjusted = source.isAdjusted;
	isHslUsed = source.isHslUsed;
	areCurvesUsed = source.areCurvesUsed;
	for (int i = 0; i < 4; i++)
		curves[i] = source.curves[i];
	isColorMasked = source.isColorMasked;
	colorMask = source.colorMask;
}




float QuickCut::SpeedFromScale(float scale)
{
	return std::pow(10.0f, (Clamp01(scale) - 0.5f) * 2.0f);
}

float QuickCut::ScaleFromSpeed(float speed)
{
	return Clamp01(0.5f + std::log10(std::max(0.1f, std::min(10.0f, speed))) * 0.5f);
}

QuickCut::CurvePoints QuickCut::GetSpeedCurvePoints(SpeedCurve curve)
{
	float slow = ScaleFromSpeed(0.4f);
	float normal = ScaleFromSpeed(1.0f);
	float fast = ScaleFromSpeed(3.0f);
	switch (curve)
	{
		case SpeedCurve::Montage: return { { 0.0f, normal }, { 0.18f, normal }, { 0.42f, ScaleFromSpeed(5.0f) }, { 0.66f, ScaleFromSpeed(0.3f) }, { 0.82f, normal }, { 1.0f, normal } };
		case SpeedCurve::Hero: return { { 0.0f, normal }, { 0.3f, fast }, { 0.42f, slow }, { 0.58f, slow }, { 0.7f, fast }, { 1.0f, normal } };
		case SpeedCurve::Bullet: return { { 0.0f, fast }, { 0.32f, fast }, { 0.45f, slow }, { 0.55f, slow }, { 0.68f, fast }, { 1.0f, fast } };
		case SpeedCurve::JumpCut: return { { 0.0f, slow }, { 0.35f, slow }, { 0.5f, ScaleFromSpeed(5.0f) }, { 0.65f, slow }, { 1.0f, slow } };
		case SpeedCurve::FlashIn: return { { 0.0f, ScaleFromSpeed(4.0f) }, { 0.35f, ScaleFromSpeed(4.0f) }, { 0.65f, normal }, { 1.0f, normal } };
		case SpeedCurve::FlashOut: return { { 0.0f, normal }, { 0.35f, normal }, { 0.65f, ScaleFromSpeed(4.0f) }, { 1.0f, ScaleFromSpeed(4.0f) } };
		case SpeedCurve::Velocity: return { { 0.0f, fast }, { 0.18f, slow }, { 0.32f, slow }, { 0.38f, fast }, { 0.56f, slow }, { 0.7f, slow }, { 0.76f, fast }, { 1.0f, slow } };
		case SpeedCurve::BeatDrop: return { { 0.0f, slow }, { 0.45f, slow }, { 0.5f, ScaleFromSpeed(5.0f) }, { 0.64f, ScaleFromSpeed(5.0f) }, { 0.72f, normal }, { 1.0f, normal } };
		case SpeedCurve::DoubleHit: return { { 0.0f, normal }, { 0.28f, normal }, { 0.36f, ScaleFromSpeed(5.0f) }, { 0.46f, ScaleFromSpeed(0.3f) }, { 0.56f, normal }, { 0.66f, ScaleFromSpeed(5.0f) }, { 0.76f, ScaleFromSpeed(0.3f) }, { 1.0f, normal } };
		case SpeedCurve::SlowFinish: return { { 0.0f, fast }, { 0.5f, fast }, { 0.62f, slow }, { 1.0f, ScaleFromSpeed(0.3f) } };
		default: return { { 0.0f, normal }, { 0.25f, normal }, { 0.5f, normal }, { 0.75f, normal }, { 1.0f, normal } };
	}
}

/* Cubic pieces that never swing over their points, like the curves of FFmpeg. */
float QuickCut::GetCurveValue(const CurvePoints& points, float x)
{
	if (points.empty())
		return x;
	if (points.size() == 1 || x <= points.front().first)
		return points.front().second;
	if (x >= points.back().first)
		return points.back().second;

	size_t index = 0;
	while (index + 2 < points.size() && x > points[index + 1].first)
		index++;

	auto slope = [&points](size_t i) { return (points[i + 1].second - points[i].second) / std::max(0.0001f, points[i + 1].first - points[i].first); };
	auto tangent = [&points, &slope](size_t i)
	{
		if (i == 0)
			return slope(0);
		if (i + 1 == points.size())
			return slope(i - 1);

		float before = slope(i - 1);
		float after = slope(i);
		return before * after <= 0.0f ? 0.0f : 2.0f * before * after / (before + after);
	};

	float width = std::max(0.0001f, points[index + 1].first - points[index].first);
	float t = (x - points[index].first) / width;
	float t2 = t * t;
	float t3 = t2 * t;
	return (2.0f * t3 - 3.0f * t2 + 1.0f) * points[index].second + (t3 - 2.0f * t2 + t) * width * tangent(index) + (3.0f * t2 - 2.0f * t3) * points[index + 1].second + (t3 - t2) * width * tangent(index + 1);
}




QuickCut::ClipTimeMap::ClipTimeMap(const ClipSettings& settings, double sourceSeconds) : sourceSeconds(std::max(0.0, sourceSeconds)), speed(std::max(0.1f, std::min(10.0f, settings.speed)))
{
	if (settings.speedCurve == SpeedCurve::None)
	{
		durationSeconds = this->sourceSeconds / speed;
		return;
	}

	const int count = 512;
	CurvePoints points = settings.speedPoints.empty() ? GetSpeedCurvePoints(settings.speedCurve) : settings.speedPoints;
	double part = this->sourceSeconds / count;
	localTimes.push_back(0.0);
	for (int i = 0; i < count; i++)
		localTimes.push_back(localTimes.back() + part / SpeedFromScale(GetCurveValue(points, (i + 0.5f) / count)));
	durationSeconds = localTimes.back();
}

double QuickCut::ClipTimeMap::GetDuration() const
{
	return durationSeconds;
}

bool QuickCut::ClipTimeMap::HasCurve() const
{
	return localTimes.empty() == false;
}

float QuickCut::ClipTimeMap::GetSpeed() const
{
	return speed;
}

double QuickCut::ClipTimeMap::ToSource(double localSeconds) const
{
	localSeconds = std::max(0.0, localSeconds);
	if (localTimes.empty())
		return localSeconds * speed;
	if (localSeconds >= localTimes.back())
		return sourceSeconds;

	size_t index = (size_t)(std::upper_bound(localTimes.begin(), localTimes.end(), localSeconds) - localTimes.begin()) - 1;
	double width = std::max(0.0000001, localTimes[index + 1] - localTimes[index]);
	return (index + (localSeconds - localTimes[index]) / width) * sourceSeconds / (localTimes.size() - 1);
}

double QuickCut::ClipTimeMap::ToLocal(double seconds) const
{
	seconds = std::max(0.0, seconds);
	if (localTimes.empty())
		return seconds / speed;

	double position = std::min((double)localTimes.size() - 1.0, seconds / std::max(0.0001, sourceSeconds) * (localTimes.size() - 1));
	size_t index = std::min(localTimes.size() - 2, (size_t)position);
	return localTimes[index] + (localTimes[index + 1] - localTimes[index]) * (position - index);
}

double QuickCut::GetShutterSeconds(const ClipSettings& settings)
{
	return settings.isMotionBlurred ? std::max(0.0f, std::min(100.0f, settings.motionBlur)) / 100.0 / 30.0 : 0.0;
}

/* A fast clip has more pictures than the video shows. Those that pass while the shutter is open are mixed, as a camera does it. */
static std::wstring BuildShutterFilter(const QuickCut::ClipSettings& settings, double speed)
{
	if (speed < 1.05)
		return L"";

	int rate = (int)std::min(480.0, 60.0 * std::ceil(speed));
	int count = (int)std::lround(rate * QuickCut::GetShutterSeconds(settings));
	if (count < 2)
		return L"";
	return L",fps=" + std::to_wstring(rate) + L",tmix=frames=" + std::to_wstring(count) + L",setpts='max(0,PTS-" + std::to_wstring((count - 1) / 2) + L"/" + std::to_wstring(rate) + L"/TB)'";
}

std::wstring QuickCut::BuildClipTimeFilter(const ClipSettings& settings, double sourceSeconds, double localSeconds)
{
	if (settings.ChangesTime() == false)
		return L"";

	ClipTimeMap map(settings, sourceSeconds);
	if (map.HasCurve() == false)
		return L"setpts=PTS/" + Number(map.GetSpeed()) + BuildShutterFilter(settings, map.GetSpeed());

	const int count = 64;
	double start = map.ToSource(localSeconds);
	std::vector<std::pair<double, double>> points;
	for (int i = 0; i <= count; i++)
	{
		double source = (sourceSeconds - start) * i / count;
		points.push_back({ source, map.ToLocal(start + source) - localSeconds });
	}
	double fastest = 0.0;
	for (size_t i = 1; i < points.size(); i++)
		fastest = std::max(fastest, (points[i].first - points[i - 1].first) / std::max(0.0001, points[i].second - points[i - 1].second));
	return L"setpts='max(0," + BuildLines(points, 0, points.size() - 1, L"T") + L")/TB'" + BuildShutterFilter(settings, fastest);
}




std::wstring QuickCut::BuildClipSoundFilter(const ClipSettings& settings, double sourceSeconds, double durationSeconds, double localSeconds, const LevelPoints& levels, bool isWithVolume)
{
	if (settings.ChangesSound() == false && (levels.empty() || isWithVolume == false))
		return L"";

	std::wstring chain = L"aresample=48000,aformat=sample_fmts=fltp:channel_layouts=stereo";
	auto add = [&chain](const std::wstring& filter) { chain += L"," + filter; };
	auto shiftPitch = [&add](double factor) { add(L"asetrate=" + std::to_wstring((int)std::lround(48000.0 * factor)) + L",aresample=48000,atempo=" + Number(1.0 / factor)); };

	switch (settings.channels)
	{
		case SoundChannels::LeftToBoth: add(L"pan=stereo|c0=c0|c1=c0"); break;
		case SoundChannels::RightToBoth: add(L"pan=stereo|c0=c1|c1=c1"); break;
		case SoundChannels::Mono: add(L"pan=stereo|c0=0.5*c0+0.5*c1|c1=0.5*c0+0.5*c1"); break;
		case SoundChannels::Swapped: add(L"pan=stereo|c0=c1|c1=c0"); break;
		default: break;
	}

	/* A voice is nearly always in the middle, so both sides have the same of it. */
	if (settings.separation == VoiceSeparation::KeepVoice)
		add(L"dialoguenhance=original=0:enhance=1:voice=4,pan=stereo|c0=c2|c1=c2,highpass=f=90,lowpass=f=9000");
	else if (settings.separation == VoiceSeparation::RemoveVoice)
		add(L"pan=stereo|c0=0.8*c0-0.8*c1|c1=0.8*c1-0.8*c0");

	if (settings.isNoiseReduced)
		add(L"highpass=f=60,afftdn=nr=18:nf=-38:tn=1");
	if (settings.isVoiceEnhanced)
		add(L"highpass=f=85,equalizer=f=250:t=q:w=1:g=-2.5,equalizer=f=3200:t=q:w=1.2:g=4,acompressor=threshold=0.1:ratio=3:attack=10:release=150:makeup=1.8");
	if (settings.IsEqualized())
	{
		for (int i = 0; i < equalizerBandCount; i++)
		{
			float gain = settings.equalizer[(size_t)i];
			if (std::fabs(gain) > 0.05f)
				add(L"equalizer=f=" + std::to_wstring(GetEqualizerFrequency(i)) + L":t=o:w=1:g=" + Number(gain));
		}

		/* What gets louder may not be cut off at the top. */
		if (std::any_of(settings.equalizer.begin(), settings.equalizer.end(), [](float gain) { return gain > 0.05f; }))
			add(L"alimiter=limit=0.97:level=false");
	}

	switch (settings.voice)
	{
		case VoiceEffect::High: shiftPitch(1.25); break;
		case VoiceEffect::Low: shiftPitch(0.8); break;
		case VoiceEffect::Chipmunk: shiftPitch(1.65); break;
		case VoiceEffect::Monster: shiftPitch(0.6); add(L"aecho=0.8:0.6:25:0.4"); break;
		case VoiceEffect::Robot: add(L"afftfilt=real='hypot(re,im)*sin(0)':imag='hypot(re,im)*cos(0)':win_size=512:overlap=0.75"); break;
		case VoiceEffect::Telephone: add(L"highpass=f=420,lowpass=f=3000,acompressor=threshold=0.08:ratio=6:makeup=2"); break;
		case VoiceEffect::Megaphone: add(L"highpass=f=600,lowpass=f=4000,acrusher=level_in=2:level_out=0.7:bits=8:mode=log:aa=1,aecho=0.8:0.5:18:0.3"); break;
		case VoiceEffect::Echo: add(L"aecho=0.8:0.85:300|600:0.4|0.2"); break;
		case VoiceEffect::Hall: add(L"aecho=0.8:0.8:43|79|131|197:0.35|0.28|0.2|0.14"); break;
		case VoiceEffect::Underwater: add(L"lowpass=f=480,vibrato=f=3:d=0.35,volume=1.6"); break;
		case VoiceEffect::Vibrato: add(L"vibrato=f=6.5:d=0.6"); break;
		default: break;
	}


	ClipTimeMap map(settings, sourceSeconds);
	if (map.HasCurve())
	{
		/* The sound is cut into pieces with a tempo of their own, so it can't drift away from the picture. Every graph needs other names for them. */
		static std::atomic<int> counter{ 0 };
		std::wstring name = L"tempo" + std::to_wstring(++counter) + L"x";
		const int count = 24;
		double start = map.ToSource(localSeconds);
		std::wstring inputs;
		std::wstring outputs;
		std::wstring pieces;
		for (int i = 0; i < count; i++)
		{
			std::wstring number = std::to_wstring(i);
			double from = start + (sourceSeconds - start) * i / count;
			double to = start + (sourceSeconds - start) * (i + 1) / count;
			double length = std::max(0.0001, map.ToLocal(to) - map.ToLocal(from));
			double tempo = (to - from) / length;
			inputs += L"[" + name + number + L"]";
			outputs += L"[" + name + L"o" + number + L"]";
			pieces += L"[" + name + number + L"]atrim=start=" + Number(from - start) + L":end=" + Number(to - start) + L",asetpts=PTS-STARTPTS";
			for (; tempo < 0.5; tempo *= 2.0)
				pieces += L",atempo=0.5";
			pieces += L",atempo=" + Number(tempo) + L",apad=whole_dur=" + Number(length) + L",atrim=duration=" + Number(length) + L"[" + name + L"o" + number + L"];";
		}
		add(L"asplit=" + std::to_wstring(count) + inputs + L";" + pieces + outputs + L"concat=n=" + std::to_wstring(count) + L":v=0:a=1");
	}
	else if (settings.ChangesTime())
	{
		double speed = map.GetSpeed();
		if (settings.isPitchChanged)
			add(L"asetrate=" + std::to_wstring((int)std::lround(48000.0 * speed)) + L",aresample=48000");
		else
		{
			for (; speed < 0.5; speed *= 2.0)
				add(L"atempo=0.5");
			add(L"atempo=" + Number(speed));
		}
	}

	if (settings.isNormalized)
		add(L"loudnorm=I=-14:TP=-1:LRA=11,aresample=48000");
	if (isWithVolume == false)
		return chain;

	LevelPoints gains = GetClipLevels(settings, durationSeconds, levels);
	if (std::all_of(gains.begin(), gains.end(), [&gains](const std::pair<double, double>& point) { return point.second == gains.front().second; }))
	{
		if (std::fabs(gains.front().second - 1.0) > 0.00001)
			add(L"volume=" + Number(gains.front().second));
		return chain;
	}
	add(L"asetnsamples=n=480:p=0,volume='max(0," + BuildLines(gains, 0, gains.size() - 1, L"min(t+" + Number(localSeconds) + L"," + Number(durationSeconds) + L")") + L")':eval=frame");
	return chain;
}

QuickCut::LevelPoints QuickCut::GetClipLevels(const ClipSettings& settings, double durationSeconds, const LevelPoints& levels)
{
	const std::vector<Keyframe>* track = settings.isSoundChanged ? settings.keyframes.GetTrack((int)ClipProperty::Volume) : nullptr;
	double fadeIn = settings.isSoundChanged ? std::min((double)settings.fadeInSeconds, durationSeconds) : 0.0;
	double fadeOut = settings.isSoundChanged ? std::min((double)settings.fadeOutSeconds, durationSeconds) : 0.0;

	std::vector<double> times = { 0.0, durationSeconds };
	auto divide = [&times](double from, double to)
	{
		const int count = 12;
		for (int i = 0; i <= count; i++)
			times.push_back(from + (to - from) * i / count);
	};
	if (fadeIn > 0.01)
		divide(0.0, fadeIn);
	if (fadeOut > 0.01)
		divide(durationSeconds - fadeOut, durationSeconds);
	for (size_t i = 0; track != nullptr && i + 1 < track->size(); i++)
	{
		if ((*track)[i].easing == KeyframeEasing::Hold)
			times.insert(times.end(), { (*track)[i].seconds, (*track)[i + 1].seconds - 0.002, (*track)[i + 1].seconds });
		else
			divide((*track)[i].seconds, (*track)[i + 1].seconds);
	}
	for (const std::pair<double, double>& level : levels)
		times.push_back(level.first);
	std::sort(times.begin(), times.end());

	LevelPoints gains;
	for (double time : times)
	{
		if (time < 0.0 || time > durationSeconds || (gains.empty() == false && time - gains.back().first < 0.001))
			continue;

		double gain = settings.isSoundChanged ? ToGain(settings.Get(ClipProperty::Volume, time)) : 1.0f;
		if (fadeIn > 0.01 && time < fadeIn)
			gain *= std::sin((float)(time / fadeIn) * pi * 0.5f);
		if (fadeOut > 0.01 && time > durationSeconds - fadeOut)
			gain *= std::sin((float)((durationSeconds - time) / fadeOut) * pi * 0.5f);
		gains.push_back({ time, gain * GetLevelAt(levels, time) });
	}
	if (gains.size() < 2)
		gains.push_back({ durationSeconds + 1.0, gains.empty() ? 1.0 : gains.back().second });
	return gains;
}

float QuickCut::GetLevelAt(const LevelPoints& points, double seconds)
{
	if (points.empty())
		return 1.0f;

	auto next = std::upper_bound(points.begin(), points.end(), seconds, [](double time, const std::pair<double, double>& point) { return time < point.first; });
	if (next == points.begin())
		return (float)points.front().second;
	if (next == points.end())
		return (float)points.back().second;

	auto before = next - 1;
	double part = (seconds - before->first) / std::max(0.000001, next->first - before->first);
	return (float)(before->second + (next->second - before->second) * part);
}




/*
	The picture first fits into the canvas, then come its own values, what holds it still or follows an object, and the animation.
*/
QuickCut::ClipPlacement QuickCut::GetClipPlacement(const ClipSettings& settings, double localSeconds, double seconds, double durationSeconds, float pictureAspect, float canvasAspect, bool hasAnimation)
{
	ClipPlacement placement;
	if (pictureAspect >= canvasAspect)
		placement.height = canvasAspect / pictureAspect;
	else
		placement.width = pictureAspect / canvasAspect;
	float scaleX = settings.Get(ClipProperty::ScaleX, localSeconds) / 100.0f;
	float scaleY = settings.Get(ClipProperty::ScaleY, localSeconds) / 100.0f;
	float shiftX = 0.0f; // Parts of the picture, before it turns.
	float shiftY = 0.0f;
	float rotation = settings.Get(ClipProperty::Rotation, localSeconds);

	if (settings.isStabilized && settings.motion != nullptr && settings.smoothMotion != nullptr)
	{
		static const float rooms[3] = { 0.06f, 0.1f, 0.16f };
		float room = rooms[std::max(0, std::min(2, settings.stabilization))];
		MotionSample shaken = settings.motion->GetSample(seconds);
		MotionSample smooth = settings.smoothMotion->GetSample(seconds);
		float limit = room * 0.5f;
		shiftX += std::max(-limit, std::min(limit, smooth.x - shaken.x));
		shiftY += std::max(-limit, std::min(limit, smooth.y - shaken.y));
		rotation += std::max(-3.0f, std::min(3.0f, smooth.rotation - shaken.rotation));
		scaleX *= 1.0f + room * 1.3f;
		scaleY *= 1.0f + room * 1.3f;
	}

	if (settings.isTracked && settings.track != nullptr)
	{
		/* The object comes as close to the middle as the edges of the picture allow. */
		float zoom = std::max(1.0f, settings.trackZoom);
		float limit = (1.0f - 1.0f / zoom) * 0.5f;
		MotionSample object = settings.track->GetSample(seconds);
		shiftX += std::max(-limit, std::min(limit, 0.5f - object.x));
		shiftY += std::max(-limit, std::min(limit, 0.5f - object.y));
		scaleX *= zoom;
		scaleY *= zoom;
	}

	placement.centerX += settings.Get(ClipProperty::PositionX, localSeconds) / 100.0f;
	placement.centerY += settings.Get(ClipProperty::PositionY, localSeconds) / 100.0f;
	if (hasAnimation)
	{
		AnimationState animation = GetAnimationState(settings, localSeconds, durationSeconds);
		scaleX *= animation.scaleX;
		scaleY *= animation.scaleY;
		placement.centerX += animation.x;
		placement.centerY += animation.y;
		rotation += animation.rotation;
	}

	placement.width *= scaleX;
	placement.height *= scaleY;
	placement.rotation = rotation;

	/* The shift turns with the picture. */
	float angle = rotation * pi / 180.0f;
	float x = shiftX * placement.width * canvasAspect;
	float y = shiftY * placement.height;
	placement.centerX += (x * std::cos(angle) - y * std::sin(angle)) / canvasAspect;
	placement.centerY += x * std::sin(angle) + y * std::cos(angle);
	return placement;
}




const wchar_t* QuickCut::GetBlendModeName(BlendMode mode)
{
	static const wchar_t* const names[(int)BlendMode::Count] = { L"Normal", L"Darken", L"Multiply", L"Color burn", L"Lighten", L"Screen", L"Color dodge", L"Overlay", L"Soft light", L"Hard light", L"Difference" };
	return names[(int)mode];
}

const wchar_t* QuickCut::GetClipBackgroundName(ClipBackground background)
{
	static const wchar_t* const names[(int)ClipBackground::Count] = { L"None", L"Blurred picture", L"Color" };
	return names[(int)background];
}

const wchar_t* QuickCut::GetMaskShapeName(MaskShape shape)
{
	static const wchar_t* const names[(int)MaskShape::Count] = { L"None", L"Half", L"Filmstrip", L"Circle", L"Rectangle", L"Star", L"Heart", L"Text", L"Brush" };
	return names[(int)shape];
}

const wchar_t* QuickCut::GetVoiceEffectName(VoiceEffect effect)
{
	static const wchar_t* const names[(int)VoiceEffect::Count] = { L"None", L"High pitch", L"Low pitch", L"Chipmunk", L"Monster", L"Robot", L"Telephone", L"Megaphone", L"Echo", L"Hall", L"Underwater", L"Vibrato" };
	return names[(int)effect];
}

const wchar_t* QuickCut::GetVoiceSeparationName(VoiceSeparation separation)
{
	static const wchar_t* const names[(int)VoiceSeparation::Count] = { L"Everything", L"Only the voice", L"Without the voice" };
	return names[(int)separation];
}

const wchar_t* QuickCut::GetSoundChannelsName(SoundChannels channels)
{
	static const wchar_t* const names[(int)SoundChannels::Count] = { L"Unchanged", L"Left on both sides", L"Right on both sides", L"Mono", L"Swapped" };
	return names[(int)channels];
}

const wchar_t* QuickCut::GetSpeedCurveName(SpeedCurve curve)
{
	static const wchar_t* const names[(int)SpeedCurve::Count] = { L"None", L"Custom", L"Montage", L"Hero", L"Bullet", L"Jump cut", L"Flash in", L"Flash out", L"Velocity", L"Beat drop", L"Double hit", L"Slow finish" };
	return names[(int)curve];
}

const wchar_t* QuickCut::GetSlowMotionName(SlowMotion mode)
{
	static const wchar_t* const names[(int)SlowMotion::Count] = { L"Repeat frames", L"Blend frames", L"Optical flow (slow export)" };
	return names[(int)mode];
}




namespace QuickCut
{
	static std::wstring GetPresetFolder()
	{
		wchar_t folder[MAX_PATH] = {};
		if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, folder)))
			return L"";

		std::wstring path = std::wstring(folder) + L"\\QuickCut";
		CreateDirectoryW(path.c_str(), nullptr);
		path += L"\\Presets";
		CreateDirectoryW(path.c_str(), nullptr);
		return path + L"\\";
	}
}

std::vector<std::wstring> QuickCut::GetColorPresets()
{
	std::vector<std::wstring> names;
	WIN32_FIND_DATAW found = {};
	HANDLE search = FindFirstFileW((GetPresetFolder() + L"*.txt").c_str(), &found);
	if (search == INVALID_HANDLE_VALUE)
		return names;

	do
	{
		std::wstring name = found.cFileName;
		names.push_back(name.substr(0, name.size() - 4));
	}
	while (FindNextFileW(search, &found));
	FindClose(search);
	std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() != b.size() ? a.size() < b.size() : a < b; });
	return names;
}

/* Returns the name of the new preset, or nothing when it couldn't be written. Files can be renamed in the folder to give presets other names. */
std::wstring QuickCut::SaveColorPreset(const ClipSettings& settings)
{
	std::string text;
	auto addNumber = [&text](float value) { char buffer[32] = {}; snprintf(buffer, 32, " %.5f", value); text += buffer; };
	text = "values";
	for (int i = (int)ClipProperty::LutStrength; i < (int)ClipProperty::Count; i++)
		addNumber(settings.values[(size_t)i]);
	for (int i = 0; i < 4; i++)
	{
		text += "\ncurve" + std::to_string(i);
		for (const std::pair<float, float>& point : settings.curves[i])
		{
			addNumber(point.first);
			addNumber(point.second);
		}
	}
	text += "\nmask " + std::to_string(settings.colorMask.shape == MaskShape::Brush ? 0 : (int)settings.colorMask.shape) + " " + std::to_string(settings.colorMask.isInverted ? 1 : 0);
	text += "\nskin " + std::to_string(settings.isSkinProtected ? 1 : 0);
	if (settings.lut != nullptr)
	{
		char path[MAX_PATH * 4] = {};
		WideCharToMultiByte(CP_UTF8, 0, settings.lut->path.c_str(), -1, path, sizeof(path), nullptr, nullptr);
		text += std::string("\nlut ") + path;
	}
	text += "\n";

	for (int i = 1; i < 10000; i++)
	{
		std::wstring name = Tr(L"Preset") + L" " + std::to_wstring(i);
		HANDLE file = CreateFileW((GetPresetFolder() + name + L".txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
		{
			if (GetLastError() == ERROR_FILE_EXISTS)
				continue;
			return L"";
		}

		DWORD written = 0;
		bool isWritten = WriteFile(file, text.data(), (DWORD)text.size(), &written, nullptr) && written == text.size();
		CloseHandle(file);
		return isWritten ? name : L"";
	}

	return L"";
}

bool QuickCut::LoadColorPreset(const std::wstring& name, ClipSettings& settings)
{
	std::string text;
	if (ReadTextFile(GetPresetFolder() + name + L".txt", text, 1024 * 1024) == false)
		return false;

	ClipSettings loaded;
	size_t position = 0;
	while (position < text.size())
	{
		size_t end = std::min(text.find('\n', position), text.size());
		std::string line = text.substr(position, end - position);
		position = end + 1;
		if (line.empty() == false && line.back() == '\r')
			line.pop_back();
		size_t space = line.find(' ');
		if (space == std::string::npos)
			continue;

		std::string key = line.substr(0, space);
		if (key == "lut")
		{
			wchar_t path[MAX_PATH * 2] = {};
			MultiByteToWideChar(CP_UTF8, 0, line.c_str() + space + 1, -1, path, MAX_PATH * 2);
			loaded.lut = LoadColorLut(path);
			continue;
		}

		std::vector<float> numbers;
		const char* cursor = line.c_str() + space;
		while (true)
		{
			char* next = nullptr;
			float number = std::strtof(cursor, &next);
			if (next == cursor)
				break;
			numbers.push_back(number);
			cursor = next;
		}

		if (key == "values")
		{
			for (size_t i = 0; i < numbers.size() && (int)ClipProperty::LutStrength + i < (size_t)ClipProperty::Count; i++)
				loaded.Set((ClipProperty)((int)ClipProperty::LutStrength + (int)i), 0.0, numbers[i]);
		}
		else if (key.compare(0, 5, "curve") == 0 && key.size() == 6 && key[5] >= '0' && key[5] <= '3')
		{
			for (size_t i = 0; i + 1 < numbers.size(); i += 2)
				loaded.curves[key[5] - '0'].push_back({ Clamp01(numbers[i]), Clamp01(numbers[i + 1]) });
		}
		else if (key == "mask" && numbers.size() == 2)
		{
			loaded.colorMask.shape = (MaskShape)std::max(0, std::min((int)MaskShape::Count - 1, (int)numbers[0]));
			loaded.colorMask.isInverted = numbers[1] > 0.5f;
		}
		else if (key == "skin" && numbers.empty() == false)
			loaded.isSkinProtected = numbers[0] > 0.5f;
	}

	settings.CopyColors(loaded);
	return true;
}
