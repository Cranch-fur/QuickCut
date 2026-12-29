#include "TimelineItems.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <sstream>

#include "TextRenderer.h"






double QuickCut::TimelineItem::GetEndSeconds() const
{
	return startSeconds + durationSeconds;
}

bool QuickCut::TimelineItem::IsVisual() const
{
	return kind != TimelineItemKind::Sound;
}

bool QuickCut::TimelineItem::HasSound() const
{
	return asset != nullptr && (kind == TimelineItemKind::Sound || (kind == TimelineItemKind::Clip && asset->info.mediaType == MediaType::Video && asset->info.hasAudio));
}

bool QuickCut::TimelineItem::HasSettings() const
{
	return kind == TimelineItemKind::Sound || kind == TimelineItemKind::Clip || kind == TimelineItemKind::Adjustment;
}

double QuickCut::TimelineItem::GetLongestDuration() const
{
	if (asset == nullptr || asset->info.mediaType == MediaType::Image)
		return 36000.0;

	return std::max(0.1, (asset->info.durationSeconds - sourceStart) / std::max(0.1f, settings.speed));
}

bool QuickCut::TimelineItem::IsActiveAt(double seconds) const
{
	return seconds >= startSeconds - 0.0005 && seconds < GetEndSeconds() - 0.0005;
}

namespace QuickCut
{
	/* The number a property stands for, nullptr for the parts of a color. */
	static const float* FindValue(const TimelineItem& item, ItemProperty property)
	{
		const TextSettings& settings = item.textSettings;
		switch (property)
		{
			case ItemProperty::Size: return &item.size;
			case ItemProperty::Horizontal: return &item.centerX;
			case ItemProperty::Vertical: return &item.centerY;
			case ItemProperty::Rotation: return &item.rotation;
			case ItemProperty::Opacity: return &item.opacity;
			case ItemProperty::ScaleX: return &settings.scaleX;
			case ItemProperty::ScaleY: return &settings.scaleY;
			case ItemProperty::LetterSpacing: return &settings.letterSpacing;
			case ItemProperty::LineSpacing: return &settings.lineSpacing;
			case ItemProperty::StrokeWidth: return &settings.strokeWidth;
			case ItemProperty::BackgroundOpacity: return &settings.backgroundOpacity;
			case ItemProperty::BackgroundRounding: return &settings.backgroundRounding;
			case ItemProperty::BackgroundHeight: return &settings.backgroundHeight;
			case ItemProperty::BackgroundWidth: return &settings.backgroundWidth;
			case ItemProperty::BackgroundX: return &settings.backgroundX;
			case ItemProperty::BackgroundY: return &settings.backgroundY;
			case ItemProperty::GlowIntensity: return &settings.glowIntensity;
			case ItemProperty::GlowRange: return &settings.glowRange;
			case ItemProperty::GlowX: return &settings.glowX;
			case ItemProperty::GlowY: return &settings.glowY;
			case ItemProperty::ShadowOpacity: return &settings.shadowOpacity;
			case ItemProperty::ShadowBlur: return &settings.shadowBlur;
			case ItemProperty::ShadowDistance: return &settings.shadowDistance;
			case ItemProperty::ShadowAngle: return &settings.shadowAngle;
			case ItemProperty::Curve: return &settings.curve;
			default: return nullptr;
		}
	}

	static const Color& FindColor(const TimelineItem& item, ItemProperty property)
	{
		switch (((int)property - (int)ItemProperty::TextColor) / 3)
		{
			case 0: return item.color;
			case 1: return item.textSettings.strokeColor;
			case 2: return item.textSettings.backgroundColor;
			case 3: return item.textSettings.glowColor;
			default: return item.textSettings.shadowColor;
		}
	}
}

const QuickCut::ItemPropertyInfo& QuickCut::GetItemPropertyInfo(ItemProperty property)
{
	static const ItemPropertyInfo infos[(int)ItemProperty::Count] =
	{
		{ L"size", L"Font size", 2.0f, 90.0f, 15.0f, 1.0f, 0, L"", 166.6667f, 0.0f },
		{ L"horizontal", L"X", -150.0f, 150.0f, 0.0f, 1.0f, 1, L"", 100.0f, -50.0f },
		{ L"vertical", L"Y", -150.0f, 150.0f, 0.0f, 1.0f, 1, L"", 100.0f, -50.0f },
		{ L"rotation", L"Rotation", -3600.0f, 3600.0f, 0.0f, 1.0f, 2, L"°", 1.0f, 0.0f },
		{ L"opacity", L"Opacity", 0.0f, 100.0f, 100.0f, 1.0f, 0, L"%", 100.0f, 0.0f },
		{ L"scaleX", L"Scale", 1.0f, 500.0f, 100.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"scaleY", L"Height", 1.0f, 500.0f, 100.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"letterSpacing", L"Letters", -50.0f, 200.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"lineSpacing", L"Line", -60.0f, 200.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"strokeWidth", L"Thickness", 0.0f, 100.0f, 40.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"boxOpacity", L"Opacity", 0.0f, 100.0f, 100.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"boxRounding", L"Rounded corners", 0.0f, 100.0f, 0.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"boxHeight", L"Height", 0.0f, 100.0f, 14.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"boxWidth", L"Width", 0.0f, 100.0f, 14.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"boxX", L"Offset X", 0.0f, 100.0f, 50.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"boxY", L"Offset Y", 0.0f, 100.0f, 50.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"glowIntensity", L"Intensity", 0.0f, 100.0f, 30.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"glowRange", L"Range", 1.0f, 100.0f, 20.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"glowX", L"Offset X", -100.0f, 100.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"glowY", L"Offset Y", -100.0f, 100.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"shadowOpacity", L"Opacity", 0.0f, 100.0f, 90.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"shadowBlur", L"Blur", 0.0f, 100.0f, 15.0f, 1.0f, 0, L"%", 1.0f, 0.0f },
		{ L"shadowDistance", L"Distance", 0.0f, 100.0f, 5.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"shadowAngle", L"Angle", -180.0f, 180.0f, -45.0f, 1.0f, 0, L"°", 1.0f, 0.0f },
		{ L"curve", L"Strength", -360.0f, 360.0f, 72.0f, 1.0f, 0, L"°", 1.0f, 0.0f },
		{ L"red", L"", 0.0f, 255.0f, 255.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"green", L"", 0.0f, 255.0f, 255.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"blue", L"", 0.0f, 255.0f, 255.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"strokeRed", L"", 0.0f, 255.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"strokeGreen", L"", 0.0f, 255.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"strokeBlue", L"", 0.0f, 255.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"boxRed", L"", 0.0f, 255.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"boxGreen", L"", 0.0f, 255.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"boxBlue", L"", 0.0f, 255.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"glowRed", L"", 0.0f, 255.0f, 255.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"glowGreen", L"", 0.0f, 255.0f, 255.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"glowBlue", L"", 0.0f, 255.0f, 255.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"shadowRed", L"", 0.0f, 255.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"shadowGreen", L"", 0.0f, 255.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
		{ L"shadowBlue", L"", 0.0f, 255.0f, 0.0f, 1.0f, 0, L"", 1.0f, 0.0f },
	};

	return infos[(int)property];
}

float QuickCut::TimelineItem::GetValue(ItemProperty property) const
{
	const float* value = FindValue(*this, property);
	if (value != nullptr)
		return *value;

	const Color& found = FindColor(*this, property);
	int channel = ((int)property - (int)ItemProperty::TextColor) % 3;
	return (float)(channel == 0 ? found.R() : channel == 1 ? found.G() : found.B());
}

void QuickCut::TimelineItem::SetValue(ItemProperty property, float value)
{
	const float* place = FindValue(*this, property);
	if (place != nullptr)
	{
		*const_cast<float*>(place) = value;
		return;
	}

	Color& found = const_cast<Color&>(FindColor(*this, property));
	int channel = ((int)property - (int)ItemProperty::TextColor) % 3;
	BYTE part = (BYTE)std::max(0L, std::min(255L, std::lround(value)));
	found = Color::FromArgb((BYTE)found.A(), channel == 0 ? part : (BYTE)found.R(), channel == 1 ? part : (BYTE)found.G(), channel == 2 ? part : (BYTE)found.B());
}

bool QuickCut::TimelineItem::HasChangingLook() const
{
	return HasSettings() == false && (keyframes.IsEmpty() == false || textSettings.HasAnimation() || textSettings.spokenStyle != SpokenStyle::None || (isTracked && track != nullptr));
}

QuickCut::TimelineItem QuickCut::TimelineItem::At(double seconds) const
{
	TimelineItem result = *this;
	for (int i = 0; i < (int)ItemProperty::Count && keyframes.IsEmpty() == false; i++)
	{
		if (keyframes.HasTrack(i) == false)
			continue;
		const ItemPropertyInfo& info = GetItemPropertyInfo((ItemProperty)i);
		float factor = std::fabs(info.factor) < 0.00001f ? 1.0f : info.factor;
		float ends[2] = { (info.minimum - info.offset) / factor, (info.maximum - info.offset) / factor };
		result.SetValue((ItemProperty)i, keyframes.GetLimitedValue(i, seconds - startSeconds, GetValue((ItemProperty)i), std::min(ends[0], ends[1]), std::max(ends[0], ends[1])));
	}

	result.shownX = 0.0f;
	result.shownY = 0.0f;
	if (isTracked && track != nullptr && track->samples.empty() == false)
	{
		MotionSample sample = track->GetSample(seconds - startSeconds + trackStart);
		result.shownX = sample.x - trackX;
		result.shownY = sample.y - trackY;
	}
	return result;
}

void QuickCut::TimelineItem::SetValuesAt(const TimelineItem& changed, double seconds)
{
	TimelineItem before = At(seconds);
	TimelineItem after = changed;
	KeyframeTracks tracks = after.keyframes;
	TimelineItem plain = *this;
	*this = changed;
	shownX = 0.0f;
	shownY = 0.0f;
	for (int i = 0; i < (int)ItemProperty::Count; i++)
	{
		ItemProperty property = (ItemProperty)i;
		if (tracks.HasTrack(i) == false)
			continue;

		SetValue(property, plain.GetValue(property));
		if (std::fabs(after.GetValue(property) - before.GetValue(property)) > 0.00001f)
			tracks.Set(i, seconds - startSeconds, after.GetValue(property));
	}
	keyframes = tracks;
}

void QuickCut::TimelineItem::ShiftContents(double seconds)
{
	GetKeyframes().Shift(-seconds);
	look.effectKeys.Shift(-seconds);
	trackStart += seconds;
	for (std::pair<float, float>& word : wordTimes)
	{
		word.first -= (float)seconds;
		word.second -= (float)seconds;
	}
}

void QuickCut::TimelineItem::TakeChanges(const TimelineItem& before, const TimelineItem& after, double seconds)
{
	TimelineItem old = before.At(seconds);
	TimelineItem changed = after.At(seconds);
	TimelineItem result = At(seconds);
	result.keyframes = keyframes;
	for (int i = 0; i < (int)ItemProperty::Count; i++)
	{
		ItemProperty property = (ItemProperty)i;
		if (std::fabs(old.GetValue(property) - changed.GetValue(property)) > 0.00001f)
			result.SetValue(property, changed.GetValue(property));
	}
	SetValuesAt(result, seconds);

	auto take = [&](auto member)
	{
		if ((before.textSettings.*member == after.textSettings.*member) == false)
			textSettings.*member = after.textSettings.*member;
	};
	take(&TextSettings::font);
	take(&TextSettings::isBold);
	take(&TextSettings::isItalic);
	take(&TextSettings::isUnderlined);
	take(&TextSettings::letterCase);
	take(&TextSettings::alignment);
	take(&TextSettings::preset);
	take(&TextSettings::isScaleUniform);
	take(&TextSettings::isBlended);
	take(&TextSettings::hasStroke);
	take(&TextSettings::hasBackground);
	take(&TextSettings::backgroundShape);
	take(&TextSettings::hasGlow);
	take(&TextSettings::glowShape);
	take(&TextSettings::hasShadow);
	take(&TextSettings::isCurved);
	take(&TextSettings::bubble);
	take(&TextSettings::bubbleColor);
	take(&TextSettings::effect);
	take(&TextSettings::spokenStyle);
	take(&TextSettings::spokenColor);
	for (int i = 0; i < 3; i++)
	{
		if (before.textSettings.animations[i] != after.textSettings.animations[i])
			textSettings.animations[i] = after.textSettings.animations[i];
		if (before.textSettings.animationSeconds[i] != after.textSettings.animationSeconds[i])
			textSettings.animationSeconds[i] = after.textSettings.animationSeconds[i];
	}
	if (before.settings.isDisabled != after.settings.isDisabled)
		settings.isDisabled = after.settings.isDisabled;
	if (before.hasOwnLook != after.hasOwnLook)
		hasOwnLook = after.hasOwnLook;
}

QuickCut::KeyframeTracks& QuickCut::TimelineItem::GetKeyframes()
{
	return HasSettings() ? settings.keyframes : keyframes;
}

const QuickCut::KeyframeTracks& QuickCut::TimelineItem::GetKeyframes() const
{
	return HasSettings() ? settings.keyframes : keyframes;
}




const std::vector<QuickCut::TextStyleInfo>& QuickCut::GetTextStyles()
{
	const Color none = Color::FromArgb(0, 0, 0, 0);
	const Color white = Color::FromArgb(255, 255, 255, 255);
	const Color black = Color::FromArgb(255, 0, 0, 0);
	const Color shade = Color::FromArgb(150, 0, 0, 0);
	static const std::vector<TextStyleInfo> styles =
	{
		{ L"Plain", L"Segoe UI", false, false, white, none, 0.0f, shade, 0.04f, none, 0.0f, none },
		{ L"Bold", L"Segoe UI", true, false, white, none, 0.0f, shade, 0.05f, none, 0.0f, none },
		{ L"Outline", L"Arial", true, false, white, black, 0.14f, none, 0.0f, none, 0.0f, none },
		{ L"Headline", L"Impact", false, false, Color::FromArgb(255, 255, 214, 10), black, 0.12f, shade, 0.07f, none, 0.0f, none },
		{ L"Label", L"Segoe UI", true, false, white, none, 0.0f, none, 0.0f, Color::FromArgb(220, 0, 0, 0), 0.25f, none },
		{ L"Marker", L"Arial", true, false, black, none, 0.0f, none, 0.0f, Color::FromArgb(255, 255, 221, 51), 0.0f, none },
		{ L"Pill", L"Segoe UI", true, false, white, none, 0.0f, none, 0.0f, Color::FromArgb(255, 232, 62, 88), 1.0f, none },
		{ L"Neon", L"Segoe UI", true, false, white, none, 0.0f, none, 0.0f, none, 0.0f, Color::FromArgb(255, 255, 43, 214) },
		{ L"Ice", L"Segoe UI", true, false, Color::FromArgb(255, 222, 247, 255), Color::FromArgb(255, 32, 120, 190), 0.1f, none, 0.0f, none, 0.0f, Color::FromArgb(255, 80, 190, 255) },
		{ L"Retro", L"Georgia", true, true, Color::FromArgb(255, 255, 236, 200), none, 0.0f, Color::FromArgb(255, 214, 74, 43), 0.09f, none, 0.0f, none },
		{ L"Typewriter", L"Courier New", true, false, Color::FromArgb(255, 30, 30, 30), none, 0.0f, none, 0.0f, Color::FromArgb(235, 245, 240, 225), 0.0f, none },
		{ L"Handwriting", L"Comic Sans MS", false, true, white, Color::FromArgb(255, 60, 60, 90), 0.08f, none, 0.0f, none, 0.0f, none },
	};

	return styles;
}

void QuickCut::ApplyTextStyle(TimelineItem& item, int index)
{
	const TextStyleInfo& style = GetTextStyles()[(size_t)std::max(0, std::min((int)GetTextStyles().size() - 1, index))];
	TextSettings plain;
	TextSettings& settings = item.textSettings;
	auto withoutAlpha = [](Color color) { return Color::FromArgb(255, (BYTE)color.R(), (BYTE)color.G(), (BYTE)color.B()); };
	item.color = style.color;
	settings.font = style.fontFamily;
	settings.isBold = style.isBold;
	settings.isItalic = style.isItalic;
	settings.preset = -1;
	settings.effect = 0;
	settings.bubble = 0;

	settings.hasStroke = style.outlineWidth > 0.0f;
	settings.strokeColor = settings.hasStroke ? withoutAlpha(style.outlineColor) : plain.strokeColor;
	settings.strokeWidth = settings.hasStroke ? std::round(style.outlineWidth / 0.35f * 100.0f) : plain.strokeWidth;

	settings.hasBackground = style.boxColor.A() > 0;
	settings.backgroundShape = 0;
	settings.backgroundColor = settings.hasBackground ? withoutAlpha(style.boxColor) : plain.backgroundColor;
	settings.backgroundOpacity = settings.hasBackground ? std::round(style.boxColor.A() / 2.55f) : plain.backgroundOpacity;
	settings.backgroundRounding = style.boxRounding * 100.0f;
	settings.backgroundWidth = settings.hasBackground ? 20.0f : plain.backgroundWidth;
	settings.backgroundHeight = settings.hasBackground ? 0.0f : plain.backgroundHeight;

	settings.hasGlow = style.glowColor.A() > 0;
	settings.glowShape = 1;
	settings.glowColor = settings.hasGlow ? withoutAlpha(style.glowColor) : plain.glowColor;
	settings.glowIntensity = settings.hasGlow ? 60.0f : plain.glowIntensity;
	settings.glowRange = settings.hasGlow ? 26.0f : plain.glowRange;

	settings.hasShadow = style.shadowColor.A() > 0;
	settings.shadowColor = settings.hasShadow ? withoutAlpha(style.shadowColor) : plain.shadowColor;
	settings.shadowOpacity = settings.hasShadow ? std::round(style.shadowColor.A() / 2.55f) : plain.shadowOpacity;
	settings.shadowDistance = settings.hasShadow ? std::round(style.shadowDistance * 94.3f) : plain.shadowDistance;
	settings.shadowBlur = settings.hasShadow ? 0.0f : plain.shadowBlur;
	settings.shadowAngle = plain.shadowAngle;
}




void QuickCut::CopyTextLook(const TimelineItem& source, TimelineItem& target)
{
	/* The scale belongs to the place. */
	TextSettings settings = source.textSettings;
	settings.scaleX = target.textSettings.scaleX;
	settings.scaleY = target.textSettings.scaleY;
	settings.isScaleUniform = target.textSettings.isScaleUniform;
	target.textSettings = settings;
	target.color = source.color;
}

const std::vector<QuickCut::SubtitleStyleInfo>& QuickCut::GetSubtitleStyles()
{
	static const std::vector<SubtitleStyleInfo> styles =
	{
		{ L"Classic", [](TimelineItem& item) { ApplyTextStyle(item, 2); } },
		{ L"Yellow", [](TimelineItem& item) { ApplyTextStyle(item, 2); ApplyTextPreset(5, item.textSettings, item.color); } },
		{ L"Soft shadow", [](TimelineItem& item) { ApplyTextPreset(4, item.textSettings, item.color); item.textSettings.font = L"Segoe UI"; item.textSettings.isBold = true; item.textSettings.animations[0] = item.textSettings.animations[1] = 1; item.textSettings.animationSeconds[0] = item.textSettings.animationSeconds[1] = 0.2f; } },
		{ L"Dark box", [](TimelineItem& item)
		{
			TextSettings& settings = item.textSettings;
			settings.font = L"Segoe UI";
			settings.hasBackground = true;
			settings.backgroundShape = 1;
			settings.backgroundOpacity = 70.0f;
			settings.backgroundRounding = 25.0f;
			settings.backgroundHeight = 4.0f;
		} },
		{ L"Cinema", [](TimelineItem& item)
		{
			TextSettings& settings = item.textSettings;
			settings.font = L"Georgia";
			settings.isItalic = true;
			settings.letterSpacing = 4.0f;
			settings.hasShadow = true;
			settings.animations[0] = settings.animations[1] = 1;
			settings.animationSeconds[0] = settings.animationSeconds[1] = 0.4f;
			item.color = Color::FromArgb(255, 245, 238, 220);
		} },
		{ L"Word by word", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 2);
			item.textSettings.animations[0] = 5;
			item.textSettings.animationSeconds[0] = 1.2f;
		} },
		{ L"Karaoke", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 2);
			item.textSettings.font = L"Segoe UI";
			item.textSettings.isBold = true;
			item.textSettings.spokenStyle = SpokenStyle::UntilNow;
			item.textSettings.spokenColor = Color::FromArgb(255, 255, 208, 40);
		} },
		{ L"Spoken word", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 2);
			item.textSettings.letterCase = LetterCase::Upper;
			item.textSettings.spokenStyle = SpokenStyle::Current;
			item.textSettings.spokenColor = Color::FromArgb(255, 70, 230, 120);
		} },
		{ L"As it's said", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 2);
			item.textSettings.spokenStyle = SpokenStyle::Appearing;
		} },
		{ L"Loud", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 3);
			item.textSettings.letterCase = LetterCase::Upper;
			item.textSettings.animations[0] = 16;
			item.textSettings.animationSeconds[0] = 0.3f;
		} },
		{ L"Jumping words", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 2);
			item.textSettings.letterCase = LetterCase::Upper;
			item.textSettings.animations[2] = 19;
			item.textSettings.animationSeconds[2] = 1.6f;
		} },
		{ L"Typewriter", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 10);
			item.textSettings.animations[0] = 3;
			item.textSettings.animationSeconds[0] = 1.2f;
		} },
		{ L"Marker", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 5);
			item.textSettings.backgroundShape = 1;
			item.textSettings.animations[0] = 6;
			item.textSettings.animationSeconds[0] = 0.4f;
		} },
		{ L"News", [](TimelineItem& item)
		{
			TextSettings& settings = item.textSettings;
			settings.font = L"Arial";
			settings.isBold = true;
			settings.hasBackground = true;
			settings.backgroundColor = Color::FromArgb(255, 18, 60, 150);
			settings.backgroundWidth = 24.0f;
			settings.backgroundHeight = 8.0f;
			settings.animations[0] = 11;
			settings.animations[1] = 11;
			settings.animationSeconds[0] = settings.animationSeconds[1] = 0.35f;
		} },
		{ L"Comic", [](TimelineItem& item)
		{
			TextSettings& settings = item.textSettings;
			settings.font = L"Comic Sans MS";
			settings.isBold = true;
			settings.effect = 17;
			settings.animations[0] = 17;
			settings.animationSeconds[0] = 0.5f;
		} },
		{ L"Neon", [](TimelineItem& item)
		{
			TextSettings& settings = item.textSettings;
			settings.font = L"Segoe UI";
			settings.isBold = true;
			settings.effect = 13;
			settings.animations[0] = 33;
			settings.animationSeconds[0] = 0.6f;
		} },
		{ L"Gold", [](TimelineItem& item)
		{
			TextSettings& settings = item.textSettings;
			settings.font = L"Georgia";
			settings.isBold = true;
			settings.effect = 1;
			settings.animations[0] = settings.animations[1] = 1;
			settings.animationSeconds[0] = settings.animationSeconds[1] = 0.3f;
		} },
		{ L"Message", [](TimelineItem& item)
		{
			TextSettings& settings = item.textSettings;
			settings.font = L"Segoe UI";
			settings.bubble = 5;
			settings.bubbleColor = ToColor(GetTextBubbles()[5].color);
			settings.animations[0] = 16;
			settings.animationSeconds[0] = 0.3f;
			item.color = ToColor(GetTextBubbles()[5].textColor);
		} },

		/* The ones of short videos, with the spoken word marked. */
		{ L"Hype", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 3);
			TextSettings& settings = item.textSettings;
			item.color = Color::FromArgb(255, 255, 255, 255);
			settings.strokeWidth = 60.0f;
			settings.letterCase = LetterCase::Upper;
			settings.spokenStyle = SpokenStyle::Current;
			settings.spokenColor = Color::FromArgb(255, 255, 221, 0);
			settings.animations[0] = 40;
			settings.animationSeconds[0] = 0.35f;
		} },
		{ L"Mogg", [](TimelineItem& item)
		{
			TextSettings& settings = item.textSettings;
			settings.font = L"Impact";
			settings.effect = 2;
			settings.letterCase = LetterCase::Upper;
			settings.letterSpacing = 8.0f;
			settings.animations[0] = 37;
			settings.animationSeconds[0] = 0.4f;
		} },
		{ L"Red word", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 2);
			TextSettings& settings = item.textSettings;
			settings.font = L"Impact";
			settings.letterCase = LetterCase::Upper;
			settings.spokenStyle = SpokenStyle::Current;
			settings.spokenColor = Color::FromArgb(255, 255, 45, 60);
			settings.animations[2] = 21;
			settings.animationSeconds[2] = 1.0f;
		} },
		{ L"Aura", [](TimelineItem& item)
		{
			TextSettings& settings = item.textSettings;
			settings.font = L"Segoe UI";
			settings.isBold = true;
			settings.hasGlow = true;
			settings.glowColor = Color::FromArgb(255, 154, 60, 255);
			settings.glowIntensity = 90.0f;
			settings.glowRange = 32.0f;
			settings.spokenStyle = SpokenStyle::UntilNow;
			settings.spokenColor = Color::FromArgb(255, 206, 150, 255);
			settings.animations[2] = 23;
			settings.animationSeconds[2] = 2.0f;
		} },
		{ L"One by one", [](TimelineItem& item)
		{
			ApplyTextStyle(item, 3);
			TextSettings& settings = item.textSettings;
			settings.letterCase = LetterCase::Upper;
			settings.spokenStyle = SpokenStyle::Appearing;
			settings.spokenColor = Color::FromArgb(255, 90, 255, 130);
		} },
	};

	return styles;
}




namespace QuickCut
{
	struct StickerInfo
	{
		const wchar_t* name;
		unsigned int color;
	};

	static const std::vector<StickerInfo>& GetStickers()
	{
		static const std::vector<StickerInfo> stickers =
		{
			{ L"Heart", 0xFFFF3B5C }, { L"Star", 0xFFFFC928 }, { L"Sparkles", 0xFFFFE066 }, { L"Lightning", 0xFFFFD21F },
			{ L"Smile", 0xFFFFCC33 }, { L"Laugh", 0xFFFFCC33 }, { L"Love", 0xFFFFCC33 }, { L"Sunglasses", 0xFFFFCC33 }, { L"Surprise", 0xFFFFCC33 }, { L"Sad", 0xFFFFCC33 },
			{ L"Arrow", 0xFFFF4D4D }, { L"Arrow down", 0xFF2F9BFF }, { L"Circle", 0xFFFF4D4D }, { L"Check mark", 0xFF2EBD59 }, { L"Cross", 0xFFF0443A }, { L"Exclamation", 0xFFFF8A1F }, { L"Question", 0xFF7A5CFF },
			{ L"Speech bubble", 0xFFFFFFFF }, { L"Thought bubble", 0xFFFFFFFF }, { L"Burst", 0xFFFF5A36 }, { L"Ribbon", 0xFF7A5CFF },
			{ L"Crown", 0xFFFFC21A }, { L"Sun", 0xFFFFB800 }, { L"Moon", 0xFFFFE08A }, { L"Cloud", 0xFFEAF4FF }, { L"Flame", 0xFFFF6A1F }, { L"Flower", 0xFFFF7AB8 }, { L"Music note", 0xFF24C6DC },
			{ L"Pixel glasses", 0xFF101216 }, { L"Hundred", 0xFFF02B3A }, { L"Skull", 0xFFF4F1E8 }, { L"Eyes", 0xFFFFFFFF }, { L"Big W", 0xFF25C45A }, { L"Big L", 0xFFF0443A },
			{ L"Curved arrow", 0xFFFF2B3A }, { L"Target", 0xFFFF2B3A }, { L"Aura flame", 0xFF8A3CFF }, { L"Trophy", 0xFFFFC21A }, { L"Gem", 0xFF35C8FF }, { L"Rocket", 0xFFF4F6FA },
		};

		return stickers;
	}

	static Gdiplus::Color ToNative(Color color, float opacity)
	{
		return Gdiplus::Color((BYTE)std::lround(color.A() * std::max(0.0f, std::min(1.0f, opacity))), color.R(), color.G(), color.B());
	}

	static void AddRoundedRectangle(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius)
	{
		float diameter = std::min(radius * 2.0f, std::min(rect.Width, rect.Height));
		if (diameter < 1.0f)
		{
			path.AddRectangle(rect);
			return;
		}

		path.AddArc(rect.X, rect.Y, diameter, diameter, 180.0f, 90.0f);
		path.AddArc(rect.GetRight() - diameter, rect.Y, diameter, diameter, 270.0f, 90.0f);
		path.AddArc(rect.GetRight() - diameter, rect.GetBottom() - diameter, diameter, diameter, 0.0f, 90.0f);
		path.AddArc(rect.X, rect.GetBottom() - diameter, diameter, diameter, 90.0f, 90.0f);
		path.CloseFigure();
	}

	static void AddStar(Gdiplus::GraphicsPath& path, float centerX, float centerY, float outer, float inner, int points, float startAngle)
	{
		std::vector<Gdiplus::PointF> corners;
		for (int i = 0; i < points * 2; i++)
		{
			float angle = startAngle + 3.14159265f * i / points;
			float radius = i % 2 == 0 ? outer : inner;
			corners.push_back(Gdiplus::PointF(centerX + std::cos(angle) * radius, centerY + std::sin(angle) * radius));
		}
		path.AddPolygon(corners.data(), (INT)corners.size());
	}

	static void AddHeart(Gdiplus::GraphicsPath& path, float centerX, float centerY, float size)
	{
		float half = size / 2.0f;
		path.StartFigure();
		path.AddBezier(centerX, centerY + half * 0.92f, centerX - half * 1.5f, centerY - half * 0.05f, centerX - half * 0.85f, centerY - half * 1.25f, centerX, centerY - half * 0.42f);
		path.AddBezier(centerX, centerY - half * 0.42f, centerX + half * 0.85f, centerY - half * 1.25f, centerX + half * 1.5f, centerY - half * 0.05f, centerX, centerY + half * 0.92f);
		path.CloseFigure();
	}
}




int QuickCut::GetStickerCount()
{
	return (int)GetStickers().size();
}

const wchar_t* QuickCut::GetStickerName(int index)
{
	return GetStickers()[(size_t)std::max(0, std::min(GetStickerCount() - 1, index))].name;
}

LightWinUI3::Color QuickCut::GetStickerColor(int index)
{
	unsigned int color = GetStickers()[(size_t)std::max(0, std::min(GetStickerCount() - 1, index))].color;
	return Color::FromArgb((BYTE)(color >> 24), (BYTE)(color >> 16), (BYTE)(color >> 8), (BYTE)color);
}

/* Everything is drawn in a square from -50 to 50. */
void QuickCut::PaintSticker(Gdiplus::Graphics& graphics, int index, const Gdiplus::RectF& bounds, Color color, float opacity)
{
	using Gdiplus::PointF;
	Gdiplus::GraphicsState state = graphics.Save();
	graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	graphics.TranslateTransform(bounds.X + bounds.Width / 2.0f, bounds.Y + bounds.Height / 2.0f);
	graphics.ScaleTransform(bounds.Width / 100.0f, bounds.Height / 100.0f);

	Gdiplus::SolidBrush fill(ToNative(color, opacity));
	Gdiplus::SolidBrush dark(ToNative(Color::FromArgb(255, 58, 40, 24), opacity));
	Gdiplus::SolidBrush white(ToNative(Color::FromArgb(255, 255, 255, 255), opacity));
	Gdiplus::Pen edge(ToNative(Color::FromArgb(255, 255, 255, 255), opacity), 4.0f);
	edge.SetLineJoin(Gdiplus::LineJoinRound);
	Gdiplus::Pen line(ToNative(Color::FromArgb(255, 58, 40, 24), opacity), 5.0f);
	line.SetStartCap(Gdiplus::LineCapRound);
	line.SetEndCap(Gdiplus::LineCapRound);
	Gdiplus::GraphicsPath path;

	/* A shape in the color of the sticker with a white edge around it. */
	auto paintShape = [&]()
	{
		graphics.DrawPath(&edge, &path);
		graphics.FillPath(&fill, &path);
	};

	auto paintFace = [&]()
	{
		path.AddEllipse(-44.0f, -44.0f, 88.0f, 88.0f);
		paintShape();
	};

	switch (index)
	{
		case 0:
			AddHeart(path, 0.0f, 4.0f, 84.0f);
			paintShape();
			break;

		case 1:
			AddStar(path, 0.0f, 3.0f, 46.0f, 20.0f, 5, -1.5708f);
			paintShape();
			break;

		case 2:
			AddStar(path, -8.0f, 6.0f, 36.0f, 9.0f, 4, -1.5708f);
			AddStar(path, 30.0f, -28.0f, 17.0f, 5.0f, 4, -1.5708f);
			AddStar(path, 30.0f, 34.0f, 12.0f, 3.5f, 4, -1.5708f);
			graphics.FillPath(&fill, &path);
			break;

		case 3:
		{
			PointF corners[] = { PointF(10.0f, -46.0f), PointF(-28.0f, 8.0f), PointF(-4.0f, 8.0f), PointF(-12.0f, 46.0f), PointF(28.0f, -10.0f), PointF(4.0f, -10.0f) };
			path.AddPolygon(corners, 6);
			paintShape();
			break;
		}

		case 4:
			paintFace();
			graphics.FillEllipse(&dark, -21.0f, -18.0f, 10.0f, 14.0f);
			graphics.FillEllipse(&dark, 11.0f, -18.0f, 10.0f, 14.0f);
			graphics.DrawArc(&line, -23.0f, -14.0f, 46.0f, 40.0f, 25.0f, 130.0f);
			break;

		case 5:
			paintFace();
			graphics.DrawArc(&line, -28.0f, -16.0f, 18.0f, 16.0f, 200.0f, 140.0f);
			graphics.DrawArc(&line, 10.0f, -16.0f, 18.0f, 16.0f, 200.0f, 140.0f);
			graphics.FillPie(&dark, -25.0f, -20.0f, 50.0f, 52.0f, 0.0f, 180.0f);
			break;

		case 6:
		{
			paintFace();
			Gdiplus::SolidBrush red(ToNative(Color::FromArgb(255, 240, 52, 84), opacity));
			Gdiplus::GraphicsPath hearts;
			AddHeart(hearts, -17.0f, -12.0f, 24.0f);
			AddHeart(hearts, 17.0f, -12.0f, 24.0f);
			graphics.FillPath(&red, &hearts);
			graphics.DrawArc(&line, -20.0f, -12.0f, 40.0f, 38.0f, 25.0f, 130.0f);
			break;
		}

		case 7:
		{
			paintFace();
			Gdiplus::GraphicsPath glasses;
			AddRoundedRectangle(glasses, Gdiplus::RectF(-35.0f, -20.0f, 32.0f, 21.0f), 8.0f);
			AddRoundedRectangle(glasses, Gdiplus::RectF(3.0f, -20.0f, 32.0f, 21.0f), 8.0f);
			graphics.FillPath(&dark, &glasses);
			graphics.DrawLine(&line, -40.0f, -17.0f, 40.0f, -17.0f);
			graphics.DrawArc(&line, -18.0f, -6.0f, 36.0f, 32.0f, 20.0f, 110.0f);
			break;
		}

		case 8:
			paintFace();
			graphics.FillEllipse(&dark, -22.0f, -20.0f, 11.0f, 14.0f);
			graphics.FillEllipse(&dark, 11.0f, -20.0f, 11.0f, 14.0f);
			graphics.FillEllipse(&dark, -10.0f, 4.0f, 20.0f, 26.0f);
			break;

		case 9:
		{
			paintFace();
			Gdiplus::SolidBrush tear(ToNative(Color::FromArgb(255, 74, 168, 255), opacity));
			graphics.FillEllipse(&dark, -21.0f, -14.0f, 10.0f, 13.0f);
			graphics.FillEllipse(&dark, 11.0f, -14.0f, 10.0f, 13.0f);
			graphics.DrawArc(&line, -18.0f, 14.0f, 36.0f, 26.0f, 205.0f, 130.0f);
			graphics.FillEllipse(&tear, 14.0f, 3.0f, 10.0f, 16.0f);
			break;
		}

		case 10:
		case 11:
		{
			if (index == 11)
				graphics.RotateTransform(90.0f);
			PointF corners[] = { PointF(-44.0f, -13.0f), PointF(4.0f, -13.0f), PointF(4.0f, -34.0f), PointF(45.0f, 0.0f), PointF(4.0f, 34.0f), PointF(4.0f, 13.0f), PointF(-44.0f, 13.0f) };
			path.AddPolygon(corners, 7);
			paintShape();
			break;
		}

		case 12:
		{
			Gdiplus::Pen ring(ToNative(color, opacity), 8.0f);
			graphics.DrawEllipse(&ring, -42.0f, -42.0f, 84.0f, 84.0f);
			break;
		}

		case 13:
		case 14:
		{
			paintFace();
			Gdiplus::Pen mark(ToNative(Color::FromArgb(255, 255, 255, 255), opacity), 11.0f);
			mark.SetStartCap(Gdiplus::LineCapRound);
			mark.SetEndCap(Gdiplus::LineCapRound);
			mark.SetLineJoin(Gdiplus::LineJoinRound);
			if (index == 13)
			{
				PointF points[] = { PointF(-20.0f, 2.0f), PointF(-6.0f, 17.0f), PointF(21.0f, -15.0f) };
				graphics.DrawLines(&mark, points, 3);
			}
			else
			{
				graphics.DrawLine(&mark, -16.0f, -16.0f, 16.0f, 16.0f);
				graphics.DrawLine(&mark, 16.0f, -16.0f, -16.0f, 16.0f);
			}
			break;
		}

		case 15:
		{
			PointF corners[] = { PointF(0.0f, -42.0f), PointF(45.0f, 38.0f), PointF(-45.0f, 38.0f) };
			path.AddPolygon(corners, 3);
			Gdiplus::Pen round(ToNative(color, opacity), 8.0f);
			round.SetLineJoin(Gdiplus::LineJoinRound);
			graphics.DrawPath(&round, &path);
			graphics.FillPath(&fill, &path);
			PointF bar[] = { PointF(-5.0f, -18.0f), PointF(5.0f, -18.0f), PointF(3.0f, 14.0f), PointF(-3.0f, 14.0f) };
			graphics.FillPolygon(&white, bar, 4);
			graphics.FillEllipse(&white, -5.0f, 20.0f, 10.0f, 10.0f);
			break;
		}

		case 16:
		{
			paintFace();
			Gdiplus::Pen mark(ToNative(Color::FromArgb(255, 255, 255, 255), opacity), 9.0f);
			mark.SetStartCap(Gdiplus::LineCapRound);
			mark.SetEndCap(Gdiplus::LineCapRound);
			graphics.DrawArc(&mark, -15.0f, -28.0f, 30.0f, 28.0f, 180.0f, 230.0f);
			graphics.DrawLine(&mark, 0.0f, 3.0f, 0.0f, 9.0f);
			graphics.FillEllipse(&white, -5.5f, 18.0f, 11.0f, 11.0f);
			break;
		}

		case 17:
		{
			AddRoundedRectangle(path, Gdiplus::RectF(-46.0f, -38.0f, 92.0f, 60.0f), 18.0f);
			graphics.FillPath(&fill, &path);
			PointF tail[] = { PointF(-26.0f, 18.0f), PointF(-2.0f, 18.0f), PointF(-32.0f, 44.0f) };
			graphics.FillPolygon(&fill, tail, 3);
			for (int i = -1; i <= 1; i++)
				graphics.FillEllipse(&dark, i * 20.0f - 5.0f, -13.0f, 10.0f, 10.0f);
			break;
		}

		case 18:
			graphics.FillEllipse(&fill, -46.0f, -30.0f, 46.0f, 42.0f);
			graphics.FillEllipse(&fill, -24.0f, -44.0f, 50.0f, 46.0f);
			graphics.FillEllipse(&fill, 2.0f, -30.0f, 44.0f, 42.0f);
			graphics.FillEllipse(&fill, -26.0f, -22.0f, 54.0f, 44.0f);
			graphics.FillEllipse(&fill, -32.0f, 20.0f, 16.0f, 14.0f);
			graphics.FillEllipse(&fill, -44.0f, 36.0f, 9.0f, 8.0f);
			break;

		case 19:
			AddStar(path, 0.0f, 0.0f, 47.0f, 33.0f, 14, 0.0f);
			paintShape();
			{
				Gdiplus::GraphicsPath star;
				AddStar(star, 0.0f, 1.0f, 21.0f, 9.5f, 5, -1.5708f);
				graphics.FillPath(&white, &star);
			}
			break;

		case 20:
		{
			Gdiplus::SolidBrush tails(ToNative(color.WithAlphaFactor(0.75f), opacity));
			PointF left[] = { PointF(-48.0f, -8.0f), PointF(-22.0f, -8.0f), PointF(-22.0f, 24.0f), PointF(-48.0f, 24.0f), PointF(-38.0f, 8.0f) };
			PointF right[] = { PointF(48.0f, -8.0f), PointF(22.0f, -8.0f), PointF(22.0f, 24.0f), PointF(48.0f, 24.0f), PointF(38.0f, 8.0f) };
			graphics.FillPolygon(&tails, left, 5);
			graphics.FillPolygon(&tails, right, 5);
			graphics.FillRectangle(&fill, -34.0f, -18.0f, 68.0f, 32.0f);
			break;
		}

		case 21:
		{
			PointF corners[] = { PointF(-42.0f, 30.0f), PointF(-46.0f, -20.0f), PointF(-20.0f, 2.0f), PointF(0.0f, -36.0f), PointF(20.0f, 2.0f), PointF(46.0f, -20.0f), PointF(42.0f, 30.0f) };
			path.AddPolygon(corners, 7);
			paintShape();
			Gdiplus::SolidBrush jewel(ToNative(Color::FromArgb(255, 240, 52, 84), opacity));
			graphics.FillEllipse(&jewel, -7.0f, 8.0f, 14.0f, 14.0f);
			break;
		}

		case 22:
		{
			Gdiplus::Pen ray(ToNative(color, opacity), 7.0f);
			ray.SetStartCap(Gdiplus::LineCapRound);
			ray.SetEndCap(Gdiplus::LineCapRound);
			for (int i = 0; i < 8; i++)
			{
				float angle = 0.7854f * i;
				graphics.DrawLine(&ray, std::cos(angle) * 33.0f, std::sin(angle) * 33.0f, std::cos(angle) * 44.0f, std::sin(angle) * 44.0f);
			}
			graphics.FillEllipse(&fill, -24.0f, -24.0f, 48.0f, 48.0f);
			break;
		}

		case 23:
			path.AddArc(-40.0f, -42.0f, 84.0f, 84.0f, 60.0f, 240.0f);
			path.AddArc(-10.0f, -36.0f, 66.0f, 72.0f, 283.0f, -206.0f);
			path.CloseFigure();
			graphics.FillPath(&fill, &path);
			break;

		case 24:
			graphics.FillEllipse(&fill, -46.0f, -8.0f, 40.0f, 38.0f);
			graphics.FillEllipse(&fill, -28.0f, -32.0f, 52.0f, 52.0f);
			graphics.FillEllipse(&fill, 6.0f, -12.0f, 40.0f, 42.0f);
			graphics.FillRectangle(&fill, -27.0f, 6.0f, 54.0f, 24.0f);
			break;

		case 25:
		{
			path.AddBezier(2.0f, -46.0f, 8.0f, -20.0f, 38.0f, -8.0f, 32.0f, 20.0f);
			path.AddBezier(32.0f, 20.0f, 28.0f, 40.0f, 12.0f, 46.0f, 0.0f, 46.0f);
			path.AddBezier(0.0f, 46.0f, -20.0f, 46.0f, -34.0f, 32.0f, -32.0f, 12.0f);
			path.AddBezier(-32.0f, 12.0f, -31.0f, -2.0f, -22.0f, -8.0f, -18.0f, -18.0f);
			path.AddBezier(-18.0f, -18.0f, -12.0f, -12.0f, -10.0f, -6.0f, -8.0f, 0.0f);
			path.AddBezier(-8.0f, 0.0f, 2.0f, -12.0f, 6.0f, -28.0f, 2.0f, -46.0f);
			path.CloseFigure();
			graphics.FillPath(&fill, &path);
			Gdiplus::SolidBrush core(ToNative(Color::FromArgb(255, 255, 214, 64), opacity));
			Gdiplus::GraphicsPath inner;
			inner.AddBezier(2.0f, 2.0f, 6.0f, 14.0f, 18.0f, 18.0f, 16.0f, 30.0f);
			inner.AddBezier(16.0f, 30.0f, 12.0f, 46.0f, -14.0f, 46.0f, -16.0f, 28.0f);
			inner.AddBezier(-16.0f, 28.0f, -16.0f, 18.0f, -2.0f, 16.0f, 2.0f, 2.0f);
			inner.CloseFigure();
			graphics.FillPath(&core, &inner);
			break;
		}

		case 26:
		{
			for (int i = 0; i < 6; i++)
			{
				Gdiplus::GraphicsState petal = graphics.Save();
				graphics.RotateTransform(60.0f * i);
				graphics.FillEllipse(&fill, -14.0f, -46.0f, 28.0f, 38.0f);
				graphics.Restore(petal);
			}
			Gdiplus::SolidBrush middle(ToNative(Color::FromArgb(255, 255, 208, 60), opacity));
			graphics.FillEllipse(&middle, -14.0f, -14.0f, 28.0f, 28.0f);
			break;
		}

		case 28:
		{
			/* Built from squares, like in an old game. */
			static const wchar_t* const rows[5] = { L"################", L".######..######.", L".#o#o##..#o#o##.", L"..#o##....#o##..", L"...##......##..." };
			graphics.SetSmoothingMode(Gdiplus::SmoothingModeNone);
			for (int y = 0; y < 5; y++)
			{
				for (int x = 0; x < 16; x++)
				{
					if (rows[y][x] != L'.')
						graphics.FillRectangle(rows[y][x] == L'o' ? &white : &fill, -48.0f + x * 6.0f, -15.0f + y * 6.0f, 6.3f, 6.3f);
				}
			}
			break;
		}

		case 29:
		{
			Gdiplus::Matrix slant(1.0f, -0.12f, -0.18f, 1.0f, 0.0f, 0.0f);
			Gdiplus::GraphicsPath digits;
			PointF one[] = { PointF(-40.0f, -18.0f), PointF(-26.0f, -30.0f), PointF(-20.0f, -30.0f), PointF(-20.0f, 14.0f), PointF(-31.0f, 14.0f), PointF(-31.0f, -14.0f), PointF(-40.0f, -8.0f) };
			digits.AddPolygon(one, 7);
			digits.AddEllipse(-15.0f, -30.0f, 27.0f, 44.0f);
			digits.AddEllipse(-6.0f, -19.0f, 9.0f, 22.0f);
			digits.AddEllipse(16.0f, -30.0f, 27.0f, 44.0f);
			digits.AddEllipse(25.0f, -19.0f, 9.0f, 22.0f);
			digits.Transform(&slant);
			graphics.DrawPath(&edge, &digits);
			graphics.FillPath(&fill, &digits);
			Gdiplus::Pen under(ToNative(color, opacity), 6.0f);
			under.SetStartCap(Gdiplus::LineCapRound);
			under.SetEndCap(Gdiplus::LineCapRound);
			graphics.DrawLine(&under, -36.0f, 28.0f, 36.0f, 20.0f);
			graphics.DrawLine(&under, -24.0f, 40.0f, 28.0f, 34.0f);
			break;
		}

		case 30:
		{
			path.SetFillMode(Gdiplus::FillModeWinding);
			path.AddEllipse(-38.0f, -46.0f, 76.0f, 68.0f);
			AddRoundedRectangle(path, Gdiplus::RectF(-22.0f, 6.0f, 44.0f, 36.0f), 8.0f);
			graphics.FillPath(&fill, &path);
			graphics.FillEllipse(&dark, -27.0f, -20.0f, 21.0f, 23.0f);
			graphics.FillEllipse(&dark, 6.0f, -20.0f, 21.0f, 23.0f);
			PointF nose[] = { PointF(0.0f, 5.0f), PointF(-6.0f, 16.0f), PointF(6.0f, 16.0f) };
			graphics.FillPolygon(&dark, nose, 3);
			Gdiplus::Pen gap(ToNative(Color::FromArgb(255, 58, 40, 24), opacity), 3.0f);
			for (int i = -1; i <= 1; i++)
				graphics.DrawLine(&gap, i * 11.0f, 26.0f, i * 11.0f, 41.0f);
			break;
		}

		case 31:
		{
			Gdiplus::Pen outline(ToNative(Color::FromArgb(255, 40, 34, 30), opacity), 3.5f);
			for (int side = -1; side <= 1; side += 2)
			{
				Gdiplus::RectF eye(side * 23.0f - 20.0f, -29.0f, 40.0f, 58.0f);
				graphics.FillEllipse(&fill, eye);
				graphics.DrawEllipse(&outline, eye);
				graphics.FillEllipse(&dark, side * 23.0f - 18.0f, -4.0f, 20.0f, 25.0f);
				graphics.FillEllipse(&white, side * 23.0f - 14.0f, 0.0f, 7.0f, 8.0f);
			}
			break;
		}

		case 32:
		case 33:
		{
			AddRoundedRectangle(path, Gdiplus::RectF(-44.0f, -44.0f, 88.0f, 88.0f), 20.0f);
			paintShape();
			Gdiplus::Pen letter(ToNative(Color::FromArgb(255, 255, 255, 255), opacity), 14.0f);
			letter.SetLineJoin(Gdiplus::LineJoinMiter);
			PointF winner[] = { PointF(-29.0f, -26.0f), PointF(-15.0f, 22.0f), PointF(0.0f, -14.0f), PointF(15.0f, 22.0f), PointF(29.0f, -26.0f) };
			PointF loser[] = { PointF(-14.0f, -28.0f), PointF(-14.0f, 21.0f), PointF(21.0f, 21.0f) };
			if (index == 32)
				graphics.DrawLines(&letter, winner, 5);
			else
				graphics.DrawLines(&letter, loser, 3);
			break;
		}

		case 34:
		{
			for (int pass = 0; pass < 2; pass++)
			{
				Gdiplus::Pen stroke(pass == 0 ? ToNative(Color::FromArgb(255, 255, 255, 255), opacity) : ToNative(color, opacity), pass == 0 ? 20.0f : 12.0f);
				stroke.SetStartCap(Gdiplus::LineCapRound);
				stroke.SetEndCap(Gdiplus::LineCapRound);
				stroke.SetLineJoin(Gdiplus::LineJoinRound);
				graphics.DrawBezier(&stroke, -36.0f, -30.0f, 4.0f, -44.0f, 34.0f, -20.0f, 20.0f, 32.0f);
				PointF head[] = { PointF(-2.0f, 16.0f), PointF(18.0f, 36.0f), PointF(38.0f, 12.0f) };
				graphics.DrawLines(&stroke, head, 3);
			}
			break;
		}

		case 35:
		{
			Gdiplus::Pen ring(ToNative(color, opacity), 6.0f);
			graphics.DrawEllipse(&ring, -32.0f, -32.0f, 64.0f, 64.0f);
			graphics.FillEllipse(&fill, -5.0f, -5.0f, 10.0f, 10.0f);
			for (int i = 0; i < 4; i++)
			{
				Gdiplus::GraphicsState turned = graphics.Save();
				graphics.RotateTransform(90.0f * i);
				graphics.DrawLine(&ring, 0.0f, -46.0f, 0.0f, -18.0f);
				graphics.Restore(turned);
			}
			break;
		}

		case 36:
		{
			/* Three flames inside of each other. */
			static const unsigned int inside[2] = { 0xFFC77BFF, 0xFFF4E3FF };
			for (int i = 0; i < 3; i++)
			{
				float size = 1.0f - i * 0.27f;
				Gdiplus::GraphicsPath flame;
				auto at = [size](float x, float y) { return PointF(x * size, 46.0f - (46.0f - y) * size); };
				flame.AddBezier(at(0.0f, 46.0f), at(-46.0f, 46.0f), at(-44.0f, 4.0f), at(-26.0f, -16.0f));
				flame.AddBezier(at(-26.0f, -16.0f), at(-24.0f, -4.0f), at(-18.0f, 0.0f), at(-14.0f, 0.0f));
				flame.AddBezier(at(-14.0f, 0.0f), at(-16.0f, -22.0f), at(-6.0f, -38.0f), at(6.0f, -48.0f));
				flame.AddBezier(at(6.0f, -48.0f), at(4.0f, -26.0f), at(18.0f, -16.0f), at(22.0f, -30.0f));
				flame.AddBezier(at(22.0f, -30.0f), at(48.0f, 0.0f), at(44.0f, 46.0f), at(0.0f, 46.0f));
				flame.CloseFigure();
				Gdiplus::SolidBrush brush(i == 0 ? ToNative(color, opacity) : ToNative(ToColor(inside[i - 1]), opacity));
				graphics.FillPath(&brush, &flame);
			}
			break;
		}

		case 37:
		{
			Gdiplus::Pen handle(ToNative(color, opacity), 6.0f);
			graphics.DrawArc(&handle, -42.0f, -34.0f, 32.0f, 32.0f, 60.0f, 220.0f);
			graphics.DrawArc(&handle, 10.0f, -34.0f, 32.0f, 32.0f, -100.0f, 220.0f);
			path.StartFigure();
			path.AddLine(-26.0f, -42.0f, 26.0f, -42.0f);
			path.AddBezier(26.0f, -42.0f, 26.0f, -6.0f, 16.0f, 8.0f, 0.0f, 12.0f);
			path.AddBezier(0.0f, 12.0f, -16.0f, 8.0f, -26.0f, -6.0f, -26.0f, -42.0f);
			path.CloseFigure();
			graphics.FillPath(&fill, &path);
			graphics.FillRectangle(&fill, -5.0f, 8.0f, 10.0f, 20.0f);
			graphics.FillRectangle(&fill, -22.0f, 26.0f, 44.0f, 8.0f);
			graphics.FillRectangle(&dark, -27.0f, 34.0f, 54.0f, 11.0f);
			Gdiplus::GraphicsPath star;
			AddStar(star, 0.0f, -20.0f, 13.0f, 5.5f, 5, -1.5708f);
			graphics.FillPath(&white, &star);
			break;
		}

		case 38:
		{
			PointF corners[] = { PointF(-26.0f, -32.0f), PointF(26.0f, -32.0f), PointF(46.0f, -8.0f), PointF(0.0f, 44.0f), PointF(-46.0f, -8.0f) };
			path.AddPolygon(corners, 5);
			paintShape();
			Gdiplus::SolidBrush light(ToNative(Color::FromArgb(110, 255, 255, 255), opacity));
			Gdiplus::SolidBrush shade(ToNative(Color::FromArgb(60, 0, 30, 90), opacity));
			PointF table[] = { PointF(-26.0f, -32.0f), PointF(26.0f, -32.0f), PointF(16.0f, -8.0f), PointF(-16.0f, -8.0f) };
			PointF rightSide[] = { PointF(16.0f, -8.0f), PointF(46.0f, -8.0f), PointF(0.0f, 44.0f) };
			PointF leftSide[] = { PointF(-46.0f, -8.0f), PointF(-26.0f, -32.0f), PointF(-16.0f, -8.0f) };
			graphics.FillPolygon(&light, table, 4);
			graphics.FillPolygon(&shade, rightSide, 3);
			graphics.FillPolygon(&light, leftSide, 3);
			break;
		}

		case 39:
		{
			graphics.RotateTransform(40.0f);
			Gdiplus::SolidBrush fire(ToNative(Color::FromArgb(255, 255, 138, 31), opacity));
			Gdiplus::SolidBrush red(ToNative(Color::FromArgb(255, 240, 68, 58), opacity));
			Gdiplus::SolidBrush glass(ToNative(Color::FromArgb(255, 60, 160, 235), opacity));
			PointF flame[] = { PointF(-10.0f, 24.0f), PointF(10.0f, 24.0f), PointF(0.0f, 50.0f) };
			graphics.FillPolygon(&fire, flame, 3);
			PointF leftFin[] = { PointF(-14.0f, 2.0f), PointF(-30.0f, 28.0f), PointF(-10.0f, 22.0f) };
			PointF rightFin[] = { PointF(14.0f, 2.0f), PointF(30.0f, 28.0f), PointF(10.0f, 22.0f) };
			graphics.FillPolygon(&red, leftFin, 3);
			graphics.FillPolygon(&red, rightFin, 3);
			path.AddBezier(0.0f, -50.0f, 22.0f, -30.0f, 20.0f, 4.0f, 12.0f, 26.0f);
			path.AddLine(12.0f, 26.0f, -12.0f, 26.0f);
			path.AddBezier(-12.0f, 26.0f, -20.0f, 4.0f, -22.0f, -30.0f, 0.0f, -50.0f);
			path.CloseFigure();
			graphics.FillPath(&fill, &path);
			graphics.FillEllipse(&glass, -8.0f, -22.0f, 16.0f, 16.0f);
			break;
		}

		default:
		{
			Gdiplus::Pen stem(ToNative(color, opacity), 7.0f);
			graphics.FillEllipse(&fill, -38.0f, 18.0f, 30.0f, 24.0f);
			graphics.FillEllipse(&fill, 10.0f, 10.0f, 30.0f, 24.0f);
			graphics.DrawLine(&stem, -12.0f, 30.0f, -12.0f, -32.0f);
			graphics.DrawLine(&stem, 36.0f, 22.0f, 36.0f, -42.0f);
			PointF beam[] = { PointF(-15.5f, -34.0f), PointF(39.5f, -46.0f), PointF(39.5f, -28.0f), PointF(-15.5f, -16.0f) };
			graphics.FillPolygon(&fill, beam, 4);
			break;
		}
	}

	graphics.Restore(state);
}




LightWinUI3::Rect QuickCut::GetTimelineItemBounds(const TimelineItem& item, const Rect& canvas)
{
	float centerX = canvas.x + (item.centerX + item.shownX) * canvas.width;
	float centerY = canvas.y + (item.centerY + item.shownY) * canvas.height;
	if (item.kind == TimelineItemKind::Sticker)
	{
		float height = item.size * canvas.height;
		float width = height;
		if (item.stickerIndex < 0 && item.picture != nullptr && item.picture->GetHeight() > 0)
			width = height * item.picture->GetWidth() / item.picture->GetHeight();
		width *= item.textSettings.scaleX / 100.0f;
		height *= (item.textSettings.isScaleUniform ? item.textSettings.scaleX : item.textSettings.scaleY) / 100.0f;
		return Rect(centerX - width / 2.0f, centerY - height / 2.0f, width, height);
	}

	Rect bounds = GetTextBounds(item, canvas.width, canvas.height);
	return Rect(centerX + bounds.x, centerY + bounds.y, bounds.width, bounds.height);
}

namespace QuickCut
{
	/* The item with its middle at the origin. */
	static void PaintOpaqueItem(Gdiplus::Graphics& graphics, const TimelineItem& item, const Rect& canvas, double localSeconds)
	{
		if (item.kind != TimelineItemKind::Sticker)
		{
			PaintText(graphics, item, canvas.width, canvas.height, localSeconds);
			return;
		}

		TimelineItem centered = item;
		centered.centerX = centered.centerY = centered.shownX = centered.shownY = 0.0f;
		Rect bounds = GetTimelineItemBounds(centered, Rect(0.0f, 0.0f, canvas.width, canvas.height));
		TextUnitState state = GetWholeItemState(item.textSettings, localSeconds, item.durationSeconds);
		float height = item.size * canvas.height;
		graphics.TranslateTransform(state.x * height, state.y * height);
		graphics.RotateTransform(state.rotation);
		graphics.ScaleTransform(state.scaleX, state.scaleY);
		Gdiplus::RectF target(bounds.x, bounds.y, bounds.width, bounds.height);
		if (item.stickerIndex >= 0)
		{
			/* Stickers are drawn into a square, the scale stretches it. */
			float side = std::max(0.01f, target.Height);
			graphics.ScaleTransform(target.Width / side, 1.0f);
			PaintSticker(graphics, item.stickerIndex, Gdiplus::RectF(-side * 0.5f, -side * 0.5f, side, side), item.color, 1.0f);
		}
		else if (item.picture != nullptr)
		{
			graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
			graphics.DrawImage(item.picture.get(), target, 0.0f, 0.0f, (Gdiplus::REAL)item.picture->GetWidth(), (Gdiplus::REAL)item.picture->GetHeight(), Gdiplus::UnitPixel);
		}
	}
}

void QuickCut::PaintTimelineItem(Gdiplus::Graphics& graphics, const TimelineItem& item, const Rect& canvas, double localSeconds)
{
	if (item.IsVisual() == false || canvas.width < 2.0f || canvas.height < 2.0f)
		return;

	TextUnitState state = GetWholeItemState(item.textSettings, localSeconds, item.durationSeconds);
	if (item.kind != TimelineItemKind::Sticker && IsTextAnimatedInParts(item.textSettings, localSeconds, item.durationSeconds))
		state = TextUnitState();
	float opacity = (item.textSettings.isBlended ? item.opacity : 1.0f) * state.opacity;
	if (opacity < 0.004f)
		return;

	Gdiplus::GraphicsState saved = graphics.Save();
	graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
	auto paint = [&](Gdiplus::Graphics& target)
	{
		target.TranslateTransform(canvas.x + (item.centerX + item.shownX) * canvas.width, canvas.y + (item.centerY + item.shownY) * canvas.height);
		target.RotateTransform(item.rotation);
		PaintOpaqueItem(target, item, canvas, localSeconds);
	};
	if (opacity > 0.996f && state.blur < 0.01f)
		paint(graphics);
	else
		PaintAsLayer(graphics, opacity, state.blur * 0.3f * item.size * canvas.height, paint);
	graphics.Restore(saved);
}




std::vector<QuickCut::MediaExportOverlay> QuickCut::CreateExportOverlays(const std::vector<TimelineItem>& items, double totalSeconds)
{
	std::vector<double> times = { 0.0, totalSeconds };
	bool hasVisuals = false;
	for (const TimelineItem& item : items)
	{
		if (item.IsVisual() == false || item.settings.isDisabled || item.startSeconds >= totalSeconds)
			continue;

		hasVisuals = true;
		times.push_back(item.startSeconds);
		times.push_back(std::min(totalSeconds, item.GetEndSeconds()));
	}

	std::vector<MediaExportOverlay> overlays;
	if (hasVisuals == false)
		return overlays;

	std::sort(times.begin(), times.end());
	for (size_t i = 0; i + 1 < times.size(); i++)
	{
		if (times[i + 1] - times[i] < 0.002)
			continue;

		MediaExportOverlay overlay;
		overlay.durationSeconds = times[i + 1] - times[i];
		double middle = (times[i] + times[i + 1]) / 2.0;
		std::vector<TimelineItem> active;
		for (const TimelineItem& item : items)
		{
			if (item.IsVisual() && item.settings.isDisabled == false && item.IsActiveAt(middle))
				active.push_back(item);
		}

		overlay.isEmpty = active.empty();
		overlay.paint = [active](Gdiplus::Graphics& graphics, int width, int height)
		{
			for (const TimelineItem& item : active)
				PaintTimelineItem(graphics, item, Rect(0.0f, 0.0f, (float)width, (float)height));
		};
		overlays.push_back(overlay);
	}

	return overlays;
}




/* Reads "hours:minutes:seconds,milliseconds". */
static bool ParseSubtitleTime(const std::wstring& text, double& seconds)
{
	int hours = 0;
	int minutes = 0;
	int wholeSeconds = 0;
	int milliseconds = 0;
	std::wstring normalized = text;
	std::replace(normalized.begin(), normalized.end(), L'.', L',');
	if (swscanf_s(normalized.c_str(), L" %d:%d:%d,%d", &hours, &minutes, &wholeSeconds, &milliseconds) < 3)
		return false;

	seconds = hours * 3600.0 + minutes * 60.0 + wholeSeconds + milliseconds / 1000.0;
	return true;
}

static std::wstring FormatSubtitleTime(double seconds)
{
	long long milliseconds = std::llround(std::max(0.0, seconds) * 1000.0);
	wchar_t buffer[32] = {};
	swprintf(buffer, 32, L"%02lld:%02lld:%02lld,%03lld", milliseconds / 3600000, milliseconds / 60000 % 60, milliseconds / 1000 % 60, milliseconds % 1000);
	return buffer;
}

std::vector<QuickCut::TimelineItem> QuickCut::ParseSubtitles(const std::wstring& text)
{
	std::vector<TimelineItem> items;
	std::wistringstream lines(text);
	std::wstring line;
	TimelineItem current;
	bool isReading = false;

	auto finish = [&]()
	{
		if (isReading && current.text.empty() == false && current.durationSeconds > 0.0)
			items.push_back(current);
		isReading = false;
	};

	while (std::getline(lines, line))
	{
		while (line.empty() == false && (line.back() == L'\r' || line.back() == L' '))
			line.pop_back();

		size_t arrow = line.find(L"-->");
		double start = 0.0;
		double end = 0.0;
		if (arrow != std::wstring::npos && ParseSubtitleTime(line.substr(0, arrow), start) && ParseSubtitleTime(line.substr(arrow + 3), end))
		{
			finish();
			current = TimelineItem();
			current.kind = TimelineItemKind::Subtitle;
			current.startSeconds = start;
			current.durationSeconds = end - start;
			isReading = true;
			continue;
		}

		if (line.empty())
		{
			finish();
			continue;
		}

		if (isReading == false)
			continue;

		/* Tags such as <i> aren't supported, only the text between them is kept. */
		std::wstring plain;
		bool isTag = false;
		for (wchar_t character : line)
		{
			if (character == L'<')
				isTag = true;
			else if (character == L'>' && isTag)
				isTag = false;
			else if (isTag == false)
				plain.push_back(character);
		}

		current.text += (current.text.empty() ? L"" : L"\n") + plain;
	}

	finish();
	return items;
}

std::wstring QuickCut::FormatSubtitles(const std::vector<TimelineItem>& items)
{
	std::vector<TimelineItem> sorted;
	for (const TimelineItem& item : items)
	{
		if (item.kind == TimelineItemKind::Subtitle)
			sorted.push_back(item);
	}
	std::stable_sort(sorted.begin(), sorted.end(), [](const TimelineItem& a, const TimelineItem& b) { return a.startSeconds < b.startSeconds; });

	std::wstring text;
	for (size_t i = 0; i < sorted.size(); i++)
	{
		std::wstring content = sorted[i].text;
		for (size_t position = content.find(L'\n'); position != std::wstring::npos; position = content.find(L'\n', position + 2))
			content.replace(position, 1, L"\r\n");
		text += std::to_wstring(i + 1) + L"\r\n" + FormatSubtitleTime(sorted[i].startSeconds) + L" --> " + FormatSubtitleTime(sorted[i].GetEndSeconds()) + L"\r\n" + content + L"\r\n\r\n";
	}

	return text;
}
