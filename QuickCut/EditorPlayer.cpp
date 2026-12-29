#include "Editor.h"

#include "MusicBeats.h"
#include "Upscaler.h"
#include <algorithm>
#include <cmath>

#include "Settings.h"






/*
	The player: while it's paused the pictures come from the frame loader, during playback every visible clip has a stream of its own.
	Both are put together by the scene renderer, exactly like in the exported video.
*/
void QuickCut::EditorPage::GetPreviewDecodeSize(int& width, int& height) const
{
	static const int sizes[4][2] = { { 3840, 2160 }, { 1280, 720 }, { 960, 540 }, { 640, 360 } };
	width = sizes[std::max(0, std::min(3, previewQuality))][0];
	height = sizes[std::max(0, std::min(3, previewQuality))][1];
}

/* The largest size with the shape of the video that fits. */
void QuickCut::EditorPage::GetCanvasSize(int maxWidth, int maxHeight, int& width, int& height) const
{
	float aspect = GetPreviewAspectRatio();
	if (aspect < 1.0f)
		std::swap(maxWidth, maxHeight);
	int canvasWidth = std::min(maxWidth, (int)std::lround(maxHeight * aspect)) & ~1;
	int canvasHeight = std::min(maxHeight, (int)std::lround(canvasWidth / aspect)) & ~1;
	width = std::max(2, canvasWidth);
	height = std::max(2, canvasHeight);
}

/* No larger than the picture on the screen, more couldn't be seen anyway. In full quality it's exactly as large, so nothing has to be stretched. */
void QuickCut::EditorPage::GetPlayerSize(int& width, int& height) const
{
	int maxWidth = 0;
	int maxHeight = 0;
	GetPreviewDecodeSize(maxWidth, maxHeight);
	GetCanvasSize(maxWidth, maxHeight, width, height);
	float scale = window != nullptr ? window->GetScale() : 1.0f;
	Rect place = GetPreviewBaseImageBounds();
	float shown = place.width * scale * std::max(1.0f, previewZoom);
	if (shown < 64.0f || shown >= width)
		return;

	height = std::max(2, (int)std::lround(height * shown / width) & ~1);
	width = std::max(2, (int)std::lround(shown) & ~1);
}

/* For a file of the media list, which has a shape of its own. */
void QuickCut::EditorPage::GetSourceSize(int& width, int& height) const
{
	GetPreviewDecodeSize(width, height);
	float scale = window != nullptr ? window->GetScale() : 1.0f;
	Rect place = GetPreviewBaseImageBounds();
	if (place.width < 64.0f)
		return;
	int largest = std::max(width, height); // A file that's taller than wide may have the same number of points.
	width = std::min(largest, (int)std::lround(place.width * scale));
	height = std::min(previewQuality == 0 ? largest : height, (int)std::lround(place.height * scale));
}

/* A new answer of the card can change the picture. */
static std::wstring GetUpscaleKey(const QuickCut::ClipSettings& settings)
{
	std::wstring key = L"|up " + std::to_wstring((int)settings.upscaler) + L" " + std::to_wstring((int)settings.upscaleInput) + L" " + std::to_wstring(settings.upscaleModel) + L" " + std::to_wstring((int)settings.sharpener) + L" " + std::to_wstring(settings.upscaleSharpness);
	return key + (settings.upscaler >= QuickCut::UpscaleMethod::Fsr2 ? L" " + std::to_wstring(QuickCut::UpscaleStatus::GetAnswerCount()) : L"");
}

QuickCut::FrameRequest QuickCut::EditorPage::CreateFrameRequest(const SceneVisual& visual, double seconds, int width, int height, bool isForPlayer, bool isReduced) const
{
	FrameRequest request;
	request.info = visual.asset->info;
	request.settings = *visual.settings;
	double local = std::max(0.0, std::min(visual.durationSeconds, seconds - visual.startSeconds));
	request.look = visual.look->At(local);
	bool isStill = request.info.mediaType == MediaType::Image && request.info.isAnimated == false;
	double shutter = GetShutterSeconds(*visual.settings) * 0.5;
	if (request.info.mediaType == MediaType::Video && shutter > 0.0 && visual.settings->ChangesTime())
		request.settings.shownBlur = visual.ToFile(std::min(visual.durationSeconds, local + shutter)) - visual.ToFile(std::max(0.0, local - shutter));
	request.seconds = isStill ? 0.0 : visual.ToFile(local);
	if (request.info.mediaType == MediaType::Image && request.info.isAnimated && request.info.durationSeconds > 0.05)
		request.seconds = std::fmod(request.seconds, request.info.durationSeconds);
	float scale = GetClipDecodeScale(*visual.settings);
	request.maxWidth = (int)(width * scale);
	request.maxHeight = (int)(height * scale);

	/* In full quality the file itself is shown, unless this computer turned out to be too slow for it. The small copy is for the other qualities. */
	const std::shared_ptr<MediaProxy>& proxy = visual.asset->proxy;
	bool isEnhanced = visual.settings->IsEnhanced(); // The export takes the file itself, the player has to show the same.
	bool isCopyWanted = previewQuality > 0 || (isPlaying && (isReduced || ProxyFiles::GetMode() == ProxyMode::Always));
	if (isForPlayer && isCopyWanted && isEnhanced == false && proxy != nullptr && proxy->isReady && ProxyFiles::GetMode() != ProxyMode::Never)
		request.info = proxy->info;
	request.key = request.info.path + L"|" + std::to_wstring((long long)std::llround(request.seconds * 1000.0)) + L"|" + std::to_wstring(request.maxWidth) + L"x" + std::to_wstring(request.maxHeight) + (request.settings.isDenoised ? L"|clean|" : L"|") + BuildLookFilter(request.look, 1920, 1080, L"key");
	if (request.settings.shownBlur > 0.0)
		request.key += L"|blur " + std::to_wstring((int)std::lround(request.settings.shownBlur * 1000.0));
	if (request.settings.upscaler != UpscaleMethod::None || request.settings.IsSharpened())
		request.key += GetUpscaleKey(request.settings);
	return request;
}




void QuickCut::EditorPage::SchedulePreview(float seconds, float otherSeconds)
{
	previewPending = true;
	previewRequestTime = GetTickCount64();
	previewRequestSeconds = seconds;
	previewOtherSeconds = otherSeconds;
	requestedFrames.clear();
}

/* Asks for the pictures that are needed once and shows the scene as soon as all of them are there. */
void QuickCut::EditorPage::UpdatePausedPicture()
{
	if (previewShowsSource || isPlaying)
		return;

	/* In a player of another size the picture is needed again, or it would be blurred. */
	const Scene& scene = timeline->GetScene();
	int width = 0;
	int height = 0;
	GetPlayerSize(width, height);
	if (previewPending == false && shownWidth != width && scene.GetEndSeconds() > 0.0)
		SchedulePreview(timeline->GetPlayheadSeconds());
	if (previewPending == false)
		return;

	/* A picture that's ready is there at once. The exact one follows when the playhead stands still, it has never been compressed. */
	if (previewOtherSeconds < 0.0f && paintedClip == 0 && ShowCachedPicture(previewRequestSeconds, 2) && (shuttleSpeed != 0.0 || GetTickCount64() - previewRequestTime < 200))
	{
		previewPending = shuttleSpeed == 0.0;
		return;
	}

	/* At the very end the last picture is shown instead of nothing. */
	std::vector<double> times = { previewRequestSeconds };
	if (previewOtherSeconds >= 0.0f)
		times.push_back(previewOtherSeconds);
	for (double& time : times)
	{
		if (time >= scene.GetEndSeconds() - 0.001)
			time = std::max(0.0, scene.GetEndSeconds() - 0.02);
	}
	int partWidth = times.size() > 1 ? std::max(2, width / 2 & ~1) : width;
	int partHeight = times.size() > 1 ? std::max(2, height / 2 & ~1) : height;

	std::vector<FrameRequest> requests;
	bool isComplete = true;
	std::wstring keys;
	std::map<std::wstring, std::shared_ptr<const MediaDecodedFrame>> frames;
	auto need = [&](const SceneVisual& visual, double time)
	{
		FrameRequest request = CreateFrameRequest(visual, time, partWidth, partHeight);
		std::shared_ptr<const MediaDecodedFrame> frame = frameLoader.Find(request.key);
		if (frame == nullptr)
		{
			isComplete = false;
			requests.push_back(request);
		}
		frames[request.key] = frame;
		keys += request.key + L"\n";
	};
	for (double seconds : times)
	{
		for (const SceneVisual& visual : scene.GetVisualsAt(seconds))
		{
			need(visual, seconds);
			SceneVisual other;
			double otherTime = 0.0;
			if (scene.GetTransitionOther(visual, seconds, other, otherTime))
				need(other, otherTime);
		}
	}

	if (isComplete == false)
	{
		if (keys != requestedFrames)
			frameLoader.Request(requests);
		requestedFrames = keys;
		return;
	}

	previewPending = false;
	Scene painted;
	if (paintedClip != 0)
	{
		painted = scene;
		int index = painted.FindClip(paintedClip);
		TimelineItem* item = painted.FindItem(paintedClip);
		if (index >= 0)
			painted.clips[(size_t)index].settings.isMasked = false;
		else if (item != nullptr)
			item->settings.isMasked = false;
	}
	const Scene& shown = paintedClip != 0 ? painted : scene;
	auto render = [&](double seconds, std::vector<BYTE>& canvas, std::vector<BYTE>* coverage)
	{
		sceneRenderer.Render(shown, seconds, partWidth, partHeight, [&](const SceneVisual& visual, double time) { return frames[CreateFrameRequest(visual, time, partWidth, partHeight).key].get(); }, canvas, coverage);
	};
	std::vector<BYTE> canvas;
	if (times.size() == 1)
	{
		std::vector<BYTE> coverage;
		render(times[0], canvas, showEmptyAreas ? &coverage : nullptr);
		ShowCanvas(canvas, width, height, showEmptyAreas ? &coverage : nullptr);
		return;
	}

	canvas.assign((size_t)width * height * 4, 0);
	for (size_t i = 3; i < canvas.size(); i += 4)
		canvas[i] = 255;
	std::vector<BYTE> coverage;
	if (showEmptyAreas)
		coverage.assign((size_t)width * height, 0);
	for (int i = 0; i < 2; i++)
	{
		std::vector<BYTE> part;
		std::vector<BYTE> partCoverage;
		render(times[(size_t)i], part, showEmptyAreas ? &partCoverage : nullptr);
		int left = i * (width - partWidth);
		int top = (height - partHeight) / 2;
		for (int y = 0; y < partHeight && part.size() >= (size_t)partWidth * partHeight * 4; y++)
			std::memcpy(&canvas[((size_t)(top + y) * width + left) * 4], &part[(size_t)y * partWidth * 4], (size_t)partWidth * 4 - (i == 0 ? 8 : 0));
		if (showEmptyAreas && partCoverage.size() == (size_t)partWidth * partHeight)
		{
			for (int y = 0; y < partHeight; y++)
				std::memcpy(&coverage[(size_t)(top + y) * width + left], &partCoverage[(size_t)y * partWidth], (size_t)partWidth - (i == 0 ? 2 : 0));
		}
	}
	ShowCanvas(canvas, width, height, showEmptyAreas ? &coverage : nullptr);
}

void QuickCut::EditorPage::ShowCanvas(const std::vector<BYTE>& canvas, int width, int height, const std::vector<BYTE>* coverage)
{
	shownWidth = width;
	previewPicture->showTransparencyGrid = false;
	previewPicture->isVideo = true;
	previewPicture->LoadFromPixels(width, height, canvas);
	if (emptyAreasOverlay != nullptr)
	{
		if (showEmptyAreas && previewShowsSource == false && coverage != nullptr && coverage->size() >= (size_t)width * height)
		{
			emptyAreasOverlay->SetMask(width, height, *coverage);
			emptyAreasOverlay->SetCanvasRect(GetPreviewImageBounds());
			emptyAreasOverlay->visible = true;
			emptyAreasOverlay->Invalidate();
		}
		else
		{
			emptyAreasOverlay->ClearMask();
			emptyAreasOverlay->visible = false;
		}
	}
	if (previewMinimap != nullptr)
		previewMinimap->SetPicture(width, height, canvas);
	lastSceneRender = Animator::PreciseClock();
	if (isPlaying)
	{
		shownPictures++;
		if (lastSceneRender - countingSince >= 1000.0)
		{
			reachedFrameRate = (int)std::lround(shownPictures * 1000.0 / (lastSceneRender - countingSince));
			countingSince = lastSceneRender;
			shownPictures = 0;
		}
	}
	if (exportPopup != nullptr)
		exportPopup->SetPicture(width, height, canvas);
	scopes->SetPicture(canvas, width, height, isPlaying || shuttleSpeed != 0.0);
}

/* What's in the player right now, without decoding anything. */
bool QuickCut::EditorPage::GetShownFrame(MediaDecodedFrame& frame) const
{
	return previewPicture->GetPixels(frame.width, frame.height, frame.pixels);
}

/* The picture of the timeline at a time the way it's exported, for the frame export and the pictures in the export window. */
bool QuickCut::EditorPage::RenderTimelineFrame(double seconds, int maxWidth, int maxHeight, MediaDecodedFrame& frame)
{
	const Scene& scene = timeline->GetScene();
	if (scene.clips.empty() && scene.items.empty())
		return false;

	GetCanvasSize(maxWidth, maxHeight, frame.width, frame.height);
	seconds = std::max(0.0, std::min(seconds, scene.GetEndSeconds() - 0.02));
	std::vector<std::shared_ptr<const MediaDecodedFrame>> kept;
	SceneRenderer renderer;
	renderer.Render(scene, seconds, frame.width, frame.height, [&](const SceneVisual& visual, double time)
	{
		kept.push_back(frameLoader.LoadNow(CreateFrameRequest(visual, time, frame.width, frame.height, false)));
		return kept.back().get();
	}, frame.pixels);
	return true;
}




void QuickCut::EditorPage::TogglePlayback()
{
	if (isPlaying)
		StopPlayback(true);
	else if (shuttleSpeed != 0.0)
		Shuttle(0);
	else
		StartPlayback();
}

/* The keys J, K and L: every press makes it faster in this direction, 0 stops it. */
void QuickCut::EditorPage::Shuttle(int direction)
{
	double speed = isPlaying ? playSpeed : shuttleSpeed;
	double next = direction == 0 ? 0.0 : speed * direction > 0.0 ? direction * std::min(16.0, std::fabs(speed) * 2.0) : (double)direction;
	if (isPlaying)
		StopPlayback(next == 0.0);
	shuttleSpeed = 0.0;
	playButton->SetGlyph(EditorGlyph::Play);
	if (next == 0.0 || timeline->GetTotalSeconds() <= 0.02f)
	{
		SchedulePreview(timeline->GetPlayheadSeconds());
		return;
	}

	/* Up to twice the speed there's sound, and every picture is shown. */
	if (next > 0.0 && next <= 2.0)
	{
		StartPlayback();
		playSpeed = next;
		return;
	}
	LeaveSourcePreview();
	shuttleSpeed = next;
	playStartSeconds = timeline->GetPlayheadSeconds();
	playStartClock = Animator::PreciseClock();
	playButton->SetGlyph(EditorGlyph::Pause);
}

void QuickCut::EditorPage::UpdateMeters()
{
	double clock = Animator::PreciseClock();
	if (levelMeter->visible == false || clock - lastMeterUpdate < 30.0)
		return;
	lastMeterUpdate = clock;

	float left = 0.0f;
	float right = 0.0f;
	if (isPlaying && isPrerolling == false)
		soundMixer.TakePeaks(left, right);
	levelMeter->SetPeaks(left, right);
}

void QuickCut::EditorPage::StartPlayback()
{
	float total = timeline->GetTotalSeconds();
	StopAudition();
	if (total <= 0.02f)
		return;

	LeaveSourcePreview();
	previewFiller.Cancel();
	isPlaybackReduced = false;
	renderMilliseconds = 0.0;
	if (timeline->GetPlayheadSeconds() >= total - 0.03f)
		timeline->SetPlayheadSeconds(0.0);
	previewPending = false;
	shuttleSpeed = 0.0;
	isPlaying = true;
	CrashReport::NoteAction(L"play");
	pickedCommand = -1;
	RestartPlayback();
	prerollClock -= prerollDelay; // Nobody is dragging the playhead, so there's nothing to wait for.
	playButton->SetGlyph(EditorGlyph::Pause);
	UpdateClipPanel();
	Invalidate();
}

void QuickCut::EditorPage::StopPlayback(bool refreshFrame)
{
	isPlaying = false;
	UpdateTimecode(timeline->GetPlayheadSeconds());
	playSpeed = 1.0;
	shuttleSpeed = 0.0;
	StopStreams();
	playButton->SetGlyph(EditorGlyph::Play);
	if (refreshFrame && previewShowsSource == false)
		SchedulePreview(timeline->GetPlayheadSeconds());
	UpdateClipFrame();
	Invalidate();
}

void QuickCut::EditorPage::StopStreams()
{
	Animator::SetWantedRate(this, 0);
	playedClips.clear();
	isPlayedFromCache = false;
	shownCacheIndex = -1;
	soundMixer.Stop();
	preparedStream.Stop();
	preparedPlaying = nullptr;
	lastMainClip = 0;
	lastMainFrame = MediaDecodedFrame();
	lastClipFrames.clear();
}

/* After a jump or a change that the streams don't know about. The clock stands still until all of them have something to show. */
void QuickCut::EditorPage::RestartPlayback()
{
	if (isPlaying == false)
		return;

	StopStreams();
	isPrerolling = true;
	prerollClock = GetTickCount64();
	playStartSeconds = timeline->GetPlayheadSeconds();
	streamedScene = GetStreamKey();
	streamFrameRate = GetPlayerFrameRate();

	/* Looking twice as often shows every picture closer to its time. */
	Animator::SetWantedRate(this, streamFrameRate <= 120 ? streamFrameRate * 2 : streamFrameRate);
}

/* Returns true as soon as everything that's needed at the start is there. */
bool QuickCut::EditorPage::UpdatePreroll()
{
	ULONGLONG waited = GetTickCount64() - prerollClock;
	if (waited < prerollDelay)
		return false;

	UpdateCacheFormat();
	UpdateCacheRun(playStartSeconds);
	PrepareStreams(playStartSeconds, true);
	bool isReady = std::all_of(playedClips.begin(), playedClips.end(), [](const std::pair<const int, PlayedClip>& played) { return played.second.stream == nullptr || played.second.stream->IsReady(); });
	isReady = isReady && soundMixer.IsReady() && (preparedPlaying == nullptr || preparedStream.IsReady());
	if (isReady == false && waited < 4000)
		return false;

	isPrerolling = false;
	soundMixer.SetVolume(isProjectMuted ? 0.0f : 1.0f);
	soundMixer.Start(playStartSeconds, playSpeed);
	countingSince = Animator::PreciseClock();
	shownPictures = 0;
	playStartClock = Animator::PreciseClock();
	return true;
}

/* Starts the streams of what's visible or audible at this time. Those that come next are started before they're needed, so nothing stops at a cut. */
void QuickCut::EditorPage::PrepareStreams(double seconds, bool isVisibleNow)
{
	const Scene& scene = timeline->GetScene();
	int width = 0;
	int height = 0;
	GetPlaybackSize(width, height);
	const PreparedPart* prepared = FindPreparedPart(seconds);
	if (prepared != nullptr && prepared != preparedPlaying)
	{
		preparedPlaying = prepared;
		preparedStart = isVisibleNow ? seconds : prepared->from;
		preparedStream.Start(prepared->path, prepared->info, preparedStart - prepared->from, width, height, streamFrameRate);
	}
	bool isReady = prepared != nullptr || (isPlayedFromCache && (isVisibleNow || seconds < cacheEndSeconds));
	auto startVisual = [&](const SceneVisual& visual, double time)
	{
		PlayedClip& played = playedClips[visual.id];
		if (played.isStarted)
			return;

		played.isStarted = true;
		played.startSeconds = time;
		FrameRequest request = CreateFrameRequest(visual, time, width, height, true, played.isReduced);
		bool isCopy = request.info.path != visual.asset->info.path;
		if (IsStreamableMedia(request.info))
		{
			played.stream = std::make_unique<MediaFrameStream>();
			double start = request.info.mediaType == MediaType::Image ? request.seconds : time - visual.startSeconds;
			/* Nobody would see the same picture again, so a slow video isn't sent any faster. */
			int rate = streamFrameRate;
			if (request.info.mediaType == MediaType::Video && visual.settings->speedCurve == SpeedCurve::None && visual.settings->areFramesGenerated == false && visual.settings->slowMotion == SlowMotion::Repeat && request.info.frameRate >= 1.0)
				rate = std::min(rate, std::max(1, (int)std::ceil(request.info.frameRate * std::max(0.05f, visual.settings->speed) - 0.01)));
			played.stream->Start(request.info.path, request.info, start, request.maxWidth, request.maxHeight, rate, visual.look, visual.settings, visual.sourceStart, visual.sourceSeconds, played.isReduced && isCopy == false);
		}
		std::shared_ptr<const MediaDecodedFrame> frame = frameLoader.Find(request.key);
		if (frame == nullptr && played.stream == nullptr)
			frame = frameLoader.LoadNow(request);
		if (frame != nullptr)
			played.frame = *frame;
	};
	if (isReady == false)
	{
		for (const SceneVisual& visual : scene.GetVisualsAt(seconds))
		{
			/* What comes after the ready pictures begins right there. */
			double time = isVisibleNow ? seconds : isPlayedFromCache ? std::max(visual.startSeconds, cacheEndSeconds) : visual.startSeconds;
			startVisual(visual, time);
		}
		if (isVisibleNow)
		{
			/* The other picture of a transition is needed before or after the cut. */
			for (const SceneVisual& visual : scene.GetVisualsAt(seconds))
			{
				SceneVisual other;
				double otherTime = 0.0;
				if (scene.GetTransitionOther(visual, seconds, other, otherTime))
					startVisual(other, otherTime);
			}
		}
	}

	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (clip.HasSound() && seconds >= clip.startSeconds && seconds < clip.GetEndSeconds())
			PrepareSound(clip.id, isVisibleNow ? seconds : clip.startSeconds, false);
	}
	for (const TimelineItem& item : scene.items)
	{
		if (item.HasSound() && item.IsActiveAt(seconds))
			PrepareSound(item.id, isVisibleNow ? seconds : item.startSeconds, false);
	}
}

/* As many pictures a second as the fastest video on the timeline has. */
int QuickCut::EditorPage::GetProjectFrameRate() const
{
	double rate = 0.0;
	auto look = [&rate](const std::shared_ptr<MediaAsset>& asset)
	{
		if (asset != nullptr && asset->info.mediaType == MediaType::Video)
			rate = std::max(rate, asset->info.frameRate);
	};
	for (const EditorTimelineClip& clip : timeline->GetScene().clips)
		look(clip.asset);
	for (const TimelineItem& item : timeline->GetScene().items)
		look(item.asset);
	return rate < 1.0 ? 30 : std::max(1, std::min(maximumFrameRate, (int)std::lround(rate)));
}

/* What was chosen for the player. The exported video has its own. */
int QuickCut::EditorPage::GetPlayerFrameRate() const
{
	int chosen = Settings::GetNumber(L"PreviewFrameRate", 30);
	return chosen <= 0 ? std::max(24, GetProjectFrameRate()) : std::max(10, std::min(maximumFrameRate, chosen));
}

void QuickCut::EditorPage::SetPreviewFrameRate(int framesPerSecond)
{
	Settings::SetNumber(L"PreviewFrameRate", framesPerSecond);
	reachedFrameRate = 0;
	RestartPlayback();
}

/* To the beginning of another picture of the video. */
void QuickCut::EditorPage::StepFrames(int count)
{
	double rate = GetProjectFrameRate();
	double frame = std::round(timeline->GetPlayheadSeconds() * rate) + count;
	timeline->SetPlayheadSeconds((float)(std::max(0.0, frame) / rate));
}

/* While this text stays the same, a change on the timeline can be seen and heard without starting the streams again. */
std::wstring QuickCut::EditorPage::GetStreamKey() const
{
	const Scene& scene = timeline->GetScene();
	std::wstring key;
	auto add = [&](int id)
	{
		SceneVisual visual;
		if (scene.GetVisual(id, visual) == false || visual.asset == nullptr)
			return;

		const ClipSettings& settings = *visual.settings;
		for (double number : { visual.startSeconds, visual.durationSeconds, visual.sourceStart, visual.sourceSeconds })
			key += std::to_wstring(number) + L"|";
		for (int number : { id, (int)settings.isDisabled, (int)settings.isDenoised, (int)settings.isDeflickered, (int)settings.slowMotion, (int)settings.upscaler, (int)settings.upscaleInput, settings.upscaleModel, (int)settings.sharpener, (int)settings.upscaleSharpness, (int)settings.areFramesGenerated, (int)(GetClipDecodeScale(settings) * 4.0f) })
			key += std::to_wstring(number) + L"|";
		key += visual.asset->info.path + L"|" + BuildLookFilter(*visual.look, 1920, 1080, L"key") + L"|" + BuildClipTimeFilter(settings, visual.sourceSeconds, 0.0) + L"\n";
	};
	for (const EditorTimelineClip& clip : scene.clips)
		add(clip.id);
	for (const TimelineItem& item : scene.items)
	{
		if (item.kind == TimelineItemKind::Clip)
			add(item.id);
	}
	return key;
}

/* How loud a clip or an item is at the times of the timeline. */
QuickCut::LevelPoints QuickCut::EditorPage::GetSoundLevels(int id) const
{
	const Scene& scene = timeline->GetScene();
	int index = scene.FindClip(id);
	const TimelineItem* item = scene.FindItem(id);
	if (index < 0 && item == nullptr)
		return LevelPoints();

	double start = index >= 0 ? scene.clips[(size_t)index].startSeconds : item->startSeconds;
	LevelPoints levels = index >= 0 ? GetClipLevels(scene.clips[(size_t)index].settings, scene.clips[(size_t)index].durationSeconds, GetDuckLevels(scene, id)) : GetClipLevels(item->settings, item->durationSeconds, GetDuckLevels(scene, id));
	for (std::pair<double, double>& level : levels)
		level.first += start;
	return levels;
}

/* Everything FFmpeg does to a sound. */
std::wstring QuickCut::EditorPage::GetSoundKey(int id) const
{
	const Scene& scene = timeline->GetScene();
	int index = scene.FindClip(id);
	const TimelineItem* item = scene.FindItem(id);
	if (index < 0 && item == nullptr)
		return L"";

	ClipSettings settings = index >= 0 ? scene.clips[(size_t)index].settings : item->settings;
	double source = index >= 0 ? scene.clips[(size_t)index].sourceSeconds : item->durationSeconds * settings.speed;
	double duration = index >= 0 ? scene.clips[(size_t)index].durationSeconds : item->durationSeconds;
	double start = index >= 0 ? scene.clips[(size_t)index].startSeconds : item->startSeconds;
	double file = index >= 0 ? scene.clips[(size_t)index].sourceStart : item->sourceStart;
	settings.speedCurve = SpeedCurve::None; // Its filter has another name every time, and a new curve starts the streams again anyway.
	return BuildClipSoundFilter(settings, source, duration, 0.0, LevelPoints(), false) + L"|" + std::to_wstring(settings.audioTrack) + L"|" + std::to_wstring(file - start);
}

/* Starts the sound of a clip or an item at a time of the timeline, if it has one that can be heard. */
void QuickCut::EditorPage::PrepareSound(int id, double seconds, bool isReplaced)
{
	if (isReplaced == false && soundMixer.Has(id))
		return;

	const Scene& scene = timeline->GetScene();
	MixedSound sound;
	auto fill = [&](const MediaAsset& asset, const ClipSettings& settings, double start, double duration, double sourceStart, double sourceSeconds)
	{
		if (settings.isDisabled)
			return;

		double local = std::max(0.0, seconds - start);
		sound.info = asset.info;
		sound.audioTrack = settings.audioTrack;
		sound.filter = BuildClipSoundFilter(settings, sourceSeconds, duration, local, LevelPoints(), false);
		sound.fileSeconds = sourceStart + ClipTimeMap(settings, sourceSeconds).ToSource(local);
		sound.startSeconds = start + local;
		sound.durationSeconds = duration - local;
		sound.levels = GetSoundLevels(id);
	};

	int index = scene.FindClip(id);
	if (index >= 0)
	{
		const EditorTimelineClip& clip = scene.clips[(size_t)index];
		if (clip.HasSound() && scene.GetLane(Scene::mainSoundLane).isMuted == false)
			fill(*clip.asset, clip.settings, clip.startSeconds, clip.durationSeconds, clip.sourceStart, clip.sourceSeconds);
	}
	const TimelineItem* item = scene.FindItem(id);
	if (item != nullptr && item->HasSound() && scene.GetLane(Scene::GetLaneOf(*item)).isMuted == false)
		fill(*item->asset, item->settings, item->startSeconds, item->durationSeconds, item->sourceStart, item->durationSeconds * item->settings.speed);

	if (sound.durationSeconds <= 0.03)
		return;
	soundKeys[id] = GetSoundKey(id);
	if (isReplaced)
		soundMixer.Replace(id, sound);
	else
		soundMixer.Add(id, sound);
}

/* Large players show a little less detail while something moves, in full quality only when it would stutter otherwise. */
void QuickCut::EditorPage::GetPlaybackSize(int& width, int& height) const
{
	GetCacheSize(width, height);
	if (isPlaybackReduced && (width > 1280 || height > 1280))
		GetCanvasSize(1280, 720, width, height);
}

/* Stops what's behind the playhead and shows the scene when something in it is new. */
void QuickCut::EditorPage::UpdatePlayback(double seconds)
{
	const Scene& scene = timeline->GetScene();
	if (renderMilliseconds > 45.0 && isPlaybackReduced == false)
	{
		isPlaybackReduced = true;
		playedClips.clear();
	}
	int width = 0;
	int height = 0;
	GetPlaybackSize(width, height);
	UpdateCacheFormat();
	UpdateCacheRun(seconds);

	const double lead = 1.2 * playSpeed; // Seconds, that's how long FFmpeg may need for its first frame.
	std::vector<SceneVisual> visuals = scene.GetVisualsAt(seconds);
	std::vector<SceneVisual> coming = scene.GetVisualsAt(seconds + lead);
	bool isInTransition = false;
	for (const SceneVisual& visual : visuals)
	{
		SceneVisual other;
		double otherTime = 0.0;
		if (scene.GetTransitionOther(visual, seconds, other, otherTime))
		{
			coming.push_back(other);
			isInTransition = true;
		}
	}
	bool isNew = false;
	for (auto played = playedClips.begin(); played != playedClips.end();)
	{
		int id = played->first;
		auto isSame = [id](const SceneVisual& visual) { return visual.id == id; };
		if (std::any_of(visuals.begin(), visuals.end(), isSame) || std::any_of(coming.begin(), coming.end(), isSame))
		{
			played++;
			continue;
		}

		/* The next clip may start with a transition from this one's last picture. */
		if (scene.FindClip(id) >= 0)
		{
			lastMainClip = id;
			lastMainFrame = std::move(played->second.frame);
		}
		else
			lastClipFrames[id] = std::move(played->second.frame);
		played = playedClips.erase(played);
		isNew = true;
	}
	PrepareStreams(seconds, true);
	PrepareStreams(seconds + lead, false);

	/* The other picture of a transition is taken at its own time: the first frame before the cut, the last one after it. */
	for (const SceneVisual& visual : visuals)
	{
		SceneVisual other;
		double otherTime = 0.0;
		if (scene.GetTransitionOther(visual, seconds, other, otherTime) == false)
			continue;
		auto played = playedClips.find(other.id);
		if (played == playedClips.end())
			continue;
		if (played->second.stream != nullptr && played->second.frame.width <= 0)
			played->second.stream->Take(std::max(0.0, otherTime - played->second.startSeconds), played->second.frame);
		if (played->second.isShown == false)
			isNew = true;
	}

	if (UpdatePreparedPicture(seconds) || (isPlayedFromCache && ShowCachedPicture(seconds, 3)))
	{
		UpdateSounds(seconds);
		return;
	}

	shownCacheIndex = -1;
	bool isMoving = false;
	bool isWaiting = false;
	bool isExact = playSpeed == 1.0;
	for (const SceneVisual& visual : visuals)
	{
		PlayedClip& played = playedClips[visual.id];
		double elapsed = seconds - played.startSeconds;
		if (played.stream != nullptr && played.stream->Take(elapsed, played.frame))
			isNew = true;
		if (played.isShown == false)
			isNew = true;
		played.isShown = true;
		isWaiting = isWaiting || (played.frame.width <= 0 && elapsed < 1.5);

		/* When this computer can't decode the video fast enough, some of its frames are left out. */
		if (played.stream != nullptr && played.isReduced == false && played.stream->IsReady() && played.stream->GetDelay(elapsed) > 0.7)
		{
			played.isReduced = true;
			played.isStarted = false;
			played.stream.reset();
		}
		isExact = isExact && played.isReduced == false && (played.stream == nullptr || played.stream->GetDelay(elapsed) <= 0.0);
		const ClipSettings& settings = *visual.settings;
		isMoving = isMoving || settings.keyframes.IsEmpty() == false || settings.animations[0] > 0 || settings.animations[1] > 0;
	}

	int itemCount = 0;
	for (const TimelineItem& item : scene.items)
	{
		if (item.IsVisual() == false || item.IsActiveAt(seconds) == false)
			continue;
		itemCount++;
		isMoving = isMoving || item.keyframes.IsEmpty() == false;
	}
	if (itemCount != shownItemCount || isInTransition != wasInTransition)
		isNew = true;
	shownItemCount = itemCount;
	wasInTransition = isInTransition;

	double now = Animator::PreciseClock();
	isPictureWaiting = isPictureWaiting || isNew || isMoving || isInTransition;
	if (isPictureWaiting && isWaiting == false && now - lastSceneRender >= std::max(800.0 / streamFrameRate, renderMilliseconds * 1.4))
	{
		double renderStart = Animator::PreciseClock();
		isPictureWaiting = false;
		std::vector<BYTE> canvas;
		std::vector<BYTE> coverage;
		sceneRenderer.Render(scene, seconds, width, height, [&](const SceneVisual& visual, double) -> const MediaDecodedFrame*
		{
			auto played = playedClips.find(visual.id);
			if (played != playedClips.end() && played->second.frame.width > 0)
				return &played->second.frame;
			if (visual.id == lastMainClip && lastMainFrame.width > 0)
				return &lastMainFrame;
			auto last = lastClipFrames.find(visual.id);
			return last != lastClipFrames.end() ? &last->second : nullptr;
		}, canvas, showEmptyAreas ? &coverage : nullptr);
		ShowCanvas(canvas, width, height, showEmptyAreas ? &coverage : nullptr);
		renderMilliseconds += (Animator::PreciseClock() - renderStart - renderMilliseconds) * 0.2;

		long long index = previewCache.GetIndex(seconds);
		if (isExact && GetCacheMode() != CacheMode::Never && previewCache.HasFormat(width, height) && previewCache.Has(index) == false)
			previewCache.Add(index, GetCacheKey(index / previewCache.GetFrameRate()), std::move(canvas), width, height);
	}
	UpdateSounds(seconds);
}

/* In a prepared part nothing has to be drawn, its picture is shown as it is. */
bool QuickCut::EditorPage::UpdatePreparedPicture(double seconds)
{
	/* A ready-made part has no empty areas marked, so the player draws the scene itself while they are shown. */
	if (showEmptyAreas)
		return false;
	const PreparedPart* part = FindPreparedPart(seconds);
	if (part == nullptr || part != preparedPlaying)
		return false;

	MediaDecodedFrame frame;
	if (seconds >= preparedStart && preparedStream.Take(seconds - preparedStart, frame) && frame.width > 0)
		ShowCanvas(frame.pixels, frame.width, frame.height);
	return true;
}

/* What's over is closed. Another volume is heard at once, another effect as soon as FFmpeg has begun with it. */
void QuickCut::EditorPage::UpdateSounds(double seconds)
{
	const Scene& scene = timeline->GetScene();
	soundMixer.SetVolume(isProjectMuted ? 0.0f : 1.0f);
	bool isChanged = isSoundEdited;
	isSoundEdited = false;
	for (int id : soundMixer.GetIds())
	{
		int index = scene.FindClip(id);
		const TimelineItem* item = scene.FindItem(id);
		const ClipSettings* settings = index >= 0 ? &scene.clips[(size_t)index].settings : item != nullptr ? &item->settings : nullptr;
		double end = index >= 0 ? scene.clips[(size_t)index].GetEndSeconds() : item != nullptr ? item->GetEndSeconds() : 0.0;
		bool isMuted = scene.GetLane(item != nullptr ? Scene::GetLaneOf(*item) : Scene::mainSoundLane).isMuted;
		if (settings == nullptr || seconds >= end || isMuted || settings->isDisabled)
		{
			soundMixer.Remove(id);
			continue;
		}
		if (isChanged == false)
			continue;

		soundMixer.SetLevels(id, GetSoundLevels(id));
		std::wstring key = GetSoundKey(id);
		if (key != soundKeys[id])
			PrepareSound(id, std::max(seconds + 0.35, end - (index >= 0 ? scene.clips[(size_t)index].durationSeconds : item->durationSeconds)), true);
		soundKeys[id] = key;
	}
}




/* Every frame of the window: playback, animated files in the media list and what other threads have finished. */
void QuickCut::EditorPage::OnAnimationTick()
{
	if (isBuilt == false)
		return;

	PollExportJob();
	PollClipTask();
	PollSpeechTask();
	PollFileTask();
	if (agentChangeTime != 0 && GetTickCount64() - agentChangeTime > 6000)
	{
		agentChangeTime = 0;
		UpdateSaveLabel();
	}
	if (UpscaleStatus::GetAnswerCount() != shownUpscaleAnswers)
	{
		shownUpscaleAnswers = UpscaleStatus::GetAnswerCount();
		UpdateClipPanel();
	}
	if (MusicBeats::GetAnswerCount() != shownBeatAnswers)
	{
		/* The beats of a song were found. That's nothing the user did, so there's nothing to save or to undo. */
		shownBeatAnswers = MusicBeats::GetAnswerCount();
		bool isChanged = false;
		timeline->ChangeScene([&isChanged](Scene& scene) { isChanged = FollowMusic(scene, true); });
		if (isChanged)
		{
			UpdateLookTarget(true);
			if (isPlaying && GetStreamKey() != streamedScene)
				RestartPlayback();
			else if (isPlaying == false)
				SchedulePreview(timeline->GetPlayheadSeconds());
		}
	}
	PollAutosave();
	PollRecording();
	PollVoicePanel();
	screenRecorder.Update();
	if (libraryGrid->activeId >= 0 && auditionStream.IsRunning() == false)
		StopAudition();
	if (frameLoader.GetReadyFilmstripCount() != shownFilmstrips)
	{
		shownFilmstrips = frameLoader.GetReadyFilmstripCount();
		timeline->Invalidate();
	}

	if (visible == false)
	{
		StopAudition();
		if (isPlaying)
			StopPlayback(false);
		StopSourceAnimation();
		return;
	}

	/* The checkerboard in the player moves on its own while it's shown. */
	if (showEmptyAreas && emptyAreasOverlay != nullptr && emptyAreasOverlay->visible)
		emptyAreasOverlay->Invalidate();

	ULONGLONG now = GetTickCount64();
	UpdateMeters();
	UpdateCameras();
	UpdateCacheFiller();
	if (shuttleSpeed != 0.0 && isPlaying == false)
	{
		/* The next picture is only asked for when the last one is there, so it never gets stuck. */
		if (previewPending == false)
		{
			double next = playStartSeconds + (Animator::PreciseClock() - playStartClock) / 1000.0 * shuttleSpeed;
			double total = timeline->GetTotalSeconds();
			bool isAtEnd = next <= 0.0 || next >= total;
			playbackTick = true;
			timeline->SetPlayheadSeconds(std::max(0.0, std::min(total, next)));
			timeline->ShowPlayhead();
			playbackTick = false;
			SchedulePreview(timeline->GetPlayheadSeconds());
			if (isAtEnd)
			{
				shuttleSpeed = 0.0;
				playButton->SetGlyph(EditorGlyph::Play);
			}
		}
	}
	if (isPlaying)
	{
		if (isPrerolling && UpdatePreroll() == false)
			return;

		/* The timeline doesn't have to move more often than the picture, but not less smoothly than the rest of the window either. */
		double clock = Animator::PreciseClock();
		if (clock - lastPlaybackUpdate < 800.0 / std::max(60, streamFrameRate))
			return;
		lastPlaybackUpdate = clock;

		double total = timeline->GetTotalSeconds();
		double next = playStartSeconds + (clock - playStartClock) / 1000.0 * playSpeed;
		playbackTick = true;
		timeline->SetPlayheadSeconds(std::min(next, total));
		timeline->ShowPlayhead();
		playbackTick = false;
		if (next >= total)
			StopPlayback(true);
		else
			UpdatePlayback(next);
		return;
	}

	if (previewShowsSource && sourceAnimating)
	{
		const EditorMediaItem* item = mediaList->GetItem(previewSourceItem);
		if (item == nullptr || item->asset == nullptr)
		{
			StopSourceAnimation();
			return;
		}

		const MediaInfo& info = item->asset->info;
		double played = (double)(now - sourceAnimStartClock) / 1000.0;
		if (frameStream.IsRunning() == false)
		{
			int width = 0;
			int height = 0;
			GetSourceSize(width, height);
			frameStream.Start(info.path, info, std::fmod(played, std::max(0.1, info.durationSeconds)), width, height, std::max(10, std::min(GetPlayerFrameRate(), (int)std::ceil(info.frameRate))));
			sourceStreamClock = now;
		}
		if (info.durationSeconds > 0.05)
		{
			previewSourceSeconds = (float)std::fmod(played, info.durationSeconds);
			UpdateTimecode(previewSourceSeconds);
		}
		MediaDecodedFrame frame;
		if (frameStream.Take((double)(now - sourceStreamClock) / 1000.0, frame))
			ApplyPreviewFrame(frame);
		return;
	}

	PollSourceFrame();
	UpdatePausedPicture();
}
