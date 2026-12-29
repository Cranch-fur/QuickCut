#include "Editor.h"
#include "MessageBox.h"

#include <shlobj.h>






/*
	The menu of the timeline and what it starts: longer work on files such as playing a clip backwards, other files for a clip and the export of a part.
*/
void QuickCut::EditorPage::FileTask::SetTitle(const std::wstring& text)
{
	std::lock_guard<std::mutex> guard(lock);
	title = text;
}

std::wstring QuickCut::EditorPage::FileTask::GetTitle()
{
	std::lock_guard<std::mutex> guard(lock);
	return title;
}

void QuickCut::EditorPage::StartFileTask(const std::wstring& title, const std::function<bool(FileTask&)>& run, const std::function<void(bool)>& finish)
{
	if (fileTask != nullptr)
	{
		ShowError(Tr(L"Something else is still being worked on. Its progress is above the timeline."), title);
		return;
	}

	fileTask = std::make_shared<FileTask>();
	fileTask->title = title;
	fileTask->finish = finish;
	std::shared_ptr<FileTask> task = fileTask;
	fileTask->worker = std::thread([task, run]()
	{
		task->isDone = run(*task);
		task->isFinished = true;
	});
	timeline->SetTask(title, 0.0f);
}

void QuickCut::EditorPage::StopFileTask()
{
	if (fileTask == nullptr)
		return;

	fileTask->isCanceled = true;
	if (fileTask->worker.joinable())
		fileTask->worker.join();
	fileTask.reset();
	if (timeline != nullptr)
		timeline->SetTask(L"", 0.0f);
	UpdateCaptionRows();
}

void QuickCut::EditorPage::PollFileTask()
{
	if (fileTask == nullptr)
		return;

	timeline->SetTask(fileTask->GetTitle(), fileTask->progress);
	UpdateCaptionRows();
	if (fileTask->isFinished == false)
		return;

	fileTask->worker.join();
	std::shared_ptr<FileTask> task = fileTask;
	fileTask.reset();
	timeline->SetTask(L"", 0.0f);
	UpdateCaptionRows();
	task->finish(task->isDone);
}

void QuickCut::EditorPage::ShowError(const std::wstring& text, const std::wstring& title) const
{
	ShowMessage(window, text, title, MB_OK | MB_ICONWARNING);
}

/* What's heard of the items, and of the clips on the main track too if they're wanted. */
std::vector<QuickCut::MediaExportSound> QuickCut::EditorPage::CollectSounds(const Scene& scene, bool isWithClips) const
{
	std::vector<MediaExportSound> sounds;
	auto add = [&sounds, &scene](int id, const MediaAsset& asset, const ClipSettings& settings, double start, double duration, double sourceStart, double sourceSeconds)
	{
		sounds.push_back({ asset.info.path, start, duration, BuildClipSoundFilter(settings, sourceSeconds, duration, 0.0, GetDuckLevels(scene, id)), sourceStart, sourceSeconds, settings.audioTrack, (int)asset.info.audioTracks.size() });
	};

	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (isWithClips && clip.HasSound() && clip.settings.isDisabled == false && scene.GetLane(Scene::mainSoundLane).isMuted == false)
			add(clip.id, *clip.asset, clip.settings, clip.startSeconds, clip.durationSeconds, clip.sourceStart, clip.sourceSeconds);
	}
	for (const TimelineItem& item : scene.items)
	{
		if (item.HasSound() && item.settings.isDisabled == false && scene.GetLane(Scene::GetLaneOf(item)).isMuted == false)
			add(item.id, *item.asset, item.settings, item.startSeconds, item.durationSeconds, item.sourceStart, item.durationSeconds * item.settings.speed);
	}
	return sounds;
}




/* A free name for a file the program makes itself, next to the others of its kind. */
std::wstring QuickCut::EditorPage::CreateMadeFile(const std::wstring& source, const std::wstring& addition, const std::wstring& extension)
{
	wchar_t folder[MAX_PATH] = {};
	if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, folder)))
		return L"";

	std::wstring path = std::wstring(folder) + L"\\QuickCut\\Made";
	SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
	std::wstring name = source.substr(source.find_last_of(L"\\/") + 1);
	name = name.substr(0, name.find_last_of(L'.')).substr(0, 80) + addition;
	for (int i = 1; i < 10000; i++)
	{
		std::wstring file = path + L"\\" + name + (i > 1 ? L" " + std::to_wstring(i) : L"") + extension;
		if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES)
			return file;
	}
	return L"";
}

/* The libraries of the upscalers are loaded when the user has chosen one that needs them. */
void QuickCut::EditorPage::DownloadUpscaler(UpscaleLibrary library)
{
	auto error = std::make_shared<std::wstring>();
	std::wstring title = Tr(L"Downloading") + L" " + UpscaleLibraries::GetName(library);
	StartFileTask(title, [library, error](FileTask& task)
	{
		return UpscaleLibraries::Download(library, task.isCanceled, [&task](float progress) { task.progress = progress; }, *error);
	}, [this, error, title](bool isDone)
	{
		if (isDone)
		{
			if (isPlaying)
				StopPlayback(false);
			UpscaleStatus::Forget();
			OnSceneEdited(false);
		}
		else if (error->empty() == false)
			ShowError(*error, title);
	});
}

/* The used part of the file is written backwards into a new one, which takes the place of the old one. */
void QuickCut::EditorPage::ReverseClip()
{
	SceneVisual visual;
	int id = timeline->GetSelectedId();
	if (timeline->GetScene().GetVisual(id, visual) == false || visual.asset->info.mediaType != MediaType::Video)
		return;

	MediaInfo info = visual.asset->info;
	double start = visual.sourceStart;
	double seconds = visual.sourceSeconds;
	int audioTrack = visual.settings->audioTrack;
	std::wstring output = CreateMadeFile(info.path, L" (reversed)", L".mp4");
	std::shared_ptr<MediaAsset> before = visual.asset;
	std::shared_ptr<MediaAsset> made = std::make_shared<MediaAsset>();
	StartFileTask(Tr(L"Turning the clip around"), [=](FileTask& task)
	{
		return CreateReversedFile(info, start, seconds, audioTrack, output, task.isCanceled, [&task](float progress) { task.progress = progress; }) && ImportMediaAsset(output, *made);
	}, [=, this](bool isDone)
	{
		if (isDone == false)
		{
			ShowError(Tr(L"The clip couldn't be turned around."), Tr(L"Reverse"));
			return;
		}

		ReplaceAsset(id, before, made, start, seconds, false);
	});
}

/* A made file with the used part of the old one takes its place. The movements that were found stay when it shows the same. */
void QuickCut::EditorPage::ReplaceAsset(int id, const std::shared_ptr<MediaAsset>& before, const std::shared_ptr<MediaAsset>& made, double start, double seconds, bool isSamePicture)
{
	SceneVisual now;
	if (timeline->GetScene().GetVisual(id, now) == false || now.asset != before)
		return;

	PrepareAsset(made);
	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		int index = scene.FindClip(id);
		TimelineItem* item = scene.FindItem(id);
		ClipSettings& settings = index >= 0 ? scene.clips[(size_t)index].settings : item->settings;
		if (isSamePicture == false)
		{
			settings.isStabilized = false;
			settings.motion = nullptr;
			settings.smoothMotion = nullptr;
			settings.track = nullptr;
		}
		if (made->info.mediaType != MediaType::Video)
		{
			if (index >= 0)
				scene.clips[(size_t)index].asset = made;
			else
				item->asset = made;
			return;
		}

		settings.audioTrack = 0;
		for (std::shared_ptr<const MotionTrack>* track : { &settings.motion, &settings.smoothMotion, &settings.track })
		{
			if (*track == nullptr)
				continue;

			std::shared_ptr<MotionTrack> shifted = std::make_shared<MotionTrack>();
			shifted->step = (*track)->step;
			for (double second = 0.0; second <= seconds + shifted->step; second += shifted->step)
				shifted->samples.push_back((*track)->GetSample(start + second));
			*track = shifted;
		}
		if (index >= 0)
		{
			EditorTimelineClip& clip = scene.clips[(size_t)index];
			clip.asset = made;
			clip.sourceStart = 0.0;
			clip.sourceSeconds = std::min(seconds, std::max(0.1, made->info.durationSeconds));
			clip.durationSeconds = ClipTimeMap(clip.settings, clip.sourceSeconds).GetDuration();
			if (timeline->IsMagnetOn())
				scene.CloseGaps();
		}
		else
		{
			item->asset = made;
			item->sourceStart = 0.0;
			item->durationSeconds = std::min(item->durationSeconds, item->GetLongestDuration());
		}
	});
	OnSceneEdited(true);
}

/* Cuts the clip wherever the picture changes completely. */
void QuickCut::EditorPage::SplitByScenes()
{
	SceneVisual visual;
	int id = timeline->GetSelectedId();
	if (timeline->GetScene().GetVisual(id, visual) == false || visual.asset->info.mediaType != MediaType::Video)
		return;

	MediaInfo info = visual.asset->info;
	double start = visual.sourceStart;
	double seconds = visual.sourceSeconds;
	std::shared_ptr<MediaAsset> before = visual.asset;
	std::shared_ptr<std::vector<double>> times = std::make_shared<std::vector<double>>();
	StartFileTask(Tr(L"Looking for the cuts in the clip"), [=](FileTask& task)
	{
		*times = FindSceneChanges(info, start, seconds, task.isCanceled, [&task](float progress) { task.progress = progress; });
		return true;
	}, [=, this](bool)
	{
		SceneVisual now;
		if (timeline->GetScene().GetVisual(id, now) == false || now.asset != before)
			return;
		if (times->empty())
		{
			ShowMessage(window, Tr(L"The clip has only one scene."), Tr(L"Split by scenes"), MB_OK | MB_ICONINFORMATION);
			return;
		}

		SaveUndoState(L"");
		timeline->ChangeScene([&](Scene& scene)
		{
			/* From the end, so the first part stays the one the times are for. */
			for (size_t i = times->size(); i-- > 0;)
			{
				int index = scene.FindClip(id);
				TimelineItem* item = scene.FindItem(id);
				if (index >= 0)
				{
					EditorTimelineClip second;
					EditorTimelineClip& first = scene.clips[(size_t)index];
					if (SplitClip(first, second, ClipTimeMap(first.settings, first.sourceSeconds).ToLocal((*times)[i] - first.sourceStart)) == false)
						continue;
					second.id = nextId++;
					scene.clips.insert(scene.clips.begin() + index + 1, second);
				}
				else if (item != nullptr)
				{
					TimelineItem second;
					if (SplitItem(*item, second, ((*times)[i] - item->sourceStart) / std::max(0.1f, item->settings.speed)) == false)
						continue;
					second.id = nextId++;
					scene.items.push_back(second);
				}
			}
		});
		OnSceneEdited(true);
	});
}

/* Another file with the same settings, in the same place and at most as long. */
void QuickCut::EditorPage::ReplaceClip()
{
	SceneVisual visual;
	int id = timeline->GetSelectedId();
	bool isVisual = timeline->GetScene().GetVisual(id, visual);
	std::vector<std::wstring> paths = ChooseMediaFiles(window != nullptr ? window->GetHandle() : nullptr, isVisual ? -1 : 1, false);
	if (paths.empty() || ImportMediaFiles(paths) == 0)
		return;

	const EditorMediaItem* chosen = mediaList->GetItem(GetMediaCount() - 1);
	std::shared_ptr<MediaAsset> asset = chosen != nullptr ? chosen->asset : nullptr;
	if (asset == nullptr || (isVisual && asset->info.mediaType == MediaType::Audio))
		return;

	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		int index = scene.FindClip(id);
		TimelineItem* item = scene.FindItem(id);
		if (index < 0 && item == nullptr)
			return;

		if (index >= 0)
			PutAsset(scene.clips[(size_t)index], asset);
		else
			PutAsset(*item, asset);
		if (index >= 0 && timeline->IsMagnetOn())
			scene.CloseGaps();
	});
	OnSceneEdited(true);
}

/* A clip that's off keeps its place, but it's neither seen nor heard. */
void QuickCut::EditorPage::ToggleClip()
{
	int id = timeline->GetSelectedId();
	if (id == 0)
		return;

	SaveUndoState(L"");
	timeline->ChangeScene([id](Scene& scene)
	{
		int index = scene.FindClip(id);
		TimelineItem* item = scene.FindItem(id);
		bool& isDisabled = index >= 0 ? scene.clips[(size_t)index].settings.isDisabled : item->settings.isDisabled;
		isDisabled = isDisabled == false;
	});
	OnSceneEdited(true);
}

void QuickCut::EditorPage::SelectClipRange()
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	if (clip != nullptr)
		timeline->SetRange(clip->startSeconds, clip->GetEndSeconds());
	else if (item != nullptr)
		timeline->SetRange(item->startSeconds, item->GetEndSeconds());
}

void QuickCut::EditorPage::ExportSelection()
{
	SelectClipRange();
	ShowExportSettingsPopup();
}




/* The menu of the selected clip, item or transition, or of the empty timeline. */
void QuickCut::EditorPage::ShowTimelineMenu(Point point)
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	auto add = [this](std::vector<MenuItem>& menu, const std::wstring& text, std::function<void()> action, bool isEnabled = true, HotkeyAction hotkey = HotkeyAction::None)
	{
		MenuItem entry = MenuItem::Create(text, action, hotkey != HotkeyAction::None ? FormatHotkeyBinding(hotkeys.GetBinding(hotkey), true) : L"");
		entry.enabled = isEnabled;
		menu.push_back(entry);
	};
	auto addCheck = [](std::vector<MenuItem>& menu, const std::wstring& text, bool isChecked, std::function<void()> action, bool isEnabled = true)
	{
		MenuItem entry = MenuItem::Create(text, action);
		entry.checkable = true;
		entry.checked = isChecked;
		entry.enabled = isEnabled;
		menu.push_back(entry);
	};

	std::vector<MenuItem> menu;
	if (timeline->GetSelectedTransition() != nullptr || timeline->GetSelectedTransitionItem() != nullptr)
	{
		add(menu, Tr(L"Apply to all"), [this]() { transitionPanel->onApplyToAll(); });
		add(menu, Tr(L"Delete"), [this]() { DeleteSelection(); }, true, HotkeyAction::DeleteItem);
		MenuPopup::Open(timeline, menu, point);
		return;
	}


	ClipSettings settings;
	ClipContext context;
	bool hasSettings = GetSelectedSettings(settings, context);
	bool hasSelection = clip != nullptr || item != nullptr;
	bool canPaste = copiedClips.empty() == false || copiedItems.empty() == false;
	bool isVideo = hasSettings && context.kind == ClipKind::Video;
	bool isPicture = hasSettings && context.kind != ClipKind::Sound && context.kind != ClipKind::Adjustment;
	bool isFree = fileTask == nullptr;
	if (hasSelection == false)
	{
		add(menu, Tr(L"Paste"), [this]() { PasteSelection(); }, canPaste, HotkeyAction::Paste);
		add(menu, Tr(L"Split all"), [this]() { SplitEverything(); }, GetCutTarget() != 0, HotkeyAction::SplitAll);
		add(menu, Tr(L"Add an adjustment layer"), [this]() { AddAdjustment(); });
		add(menu, Tr(L"Prepare the preview"), [this]() { PreparePreview(); }, isFree && timeline->GetScene().GetEndSeconds() > 0.2, HotkeyAction::PreparePreview);
		double start = 0.0;
		double end = 0.0;
		if (timeline->GetRange(start, end))
			add(menu, Tr(L"Export everything again"), [this]() { timeline->SetRange(-1.0, -1.0); });
		MenuPopup::Open(timeline, menu, point);
		return;
	}

	add(menu, Tr(L"Copy"), [this]() { CopySelection(); }, true, HotkeyAction::Copy);
	add(menu, Tr(L"Cut"), [this]() { CutSelection(); }, true, HotkeyAction::Cut);
	add(menu, Tr(L"Paste"), [this]() { PasteSelection(); }, canPaste, HotkeyAction::Paste);
	add(menu, Tr(L"Duplicate"), [this]() { DuplicateSelection(); });
	add(menu, Tr(L"Copy the parameters"), [this]() { CopySelection(); }, true, HotkeyAction::CopyParams);
	add(menu, Tr(L"Paste the attributes"), [this]() { PasteAttributes(); }, canPaste, HotkeyAction::PasteAttributes);
	add(menu, Tr(L"Delete"), [this]() { DeleteSelection(); }, true, HotkeyAction::DeleteItem);
	menu.push_back(MenuItem::Separator());


	std::vector<MenuItem> cut;
	add(cut, Tr(L"Split"), [this]() { SplitSelection(); }, GetCutTarget() != 0, HotkeyAction::Split);
	add(cut, Tr(L"Cut off everything before the playhead"), [this]() { TrimToPlayhead(true); }, GetCutTarget() != 0, HotkeyAction::DeleteLeft);
	add(cut, Tr(L"Cut off everything behind the playhead"), [this]() { TrimToPlayhead(false); }, GetCutTarget() != 0, HotkeyAction::DeleteRight);
	menu.push_back(MenuItem::CreateSubMenu(Tr(L"Split and trim"), cut));
	bool isGrouped = false;
	for (int id : timeline->GetSelection())
		isGrouped = isGrouped || timeline->GetGroup(id) != 0;
	if (timeline->GetSelection().size() > 1)
		add(menu, Tr(L"Synchronize by sound"), [this]() { SynchronizeSelection(); }, isFree);
	if (timeline->GetSelection().size() > 1 && isVideo)
		add(menu, Tr(L"Make a clip with several cameras"), [this]() { MakeMultiCamera(); }, isFree);
	if (clip != nullptr && clip->cameras != nullptr)
		addCheck(menu, Tr(L"Show the cameras"), isCameraMode, [this]() { ShowCameras(isCameraMode == false); });
	if (timeline->GetSelection().size() > 1)
		add(menu, Tr(L"Group"), [this]() { GroupSelection(true); }, true, HotkeyAction::Group);
	std::shared_ptr<MediaAsset> shown = clip != nullptr ? clip->asset : item != nullptr ? item->asset : nullptr;
	if (shown != nullptr && shown->nestedTimeline != 0)
	{
		add(menu, Tr(L"Open the compound clip"), [this]() { OpenCompound(); });
		if (clip != nullptr)
			add(menu, Tr(L"Take the compound clip apart"), [this]() { BreakCompound(); }, FindNestedScene(shown->nestedTimeline) != nullptr);
	}
	else if (clip != nullptr || timeline->GetSelection().size() > 1)
		add(menu, Tr(L"Make a compound clip"), [this]() { MakeCompound(); }, isFree, HotkeyAction::Compound);
	if (isGrouped)
		add(menu, Tr(L"Take the group apart"), [this]() { GroupSelection(false); }, true, HotkeyAction::Ungroup);
	if (isPicture)
	{
		std::vector<MenuItem> edit;
		if (isVideo)
		{
			add(edit, Tr(L"Freeze this picture"), [this]() { FreezeFrame(); }, clip != nullptr, HotkeyAction::Freeze);
			add(edit, Tr(L"Reverse"), [this]() { ReverseClip(); }, isFree);
		}
		addCheck(edit, Tr(L"Mirror"), settings.isMirrored, [this, settings]()
		{
			ClipSettings changed = settings;
			changed.isMirrored = changed.isMirrored == false;
			ChangeSelectedSettings(L"", changed);
		});
		double local = context.localSeconds;
		add(edit, Tr(L"Rotate by 90°"), [this, settings, local]()
		{
			ClipSettings changed = settings;
			float angle = changed.Get(ClipProperty::Rotation, local) + 90.0f;
			changed.Set(ClipProperty::Rotation, local, angle >= 360.0f ? angle - 360.0f : angle);
			ChangeSelectedSettings(L"", changed);
		});
		add(edit, Tr(L"Crop"), [this]() { clipPanel->ShowSection(ClipPage::Basic, Tr(L"Crop")); });
		menu.push_back(MenuItem::CreateSubMenu(Tr(L"Edit"), edit));
	}
	if (isPicture && hasSettings)
	{
		std::vector<MenuItem> subject;
		add(subject, Tr(L"Remove the background"), [this]() { RemoveClipBackground(SubjectKind::Anything); }, isFree);
		add(subject, Tr(L"Remove everything but people"), [this]() { RemoveClipBackground(SubjectKind::People); }, isFree);
		add(subject, Tr(L"Keep it visible in this aspect ratio"), [this]() { ReframeClips(false); }, isFree);
		menu.push_back(MenuItem::CreateSubMenu(Tr(L"Subject"), subject));
	}
	if (isVideo)
		add(menu, Tr(L"Split by scenes"), [this]() { SplitByScenes(); }, isFree);
	if (isVideo && clip != nullptr)
		add(menu, Tr(L"Remove stutters..."), [this, point]() { FindClipStutters(point); }, isFree);


	if (context.hasSound && hasSettings)
	{
		if (clip != nullptr)
			add(menu, Tr(L"Cut out the pauses..."), [this, point]() { ShowPausePopup(point); }, isFree);
		add(menu, settings.beats == nullptr ? Tr(L"Find the beats") : Tr(L"Forget the beats"), [this]() { ToggleBeats(); }, isFree);
		std::vector<MenuItem> voice;
		for (int i = (int)VoiceSeparation::Count - 1; i >= 0; i--)
		{
			addCheck(voice, Tr(GetVoiceSeparationName((VoiceSeparation)i)), (int)settings.separation == i, [this, settings, i]()
			{
				ClipSettings changed = settings;
				changed.separation = (VoiceSeparation)i;
				ChangeSelectedSettings(L"", changed);
			}, context.channelCount >= 2);
		}
		menu.push_back(MenuItem::CreateSubMenu(Tr(L"Separate the voice"), voice));
		if (isVideo)
			add(menu, Tr(L"Separate the sound"), [this]() { DetachSound(); }, CanDetachSound(false), HotkeyAction::ExtractAudio);
		if (isVideo || context.audioTracks.empty() == false)
			add(menu, Tr(L"Separate every sound track"), [this]() { DetachSound(true); }, CanDetachSound(true));
		if (context.audioTracks.empty() == false)
		{
			std::vector<MenuItem> tracks;
			int count = (int)context.audioTracks.size() - 1;
			for (int i = 0; i <= count; i++)
			{
				int track = i == count ? -1 : i;
				if (track < 0)
					tracks.push_back(MenuItem::Separator());
				addCheck(tracks, context.audioTracks[(size_t)i], settings.audioTrack == track, [this, settings, track]()
				{
					ClipSettings changed = settings;
					changed.audioTrack = track;
					ChangeSelectedSettings(L"", changed);
				});
			}
			menu.push_back(MenuItem::CreateSubMenu(Tr(L"Sound track of the file"), tracks));
		}
	}

	std::vector<MenuItem> place;
	if (clip != nullptr)
		add(place, Tr(L"Move to a track of its own"), [this]() { MoveToOtherTrack(); });
	else if (item->kind == TimelineItemKind::Clip)
		add(place, Tr(L"Move to the main track"), [this]() { MoveToOtherTrack(); });
	if (item != nullptr && item->IsVisual())
	{
		add(place, Tr(L"Further to the front"), [this]() { MoveLayer(1); });
		add(place, Tr(L"Further to the back"), [this]() { MoveLayer(-1); });
	}
	if (place.empty() == false)
		menu.push_back(MenuItem::CreateSubMenu(Tr(L"Order"), place));
	add(menu, Tr(L"Add keyframes here"), [this]() { AddKeyframes(); }, item == nullptr || item->kind != TimelineItemKind::Subtitle, HotkeyAction::AddKeyframe);
	menu.push_back(MenuItem::Separator());


	if (isPicture)
		add(menu, Tr(L"Save the colors as a preset"), [this]() { OnClipCommand(ClipCommand::SavePreset, 0); });
	else if (item != nullptr && (item->kind == TimelineItemKind::Text || item->kind == TimelineItemKind::Subtitle))
		add(menu, Tr(L"Save as a preset"), [this]() { OnTextCommand(TextCommand::SavePreset); });
	add(menu, Tr(L"Export only this clip..."), [this]() { ExportSelection(); });
	bool isDisabled = clip != nullptr ? clip->settings.isDisabled : item->settings.isDisabled;
	add(menu, isDisabled ? Tr(L"Turn the clip on") : Tr(L"Turn the clip off"), [this]() { ToggleClip(); }, true, HotkeyAction::ToggleClip);
	if (hasSettings && context.kind != ClipKind::Adjustment)
	{
		add(menu, Tr(L"Replace the file..."), [this]() { ReplaceClip(); });
		add(menu, Tr(L"Open the folder of the file"), [this]() { ShowSelectedFile(); }, true, HotkeyAction::OpenFileFolder);
	}

	std::vector<MenuItem> range;
	double start = 0.0;
	double end = 0.0;
	add(range, Tr(L"From the start to the end of the clip"), [this]() { SelectClipRange(); }, true, HotkeyAction::SelectRange);
	range.push_back(MenuItem::Separator());
	add(range, Tr(L"Export everything again"), [this]() { timeline->SetRange(-1.0, -1.0); }, timeline->GetRange(start, end));
	menu.push_back(MenuItem::Separator());
	menu.push_back(MenuItem::CreateSubMenu(Tr(L"Range for the export"), range));
	MenuPopup::Open(timeline, menu, point);
}
