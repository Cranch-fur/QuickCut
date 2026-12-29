#include "Editor.h"
#include "MessageBox.h"

#include "MusicBeats.h"
#include "TrendTexts.h"






/*
	What can be done with the clips and items on the timeline: adding, cutting, copying, undoing, saving.
	Every change goes through SaveUndoState first and ends with OnSceneEdited.
*/
namespace QuickCut
{
	/* A small UTF-8 file. Old subtitle files are often written in the code page of their country. */
	static bool ReadSmallFile(const std::wstring& path, std::wstring& text)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		std::string bytes;
		char buffer[8192] = {};
		DWORD count = 0;
		while (ReadFile(file, buffer, sizeof(buffer), &count, nullptr) && count > 0)
			bytes.append(buffer, count);
		CloseHandle(file);
		if (bytes.compare(0, 3, "\xEF\xBB\xBF") == 0)
			bytes.erase(0, 3);

		UINT codePage = CP_UTF8;
		int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), (int)bytes.size(), nullptr, 0);
		if (length == 0 && bytes.empty() == false)
		{
			codePage = CP_ACP;
			length = MultiByteToWideChar(codePage, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
		}
		text.assign((size_t)length, L'\0');
		MultiByteToWideChar(codePage, 0, bytes.data(), (int)bytes.size(), text.data(), length);
		return true;
	}

	static bool WriteSmallFile(const std::wstring& path, const std::wstring& text)
	{
		int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
		std::string bytes = "\xEF\xBB\xBF" + std::string((size_t)length, '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), &bytes[3], length, nullptr, nullptr);
		HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		DWORD written = 0;
		bool isWritten = WriteFile(file, bytes.data(), (DWORD)bytes.size(), &written, nullptr) && written == bytes.size();
		CloseHandle(file);
		return isWritten;
	}
}




/* Has to be called before anything on the timeline changes. Changes with the same name right after each other share one step. */
void QuickCut::EditorPage::SaveUndoState(const std::wstring& change)
{
	ULONGLONG now = GetTickCount64();
	bool isContinued = change.empty() == false && change == lastChange && now - lastChangeTime < 1500;
	lastChange = change;
	lastChangeTime = now;
	CrashReport::NoteAction(L"change " + change.substr(0, change.find_first_of(L"0123456789")));
	if (isContinued)
		return;

	const size_t maximumCount = 200;
	undoStates.push_back(timeline->GetScene());
	if (undoStates.size() > maximumCount)
		undoStates.erase(undoStates.begin());
	redoStates.clear();
	timeline->Invalidate();
}

void QuickCut::EditorPage::RestoreState(std::vector<Scene>& from, std::vector<Scene>& to)
{
	if (from.empty())
		return;

	CrashReport::NoteAction(L"undo or redo");
	if (isPlaying)
		StopPlayback(false);
	to.push_back(timeline->GetScene());
	Scene state = std::move(from.back());
	from.pop_back();
	lastChange.clear();
	timeline->SetScene(state, true);
	OnSelectionChanged();
	OnSceneEdited(true);
}

void QuickCut::EditorPage::Undo()
{
	RestoreState(undoStates, redoStates);
}

void QuickCut::EditorPage::Redo()
{
	RestoreState(redoStates, undoStates);
}

/* Everything that shows the timeline is brought up to date. The streams only have to start again when more than the look has changed. */
void QuickCut::EditorPage::OnSceneEdited(bool isStreamChanged)
{
	timeline->ChangeScene([](Scene& scene) { FollowMusic(scene, true); });
	MarkChanged();
	if (preparedParts.empty() == false)
		UpdatePreparedParts();
	LeaveSourcePreview();
	UpdateItemViews();
	UpdateLookTarget(true);
	UpdateDetailsFromTimeline();
	UpdateTimecode(timeline->GetPlayheadSeconds());

	/* Without a chosen format the first clip decides about the shape of the player. */
	float aspect = GetPreviewAspectRatio();
	if (std::fabs(aspect - shownAspect) > 0.001f)
	{
		shownAspect = aspect;
		UpdatePreviewScaling();
	}
	if (isPlaying)
	{
		if (timeline->GetTotalSeconds() <= 0.02f)
			StopPlayback(true);
		else if (isStreamChanged && GetStreamKey() != streamedScene)
			RestartPlayback();
		isSoundEdited = true;
		return;
	}
	SchedulePreview(timeline->GetPlayheadSeconds());
}

/* A drag on the timeline changes the scene all the way: the picture, the sound and the panels follow it before the button is released. */
void QuickCut::EditorPage::OnTimelineDragChanged()
{
	if (isBuilt == false)
		return;

	UpdateItemViews();
	UpdateLookTarget(true);
	UpdateDetailsFromTimeline();
	UpdateTimecode(timeline->GetPlayheadSeconds());
	if (isPlaying)
	{
		/* Volumes and fades are taken by the mixer right away, other changes start the streams again. */
		isSoundEdited = true;
		if (GetStreamKey() != streamedScene)
			RestartPlayback();
		return;
	}
	SchedulePreview(timeline->GetPlayheadSeconds());
}

void QuickCut::EditorPage::OnToolbarCommand(TimelineCommand command)
{
	CrashReport::NoteAction(L"tool " + std::to_wstring((int)command));
	switch (command)
	{
		case TimelineCommand::Add: AddTimeline(false); break;
		case TimelineCommand::Undo: Undo(); break;
		case TimelineCommand::Redo: Redo(); break;
		case TimelineCommand::Split: SplitSelection(); break;
		case TimelineCommand::TrimLeft: TrimToPlayhead(true); break;
		case TimelineCommand::TrimRight: TrimToPlayhead(false); break;
		case TimelineCommand::Delete: DeleteSelection(); break;
		case TimelineCommand::Crop: clipPanel->ShowSection(ClipPage::Basic, Tr(L"Crop")); break;
		case TimelineCommand::Scenes: SplitByScenes(); break;
		case TimelineCommand::ExtractSound: DetachSound(); break;
		case TimelineCommand::Record: ShowVoicePanel(); break;

		case TimelineCommand::Captions:
			subtitlePage = SubtitlePage::Automatic;
			isCaptionForClip = true;
			tabBar->SetSelectedIndex(subtitleTab);
			ApplyTab(subtitleTab);
			break;

		default: break;
	}
}

bool QuickCut::EditorPage::IsToolbarCommandEnabled(TimelineCommand command) const
{
	switch (command)
	{
		case TimelineCommand::Undo: return undoStates.empty() == false;
		case TimelineCommand::Redo: return redoStates.empty() == false;
		case TimelineCommand::Split:
		case TimelineCommand::TrimLeft:
		case TimelineCommand::TrimRight: return GetCutTarget() != 0;
		case TimelineCommand::Scenes: return fileTask == nullptr;
		case TimelineCommand::Delete: return timeline->GetSelectedId() != 0 || timeline->GetSelectedTransition() != nullptr || timeline->GetSelectedTransitionItem() != nullptr;
		default: return true;
	}
}

/* What a cut at the playhead is for: the selection, and without one below the playhead the clip of the main track. */
int QuickCut::EditorPage::GetCutTarget() const
{
	const Scene& scene = timeline->GetScene();
	double seconds = timeline->GetPlayheadSeconds();
	auto isInside = [seconds](double start, double duration) { return seconds > start + 0.05 && seconds < start + duration - 0.05; };
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	if (clip != nullptr && isInside(clip->startSeconds, clip->durationSeconds))
		return clip->id;
	if (item != nullptr && isInside(item->startSeconds, item->durationSeconds))
		return item->id;

	int index = scene.FindClipAt(seconds);
	return index >= 0 && isInside(scene.clips[(size_t)index].startSeconds, scene.clips[(size_t)index].durationSeconds) ? scene.clips[(size_t)index].id : 0;
}

void QuickCut::EditorPage::SplitSelection()
{
	int target = GetCutTarget();
	if (target == 0)
		return;

	SaveUndoState(L"");
	SplitAt(target, timeline->GetPlayheadSeconds());
	OnSceneEdited(true);
}

/* Everything below the playhead, on all tracks. */
void QuickCut::EditorPage::SplitEverything()
{
	double seconds = timeline->GetPlayheadSeconds();
	std::vector<int> targets;
	int index = timeline->GetScene().FindClipAt(seconds);
	if (index >= 0)
		targets.push_back(timeline->GetScene().clips[(size_t)index].id);
	for (const TimelineItem& item : timeline->GetScene().items)
	{
		if (item.IsActiveAt(seconds))
			targets.push_back(item.id);
	}
	if (targets.empty())
		return;

	SaveUndoState(L"");
	for (int target : targets)
		SplitAt(target, seconds);
	OnSceneEdited(true);
}

void QuickCut::EditorPage::SplitAt(int id, double seconds)
{
	int newId = nextId++;
	bool isSplit = false;
	timeline->ChangeScene([&](Scene& scene)
	{
		int index = scene.FindClip(id);
		if (index >= 0)
		{
			EditorTimelineClip second;
			isSplit = SplitClip(scene.clips[(size_t)index], second, seconds - scene.clips[(size_t)index].startSeconds);
			second.id = newId;
			if (isSplit)
				scene.clips.insert(scene.clips.begin() + index + 1, second);
			return;
		}

		TimelineItem* item = scene.FindItem(id);
		TimelineItem second;
		isSplit = item != nullptr && SplitItem(*item, second, seconds - item->startSeconds);
		second.id = newId;
		if (isSplit)
			scene.items.push_back(second);
	});
	if (isSplit && timeline->GetSelectedId() == id)
		timeline->Select(newId);
}

void QuickCut::EditorPage::TrimToPlayhead(bool isLeft)
{
	int target = GetCutTarget();
	if (target == 0)
		return;

	SaveUndoState(L"");
	double seconds = timeline->GetPlayheadSeconds();
	double start = seconds;
	timeline->ChangeScene([&](Scene& scene)
	{
		int index = scene.FindClip(target);
		if (index >= 0)
		{
			EditorTimelineClip& clip = scene.clips[(size_t)index];
			start = clip.startSeconds;
			if (isLeft)
				TrimClipStart(clip, seconds - clip.startSeconds);
			else
				TrimClipEnd(clip, seconds - clip.startSeconds);
			if (timeline->IsMagnetOn())
				scene.CloseGaps();
			else
				start = clip.startSeconds;
			return;
		}

		TimelineItem* item = scene.FindItem(target);
		TimelineItem second;
		if (item == nullptr || SplitItem(*item, second, seconds - item->startSeconds) == false)
			return;
		if (isLeft)
		{
			second.id = item->id;
			*item = second;
			start = seconds;
		}
	});

	/* The playhead stays at the same picture. */
	if (isLeft)
		timeline->SetPlayheadSeconds(start);
	OnSceneEdited(true);
}

/* Deletes the selected clip or item, and without one the selected file in the media list. */
void QuickCut::EditorPage::DeleteSelection()
{
	if (transcript->visible && transcript->HasSelection())
	{
		transcript->RemoveSelection();
		return;
	}

	int selected = timeline->GetSelectedId();
	if (timeline->GetSelectedTransition() != nullptr || timeline->GetSelectedTransitionItem() != nullptr)
	{
		ChangeTransition(L"", LookTransition::None, 0.6f, false);
		return;
	}
	if (selected == 0)
	{
		if (activeTab == 0)
			DeleteSelectedMedia();
		return;
	}

	if (isPlaying)
		StopPlayback(false);
	std::vector<int> selection = timeline->GetSelection();
	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		for (int id : selection)
		{
			int index = scene.FindClip(id);
			if (index >= 0)
				scene.clips.erase(scene.clips.begin() + index);
			else
				scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [id](const TimelineItem& item) { return item.id == id; }), scene.items.end());
		}
		if (timeline->IsMagnetOn())
			scene.CloseGaps();
		scene.TidyLayers();
	});
	OnSceneEdited(true);
}

/* The copy starts where the original ends. */
void QuickCut::EditorPage::DuplicateSelection()
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	if (clip == nullptr && item == nullptr)
		return;

	SaveUndoState(L"");
	int newId = nextId++;
	if (clip != nullptr)
	{
		EditorTimelineClip copy = *clip;
		copy.id = newId;
		copy.look.transition = LookTransition::None;
		copy.startSeconds = clip->GetEndSeconds();
		InsertClip(copy, timeline->GetScene().FindClip(clip->id) + 1);
	}
	else
	{
		TimelineItem copy = *item;
		copy.id = newId;
		copy.startSeconds = item->GetEndSeconds();
		timeline->ChangeScene([&](Scene& scene)
		{
			copy.layer = scene.FindFreeLayer(copy, copy.layer);
			scene.items.push_back(copy);
			scene.TidyLayers();
		});
	}
	timeline->Select(newId);
	OnSceneEdited(true);
}

/* Without the magnet the clips behind it only move as far as they have to. */
void QuickCut::EditorPage::InsertClip(const EditorTimelineClip& clip, int index)
{
	timeline->ChangeScene([&](Scene& scene)
	{
		index = std::max(0, std::min((int)scene.clips.size(), index));
		scene.clips.insert(scene.clips.begin() + index, clip);
		if (timeline->IsMagnetOn())
		{
			scene.CloseGaps();
			return;
		}

		scene.PushClips();
	});
}

void QuickCut::EditorPage::CopySelection()
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	if (clip == nullptr && item == nullptr)
		return;

	copiedClips.clear();
	copiedItems.clear();
	std::vector<int> selection = timeline->GetSelection();
	for (const EditorTimelineClip& other : timeline->GetScene().clips)
	{
		if (std::find(selection.begin(), selection.end(), other.id) != selection.end())
			copiedClips.push_back(other);
	}
	for (const TimelineItem& other : timeline->GetScene().items)
	{
		if (std::find(selection.begin(), selection.end(), other.id) != selection.end())
			copiedItems.push_back(other);
	}
}

void QuickCut::EditorPage::CutSelection()
{
	if (timeline->GetSelectedId() == 0)
		return;

	CopySelection();
	DeleteSelection();
}

/* Clips are put at the closest cut of the main track, items start at the playhead. */
void QuickCut::EditorPage::PasteSelection()
{
	if (copiedClips.empty() && copiedItems.empty())
		return;

	SaveUndoState(L"");
	double seconds = timeline->GetPlayheadSeconds();
	double first = 1.0e9;
	for (const EditorTimelineClip& clip : copiedClips)
		first = std::min(first, clip.startSeconds);
	for (const TimelineItem& item : copiedItems)
		first = std::min(first, item.startSeconds);

	std::vector<int> added;
	std::map<int, int> groups; // Copies are in groups of their own.
	auto getGroup = [&](int group)
	{
		if (group != 0 && groups.count(group) == 0)
			groups[group] = nextId++;
		return group != 0 ? groups[group] : 0;
	};
	int index = 0;
	for (const EditorTimelineClip& clip : timeline->GetScene().clips)
	{
		if (seconds > clip.startSeconds + clip.durationSeconds * 0.5)
			index++;
	}
	for (const EditorTimelineClip& copied : copiedClips)
	{
		EditorTimelineClip copy = copied;
		copy.id = nextId++;
		copy.startSeconds = seconds + copied.startSeconds - first;
		copy.group = getGroup(copied.group);
		added.push_back(copy.id);
		InsertClip(copy, index++);
	}

	/* What was copied with clips starts at the same moment of them again. */
	if (copiedClips.empty() == false)
	{
		const Scene& scene = timeline->GetScene();
		seconds = scene.clips[(size_t)scene.FindClip(added.front())].startSeconds + first - copiedClips.front().startSeconds;
	}
	timeline->ChangeScene([&](Scene& scene)
	{
		for (const TimelineItem& copied : copiedItems)
		{
			TimelineItem copy = copied;
			copy.id = nextId++;
			copy.startSeconds = std::max(0.0, seconds + copied.startSeconds - first);
			copy.group = getGroup(copied.group);
			copy.layer = scene.FindFreeLayer(copy, copy.layer);
			scene.items.push_back(copy);
			added.push_back(copy.id);
		}
		scene.TidyLayers();
	});
	timeline->SelectMany(added);
	OnSceneEdited(true);
}

/* Everything that was set about the copied clip or text, for the selected one. */
/* Everything that's selected becomes one group, or none of it is in a group any more. */
void QuickCut::EditorPage::GroupSelection(bool isGrouped)
{
	std::vector<int> selection = timeline->GetSelection();
	if (selection.empty() || (isGrouped && selection.size() < 2))
		return;

	SaveUndoState(L"");
	int group = isGrouped ? nextId++ : 0;
	timeline->ChangeScene([&](Scene& scene)
	{
		for (int id : selection)
		{
			int index = scene.FindClip(id);
			TimelineItem* item = scene.FindItem(id);
			if (index >= 0)
				scene.clips[(size_t)index].group = group;
			else if (item != nullptr)
				item->group = group;
		}
	});
	OnSceneEdited(false);
}

/* A layer that changes the colors of everything below it. */
void QuickCut::EditorPage::AddAdjustment()
{
	TimelineItem item;
	item.kind = TimelineItemKind::Adjustment;
	item.text = Tr(L"Adjustment layer");
	item.durationSeconds = 5.0;
	AddItem(item);
}

void QuickCut::EditorPage::PasteAttributes()
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	const ClipSettings* settings = copiedClips.empty() == false ? &copiedClips.front().settings : copiedItems.empty() == false && copiedItems.front().HasSettings() ? &copiedItems.front().settings : nullptr;
	const ClipLook* look = copiedClips.empty() == false ? &copiedClips.front().look : copiedItems.empty() == false ? &copiedItems.front().look : nullptr;
	if (settings != nullptr && (clip != nullptr || (item != nullptr && item->HasSettings())))
	{
		/* The speed and what was found out about the other file stay out of it. */
		ClipSettings changed = *settings;
		const ClipSettings& own = clip != nullptr ? clip->settings : item->settings;
		changed.speed = own.speed;
		changed.speedCurve = own.speedCurve;
		changed.speedPoints = own.speedPoints;
		changed.isStabilized = own.isStabilized;
		changed.motion = own.motion;
		changed.smoothMotion = own.smoothMotion;
		changed.audioTrack = own.audioTrack;
		changed.isDisabled = own.isDisabled;
		changed.isTracked = own.isTracked;
		changed.track = own.track;
		ClipLook newLook = *look;
		if (clip == nullptr)
			newLook.transition = LookTransition::None;
		ChangeSelectedSettings(L"", changed);
		int id = timeline->GetSelectedId();
		timeline->ChangeScene([&](Scene& scene)
		{
			int index = scene.FindClip(id);
			TimelineItem* target = scene.FindItem(id);
			if (index >= 0)
				scene.clips[(size_t)index].look = newLook;
			else if (target != nullptr)
				target->look = newLook;
		});
		OnSceneEdited(true);
	}
	else if (item != nullptr && item->HasSettings() == false && copiedItems.empty() == false && copiedItems.front().HasSettings() == false)
	{
		SaveUndoState(L"");
		const TimelineItem& source = copiedItems.front();
		TimelineItem changed = *item;
		if (source.kind != TimelineItemKind::Sticker && item->kind != TimelineItemKind::Sticker)
			changed.textSettings = source.textSettings;
		changed.color = source.color;
		changed.size = source.size;
		changed.centerX = source.centerX;
		changed.centerY = source.centerY;
		changed.rotation = source.rotation;
		changed.opacity = source.opacity;
		changed.keyframes = source.keyframes;
		timeline->ChangeScene([&](Scene& scene) { *scene.FindItem(changed.id) = changed; });
		OnSceneEdited(false);
	}
}

/* Whether there's a sound to separate: for every track of the file at once it needs several of them. */
bool QuickCut::EditorPage::CanDetachSound(bool isEveryTrack) const
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	std::shared_ptr<MediaAsset> asset = clip != nullptr ? clip->asset : item != nullptr ? item->asset : nullptr;
	if (asset == nullptr || (clip != nullptr ? clip->HasSound() : item->HasSound()) == false || (clip != nullptr ? clip->settings : item->settings).IsSilent())
		return false;
	if (isEveryTrack && asset->info.audioTracks.size() < 2)
		return false;

	/* A sound that's on its own already can only be divided into its tracks. The main track is for pictures. */
	return clip != nullptr ? clip->HasPicture() : item->kind == TimelineItemKind::Clip || isEveryTrack;
}

/* The sound gets a line of its own, the clip becomes silent. Lines that are full at this time are left alone, new ones are added below them. */
void QuickCut::EditorPage::DetachSound(bool isEveryTrack)
{
	if (CanDetachSound(isEveryTrack) == false)
		return;

	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	TimelineItem source = clip != nullptr ? ToItem(*clip) : *timeline->GetSelectedItem();
	std::vector<TimelineItem> sounds;
	int count = isEveryTrack ? (int)source.asset->info.audioTracks.size() : 1;
	for (int i = 0; i < count; i++)
	{
		TimelineItem sound = source;
		sound.id = nextId++;
		sound.kind = TimelineItemKind::Sound;
		sound.look = ClipLook();
		if (isEveryTrack)
		{
			sound.settings.audioTrack = i;
			sound.text = GetAudioTrackName(source.asset->info, i) + L" \u00B7 " + source.text;
		}
		sounds.push_back(sound);
	}

	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		if (source.kind == TimelineItemKind::Sound)
			scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [&source](const TimelineItem& other) { return other.id == source.id; }), scene.items.end());
		else
		{
			int index = scene.FindClip(source.id);
			ClipSettings& settings = index >= 0 ? scene.clips[(size_t)index].settings : scene.FindItem(source.id)->settings;
			settings.isSoundChanged = true;
			settings.keyframes.RemoveTrack((int)ClipProperty::Volume);
			settings.values[(size_t)ClipProperty::Volume] = GetClipPropertyInfo(ClipProperty::Volume).minimum;
		}

		/* One below the other, in the order they have in the file. */
		int layer = source.kind == TimelineItemKind::Sound ? source.layer : 0;
		for (TimelineItem& sound : sounds)
		{
			sound.layer = scene.FindFreeLayer(sound, layer);
			layer = sound.layer + 1;
			scene.items.push_back(sound);
		}
	});
	timeline->Select(sounds.front().id);
	OnSceneEdited(true);
}

/* Between the main track and a layer of its own above it. */
void QuickCut::EditorPage::MoveToOtherTrack()
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	if (clip == nullptr && (item == nullptr || item->kind != TimelineItemKind::Clip))
		return;

	SaveUndoState(L"");
	if (clip != nullptr)
	{
		TimelineItem moved = ToItem(*clip);
		timeline->ChangeScene([&](Scene& scene)
		{
			scene.clips.erase(scene.clips.begin() + scene.FindClip(moved.id));
			if (timeline->IsMagnetOn())
				scene.CloseGaps();
			moved.layer = scene.FindFreeLayer(moved, moved.layer);
			scene.items.push_back(moved);
			scene.TidyLayers();
		});
	}
	else
	{
		EditorTimelineClip moved = ToClip(*item);
		int index = 0;
		for (const EditorTimelineClip& other : timeline->GetScene().clips)
			index += moved.startSeconds > other.startSeconds + other.durationSeconds * 0.5 ? 1 : 0;
		timeline->ChangeScene([&](Scene& scene)
		{
			scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [&moved](const TimelineItem& other) { return other.id == moved.id; }), scene.items.end());
			scene.TidyLayers();
		});
		InsertClip(moved, index);
		timeline->Select(moved.id);
	}
	OnSceneEdited(true);
}

/* One layer to the front or to the back. A text can go behind the main track this way too. */
void QuickCut::EditorPage::MoveLayer(int direction)
{
	const TimelineItem* item = timeline->GetSelectedItem();
	if (item == nullptr || item->IsVisual() == false)
		return;

	SaveUndoState(L"");
	TimelineItem moved = *item;
	int layer = item->layer + direction;
	if (layer == 0)
		layer = direction;
	timeline->ChangeScene([&](Scene& scene)
	{
		/* What's in the way there changes places with it. */
		for (TimelineItem& other : scene.items)
		{
			bool isInWay = other.id != moved.id && other.IsVisual() && other.layer == layer && other.startSeconds < moved.GetEndSeconds() - 0.001 && other.GetEndSeconds() > moved.startSeconds + 0.001;
			if (isInWay && scene.IsLayerFree(false, moved.layer, other.startSeconds, other.GetEndSeconds(), moved.id))
				other.layer = moved.layer;
		}
		scene.FindItem(moved.id)->layer = layer;
		scene.FindItem(moved.id)->layer = scene.FindFreeLayer(*scene.FindItem(moved.id), layer);
		scene.TidyLayers();
	});
	OnSceneEdited(false);
}

/* A picture from the video that stands still for a moment. */
void QuickCut::EditorPage::FreezeFrame()
{
	const Scene& scene = timeline->GetScene();
	double seconds = timeline->GetPlayheadSeconds();
	int index = scene.FindClipAt(seconds);
	if (index < 0 || scene.clips[(size_t)index].HasPicture() == false || scene.clips[(size_t)index].IsStill())
		return;

	const EditorTimelineClip& clip = scene.clips[(size_t)index];
	FrameRequest request = CreateFrameRequest({ clip.id, clip.asset, &clip.look, &clip.settings, clip.startSeconds, clip.durationSeconds, clip.sourceStart, clip.sourceSeconds }, seconds, 3840, 2160);
	ClipLook look = clip.look;
	ClipSettings settings = clip.settings;
	MediaDecodedFrame frame;
	std::wstring path = ProjectFile::GetFolder() + L"Frames";
	CreateDirectoryW(path.c_str(), nullptr);
	path += L"\\frame " + std::to_wstring(GetTickCount64()) + L".png";
	std::shared_ptr<MediaAsset> asset = std::make_shared<MediaAsset>();
	if (DecodeMediaFrame(request.info.path, request.info, request.seconds, 3840, 2160, frame) == false || SaveMediaFrameToPng(frame, path) == false || ImportMediaAsset(path, *asset) == false)
		return;

	SaveUndoState(L"");
	double local = seconds - clip.startSeconds;
	EditorTimelineClip still;
	still.id = nextId++;
	still.name = Tr(L"Still picture");
	still.asset = asset;
	still.durationSeconds = still.sourceSeconds = 3.0;
	still.look = look;
	still.look.transition = LookTransition::None;
	still.settings = settings;
	still.settings.speed = 1.0f;
	still.settings.speedCurve = SpeedCurve::None;
	for (int i = 0; i < (int)ClipProperty::Count; i++)
		still.settings.values[(size_t)i] = settings.Get((ClipProperty)i, local);
	still.settings.keyframes.Clear();
	for (int& animation : still.settings.animations)
		animation = 0;
	still.startSeconds = seconds;

	SplitAt(clip.id, seconds);
	const std::vector<EditorTimelineClip>& clips = timeline->GetScene().clips;
	int target = 0;
	while (target < (int)clips.size() && clips[(size_t)target].startSeconds < seconds - 0.03)
		target++;
	InsertClip(still, target);
	timeline->Select(still.id);
	OnSceneEdited(true);
}

/* Goes to the next place where a clip or an item starts or ends. */
void QuickCut::EditorPage::GoToCut(int direction)
{
	double now = timeline->GetPlayheadSeconds();
	double best = direction < 0 ? 0.0 : timeline->GetTotalSeconds();
	auto check = [&](double seconds)
	{
		if (direction < 0 ? seconds < now - 0.01 : seconds > now + 0.01)
			best = direction < 0 ? std::max(best, seconds) : std::min(best, seconds);
	};
	for (const EditorTimelineClip& clip : timeline->GetScene().clips)
	{
		check(clip.startSeconds);
		check(clip.GetEndSeconds());
	}
	for (const TimelineItem& item : timeline->GetScene().items)
	{
		check(item.startSeconds);
		check(item.GetEndSeconds());
	}
	timeline->SetPlayheadSeconds(best);
	timeline->ShowPlayhead();
}

/* A key for everything about the place of the selected clip or text. */
void QuickCut::EditorPage::AddKeyframes()
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	double seconds = timeline->GetPlayheadSeconds();
	if (clip != nullptr || (item != nullptr && item->HasSettings()))
	{
		ClipSettings settings;
		ClipContext context;
		if (GetSelectedSettings(settings, context) == false)
			return;

		std::vector<ClipProperty> properties = { ClipProperty::Volume };
		if (context.kind != ClipKind::Sound)
			properties = { ClipProperty::ScaleX, ClipProperty::PositionX, ClipProperty::PositionY, ClipProperty::Rotation, ClipProperty::Opacity };
		for (ClipProperty property : properties)
		{
			if (settings.keyframes.HasKeyframe((int)property, context.localSeconds) == false)
				settings.ToggleKeyframe(property, context.localSeconds);
		}
		ChangeSelectedSettings(L"", settings);
	}
	else if (item != nullptr && item->kind != TimelineItemKind::Subtitle && item->IsActiveAt(seconds))
	{
		SaveUndoState(L"");
		TimelineItem now = item->At(seconds);
		timeline->ChangeScene([&](Scene& scene)
		{
			TimelineItem* changed = scene.FindItem(now.id);
			for (int i = 0; i <= (int)ItemProperty::Opacity; i++)
				changed->keyframes.Set(i, seconds - changed->startSeconds, now.GetValue((ItemProperty)i));
		});
		OnSceneEdited(false);
	}
}

void QuickCut::EditorPage::ChangeVolume(float difference)
{
	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context) == false || context.hasSound == false)
		return;

	const ClipPropertyInfo& info = GetClipPropertyInfo(ClipProperty::Volume);
	float volume = settings.Get(ClipProperty::Volume, context.localSeconds) + difference;
	settings.isSoundChanged = true;
	settings.Set(ClipProperty::Volume, context.localSeconds, std::max(info.minimum, std::min(info.maximum, volume)));
	ChangeSelectedSettings(L"volume", settings);
}

/* Shows the file of the selected clip in the Explorer. */
void QuickCut::EditorPage::ShowSelectedFile()
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	const EditorMediaItem* media = mediaList->GetSelectedMedia();
	std::shared_ptr<MediaAsset> asset = clip != nullptr ? clip->asset : item != nullptr ? item->asset : media != nullptr ? media->asset : nullptr;
	if (asset == nullptr)
		return;

	std::wstring parameters = L"/select,\"" + asset->info.path + L"\"";
	ShellExecuteW(nullptr, L"open", L"explorer.exe", parameters.c_str(), nullptr, SW_SHOWNORMAL);
}




/* The player, the list of subtitles and the panels show what's on the timeline. */
void QuickCut::EditorPage::UpdateItemViews()
{
	if (isBuilt == false)
		return;

	const Scene& scene = timeline->GetScene();
	int selected = timeline->GetSelectedId();
	std::vector<TimelineItem> shown;
	for (const TimelineItem& item : scene.items)
	{
		LaneState state = scene.GetLane(Scene::GetLaneOf(item));
		if (previewShowsSource == false && item.HasSettings() == false && state.isHidden == false && state.isLocked == false)
			shown.push_back(item);
	}
	itemsLayer->SetItems(shown, selected);
	itemsLayer->SetTime(timeline->GetPlayheadSeconds());
	if (activeTab == subtitleTab)
	{
	transcript->SetItems(timeline->GetScene().items);
	transcript->SetTime(timeline->GetPlayheadSeconds());
		subtitleList->SetItems(scene.items, selected);
		bool hasSubtitles = std::any_of(scene.items.begin(), scene.items.end(), [](const TimelineItem& item) { return item.kind == TimelineItemKind::Subtitle; });
		tabButtons[0]->SetEnabled(true);
		tabButtons[1]->SetEnabled(true);
		tabButtons[2]->SetEnabled(hasSubtitles);
	}

	std::set<std::wstring> used;
	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (clip.asset != nullptr)
			used.insert(clip.asset->info.path);
	}
	for (const TimelineItem& item : scene.items)
	{
		if (item.asset != nullptr)
			used.insert(item.asset->info.path);
	}
	for (int i = 0; i < (int)timelines.size(); i++)
	{
		if (i == activeTimeline)
			continue;
		for (const EditorTimelineClip& clip : timelines[(size_t)i].scene.clips)
		{
			if (clip.asset != nullptr)
				used.insert(clip.asset->info.path);
		}
		for (const TimelineItem& item : timelines[(size_t)i].scene.items)
		{
			if (item.asset != nullptr)
				used.insert(item.asset->info.path);
		}
	}
	mediaList->SetUsed(used);
	UpdateTextPanel();
	UpdateTransitionPanel();
	if (transitionPanel->visible != (timeline->GetSelectedTransition() != nullptr || timeline->GetSelectedTransitionItem() != nullptr) && isFullscreen == false)
		LayoutChildren(); // It was added or removed without a click on the timeline.
	UpdateClipPanel();
}

void QuickCut::EditorPage::OnSelectionChanged()
{
	if (isBuilt == false)
		return;

	pickedCommand = -1;
	if (timeline->GetSelectedId() != 0)
		transcript->ClearSelection();
	if (timeline->GetSelectedId() != 0 && previewShowsSource)
	{
		LeaveSourcePreview();
		SchedulePreview(timeline->GetPlayheadSeconds());
	}
	UpdateItemViews();
	UpdateLookTarget(false);
	LayoutChildren();
	Invalidate();
}

/* Puts the item at the playhead, in front of what's already there, and selects it. */
void QuickCut::EditorPage::AddItem(TimelineItem item)
{
	if (isPlaying)
		StopPlayback(false);
	SaveUndoState(L"");
	item.id = nextId++;
	item.startSeconds = timeline->GetPlayheadSeconds();
	double total = timeline->GetTotalSeconds();
	if (total > 0.0 && item.startSeconds >= total - 0.05)
		item.startSeconds = std::max(0.0, total - item.durationSeconds);

	timeline->ChangeScene([&](Scene& scene)
	{
		scene.PutInFront(item);
		scene.items.push_back(item);
		scene.TidyLayers();
	});
	timeline->Select(item.id);
	if (timeline->GetPlayheadSeconds() < item.startSeconds || timeline->GetPlayheadSeconds() >= item.GetEndSeconds() - 0.01)
		timeline->SetPlayheadSeconds(item.startSeconds);
	OnSceneEdited(true);
}

/* Subtitles share their look, so changing one of them changes all, except those that have their own. Everything else that's selected gets the same change too. */
void QuickCut::EditorPage::ChangeItem(const TimelineItem& item)
{
	const TimelineItem* previous = timeline->GetScene().FindItem(item.id);
	if (previous == nullptr)
		return;

	const TimelineItem before = *previous;
	double seconds = timeline->GetPlayheadSeconds();
	timeline->ChangeScene([&](Scene& scene)
	{
		for (TimelineItem& other : scene.items)
		{
			if (other.id == item.id)
			{
				other.SetValuesAt(item, seconds);
				other.layer = scene.FindFreeLayer(other, other.layer);
				continue;
			}

			bool isSubtitle = item.kind == TimelineItemKind::Subtitle && other.kind == TimelineItemKind::Subtitle;
			if (timeline->IsSelected(other.id) && (isSubtitle == false || item.hasOwnLook || other.hasOwnLook))
			{
				if (other.HasSettings() == false)
					other.TakeChanges(before, item, seconds);
				continue;
			}
			if (isSubtitle == false || item.hasOwnLook || other.hasOwnLook)
				continue;

			other.textSettings = item.textSettings;
			other.color = item.color;
			other.size = item.size;
			other.centerX = item.centerX;
			other.centerY = item.centerY;
			other.rotation = item.rotation;
			other.opacity = item.opacity;
		}
	});
	OnSceneEdited(false);
}

/* One of the templates, or a preset of the user. */
void QuickCut::EditorPage::AddText(int styleIndex, const std::wstring& preset)
{
	TimelineItem item;
	item.kind = TimelineItemKind::Text;
	item.text = Tr(L"Your text");
	if (styleIndex >= trendTextTile)
		ApplyTrendText(item, styleIndex - trendTextTile);
	else if (preset.empty() || ProjectFile::LoadTextPreset(preset, item) == false)
		ApplyTextStyle(item, styleIndex);
	AddItem(item);
	itemPanel->FocusText();
}

void QuickCut::EditorPage::AddSticker(int stickerIndex)
{
	TimelineItem item;
	item.kind = TimelineItemKind::Sticker;
	item.stickerIndex = stickerIndex;
	item.text = Tr(GetStickerName(stickerIndex));
	item.color = GetStickerColor(stickerIndex);
	item.size = 0.3f;
	AddItem(item);
}

void QuickCut::EditorPage::AddPictureSticker()
{
	std::vector<std::wstring> paths = ChooseMediaFiles(window != nullptr ? window->GetHandle() : nullptr, 2, false);
	if (paths.empty())
		return;

	MediaInfo info;
	MediaDecodedFrame frame;
	std::wstring error;
	if (ProbeMediaFile(paths.front(), info, &error) == false || DecodeMediaFrame(paths.front(), info, 0.0, 1080, 1080, frame, &error) == false)
	{
		ShowMessage(window, error, Tr(L"Import media"), MB_OK | MB_ICONWARNING);
		return;
	}

	TimelineItem item;
	item.kind = TimelineItemKind::Sticker;
	item.text = info.fileName;
	item.picture = CreateMediaBitmap(frame.width, frame.height, frame.pixels);
	item.picturePath = paths.front();
	item.size = 0.4f;
	if (item.picture != nullptr)
		AddItem(item);
}

void QuickCut::EditorPage::AddSound(const std::wstring& name, std::shared_ptr<MediaAsset> asset)
{
	if (asset == nullptr)
		return;

	TimelineItem item;
	item.kind = TimelineItemKind::Sound;
	item.text = name;
	item.asset = asset;
	item.durationSeconds = std::max(0.1, asset->info.durationSeconds);

	/* Music doesn't make the video longer, it ends with the last clip. */
	double room = timeline->GetScene().GetClipsEnd() - timeline->GetPlayheadSeconds();
	if (item.durationSeconds > 5.0 && room > 1.0)
		item.durationSeconds = std::min(item.durationSeconds, room);
	AddItem(item);
}

/* A new subtitle looks like the others and starts behind the one at the playhead. */
void QuickCut::EditorPage::AddSubtitle()
{
	TimelineItem item;
	item.kind = TimelineItemKind::Subtitle;
	CopyTextLook(subtitleLook, item);
	item.size = 0.065f;
	item.centerY = 0.88f;

	double start = timeline->GetPlayheadSeconds();
	std::vector<TimelineItem> subtitles;
	for (const TimelineItem& other : timeline->GetScene().items)
	{
		if (other.kind == TimelineItemKind::Subtitle)
			subtitles.push_back(other);
	}
	std::sort(subtitles.begin(), subtitles.end(), [](const TimelineItem& a, const TimelineItem& b) { return a.startSeconds < b.startSeconds; });
	if (subtitles.empty() == false)
		item = subtitles.front();
	item.durationSeconds = 2.5;
	for (const TimelineItem& other : subtitles)
	{
		if (start >= other.startSeconds - 0.05 && start < other.GetEndSeconds() - 0.01)
			start = other.GetEndSeconds();
		else if (other.startSeconds > start)
		{
			item.durationSeconds = std::max(0.3, std::min(item.durationSeconds, other.startSeconds - start));
			break;
		}
	}

	item.text = Tr(L"Subtitle");
	timeline->SetPlayheadSeconds(start);
	AddItem(item);
	itemPanel->FocusText();
}

void QuickCut::EditorPage::ImportSubtitles()
{
	HWND owner = window != nullptr ? window->GetHandle() : nullptr;
	wchar_t path[MAX_PATH] = {};
	std::wstring filter = Tr(L"Subtitles") + std::wstring(1, L'\0') + L"*.srt;*.vtt;*.ass;*.ssa;*.sbv;*.lrc;*.smi;*.sub;*.ttml" + std::wstring(1, L'\0') + Tr(L"All files") + std::wstring(1, L'\0') + L"*.*" + std::wstring(2, L'\0');
	OPENFILENAMEW dialog = {};
	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = owner;
	dialog.lpstrFilter = filter.c_str();
	dialog.lpstrFile = path;
	dialog.nMaxFile = MAX_PATH;
	dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	if (GetOpenFileNameW(&dialog) == FALSE)
		return;

	if (ImportSubtitleFile(path) == 0)
		ShowMessage(window, Tr(L"No subtitles were found in this file."), Tr(L"Subtitles"), MB_OK | MB_ICONINFORMATION);
}

/* Adds the subtitles of a file to the timeline, returns how many there were. */
int QuickCut::EditorPage::ImportSubtitleFile(const std::wstring& path)
{
	std::wstring text;
	std::vector<TimelineItem> subtitles;
	std::wstring converted;
	if (path.size() > 4 && _wcsicmp(path.c_str() + path.size() - 4, L".srt") != 0)
		converted = ConvertSubtitleFile(path);
	if (ReadSmallFile(converted.empty() ? path : converted, text))
		subtitles = ParseSubtitles(text);
	if (converted.empty() == false)
		DeleteFileW(converted.c_str());
	if (subtitles.empty())
		return 0;

	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		int layer = 1;
		for (const TimelineItem& other : scene.items)
		{
			if (other.IsVisual())
				layer = std::max(layer, other.layer + 1);
		}
		for (TimelineItem& subtitle : subtitles)
		{
			subtitle.id = nextId++;
			CopyTextLook(subtitleLook, subtitle);
			subtitle.size = 0.065f;
			subtitle.centerY = 0.88f;
			subtitle.layer = scene.FindFreeLayer(subtitle, layer);
			scene.items.push_back(subtitle);
		}
		scene.TidyLayers();
	});
	OnSceneEdited(false);
	return (int)subtitles.size();
}

void QuickCut::EditorPage::ExportSubtitles()
{
	HWND owner = window != nullptr ? window->GetHandle() : nullptr;
	wchar_t path[MAX_PATH] = L"subtitles.srt";
	std::wstring filter = Tr(L"SubRip subtitles") + std::wstring(1, L'\0') + L"*.srt" + std::wstring(2, L'\0');
	OPENFILENAMEW dialog = {};
	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = owner;
	dialog.lpstrFilter = filter.c_str();
	dialog.lpstrFile = path;
	dialog.nMaxFile = MAX_PATH;
	dialog.lpstrDefExt = L"srt";
	dialog.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	if (GetSaveFileNameW(&dialog) == FALSE)
		return;

	if (WriteSmallFile(path, FormatSubtitles(timeline->GetScene().items)) == false)
		ShowMessage(window, Tr(L"Couldn't save the file."), Tr(L"Subtitles"), MB_OK | MB_ICONWARNING);
}




QuickCut::Scene QuickCut::EditorPage::GetExportScene(double& durationSeconds) const
{
	double from = 0.0;
	double to = 0.0;
	if (timeline->GetRange(from, to) == false)
	{
		durationSeconds = timeline->GetScene().GetEndSeconds();
		return timeline->GetScene();
	}
	durationSeconds = to - from;
	return CutScene(timeline->GetScene(), from, to);
}

/* Players show the file by themselves when it has the name of the video. */
bool QuickCut::EditorPage::WriteExportSubtitles(const std::wstring& path) const
{
	double seconds = 0.0;
	return WriteSmallFile(path, FormatSubtitles(GetExportScene(seconds).items));
}

/* FFmpeg's own filters are faster, so the scene is only drawn frame by frame when something needs it. */
QuickCut::MediaExportProject QuickCut::EditorPage::CreateExportProject(bool isWithSubtitles) const
{
	double duration = 0.0;
	Scene scene = GetExportScene(duration);
	if (isWithSubtitles == false)
		scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [](const TimelineItem& item) { return item.kind == TimelineItemKind::Subtitle; }), scene.items.end());
	return CreateExportProject(scene, duration);
}

QuickCut::MediaExportProject QuickCut::EditorPage::CreateExportProject(Scene scene, double durationSeconds) const
{
	MusicBeats::Wait(20.0);
	FollowMusic(scene, true);
	MediaExportProject project;
	project.durationSeconds = durationSeconds;
	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (clip.asset == nullptr)
			continue;

		MediaExportClip exported;
		exported.info = clip.asset->info;
		exported.startSeconds = clip.startSeconds;
		exported.durationSeconds = clip.durationSeconds;
		exported.look = clip.look;
		exported.settings = clip.settings;
		exported.levels = GetDuckLevels(scene, clip.id);
		exported.sourceStart = clip.sourceStart;
		exported.sourceSeconds = clip.sourceSeconds;
		exported.isHidden = scene.GetLane(0).isHidden || clip.settings.isDisabled;
		exported.isMuted = scene.GetLane(Scene::mainSoundLane).isMuted || clip.settings.isDisabled;
		project.clips.push_back(exported);
	}

	project.wholeScene = std::make_shared<Scene>(scene);
	if (scene.NeedsRenderer())
	{
		project.scene = project.wholeScene;
		project.isOnlyEnhanced = scene.NeedsRenderer(false) == false;
	}
	if (project.scene == nullptr || project.isOnlyEnhanced)
	{
		/* From the back to the front. */
		std::vector<TimelineItem> visuals;
		for (const TimelineItem& item : scene.items)
		{
			if (item.IsVisual() && scene.GetLane(Scene::GetLaneOf(item)).isHidden == false)
				visuals.push_back(item);
		}
		std::stable_sort(visuals.begin(), visuals.end(), [](const TimelineItem& a, const TimelineItem& b) { return a.layer < b.layer; });
		project.overlays = CreateExportOverlays(visuals, project.durationSeconds);
	}

	project.sounds = CollectSounds(scene, false);
	return project;
}




/* The hotkey for the microphone. */
void QuickCut::EditorPage::RecordMedia()
{
	ShowVoicePanel();
	if (voicePanel->visible || recorder.IsRecording())
		ToggleVoiceRecording();
}

void QuickCut::EditorPage::PollRecording()
{
	if (recorder.IsRecording())
		recorder.Update();
}

/* The recording gets a place on the timeline where it began. */
void QuickCut::EditorPage::StopRecording()
{
	if (recorder.IsRecording() == false)
		return;

	std::wstring path = recorder.Stop();
	isProjectMuted = false;
	if (isPlaying)
		StopPlayback(true);
	LayoutChildren();
	int before = GetMediaCount();
	if (path.empty() || ImportMediaFiles({ path }) == 0)
		return;

	const EditorMediaItem* item = mediaList->GetItem(before);
	if (item == nullptr || item->asset == nullptr)
		return;
	timeline->SetPlayheadSeconds(recordingStart);
	std::shared_ptr<MediaAsset> asset = item->asset;
	AddSound(Tr(L"Voice-over"), asset);
	const TimelineItem* added = timeline->GetSelectedItem();
	if (isVoiceEnhanced && added != nullptr && added->asset == asset)
	{
		int id = added->id;
		timeline->ChangeScene([id](Scene& scene)
		{
			TimelineItem* sound = scene.FindItem(id);
			sound->settings.isNoiseReduced = true;
			sound->settings.isVoiceEnhanced = true;
		});
		OnSceneEdited(true);
	}
}
