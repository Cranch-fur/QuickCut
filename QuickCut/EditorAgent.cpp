#include "Editor.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

#include "Captions.h"
#include "EditorParts.h"
#include "MediaParts.h"
#include "ReadyLooks.h"
#include "SoundAnalysis.h"
#include "SoundLibrary.h"
#include "TrendTexts.h"






/*
	What AI agents can do with the project, see AgentProtocol for the descriptions they get.
	Every change is made to a copy of the timeline first. So nothing is changed when a part of it doesn't work, and the user can undo a whole call at once.
*/
using namespace QuickCut::EditorParts;
using QuickCut::MediaParts::Utf8ToWide;

namespace
{
	using namespace QuickCut;

	/* The agent reads the text, so it isn't translated. It ends the tool. */
	struct AgentProblem
	{
		std::string text;
	};

	[[noreturn]] void Fail(const std::string& text)
	{
		throw AgentProblem{ text };
	}

	std::string ToUtf8(const std::wstring& text)
	{
		return JsonText(text).string;
	}

	bool IsTrue(const JsonValue& arguments, const char* key, bool fallback = false)
	{
		const JsonValue* value = arguments.Find(key);
		return value != nullptr ? value->boolean : fallback;
	}

	std::vector<int> ReadIds(const JsonValue& arguments, const char* key = "ids")
	{
		std::vector<int> ids;
		const JsonValue* list = arguments.Find(key);
		for (size_t i = 0; list != nullptr && i < list->array.size(); i++)
		{
			int id = (int)list->array[i].number;
			if (std::find(ids.begin(), ids.end(), id) == ids.end())
				ids.push_back(id);
		}
		return ids;
	}

	/* The English name, or the one the user sees. */
	template<typename GetName>
	int FindName(const std::string& wanted, int count, const char* kind, GetName getName)
	{
		std::wstring name = Utf8ToWide(wanted);
		for (int i = 0; i < count; i++)
		{
			if (_wcsicmp(name.c_str(), getName(i)) == 0 || _wcsicmp(name.c_str(), Tr(getName(i)).c_str()) == 0)
				return i;
		}
		Fail("There's no \"" + wanted + "\". See list_presets with the kind " + kind + ".");
	}

	/* "None" removes it, the name in list_presets for the first one is "No transition". */
	LookTransition FindTransition(const std::string& name)
	{
		if (_stricmp(name.c_str(), "None") == 0)
			return LookTransition::None;
		return (LookTransition)FindName(name, (int)LookTransition::Count, "transitions", [](int i) { return GetLookTransitionName((LookTransition)i); });
	}

	const char* const markerColorNames[markerColorCount] = { "turquoise", "red", "orange", "green", "violet", "pink" };

	int FindMarkerColor(const std::string& name)
	{
		for (int i = 0; i < markerColorCount; i++)
		{
			if (_stricmp(name.c_str(), markerColorNames[i]) == 0)
				return i;
		}
		Fail("The color has to be turquoise, red, orange, green, violet or pink.");
	}

	Color ReadColor(const std::string& text)
	{
		char* end = nullptr;
		unsigned long value = text.size() == 7 && text[0] == '#' ? std::strtoul(text.c_str() + 1, &end, 16) : 0;
		if (end == nullptr || *end != '\0')
			Fail("A color has to look like #FFCC00.");
		return Color::FromArgb(255, (BYTE)(value >> 16), (BYTE)(value >> 8), (BYTE)value);
	}

	std::string WriteColor(Color color)
	{
		char text[16] = {};
		snprintf(text, sizeof(text), "#%02X%02X%02X", (int)color.R(), (int)color.G(), (int)color.B());
		return text;
	}

	static const char* const aspectNames[11] = { "original", "custom", "16:9", "4:3", "2.35:1", "2:1", "1.85:1", "9:16", "3:4", "phone", "1:1" };
	static const char* const colorNames[] = { "temperature", "tint", "saturation", "exposure", "contrast", "highlights", "shadows", "whites", "blacks", "brilliance", "sharpness", "clarity", "grain", "fade", "vignette" };
	static const char* const animationNames[3] = { "animation_in", "animation_out", "animation_loop" };
	static const char* const animationSecondNames[3] = { "animation_in_seconds", "animation_out_seconds", nullptr };




	void ReadClipAnimations(const JsonValue& arguments, const std::function<int(const std::string&, int)>& find, int* animations, float* seconds)
	{
		/* A combo puts the same animation in both the In and the Out slot. "animation_loop" is the old name of the combo for clips. */
		const JsonValue* combo = arguments.Find("animation_combo");
		if (combo == nullptr)
			combo = arguments.Find("animation_loop");
		if (combo != nullptr)
		{
			int index = find(combo->string, 2);
			animations[0] = index;
			animations[1] = index;
			animations[2] = 0;
		}
		for (int i = 0; i < 2; i++)
		{
			const JsonValue* name = arguments.Find(animationNames[i]);
			if (name != nullptr)
				animations[i] = find(name->string, i);
			seconds[i] = (float)std::min(10.0, JsonNumber(&arguments, animationSecondNames[i], seconds[i]));
		}
	}




	void CheckTrack(const Scene& scene, int lane)
	{
		if (scene.GetLane(lane).isLocked)
			Fail("This track was locked by the user. Ask them to unlock it.");
	}

	/* Which arguments belong to what. Others would be ignored silently, and the agent would believe that something has changed. */
	void CheckFits(const JsonValue& arguments, const std::vector<const char*>& keys, const std::string& what)
	{
		for (const char* key : keys)
		{
			if (arguments.Find(key) != nullptr)
				Fail(std::string("\"") + key + "\" can't be used for " + what + ".");
		}
	}

	void ReadAnimations(const JsonValue& arguments, const std::function<int(const std::string&, int)>& find, int* animations, float* seconds)
	{
		for (int i = 0; i < 3; i++)
		{
			const JsonValue* name = arguments.Find(animationNames[i]);
			if (name != nullptr)
				animations[i] = find(name->string, i);
			if (animationSecondNames[i] != nullptr)
				seconds[i] = (float)std::min(10.0, JsonNumber(&arguments, animationSecondNames[i], seconds[i]));
		}
	}

	KeyframeEasing ReadEasing(const JsonValue& entry)
	{
		std::string easing = JsonString(&entry, "easing", "linear");
		return easing == "ease_in" ? KeyframeEasing::EaseIn : easing == "ease_out" ? KeyframeEasing::EaseOut : easing == "ease_in_out" ? KeyframeEasing::EaseInOut : easing == "hold" ? KeyframeEasing::Hold : KeyframeEasing::Linear;
	}

	/* Replaces the keyframes of the properties that are named. */
	void ReadKeyframes(const JsonValue& arguments, KeyframeTracks& tracks, double duration, const std::function<std::pair<int, float>(const std::string&, double)>& convert)
	{
		const JsonValue* list = arguments.Find("keyframes");
		if (list == nullptr)
			return;

		std::set<int> cleared;
		for (const JsonValue& entry : list->array)
		{
			std::pair<int, float> value = convert(JsonString(&entry, "property"), JsonNumber(&entry, "value"));
			double time = JsonNumber(&entry, "time");
			if (time > duration + 0.05)
				Fail("A keyframe is behind the end of the clip. Its time counts from the start of the clip.");
			if (cleared.insert(value.first).second)
				tracks.RemoveTrack(value.first);
			tracks.Set(value.first, time, value.second);
			tracks.SetEasing(value.first, time, ReadEasing(entry));
		}
	}

	/* Everything of a text, subtitle or sticker but its place in time. */
	void ChangeText(TimelineItem& item, const JsonValue& arguments)
	{
		bool isText = item.kind == TimelineItemKind::Text || item.kind == TimelineItemKind::Subtitle;
		if (isText == false)
			CheckFits(arguments, { "text", "style", "font", "bold", "italic" }, "stickers");
		else if (item.kind == TimelineItemKind::Subtitle && (arguments.Find("style") != nullptr || arguments.Find("font") != nullptr || arguments.Find("color") != nullptr || arguments.Find("size") != nullptr))
			item.hasOwnLook = true;

		const JsonValue* style = arguments.Find("style");
		if (style != nullptr)
		{
			int plainCount = (int)GetTextStyles().size();
			int index = FindName(style->string, plainCount + (int)GetTrendTexts().size(), "text_styles", [plainCount](int i) { return i < plainCount ? GetTextStyles()[(size_t)i].name : GetTrendTexts()[(size_t)(i - plainCount)].name; });
			std::wstring words = item.text;
			if (index < plainCount)
				ApplyTextStyle(item, index);
			else
				ApplyTrendText(item, index - plainCount);
			item.text = words;
		}
		const JsonValue* text = arguments.Find("text");
		if (text != nullptr)
		{
			item.text = Utf8ToWide(text->string);
			item.wordTimes.clear();
		}
		const JsonValue* font = arguments.Find("font");
		if (font != nullptr)
			item.textSettings.font = Utf8ToWide(font->string);
		const JsonValue* color = arguments.Find("color");
		if (color != nullptr)
		{
			item.color = ReadColor(color->string);
			item.textSettings.effect = 0; // It would have colors of its own.
		}
		item.textSettings.isBold = IsTrue(arguments, "bold", item.textSettings.isBold);
		item.textSettings.isItalic = IsTrue(arguments, "italic", item.textSettings.isItalic);

		auto set = [&](const char* key, ItemProperty property, double factor, double offset)
		{
			const JsonValue* value = arguments.Find(key);
			if (value == nullptr)
				return;
			item.keyframes.RemoveTrack((int)property);
			item.SetValue(property, (float)(value->number * factor + offset));
		};
		set("x", ItemProperty::Horizontal, 0.01, 0.5);
		set("y", ItemProperty::Vertical, 0.01, 0.5);
		set("size", ItemProperty::Size, 0.01, 0.0);
		set("rotation", ItemProperty::Rotation, 1.0, 0.0);
		set("opacity", ItemProperty::Opacity, 0.01, 0.0);
		ReadAnimations(arguments, [](const std::string& name, int kind)
		{
			const std::vector<TextAnimationInfo>& infos = GetTextAnimations((TextAnimationKind)kind);
			return FindName(name, (int)infos.size(), "text_animations", [&infos](int i) { return infos[(size_t)i].name; });
		}, item.textSettings.animations, item.textSettings.animationSeconds);
		ReadKeyframes(arguments, item.keyframes, item.durationSeconds, [](const std::string& name, double value) -> std::pair<int, float>
		{
			if (name == "x")
				return { (int)ItemProperty::Horizontal, (float)(value * 0.01 + 0.5) };
			if (name == "y")
				return { (int)ItemProperty::Vertical, (float)(value * 0.01 + 0.5) };
			if (name == "size")
				return { (int)ItemProperty::Size, (float)(std::max(1.0, std::min(300.0, value)) * 0.01) };
			if (name == "rotation")
				return { (int)ItemProperty::Rotation, (float)value };
			if (name == "opacity")
				return { (int)ItemProperty::Opacity, (float)(std::max(0.0, std::min(100.0, value)) * 0.01) };
			Fail("Texts and stickers have no " + name + ".");
		});
		item.settings.isDisabled = IsTrue(arguments, "hidden", item.settings.isDisabled);
	}

	/* The settings and the look of a video, picture or sound. */
	void ChangeSettings(ClipSettings& settings, ClipLook& look, const JsonValue& arguments, double duration, bool hasPicture, bool hasSound)
	{
		CheckFits(arguments, { "text", "style", "font", "size", "color", "bold", "italic" }, "videos, pictures and sounds");
		if (hasPicture == false)
			CheckFits(arguments, { "scale", "x", "y", "rotation", "opacity", "mirrored", "crop", "blurred_background", "adjust", "filter", "filter_strength", "effects", "effect_keyframes", "follow_music", "look", "transition", "transition_seconds", "animation_in", "animation_out", "animation_combo", "animation_loop" }, "sounds");
		if (hasSound == false)
			CheckFits(arguments, { "volume_db", "fade_in", "fade_out", "reduce_noise", "duck" }, "a file without sound");

		auto set = [&](const JsonValue& source, const char* key, ClipProperty property)
		{
			const JsonValue* value = source.Find(key);
			if (value == nullptr)
				return;
			const ClipPropertyInfo& info = GetClipPropertyInfo(property);
			if (value->number < info.minimum || value->number > info.maximum)
				Fail(std::string(key) + " has to be from " + std::to_string((int)info.minimum) + " to " + std::to_string((int)info.maximum) + ".");
			settings.keyframes.RemoveTrack((int)property);
			settings.Set(property, 0.0, (float)value->number);
		};
		set(arguments, "scale", ClipProperty::ScaleX);
		set(arguments, "x", ClipProperty::PositionX);
		set(arguments, "y", ClipProperty::PositionY);
		set(arguments, "rotation", ClipProperty::Rotation);
		set(arguments, "opacity", ClipProperty::Opacity);
		set(arguments, "volume_db", ClipProperty::Volume);
		if (arguments.Find("volume_db") != nullptr || arguments.Find("fade_in") != nullptr || arguments.Find("fade_out") != nullptr)
			settings.isSoundChanged = true;
		settings.fadeInSeconds = (float)std::min(duration, JsonNumber(&arguments, "fade_in", settings.fadeInSeconds));
		settings.fadeOutSeconds = (float)std::min(duration, JsonNumber(&arguments, "fade_out", settings.fadeOutSeconds));
		settings.isNoiseReduced = IsTrue(arguments, "reduce_noise", settings.isNoiseReduced);
		settings.isDucked = IsTrue(arguments, "duck", settings.isDucked);
		settings.isDisabled = IsTrue(arguments, "hidden", settings.isDisabled);
		settings.isMirrored = IsTrue(arguments, "mirrored", settings.isMirrored);
		if (arguments.Find("blurred_background") != nullptr)
			settings.background = IsTrue(arguments, "blurred_background") ? ClipBackground::Blur : ClipBackground::None;
		const JsonValue* crop = arguments.Find("crop");
		if (crop != nullptr)
		{
			if (crop->array[0].number + crop->array[2].number > 95.0 || crop->array[1].number + crop->array[3].number > 95.0)
				Fail("Nothing would be left of the picture after this crop.");
			for (size_t i = 0; i < 4; i++)
				settings.crop[i] = (float)crop->array[i].number;
		}
		const JsonValue* adjust = arguments.Find("adjust");
		if (adjust != nullptr)
		{
			settings.isAdjusted = true;
			for (int i = 0; i < (int)std::size(colorNames); i++)
				set(*adjust, colorNames[i], (ClipProperty)((int)ClipProperty::Temperature + i));
		}

		/* The ready look first, single things can be changed on top of it. */
		const JsonValue* ready = arguments.Find("look");
		if (ready != nullptr)
		{
			if (_stricmp(ready->string.c_str(), "None") == 0)
				RemoveReadyLook(look, settings);
			else
				ApplyReadyLook(FindName(ready->string, (int)GetReadyLooks().size(), "looks", [](int i) { return GetReadyLooks()[(size_t)i].name; }), look, settings);
		}
		const JsonValue* filter = arguments.Find("filter");
		if (filter != nullptr)
			look.filterIndex = _stricmp(filter->string.c_str(), "None") == 0 ? 0 : FindName(filter->string, GetLookFilterCount(), "filters", GetLookFilterName);
		look.filterStrength = (float)(JsonNumber(&arguments, "filter_strength", look.filterStrength * 100.0) / 100.0);
		if (arguments.Find("follow_music") != nullptr)
			look.isOnMusic = IsTrue(arguments, "follow_music");
		const JsonValue* effects = arguments.Find("effects");
		if (effects != nullptr)
		{
			look.effects.clear();
			look.effectKeys.Clear();
			for (const JsonValue& entry : effects->array)
			{
				LookEffect effect = (LookEffect)FindName(JsonString(&entry, "name"), (int)LookEffect::Count, "effects", [](int i) { return GetLookEffectName((LookEffect)i); });
				if (look.HasEffect(effect) == false)
					look.ToggleEffect(effect);
				look.SetStrength(effect, 0.0, (float)(JsonNumber(&entry, "strength", 60.0) / 100.0));
			}
		}
		const JsonValue* effectKeyframes = arguments.Find("effect_keyframes");
		if (effectKeyframes != nullptr)
		{
			std::set<int> cleared;
			for (const JsonValue& entry : effectKeyframes->array)
			{
				std::string name = JsonString(&entry, "name");
				LookEffect effect = (LookEffect)FindName(name, (int)LookEffect::Count, "effects", [](int i) { return GetLookEffectName((LookEffect)i); });
				if (look.HasEffect(effect) == false)
					Fail("\"" + name + "\" isn't one of the effects of the clip. Give it in effects first.");
				double time = JsonNumber(&entry, "time");
				if (time > duration + 0.05)
					Fail("A keyframe is behind the end of the clip. Its time counts from the start of the clip.");
				if (cleared.insert((int)effect).second)
					look.effectKeys.RemoveTrack((int)effect);
				look.effectKeys.Set((int)effect, time, (float)(std::max(0.0, std::min(100.0, JsonNumber(&entry, "value"))) / 100.0));
				look.effectKeys.SetEasing((int)effect, time, ReadEasing(entry));
			}
		}
		ReadClipAnimations(arguments, [](const std::string& name, int kind)
		{
			const std::vector<ClipAnimationInfo>& infos = GetClipAnimations((ClipAnimationKind)kind);
			return FindName(name, (int)infos.size(), "clip_animations", [&infos](int i) { return infos[(size_t)i].name; });
		}, settings.animations, settings.animationSeconds);
		ReadKeyframes(arguments, settings.keyframes, duration, [&](const std::string& name, double value) -> std::pair<int, float>
		{
			ClipProperty property = ClipProperty::Volume;
			if (name == "x")
				property = ClipProperty::PositionX;
			else if (name == "y")
				property = ClipProperty::PositionY;
			else if (name == "scale")
				property = ClipProperty::ScaleX;
			else if (name == "rotation")
				property = ClipProperty::Rotation;
			else if (name == "opacity")
				property = ClipProperty::Opacity;
			else if (name != "volume_db")
				Fail("Videos have no " + name + ", use scale.");
			if ((name == "volume_db" ? hasSound : hasPicture) == false)
				Fail("This file has no " + name + ".");
			const ClipPropertyInfo& info = GetClipPropertyInfo(property);
			return { (int)property, std::max(info.minimum, std::min(info.maximum, (float)value)) };
		});
	}

	void ChangeSpeed(ClipSettings& settings, KeyframeTracks& effectKeys, double sourceSeconds, float speed)
	{
		ClipTimeMap before(settings, sourceSeconds);
		settings.speed = speed;
		settings.speedCurve = SpeedCurve::None;
		settings.speedPoints.clear();
		ClipTimeMap after(settings, sourceSeconds);
		auto convert = [&](double seconds) { return after.ToLocal(before.ToSource(seconds)); };
		settings.keyframes.ChangeTimes(convert);
		effectKeys.ChangeTimes(convert);
	}

	void CheckStart(const MediaAsset& asset, double start)
	{
		if (asset.info.mediaType != MediaType::Image && start > asset.info.durationSeconds - 0.05)
			Fail("The file is only " + WriteJson(JsonNumber(asset.info.durationSeconds)) + " seconds long.");
	}

	/* Between which clips of the main track it belongs. */
	int FindPlace(const Scene& scene, double start)
	{
		int index = 0;
		while (index < (int)scene.clips.size() && scene.clips[(size_t)index].startSeconds + scene.clips[(size_t)index].durationSeconds * 0.5 <= start)
			index++;
		return index;
	}

	void PutIntoMain(Scene& scene, EditorTimelineClip clip, double start, bool isMagnetOn)
	{
		int index = FindPlace(scene, start);
		clip.startSeconds = start;
		if (index == 0)
			clip.look.transition = LookTransition::None;
		scene.clips.insert(scene.clips.begin() + index, clip);
		if (isMagnetOn)
			scene.CloseGaps();
		else
			scene.PushClips();
	}
}




bool QuickCut::EditorPage::HasProject() const
{
	return projectPath.empty() == false;
}

/* The names of the easing in the tool schema. A curve of one's own can be read, but not given. */
static const char* GetEasingText(QuickCut::KeyframeEasing easing)
{
	using QuickCut::KeyframeEasing;
	switch (easing)
	{
		case KeyframeEasing::EaseIn: return "ease_in";
		case KeyframeEasing::EaseOut: return "ease_out";
		case KeyframeEasing::EaseInOut: return "ease_in_out";
		case KeyframeEasing::Hold: return "hold";
		case KeyframeEasing::Custom: return "custom";
		default: return "linear";
	}
}

/* Only what isn't as usual, so long timelines don't become long texts. */
static void DescribeSettings(const QuickCut::ClipSettings& settings, const QuickCut::ClipLook& look, bool hasPicture, bool hasSound, QuickCut::JsonValue& entry)
{
	using namespace QuickCut;
	static const std::pair<ClipProperty, const char*> properties[] = { { ClipProperty::ScaleX, "scale" }, { ClipProperty::PositionX, "x" }, { ClipProperty::PositionY, "y" }, { ClipProperty::Rotation, "rotation" }, { ClipProperty::Opacity, "opacity" }, { ClipProperty::Volume, "volume_db" } };
	JsonValue keyframes = JsonArray();
	for (const auto& property : properties)
	{
		if ((property.first == ClipProperty::Volume ? hasSound : hasPicture) == false)
			continue;
		const std::vector<Keyframe>* track = settings.keyframes.GetTrack((int)property.first);
		if (track == nullptr)
		{
			if (settings.IsDefault(property.first) == false)
				entry.Set(property.second, JsonNumber(settings.Get(property.first, 0.0)));
			continue;
		}
		for (const Keyframe& keyframe : *track)
		{
			JsonValue key;
			key.Set("property", JsonText(std::string(property.second))).Set("time", JsonNumber(keyframe.seconds)).Set("value", JsonNumber(keyframe.value));
			if (keyframe.easing != KeyframeEasing::Linear)
				key.Set("easing", JsonText(std::string(GetEasingText(keyframe.easing))));
			keyframes.Add(key);
		}
	}
	if (keyframes.array.empty() == false)
		entry.Set("keyframes", keyframes);
	if (settings.speedCurve != SpeedCurve::None)
		entry.Set("speed_curve", JsonBool(true));
	else if (settings.speed != 1.0f)
		entry.Set("speed", JsonNumber(settings.speed));
	if (settings.isDisabled)
		entry.Set("hidden", JsonBool(true));
	if (settings.fadeInSeconds > 0.0f)
		entry.Set("fade_in", JsonNumber(settings.fadeInSeconds));
	if (settings.fadeOutSeconds > 0.0f)
		entry.Set("fade_out", JsonNumber(settings.fadeOutSeconds));
	if (settings.isNoiseReduced)
		entry.Set("reduce_noise", JsonBool(true));
	if (settings.isDucked)
		entry.Set("duck", JsonBool(true));
	if (hasPicture == false)
		return;

	if (settings.isMirrored)
		entry.Set("mirrored", JsonBool(true));
	if (settings.background == ClipBackground::Blur)
		entry.Set("blurred_background", JsonBool(true));
	if (settings.IsCropped())
	{
		JsonValue crop = JsonArray();
		for (float part : settings.crop)
			crop.Add(JsonNumber(part));
		entry.Set("crop", crop);
	}
	JsonValue adjust = JsonObject();
	for (int i = 0; i < (int)std::size(colorNames); i++)
	{
		ClipProperty property = (ClipProperty)((int)ClipProperty::Temperature + i);
		if (settings.IsDefault(property) == false)
			adjust.Set(colorNames[i], JsonNumber(settings.Get(property, 0.0)));
	}
	if (adjust.object.empty() == false)
		entry.Set("adjust", adjust);
	for (int i = 0; i < 2; i++)
	{
		if (settings.animations[i] > 0)
			entry.Set(animationNames[i], JsonText(std::wstring(GetClipAnimations((ClipAnimationKind)i)[(size_t)settings.animations[i]].name)));
	}
	if (look.filterIndex > 0)
		entry.Set("filter", JsonText(std::wstring(GetLookFilterName(look.filterIndex)))).Set("filter_strength", JsonNumber(look.filterStrength * 100.0));
	if (look.isOnMusic == false)
		entry.Set("follow_music", JsonBool(false));
	JsonValue effects = JsonArray();
	JsonValue effectKeyframes = JsonArray();
	for (LookEffect effect : look.effects)
	{
		std::wstring name = GetLookEffectName(effect);
		JsonValue one;
		one.Set("name", JsonText(name)).Set("strength", JsonNumber(look.GetStrength(effect, 0.0) * 100.0));
		effects.Add(one);
		const std::vector<Keyframe>* track = look.effectKeys.GetTrack((int)effect);
		for (size_t i = 0; track != nullptr && i < track->size(); i++)
		{
			JsonValue key;
			key.Set("name", JsonText(name)).Set("time", JsonNumber((*track)[i].seconds)).Set("value", JsonNumber((*track)[i].value * 100.0));
			if ((*track)[i].easing != KeyframeEasing::Linear)
				key.Set("easing", JsonText(std::string(GetEasingText((*track)[i].easing))));
			effectKeyframes.Add(key);
		}
	}
	if (effects.array.empty() == false)
		entry.Set("effects", effects);
	if (effectKeyframes.array.empty() == false)
		entry.Set("effect_keyframes", effectKeyframes);
}

QuickCut::JsonValue QuickCut::EditorPage::DescribeClip(int id) const
{
	const Scene& scene = timeline->GetScene();
	JsonValue entry;
	entry.Set("id", JsonNumber(id));
	int index = scene.FindClip(id);
	if (index >= 0)
	{
		const EditorTimelineClip& clip = scene.clips[(size_t)index];
		entry.Set("track", JsonText(std::string("main"))).Set("name", JsonText(clip.name)).Set("start", JsonNumber(clip.startSeconds)).Set("duration", JsonNumber(clip.durationSeconds));
		if (clip.asset != nullptr)
			entry.Set("media", JsonText(clip.asset->info.fileName));
		if (clip.IsStill() == false)
			entry.Set("source_start", JsonNumber(clip.sourceStart)).Set("source_seconds", JsonNumber(clip.sourceSeconds));
		if (clip.look.transition != LookTransition::None)
			entry.Set("transition", JsonText(std::wstring(GetLookTransitionName(clip.look.transition)))).Set("transition_seconds", JsonNumber(clip.look.transitionSeconds));
		DescribeSettings(clip.settings, clip.look, clip.HasPicture(), clip.HasSound(), entry);
		return entry;
	}

	const TimelineItem* item = scene.FindItem(id);
	if (item == nullptr)
		return entry;
	static const char* const kinds[] = { "text", "sticker", "subtitle", "sound", "video", "adjustment" };
	const char* kindName = kinds[(int)item->kind];
	if (item->kind == TimelineItemKind::Clip && item->asset != nullptr && item->asset->info.mediaType == MediaType::Image)
		kindName = "picture";
	entry.Set("kind", JsonText(std::string(kindName))).Set("start", JsonNumber(item->startSeconds)).Set("duration", JsonNumber(item->durationSeconds));
	if (item->kind != TimelineItemKind::Sound)
		entry.Set("layer", JsonNumber(item->layer));
	if (item->look.transition != LookTransition::None)
		entry.Set("transition", JsonText(std::wstring(GetLookTransitionName(item->look.transition)))).Set("transition_seconds", JsonNumber(item->look.transitionSeconds));
	if (item->HasSettings() || item->kind == TimelineItemKind::Adjustment)
	{
		entry.Set("name", JsonText(item->text));
		if (item->asset != nullptr)
			entry.Set("media", JsonText(item->asset->info.fileName)).Set("source_start", JsonNumber(item->sourceStart));
		DescribeSettings(item->settings, item->look, item->kind != TimelineItemKind::Sound, item->HasSound(), entry);
		return entry;
	}

	entry.Set("text", JsonText(item->text)).Set("x", JsonNumber(item->centerX * 100.0 - 50.0)).Set("y", JsonNumber(item->centerY * 100.0 - 50.0)).Set("size", JsonNumber(item->size * 100.0));
	if (item->kind != TimelineItemKind::Sticker)
	{
		entry.Set("color", JsonText(WriteColor(item->color)));
		if (item->textSettings.font.empty() == false)
			entry.Set("font", JsonText(item->textSettings.font));
		if (item->textSettings.isBold)
			entry.Set("bold", JsonBool(true));
		if (item->textSettings.isItalic)
			entry.Set("italic", JsonBool(true));
		for (int i = 0; i < 3; i++)
		{
			if (item->textSettings.animations[i] > 0)
				entry.Set(animationNames[i], JsonText(std::wstring(GetTextAnimations((TextAnimationKind)i)[(size_t)item->textSettings.animations[i]].name)));
		}
	}
	if (item->rotation != 0.0f)
		entry.Set("rotation", JsonNumber(item->rotation));
	if (item->opacity != 1.0f)
		entry.Set("opacity", JsonNumber(item->opacity * 100.0));
	if (item->settings.isDisabled)
		entry.Set("hidden", JsonBool(true));
	if (item->keyframes.IsEmpty() == false)
	{
		entry.Set("animated", JsonBool(true));
		static const std::pair<ItemProperty, const char*> properties[] = { { ItemProperty::Horizontal, "x" }, { ItemProperty::Vertical, "y" }, { ItemProperty::Size, "size" }, { ItemProperty::Rotation, "rotation" }, { ItemProperty::Opacity, "opacity" } };
		JsonValue keyframes = JsonArray();
		for (const auto& property : properties)
		{
			const std::vector<Keyframe>* track = item->keyframes.GetTrack((int)property.first);
			for (size_t i = 0; track != nullptr && i < track->size(); i++)
			{
				const Keyframe& keyframe = (*track)[i];
				double value = keyframe.value;
				if (property.first == ItemProperty::Horizontal || property.first == ItemProperty::Vertical)
					value = value * 100.0 - 50.0;
				else if (property.first == ItemProperty::Size || property.first == ItemProperty::Opacity)
					value = value * 100.0;
				JsonValue key;
				key.Set("property", JsonText(std::string(property.second))).Set("time", JsonNumber(keyframe.seconds)).Set("value", JsonNumber(value));
				if (keyframe.easing != KeyframeEasing::Linear)
					key.Set("easing", JsonText(std::string(GetEasingText(keyframe.easing))));
				keyframes.Add(key);
			}
		}
		if (keyframes.array.empty() == false)
			entry.Set("keyframes", keyframes);
	}
	return entry;
}

QuickCut::JsonValue QuickCut::EditorPage::DescribeProject() const
{
	const Scene& scene = timeline->GetScene();
	JsonValue project;
	project.Set("name", JsonText(projectName)).Set("path", JsonText(projectPath)).Set("aspect", JsonText(std::string(aspectNames[std::max(0, std::min(10, previewAspect))]))).Set("aspect_ratio", JsonNumber(GetPreviewAspectRatio()));
	project.Set("duration", JsonNumber(scene.GetEndSeconds())).Set("playhead", JsonNumber(timeline->GetPlayheadSeconds()));
	project.Set("magnet", JsonBool(timeline->IsMagnetOn()));
	if (timelines.size() > 1)
		project.Set("timeline", JsonText(timelines[(size_t)activeTimeline].name)).Set("timelines", JsonNumber((double)timelines.size()));
	JsonValue selected = JsonArray();
	for (int id : timeline->GetSelection())
		selected.Add(JsonNumber(id));
	project.Set("selected", selected);

	JsonValue media = JsonArray();
	for (const EditorMediaItem& item : mediaList->GetItems())
	{
		if (item.asset == nullptr)
			continue;
		const MediaInfo& info = item.asset->info;
		JsonValue entry;
		entry.Set("name", JsonText(item.name)).Set("path", JsonText(info.path)).Set("kind", JsonText(std::string(info.mediaType == MediaType::Audio ? "sound" : info.mediaType == MediaType::Image ? "picture" : "video")));
		if (info.mediaType != MediaType::Image)
			entry.Set("duration", JsonNumber(info.durationSeconds));
		if (info.mediaType != MediaType::Audio)
			entry.Set("width", JsonNumber(info.width)).Set("height", JsonNumber(info.height));
		if (info.mediaType == MediaType::Video)
			entry.Set("fps", JsonNumber(info.frameRate)).Set("has_sound", JsonBool(info.hasAudio));
		media.Add(entry);
	}
	project.Set("media", media);

	JsonValue clips = JsonArray();
	for (const EditorTimelineClip& clip : scene.clips)
		clips.Add(DescribeClip(clip.id));
	JsonValue items = JsonArray();
	for (const TimelineItem& item : scene.items)
		items.Add(DescribeClip(item.id));
	project.Set("clips", clips).Set("items", items);
	if (scene.markers.empty() == false)
	{
		JsonValue markers = JsonArray();
		for (const TimelineMarker& marker : scene.markers)
		{
			JsonValue entry;
			entry.Set("time", JsonNumber(marker.seconds));
			if (marker.name.empty() == false)
				entry.Set("name", JsonText(marker.name));
			entry.Set("color", JsonText(std::string(markerColorNames[std::max(0, std::min(markerColorCount - 1, marker.color))])));
			markers.Add(entry);
		}
		project.Set("markers", markers);
	}
	JsonValue running = JsonArray();
	for (const auto& task : agentTasks)
	{
		if (task.second.work != nullptr || task.second.job != nullptr)
			running.Add(JsonNumber(task.first));
	}
	if (running.array.empty() == false)
		project.Set("running_tasks", running);
	return project;
}

const QuickCut::EditorMediaItem& QuickCut::EditorPage::FindAgentMedia(const JsonValue& arguments) const
{
	std::wstring wanted = Utf8ToWide(JsonString(&arguments, "media"));
	const EditorMediaItem* found = nullptr;
	for (const EditorMediaItem& item : mediaList->GetItems())
	{
		if (item.asset == nullptr)
			continue;
		if (_wcsicmp(item.asset->info.path.c_str(), wanted.c_str()) == 0)
			return item;
		if (_wcsicmp(item.name.c_str(), wanted.c_str()) != 0 && _wcsicmp(item.asset->info.fileName.c_str(), wanted.c_str()) != 0)
			continue;
		if (found != nullptr)
			Fail("Several files have this name. Give the path of one of them.");
		found = &item;
	}
	if (found == nullptr)
		Fail("This file isn't in the media list. Add it with import_media first.");
	return *found;
}

void QuickCut::EditorPage::ChangeForAgent(const std::function<void(Scene&, int&)>& change)
{
	if (timeline->IsDragging())
		Fail("The user is just moving something on the timeline. Try again in a moment.");

	Scene scene = timeline->GetScene();
	int next = nextId;
	change(scene, next);
	scene.TidyLayers();
	if (isPlaying)
		StopPlayback(false);
	SaveUndoState(L"");
	nextId = next;
	timeline->ChangeScene([&scene](Scene& current) { current = scene; });
	agentChangeTime = GetTickCount64();
	OnSceneEdited(true);
	UpdateSaveLabel();
}

QuickCut::AgentAnswer QuickCut::EditorPage::AnswerWithItems(const std::vector<int>& ids) const
{
	JsonValue list = JsonArray();
	for (int id : ids)
		list.Add(DescribeClip(id));
	JsonValue value;
	value.Set("duration", JsonNumber(timeline->GetScene().GetEndSeconds())).Set("items", list);
	AgentAnswer answer;
	answer.AddText(WriteJson(value));
	return answer;
}




QuickCut::AgentAnswer QuickCut::EditorPage::ImportForAgent(const JsonValue& arguments)
{
	std::vector<std::wstring> paths;
	JsonValue names = JsonArray();
	for (const JsonValue& entry : arguments.Find("paths")->array)
	{
		std::wstring path = Utf8ToWide(entry.string);
		std::replace(path.begin(), path.end(), L'/', L'\\');

		/* Only files of this computer and its network drives, not addresses in the internet. */
		DWORD attributes = GetFileAttributesW(path.c_str());
		if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
			Fail("There's no file " + entry.string);
		bool isKnown = false;
		for (const EditorMediaItem& item : mediaList->GetItems())
			isKnown = isKnown || (item.asset != nullptr && _wcsicmp(item.asset->info.path.c_str(), path.c_str()) == 0);
		if (isKnown == false)
			paths.push_back(path);
	}

	std::wstring problems;
	int count = paths.empty() ? 0 : ImportMediaFiles(paths, &problems);
	JsonValue value;
	value.Set("imported", JsonNumber(count));
	if (problems.empty() == false)
		value.Set("problems", JsonText(problems));
	value.Set("media", *DescribeProject().Find("media"));
	AgentAnswer answer;
	answer.isError = count == 0 && paths.empty() == false;
	answer.AddText(WriteJson(value));
	return answer;
}

QuickCut::AgentAnswer QuickCut::EditorPage::AddForAgent(const std::string& tool, const JsonValue& arguments)
{
	int added = 0;
	double start = JsonNumber(&arguments, "start", -1.0);
	if (tool == "add_clip")
	{
		const EditorMediaItem& media = FindAgentMedia(arguments);
		EditorTimelineClip clip = CreateClip(media);
		double from = JsonNumber(&arguments, "source_start", 0.0);
		CheckStart(*clip.asset, from);
		bool isStill = clip.IsStill();
		if (isStill == false)
		{
			clip.sourceStart = from;
			clip.durationSeconds = clip.sourceSeconds = std::max(0.05, clip.durationSeconds - from);
		}
		double wanted = JsonNumber(&arguments, "duration", clip.durationSeconds);
		clip.durationSeconds = clip.sourceSeconds = isStill ? wanted : std::min(wanted, clip.sourceSeconds);
		ChangeForAgent([&](Scene& scene, int& next)
		{
			added = clip.id = next++;
			bool isSound = clip.HasPicture() == false;
			if (isSound || JsonString(&arguments, "track", "main") == "overlay")
			{
				clip.startSeconds = std::max(0.0, start);
				TimelineItem item = ToItem(clip);
				scene.PutInFront(item);
				scene.items.push_back(item);
				return;
			}
			CheckTrack(scene, 0);
			PutIntoMain(scene, clip, start < 0.0 ? scene.GetClipsEnd() : start, timeline->IsMagnetOn());
		});
		return AnswerWithItems({ added });
	}

	if (tool == "add_adjustment")
	{
		TimelineItem item;
		item.kind = TimelineItemKind::Adjustment;
		item.text = Tr(L"Adjustment layer");
		item.startSeconds = std::max(0.0, start);
		item.durationSeconds = std::max(0.1, JsonNumber(&arguments, "duration", 5.0));
		ChangeForAgent([&](Scene& scene, int& next)
		{
			added = item.id = next++;
			scene.PutInFront(item);
			scene.items.push_back(item);
		});
		return AnswerWithItems({ added });
	}

	TimelineItem item;
	item.startSeconds = std::max(0.0, start);
	if (tool == "add_text")
	{
		item.kind = JsonString(&arguments, "kind", "text") == "subtitle" ? TimelineItemKind::Subtitle : TimelineItemKind::Text;
		if (item.kind == TimelineItemKind::Subtitle)
		{
			/* It looks like the ones that are there. */
			CopyTextLook(subtitleLook, item);
			item.size = 0.065f;
			item.centerY = 0.88f;
			for (const TimelineItem& other : timeline->GetScene().items)
			{
				if (other.kind != TimelineItemKind::Subtitle || other.hasOwnLook)
					continue;
				CopyTextLook(other, item);
				item.size = other.size;
				item.centerX = other.centerX;
				item.centerY = other.centerY;
				break;
			}
		}
		else if (arguments.Find("style") == nullptr)
			ApplyTextStyle(item, 0);
		item.durationSeconds = JsonNumber(&arguments, "duration", 3.0);
		ChangeText(item, arguments);
	}
	else if (JsonString(&arguments, "kind") == "sticker")
	{
		item.kind = TimelineItemKind::Sticker;
		item.stickerIndex = FindName(JsonString(&arguments, "name"), GetStickerCount(), "stickers", GetStickerName);
		item.text = Tr(GetStickerName(item.stickerIndex));
		item.color = GetStickerColor(item.stickerIndex);
		item.size = 0.3f;
		item.durationSeconds = JsonNumber(&arguments, "duration", 3.0);
		JsonValue place = JsonObject();
		for (const char* key : { "x", "y", "size" })
		{
			if (arguments.Find(key) != nullptr)
				place.Set(key, *arguments.Find(key));
		}
		ChangeText(item, place);
	}
	else
	{
		CheckFits(arguments, { "x", "y", "size" }, "sounds");
		int index = FindName(JsonString(&arguments, "name"), (int)GetLibrarySounds().size(), "sounds", [](int i) { return GetLibrarySounds()[(size_t)i].name; });
		item.kind = TimelineItemKind::Sound;
		item.asset = GetLibrarySoundAsset(index);
		if (item.asset == nullptr)
			Fail("The sound couldn't be written to the disk.");
		item.text = Tr(GetLibrarySounds()[(size_t)index].name);
		item.durationSeconds = std::min(std::max(0.1, item.asset->info.durationSeconds), JsonNumber(&arguments, "duration", 36000.0));
	}
	item.durationSeconds = std::max(0.1, item.durationSeconds);
	ChangeForAgent([&](Scene& scene, int& next)
	{
		added = item.id = next++;
		scene.PutInFront(item);
		scene.items.push_back(item);
	});
	return AnswerWithItems({ added });
}

QuickCut::AgentAnswer QuickCut::EditorPage::ChangeItemsForAgent(const JsonValue& arguments)
{
	std::vector<int> ids = ReadIds(arguments);
	if (ids.size() > 1)
		CheckFits(arguments, { "start" }, "several clips at once");
	bool isMagnetOn = timeline->IsMagnetOn();
	ChangeForAgent([&](Scene& scene, int&)
	{
		const JsonValue* start = arguments.Find("start");
		const JsonValue* duration = arguments.Find("duration");
		const JsonValue* source = arguments.Find("source_start");
		const JsonValue* speed = arguments.Find("speed");
		for (int id : ids)
		{
			int index = scene.FindClip(id);
			TimelineItem* item = scene.FindItem(id);
			if (index >= 0)
			{
				CheckTrack(scene, 0);
				EditorTimelineClip clip = scene.clips[(size_t)index];
				CheckFits(arguments, { "layer" }, "clips of the main track");
				if (source != nullptr && clip.IsStill() == false)
				{
					CheckStart(*clip.asset, source->number);
					clip.sourceStart = source->number;
					clip.sourceSeconds = std::min(clip.sourceSeconds, clip.asset->info.durationSeconds - clip.sourceStart);
				}
				if (speed != nullptr && clip.IsStill() == false)
					ChangeSpeed(clip.settings, clip.look.effectKeys, clip.sourceSeconds, (float)speed->number);
				if (clip.IsStill() == false)
					clip.durationSeconds = ClipTimeMap(clip.settings, clip.sourceSeconds).GetDuration();
				if (duration != nullptr)
					TrimClipEnd(clip, duration->number);
				ChangeSettings(clip.settings, clip.look, arguments, clip.durationSeconds, clip.HasPicture(), clip.HasSound());

				const JsonValue* transition = arguments.Find("transition");
				if (transition != nullptr)
				{
					clip.look.transition = FindTransition(transition->string);
					if (index == 0 && clip.look.transition != LookTransition::None)
						Fail("The first clip has nothing before it, so it can't have a transition.");
				}
				clip.look.transitionSeconds = (float)std::min(EditorTimeline::GetLongestTransition(clip), JsonNumber(&arguments, "transition_seconds", clip.look.transitionSeconds));
				if (start != nullptr)
				{
					scene.clips.erase(scene.clips.begin() + index);
					if (isMagnetOn)
						scene.CloseGaps();
					PutIntoMain(scene, clip, start->number, isMagnetOn);
				}
				else
					scene.clips[(size_t)index] = clip;
			}
			else if (item != nullptr)
			{
				CheckTrack(scene, Scene::GetLaneOf(*item));
				bool canTransition = item->kind == TimelineItemKind::Clip && item->asset != nullptr;
				if (canTransition == false)
					CheckFits(arguments, { "transition", "transition_seconds" }, "items other than video and picture clips");
				if (item->HasSettings() == false || item->kind == TimelineItemKind::Adjustment)
					CheckFits(arguments, { "source_start", "speed" }, "texts, stickers and adjustment layers");
				if (start != nullptr)
					item->startSeconds = start->number;
				if (source != nullptr)
				{
					if (item->asset == nullptr)
						Fail("This item has no file of its own, so it has no source_start.");
					CheckStart(*item->asset, source->number);
					item->sourceStart = source->number;
				}
				if (speed != nullptr)
				{
					double seconds = item->durationSeconds * item->settings.speed;
					ChangeSpeed(item->settings, item->look.effectKeys, seconds, (float)speed->number);
					item->durationSeconds = seconds / speed->number;
				}
				item->durationSeconds = std::max(0.1, std::min(item->GetLongestDuration(), duration != nullptr ? duration->number : item->durationSeconds));
				if (item->HasSettings() || item->kind == TimelineItemKind::Adjustment)
					ChangeSettings(item->settings, item->look, arguments, item->durationSeconds, item->kind != TimelineItemKind::Sound, item->HasSound());
				else
				{
					CheckFits(arguments, { "scale", "mirrored", "crop", "blurred_background", "volume_db", "fade_in", "fade_out", "reduce_noise", "duck", "adjust", "filter", "filter_strength", "effects", "effect_keyframes", "follow_music", "look" }, "texts and stickers");
					ChangeText(*item, arguments);
				}
				const JsonValue* layer = arguments.Find("layer");
				if (layer != nullptr && item->kind == TimelineItemKind::Sound)
					Fail("Sounds have no layer.");
				item->layer = scene.FindFreeLayer(*item, layer != nullptr ? (int)layer->number : item->layer);
				if (canTransition)
				{
					const JsonValue* transition = arguments.Find("transition");
					if (transition != nullptr)
					{
						item->look.transition = FindTransition(transition->string);
						if (item->look.transition != LookTransition::None && scene.GetTransitionPrevious(*item) == nullptr)
							Fail("This item has nothing before it on its track, so it can't have a transition.");
					}
					item->look.transitionSeconds = (float)std::max(0.1, std::min(std::max(0.1, std::min(5.0, item->durationSeconds * 0.95)), JsonNumber(&arguments, "transition_seconds", item->look.transitionSeconds)));
				}
			}
			else
				Fail("There's no clip or item with the id " + std::to_string(id) + ". See get_project.");
		}
		if (isMagnetOn)
			scene.CloseGaps();
		else
			scene.PushClips();
	});
	return AnswerWithItems(ids);
}

QuickCut::AgentAnswer QuickCut::EditorPage::CutForAgent(const std::string& tool, const JsonValue& arguments)
{
	std::vector<int> ids = ReadIds(arguments);
	auto check = [&ids](const Scene& scene)
	{
		for (int id : ids)
		{
			const TimelineItem* item = scene.FindItem(id);
			if (scene.FindClip(id) < 0 && item == nullptr)
				Fail("There's no clip or item with the id " + std::to_string(id) + ". See get_project.");
			CheckTrack(scene, item != nullptr ? Scene::GetLaneOf(*item) : 0);
		}
	};

	if (tool == "remove_items")
	{
		ChangeForAgent([&](Scene& scene, int&)
		{
			check(scene);
			auto isWanted = [&ids](int id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
			scene.clips.erase(std::remove_if(scene.clips.begin(), scene.clips.end(), [&](const EditorTimelineClip& clip) { return isWanted(clip.id); }), scene.clips.end());
			scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [&](const TimelineItem& item) { return isWanted(item.id); }), scene.items.end());
			if (timeline->IsMagnetOn())
				scene.CloseGaps();
		});
		return AnswerWithItems({});
	}

	if (tool == "cut_out")
	{
		std::vector<std::pair<double, double>> parts;
		for (const JsonValue& entry : arguments.Find("parts")->array)
		{
			if (entry.array[1].number <= entry.array[0].number)
				Fail("A part has to end after its start.");
			parts.push_back({ entry.array[0].number, entry.array[1].number });
		}
		std::sort(parts.begin(), parts.end());
		std::vector<std::pair<double, double>> joined;
		for (const std::pair<double, double>& part : parts)
		{
			if (joined.empty() == false && part.first <= joined.back().second + 0.001)
				joined.back().second = std::max(joined.back().second, part.second);
			else
				joined.push_back(part);
		}
		if (joined.front().first >= timeline->GetScene().GetEndSeconds())
			Fail("The video ends before these parts.");
		ChangeForAgent([&](Scene& scene, int& next)
		{
			RemoveParts(scene, joined, next);
			if (timeline->IsMagnetOn())
				scene.CloseGaps();
		});
		AgentAnswer answer;
		answer.AddText(WriteJson(DescribeProject()));
		return answer;
	}

	/* From the end, so the first part stays the one the times are for. */
	std::vector<double> times;
	for (const JsonValue& entry : arguments.Find("times")->array)
		times.push_back(entry.number);
	std::sort(times.rbegin(), times.rend());
	std::vector<int> touched;
	ChangeForAgent([&](Scene& scene, int& next)
	{
		check(scene);
		for (double time : times)
		{
			std::vector<int> targets;
			auto look = [&](int id, double from, double to, int lane)
			{
				bool isWanted = ids.empty() ? scene.GetLane(lane).isLocked == false : std::find(ids.begin(), ids.end(), id) != ids.end();
				if (isWanted && time > from + 0.03 && time < to - 0.03)
					targets.push_back(id);
			};
			for (const EditorTimelineClip& clip : scene.clips)
				look(clip.id, clip.startSeconds, clip.GetEndSeconds(), 0);
			for (const TimelineItem& item : scene.items)
				look(item.id, item.startSeconds, item.GetEndSeconds(), Scene::GetLaneOf(item));
			for (int id : targets)
			{
				int index = scene.FindClip(id);
				if (index >= 0)
				{
					EditorTimelineClip second;
					if (SplitClip(scene.clips[(size_t)index], second, time - scene.clips[(size_t)index].startSeconds) == false)
						continue;
					second.id = next++;
					touched.push_back(second.id);
					scene.clips.insert(scene.clips.begin() + index + 1, second);
				}
				else
				{
					TimelineItem* item = scene.FindItem(id);
					TimelineItem second;
					if (SplitItem(*item, second, time - item->startSeconds) == false)
						continue;
					second.id = next++;
					touched.push_back(second.id);
					scene.items.push_back(second);
				}
				if (std::find(touched.begin(), touched.end(), id) == touched.end())
					touched.push_back(id);
			}
		}
		if (touched.empty())
			Fail("Nothing is at these times, or a cut is there already.");
	});
	return AnswerWithItems(touched);
}

QuickCut::AgentAnswer QuickCut::EditorPage::ShowFramesToAgent(const JsonValue& arguments)
{
	int width = (int)JsonNumber(&arguments, "width", 640.0);
	std::shared_ptr<MediaAsset> asset;
	if (arguments.Find("media") != nullptr)
	{
		asset = FindAgentMedia(arguments).asset;
		if (asset->info.mediaType == MediaType::Audio)
			Fail("This file has no picture.");
	}
	else if (timeline->GetScene().GetEndSeconds() <= 0.0)
		Fail("There's nothing on the timeline yet.");

	wchar_t folder[MAX_PATH] = {};
	GetTempPathW(MAX_PATH, folder);
	std::wstring path = std::wstring(folder) + L"QuickCutFrame" + std::to_wstring(GetCurrentProcessId()) + L".jpg";
	AgentAnswer answer;
	for (const JsonValue& time : arguments.Find("times")->array)
	{
		MediaDecodedFrame frame;
		double end = asset != nullptr ? asset->info.durationSeconds : timeline->GetScene().GetEndSeconds();
		bool isStill = asset != nullptr && asset->info.mediaType == MediaType::Image;
		if (isStill == false && time.number > end)
			Fail("The " + std::string(asset != nullptr ? "file" : "video") + " ends at " + WriteJson(JsonNumber(end)) + " seconds.");
		double seconds = isStill ? 0.0 : std::min(time.number, std::max(0.0, end - 0.05));
		bool isDone = asset != nullptr ? DecodeMediaFrame(asset->info.path, asset->info, seconds, width, width, frame) : RenderTimelineFrame(seconds, width, width, frame);
		if (isDone == false || frame.pixels.empty() || SaveMediaFrameToJpeg(frame, path) == false)
			Fail("The picture at " + WriteJson(time) + " seconds couldn't be made.");

		std::vector<unsigned char> bytes;
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
		if (file != INVALID_HANDLE_VALUE)
		{
			DWORD count = 0;
			bytes.resize(GetFileSize(file, nullptr));
			ReadFile(file, bytes.data(), (DWORD)bytes.size(), &count, nullptr);
			bytes.resize(count);
			CloseHandle(file);
		}
		DeleteFileW(path.c_str());
		answer.AddText("At " + WriteJson(time) + " s:");
		answer.AddPicture(bytes, "image/jpeg");
	}
	return answer;
}




QuickCut::AgentAnswer QuickCut::EditorPage::StartAgentTask(const std::string& name, const std::wstring& title, const std::function<bool(FileTask&, std::wstring&)>& run, const std::function<void(AgentTask&)>& finish)
{
	if (fileTask != nullptr)
		Fail("QuickCut is still working on something else. Only one such task runs at a time, wait for it with get_task.");

	int id = nextAgentTask++;
	std::shared_ptr<std::wstring> problem = std::make_shared<std::wstring>();
	StartFileTask(title, [run, problem](FileTask& task) { return run(task, *problem); }, [this, id, finish, problem](bool isDone)
	{
		AgentTask& task = agentTasks[id];
		task.work = nullptr;
		if (isDone)
			finish(task);
		else
			task.problem = problem->empty() ? "The task was stopped." : ToUtf8(*problem);
	});
	agentTasks[id].name = name;
	agentTasks[id].work = fileTask;
	JsonValue value;
	value.Set("task", JsonNumber(id)).Set("state", JsonText(std::string("running")));
	AgentAnswer answer;
	answer.AddText(WriteJson(value));
	return answer;
}

QuickCut::AgentAnswer QuickCut::EditorPage::FindMomentsForAgent(const JsonValue& arguments)
{
	struct Search
	{
		int id = 0;
		std::shared_ptr<MediaAsset> asset;
		double start = 0.0;
		double seconds = 0.0;
		int audioTrack = 0;
		std::vector<std::pair<double, double>> parts; // Of the file.
	};

	std::string kind = JsonString(&arguments, "kind");
	bool isForSound = kind == "pauses" || kind == "beats";
	std::vector<int> ids = ReadIds(arguments);
	std::shared_ptr<std::vector<Search>> searches = std::make_shared<std::vector<Search>>();
	const Scene& scene = timeline->GetScene();
	auto add = [&](int id, const std::shared_ptr<MediaAsset>& asset, double start, double seconds, const ClipSettings& settings, bool isUsual)
	{
		bool isWanted = ids.empty() ? isUsual : std::find(ids.begin(), ids.end(), id) != ids.end();
		if (isWanted == false || asset == nullptr || settings.isDisabled || (isForSound ? asset->info.hasAudio || asset->info.mediaType == MediaType::Audio : asset->info.mediaType == MediaType::Video) == false)
			return;
		searches->push_back({ id, asset, start, seconds, settings.audioTrack, {} });
	};
	for (const EditorTimelineClip& clip : scene.clips)
		add(clip.id, clip.asset, clip.sourceStart, clip.sourceSeconds, clip.settings, kind != "beats");
	for (const TimelineItem& item : scene.items)
	{
		if (item.HasSettings())
			add(item.id, item.asset, item.sourceStart, item.durationSeconds * item.settings.speed, item.settings, kind == "beats");
	}
	if (searches->empty())
		Fail("There's no clip on the timeline that this could be looked for in.");

	QuietSettings quiet;
	quiet.shortestQuiet = std::max(0.03, JsonNumber(&arguments, "shortest", quiet.shortestQuiet));
	StutterSettings stutter;
	stutter.shortest = JsonNumber(&arguments, "shortest", stutter.shortest);
	stutter.longest = JsonNumber(&arguments, "longest", stutter.longest);
	return StartAgentTask("find_moments", Tr(L"Searching for an AI agent"), [=](FileTask& task, std::wstring& problem)
	{
		for (size_t i = 0; i < searches->size(); i++)
		{
			Search& search = (*searches)[i];
			auto report = [&](float part) { task.progress = ((float)i + part) / (float)searches->size(); };
			if (kind == "pauses")
			{
				std::shared_ptr<const std::vector<float>> peaks = GetSoundPeaks(*search.asset, search.audioTrack, true);
				if (peaks != nullptr)
					search.parts = FindQuietParts(*peaks, search.asset->info.durationSeconds, search.start, search.start + search.seconds, quiet);
			}
			else if (kind == "stutters")
			{
				StutterReport found;
				if (FindStutters(search.asset->info, search.start, search.seconds, found, task.isCanceled, report) == false)
				{
					problem = task.isCanceled ? L"" : L"The file couldn't be read.";
					return false;
				}
				search.parts = found.Get(stutter);
			}
			else if (kind == "scenes")
			{
				for (double time : FindSceneChanges(search.asset->info, search.start, search.seconds, task.isCanceled, report))
					search.parts.push_back({ time, time });
			}
			else
			{
				for (float time : QuickCut::FindBeats(search.asset->info, task.isCanceled))
				{
					if (time >= search.start && time <= search.start + search.seconds)
						search.parts.push_back({ time, time });
				}
			}
			if (task.isCanceled)
				return false;
			report(1.0f);
		}
		return true;
	}, [this, searches, kind](AgentTask& task)
	{
		/* The clips may have moved meanwhile, so the times are those of now. */
		std::vector<std::pair<double, double>> parts;
		for (const Search& search : *searches)
		{
			const Scene& now = timeline->GetScene();
			int index = now.FindClip(search.id);
			const TimelineItem* item = now.FindItem(search.id);
			if (index < 0 && item == nullptr)
				continue;
			const ClipSettings& settings = index >= 0 ? now.clips[(size_t)index].settings : item->settings;
			double start = index >= 0 ? now.clips[(size_t)index].startSeconds : item->startSeconds;
			double end = index >= 0 ? now.clips[(size_t)index].GetEndSeconds() : item->GetEndSeconds();
			double source = index >= 0 ? now.clips[(size_t)index].sourceStart : item->sourceStart;
			double seconds = index >= 0 ? now.clips[(size_t)index].sourceSeconds : item->durationSeconds * item->settings.speed;
			ClipTimeMap map(settings, seconds);
			for (const std::pair<double, double>& part : search.parts)
			{
				double from = std::max(start, start + map.ToLocal(part.first - source));
				double to = std::min(end, start + map.ToLocal(part.second - source));
				if (to >= from && to - from >= (part.first == part.second ? 0.0 : 0.02))
					parts.push_back({ from, to });
			}
		}
		std::sort(parts.begin(), parts.end());
		JsonValue list = JsonArray();
		bool isList = kind == "scenes" || kind == "beats";
		for (const std::pair<double, double>& part : parts)
		{
			JsonValue pair = JsonArray();
			pair.Add(JsonNumber(part.first)).Add(JsonNumber(part.second));
			list.Add(isList ? JsonNumber(part.first) : pair);
		}
		task.result = JsonObject();
		task.result.Set("kind", JsonText(kind)).Set(isList ? "times" : "parts", list);
	});
}

QuickCut::AgentAnswer QuickCut::EditorPage::ListenForAgent(const JsonValue& arguments)
{
	CaptionRequest request;
	request.sounds = CollectSounds(timeline->GetScene(), true);
	request.totalSeconds = timeline->GetScene().GetEndSeconds();
	request.language = Utf8ToWide(JsonString(&arguments, "language", "auto"));
	const std::vector<CaptionLanguage>& languages = GetCaptionLanguages();
	if (std::none_of(languages.begin(), languages.end(), [&](const CaptionLanguage& language) { return language.code == request.language; }))
		Fail("This language isn't known. Use its code, such as en, or auto.");
	if (request.sounds.empty())
		Fail("There's no sound on the timeline.");

	/* Nothing is downloaded without asking the user. */
	request.model = captionRequest.model;
	for (int i = 0; GetMissingCaptionMegabytes(request.model) > 0; i++)
	{
		if (i >= (int)GetCaptionModels().size())
			Fail("The speech recognition isn't on this computer yet. Ask the user to start it once in QuickCut: Subtitles > Automatic.");
		request.model = i;
	}

	bool isOnlyRead = IsTrue(arguments, "only_transcript");
	bool isWithWords = IsTrue(arguments, "words");
	std::shared_ptr<std::vector<Caption>> captions = std::make_shared<std::vector<Caption>>();
	double end = request.totalSeconds;
	return StartAgentTask("create_subtitles", Tr(L"Listening for an AI agent"), [=](FileTask& task, std::wstring& problem)
	{
		return CreateCaptions(request, *captions, problem, task.isCanceled, [&task](const std::wstring&, float progress) { task.progress = progress; });
	}, [=, this](AgentTask& task)
	{
		JsonValue list = JsonArray();
		for (const Caption& caption : *captions)
		{
			JsonValue entry;
			entry.Set("start", JsonNumber(caption.startSeconds)).Set("end", JsonNumber(caption.endSeconds)).Set("text", JsonText(caption.text));
			JsonValue words = JsonArray();
			for (const CaptionWord& word : caption.words)
			{
				JsonValue one = JsonArray();
				one.Add(JsonNumber(word.startSeconds)).Add(JsonNumber(word.endSeconds)).Add(JsonText(word.text));
				words.Add(one);
			}
			if (isWithWords)
				entry.Set("words", words);
			list.Add(entry);
		}
		task.result = JsonObject();
		task.result.Set("sentences", list);
		if (isOnlyRead || captions->empty())
			return;
		isCaptionReplacing = true;
		AddCaptions(*captions, 0.0, end);
		agentChangeTime = GetTickCount64();
		UpdateSaveLabel();
	});
}

QuickCut::AgentAnswer QuickCut::EditorPage::TranslateForAgent(const JsonValue& arguments)
{
	std::vector<int> ids;
	std::vector<Caption> captions = GetSubtitleCaptions(ids);
	if (ids.empty())
		Fail("There are no subtitles yet. Use create_subtitles or add_text first.");
	if (Translator::GetSourceLanguages().empty())
		Fail("The translator is missing on this computer. You can translate the texts yourself with change_items.");

	std::wstring all;
	for (const Caption& caption : captions)
		all += caption.text + L' ';
	std::wstring to = Utf8ToWide(JsonString(&arguments, "to"));
	std::wstring from = Utf8ToWide(JsonString(&arguments, "from"));
	if (from.empty())
		from = Translator::FindLanguage(all);
	if (from.empty())
		Fail("The language of the subtitles isn't clear, give it with from.");
	if (Translator::CanTranslate(from, to) == false)
	{
		std::string known;
		for (const std::wstring& code : Translator::GetTargetLanguages(from))
			known += (known.empty() ? "" : ", ") + ToUtf8(code);
		Fail(known.empty() ? "The translator can't read this language (" + ToUtf8(from) + "). You can translate the texts yourself with change_items." : "From " + ToUtf8(from) + " it can translate into: " + known + ".");
	}

	bool isBelow = IsTrue(arguments, "keep_original");
	std::shared_ptr<std::vector<Caption>> translated = std::make_shared<std::vector<Caption>>();
	return StartAgentTask("translate_subtitles", Tr(L"Translating the subtitles"), [=](FileTask& task, std::wstring& problem)
	{
		return Translator::Translate(captions, from, to, *translated, problem, task.isCanceled, [&task](float progress) { task.progress = progress; });
	}, [=, this](AgentTask& task)
	{
		ApplyTranslation(ids, captions, *translated, isBelow);
		JsonValue list = JsonArray();
		for (const Caption& caption : *translated)
		{
			JsonValue entry;
			entry.Set("start", JsonNumber(caption.startSeconds)).Set("end", JsonNumber(caption.endSeconds)).Set("text", JsonText(caption.text));
			list.Add(entry);
		}
		task.result = JsonObject();
		task.result.Set("from", JsonText(ToUtf8(from))).Set("to", JsonText(ToUtf8(to))).Set("sentences", list);
		agentChangeTime = GetTickCount64();
		UpdateSaveLabel();
	});
}

QuickCut::AgentAnswer QuickCut::EditorPage::ExportForAgent(const JsonValue& arguments)
{
	if (exportJob != nullptr)
		Fail("An export is running already.");
	if (timeline->GetScene().GetEndSeconds() <= 0.0)
		Fail("There's nothing on the timeline yet.");

	std::wstring path = Utf8ToWide(JsonString(&arguments, "path"));
	std::replace(path.begin(), path.end(), L'/', L'\\');
	size_t slash = path.find_last_of(L'\\');
	size_t dot = path.find_last_of(L'.');
	if (path.size() < 4 || (path[1] != L':' && path.compare(0, 2, L"\\\\") != 0) || slash == std::wstring::npos || dot == std::wstring::npos || dot <= slash + 1)
		Fail("Give the full path of the new file, for example C:\\Videos\\result.mp4.");

	std::wstring extension = path.substr(dot);
	EditorExportRequest request;
	request.directory = path.substr(0, slash);
	request.name = path.substr(slash + 1, dot - slash - 1);
	request.durationSeconds = timeline->GetScene().GetEndSeconds();
	request.encoder = hardwareEncoder;
	static const wchar_t* const extensions[] = { L".mp4", L".mov", L".mkv", L".webm" };
	bool isKnown = false;
	for (int i = 0; i < 4; i++)
	{
		if (_wcsicmp(extension.c_str(), extensions[i]) == 0)
		{
			request.formatIndex = i;
			isKnown = true;
		}
	}
	if (_wcsicmp(extension.c_str(), L".gif") == 0)
	{
		request.videoEnabled = false;
		request.audioEnabled = false;
		request.gifEnabled = true;
		isKnown = true;
	}
	if (_wcsicmp(extension.c_str(), L".apng") == 0)
	{
		request.videoEnabled = false;
		request.audioEnabled = false;
		request.apngEnabled = true;
		isKnown = true;
	}
	if (isKnown == false)
		Fail("The file has to end with .mp4, .mov, .mkv, .webm, .gif or .apng.");
	int height = (int)JsonNumber(&arguments, "height", 1080.0);
	request.resolutionIndex = (int)(std::find(std::begin(kExportResolutionSides), std::end(kExportResolutionSides), height) - std::begin(kExportResolutionSides));
	double frameRate = JsonNumber(&arguments, "fps", 60.0);
	auto nearest = [](const int* values, int count, double wanted)
	{
		int best = 0;
		for (int i = 1; i < count; i++)
		{
			if (std::fabs((double)values[i] - wanted) < std::fabs((double)values[best] - wanted))
				best = i;
		}
		return best;
	};
	for (int i = 0; i < kExportFrameRateCount; i++)
	{
		if (std::fabs(kExportFrameRateValues[i] - frameRate) < std::fabs(kExportFrameRateValues[request.frameRateIndex] - frameRate))
			request.frameRateIndex = i;
	}
	if (request.gifEnabled)
	{
		/* GIF and APNG have smaller sizes and frame rates of their own. */
		request.gifResolutionIndex = nearest(kExportGifResolutionSides, 4, (double)height);
		request.gifFrameRateIndex = nearest(kExportGifFpsValues, 6, frameRate);
	}
	if (request.apngEnabled)
	{
		request.apngResolutionIndex = nearest(kExportApngResolutionSides, 5, (double)height);
		request.apngFrameRateIndex = nearest(kExportGifFpsValues, 6, frameRate);
	}
	std::string quality = JsonString(&arguments, "quality", "normal");
	request.bitrateMode = quality == "small" ? 0 : quality == "high" ? 2 : 1;
	request.FitTogether(ExportFieldId::Format);

	std::wstring file = GetExportFiles(request).front();
	for (const EditorMediaItem& item : mediaList->GetItems())
	{
		if (item.asset != nullptr && _wcsicmp(item.asset->info.path.c_str(), file.c_str()) == 0)
			Fail("This file is used in the project itself. Choose another name.");
	}
	if (GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES && IsTrue(arguments, "overwrite") == false)
		Fail("There's already a file with this name. Choose another one, or ask the user whether it may be replaced.");

	QueuedExport prepared;
	if (PrepareExport(request, prepared) == false)
		Fail("The export couldn't be started.");
	if (exportProgressPopup != nullptr && window != nullptr)
		window->ClosePopup(exportProgressPopup);
	exportProgressPopup = nullptr;
	RunExport(prepared);
	UpdateExportButton();

	int id = nextAgentTask++;
	agentTasks[id].name = "export_video";
	agentTasks[id].job = exportJob;
	JsonValue value;
	value.Set("task", JsonNumber(id)).Set("state", JsonText(std::string("running"))).Set("path", JsonText(file));
	AgentAnswer answer;
	answer.AddText(WriteJson(value));
	return answer;
}

QuickCut::AgentAnswer QuickCut::EditorPage::GetTaskForAgent(const std::string& tool, const JsonValue& arguments)
{
	int id = (int)JsonNumber(&arguments, "task");
	auto found = agentTasks.find(id);
	if (found == agentTasks.end())
		Fail("There's no task with this number. Tasks end when QuickCut is closed.");

	AgentTask& task = found->second;
	if (tool == "cancel_task")
	{
		if (task.job != nullptr)
			task.job->cancelRequested = true;
		if (task.work != nullptr)
			task.work->isCanceled = true;
	}
	if (task.job != nullptr && task.job->finished)
	{
		const MediaExportResult& result = task.job->result;
		task.result = JsonObject();
		if (result.ok)
			task.result.Set("path", JsonText(GetExportFiles(task.job->request).front()));
		else
			task.problem = result.cancelled ? "The export was canceled." : "The export failed: " + ToUtf8(result.error);
		task.job = nullptr;
	}

	AgentAnswer answer;
	answer.isRunning = task.job != nullptr || task.work != nullptr;
	answer.isError = answer.isRunning == false && task.problem.empty() == false;
	JsonValue value;
	value.Set("task", JsonNumber(id)).Set("tool", JsonText(task.name)).Set("state", JsonText(std::string(answer.isRunning ? "running" : answer.isError ? "failed" : "done")));
	if (answer.isRunning)
		value.Set("percent", JsonNumber(std::floor((task.job != nullptr ? task.job->progress.load() : task.work->progress.load()) * 100.0)));
	else if (answer.isError)
		value.Set("problem", JsonText(task.problem));
	else
		value.Set("result", task.result);
	answer.AddText(WriteJson(value));
	return answer;
}

QuickCut::AgentAnswer QuickCut::EditorPage::SetProjectForAgent(const JsonValue& arguments)
{
	std::vector<int> ids = ReadIds(arguments, "select");
	for (int id : ids)
	{
		if (timeline->GetScene().FindClip(id) < 0 && timeline->GetScene().FindItem(id) == nullptr)
			Fail("There's no clip or item with the id " + std::to_string(id) + ". See get_project.");
	}
	const JsonValue* markers = arguments.Find("markers");
	if (markers != nullptr)
	{
		ChangeForAgent([&](Scene& scene, int&)
		{
			scene.markers.clear();
			for (const JsonValue& entry : markers->array)
				scene.markers.push_back({ JsonNumber(&entry, "time"), FindMarkerColor(JsonString(&entry, "color", "turquoise")), Utf8ToWide(JsonString(&entry, "name")) });
			std::sort(scene.markers.begin(), scene.markers.end(), [](const TimelineMarker& a, const TimelineMarker& b) { return a.seconds < b.seconds; });
		});
	}
	const JsonValue* aspect = arguments.Find("aspect");
	for (int i = 0; aspect != nullptr && i < 11; i++)
	{
		if (aspect->string == aspectNames[i])
			SetPreviewAspect(i);
	}
	if (arguments.Find("select") != nullptr)
		timeline->SelectMany(ids);
	if (arguments.Find("playhead") != nullptr)
	{
		if (isPlaying)
			StopPlayback(false);
		SeekTo((float)std::min(timeline->GetScene().GetEndSeconds(), JsonNumber(&arguments, "playhead")));
		timeline->ShowPlayhead();
	}
	AgentAnswer answer;
	answer.AddText(WriteJson(DescribeProject()));
	return answer;
}




static QuickCut::JsonValue ListPresets(const std::string& kind, const std::string& query)
{
	using namespace QuickCut;
	std::wstring search = Utf8ToWide(query);
	JsonValue names = JsonArray();
	auto add = [&names, &search](const wchar_t* name) { if (IsLibraryNameFound(name, L"", search)) names.Add(JsonText(std::wstring(name))); };
	if (kind == "filters")
	{
		for (int i = 1; i < GetLookFilterCount(); i++)
			add(GetLookFilterName(i));
	}
	else if (kind == "effects")
	{
		for (int i = 0; i < (int)LookEffect::Count; i++)
			add(GetLookEffectName((LookEffect)i));
	}
	else if (kind == "transitions")
	{
		for (int i = 1; i < (int)LookTransition::Count; i++)
			add(GetLookTransitionName((LookTransition)i));
	}
	else if (kind == "looks")
	{
		for (const ReadyLook& look : GetReadyLooks())
			add(look.name);
	}
	else if (kind == "text_styles")
	{
		for (const TextStyleInfo& style : GetTextStyles())
			add(style.name);
		for (const TrendTextInfo& style : GetTrendTexts())
			add(style.name);
	}
	else if (kind == "stickers")
	{
		for (int i = 0; i < GetStickerCount(); i++)
			add(GetStickerName(i));
	}
	else if (kind == "sounds")
	{
		for (const LibrarySound& sound : GetLibrarySounds())
		{
			if (IsLibraryNameFound(sound.name, L"", search) == false)
				continue;
			JsonValue entry;
			entry.Set("name", JsonText(std::wstring(sound.name))).Set("kind", JsonText(std::string(sound.isMusic ? "music" : "effect"))).Set("duration", JsonNumber(sound.seconds));
			names.Add(entry);
		}
	}
	else
	{
		/* The animations for the start and the end are the same. A combo has its own list for clips; texts still loop. */
		JsonValue groups;
		if (kind == "clip_animations")
		{
			names = JsonArray();
			for (const ClipAnimationInfo& info : GetClipAnimations(ClipAnimationKind::In))
				add(info.name);
			groups.Set("in_and_out", names);
			names = JsonArray();
			for (const ClipAnimationInfo& info : GetClipAnimations(ClipAnimationKind::Combo))
				add(info.name);
			groups.Set("combo", names);
		}
		else
		{
			for (int part : { 0, 2 })
			{
				names = JsonArray();
				for (const TextAnimationInfo& info : GetTextAnimations((TextAnimationKind)part))
					add(info.name);
				groups.Set(part == 0 ? "in_and_out" : "loop", names);
			}
		}
		return groups;
	}
	return names;
}

QuickCut::AgentAnswer QuickCut::EditorPage::RunAgentTool(const std::string& tool, const JsonValue& arguments)
{
	CrashReport::NoteAction(L"agent " + Utf8ToWide(tool));
	try
	{
		if (tool == "import_media")
			return ImportForAgent(arguments);
		if (tool == "add_clip" || tool == "add_text" || tool == "add_from_library" || tool == "add_adjustment")
			return AddForAgent(tool, arguments);
		if (tool == "change_items")
			return ChangeItemsForAgent(arguments);
		if (tool == "split" || tool == "remove_items" || tool == "cut_out")
			return CutForAgent(tool, arguments);
		if (tool == "view_frames")
			return ShowFramesToAgent(arguments);
		if (tool == "find_moments")
			return FindMomentsForAgent(arguments);
		if (tool == "create_subtitles")
			return ListenForAgent(arguments);
		if (tool == "translate_subtitles")
			return TranslateForAgent(arguments);
		if (tool == "export_video")
			return ExportForAgent(arguments);
		if (tool == "get_task" || tool == "cancel_task")
			return GetTaskForAgent(tool, arguments);
		if (tool == "set_project")
			return SetProjectForAgent(arguments);

		AgentAnswer answer;
		if (tool == "list_presets")
			answer.AddText(WriteJson(ListPresets(JsonString(&arguments, "kind"), JsonString(&arguments, "query"))));
		else if (tool == "undo" || tool == "redo")
		{
			if (timeline->IsDragging())
				Fail("The user is just moving something on the timeline. Try again in a moment.");
			int done = 0;
			for (int wanted = (int)JsonNumber(&arguments, "steps", 1.0); done < wanted && (tool == "undo" ? undoStates : redoStates).empty() == false; done++)
				tool == "undo" ? Undo() : Redo();
			if (done == 0)
				Fail("There's nothing to " + tool + ".");
			agentChangeTime = GetTickCount64();
			UpdateSaveLabel();
			answer.AddText(WriteJson(DescribeProject()));
		}
		else if (tool == "save_project")
		{
			if (SaveProject() == false)
				Fail("The project couldn't be saved.");
			answer.AddText("Saved.");
		}
		else
			answer.AddText(WriteJson(DescribeProject()));
		return answer;
	}
	catch (const AgentProblem& problem)
	{
		return AgentAnswer::Problem(problem.text);
	}
}
