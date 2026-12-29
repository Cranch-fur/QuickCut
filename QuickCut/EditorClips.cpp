#include "Editor.h"
#include "MessageBox.h"
#include "MotionAnalysis.h"






/*
	The settings of clips: the panel on the right, the frame with handles in the player
	and the longer calculations of the stabilization and the tracking.
*/
namespace QuickCut
{
	static constexpr float pi = 3.14159265f;

	std::vector<BYTE> GetBitmapPixels(Gdiplus::Bitmap* bitmap)
	{
		std::vector<BYTE> pixels;
		if (bitmap == nullptr)
			return pixels;

		Gdiplus::Rect area(0, 0, (INT)bitmap->GetWidth(), (INT)bitmap->GetHeight());
		Gdiplus::BitmapData data = {};
		if (bitmap->LockBits(&area, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) != Gdiplus::Ok)
			return pixels;

		for (int y = 0; y < area.Height; y++)
		{
			const BYTE* row = (const BYTE*)data.Scan0 + (std::ptrdiff_t)y * data.Stride;
			pixels.insert(pixels.end(), row, row + (size_t)area.Width * 4);
		}
		bitmap->UnlockBits(&data);
		return pixels;
	}

	float GetPictureAspect(const MediaInfo& info)
	{
		return info.width > 0 && info.height > 0 ? (float)info.width / info.height : 16.0f / 9.0f;
	}

	/* From a place in the picture of the clip, measured from its middle, to the canvas and back. */
	Point ToCanvas(const ClipPlacement& placement, float canvasAspect, float x, float y)
	{
		float angle = placement.rotation * pi / 180.0f;
		float wide = x * placement.width * canvasAspect;
		float high = y * placement.height;
		return Point(placement.centerX + (wide * std::cos(angle) - high * std::sin(angle)) / canvasAspect, placement.centerY + wide * std::sin(angle) + high * std::cos(angle));
	}

	Point ToPicture(const ClipPlacement& placement, float canvasAspect, float moveX, float moveY)
	{
		float angle = -placement.rotation * pi / 180.0f;
		float wide = moveX * canvasAspect;
		float width = std::fabs(placement.width) < 0.0001f ? 0.0001f : placement.width;
		float height = std::fabs(placement.height) < 0.0001f ? 0.0001f : placement.height;
		return Point((wide * std::cos(angle) - moveY * std::sin(angle)) / canvasAspect / width, (wide * std::sin(angle) + moveY * std::cos(angle)) / height);
	}
}




void QuickCut::EditorPage::BuildClipPanel()
{
	clipPanel->onSettingsChanged = [this](const std::wstring& change, const ClipSettings& settings) { ChangeSelectedSettings(change, settings); };
	clipPanel->onLookChanged = [this](const std::wstring& change, const std::function<void(ClipLook&)>& apply) { ChangeSelectedLook(change, apply); };
	clipPanel->onCommand = [this](ClipCommand command, int value) { OnClipCommand(command, value); };
	clipPanel->onPageChanged = [this]()
	{
		pickedCommand = -1;
		UpdateClipPanel();
	};
	clipPanel->onSeek = [this](double localSeconds)
	{
		const EditorTimelineClip* clip = timeline->GetSelectedClip();
		const TimelineItem* item = timeline->GetSelectedItem();
		if (clip != nullptr || item != nullptr)
			timeline->SetPlayheadSeconds((clip != nullptr ? clip->startSeconds : item->startSeconds) + localSeconds);
	};
	clipPanel->onDurationChanged = [this](double seconds)
	{
		ClipSettings settings;
		ClipContext context;
		if (GetSelectedSettings(settings, context) == false)
			return;

		SaveUndoState(L"clip duration " + std::to_wstring(context.id));
		SetClipSettings(context.id, settings, std::max(0.1, seconds));
		OnSceneEdited(true);
	};

	/* A click on the picture selects the clip that's shown. */
	itemsLayer->onPictureClicked = [this](Point point)
	{
		if (previewShowsSource)
			return false;

		/* What's in front comes first. */
		const Scene& scene = timeline->GetScene();
		std::vector<SceneVisual> visuals = scene.GetVisualsAt(timeline->GetPlayheadSeconds());
		float aspect = GetPreviewAspectRatio();
		int found = 0;
		for (const SceneVisual& visual : visuals)
		{
			double local = timeline->GetPlayheadSeconds() - visual.startSeconds;
			ClipPlacement placement = GetClipPlacement(*visual.settings, local, visual.ToFile(local), visual.durationSeconds, GetPictureAspect(visual.asset->info), aspect);
			Point place = ToPicture(placement, aspect, point.x - placement.centerX, point.y - placement.centerY);
			int index = scene.FindClip(visual.id);
			const TimelineItem* item = scene.FindItem(visual.id);
			bool isLocked = scene.GetLane(item != nullptr ? Scene::GetLaneOf(*item) : 0).isLocked;
			bool isInside = std::fabs(place.x) <= 0.5f && std::fabs(place.y) <= 0.5f;
			if (isLocked == false && (isInside || (index >= 0 && found == 0)))
				found = visual.id;
		}
		if (found == 0)
			return false;

		if (timeline->GetSelectedId() == found)
			return clipPanel->GetPage() == ClipPage::Mask || clipPanel->GetPage() == ClipPage::ColorMask || clipPanel->GetPage() == ClipPage::Tracking;
		timeline->Select(found);
		return true;
	};
	itemsLayer->onPicked = [this](Point point) { OnColorPicked(point); };
	itemsLayer->onBrushed = [this](Point point, bool isStarting) { OnBrushed(point, isStarting); };
	itemsLayer->onFrameStarted = [this]()
	{
		ClipContext context;
		GetSelectedSettings(dragSettings, context);
	};
	itemsLayer->onFrameChanged = [this](const CanvasFrame& changed) { OnClipFrameChanged(changed); };
}

/* The seconds between the start of a clip and the playhead, never outside of the clip. */
double QuickCut::EditorPage::GetLocalSeconds(double startSeconds, double durationSeconds) const
{
	return std::max(0.0, std::min(durationSeconds, timeline->GetPlayheadSeconds() - startSeconds));
}

/* The settings of the selected clip or sound, returns false when neither is selected. */
bool QuickCut::EditorPage::GetSelectedSettings(ClipSettings& settings, ClipContext& context) const
{
	const Scene& scene = timeline->GetScene();
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	if (item != nullptr && item->HasSettings() == false)
		return false;

	if (item != nullptr && item->kind == TimelineItemKind::Adjustment)
	{
		settings = item->settings;
		context.look = item->look;
		context.kind = ClipKind::Adjustment;
		context.id = item->id;
		context.isOverlay = true;
		context.name = item->text;
		context.durationSeconds = context.sourceSeconds = item->durationSeconds;
		context.localSeconds = GetLocalSeconds(item->startSeconds, item->durationSeconds);
		context.pictureAspect = context.canvasAspect = GetPreviewAspectRatio();
		context.isPicking = pickedCommand >= 0;
		return true;
	}

	std::shared_ptr<MediaAsset> asset = clip != nullptr ? clip->asset : item != nullptr ? item->asset : nullptr;
	if (asset == nullptr)
		return false;

	const MediaInfo& info = asset->info;
	bool isSound = info.mediaType == MediaType::Audio || (item != nullptr && item->kind == TimelineItemKind::Sound);
	settings = clip != nullptr ? clip->settings : item->settings;
	context.look = clip != nullptr ? clip->look : item->look;
	context.kind = isSound ? ClipKind::Sound : info.mediaType == MediaType::Image ? ClipKind::Picture : ClipKind::Video;
	context.id = timeline->GetSelectedId();
	context.isOverlay = item != nullptr;
	context.name = clip != nullptr ? clip->name : item->text;
	context.durationSeconds = clip != nullptr ? clip->durationSeconds : item->durationSeconds;
	context.sourceSeconds = clip != nullptr ? clip->sourceSeconds : item->durationSeconds * item->settings.speed;
	context.sourceStart = clip != nullptr ? clip->sourceStart : item->sourceStart;
	context.localSeconds = GetLocalSeconds(clip != nullptr ? clip->startSeconds : item->startSeconds, context.durationSeconds);
	context.hasSound = info.hasAudio || info.mediaType == MediaType::Audio;
	context.channelCount = info.audioChannels;
	if (settings.audioTrack > 0 && settings.audioTrack < (int)info.audioTracks.size())
		context.channelCount = info.audioTracks[(size_t)settings.audioTrack].channels;
	if (info.audioTracks.size() > 1)
	{
		for (int i = 0; i < (int)info.audioTracks.size(); i++)
			context.audioTracks.push_back(GetAudioTrackName(info, i));
		context.audioTracks.push_back(GetAudioTrackName(info, -1));
	}
	if (isSound)
		return true;

	context.pictureAspect = GetPictureAspect(info);
	context.fileWidth = info.width;
	context.fileHeight = info.height;
	context.canvasAspect = GetPreviewAspectRatio();
	context.thumbnail = asset->thumbnail;
	context.isPicking = pickedCommand >= 0;
	for (size_t i = 0; i < scene.clips.size(); i++)
	{
		const EditorTimelineClip& other = scene.clips[i];
		if (other.id != context.id && other.HasPicture() && other.asset->thumbnail != nullptr)
			context.otherClips.push_back({ other.id, std::to_wstring(i + 1) + L". " + other.name });
	}
	if (clipTask != nullptr && clipTask->clip == context.id)
		context.taskProgress = clipTask->progress.load();
	return true;
}

void QuickCut::EditorPage::UpdateClipPanel()
{
	if (isBuilt == false)
		return;

	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context))
		clipPanel->SetClip(settings, context);
	else
		pickedCommand = -1;
	itemsLayer->isPicking = pickedCommand >= 0;
	UpdateClipFrame();
}

/* The playhead has moved: values with keyframes have changed. */
void QuickCut::EditorPage::UpdateClipTime()
{
	if (isBuilt == false)
		return;

	if (transcript->visible)
		transcript->SetTime(timeline->GetPlayheadSeconds());

	const TimelineItem* item = timeline->GetSelectedItem();
	if (item != nullptr && item->HasSettings() == false && (item->keyframes.IsEmpty() == false || itemPanel->GetPage() == TextPage::Tracking))
		UpdateTextPanel();

	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context))
		clipPanel->SetTime(context.localSeconds);
	UpdateClipFrame();
}

/* While a mask is painted, the player shows the brush and the picture without the mask. */
void QuickCut::EditorPage::UpdateBrush()
{
	CanvasBrush brush;
	ClipSettings settings;
	ClipContext context;
	const TimelineItem* item = timeline->GetSelectedItem();
	double now = timeline->GetPlayheadSeconds();
	bool isPainting = clipPanel->IsPainting() && isPlaying == false && previewShowsSource == false && GetSelectedSettings(settings, context);
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	double start = clip != nullptr ? clip->startSeconds : item != nullptr ? item->startSeconds : 0.0;
	isPainting = isPainting && context.kind != ClipKind::Sound && now >= start - 0.001 && now <= start + context.durationSeconds + 0.001 && timeline->GetScene().GetLane(item != nullptr ? Scene::GetLaneOf(*item) : 0).isLocked == false;
	if (isPainting)
	{
		double local = context.localSeconds;
		ClipPage page = clipPanel->GetPage();
		int first = (int)(page == ClipPage::ColorMask ? ClipProperty::ColorMaskX : ClipProperty::MaskX);
		brush.isShown = true;
		brush.placement = GetClipPlacement(settings, local, context.sourceStart + ClipTimeMap(settings, context.sourceSeconds).ToSource(local), context.durationSeconds, context.pictureAspect, context.canvasAspect);
		brush.size = clipPanel->GetBrushSize() * std::fabs(brush.placement.height);
		brush.offsetX = settings.Get((ClipProperty)first, local) / 100.0f;
		brush.offsetY = settings.Get((ClipProperty)(first + 1), local) / 100.0f;
		brush.rotation = settings.Get((ClipProperty)(first + 4), local);
		brush.strokes = (settings.*EditorClipPanel::GetMaskOf(page)).strokes;
	}
	itemsLayer->SetBrush(brush);
	int painted = isPainting && clipPanel->GetPage() == ClipPage::Mask ? context.id : 0;
	if (painted == paintedClip)
		return;

	paintedClip = painted;
	if (isPlaying == false && previewShowsSource == false)
		SchedulePreview((float)now);
}

/* A place on the canvas becomes one in the picture, before the mask was moved and turned. */
void QuickCut::EditorPage::OnBrushed(Point point, bool isStarting)
{
	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context) == false || clipPanel->IsPainting() == false)
		return;

	double local = context.localSeconds;
	ClipPage page = clipPanel->GetPage();
	int first = (int)(page == ClipPage::ColorMask ? ClipProperty::ColorMaskX : ClipProperty::MaskX);
	ClipPlacement placement = GetClipPlacement(settings, local, context.sourceStart + ClipTimeMap(settings, context.sourceSeconds).ToSource(local), context.durationSeconds, context.pictureAspect, context.canvasAspect);
	Point place = ToPicture(placement, context.canvasAspect, point.x - placement.centerX, point.y - placement.centerY);
	float wide = (place.x - settings.Get((ClipProperty)first, local) / 100.0f) * context.pictureAspect;
	float high = place.y - settings.Get((ClipProperty)(first + 1), local) / 100.0f;
	float angle = -settings.Get((ClipProperty)(first + 4), local) * 3.14159265f / 180.0f;
	std::pair<float, float> spot((wide * std::cos(angle) - high * std::sin(angle)) / context.pictureAspect + 0.5f, wide * std::sin(angle) + high * std::cos(angle) + 0.5f);

	MaskSettings& mask = settings.*EditorClipPanel::GetMaskOf(page);
	std::shared_ptr<std::vector<BrushStroke>> strokes = mask.strokes != nullptr ? std::make_shared<std::vector<BrushStroke>>(*mask.strokes) : std::make_shared<std::vector<BrushStroke>>();
	if (isStarting || strokes->empty())
	{
		strokeCount++;
		strokes->push_back({ clipPanel->IsErasing(), clipPanel->GetBrushSize(), {} });
	}
	else
	{
		/* Points closer together than this can't be told apart. */
		const std::pair<float, float>& last = strokes->back().points.back();
		if (std::hypot((spot.first - last.first) * context.pictureAspect, spot.second - last.second) < std::max(0.002f, strokes->back().size * 0.04f))
			return;
	}
	strokes->back().points.push_back(spot);
	mask.strokes = strokes;
	ChangeSelectedSettings(L"brush " + std::to_wstring(strokeCount), settings);
}

/* The frame in the player belongs to the open page: the clip itself, its mask or the object that's followed. */
void QuickCut::EditorPage::UpdateClipFrame()
{
	UpdateBrush();
	CanvasFrame frame;
	if (GetTrackingFrame(frame))
	{
		itemsLayer->SetFrame(frame);
		return;
	}

	ClipSettings settings;
	ClipContext context;
	const Scene& scene = timeline->GetScene();
	const TimelineItem* item = timeline->GetSelectedItem();
	double now = timeline->GetPlayheadSeconds();
	SceneVisual visual;
	bool isVisual = scene.GetVisual(timeline->GetSelectedId(), visual);
	if (item != nullptr && item->kind == TimelineItemKind::Adjustment && clipPanel->GetPage() == ClipPage::Mask)
	{
		visual.startSeconds = item->startSeconds;
		visual.durationSeconds = item->durationSeconds;
		isVisual = true;
	}
	LaneState lane = scene.GetLane(item != nullptr ? Scene::GetLaneOf(*item) : 0);
	bool isAtEnd = visual.startSeconds + visual.durationSeconds >= scene.GetEndSeconds() - 0.01 && now >= scene.GetEndSeconds() - 0.05;
	bool isAtPlayhead = isVisual && now >= visual.startSeconds - 0.001 && (now < visual.startSeconds + visual.durationSeconds - 0.001 || isAtEnd);
	if (isPlaying || previewShowsSource || isAtPlayhead == false || lane.isHidden || lane.isLocked || pickedCommand >= 0 || GetSelectedSettings(settings, context) == false || context.kind == ClipKind::Sound)
	{
		itemsLayer->SetFrame(frame);
		return;
	}

	double local = context.localSeconds;
	ClipPlacement placement = GetClipPlacement(settings, local, context.sourceStart + ClipTimeMap(settings, context.sourceSeconds).ToSource(local), context.durationSeconds, context.pictureAspect, context.canvasAspect);
	ClipPage page = clipPanel->GetPage();
	bool isColorMask = page == ClipPage::ColorMask;
	const MaskSettings& mask = isColorMask ? settings.colorMask : settings.mask;
	frame.isShown = true;
	if (page == ClipPage::Mask || isColorMask)
	{
		if (mask.shape == MaskShape::None || mask.shape == MaskShape::Brush || (isColorMask ? settings.isColorMasked : settings.isMasked) == false)
		{
			itemsLayer->SetFrame(CanvasFrame());
			return;
		}

		int first = (int)(isColorMask ? ClipProperty::ColorMaskX : ClipProperty::MaskX);
		auto get = [&](int offset) { return settings.Get((ClipProperty)(first + offset), local); };
		Point center = ToCanvas(placement, context.canvasAspect, get(0) / 100.0f, get(1) / 100.0f);
		frame.isClip = false;
		frame.isRound = mask.shape == MaskShape::Circle;
		frame.centerX = center.x;
		frame.centerY = center.y;
		frame.width = mask.shape == MaskShape::Split || mask.shape == MaskShape::Filmstrip ? placement.width : get(2) / 100.0f * placement.width / context.pictureAspect;
		frame.height = mask.shape == MaskShape::Split ? 0.05f * placement.height : get(3) / 100.0f * placement.height;
		frame.rotation = placement.rotation + get(4);
	}
	else if (page == ClipPage::Tracking && settings.isTracked)
	{
		frame.isShown = settings.track == nullptr && (clipTask == nullptr || clipTask->isTracking == false);
		Point center = ToCanvas(placement, context.canvasAspect, settings.trackX - 0.5f, settings.trackY - 0.5f);
		frame.isClip = false;
		frame.isRotatable = false;
		frame.centerX = center.x;
		frame.centerY = center.y;
		frame.width = settings.trackSize * placement.width / context.pictureAspect;
		frame.height = settings.trackSize * placement.height;
		frame.rotation = placement.rotation;
	}
	else
	{
		frame.centerX = placement.centerX;
		frame.centerY = placement.centerY;
		frame.width = placement.width;
		frame.height = placement.height;
		frame.rotation = placement.rotation;
	}
	itemsLayer->SetFrame(frame);
}

/* Dragging in the player changes the same values as the sliders, starting from what they were when it began. */
void QuickCut::EditorPage::OnClipFrameChanged(const CanvasFrame& changed)
{
	const TimelineItem* selected = timeline->GetSelectedItem();
	if (selected != nullptr && selected->HasSettings() == false)
	{
		SaveUndoState(L"text frame");
		int id = selected->id;
		timeline->ChangeScene([&](Scene& scene)
		{
			TimelineItem* item = scene.FindItem(id);
			item->trackX = std::max(0.0f, std::min(1.0f, changed.centerX));
			item->trackY = std::max(0.0f, std::min(1.0f, changed.centerY));
			item->trackSize = std::max(0.05f, std::min(0.8f, changed.height));
		});
		OnSceneEdited(false);
		return;
	}

	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context) == false)
		return;

	double local = context.localSeconds;
	ClipPlacement placement = GetClipPlacement(dragSettings, local, context.sourceStart + ClipTimeMap(dragSettings, context.sourceSeconds).ToSource(local), context.durationSeconds, context.pictureAspect, context.canvasAspect);
	float moveX = changed.centerX;
	float moveY = changed.centerY;
	float factor = 1.0f;
	float turn = 0.0f;
	settings = dragSettings;
	ClipPage page = clipPanel->GetPage();
	bool isColorMask = page == ClipPage::ColorMask;
	if (page == ClipPage::Mask || isColorMask)
	{
		int first = (int)(isColorMask ? ClipProperty::ColorMaskX : ClipProperty::MaskX);
		auto get = [&](int offset) { return dragSettings.Get((ClipProperty)(first + offset), local); };
		auto set = [&](int offset, float value) { if (std::fabs(value - get(offset)) > 0.001f) settings.Set((ClipProperty)(first + offset), local, value); };
		Point place = ToPicture(placement, context.canvasAspect, moveX - placement.centerX, moveY - placement.centerY);
		MaskShape shape = isColorMask ? settings.colorMask.shape : settings.mask.shape;
		set(0, place.x * 100.0f);
		set(1, place.y * 100.0f);
		factor = shape == MaskShape::Split ? 1.0f : changed.height / std::max(0.0001f, get(3) / 100.0f * std::fabs(placement.height));
		if (std::fabs(factor - 1.0f) > 0.001f)
		{
			set(2, get(2) * factor);
			set(3, get(3) * factor);
		}
		set(4, changed.rotation - placement.rotation);
	}
	else if (page == ClipPage::Tracking && settings.isTracked)
	{
		Point place = ToPicture(placement, context.canvasAspect, moveX - placement.centerX, moveY - placement.centerY);
		settings.trackX = std::max(0.0f, std::min(1.0f, place.x + 0.5f));
		settings.trackY = std::max(0.0f, std::min(1.0f, place.y + 0.5f));
		settings.trackSize = std::max(0.05f, std::min(0.8f, changed.height / std::max(0.0001f, placement.height)));
	}
	else
	{
		factor = changed.width / (std::fabs(placement.width) < 0.0001f ? 0.0001f : placement.width);
		turn = changed.rotation - placement.rotation;
		moveX -= placement.centerX;
		moveY -= placement.centerY;
		auto add = [&](ClipProperty property, float difference)
		{
			if (std::fabs(difference) > 0.0001f)
				settings.Set(property, local, dragSettings.Get(property, local) + difference);
		};
		add(ClipProperty::PositionX, moveX * 100.0f);
		add(ClipProperty::PositionY, moveY * 100.0f);
		add(ClipProperty::Rotation, turn);
		if (std::fabs(factor - 1.0f) > 0.0005f)
		{
			/* 100 % is easy to find again. */
			float scale = dragSettings.Get(ClipProperty::ScaleX, local) * factor;
			if (std::fabs(scale - 100.0f) < 1.5f)
				scale = 100.0f;
			settings.Set(ClipProperty::ScaleX, local, scale);
			if (settings.isScaleUniform == false)
				settings.Set(ClipProperty::ScaleY, local, dragSettings.Get(ClipProperty::ScaleY, local) * factor);
		}
	}
	ChangeSelectedSettings(L"clip frame", settings);
}




void QuickCut::EditorPage::SetClipSettings(int id, const ClipSettings& settings, double durationSeconds)
{
	timeline->ChangeScene([&](Scene& scene)
	{
		TimelineItem* item = scene.FindItem(id);
		int index = scene.FindClip(id);
		if (item != nullptr)
		{
			item->settings = settings;
			item->durationSeconds = durationSeconds;
			item->layer = scene.FindFreeLayer(*item, item->layer);
		}
		if (index < 0)
			return;

		EditorTimelineClip& clip = scene.clips[(size_t)index];
		clip.settings = settings;
		clip.durationSeconds = durationSeconds;
		if (clip.IsStill())
			clip.sourceSeconds = durationSeconds;
		if (timeline->IsMagnetOn())
			scene.CloseGaps();
		else
			scene.PushClips();
	});
}

/* With another speed the keyframes and the playhead stay at the same pictures. */
void QuickCut::EditorPage::ApplySettings(int id, const ClipSettings& settings)
{
	const Scene& scene = timeline->GetScene();
	int index = scene.FindClip(id);
	const TimelineItem* item = scene.FindItem(id);
	if (index < 0 && item == nullptr)
		return;

	const EditorTimelineClip* clip = index >= 0 ? &scene.clips[(size_t)index] : nullptr;
	const ClipSettings before = clip != nullptr ? clip->settings : item->settings;
	bool isStill = clip != nullptr ? clip->IsStill() : item->asset == nullptr || item->asset->info.mediaType == MediaType::Image;
	double start = clip != nullptr ? clip->startSeconds : item->startSeconds;
	double source = clip != nullptr ? clip->sourceSeconds : item->durationSeconds * item->settings.speed;
	double duration = clip != nullptr ? clip->durationSeconds : item->durationSeconds;
	double end = start + duration;
	double playhead = timeline->GetPlayheadSeconds();
	ClipSettings changed = settings;
	bool isTimeChanged = isStill == false && (before.speed != changed.speed || before.speedCurve != changed.speedCurve || before.speedPoints != changed.speedPoints);
	if (isTimeChanged)
	{
		ClipTimeMap oldMap(before, source);
		ClipTimeMap newMap(changed, source);
		auto convert = [&oldMap, &newMap](double seconds) { return newMap.ToLocal(oldMap.ToSource(seconds)); };
		changed.keyframes.ChangeTimes(convert);
		duration = newMap.GetDuration();
		if (playhead >= start && playhead <= end)
			playhead = start + convert(playhead - start);
	}

	SetClipSettings(id, changed, duration);
	if (isTimeChanged && id == timeline->GetSelectedId())
		timeline->SetPlayheadSeconds(playhead);
}

/* Of every clip that's selected. */
void QuickCut::EditorPage::ChangeSelectedSettings(const std::wstring& change, const ClipSettings& settings)
{
	ClipSettings before;
	ClipContext context;
	if (GetSelectedSettings(before, context) == false)
		return;

	SaveUndoState(change);
	ApplySettings(context.id, settings);

	/* The others that are selected get the same change, but keep everything else they have. */
	double playhead = timeline->GetPlayheadSeconds();
	double local = context.localSeconds;
	for (int id : timeline->GetSelection())
	{
		const Scene& scene = timeline->GetScene();
		int index = scene.FindClip(id);
		const TimelineItem* item = scene.FindItem(id);
		if (id == context.id || (index < 0 && (item == nullptr || item->HasSettings() == false)))
			continue;

		double start = index >= 0 ? scene.clips[(size_t)index].startSeconds : item->startSeconds;
		double duration = index >= 0 ? scene.clips[(size_t)index].durationSeconds : item->durationSeconds;
		ClipSettings changed = index >= 0 ? scene.clips[(size_t)index].settings : item->settings;
		changed.TakeChanges(before, settings, local, std::max(0.0, std::min(duration, playhead - start)));
		ApplySettings(id, changed);
	}
	OnSceneEdited(true);
}

/* Changes the effects of the selected clip and of the others that are selected with it. */
void QuickCut::EditorPage::ChangeSelectedLook(const std::wstring& change, const std::function<void(ClipLook&)>& apply)
{
	int target = timeline->GetSelectedId();
	ClipSettings settings;
	ClipContext context;
	if (target == 0 || GetSelectedSettings(settings, context) == false)
		return;

	SaveUndoState(change);
	bool isForSelection = timeline->IsSelected(target);
	timeline->ChangeScene([&](Scene& scene)
	{
		for (EditorTimelineClip& clip : scene.clips)
		{
			if (clip.id == target || (isForSelection && timeline->IsSelected(clip.id)))
				apply(clip.look);
		}
		for (TimelineItem& item : scene.items)
		{
			if (item.id == target || (isForSelection && timeline->IsSelected(item.id) && (item.kind == TimelineItemKind::Clip || item.kind == TimelineItemKind::Adjustment)))
				apply(item.look);
		}
	});
	OnSceneEdited(true);
}

/* Changes the colors of the clip the tab "Correction" is about, or of all. */
void QuickCut::EditorPage::ChangeColors(const std::wstring& change, const std::function<void(ClipSettings&)>& apply, bool isForAllClips)
{
	int target = GetTargetClip();
	if (target == 0)
		return;

	SaveUndoState(change);
	timeline->ChangeScene([&](Scene& scene)
	{
		for (EditorTimelineClip& clip : scene.clips)
		{
			if (clip.id == target || isForAllClips)
				apply(clip.settings);
		}
		for (TimelineItem& item : scene.items)
		{
			if (item.id == target || (isForAllClips && item.kind == TimelineItemKind::Clip))
				apply(item.settings);
		}
	});
	OnSceneEdited(false);
}




void QuickCut::EditorPage::OnClipCommand(ClipCommand command, int value)
{
	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context) == false)
		return;

	const Scene& scene = timeline->GetScene();
	switch (command)
	{
		case ClipCommand::PickKeyColor:
		case ClipCommand::PickHue:
			pickedCommand = pickedCommand >= 0 ? -1 : (int)command;
			if (isPlaying)
				StopPlayback(true);
			UpdateClipPanel();
			return;

		case ClipCommand::ChooseLut:
		{
			HWND owner = window != nullptr ? window->GetHandle() : nullptr;
			wchar_t path[MAX_PATH] = {};
			std::wstring filter = Tr(L"Color tables") + std::wstring(1, L'\0') + L"*.cube" + std::wstring(1, L'\0') + Tr(L"All files") + std::wstring(1, L'\0') + L"*.*" + std::wstring(2, L'\0');
			OPENFILENAMEW dialog = {};
			dialog.lStructSize = sizeof(dialog);
			dialog.hwndOwner = owner;
			dialog.lpstrFilter = filter.c_str();
			dialog.lpstrFile = path;
			dialog.nMaxFile = MAX_PATH;
			dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
			if (GetOpenFileNameW(&dialog) == FALSE)
				return;

			settings.lut = LoadColorLut(path);
			if (settings.lut == nullptr)
			{
				ShowMessage(window, Tr(L"This file isn't a color table with three dimensions."), Tr(L"LUT"), MB_OK | MB_ICONWARNING);
				return;
			}
			settings.isLutUsed = true;
			ChangeSelectedSettings(L"", settings);
			return;
		}

		case ClipCommand::FindColors:
		{
			std::vector<BYTE> pixels = GetBitmapPixels(context.thumbnail.get());
			if (pixels.empty())
				return;

			settings.autoBalance = FindAutoBalance((int)context.thumbnail->GetWidth(), (int)context.thumbnail->GetHeight(), pixels);
			settings.isAutoColored = true;
			ChangeSelectedSettings(L"", settings);
			return;
		}

		case ClipCommand::MatchColors:
		{
			int index = scene.FindClip(value);
			if (index < 0 || scene.clips[(size_t)index].asset == nullptr)
				return;

			const EditorTimelineClip& other = scene.clips[(size_t)index];
			settings.matchBalance = FindMatchBalance(GetBitmapPixels(context.thumbnail.get()), GetBitmapPixels(other.asset->thumbnail.get()));
			settings.matchName = std::to_wstring(index + 1) + L". " + other.name;
			settings.isMatched = true;
			ChangeSelectedSettings(L"", settings);
			return;
		}

		case ClipCommand::Stabilize:
		case ClipCommand::Track:
			StartClipTask(command == ClipCommand::Track);
			return;

		case ClipCommand::RemoveBackground:
			RemoveClipBackground(value == 1 ? SubjectKind::People : SubjectKind::Anything);
			return;

		case ClipCommand::DownloadUpscaler:
			DownloadUpscaler((UpscaleLibrary)value);
			return;

		case ClipCommand::ShowUpscalerLicense:
			ShellExecuteW(nullptr, L"open", UpscaleLibraries::GetLicenseAddress((UpscaleLibrary)value).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
			return;

		case ClipCommand::RetryUpscaler:
			UpscaleStatus::Forget();
			return;

		case ClipCommand::UpscaleAll:
			SaveUndoState(L"");
			timeline->ChangeScene([&settings](Scene& changed)
			{
				auto take = [&settings](ClipSettings& other)
				{
					other.upscaler = settings.upscaler;
					other.upscaleInput = settings.upscaleInput;
					other.upscaleModel = settings.upscaleModel;
					other.sharpener = settings.sharpener;
					other.upscaleSharpness = settings.upscaleSharpness;
					other.areFramesGenerated = settings.areFramesGenerated;
				};
				for (EditorTimelineClip& clip : changed.clips)
					take(clip.settings);
				for (TimelineItem& item : changed.items)
				{
					if (item.kind == TimelineItemKind::Clip)
						take(item.settings);
				}
			});
			OnSceneEdited(false);
			return;

		case ClipCommand::Reframe:
			ReframeClips(false);
			return;

		case ClipCommand::CancelTask:
			StopClipTask();
			UpdateClipPanel();
			return;

		case ClipCommand::ApplyToAll:
			SaveUndoState(L"");
			timeline->ChangeScene([&settings](Scene& changed)
			{
				for (EditorTimelineClip& clip : changed.clips)
					clip.settings.CopyColors(settings);
				for (TimelineItem& item : changed.items)
				{
					if (item.kind == TimelineItemKind::Clip)
						item.settings.CopyColors(settings);
				}
			});
			OnSceneEdited(false);
			return;

		case ClipCommand::SavePreset:
		{
			std::wstring name = SaveColorPreset(settings);
			std::wstring text = name.empty() ? Tr(L"Couldn't save the file.") : Tr(L"Saved as: ") + name;
			ShowMessage(window, text, Tr(L"Presets"), MB_OK | (name.empty() ? MB_ICONWARNING : MB_ICONINFORMATION));
			return;
		}

		case ClipCommand::LoadPreset:
		{
			std::vector<std::wstring> presets = GetColorPresets();
			if (value >= 0 && value < (int)presets.size() && LoadColorPreset(presets[(size_t)value], settings))
				ChangeSelectedSettings(L"", settings);
			return;
		}

		case ClipCommand::LevelVolume:
			ShowLevelVolumePopup(clipPanel != nullptr ? clipPanel->LocalToWindow(Point(24.0f, 96.0f)) : Point(24.0f, 96.0f));
			return;
	}
}

/* Takes the color from the picture as it was filmed, so it can also be picked where it's transparent already. */
void QuickCut::EditorPage::OnColorPicked(Point point)
{
	ClipCommand command = (ClipCommand)pickedCommand;
	pickedCommand = -1;
	ClipSettings settings;
	ClipContext context;
	SceneVisual visual;
	std::shared_ptr<const MediaDecodedFrame> decoded;
	int width = 0;
	int height = 0;
	GetPlayerSize(width, height);
	if (GetSelectedSettings(settings, context) && timeline->GetScene().GetVisual(context.id, visual))
		decoded = frameLoader.LoadNow(CreateFrameRequest(visual, visual.startSeconds + context.localSeconds, width, height));
	if (decoded == nullptr || decoded->width <= 0)
	{
		UpdateClipPanel();
		return;
	}

	const MediaDecodedFrame& frame = *decoded;
	ClipPlacement placement = GetClipPlacement(settings, context.localSeconds, context.sourceStart + ClipTimeMap(settings, context.sourceSeconds).ToSource(context.localSeconds), context.durationSeconds, context.pictureAspect, context.canvasAspect);
	Point place = ToPicture(placement, context.canvasAspect, point.x - placement.centerX, point.y - placement.centerY);
	int centerX = (int)((place.x + 0.5f) * frame.width);
	int centerY = (int)((place.y + 0.5f) * frame.height);
	int sums[3] = {};
	int count = 0;
	for (int y = centerY - 2; y <= centerY + 2; y++)
	{
		for (int x = centerX - 2; x <= centerX + 2; x++)
		{
			if (x < 0 || y < 0 || x >= frame.width || y >= frame.height)
				continue;

			for (int i = 0; i < 3; i++)
				sums[i] += frame.pixels[((size_t)y * frame.width + x) * 4 + i];
			count++;
		}
	}
	if (count == 0)
	{
		UpdateClipPanel();
		return;
	}

	Color color = Color::FromArgb(255, (uint8_t)(sums[2] / count), (uint8_t)(sums[1] / count), (uint8_t)(sums[0] / count));
	if (command == ClipCommand::PickKeyColor)
	{
		settings.keyColor = color;
		settings.isKeyed = true;
		ChangeSelectedSettings(L"", settings);
		return;
	}

	/* The closest of the eight colors. */
	float high = (float)std::max(color.R(), std::max(color.G(), color.B()));
	float low = (float)std::min(color.R(), std::min(color.G(), color.B()));
	float range = std::max(1.0f, high - low);
	float hue = high == color.R() ? 60.0f * ((float)color.G() - color.B()) / range : high == color.G() ? 120.0f + 60.0f * ((float)color.B() - color.R()) / range : 240.0f + 60.0f * ((float)color.R() - color.G()) / range;
	static const float hues[8] = { 0.0f, 30.0f, 60.0f, 120.0f, 180.0f, 225.0f, 270.0f, 315.0f };
	int best = 0;
	float distance = 1000.0f;
	for (int i = 0; i < 8; i++)
	{
		float difference = std::fabs(std::remainder(hue - hues[i], 360.0f));
		if (difference < distance)
		{
			distance = difference;
			best = i;
		}
	}
	UpdateClipPanel();
	clipPanel->SetHueIndex(best);
}




void QuickCut::EditorPage::BuildTransitionPanel()
{
	transitionPanel->onChanged = [this](const std::wstring& change, LookTransition transition, float seconds) { ChangeTransition(change, transition, seconds, false); };
	transitionPanel->onApplyToAll = [this]()
	{
		const EditorTimelineClip* clip = timeline->GetSelectedTransition();
		const TimelineItem* item = timeline->GetSelectedTransitionItem();
		if (clip != nullptr)
			ChangeTransition(L"", clip->look.transition, clip->look.transitionSeconds, true);
		else if (item != nullptr)
			ChangeTransition(L"", item->look.transition, item->look.transitionSeconds, true);
	};
}

void QuickCut::EditorPage::UpdateTransitionPanel()
{
	const EditorTimelineClip* clip = timeline->GetSelectedTransition();
	const TimelineItem* item = timeline->GetSelectedTransitionItem();
	if (clip != nullptr)
		transitionPanel->SetTransition(clip->id, clip->look.transition, clip->look.transitionSeconds, (float)EditorTimeline::GetLongestTransition(*clip));
	else if (item != nullptr)
		transitionPanel->SetTransition(item->id, item->look.transition, item->look.transitionSeconds, (float)std::max(0.1, std::min(5.0, item->durationSeconds * 0.95)));
}

/* Of the selected transition, or of every cut on the main track. */
void QuickCut::EditorPage::ChangeTransition(const std::wstring& change, LookTransition transition, float seconds, bool isForAllClips)
{
	const EditorTimelineClip* selected = timeline->GetSelectedTransition();
	const TimelineItem* selectedItem = timeline->GetSelectedTransitionItem();
	if (selected == nullptr && selectedItem == nullptr)
		return;

	SaveUndoState(change);
	int id = selected != nullptr ? selected->id : selectedItem->id;
	int selectedLane = selectedItem != nullptr ? Scene::GetLaneOf(*selectedItem) : 0;
	timeline->ChangeScene([&](Scene& scene)
	{
		for (size_t i = 0; i < scene.clips.size(); i++)
		{
			EditorTimelineClip& clip = scene.clips[i];
			if (clip.id != id && (isForAllClips == false || i == 0 || clip.HasPicture() == false))
				continue;

			clip.look.transition = transition;
			clip.look.transitionSeconds = std::max(0.1f, std::min((float)EditorTimeline::GetLongestTransition(clip), seconds));
		}
		if (selectedItem != nullptr)
		{
			for (TimelineItem& item : scene.items)
			{
				if (item.kind != TimelineItemKind::Clip)
					continue;
				if (item.id != id && (isForAllClips == false || Scene::GetLaneOf(item) != selectedLane || scene.GetTransitionPrevious(item) == nullptr))
					continue;

				item.look.transition = transition;
				item.look.transitionSeconds = std::max(0.1f, std::min((float)std::max(0.1, std::min(5.0, item.durationSeconds * 0.95)), seconds));
			}
		}
	});
	if (transition == LookTransition::None)
		timeline->Select(0);
	OnSceneEdited(false);
}

void QuickCut::EditorPage::StartClipTask(bool isTracking)
{
	StopClipTask();
	SceneVisual visual;
	if (timeline->GetScene().GetVisual(timeline->GetSelectedId(), visual) == false || visual.asset->info.mediaType != MediaType::Video)
		return;

	clipTask = std::make_shared<ClipTask>();
	clipTask->asset = visual.asset;
	clipTask->clip = visual.id;
	clipTask->isTracking = isTracking;
	MediaInfo info = visual.asset->info;
	ClipSettings settings = *visual.settings;
	double seconds = visual.ToFile(GetLocalSeconds(visual.startSeconds, visual.durationSeconds));
	std::shared_ptr<ClipTask> task = clipTask;
	clipTask->worker = std::thread([task, info, settings, seconds, isTracking]()
	{
		auto report = [&task](float progress) { task->progress = progress; };
		if (isTracking)
			task->isDone = FollowObject(info, seconds, settings.trackX, settings.trackY, settings.trackSize, task->motion, task->isCanceled, report);
		else
			task->isDone = FindCameraMotion(info, task->motion, task->isCanceled, report);
		task->isFinished = true;
	});
	UpdateClipPanel();
}

void QuickCut::EditorPage::StopClipTask()
{
	if (clipTask == nullptr)
		return;

	clipTask->isCanceled = true;
	if (clipTask->worker.joinable())
		clipTask->worker.join();
	clipTask.reset();
	shownTaskProgress = -1.0f;
}

void QuickCut::EditorPage::PollClipTask()
{
	if (clipTask == nullptr)
		return;

	if (clipTask->isFinished == false)
	{
		float progress = clipTask->progress;
		if (std::fabs(progress - shownTaskProgress) >= 0.01f)
		{
			shownTaskProgress = progress;
			UpdateTextPanel();
			UpdateClipPanel();
		}
		return;
	}

	clipTask->worker.join();
	std::shared_ptr<ClipTask> task = clipTask;
	clipTask.reset();
	shownTaskProgress = -1.0f;
	if (task->item != 0)
	{
		FinishTextTracking(*task);
		return;
	}

	SceneVisual visual;
	if (timeline->GetScene().GetVisual(task->clip, visual) == false || visual.asset != task->asset)
		return;

	static const double windows[3] = { 0.4, 0.9, 1.8 };
	ClipSettings settings = *visual.settings;
	if (task->isTracking && task->isDone)
		settings.track = std::make_shared<MotionTrack>(task->motion);
	else if (task->isDone)
	{
		settings.motion = std::make_shared<MotionTrack>(task->motion);
		settings.smoothMotion = settings.motion->Smooth(windows[std::max(0, std::min(2, settings.stabilization))]);
	}
	else if (task->isTracking == false)
		settings.isStabilized = false;
	SetClipSettings(task->clip, settings, visual.durationSeconds);
	OnSceneEdited(true);
	if (task->isDone == false)
		ShowMessage(window, Tr(L"The video couldn't be read."), task->isTracking ? Tr(L"Tracking") : Tr(L"Stabilization"), MB_OK | MB_ICONWARNING);
}
