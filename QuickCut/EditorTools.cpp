#include "Editor.h"
#include "Chapters.h"
#include "MessageBox.h"

#include <shlobj.h>
#include <algorithm>






/*
	What the tool bar above the timeline opens: the menus and small windows of its buttons, the voice-over and further timelines of the project.
	The menus above the media list and the recording of the screen are here too.
*/
namespace QuickCut
{
	/* A new name with the time in it, in the folder for recordings. */
	static std::wstring CreateRecordingFolder()
	{
		std::wstring folder = ProjectFile::GetFolder() + L"Recordings";
		SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
		return folder;
	}

	static PropertyRow CreateToggleRow(const std::wstring& name, const std::wstring& hint, bool isOn, const std::function<void(bool)>& onChanged)
	{
		PropertyRow row;
		row.kind = PropertyRowKind::Toggle;
		row.name = name;
		row.hint = hint;
		row.isCheckable = true;
		row.isChecked = isOn;
		row.onChecked = onChanged;
		return row;
	}

	static PropertyRow CreateSliderRow(const std::wstring& name, float value, float minimum, float maximum, float defaultValue, const std::wstring& unit, const std::function<void(float)>& onChanged)
	{
		PropertyRow row;
		row.name = name;
		PropertyNumber number;
		number.value = value;
		number.minimum = minimum;
		number.maximum = maximum;
		number.defaultValue = defaultValue;
		number.unit = unit;
		number.onChanged = onChanged;
		row.numbers.push_back(number);
		return row;
	}
}




void QuickCut::EditorPage::BuildTools()
{
	timeline->isCommandShown = [this](TimelineCommand command) { return IsClipCommandShown(command); };
	timeline->getCommandTip = [this](TimelineCommand command) { return GetCommandTip(command); };
	timeline->onCommandMenu = [this](TimelineCommand command, Point point) { ShowCommandMenu(command, point); };
	timeline->onSplit = [this](int id, double seconds)
	{
		SaveUndoState(L"");
		SplitAt(id, seconds);
		OnSceneEdited(true);
	};
	timeline->onTrimmed = [this](double seconds, double other)
	{
		if (isPlaying)
			return;
		SchedulePreview((float)std::max(0.0, seconds), (float)other);
		itemsLayer->SetTime(std::max(0.0, seconds));
	};
	timeline->onMarkerNamed = [this](int index, Point point) { ShowMarkerName(index, point); };
	timeline->onChapters = [this]() { ShowChapters(); };
	timeline->onCover = [this]() { ShowCoverDialog(); };
	timeline->onHovered = [this](double seconds)
	{
		if (isPlaying || previewShowsSource)
			return;

		double shown = seconds < 0.0 ? timeline->GetPlayheadSeconds() : seconds;
		SchedulePreview((float)shown);
		itemsLayer->SetTime(shown);
		UpdateTimecode((float)shown);
	};

	timelineTabs->onChosen = [this](int index)
	{
		StoreTimeline();
		OpenTimeline(index);
	};
	timelineTabs->onAdded = [this]() { AddTimeline(false); };
	timelineTabs->onMenu = [this](int index, Point point) { ShowTimelineTabMenu(index, point); };

	voicePanel->onToggled = [this]() { ToggleVoiceRecording(); };
	voicePanel->onClosed = [this]() { ShowVoicePanel(); };
	screenRecorder.onFinished = [this](const std::vector<std::wstring>& files) { ImportMediaFiles(files); };
	screenRecorder.onFailed = [this](const std::wstring& text) { ShowError(text, Tr(L"Record the screen")); };
}

/* The name of a button with its keys behind it. */
std::wstring QuickCut::EditorPage::GetCommandTip(TimelineCommand command) const
{
	struct Tip
	{
		const wchar_t* name;
		HotkeyAction hotkey;
	};

	static const Tip tips[(int)TimelineCommand::Count] =
	{
		{ L"New timeline", HotkeyAction::None },
		{ L"Tools", HotkeyAction::None },
		{ L"Undo", HotkeyAction::Undo },
		{ L"Redo", HotkeyAction::Redo },
		{ L"Split", HotkeyAction::Split },
		{ L"Delete what's on the left", HotkeyAction::DeleteLeft },
		{ L"Delete what's on the right", HotkeyAction::DeleteRight },
		{ L"Delete", HotkeyAction::DeleteItem },
		{ L"Add a marker", HotkeyAction::Marker },
		{ L"Crop", HotkeyAction::None },
		{ L"Edit", HotkeyAction::None },
		{ L"Subtitles from speech", HotkeyAction::None },
		{ L"Split by scenes", HotkeyAction::None },
		{ L"Auto adjust", HotkeyAction::None },
		{ L"Improve the picture", HotkeyAction::None },
		{ L"Separate the sound", HotkeyAction::ExtractAudio },
		{ L"Improve the sound", HotkeyAction::None },
		{ L"Voice-over", HotkeyAction::VoiceOver },
		{ L"Main track magnet on/off", HotkeyAction::MagnetMainTrack },
		{ L"Snapping on/off", HotkeyAction::SnapToggle },
		{ L"Linking on/off", HotkeyAction::ToggleLink },
		{ L"Preview axis on/off", HotkeyAction::ToggleAxis },
		{ L"Fit to the timeline", HotkeyAction::FitTimeline },
		{ L"Zoom out", HotkeyAction::ZoomOut },
		{ L"Zoom in", HotkeyAction::ZoomIn },
	};
	const Tip& tip = tips[(int)command];
	std::wstring keys = tip.hotkey != HotkeyAction::None ? FormatHotkeyBinding(hotkeys.GetBinding(tip.hotkey), true) : L"";
	return Tr(tip.name) + (keys.empty() ? L"" : L" (" + keys + L")");
}

bool QuickCut::EditorPage::IsClipCommandShown(TimelineCommand command) const
{
	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context) == false)
		return false;

	bool isVideo = context.kind == ClipKind::Video;
	switch (command)
	{
		case TimelineCommand::Crop:
		case TimelineCommand::Edit:
		case TimelineCommand::AutoAdjust: return context.kind != ClipKind::Sound && context.kind != ClipKind::Adjustment;
		case TimelineCommand::Scenes:
		case TimelineCommand::Enhance: return isVideo;
		case TimelineCommand::ExtractSound: return isVideo && context.hasSound;
		case TimelineCommand::Captions:
		case TimelineCommand::EnhanceSound: return context.hasSound;
		default: return true;
	}
}

void QuickCut::EditorPage::OpenToolPopup(Point point, const std::function<std::vector<PropertyRow>(EditorToolPopup&)>& build, const std::function<void()>& onClosed, bool isAboveTimeline)
{
	std::unique_ptr<EditorToolPopup> popup = std::make_unique<EditorToolPopup>(build);
	popup->onClosed = onClosed;
	if (isAboveTimeline)
		point.y = timeline->LocalToWindow(Point(0.0f, 0.0f)).y - popup->GetContentBounds().height - 8.0f;
	Point position = popup->GetPositionInside(window, point);
	EditorToolPopup* opened = popup.get();
	window->OpenPopup(std::move(popup), position, timeline);
	opened->FocusText();
}

/* The modifier is added to the loudness of the middle clip, so 0 dB keeps it and other values make all of them louder or quieter. */
void QuickCut::EditorPage::ShowLevelVolumePopup(Point point)
{
	std::shared_ptr<float> offset = std::make_shared<float>(0.0f);
	OpenToolPopup(point, [this, offset](EditorToolPopup& popup)
	{
		std::vector<PropertyRow> rows;
		PropertyRow modifier = CreateSliderRow(Tr(L"Volume modifier"), *offset, -20.0f, 20.0f, 0.0f, L" dB", [offset, &popup](float value)
		{
			*offset = value;
			popup.Refresh();
		});
		modifier.numbers.front().step = 0.5f;
		modifier.numbers.front().decimalPlaces = 1;
		modifier.ticks = { -20.0f, -10.0f, 0.0f, 10.0f, 20.0f };
		rows.push_back(modifier);

		PropertyRow note;
		note.kind = PropertyRowKind::Note;
		note.hint = Tr(L"0 dB keeps the middle loudness of the clips. Positive values make all of them louder, negative values quieter.");
		rows.push_back(note);

		PropertyRow start;
		start.kind = PropertyRowKind::Command;
		start.name = Tr(L"Level the volume on all tracks");
		start.onChosen = [this, offset, &popup](int)
		{
			float value = *offset;
			if (window != nullptr)
				window->ClosePopup(&popup);
			LevelSoundVolume(value);
		};
		rows.push_back(start);
		return rows;
	});
}

void QuickCut::EditorPage::ShowMarkerName(int index, Point point)
{
	OpenToolPopup(point, [this, index](EditorToolPopup&)
	{
		PropertyRow row;
		row.kind = PropertyRowKind::Text;
		row.name = Tr(L"Name of the marker");
		row.placeholder = Tr(L"For example a chapter");
		row.text = index < (int)timeline->GetScene().markers.size() ? timeline->GetScene().markers[(size_t)index].name : L"";
		row.onTextChanged = [this, index](const std::wstring& text)
		{
			SaveUndoState(L"marker name " + std::to_wstring(index));
			timeline->ChangeScene([&](Scene& scene)
			{
				if (index < (int)scene.markers.size())
					scene.markers[(size_t)index].name = text;
			});
			MarkChanged();
		};
		return std::vector<PropertyRow>{ row };
	});
}

/* The times count from the start of what's exported. */
void QuickCut::EditorPage::ShowChapters()
{
	double from = 0.0;
	double to = 0.0;
	if (timeline->GetRange(from, to) == false)
	{
		from = 0.0;
		to = timeline->GetTotalSeconds();
	}
	std::wstring text = WriteChapters(timeline->GetScene().markers, from, to);
	ChaptersDialog::Open(window, text, to - from, [this, from, to](const std::wstring& changed)
	{
		std::vector<TimelineMarker> markers = timeline->GetScene().markers;
		ReadChapters(changed, from, to, markers);
		const std::vector<TimelineMarker>& old = timeline->GetScene().markers;
		bool isSame = markers.size() == old.size() && std::equal(markers.begin(), markers.end(), old.begin(), [](const TimelineMarker& a, const TimelineMarker& b) { return a.name == b.name && a.seconds == b.seconds; });
		if (isSame)
			return;

		SaveUndoState(L"");
		timeline->ChangeScene([&markers](Scene& scene) { scene.markers = markers; });
		MarkChanged();
	});
}

void QuickCut::EditorPage::RotateClip()
{
	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context) == false)
		return;

	float angle = settings.Get(ClipProperty::Rotation, context.localSeconds) + 90.0f;
	settings.Set(ClipProperty::Rotation, context.localSeconds, angle >= 360.0f ? angle - 360.0f : angle);
	ChangeSelectedSettings(L"", settings);
}

void QuickCut::EditorPage::ChangeSelectedFlag(bool ClipSettings::* flag, bool isOn)
{
	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context) == false)
		return;

	settings.*flag = isOn;
	ChangeSelectedSettings(L"", settings);
}

void QuickCut::EditorPage::ShowCommandMenu(TimelineCommand command, Point point)
{
	std::vector<MenuItem> menu;
	auto add = [&](const std::wstring& text, std::function<void()> action, HotkeyAction hotkey = HotkeyAction::None, bool isEnabled = true)
	{
		MenuItem entry = MenuItem::Create(text, action, hotkey != HotkeyAction::None ? FormatHotkeyBinding(hotkeys.GetBinding(hotkey), true) : L"");
		entry.enabled = isEnabled;
		menu.push_back(entry);
	};

	ClipSettings settings;
	ClipContext context;
	bool hasSettings = GetSelectedSettings(settings, context);
	if (command == TimelineCommand::Tool)
	{
		add(Tr(L"Select"), [this]() { timeline->SetTool(TimelineTool::Select); }, HotkeyAction::SelectTool);
		add(Tr(L"Split with the mouse"), [this]() { timeline->SetTool(TimelineTool::Split); }, HotkeyAction::SplitTool);
		add(Tr(L"Slip: another part of the file"), [this]() { timeline->SetTool(TimelineTool::Slip); }, HotkeyAction::SlipTool);
		add(Tr(L"Slide: move between the neighbors"), [this]() { timeline->SetTool(TimelineTool::Slide); }, HotkeyAction::SlideTool);
		for (int i = 0; i < 4; i++)
		{
			menu[(size_t)i].checkable = true;
			menu[(size_t)i].checked = (int)timeline->GetTool() == i;
		}
		menu.push_back(MenuItem::Separator());
		add(Tr(L"Select everything"), [this]() { timeline->SelectSide(0); }, HotkeyAction::SelectEverything);
		add(Tr(L"Select everything on the left"), [this]() { timeline->SelectSide(-1); }, HotkeyAction::SelectLeft);
		add(Tr(L"Select everything on the right"), [this]() { timeline->SelectSide(1); }, HotkeyAction::SelectRight);
	}
	else if (command == TimelineCommand::Edit && hasSettings)
	{
		bool isVideo = context.kind == ClipKind::Video;
		add(Tr(L"Freeze this picture"), [this]() { FreezeFrame(); }, HotkeyAction::Freeze, isVideo && timeline->GetSelectedClip() != nullptr);
		add(Tr(L"Reverse"), [this]() { ReverseClip(); }, HotkeyAction::None, isVideo && fileTask == nullptr);
		add(Tr(L"Mirror"), [this, settings]() { ChangeSelectedFlag(&ClipSettings::isMirrored, settings.isMirrored == false); });
		add(Tr(L"Rotate by 90°"), [this]() { RotateClip(); });
	}
	if (menu.empty() == false)
	{
		MenuPopup::Open(timeline, menu, point);
		return;
	}


	if (command == TimelineCommand::Link)
	{
		OpenToolPopup(point, [this](EditorToolPopup& popup)
		{
			std::vector<PropertyRow> rows;
			auto addKind = [&](const std::wstring& name, const std::wstring& hint, bool LinkSettings::* value)
			{
				rows.push_back(CreateToggleRow(name, hint, timeline->GetLinks().*value, [this, &popup, value](bool isOn)
				{
					LinkSettings links = timeline->GetLinks();
					links.*value = isOn;
					timeline->SetLinks(links);
					popup.Refresh();
				}));
			};
			addKind(Tr(L"Linking"), Tr(L"What lies above or below a clip of the main track moves with it and is deleted with it."), &LinkSettings::isOn);
			rows.push_back({});
			rows.back().kind = PropertyRowKind::Divider;
			addKind(Tr(L"Text"), L"", &LinkSettings::hasTexts);
			addKind(Tr(L"Subtitles"), L"", &LinkSettings::hasSubtitles);
			addKind(Tr(L"Stickers"), L"", &LinkSettings::hasStickers);
			addKind(Tr(L"Clips on other tracks"), L"", &LinkSettings::hasOverlays);
			addKind(Tr(L"Sounds"), L"", &LinkSettings::hasSounds);
			for (size_t i = 2; i < rows.size(); i++)
				rows[i].isEnabled = timeline->GetLinks().isOn;
			return rows;
		});
		return;
	}
	if (hasSettings == false)
		return;


	OpenToolPopup(point, [this, command, point](EditorToolPopup& popup)
	{
		std::vector<PropertyRow> rows;
		ClipSettings current;
		ClipContext place;
		if (GetSelectedSettings(current, place) == false)
			return rows;

		auto addFlag = [&](const std::wstring& name, const std::wstring& hint, bool ClipSettings::* flag)
		{
			rows.push_back(CreateToggleRow(name, hint, current.*flag, [this, &popup, flag](bool isOn)
			{
				ChangeSelectedFlag(flag, isOn);
				popup.Refresh();
			}));
		};
		if (command == TimelineCommand::AutoAdjust)
		{
			rows.push_back(CreateToggleRow(Tr(L"Auto adjust"), Tr(L"Brightness, contrast and colors from what's in the picture."), current.isAutoColored, [this, &popup](bool isOn)
			{
				if (isOn)
					OnClipCommand(ClipCommand::FindColors, 0);
				else
					ChangeSelectedFlag(&ClipSettings::isAutoColored, false);
				popup.Refresh();
			}));
			double local = place.localSeconds;
			rows.push_back(CreateSliderRow(Tr(L"Intensity"), current.Get(ClipProperty::AutoStrength, local), 0.0f, 100.0f, 100.0f, L"%", [this, &popup, local](float value)
			{
				ClipSettings changed;
				ClipContext ignored;
				if (GetSelectedSettings(changed, ignored) == false)
					return;
				changed.Set(ClipProperty::AutoStrength, local, value);
				ChangeSelectedSettings(L"auto strength", changed);
				popup.Refresh();
			}));
			rows.back().isEnabled = current.isAutoColored;
		}
		else if (command == TimelineCommand::Enhance)
		{
			rows.push_back(CreateToggleRow(Tr(L"Stabilization"), Tr(L"The settings on the right have more about it."), current.isStabilized, [this, &popup](bool isOn)
			{
				ChangeSelectedFlag(&ClipSettings::isStabilized, isOn);
				ClipSettings changed;
				ClipContext task;
				if (GetSelectedSettings(changed, task) && isOn && changed.motion == nullptr)
					OnClipCommand(ClipCommand::Stabilize, 0);
				else if (isOn == false && task.taskProgress >= 0.0f)
					OnClipCommand(ClipCommand::CancelTask, 0);
				popup.Refresh();
			}));
			addFlag(Tr(L"Reduce picture noise"), L"", &ClipSettings::isDenoised);
			addFlag(Tr(L"Remove flicker"), L"", &ClipSettings::isDeflickered);
		}
		else if (command == TimelineCommand::EnhanceSound)
		{
			addFlag(Tr(L"Reduce noise"), L"", &ClipSettings::isNoiseReduced);
			addFlag(Tr(L"Enhance the voice"), L"", &ClipSettings::isVoiceEnhanced);
			addFlag(Tr(L"Normalize the volume"), L"", &ClipSettings::isNormalized);
			PropertyRow level;
			level.kind = PropertyRowKind::Command;
			level.name = Tr(L"Level the volume on all tracks");
			level.onChosen = [this, point](int)
			{
				ShowLevelVolumePopup(point);
			};
			rows.push_back(level);
			PropertyRow note;
			note.kind = PropertyRowKind::Note;
			note.hint = Tr(L"Makes every sound clip on the timeline equally loud. It changes their volume, not the loudness inside a clip.");
			rows.push_back(note);
		}
		return rows;
	});
}




/* Puts what's open into its entry before another one is opened. */
void QuickCut::EditorPage::StoreTimeline()
{
	StopRecording();
	TimelineState& state = timelines[(size_t)activeTimeline];
	state.scene = timeline->GetScene();
	state.playheadSeconds = timeline->GetPlayheadSeconds();
	state.undoStates = std::move(undoStates);
	state.redoStates = std::move(redoStates);
}

void QuickCut::EditorPage::OpenTimeline(int index)
{
	if (index < 0 || index >= (int)timelines.size())
		return;

	/* What's still being worked on is for a clip that's out of reach from now on. */
	if (isPlaying)
		StopPlayback(false);
	StopClipTask();
	StopFileTask();
	activeTimeline = index;
	TimelineState& state = timelines[(size_t)index];
	undoStates = std::move(state.undoStates);
	redoStates = std::move(state.redoStates);
	lastChange.clear();
	timeline->SetRange(-1.0, -1.0);
	timeline->SetScene(state.scene, false);
	timeline->Select(0);
	timeline->Fit();
	timeline->SetPlayheadSeconds((float)state.playheadSeconds);
	UpdateTimelineTabs();
	OnSelectionChanged();
	OnSceneEdited(true);
	UpdateCompounds();
}

/* A copy gets clips with numbers of their own. */
void QuickCut::EditorPage::AddTimeline(bool isCopy)
{
	StoreTimeline();
	TimelineState state;
	if (isCopy)
	{
		state = timelines[(size_t)activeTimeline];
		state.id = 0;
		state.name += L" (" + Tr(L"copy") + L")";
		state.undoStates.clear();
		state.redoStates.clear();
		for (EditorTimelineClip& clip : state.scene.clips)
			clip.id = nextId++;
		for (TimelineItem& item : state.scene.items)
			item.id = nextId++;
	}
	else
	{
		/* The first number that isn't used yet. */
		for (int number = 1; state.name.empty(); number++)
		{
			std::wstring name = Tr(L"Timeline") + L" " + std::to_wstring(number);
			if (std::none_of(timelines.begin(), timelines.end(), [&name](const TimelineState& other) { return other.name == name; }))
				state.name = name;
		}
	}
	state.id = nextId++;
	int index = isCopy ? activeTimeline + 1 : (int)timelines.size();
	timelines.insert(timelines.begin() + index, state);
	OpenTimeline(index);
}

void QuickCut::EditorPage::DeleteTimeline(int index)
{
	if (timelines.size() < 2 || index < 0 || index >= (int)timelines.size())
		return;

	StoreTimeline();
	if (timelines[(size_t)index].scene.GetEndSeconds() > 0.0)
	{
		std::wstring text = Tr(L"This timeline and everything on it will be deleted. That can't be undone.");
		if (ShowMessage(window, text, timelines[(size_t)index].name, MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
		{
			OpenTimeline(activeTimeline);
			return;
		}
	}
	timelines.erase(timelines.begin() + index);
	OpenTimeline(std::min((int)timelines.size() - 1, index < activeTimeline ? activeTimeline - 1 : activeTimeline));
}

void QuickCut::EditorPage::ShowTimelineTabMenu(int index, Point point)
{
	std::vector<MenuItem> menu;
	menu.push_back(MenuItem::Create(Tr(L"Rename"), [this, index, point]()
	{
		OpenToolPopup(point, [this, index](EditorToolPopup&)
		{
			PropertyRow row;
			row.kind = PropertyRowKind::Text;
			row.name = Tr(L"Name");
			row.text = timelines[(size_t)index].name;
			row.onTextChanged = [this, index](const std::wstring& text)
			{
				if (text.empty() || index >= (int)timelines.size())
					return;
				timelines[(size_t)index].name = text;
				UpdateTimelineTabs();
				MarkChanged();
			};
			return std::vector<PropertyRow>{ row };
		});
	}));
	menu.push_back(MenuItem::Create(Tr(L"Duplicate"), [this, index]()
	{
		if (index != activeTimeline)
		{
			StoreTimeline();
			OpenTimeline(index);
		}
		AddTimeline(true);
	}));
	menu.push_back(MenuItem::Separator());
	menu.push_back(MenuItem::Create(Tr(L"Delete"), [this, index]() { DeleteTimeline(index); }));
	menu.back().enabled = timelines.size() > 1;
	MenuPopup::Open(timelineTabs, menu, point);
}

void QuickCut::EditorPage::UpdateTimelineTabs()
{
	std::vector<std::wstring> names;
	for (const TimelineState& state : timelines)
		names.push_back(state.name);
	LayoutChildren();
	timelineTabs->SetTabs(names, activeTimeline);
	Invalidate();
}

/* All timelines of a project that was opened. New clips get numbers that none of them has. */
void QuickCut::EditorPage::SetTimelines(const ProjectData& project)
{
	auto check = [this](const Scene& scene)
	{
		for (const EditorTimelineClip& clip : scene.clips)
			nextId = std::max(nextId, std::max(clip.id, clip.group) + 1);
		for (const TimelineItem& item : scene.items)
			nextId = std::max(nextId, std::max(item.id, item.group) + 1);
	};

	timelines.clear();
	for (const ProjectTimeline& other : project.otherTimelines)
	{
		timelines.push_back({ other.name, other.scene, other.playheadSeconds, other.id, {}, {} });
		nextId = std::max(nextId, other.id + 1);
		check(other.scene);
	}
	check(project.scene);
	activeTimeline = std::max(0, std::min((int)timelines.size(), project.timelineIndex));
	timelines.insert(timelines.begin() + activeTimeline, { project.timelineName, project.scene, project.playheadSeconds, project.timelineId, {}, {} });
	nextId = std::max(nextId, project.timelineId + 1);
	for (size_t i = 0; i < timelines.size(); i++)
	{
		if (timelines[i].name.empty())
			timelines[i].name = Tr(L"Timeline") + L" " + std::to_wstring(i + 1);
		if (timelines[i].id == 0)
			timelines[i].id = nextId++;
	}
	ForgetPreparedParts();
	UpdateTimelineTabs();
}




/* Opens the window for a voice-over, or closes it. */
void QuickCut::EditorPage::ShowVoicePanel()
{
	if (voicePanel->visible)
	{
		voiceStartTime = 0;
		StopRecording();
	}
	else
		voicePanel->SetDevices(SoundRecorder::GetDevices());
	voicePanel->visible = voicePanel->visible == false;
	LayoutChildren();
	Invalidate();
}

/* The first click counts down or starts, the next one stops. The timeline runs along, and with the project muted only the voice is recorded. */
void QuickCut::EditorPage::ToggleVoiceRecording()
{
	if (recorder.IsRecording())
	{
		StopRecording();
		return;
	}
	if (voiceStartTime != 0)
	{
		voiceStartTime = 0;
		return;
	}
	if (isPlaying)
		StopPlayback(true);
	voiceStartTime = GetTickCount64() + (voicePanel->options.isCountedDown ? 3000 : 0);
}

void QuickCut::EditorPage::StartVoiceRecording()
{
	voiceStartTime = 0;
	SYSTEMTIME time = {};
	GetLocalTime(&time);
	wchar_t name[64] = {};
	swprintf(name, 64, L"\\%04d-%02d-%02d %02d-%02d-%02d.wav", (int)time.wYear, (int)time.wMonth, (int)time.wDay, (int)time.wHour, (int)time.wMinute, (int)time.wSecond);
	const VoiceOptions& options = voicePanel->options;
	if (recorder.Start(CreateRecordingFolder() + name, options.device, options.volume / 100.0f) == false)
	{
		ShowMessage(window, Tr(L"No microphone was found."), Tr(L"Voice-over"), MB_OK | MB_ICONINFORMATION);
		return;
	}
	isVoiceEnhanced = options.isEnhanced;
	isProjectMuted = options.isProjectMuted;
	recordingStart = timeline->GetPlayheadSeconds();
	if (timeline->GetTotalSeconds() > recordingStart + 0.1f)
		StartPlayback();
}

void QuickCut::EditorPage::PollVoicePanel()
{
	int countdown = 0;
	if (voiceStartTime != 0)
	{
		ULONGLONG now = GetTickCount64();
		if (now >= voiceStartTime)
			StartVoiceRecording();
		else
			countdown = (int)((voiceStartTime - now + 999) / 1000);
	}
	std::wstring number = countdown > 0 ? std::to_wstring(countdown) : L"";
	if (itemsLayer->countdown != number)
	{
		itemsLayer->countdown = number;
		itemsLayer->Invalidate();
	}
	voicePanel->SetState(recorder.IsRecording(), countdown, recorder.GetSeconds(), recorder.GetLevel());
}




/* 0 = tiles or rows, 1 = the order, 2 = the kinds that are shown. */
void QuickCut::EditorPage::ShowMediaMenu(int kind)
{
	std::vector<MenuItem> menu;
	auto add = [&menu](const wchar_t* name, bool isChecked, std::function<void()> action)
	{
		MenuItem entry = MenuItem::Create(Tr(name), action);
		entry.checkable = true;
		entry.checked = isChecked;
		menu.push_back(entry);
	};
	EditorIconButton* button = kind == 0 ? viewButton : kind == 1 ? sortButton : filterButton;
	if (kind == 0)
	{
		mediaList->SetList(mediaList->IsList() == false);
		viewButton->SetGlyph(mediaList->IsList() ? EditorGlyph::Grid : EditorGlyph::List);
		return;
	}
	if (kind == 1)
	{
		static const wchar_t* const names[] = { L"When it was added", L"Name", L"Kind", L"Length" };
		for (int i = 0; i < 4; i++)
			add(names[i], (int)mediaList->GetSort() == i, [this, i]() { mediaList->SetSort((MediaSort)i, mediaList->IsDescending()); });
		menu.push_back(MenuItem::Separator());
		add(L"Ascending", mediaList->IsDescending() == false, [this]() { mediaList->SetSort(mediaList->GetSort(), false); });
		add(L"Descending", mediaList->IsDescending(), [this]() { mediaList->SetSort(mediaList->GetSort(), true); });
	}
	else
	{
		static const wchar_t* const names[] = { L"All", L"Video", L"Audio", L"Pictures" };
		for (int i = 0; i < 4; i++)
		{
			add(names[i], mediaList->GetFilter() == i - 1, [this, i]()
			{
				mediaList->SetFilter(i - 1);
				filterButton->SetChecked(i > 0);
			});
		}
	}
	MenuPopup::Open(button, menu, button->LocalToWindow(Point(0.0f, button->Height() + 4.0f)));
}

void QuickCut::EditorPage::RecordScreen()
{
	if (window == nullptr || screenRecorder.IsOpen())
		return;

	if (isPlaying)
		StopPlayback(true);
	if (screenRecorder.Open(window->GetHandle(), window->GetScale(), CreateRecordingFolder()) == false)
		ShowError(Tr(L"The recording couldn't be started."), Tr(L"Record the screen"));
}
