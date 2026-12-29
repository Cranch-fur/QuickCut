#include "Editor.h"

#include <algorithm>

#include "SoundAnalysis.h"






/*
	The cameras of a video: several clips become one, and the panel in place of the media switches between them.
	While the video plays, a cut doesn't stop it. The picture of the panel is shown until the stream of the other camera has begun.
*/
void QuickCut::EditorPage::BuildCameras()
{
	cameraPanel = Add(std::make_unique<EditorCameraPanel>());
	cameraPanel->onChosen = [this](int camera) { ChooseCamera(camera); };
	cameraPanel->onClosed = [this]() { ShowCameras(false); };
	cameraPanel->onSoundMenu = [this](Point point) { ShowCameraSounds(point); };
}

/* The first one is the clip of the main track, or the one that starts first. Its length is the length of all of them. */
void QuickCut::EditorPage::MakeMultiCamera()
{
	struct Recording : SoundRecording
	{
		int id = 0;
		double start = 0.0;
		double sourceStart = 0.0;
	};
	const std::wstring title = Tr(L"Make a clip with several cameras");
	const Scene& scene = timeline->GetScene();
	std::shared_ptr<std::vector<Recording>> recordings = std::make_shared<std::vector<Recording>>();
	bool isSpeedChanged = false;
	for (int id : timeline->GetSelection())
	{
		SceneVisual visual;
		if (scene.GetVisual(id, visual) == false || visual.asset == nullptr || visual.asset->info.mediaType != MediaType::Video)
			continue;

		Recording recording;
		recording.id = id;
		recording.asset = visual.asset;
		recording.audioTrack = visual.settings->audioTrack;
		recording.start = visual.startSeconds;
		recording.sourceStart = visual.sourceStart;
		recordings->push_back(recording);
		isSpeedChanged = isSpeedChanged || visual.settings->ChangesTime();
	}
	if (recordings->size() < 2 || recordings->size() > (size_t)EditorCameraPanel::maximumCount || isSpeedChanged)
	{
		ShowError(isSpeedChanged ? Tr(L"Clips with another speed can't be synchronized.") : Tr(L"Select two to nine videos of the same scene, with Ctrl."), title);
		return;
	}
	std::stable_sort(recordings->begin(), recordings->end(), [&scene](const Recording& a, const Recording& b)
	{
		bool isMainA = scene.FindClip(a.id) >= 0;
		bool isMainB = scene.FindClip(b.id) >= 0;
		return isMainA != isMainB ? isMainA : a.start < b.start;
	});

	StartFileTask(Tr(L"Comparing the sounds"), [recordings](FileTask& task)
	{
		for (size_t i = 1; i < recordings->size() && task.isCanceled == false; i++)
		{
			if (recordings->front().asset->info.hasAudio && (*recordings)[i].asset->info.hasAudio)
				CompareRecording(recordings->front(), (*recordings)[i]);
			task.progress = (float)(i + 1) / recordings->size();
		}
		return true;
	}, [this, recordings, title](bool isDone)
	{
		if (isDone == false)
			return;

		/* Somebody may have changed the timeline meanwhile. */
		const Recording& first = recordings->front();
		for (const Recording& recording : *recordings)
		{
			SceneVisual visual;
			if (timeline->GetScene().GetVisual(recording.id, visual) == false || visual.asset != recording.asset)
				return;
		}

		/* Without a sound in common the places on the timeline count. */
		std::shared_ptr<std::vector<CameraAngle>> cameras = std::make_shared<std::vector<CameraAngle>>();
		int silent = 0;
		for (const Recording& recording : *recordings)
		{
			double start = recording.offset;
			if (&recording != &first && recording.confidence < soundConfidence)
			{
				start = (first.start - recording.start + recording.sourceStart) - first.sourceStart;
				silent++;
			}
			cameras->push_back({ recording.asset, &recording == &first ? 0.0 : start });
		}

		SaveUndoState(L"");
		int sound = 0;
		timeline->ChangeScene([&](Scene& scene)
		{
			for (size_t i = 1; i < recordings->size(); i++)
			{
				int id = (*recordings)[i].id;
				scene.clips.erase(std::remove_if(scene.clips.begin(), scene.clips.end(), [id](const EditorTimelineClip& clip) { return clip.id == id; }), scene.clips.end());
				scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [id](const TimelineItem& item) { return item.id == id; }), scene.items.end());
			}

			/* Only clips of the main track have cameras. */
			const TimelineItem* item = scene.FindItem(first.id);
			if (item != nullptr)
			{
				EditorTimelineClip clip = ToClip(*item);
				scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [&first](const TimelineItem& other) { return other.id == first.id; }), scene.items.end());
				auto next = std::find_if(scene.clips.begin(), scene.clips.end(), [&clip](const EditorTimelineClip& other) { return other.startSeconds > clip.startSeconds; });
				scene.clips.insert(next, clip);
			}
			if (timeline->IsMagnetOn())
				scene.CloseGaps();
			else
				scene.PushClips();
			EditorTimelineClip& clip = scene.clips[(size_t)scene.FindClip(first.id)];
			clip.cameras = cameras;
			clip.camera = 0;

			/* The sound runs through below the cuts, so it never changes in the middle of a sentence. */
			float silence = GetClipPropertyInfo(ClipProperty::Volume).minimum;
			if (clip.HasSound() && clip.settings.Get(ClipProperty::Volume, 0.0) > silence)
			{
				TimelineItem heard = ToItem(clip);
				heard.id = sound = nextId++;
				heard.kind = TimelineItemKind::Sound;
				heard.look = ClipLook();
				heard.layer = scene.FindFreeLayer(heard, 0);
				clip.settings.isSoundChanged = true;
				clip.settings.keyframes.RemoveTrack((int)ClipProperty::Volume);
				clip.settings.values[(size_t)ClipProperty::Volume] = silence;
				scene.items.push_back(heard);
			}
			scene.TidyLayers();
		});
		timeline->Select(first.id);
		OnSceneEdited(true);
		const EditorTimelineClip& made = timeline->GetScene().clips[(size_t)timeline->GetScene().FindClip(first.id)];
		if (timeline->GetPlayheadSeconds() < made.startSeconds || timeline->GetPlayheadSeconds() >= made.GetEndSeconds())
			timeline->SetPlayheadSeconds(made.startSeconds);
		ShowCameras(true);
		if (silent > 0)
			ShowError(Tr(L"Not all of the cameras have a sound in common. Those that don't were put together the way they lay on the timeline."), title);
	});
}

void QuickCut::EditorPage::ShowCameras(bool isShown)
{
	if (isShown)
		mediaPanelVisible = true;
	else
		cameraPanel->Stop();
	isCameraMode = isShown;
	LayoutChildren();
	UpdateCameras();
	Invalidate();
}

const QuickCut::EditorTimelineClip* QuickCut::EditorPage::GetCameraClip() const
{
	const Scene& scene = timeline->GetScene();
	int index = scene.FindClipAt(timeline->GetPlayheadSeconds());
	return index >= 0 && scene.clips[(size_t)index].cameras != nullptr ? &scene.clips[(size_t)index] : nullptr;
}

/* The sound that belongs to the cameras at the playhead, and the camera it's from. */
const QuickCut::TimelineItem* QuickCut::EditorPage::GetCameraSound(int& camera) const
{
	const EditorTimelineClip* clip = GetCameraClip();
	double now = timeline->GetPlayheadSeconds();
	for (const TimelineItem& item : timeline->GetScene().items)
	{
		if (clip == nullptr || item.kind != TimelineItemKind::Sound || item.asset == nullptr || now < item.startSeconds - 0.001 || now > item.GetEndSeconds() + 0.001)
			continue;
		for (int i = 0; i < (int)clip->cameras->size(); i++)
		{
			if ((*clip->cameras)[(size_t)i].asset->info.path != item.asset->info.path)
				continue;
			camera = i;
			return &item;
		}
	}
	camera = -1;
	return nullptr;
}

/* Every frame of the window while the panel is open. */
void QuickCut::EditorPage::UpdateCameras()
{
	if (isCameraMode == false || cameraPanel->visible == false)
		return;

	const EditorTimelineClip* clip = GetCameraClip();
	int soundCamera = -1;
	GetCameraSound(soundCamera);
	cameraPanel->SetCameras(clip != nullptr ? clip->cameras : nullptr, clip != nullptr ? clip->camera : -1, soundCamera);
	if (clip == nullptr)
		return;

	double seconds = clip->ToFile(timeline->GetPlayheadSeconds() - clip->startSeconds) - (*clip->cameras)[(size_t)clip->camera].fileStart;
	cameraPanel->Update(seconds, isPlaying && isPrerolling == false);
}

/* While the video plays this is a cut, otherwise the clip below the playhead changes. */
void QuickCut::EditorPage::ChooseCamera(int camera)
{
	const EditorTimelineClip* clip = GetCameraClip();
	if (clip == nullptr || camera < 0 || camera >= (int)clip->cameras->size() || clip->camera == camera || timeline->GetScene().GetLane(0).isLocked)
		return;

	int id = clip->id;
	double local = std::max(0.0, std::min(clip->durationSeconds, timeline->GetPlayheadSeconds() - clip->startSeconds));
	double from = 0.0;
	double to = 0.0;
	if (GetCameraPart(*clip, camera, from, to) == false || local < from || local > to)
		return;

	SaveUndoState(L"");
	int changed = 0;
	timeline->ChangeScene([&](Scene& scene) { changed = SwitchCamera(scene, id, camera, isPlaying ? local : 0.0, local, nextId); });
	if (changed == 0)
		return;

	OnSceneEdited(false);
	if (isPlaying)
	{
		/* Everything else goes on. The small picture of the panel stands in for the first moments. */
		playedClips.erase(changed);
		const MediaDecodedFrame* frame = cameraPanel->GetFrame(camera);
		if (frame != nullptr)
			playedClips[changed].frame = *frame;
		streamedScene = GetStreamKey();
	}
	UpdateCameras();
}

void QuickCut::EditorPage::ShowCameraSounds(Point point)
{
	int current = -1;
	const TimelineItem* sound = GetCameraSound(current);
	const EditorTimelineClip* clip = GetCameraClip();
	if (sound == nullptr || clip == nullptr)
		return;

	int id = sound->id;
	CameraGroup cameras = clip->cameras;
	std::vector<MenuItem> menu;
	for (int i = 0; i < (int)cameras->size(); i++)
	{
		MenuItem entry = MenuItem::Create(EditorCameraPanel::GetName(*cameras, i), [this, id, cameras, i]()
		{
			if (timeline->GetScene().FindItem(id) == nullptr)
				return;

			SaveUndoState(L"");
			timeline->ChangeScene([&](Scene& scene) { SwitchCameraSound(*scene.FindItem(id), *cameras, i); });
			OnSceneEdited(true);
			if (isPlaying)
				RestartPlayback();
		});
		entry.checkable = true;
		entry.checked = i == current;
		entry.enabled = (*cameras)[(size_t)i].asset->info.hasAudio;
		menu.push_back(entry);
	}
	MenuPopup::Open(cameraPanel, menu, point);
}
