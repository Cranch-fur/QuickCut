#include "Editor.h"

#include "ProjectFile.h"
#include "Settings.h"
#include "Upscaler.h"

#include <algorithm>
#include <cmath>



namespace
{
	/* The transition at the start of a clip or of an item on another layer, as long as it really is. */
	double GetClipTransitionLength(const QuickCut::Scene& scene, int index)
	{
		if (index <= 0 || index >= (int)scene.clips.size())
			return 0.0;
		const QuickCut::EditorTimelineClip& after = scene.clips[(size_t)index];
		const QuickCut::EditorTimelineClip& before = scene.clips[(size_t)index - 1];
		if (after.look.transition == QuickCut::LookTransition::None || after.HasPicture() == false || before.HasPicture() == false)
			return 0.0;
		return std::min((double)after.look.transitionSeconds, 2.0 * std::min(after.durationSeconds, before.durationSeconds) * 0.95);
	}

	double GetItemTransitionLength(const QuickCut::Scene& scene, const QuickCut::TimelineItem& item)
	{
		if (item.kind != QuickCut::TimelineItemKind::Clip || item.asset == nullptr || item.look.transition == QuickCut::LookTransition::None)
			return 0.0;
		const QuickCut::TimelineItem* before = scene.GetTransitionPrevious(item);
		if (before == nullptr)
			return 0.0;
		return std::min((double)item.look.transitionSeconds, 2.0 * std::min(item.durationSeconds, before->durationSeconds) * 0.95);
	}

	bool ClipTransitionOverlaps(const QuickCut::Scene& scene, int index, double from, double to)
	{
		double length = GetClipTransitionLength(scene, index);
		if (length <= 0.0001)
			return false;
		double start = scene.clips[(size_t)index].startSeconds;
		return start - length * 0.5 < to && start + length * 0.5 > from;
	}

	bool ItemTransitionOverlaps(const QuickCut::Scene& scene, const QuickCut::TimelineItem& item, double from, double to)
	{
		double length = GetItemTransitionLength(scene, item);
		if (length <= 0.0001)
			return false;
		return item.startSeconds - length * 0.5 < to && item.startSeconds + length * 0.5 > from;
	}

	/* Keyframes of the sound of a clip don't change its picture. */
	bool HasVisualKeyframes(const QuickCut::ClipSettings& settings)
	{
		for (int property = 0; property < (int)QuickCut::ClipProperty::Count; property++)
		{
			if (property != (int)QuickCut::ClipProperty::Volume && settings.keyframes.HasTrack(property))
				return true;
		}
		return false;
	}

	/* The way in only works at the start of a clip, the way out only at its end. A second far from them doesn't depend on them. */
	void ClearInactiveAnimations(QuickCut::ClipSettings& settings, double localFrom, double localTo, double duration)
	{
		const QuickCut::ClipSettings plain;
		double inSeconds = std::min((double)settings.animationSeconds[0], duration);
		if (settings.animations[0] == 0 || localFrom >= inSeconds)
		{
			settings.animations[0] = 0;
			settings.animationSeconds[0] = plain.animationSeconds[0];
		}
		double outSeconds = std::min((double)settings.animationSeconds[1], duration);
		if (settings.animations[1] == 0 || localTo <= duration - outSeconds)
		{
			settings.animations[1] = 0;
			settings.animationSeconds[1] = plain.animationSeconds[1];
		}
	}

	/* A transition only changes the picture inside its own window, so the key of the other seconds leaves it out. */
	void ClearTransition(QuickCut::ClipLook& look)
	{
		look.transition = QuickCut::LookTransition::None;
		look.transitionSeconds = 0.6f;
	}
}





/*
	The preview cache: what was played stays in the memory, and while the player has nothing to do, the pictures after the playhead are drawn in the background.
	The timeline shows them with a yellow line. They're played and scrubbed right away, whatever is on the timeline there.
*/
QuickCut::EditorPage::CacheMode QuickCut::EditorPage::GetCacheMode()
{
	return (CacheMode)std::max(0, std::min(2, Settings::GetNumber(L"PreviewCache", 0)));
}

/* How much of the memory the ready pictures may take: 0 = full, 1 = lots, 2 = medium, 3 = little. */
int QuickCut::EditorPage::GetCacheSizePreset()
{
	return std::max(0, std::min(3, Settings::GetNumber(L"PreviewCacheSize", 2)));
}

void QuickCut::EditorPage::SetCacheSizePreset(int preset)
{
	preset = std::max(0, std::min(3, preset));
	Settings::SetNumber(L"PreviewCacheSize", preset);
	previewCache.SetCenter(timeline->GetPlayheadSeconds());
	previewCache.SetMemoryLimit(PreviewCache::GetMemoryForPreset(preset));
	shownCacheVersion = -1;
	timeline->SetReadyParts(previewCache.GetParts());
	Invalidate();
}

/* Everything the pictures of this second depend on. Sound is left out: changing a volume, a fade or a sound track doesn't change a picture. */
std::wstring QuickCut::EditorPage::GetCacheKey(long long second)
{
	FollowRevision();
	auto known = cacheKeys.find(second);
	if (known != cacheKeys.end())
		return known->second;

	const Scene& scene = timeline->GetScene();
	double from = (double)second;
	double to = from + 1.0;
	Scene part = CutScene(scene, from, to);
	part.items.erase(std::remove_if(part.items.begin(), part.items.end(), [](const TimelineItem& item) { return item.IsVisual() == false; }), part.items.end());

	/* What a clip shows can depend on where it begins and ends. Then all of it is a part of the key, otherwise only what's seen in this second. */
	std::wstring places;
	auto addPlace = [&places, from](double start, double duration) { places += std::to_wstring(start - from) + L"," + std::to_wstring(duration) + L"|"; };
	auto clipTransitionOverlaps = [&](int index) -> bool { return ClipTransitionOverlaps(scene, index, from, to); };
	for (EditorTimelineClip& clip : part.clips)
	{
		int index = scene.FindClip(clip.id);
		if (index < 0)
			continue;

		const EditorTimelineClip& whole = scene.clips[(size_t)index];
		const ClipSettings& settings = whole.settings;
		/* Effects and filters that stay the same all through the clip don't need the whole clip in the key: the part in this second is enough. */
		bool isSimple = settings.animations[0] == 0 && settings.animations[1] == 0 && settings.speedCurve == SpeedCurve::None && HasVisualKeyframes(settings) == false && whole.look.effectKeys.IsEmpty();
		bool isNearTransition = clipTransitionOverlaps(index) || clipTransitionOverlaps(index + 1);
		if (isSimple && isNearTransition == false)
			continue;

		clip = whole;
		clip.startSeconds -= from;
		addPlace(whole.startSeconds, whole.durationSeconds);
	}
	for (int i = 1; i < (int)scene.clips.size(); i++)
	{
		if (clipTransitionOverlaps(i) == false)
			continue;
		for (int index : { i - 1, i })
		{
			const EditorTimelineClip& whole = scene.clips[(size_t)index];
			if (std::any_of(part.clips.begin(), part.clips.end(), [&whole](const EditorTimelineClip& other) { return other.id == whole.id; }))
				continue;
			EditorTimelineClip copy = whole;
			copy.startSeconds -= from;
			part.clips.push_back(copy);
			addPlace(whole.startSeconds, whole.durationSeconds);
		}
	}

	for (TimelineItem& item : part.items)
	{
		const TimelineItem* whole = scene.FindItem(item.id);
		if (whole == nullptr)
			continue;

		/* Video and adjustment layers without changing values can be kept by the second, like clips of the main track. */
		bool isSimple = (whole->kind == TimelineItemKind::Clip || whole->kind == TimelineItemKind::Adjustment) &&
			whole->settings.animations[0] == 0 && whole->settings.animations[1] == 0 &&
			whole->settings.speedCurve == SpeedCurve::None && HasVisualKeyframes(whole->settings) == false && whole->look.effectKeys.IsEmpty();
		if (isSimple && ItemTransitionOverlaps(scene, *whole, from, to) == false)
			continue;

		item = *whole;
		item.startSeconds -= from;
		addPlace(whole->startSeconds, whole->durationSeconds);
	}
	auto includeItem = [&](const TimelineItem& source)
	{
		for (TimelineItem& existing : part.items)
		{
			if (existing.id == source.id)
			{
				existing = source;
				existing.startSeconds -= from;
				return;
			}
		}
		TimelineItem copy = source;
		copy.startSeconds -= from;
		part.items.push_back(copy);
		addPlace(source.startSeconds, source.durationSeconds);
	};
	for (const TimelineItem& whole : scene.items)
	{
		if (whole.kind != TimelineItemKind::Clip || whole.asset == nullptr || whole.look.transition == LookTransition::None)
			continue;
		const TimelineItem* before = scene.GetTransitionPrevious(whole);
		if (before == nullptr)
			continue;
		double length = std::min((double)whole.look.transitionSeconds, 2.0 * std::min(whole.durationSeconds, before->durationSeconds) * 0.95);
		if (length <= 0.0001 || whole.startSeconds - length * 0.5 >= to || whole.startSeconds + length * 0.5 <= from)
			continue;
		includeItem(*before);
		includeItem(whole);
	}

	/* A transition belongs to the cut at its start. Outside of its own window it isn't a part of what this second shows. */
	for (EditorTimelineClip& clip : part.clips)
	{
		int index = scene.FindClip(clip.id);
		if (index < 0)
		{
			ClearTransition(clip.look);
			continue;
		}
		if (clipTransitionOverlaps(index) == false)
			ClearTransition(clip.look);
		const EditorTimelineClip& whole = scene.clips[(size_t)index];
		double localFrom = std::max(0.0, std::min(whole.durationSeconds, from - whole.startSeconds));
		double localTo = std::max(0.0, std::min(whole.durationSeconds, to - whole.startSeconds));
		ClearInactiveAnimations(clip.settings, localFrom, localTo, whole.durationSeconds);
	}
	for (TimelineItem& item : part.items)
	{
		const TimelineItem* whole = scene.FindItem(item.id);
		if (whole == nullptr || ItemTransitionOverlaps(scene, *whole, from, to) == false)
			ClearTransition(item.look);
		if (whole != nullptr && (whole->kind == TimelineItemKind::Clip || whole->kind == TimelineItemKind::Adjustment))
		{
			double localFrom = std::max(0.0, std::min(whole->durationSeconds, from - whole->startSeconds));
			double localTo = std::max(0.0, std::min(whole->durationSeconds, to - whole->startSeconds));
			ClearInactiveAnimations(item.settings, localFrom, localTo, whole->durationSeconds);
		}
	}
	bool usesUpscaleAnswer = false;
	for (const EditorTimelineClip& clip : part.clips)
		usesUpscaleAnswer = usesUpscaleAnswer || clip.settings.upscaler >= UpscaleMethod::Fsr2;
	for (const TimelineItem& item : part.items)
		usesUpscaleAnswer = usesUpscaleAnswer || (item.HasSettings() && item.settings.upscaler >= UpscaleMethod::Fsr2);
	std::wstring key = ProjectFile::GetVisualSceneKey(part) + L"|" + places;
	if (usesUpscaleAnswer)
		key += L"|" + std::to_wstring(UpscaleStatus::GetAnswerCount());
	cacheKeys[second] = key;
	previewCache.Check(second, key);
	return key;
}

/* Something on the timeline is different. Only the seconds that hold a changed picture are made again, and a change of sound doesn't touch them at all. */
void QuickCut::EditorPage::FollowRevision()
{
	int revision = timeline->GetRevision();
	int upscaleAnswers = UpscaleStatus::GetAnswerCount();
	if (cachedRevision == revision && cachedUpscaleAnswers == upscaleAnswers)
		return;
	bool isFirst = cachedRevision == -1;
	cachedRevision = revision;
	cachedUpscaleAnswers = upscaleAnswers;

	const Scene& scene = timeline->GetScene();
	auto getElement = [](const EditorTimelineClip* clip, const TimelineItem* item, double transitionLength)
	{
		CachedVisualElement element;
		Scene single;
		if (clip != nullptr)
		{
			single.clips.push_back(*clip);
			element.startSeconds = clip->startSeconds;
			element.endSeconds = clip->GetEndSeconds();
			element.lane = 0;
			element.transitionLength = transitionLength;
			if (clip->settings.upscaler >= UpscaleMethod::Fsr2)
			{
				std::wstring answer = L"|" + std::to_wstring(UpscaleStatus::GetAnswerCount());
				element.hash = ProjectFile::GetVisualSceneKey(single) + answer;
				ClearTransition(single.clips[0].look);
				element.baseHash = ProjectFile::GetVisualSceneKey(single) + answer;
			}
			else
			{
				element.hash = ProjectFile::GetVisualSceneKey(single);
				ClearTransition(single.clips[0].look);
				element.baseHash = ProjectFile::GetVisualSceneKey(single);
			}
		}
		else
		{
			single.items.push_back(*item);
			element.startSeconds = item->startSeconds;
			element.endSeconds = item->GetEndSeconds();
			element.lane = Scene::GetLaneOf(*item);
			element.transitionLength = transitionLength;
			if (item->HasSettings() && item->settings.upscaler >= UpscaleMethod::Fsr2)
			{
				std::wstring answer = L"|" + std::to_wstring(UpscaleStatus::GetAnswerCount());
				element.hash = ProjectFile::GetVisualSceneKey(single) + answer;
				ClearTransition(single.items[0].look);
				element.baseHash = ProjectFile::GetVisualSceneKey(single) + answer;
			}
			else
			{
				element.hash = ProjectFile::GetVisualSceneKey(single);
				ClearTransition(single.items[0].look);
				element.baseHash = ProjectFile::GetVisualSceneKey(single);
			}
		}
		return element;
	};
	std::map<int, CachedVisualElement> clips;
	std::map<int, CachedVisualElement> items;
	for (int index = 0; index < (int)scene.clips.size(); index++)
	{
		const EditorTimelineClip& clip = scene.clips[(size_t)index];
		clips[clip.id] = getElement(&clip, nullptr, GetClipTransitionLength(scene, index));
	}
	for (const TimelineItem& item : scene.items)
	{
		if (item.IsVisual())
			items[item.id] = getElement(nullptr, &item, GetItemTransitionLength(scene, item));
	}
	std::map<int, bool> hiddenLanes;
	if (clips.empty() == false)
		hiddenLanes[0] = scene.GetLane(0).isHidden;
	for (const TimelineItem& item : scene.items)
	{
		if (item.IsVisual() == false)
			continue;
		int lane = Scene::GetLaneOf(item);
		hiddenLanes[lane] = scene.GetLane(lane).isHidden;
	}

	/* At the beginning there's nothing to keep, the cache is empty. */
	if (isFirst)
	{
		cachedClips = std::move(clips);
		cachedItems = std::move(items);
		cachedHiddenLanes = std::move(hiddenLanes);
		cacheKeys.clear();
		dirtyCacheSeconds.clear();
		return;
	}

	bool hasChanged = false;
	auto markRange = [&](double from, double to)
	{
		if (to <= from)
			return;
		long long first = std::max(0ll, (long long)std::floor(from));
		long long last = std::max(first, (long long)std::floor(to - 0.0001));
		for (long long second = first; second <= last; second++)
		{
			/* Only seconds that were looked at before have something to check. Others get their key when they're needed. */
			if (cacheKeys.erase(second) > 0)
				dirtyCacheSeconds.insert(second);
		}
		hasChanged = true;
	};
	auto markSeconds = [&](double from, double to)
	{
		/* A transition can reach half of its five seconds past either side of a cut. */
		constexpr double reach = 2.6;
		markRange(from - reach, to + reach);
	};
	auto compare = [&](const std::map<int, CachedVisualElement>& before, const std::map<int, CachedVisualElement>& after)
	{
		for (const std::pair<const int, CachedVisualElement>& entry : before)
		{
			auto found = after.find(entry.first);
			if (found == after.end())
			{
				markSeconds(entry.second.startSeconds, entry.second.endSeconds);
				continue;
			}
			const CachedVisualElement& old = entry.second;
			const CachedVisualElement& now = found->second;
			bool isSamePlace = old.lane == now.lane && old.startSeconds == now.startSeconds && old.endSeconds == now.endSeconds;
			if (old.hash == now.hash && isSamePlace && old.transitionLength == now.transitionLength)
				continue;

			/* Only the transition at the start changed, so only its own window is drawn again. */
			if (old.baseHash == now.baseHash && isSamePlace)
			{
				double reach = std::max(old.transitionLength, now.transitionLength) * 0.5;
				if (reach > 0.0001)
					markRange(now.startSeconds - reach, now.startSeconds + reach);
				continue;
			}
			markSeconds(old.startSeconds, old.endSeconds);
			markSeconds(now.startSeconds, now.endSeconds);
		}
		for (const std::pair<const int, CachedVisualElement>& entry : after)
		{
			if (before.find(entry.first) == before.end())
				markSeconds(entry.second.startSeconds, entry.second.endSeconds);
		}
	};
	compare(cachedClips, clips);
	compare(cachedItems, items);

	/* Hiding a lane only changes what's on that lane. */
	std::set<int> lanes;
	for (const std::pair<const int, bool>& entry : cachedHiddenLanes)
		lanes.insert(entry.first);
	for (const std::pair<const int, bool>& entry : hiddenLanes)
		lanes.insert(entry.first);
	for (int lane : lanes)
	{
		auto old = cachedHiddenLanes.find(lane);
		auto now = hiddenLanes.find(lane);
		bool wasHidden = old != cachedHiddenLanes.end() && old->second;
		bool isHidden = now != hiddenLanes.end() && now->second;
		if (wasHidden == isHidden)
			continue;
		for (const std::pair<const int, CachedVisualElement>& entry : cachedClips)
			if (entry.second.lane == lane)
				markSeconds(entry.second.startSeconds, entry.second.endSeconds);
		for (const std::pair<const int, CachedVisualElement>& entry : cachedItems)
			if (entry.second.lane == lane)
				markSeconds(entry.second.startSeconds, entry.second.endSeconds);
		for (const std::pair<const int, CachedVisualElement>& entry : clips)
			if (entry.second.lane == lane)
				markSeconds(entry.second.startSeconds, entry.second.endSeconds);
		for (const std::pair<const int, CachedVisualElement>& entry : items)
			if (entry.second.lane == lane)
				markSeconds(entry.second.startSeconds, entry.second.endSeconds);
	}
	cachedClips = std::move(clips);
	cachedItems = std::move(items);
	cachedHiddenLanes = std::move(hiddenLanes);
	if (hasChanged == false)
		return;

	/* The filler can go on while the changed seconds are outside of what it's drawing now. */
	bool isFillerTouched = false;
	if (previewFiller.IsWorking())
	{
		long long fromSecond = (long long)std::floor(fillerStart);
		long long toSecond = (long long)std::floor(fillerEnd);
		for (long long second : dirtyCacheSeconds)
		{
			if (second >= fromSecond && second <= toSecond)
			{
				isFillerTouched = true;
				break;
			}
		}
	}
	if (isFillerTouched)
		previewFiller.Cancel();
	cacheChangeTime = GetTickCount64();
	shownCacheIndex = -1;
}

/* Seconds that look different now are forgotten, a few at a time, nearest to the playhead first. Returns true when all of them were looked at. */
bool QuickCut::EditorPage::CheckCache()
{
	if (dirtyCacheSeconds.empty())
		return true;

	double start = Animator::PreciseClock();
	double playhead = timeline->GetPlayheadSeconds();
	std::vector<std::pair<double, long long>> order;
	order.reserve(dirtyCacheSeconds.size());
	for (long long second : dirtyCacheSeconds)
		order.push_back({ std::fabs((double)second + 0.5 - playhead), second });
	std::sort(order.begin(), order.end());
	for (const std::pair<double, long long>& entry : order)
	{
		if (Animator::PreciseClock() - start > 4.0)
			return false;
		long long second = entry.second;
		if (dirtyCacheSeconds.erase(second) == 0)
			continue;
		cacheKeys.erase(second);
		GetCacheKey(second);
	}
	return true;
}

/* Empties the ready pictures and starts the background work from nothing. The timeline itself stays as it is. */
void QuickCut::EditorPage::ResetPreviewCache()
{
	previewFiller.Stop();
	previewCache.Clear();
	frameLoader.Forget();
	cacheKeys.clear();
	dirtyCacheSeconds.clear();
	shownCacheIndex = -1;
	shownCacheVersion = -1;
	fillerFrom = -1;
	timeline->SetReadyParts({});
	if (isPlaying && isPlayedFromCache)
	{
		isPlayedFromCache = false;
		RestartPlayback();
	}
	else if (isPlaying == false)
		SchedulePreview(timeline->GetPlayheadSeconds());
	Invalidate();
}

/* As large as the player. While there are ready pictures, a window of another size keeps them: they're scaled to it instead of being drawn again. */
void QuickCut::EditorPage::GetCacheSize(int& width, int& height) const
{
	GetPlayerSize(width, height);
	int readyWidth = 0;
	int readyHeight = 0;
	previewCache.GetSize(readyWidth, readyHeight);
	bool hasSameShape = readyHeight > 0 && std::fabs((double)readyWidth / readyHeight - (double)width / height) < (double)width / height * 0.03;
	if (hasSameShape && previewCache.HasPictures())
	{
		width = readyWidth;
		height = readyHeight;
	}
}

void QuickCut::EditorPage::UpdateCacheFormat()
{
	int width = 0;
	int height = 0;
	GetCacheSize(width, height);
	int rate = GetPlayerFrameRate();
	if (previewCache.HasFormat(width, height) && previewCache.GetFrameRate() == rate)
		return;

	previewFiller.Cancel();
	previewCache.SetFormat(width, height, rate);
	isPlayedFromCache = false;
}

/* Whether the pictures come from the cache now, and for how long. A few ready ones between others aren't worth to stop the streams. */
void QuickCut::EditorPage::UpdateCacheRun(double seconds)
{
	previewCache.SetCenter(seconds);
	int rate = previewCache.GetFrameRate();
	long long index = previewCache.GetIndex(seconds);
	long long end = previewCache.GetIndex(timeline->GetTotalSeconds());
	const long long ahead = (long long)(4.0 * std::max(1.0, playSpeed) * rate);
	for (long long second = index / rate; second <= (index + ahead) / rate; second++)
		GetCacheKey(second);
	long long missing = previewCache.FindMissing(index, std::min(end, index + ahead));
	bool isAtEnd = missing >= end;

	/*
		When the playback starts, the picture under the playhead is enough to start right away from the cache, even when the cache goes on for
		less than the whole buffer ahead: the streams begin in the background where the cache ends. While playing, a few cached pictures between
		others aren't worth switching from the streams.
	*/
	bool isReady = GetCacheMode() != CacheMode::Never && showEmptyAreas == false && missing > index && (isPlayedFromCache || isAtEnd || missing - index >= ahead / 2 || isPrerolling);
	if (isReady && isPlayedFromCache == false)
	{
		playedClips.clear();
		lastMainClip = 0;
	}
	isPlayedFromCache = isReady;
	cacheEndSeconds = isAtEnd || missing - index >= ahead ? seconds + 1000000.0 : (double)missing / rate;
}

/* Returns false when it isn't there. */
bool QuickCut::EditorPage::ShowCachedPicture(double seconds, int nextCount)
{
	/* Cached pictures don't know which parts of the canvas are empty, so the player draws the scene itself meanwhile. */
	if (showEmptyAreas || GetCacheMode() == CacheMode::Never)
		return false;

	double last = std::max(0.0, timeline->GetTotalSeconds() - 1.0 / previewCache.GetFrameRate());
	long long index = previewCache.GetIndex(std::min(seconds, last));
	GetCacheKey(index / previewCache.GetFrameRate());
	if (index == shownCacheIndex)
		return true;
	PreviewCache::Frame frame = previewCache.Get(index, nextCount);
	if (frame == nullptr)
		return false;

	int width = shownWidth;
	ShowCanvas(frame->pixels, frame->width, frame->height);
	if (isPlaying == false)
		shownWidth = width; // The exact picture still has to come.
	shownCacheIndex = index;
	return true;
}




/* What the filler needs is collected here, it works in a thread of its own and can't ask for more. */
std::shared_ptr<const QuickCut::PreviewFiller::Job> QuickCut::EditorPage::CreateCacheJob(long long from, long long to)
{
	std::shared_ptr<PreviewFiller::Job> job = std::make_shared<PreviewFiller::Job>();
	job->scene = timeline->GetScene();
	job->from = from;
	job->to = to;
	job->frameRate = previewCache.GetFrameRate();
	previewCache.GetSize(job->width, job->height);
	double start = (double)from / job->frameRate;
	double end = (double)to / job->frameRate;
	for (long long second = from / job->frameRate; second <= to / job->frameRate; second++)
		job->keys[second] = GetCacheKey(second);

	auto add = [&](int id)
	{
		SceneVisual visual;
		if (job->scene.GetVisual(id, visual) == false || visual.asset == nullptr || visual.startSeconds >= end + 6.0 || visual.startSeconds + visual.durationSeconds < start - 6.0)
			return;

		PreviewFiller::Source source;
		source.startSeconds = std::max(visual.startSeconds, start);
		source.request = CreateFrameRequest(visual, source.startSeconds, job->width, job->height);
		source.last = CreateFrameRequest(visual, visual.startSeconds + std::max(0.0, visual.durationSeconds - 0.04), job->width, job->height);
		source.frameRate = job->frameRate;
		if (source.request.info.mediaType == MediaType::Video && visual.settings->speedCurve == SpeedCurve::None && visual.settings->areFramesGenerated == false && visual.settings->slowMotion == SlowMotion::Repeat && source.request.info.frameRate >= 1.0)
			source.frameRate = std::min(source.frameRate, std::max(1, (int)std::ceil(source.request.info.frameRate * std::max(0.05f, visual.settings->speed) - 0.01)));
		job->sources[id] = source;
	};
	for (const EditorTimelineClip& clip : job->scene.clips)
		add(clip.id);
	for (const TimelineItem& item : job->scene.items)
	{
		if (item.kind == TimelineItemKind::Clip)
			add(item.id);
	}
	return job;
}

/* Called with every frame of the window. The work begins when nothing has happened for a moment, near the playhead first. */
void QuickCut::EditorPage::UpdateCacheFiller()
{
	/* While something is dragged, the line isn't worth the time. */
	FollowRevision();
	ULONGLONG now = GetTickCount64();
	bool isChecked = now - cacheChangeTime > 150 && CheckCache();
	int version = previewCache.GetVersion();
	if (isChecked && version != shownCacheVersion && now - readyPartsTime >= 100)
	{
		shownCacheVersion = version;
		readyPartsTime = now;
		timeline->SetReadyParts(previewCache.GetParts());
	}

	CacheMode mode = GetCacheMode();
	if (mode == CacheMode::Never && previewCache.GetParts().empty() == false)
		previewCache.Clear();
	bool isBusy = isPlaying || shuttleSpeed != 0.0 || previewShowsSource || exportJob != nullptr || fileTask != nullptr || timeline->IsDragging() || paintedClip != 0;
	if (mode != CacheMode::Always || isBusy || timeline->GetTotalSeconds() < 0.1f)
	{
		previewFiller.Cancel();
		return;
	}

	double playhead = timeline->GetPlayheadSeconds();
	if (previewFiller.IsWorking())
	{
		/* The playhead went somewhere else, so that's where the pictures are needed now. */
		if (playhead < fillerStart - 2.0 || playhead > fillerEnd + 2.0)
			previewFiller.Cancel();
		return;
	}
	bool isQuiet = isChecked && now - cacheChangeTime > 700 && (previewPending == false ? now - previewRequestTime > 700 : now - previewRequestTime > 1500);
	if (isQuiet == false || (window != nullptr && IsIconic(window->GetHandle()) != FALSE))
		return;

	UpdateCacheFormat();
	previewCache.SetCenter(playhead);
	int rate = previewCache.GetFrameRate();
	long long last = previewCache.GetIndex(timeline->GetTotalSeconds());
	long long position = previewCache.GetIndex(playhead);
	long long firstBehind = std::max(0ll, position - 20ll * rate);
	long long missingAhead = previewCache.FindMissing(position, last);
	long long missingBehind = previewCache.FindMissingBackward(position, firstBehind);
	bool hasAhead = missingAhead < last;
	bool hasBehind = missingBehind >= firstBehind;

	/* The pictures are made around the playhead, on whichever side the nearest gap is: a step back is as ready as a step forward. */
	if (hasAhead == false && hasBehind == false)
		return;
	const long long longest = 5ll * rate;
	long long from = 0;
	long long to = 0;
	long long gapAhead = hasAhead ? missingAhead - position : last;
	long long gapBehind = hasBehind ? position - 1 - missingBehind : last;
	if (hasAhead && (hasBehind == false || gapAhead <= gapBehind))
	{
		from = missingAhead;
		to = std::min(last, from + longest);
	}
	else
	{
		to = missingBehind + 1;
		from = std::max(firstBehind, to - longest);
	}
	if (from >= to || (previewCache.IsFull() && std::abs((double)(from - position)) > 10.0 * rate))
		return;

	/* The last work didn't bring this one, so it can't be made. */
	if (from == fillerFrom && previewFiller.WasCanceled() == false)
		return;
	fillerFrom = from;

	fillerStart = (double)std::min(from, position) / rate;
	fillerEnd = (double)std::max(to, position) / rate;
	previewFiller.Start(CreateCacheJob(from, to));
}
