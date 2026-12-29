#include "Scene.h"

#include "GraphicsCard.h"
#include "LookPainter.h"

#include <algorithm>
#include <cmath>
#include <set>






double QuickCut::EditorTimelineClip::GetEndSeconds() const
{
	return startSeconds + durationSeconds;
}

bool QuickCut::EditorTimelineClip::HasPicture() const
{
	return asset != nullptr && asset->info.mediaType != MediaType::Audio;
}

bool QuickCut::EditorTimelineClip::HasSound() const
{
	return asset != nullptr && (asset->info.mediaType == MediaType::Audio || (asset->info.mediaType == MediaType::Video && asset->info.hasAudio));
}

bool QuickCut::EditorTimelineClip::IsStill() const
{
	return asset == nullptr || asset->info.mediaType == MediaType::Image;
}

double QuickCut::EditorTimelineClip::ToFile(double localSeconds) const
{
	return IsStill() ? localSeconds : sourceStart + ClipTimeMap(settings, sourceSeconds).ToSource(localSeconds);
}

double QuickCut::SceneVisual::ToFile(double localSeconds) const
{
	bool isStill = asset == nullptr || asset->info.mediaType == MediaType::Image;
	return isStill ? localSeconds : sourceStart + ClipTimeMap(*settings, sourceSeconds).ToSource(localSeconds);
}




QuickCut::LaneState QuickCut::Scene::GetLane(int lane) const
{
	auto found = lanes.find(lane);
	return found != lanes.end() ? found->second : LaneState();
}

double QuickCut::Scene::GetClipsEnd() const
{
	double end = 0.0;
	for (const EditorTimelineClip& clip : clips)
		end = std::max(end, clip.GetEndSeconds());
	return end;
}

double QuickCut::Scene::GetEndSeconds() const
{
	double end = GetClipsEnd();
	for (const TimelineItem& item : items)
		end = std::max(end, item.GetEndSeconds());
	return end;
}

int QuickCut::Scene::FindClipAt(double seconds) const
{
	for (int i = 0; i < (int)clips.size(); i++)
	{
		if (seconds >= clips[(size_t)i].startSeconds - 0.0001 && seconds < clips[(size_t)i].GetEndSeconds() - 0.0001)
			return i;
	}

	return -1;
}

int QuickCut::Scene::FindClip(int id) const
{
	for (int i = 0; i < (int)clips.size(); i++)
	{
		if (clips[(size_t)i].id == id)
			return i;
	}

	return -1;
}

const QuickCut::TimelineItem* QuickCut::Scene::FindItem(int id) const
{
	for (const TimelineItem& item : items)
	{
		if (item.id == id)
			return &item;
	}

	return nullptr;
}

QuickCut::TimelineItem* QuickCut::Scene::FindItem(int id)
{
	return const_cast<TimelineItem*>(((const Scene*)this)->FindItem(id));
}

int QuickCut::Scene::GetLaneOf(const TimelineItem& item)
{
	return item.kind == TimelineItemKind::Sound ? soundLanes + item.layer : item.layer;
}

void QuickCut::Scene::PushClips()
{
	double end = 0.0;
	for (EditorTimelineClip& clip : clips)
	{
		clip.startSeconds = std::max(clip.startSeconds, end);
		end = clip.GetEndSeconds();
	}
}

void QuickCut::Scene::CloseGaps()
{
	double start = 0.0;
	for (EditorTimelineClip& clip : clips)
	{
		clip.startSeconds = start;
		start += clip.durationSeconds;
	}
}

void QuickCut::Scene::ClearDetachedTransitions()
{
	for (size_t i = 0; i < clips.size(); i++)
	{
		EditorTimelineClip& clip = clips[i];
		if (clip.look.transition == LookTransition::None)
			continue;

		bool hasCut = i > 0 && std::fabs(clips[i - 1].GetEndSeconds() - clip.startSeconds) < 0.05 && clip.HasPicture() && clips[i - 1].HasPicture();
		if (hasCut == false)
			clip.look.transition = LookTransition::None;
	}

	for (TimelineItem& item : items)
	{
		if (item.look.transition != LookTransition::None && GetTransitionPrevious(item) == nullptr)
			item.look.transition = LookTransition::None;
	}
}

bool QuickCut::Scene::IsLayerFree(bool isSound, int layer, double start, double end, int ignoredId) const
{
	if (isSound == false && layer == 0)
		return false; // The main track only has clips.

	return std::none_of(items.begin(), items.end(), [=](const TimelineItem& item)
	{
		return item.id != ignoredId && (item.kind == TimelineItemKind::Sound) == isSound && item.layer == layer && item.startSeconds < end - 0.001 && item.GetEndSeconds() > start + 0.001;
	});
}

/* The wished layer, or the next one away from the main track that has room. */
int QuickCut::Scene::FindFreeLayer(const TimelineItem& item, int layer) const
{
	bool isSound = item.kind == TimelineItemKind::Sound;
	int step = isSound || layer >= 0 ? 1 : -1;
	if (isSound == false && layer == 0)
		layer = 1;
	while (IsLayerFree(isSound, layer, item.startSeconds, item.GetEndSeconds(), item.id) == false)
		layer += step;
	return layer;
}

void QuickCut::Scene::PutInFront(TimelineItem& item) const
{
	item.layer = 0;
	for (const TimelineItem& other : items)
	{
		bool isSameTime = other.startSeconds < item.GetEndSeconds() - 0.001 && other.GetEndSeconds() > item.startSeconds + 0.001;
		if (item.IsVisual() && other.IsVisual() && isSameTime)
			item.layer = std::max(item.layer, other.layer);
	}

	/* Subtitles stay together on one track, other things go in front of everything. */
	if (item.kind == TimelineItemKind::Subtitle)
	{
		for (const TimelineItem& other : items)
		{
			if (other.kind == TimelineItemKind::Subtitle)
				item.layer = other.layer - 1;
		}
	}
	item.layer = FindFreeLayer(item, item.IsVisual() ? item.layer + 1 : 0);
}

void QuickCut::Scene::TidyLayers()
{
	std::set<int> above;
	std::set<int> behind;
	std::set<int> sounds;
	for (const TimelineItem& item : items)
		(item.kind == TimelineItemKind::Sound ? sounds : item.layer > 0 ? above : behind).insert(item.kind == TimelineItemKind::Sound || item.layer > 0 ? item.layer : -item.layer);

	auto getNumber = [](const std::set<int>& used, int layer) { return (int)std::distance(used.begin(), used.find(layer)); };
	std::map<int, LaneState> states;
	for (int lane : { 0, mainSoundLane })
		states[lane] = GetLane(lane);
	for (TimelineItem& item : items)
	{
		LaneState state = GetLane(GetLaneOf(item));
		if (item.kind == TimelineItemKind::Sound)
			item.layer = getNumber(sounds, item.layer);
		else if (item.layer > 0)
			item.layer = getNumber(above, item.layer) + 1;
		else
			item.layer = -getNumber(behind, -item.layer) - 1;
		states[GetLaneOf(item)] = state;
	}
	lanes = states;
}

bool QuickCut::Scene::GetVisual(int id, SceneVisual& visual) const
{
	int index = FindClip(id);
	if (index >= 0)
	{
		const EditorTimelineClip& clip = clips[(size_t)index];
		visual = { clip.id, clip.asset, &clip.look, &clip.settings, clip.startSeconds, clip.durationSeconds, clip.sourceStart, clip.sourceSeconds };
		return clip.HasPicture();
	}

	const TimelineItem* item = FindItem(id);
	if (item == nullptr || item->kind != TimelineItemKind::Clip || item->asset == nullptr)
		return false;

	visual = { item->id, item->asset, &item->look, &item->settings, item->startSeconds, item->durationSeconds, item->sourceStart, item->durationSeconds * item->settings.speed };
	return true;
}

std::vector<QuickCut::SceneVisual> QuickCut::Scene::GetVisualsAt(double seconds) const
{
	std::vector<SceneVisual> visuals;
	SceneVisual visual;
	int clip = FindClipAt(seconds);
	if (clip >= 0 && GetLane(0).isHidden == false && clips[(size_t)clip].settings.isDisabled == false && GetVisual(clips[(size_t)clip].id, visual))
		visuals.push_back(visual);
	for (const TimelineItem& item : items)
	{
		if (item.IsActiveAt(seconds) && item.settings.isDisabled == false && GetLane(GetLaneOf(item)).isHidden == false && GetVisual(item.id, visual))
			visuals.push_back(visual);
	}

	return visuals;
}

static double GetCenteredTransitionLength(double seconds, double afterDuration, double beforeDuration)
{
	return std::min(seconds, 2.0 * std::min(afterDuration, beforeDuration) * 0.95);
}

double QuickCut::Scene::GetTransitionPart(int clipIndex, double seconds) const
{
	if (clipIndex <= 0 || clipIndex >= (int)clips.size())
		return -1.0;
	const EditorTimelineClip& clip = clips[(size_t)clipIndex];
	const EditorTimelineClip& before = clips[(size_t)clipIndex - 1];
	if (clip.look.transition == LookTransition::None || clip.HasPicture() == false || before.HasPicture() == false)
		return -1.0;

	double length = GetCenteredTransitionLength(clip.look.transitionSeconds, clip.durationSeconds, before.durationSeconds);
	if (length <= 0.0001)
		return -1.0;
	double local = seconds - (clip.startSeconds - length * 0.5);
	return local >= 0.0 && local < length ? local / length : -1.0;
}

double QuickCut::Scene::GetItemTransitionPart(const TimelineItem& item, double seconds) const
{
	if (item.kind != TimelineItemKind::Clip || item.asset == nullptr || item.look.transition == LookTransition::None)
		return -1.0;

	const TimelineItem* before = GetTransitionPrevious(item);
	if (before == nullptr)
		return -1.0;
	double length = GetCenteredTransitionLength(item.look.transitionSeconds, item.durationSeconds, before->durationSeconds);
	if (length <= 0.0001)
		return -1.0;
	double local = seconds - (item.startSeconds - length * 0.5);
	return local >= 0.0 && local < length ? local / length : -1.0;
}

/* The picture clip on the same track that ends where this one begins. */
const QuickCut::TimelineItem* QuickCut::Scene::GetTransitionPrevious(const TimelineItem& item) const
{
	if (item.kind != TimelineItemKind::Clip || item.asset == nullptr)
		return nullptr;

	const TimelineItem* best = nullptr;
	for (const TimelineItem& other : items)
	{
		if (other.id == item.id || other.kind != TimelineItemKind::Clip || other.asset == nullptr || GetLaneOf(other) != GetLaneOf(item))
			continue;
		if (std::fabs(other.GetEndSeconds() - item.startSeconds) < 0.05 && (best == nullptr || other.startSeconds > best->startSeconds))
			best = &other;
	}
	return best;
}

bool QuickCut::Scene::GetActiveTransition(int lane, double seconds, ActiveTransition& active) const
{
	if (lane == 0)
	{
		for (int i = 1; i < (int)clips.size(); i++)
		{
			const EditorTimelineClip& after = clips[(size_t)i];
			const EditorTimelineClip& before = clips[(size_t)i - 1];
			if (after.look.transition == LookTransition::None || after.HasPicture() == false || before.HasPicture() == false || after.settings.isDisabled || before.settings.isDisabled)
				continue;
			if (std::fabs(before.GetEndSeconds() - after.startSeconds) >= 0.05)
				continue;
			double length = GetCenteredTransitionLength(after.look.transitionSeconds, after.durationSeconds, before.durationSeconds);
			if (length <= 0.0001)
				continue;
			double local = seconds - (after.startSeconds - length * 0.5);
			if (local < 0.0 || local >= length)
				continue;
			if (GetVisual(before.id, active.from) == false || GetVisual(after.id, active.to) == false)
				continue;
			active.fromTime = std::min(seconds, before.startSeconds + std::max(0.0, before.durationSeconds - 0.04));
			active.toTime = std::max(seconds, after.startSeconds);
			active.part = local / length;
			active.transition = after.look.transition;
			return true;
		}
		return false;
	}

	std::vector<const TimelineItem*> laneItems;
	for (const TimelineItem& item : items)
	{
		if (item.kind == TimelineItemKind::Clip && item.asset != nullptr && GetLaneOf(item) == lane)
			laneItems.push_back(&item);
	}
	std::sort(laneItems.begin(), laneItems.end(), [](const TimelineItem* a, const TimelineItem* b) { return a->startSeconds < b->startSeconds; });
	for (size_t i = 1; i < laneItems.size(); i++)
	{
		const TimelineItem* after = laneItems[i];
		const TimelineItem* before = laneItems[i - 1];
		if (after->look.transition == LookTransition::None || after->settings.isDisabled || before->settings.isDisabled)
			continue;
		if (std::fabs(before->GetEndSeconds() - after->startSeconds) >= 0.05)
			continue;
		double length = GetCenteredTransitionLength(after->look.transitionSeconds, after->durationSeconds, before->durationSeconds);
		if (length <= 0.0001)
			continue;
		double local = seconds - (after->startSeconds - length * 0.5);
		if (local < 0.0 || local >= length)
			continue;
		if (GetVisual(before->id, active.from) == false || GetVisual(after->id, active.to) == false)
			continue;
		active.fromTime = std::min(seconds, before->startSeconds + std::max(0.0, before->durationSeconds - 0.04));
		active.toTime = std::max(seconds, after->startSeconds);
		active.part = local / length;
		active.transition = after->look.transition;
		return true;
	}
	return false;
}

bool QuickCut::Scene::GetTransitionOther(const SceneVisual& visual, double seconds, SceneVisual& other, double& otherTime) const
{
	int lane = 0;
	if (FindClip(visual.id) < 0)
	{
		const TimelineItem* item = FindItem(visual.id);
		if (item == nullptr)
			return false;
		lane = GetLaneOf(*item);
	}
	ActiveTransition active;
	if (GetActiveTransition(lane, seconds, active) == false)
		return false;
	if (visual.id == active.from.id)
	{
		other = active.to;
		otherTime = active.toTime;
		return true;
	}
	if (visual.id == active.to.id)
	{
		other = active.from;
		otherTime = active.fromTime;
		return true;
	}
	return false;
}

bool QuickCut::Scene::NeedsRenderer(bool isWithEnhancing) const
{
	bool hasChangedClip = GetLane(0).isHidden == false && std::any_of(clips.begin(), clips.end(), [isWithEnhancing](const EditorTimelineClip& clip)
	{
		return clip.HasPicture() && (clip.settings.ChangesPicture() || clip.settings.ChangesTime() || clip.settings.isDenoised || clip.settings.isDeflickered || (isWithEnhancing ? clip.settings.IsEnhanced() : clip.settings.areFramesGenerated) || clip.look.transition >= LookTransition::Dissolve);
	});
	return hasChangedClip || std::any_of(items.begin(), items.end(), [this](const TimelineItem& item)
	{
		return item.IsVisual() && GetLane(GetLaneOf(item)).isHidden == false && (item.kind == TimelineItemKind::Clip || item.kind == TimelineItemKind::Adjustment || item.layer < 0 || item.HasChangingLook());
	});
}




namespace QuickCut
{
	/* Both parts keep the values they have at the cut, also when there's no keyframe there. */
	static void SplitKeyframes(KeyframeTracks& first, KeyframeTracks& second, int propertyCount, double seconds)
	{
		KeyframeTracks source = first;
		first.Clear();
		second.Clear();
		for (int i = 0; i < propertyCount; i++)
		{
			const std::vector<Keyframe>* track = source.GetTrack(i);
			if (track == nullptr)
				continue;

			float value = source.GetValue(i, seconds, 0.0f);
			auto copy = [i](KeyframeTracks& target, const Keyframe& keyframe, double offset)
			{
				/* Set gives new keyframes the movement of the one before, so the right one is put into the track itself. */
				target.Set(i, keyframe.seconds - offset, keyframe.value);
				target.SetEasing(i, keyframe.seconds - offset, keyframe.easing, keyframe.curve);
			};
			KeyframeEasing easing = KeyframeEasing::Linear;
			EasingCurve curves[2];
			for (size_t j = 0; j + 1 < track->size(); j++)
			{
				const Keyframe& from = (*track)[j];
				const Keyframe& to = (*track)[j + 1];
				if (from.easing == KeyframeEasing::Custom && seconds > from.seconds + KeyframeTracks::tolerance && seconds < to.seconds - KeyframeTracks::tolerance)
					from.curve.Split((float)((seconds - from.seconds) / (to.seconds - from.seconds)), curves[0], curves[1]);
				else if (from.easing == KeyframeEasing::Custom && std::fabs(seconds - from.seconds) <= KeyframeTracks::tolerance)
					curves[1] = from.curve;
			}
			for (const Keyframe& keyframe : *track)
			{
				if (keyframe.seconds < seconds - KeyframeTracks::tolerance)
				{
					copy(first, keyframe, 0.0);
					easing = keyframe.easing;
					bool isLast = &keyframe == &track->back() || (&keyframe + 1)->seconds > seconds + KeyframeTracks::tolerance;
					if (isLast && easing == KeyframeEasing::Custom)
						first.SetEasing(i, keyframe.seconds, easing, curves[0]);
				}
				else if (keyframe.seconds > seconds + KeyframeTracks::tolerance)
					copy(second, keyframe, seconds);
				else
					easing = keyframe.easing;
			}
			copy(first, { seconds, value, easing, curves[1] }, 0.0);
			copy(second, { seconds, value, easing, curves[1] }, seconds);
		}
	}

	static void SplitSettings(ClipSettings& first, ClipSettings& second, double seconds)
	{
		SplitKeyframes(first.keyframes, second.keyframes, (int)ClipProperty::Count, seconds);
		first.fadeOutSeconds = 0.0f;
		second.fadeInSeconds = 0.0f;
		first.animations[1] = 0;
		second.animations[0] = 0;
	}

	/* The part of a speed curve between two places. */
	static CurvePoints CutCurve(const CurvePoints& points, float from, float to)
	{
		CurvePoints result = { { 0.0f, GetCurveValue(points, from) } };
		for (const std::pair<float, float>& point : points)
		{
			if (point.first > from + 0.005f && point.first < to - 0.005f)
				result.push_back({ (point.first - from) / (to - from), point.second });
		}
		result.push_back({ 1.0f, GetCurveValue(points, to) });
		return result;
	}

	static void CutClip(EditorTimelineClip& clip, double sourceFrom, double sourceTo)
	{
		double length = std::max(0.0001, clip.sourceSeconds);
		if (clip.settings.speedCurve != SpeedCurve::None && sourceFrom >= -0.0001 && sourceTo <= length + 0.0001)
		{
			CurvePoints points = clip.settings.speedPoints.empty() ? GetSpeedCurvePoints(clip.settings.speedCurve) : clip.settings.speedPoints;
			clip.settings.speedPoints = CutCurve(points, (float)(sourceFrom / length), (float)(sourceTo / length));
			clip.settings.speedCurve = SpeedCurve::Custom;
		}
		clip.sourceStart += sourceFrom;
		clip.sourceSeconds = sourceTo - sourceFrom;
		clip.durationSeconds = ClipTimeMap(clip.settings, clip.sourceSeconds).GetDuration();
	}
}

bool QuickCut::SplitClip(EditorTimelineClip& first, EditorTimelineClip& second, double localSeconds)
{
	if (localSeconds < 0.05 || localSeconds > first.durationSeconds - 0.05)
		return false;

	second = first;
	SplitSettings(first.settings, second.settings, localSeconds);
	SplitKeyframes(first.look.effectKeys, second.look.effectKeys, (int)LookEffect::Count, localSeconds);
	second.look.transition = LookTransition::None;
	if (first.IsStill())
	{
		second.durationSeconds = second.sourceSeconds = first.durationSeconds - localSeconds;
		first.durationSeconds = first.sourceSeconds = localSeconds;
	}
	else
	{
		double cut = ClipTimeMap(first.settings, first.sourceSeconds).ToSource(localSeconds);
		CutClip(second, cut, second.sourceSeconds);
		CutClip(first, 0.0, cut);
	}
	second.startSeconds = first.GetEndSeconds();
	return true;
}

bool QuickCut::SplitItem(TimelineItem& first, TimelineItem& second, double localSeconds)
{
	if (localSeconds < 0.05 || localSeconds > first.durationSeconds - 0.05)
		return false;

	second = first;
	SplitKeyframes(first.keyframes, second.keyframes, (int)ItemProperty::Count, localSeconds);
	SplitSettings(first.settings, second.settings, localSeconds);
	SplitKeyframes(first.look.effectKeys, second.look.effectKeys, (int)LookEffect::Count, localSeconds);
	second.look.transition = LookTransition::None;
	second.startSeconds = first.startSeconds + localSeconds;
	second.trackStart = first.trackStart + localSeconds;
	for (std::pair<float, float>& word : second.wordTimes)
	{
		word.first -= (float)localSeconds;
		word.second -= (float)localSeconds;
	}
	first.textSettings.animations[1] = 0; // The way in stays with the first part, the way out with the second one.
	second.textSettings.animations[0] = 0;
	second.durationSeconds = first.durationSeconds - localSeconds;
	second.sourceStart = first.sourceStart + localSeconds * first.settings.speed;
	first.durationSeconds = localSeconds;
	return true;
}

void QuickCut::TrimClipStart(EditorTimelineClip& clip, double localSeconds)
{
	double end = clip.GetEndSeconds();
	if (clip.IsStill())
	{
		clip.durationSeconds = std::max(0.1, clip.durationSeconds - localSeconds);
		clip.sourceSeconds = clip.durationSeconds;
		localSeconds = end - clip.startSeconds - clip.durationSeconds;
	}
	else
	{
		ClipTimeMap map(clip.settings, clip.sourceSeconds);
		double cut = localSeconds >= 0.0 ? map.ToSource(localSeconds) : localSeconds * (map.HasCurve() ? 1.0f : map.GetSpeed());
		cut = std::max(-clip.sourceStart, std::min(clip.sourceSeconds - 0.1, cut));
		double before = clip.durationSeconds;
		CutClip(clip, cut, clip.sourceSeconds);
		localSeconds = before - clip.durationSeconds;
	}
	clip.startSeconds = end - clip.durationSeconds;
	clip.settings.keyframes.Shift(-localSeconds);
	clip.look.effectKeys.Shift(-localSeconds);
}

void QuickCut::TrimClipEnd(EditorTimelineClip& clip, double newDuration)
{
	newDuration = std::max(0.1, newDuration);
	if (clip.IsStill())
	{
		clip.durationSeconds = clip.sourceSeconds = newDuration;
		return;
	}

	ClipTimeMap map(clip.settings, clip.sourceSeconds);
	double longest = clip.asset->info.durationSeconds - clip.sourceStart;
	double length = newDuration <= clip.durationSeconds ? map.ToSource(newDuration) : clip.sourceSeconds + (newDuration - clip.durationSeconds) * (map.HasCurve() ? 1.0f : map.GetSpeed());
	CutClip(clip, 0.0, std::max(0.05, std::min(longest, length)));
}




namespace QuickCut
{
	/* What was found out about the other file is of no use any more. */
	static void ForgetFile(ClipSettings& settings)
	{
		settings.audioTrack = 0;
		settings.isPlaceholder = false;
		settings.isStabilized = false;
		settings.motion = nullptr;
		settings.smoothMotion = nullptr;
		settings.track = nullptr;
		settings.beats = nullptr;
	}
}

void QuickCut::PutAsset(EditorTimelineClip& clip, const std::shared_ptr<MediaAsset>& asset)
{
	clip.asset = asset;
	clip.name = asset->info.fileName;
	clip.sourceStart = 0.0;
	clip.cameras = nullptr;
	clip.camera = 0;
	ForgetFile(clip.settings);
	if (clip.IsStill())
	{
		clip.sourceSeconds = clip.durationSeconds;
		return;
	}

	/* The speed says how much of the file is needed for the same time. */
	double needed = clip.durationSeconds / std::max(0.0001, ClipTimeMap(clip.settings, 1.0).GetDuration());
	clip.sourceSeconds = std::max(0.05, std::min(needed, asset->info.durationSeconds));
	clip.durationSeconds = ClipTimeMap(clip.settings, clip.sourceSeconds).GetDuration();
}

void QuickCut::PutAsset(TimelineItem& item, const std::shared_ptr<MediaAsset>& asset)
{
	item.asset = asset;
	item.text = asset->info.fileName;
	item.sourceStart = 0.0;
	ForgetFile(item.settings);
	item.durationSeconds = std::max(0.1, std::min(item.durationSeconds, item.GetLongestDuration()));
}

LightWinUI3::Color QuickCut::GetMarkerColor(int index)
{
	static const Color colors[markerColorCount] = { Color::FromArgb(255, 0, 200, 215), Color::FromArgb(255, 240, 74, 74), Color::FromArgb(255, 250, 176, 38), Color::FromArgb(255, 86, 204, 94), Color::FromArgb(255, 150, 104, 245), Color::FromArgb(255, 236, 96, 176) };
	return colors[std::max(0, std::min(markerColorCount - 1, index))];
}

bool QuickCut::LinkSettings::Includes(const TimelineItem& item) const
{
	switch (item.kind)
	{
		case TimelineItemKind::Text: return hasTexts;
		case TimelineItemKind::Subtitle: return hasSubtitles;
		case TimelineItemKind::Sticker: return hasStickers;
		case TimelineItemKind::Clip: return hasOverlays;
		default: return hasSounds;
	}
}

namespace QuickCut
{
	/* The words of a subtitle that are said in this part of it are taken out of its text too. */
	static void RemoveWords(TimelineItem& item, double from, double to)
	{
		std::vector<std::wstring> words(1);
		for (wchar_t character : item.text)
		{
			if (character != L' ' && character != L'\n')
				words.back() += character;
			else if (words.back().empty() == false)
				words.push_back(L"");
		}
		if (words.back().empty())
			words.pop_back();
		bool isKnown = words.size() == item.wordTimes.size() && words.empty() == false;

		std::vector<std::pair<float, float>> times;
		std::wstring text;
		for (size_t i = 0; i < item.wordTimes.size(); i++)
		{
			std::pair<float, float> time = item.wordTimes[i];
			double middle = (time.first + time.second) * 0.5;
			if (middle >= from && middle <= to)
				continue;

			for (float* moment : { &time.first, &time.second })
				*moment = (float)(*moment >= to ? *moment - (to - from) : std::min((double)*moment, from));
			times.push_back(time);
			if (isKnown)
				text += (text.empty() ? L"" : L" ") + words[i];
		}
		if (isKnown)
			item.text = text;
		item.wordTimes = times;
	}

	static void RemovePart(Scene& scene, double from, double to, int& nextId)
	{
		const double tiny = 0.05; // Shorter pieces can't stand alone.
		double length = to - from;
		if (scene.GetLane(0).isLocked == false)
		{
			std::vector<EditorTimelineClip> clips;
			for (EditorTimelineClip clip : scene.clips)
			{
				if (clip.GetEndSeconds() <= from + tiny)
				{
					clips.push_back(clip);
					continue;
				}

				EditorTimelineClip rest;
				bool hasRest = true;
				bool isInside = clip.startSeconds < to - tiny;
				if (clip.startSeconds < from - tiny)
				{
					hasRest = SplitClip(clip, rest, from - clip.startSeconds);
					clips.push_back(clip);
					rest.id = nextId++;
				}
				else
					rest = clip;
				if (hasRest && isInside)
				{
					if (rest.GetEndSeconds() <= to + tiny)
						continue;
					TrimClipStart(rest, to - rest.startSeconds);
				}
				if (hasRest)
				{
					rest.startSeconds = std::max(from, rest.startSeconds - length);
					clips.push_back(rest);
				}
			}
			scene.clips = clips;
		}

		std::vector<TimelineItem> items;
		for (TimelineItem item : scene.items)
		{
			double end = item.GetEndSeconds();
			if (end <= from + 0.001 || scene.GetLane(Scene::GetLaneOf(item)).isLocked)
			{
				items.push_back(item);
				continue;
			}
			if (item.startSeconds >= to - 0.001)
			{
				item.startSeconds -= length;
				items.push_back(item);
				continue;
			}
			if (item.kind == TimelineItemKind::Sound)
			{
				item.startSeconds = std::min(item.startSeconds, from);
				items.push_back(item);
				continue;
			}
			if (item.startSeconds >= from - tiny && end <= to + tiny)
				continue;

			if (item.kind == TimelineItemKind::Clip)
			{
				TimelineItem rest = item;
				bool hasFront = item.startSeconds < from - tiny && SplitItem(item, rest, from - item.startSeconds);
				if (hasFront)
				{
					items.push_back(item);
					rest.id = nextId++;
				}
				if (end > to + tiny)
				{
					double moved = to - rest.startSeconds;
					rest.sourceStart += moved * rest.settings.speed;
					rest.durationSeconds -= moved;
					rest.ShiftContents(moved);
					rest.startSeconds = std::max(from, to - length);
					items.push_back(rest);
				}
				continue;
			}

			double local = std::max(0.0, from - item.startSeconds);
			double removed = std::min(end, to) - std::max(item.startSeconds, from);
			bool isSubtitle = item.kind == TimelineItemKind::Subtitle;
			RemoveWords(item, local, local + removed);
			if (item.startSeconds > from)
				item.startSeconds = from;
			item.durationSeconds -= removed;
			if (item.durationSeconds > 0.08 && (isSubtitle == false || item.text.empty() == false))
				items.push_back(item);
		}
		scene.items = items;

		std::vector<TimelineMarker> markers;
		for (TimelineMarker marker : scene.markers)
		{
			if (marker.seconds > from && marker.seconds < to)
				continue;
			if (marker.seconds >= to)
				marker.seconds -= length;
			markers.push_back(marker);
		}
		scene.markers = markers;
	}
}

void QuickCut::RemoveParts(Scene& scene, const std::vector<std::pair<double, double>>& parts, int& nextId)
{
	/* From the end, so the times of the others stay right. */
	for (size_t i = parts.size(); i-- > 0;)
	{
		if (parts[i].second - parts[i].first > 0.02)
			RemovePart(scene, parts[i].first, parts[i].second, nextId);
	}
	for (TimelineItem& item : scene.items)
		item.layer = scene.FindFreeLayer(item, item.layer);
	scene.TidyLayers();
}

void QuickCut::MoveLinkedItems(const Scene& before, Scene& scene, const LinkSettings& links)
{
	if (links.isOn == false)
		return;

	std::vector<int> removed;
	std::vector<int> moved;
	for (TimelineItem& item : scene.items)
	{
		/* Only what wasn't changed itself. */
		const TimelineItem* old = before.FindItem(item.id);
		int host = old != nullptr && links.Includes(item) && std::fabs(old->startSeconds - item.startSeconds) < 0.0001 ? before.FindClipAt(item.startSeconds) : -1;
		if (host < 0)
			continue;

		const EditorTimelineClip& oldClip = before.clips[(size_t)host];
		int index = scene.FindClip(oldClip.id);
		if (index < 0)
		{
			if (scene.FindItem(oldClip.id) == nullptr)
				removed.push_back(item.id);
			continue;
		}

		/* The same picture can be somewhere else in the clip now, after it was cut off or got another speed. */
		double local = item.startSeconds - oldClip.startSeconds;
		auto findLocal = [&](const EditorTimelineClip& clip)
		{
			return clip.IsStill() || clip.asset != oldClip.asset ? local : ClipTimeMap(clip.settings, clip.sourceSeconds).ToLocal(std::max(0.0, std::min(clip.sourceSeconds, oldClip.ToFile(local) - clip.sourceStart)));
		};
		double start = scene.clips[(size_t)index].startSeconds + std::max(0.0, std::min(scene.clips[(size_t)index].durationSeconds, findLocal(scene.clips[(size_t)index])));

		/* When the clip was cut in two, the picture may be in the new part of it. */
		double behind = scene.clips[(size_t)index].GetEndSeconds() - scene.clips[(size_t)index].startSeconds;
		for (const EditorTimelineClip& part : scene.clips)
		{
			if (part.asset != oldClip.asset || before.FindClip(part.id) >= 0)
				continue;
			double file = oldClip.ToFile(local);
			bool isInside = part.IsStill() ? local >= behind && local < behind + part.durationSeconds : file >= part.sourceStart - 0.001 && file < part.sourceStart + part.sourceSeconds;
			if (isInside == false)
				continue;
			start = part.startSeconds + (part.IsStill() ? local - behind : findLocal(part));
			break;
		}
		if (std::fabs(start - item.startSeconds) < 0.0005)
			continue;
		item.startSeconds = start;
		moved.push_back(item.id);
	}

	if (removed.empty() && moved.empty())
		return;
	scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [&removed](const TimelineItem& item) { return std::find(removed.begin(), removed.end(), item.id) != removed.end(); }), scene.items.end());
	for (int id : moved)
	{
		TimelineItem* item = scene.FindItem(id);
		item->layer = scene.FindFreeLayer(*item, item->layer);
	}
	scene.TidyLayers();
}




QuickCut::Scene QuickCut::CutScene(const Scene& scene, double from, double to)
{
	Scene result = scene;
	result.clips.clear();
	result.items.clear();
	result.markers.clear();
	for (EditorTimelineClip clip : scene.clips)
	{
		if (clip.GetEndSeconds() <= from + 0.01 || clip.startSeconds >= to - 0.01)
			continue;

		if (clip.GetEndSeconds() > to)
			TrimClipEnd(clip, to - clip.startSeconds);
		if (clip.startSeconds < from)
		{
			clip.look.transition = LookTransition::None;
			clip.settings.animations[0] = 0;
			TrimClipStart(clip, from - clip.startSeconds);
		}
		clip.startSeconds = std::max(0.0, clip.startSeconds - from);
		result.clips.push_back(clip);
	}

	for (TimelineItem item : scene.items)
	{
		if (item.GetEndSeconds() <= from + 0.01 || item.startSeconds >= to - 0.01)
			continue;

		item.durationSeconds = std::min(item.GetEndSeconds(), to) - item.startSeconds;
		double moved = from - item.startSeconds;
		if (moved > 0.0)
		{
			item.startSeconds = from;
			item.durationSeconds -= moved;
			item.sourceStart += moved * item.settings.speed;
			item.ShiftContents(moved);
			item.look.transition = LookTransition::None;
			item.settings.animations[0] = 0;
			item.textSettings.animations[0] = 0;
		}
		item.startSeconds -= from;
		result.items.push_back(item);
	}
	return result;
}




void QuickCut::SceneRenderer::PaintVisual(const SceneVisual& visual, double seconds, const MediaDecodedFrame* frame, int width, int height, std::vector<BYTE>& canvas, std::vector<BYTE>* covered)
{
	if (frame == nullptr || frame->width <= 0)
		return;

	double local = std::max(0.0, std::min(visual.durationSeconds, seconds - visual.startSeconds));
	ClipRenderer& renderer = renderers[visual.id];
	renderer.card = card != nullptr ? card : isOnCard ? GraphicsCard::Get() : nullptr;
	renderer.longestExposure = isOnCard ? 12 : 32;
	const ClipLook* lookToApply = applyLooks && visual.look != nullptr && visual.look->ChangesPicture() ? visual.look : nullptr;
	renderer.Render(*visual.settings, local, visual.ToFile(local), visual.durationSeconds, frame->width, frame->height, frame->pixels, width, height, canvas, visual.asset != nullptr && visual.asset->info.mediaType == MediaType::Video && visual.asset->info.hasAlpha == false, lookToApply, covered);
	if (renderer.card == nullptr)
		card = nullptr; // It failed, so it isn't asked again.
}

void QuickCut::SceneRenderer::PaintItem(const TimelineItem& item, double seconds, const FrameSource& getFrame, int width, int height, std::vector<BYTE>& canvas, std::vector<BYTE>* covered)
{
	if (item.kind == TimelineItemKind::Clip)
	{
		SceneVisual visual = { item.id, item.asset, &item.look, &item.settings, item.startSeconds, item.durationSeconds, item.sourceStart, item.durationSeconds * item.settings.speed };
		if (item.asset != nullptr)
			PaintVisual(visual, seconds, getFrame(visual, seconds), width, height, canvas, covered);
		return;
	}

	if (item.kind == TimelineItemKind::Adjustment)
	{
		/* What's there so far is the picture it works on. */
		double local = std::max(0.0, seconds - item.startSeconds);
		below = canvas;
		ApplyLookToFrame(item.look, local, width, height, below);
		ClipRenderer& renderer = renderers[item.id];
		renderer.card = card != nullptr ? card : isOnCard ? GraphicsCard::Get() : nullptr;
		renderer.Render(item.settings, local, local, item.durationSeconds, width, height, below, width, height, canvas);
		return;
	}

	Gdiplus::Bitmap bitmap(width, height, width * 4, PixelFormat32bppRGB, canvas.data());
	Gdiplus::Graphics graphics(&bitmap);
	PaintTimelineItem(graphics, item.At(seconds), Rect(0.0f, 0.0f, (float)width, (float)height), std::max(0.0, seconds - item.startSeconds));
	graphics.Flush();

	/* Texts and stickers have no easy shape to tell where they are, so the same drawing into an empty picture shows it. */
	if (covered != nullptr)
	{
		std::vector<BYTE> alpha((size_t)width * height * 4, 0);
		Gdiplus::Bitmap alphaBitmap(width, height, width * 4, PixelFormat32bppARGB, alpha.data());
		Gdiplus::Graphics alphaGraphics(&alphaBitmap);
		alphaGraphics.Clear(Gdiplus::Color(0, 0, 0, 0));
		PaintTimelineItem(alphaGraphics, item.At(seconds), Rect(0.0f, 0.0f, (float)width, (float)height), std::max(0.0, seconds - item.startSeconds));
		alphaGraphics.Flush();
		BYTE* cover = covered->data();
		for (size_t i = 0; i < (size_t)width * height; i++)
		{
			if (alpha[i * 4 + 3] > 8)
				cover[i] = 255;
		}
	}
}

	namespace QuickCut
	{
	/* A picture above the main track that fills the whole frame with no transparency: everything below it can't be seen. */
	static bool CoversCanvasOpaquely(const SceneVisual& visual, double timelineSeconds, int width, int height)
	{
		if (visual.asset == nullptr || visual.look == nullptr || visual.settings == nullptr)
			return false;

		const MediaInfo& info = visual.asset->info;
		if (info.mediaType != MediaType::Video || info.hasAlpha || info.width <= 0 || info.height <= 0)
			return false;

		const ClipSettings& settings = *visual.settings;
		if (settings.isKeyed || settings.IsCropped() || (settings.isMasked && settings.mask.IsUsed()))
			return false;

		double local = std::max(0.0, std::min(visual.durationSeconds, timelineSeconds - visual.startSeconds));
		if (settings.isBlended && (settings.blendMode != BlendMode::Normal || settings.Get(ClipProperty::Opacity, local) < 99.9f))
			return false;

		ClipPlacement placement = GetClipPlacement(settings, local, visual.ToFile(local), visual.durationSeconds, (float)info.width / info.height, (float)width / height);
		if (std::fabs(placement.rotation) > 0.001f)
			return false;

		const float epsilon = 0.002f;
		if (placement.centerX - placement.width * 0.5f > epsilon || placement.centerX + placement.width * 0.5f < 1.0f - epsilon)
			return false;
		if (placement.centerY - placement.height * 0.5f > epsilon || placement.centerY + placement.height * 0.5f < 1.0f - epsilon)
			return false;

		AnimationState animation = GetAnimationState(settings, local, visual.durationSeconds);
		return animation.opacity >= 0.999f && animation.wipe >= 0.999f && animation.blur <= 0.0005f && animation.tear <= 0.0f && animation.flash <= 0.002f;
	}

	static bool CoversCanvasOpaquely(const TimelineItem& item, double seconds, int width, int height)
	{
		if (item.kind != TimelineItemKind::Clip || item.asset == nullptr)
			return false;
		SceneVisual visual = { item.id, item.asset, &item.look, &item.settings, item.startSeconds, item.durationSeconds, item.sourceStart, item.durationSeconds * item.settings.speed };
		return CoversCanvasOpaquely(visual, seconds, width, height);
	}
	}

	/* From the back to the front. During a transition both clips are painted onto what's behind them, and the results are mixed. */
	void QuickCut::SceneRenderer::Render(const Scene& scene, double seconds, int width, int height, const FrameSource& getFrame, std::vector<BYTE>& canvas, std::vector<BYTE>* covered)
	{
		/* A video that fills the canvas and has nothing to change is just its own picture, which overwrites everything before it. */
		auto isPlainFullFrame = [this](const SceneVisual& visual, int width, int height)
		{
			if (visual.asset == nullptr || visual.settings == nullptr)
				return false;
			const MediaInfo& info = visual.asset->info;
			if (info.mediaType != MediaType::Video || info.hasAlpha || info.width != width || info.height != height || visual.settings->ChangesPicture())
				return false;
			return applyLooks == false || visual.look == nullptr || visual.look->ChangesPicture() == false;
		};

	canvas.resize((size_t)width * height * 4);
	if (covered != nullptr)
		covered->assign((size_t)width * height, 0);

	std::vector<const TimelineItem*> order;
	for (const TimelineItem& item : scene.items)
	{
		if (item.IsVisual() && item.settings.isDisabled == false && item.IsActiveAt(seconds) && scene.GetLane(Scene::GetLaneOf(item)).isHidden == false)
			order.push_back(&item);
	}
	std::stable_sort(order.begin(), order.end(), [](const TimelineItem* a, const TimelineItem* b) { return a->layer < b->layer; });

	/* What a full opaque picture on an upper track covers never shows, so neither the main clip nor the layers below it are drawn. */
	size_t startIndex = 0;
	bool skipMain = false;
	for (size_t k = order.size(); k-- > 0;)
	{
		if (order[k]->layer < 0)
			continue;
		int lane = Scene::GetLaneOf(*order[k]);
		if (lane != 0)
		{
			Scene::ActiveTransition probe;
			if (scene.GetActiveTransition(lane, seconds, probe))
			{
				/* Two full pictures mixed together cover the canvas just as well as one of them. */
				if (CoversCanvasOpaquely(probe.from, probe.fromTime, width, height) && CoversCanvasOpaquely(probe.to, probe.toTime, width, height))
				{
					startIndex = 0;
					while (startIndex < order.size() && Scene::GetLaneOf(*order[startIndex]) != lane)
						startIndex++;
					skipMain = true;
					break;
				}
				continue;
			}
		}
		if (CoversCanvasOpaquely(*order[k], seconds, width, height))
		{
			startIndex = k;
			skipMain = true;
			break;
		}
	}

	/* A transition plays half before and half after its cut, with both pictures taken at this time. */
	auto paintTransition = [&](const Scene::ActiveTransition& active)
	{
		below = canvas;
		PaintVisual(active.from, active.fromTime, getFrame(active.from, active.fromTime), width, height, below, active.part < 0.999 ? covered : nullptr);
		PaintVisual(active.to, active.toTime, getFrame(active.to, active.toTime), width, height, canvas, active.part > 0.001 ? covered : nullptr);
		MixTransition(active.transition, (float)active.part, width, height, below, canvas, mixed);
		canvas.swap(mixed);
	};

	std::map<int, Scene::ActiveTransition> laneTransitions;
	std::set<int> checkedLanes;
	std::set<int> paintedLanes;
	auto paintItemWithTransition = [&](const TimelineItem* item) -> bool
	{
		int lane = Scene::GetLaneOf(*item);
		if (lane == 0)
			return false;
		if (checkedLanes.insert(lane).second)
		{
			Scene::ActiveTransition active;
			if (scene.GetActiveTransition(lane, seconds, active))
				laneTransitions[lane] = active;
		}
		auto found = laneTransitions.find(lane);
		if (found == laneTransitions.end())
			return false;
		if (paintedLanes.insert(lane).second)
			paintTransition(found->second);
		return true;
	};

	Scene::ActiveTransition mainActive;
	bool hasMainTransition = scene.GetLane(0).isHidden == false && scene.GetActiveTransition(0, seconds, mainActive);
	int mainIndex = -1;
	SceneVisual mainVisual;
	bool hasMainClip = false;
	if (hasMainTransition == false)
	{
		mainIndex = scene.FindClipAt(seconds);
		hasMainClip = mainIndex >= 0 && scene.GetLane(0).isHidden == false && scene.GetVisual(scene.clips[(size_t)mainIndex].id, mainVisual) && mainVisual.settings->isDisabled == false;
	}
	bool plainMain = skipMain == false && hasMainTransition == false && hasMainClip && isPlainFullFrame(mainVisual, width, height);

	/* An opaque full canvas picture covers everything below it, so the black base isn't needed before it. */
	if (skipMain == false && plainMain == false)
		std::fill_n((unsigned int*)canvas.data(), (size_t)width * height, 0xFF000000u);
	if (order.empty() && hasMainTransition == false && hasMainClip == false)
		return;

	size_t next = startIndex;
	for (; next < order.size() && order[next]->layer < 0; next++)
	{
		/* The plain main clip fills the canvas afterwards, so nothing behind it can be seen. */
		if (plainMain)
			continue;
		if (paintItemWithTransition(order[next]) == false)
			PaintItem(*order[next], seconds, getFrame, width, height, canvas, covered);
	}

	if (skipMain == false && hasMainTransition)
		paintTransition(mainActive);
	else if (skipMain == false && hasMainClip)
		PaintVisual(mainVisual, seconds, getFrame(mainVisual, seconds), width, height, canvas, covered);

	for (; next < order.size(); next++)
	{
		if (paintItemWithTransition(order[next]) == false)
			PaintItem(*order[next], seconds, getFrame, width, height, canvas, covered);
	}
	if ((plainMain && next == order.size()) || (skipMain && order.size() == 1))
		return;
	for (size_t i = 3; i < canvas.size(); i += 4)
		canvas[i] = 255;
}

void QuickCut::SceneRenderer::Forget()
{
	renderers.clear();
}
