#include "Editor.h"
#include "MessageBox.h"
#include "MotionAnalysis.h"

#include <shellapi.h>
#include <shlobj.h>






/*
	What the settings of texts need from the editor: following an object in the video, voices that read a text and the presets.
*/
namespace QuickCut
{
	Point ToCanvas(const ClipPlacement& placement, float canvasAspect, float x, float y);
	Point ToPicture(const ClipPlacement& placement, float canvasAspect, float moveX, float moveY);
	float GetPictureAspect(const MediaInfo& info);

	static ClipPlacement GetPlacementAt(const SceneVisual& visual, double seconds, float canvasAspect)
	{
		double local = seconds - visual.startSeconds;
		return GetClipPlacement(*visual.settings, local, visual.ToFile(local), visual.durationSeconds, GetPictureAspect(visual.asset->info), canvasAspect);
	}

	/* Recordings stay with the user, a project that uses one needs it again. */
	static std::wstring GetSpeechPath(bool isAudition)
	{
		wchar_t folder[MAX_PATH] = {};
		if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, folder)))
			return L"";

		std::wstring path = std::wstring(folder) + L"\\QuickCut";
		CreateDirectoryW(path.c_str(), nullptr);
		path += L"\\Voices";
		CreateDirectoryW(path.c_str(), nullptr);
		if (isAudition)
			return path + L"\\sample" + std::to_wstring(GetTickCount64() % 4) + L".wav";

		SYSTEMTIME now = {};
		GetLocalTime(&now);
		wchar_t name[64] = {};
		swprintf(name, 64, L"\\%04d-%02d-%02d %02d-%02d-%02d-%03d.wav", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
		return path + name;
	}
}




void QuickCut::EditorPage::BuildTextPanel()
{
	itemPanel->onItemChanged = [this](const std::wstring& change, const TimelineItem& item)
	{
		SaveUndoState(change);
		ChangeItem(item);
	};
	itemPanel->onSeek = [this](double seconds) { timeline->SetPlayheadSeconds(seconds); };
	itemPanel->onCommand = [this](TextCommand command) { OnTextCommand(command); };
	itemPanel->onPageChanged = [this]()
	{
		UpdateTextPanel();
		UpdateClipFrame();
	};
}

void QuickCut::EditorPage::UpdateTextPanel()
{
	const TimelineItem* item = isBuilt ? timeline->GetSelectedItem() : nullptr;
	if (item == nullptr || item->HasSettings())
		return;

	TextContext context;
	context.seconds = timeline->GetPlayheadSeconds();
	context.totalSeconds = timeline->GetTotalSeconds();
	context.canvasAspect = GetPreviewAspectRatio();
	context.isSpeaking = speechTask != nullptr && speechTask->isAudition == false;
	context.canTrack = FindVideoBelow(timeline->GetScene().GetVisualsAt(context.seconds), *item) != nullptr;
	if (clipTask != nullptr && clipTask->item == item->id)
		context.taskProgress = clipTask->progress.load();
	itemPanel->SetItem(*item, context);
}

void QuickCut::EditorPage::OnTextCommand(TextCommand command)
{
	const TimelineItem* item = timeline->GetSelectedItem();
	if (item == nullptr || item->HasSettings())
		return;

	switch (command)
	{
		case TextCommand::Track:
			StartTextTracking();
			return;

		case TextCommand::CancelTask:
			StopClipTask();
			UpdateTextPanel();
			UpdateClipFrame();
			return;

		case TextCommand::SavePreset:
		{
			std::wstring name = ProjectFile::SaveTextPreset(item->At(timeline->GetPlayheadSeconds()));
			std::wstring text = name.empty() ? Tr(L"Couldn't save the file.") : Tr(L"Saved as: ") + name + L"\n" + Tr(L"You find it in the tabs \"Text\" and \"Subtitles\".");
			ShowMessage(window, text, Tr(L"Presets"), MB_OK | (name.empty() ? MB_ICONWARNING : MB_ICONINFORMATION));
			UpdateTabTiles();
			return;
		}

		case TextCommand::ListenToVoice:
		case TextCommand::CreateSpeech:
			StartSpeech(command == TextCommand::ListenToVoice);
			return;

		case TextCommand::OpenSpeechSettings:
			/* Before Windows 10 they're in the control panel. */
			if ((INT_PTR)ShellExecuteW(nullptr, L"open", L"ms-settings:speech", nullptr, nullptr, SW_SHOWNORMAL) <= 32)
				ShellExecuteW(nullptr, L"open", L"control.exe", L"speech", nullptr, SW_SHOWNORMAL);
			return;
	}
}




/* The front video below the text at this time, the visuals go from the back to the front. */
const QuickCut::SceneVisual* QuickCut::EditorPage::FindVideoBelow(const std::vector<SceneVisual>& visuals, const TimelineItem& item) const
{
	float aspect = GetPreviewAspectRatio();
	const SceneVisual* found = nullptr;
	for (const SceneVisual& visual : visuals)
	{
		if (visual.asset == nullptr || visual.asset->info.mediaType != MediaType::Video)
			continue;

		ClipPlacement placement = GetPlacementAt(visual, timeline->GetPlayheadSeconds(), aspect);
		Point place = ToPicture(placement, aspect, item.trackX - placement.centerX, item.trackY - placement.centerY);
		if (found == nullptr || (std::fabs(place.x) <= 0.5f && std::fabs(place.y) <= 0.5f))
			found = &visual;
	}
	return found;
}

/* The frame around the object while there's no track yet. */
bool QuickCut::EditorPage::GetTrackingFrame(CanvasFrame& frame) const
{
	const TimelineItem* item = timeline->GetSelectedItem();
	bool isWanted = item != nullptr && item->HasSettings() == false && item->isTracked && item->track == nullptr && itemPanel->GetPage() == TextPage::Tracking;
	if (isWanted == false || isPlaying || previewShowsSource || clipTask != nullptr || item->IsActiveAt(timeline->GetPlayheadSeconds()) == false)
		return false;

	frame.isShown = true;
	frame.isClip = false;
	frame.isRotatable = false;
	frame.centerX = item->trackX;
	frame.centerY = item->trackY;
	frame.width = item->trackSize / GetPreviewAspectRatio();
	frame.height = item->trackSize;
	frame.rotation = 0.0f;
	return true;
}

void QuickCut::EditorPage::StartTextTracking()
{
	StopClipTask();
	const TimelineItem* item = timeline->GetSelectedItem();
	double now = timeline->GetPlayheadSeconds();
	std::vector<SceneVisual> visuals = timeline->GetScene().GetVisualsAt(now);
	const SceneVisual* visual = item != nullptr ? FindVideoBelow(visuals, *item) : nullptr;
	if (visual == nullptr)
		return;

	float aspect = GetPreviewAspectRatio();
	ClipPlacement placement = GetPlacementAt(*visual, now, aspect);
	Point place = ToPicture(placement, aspect, item->trackX - placement.centerX, item->trackY - placement.centerY);
	float x = std::max(0.0f, std::min(1.0f, place.x + 0.5f));
	float y = std::max(0.0f, std::min(1.0f, place.y + 0.5f));
	float size = std::max(0.03f, std::min(0.9f, item->trackSize / std::max(0.01f, std::fabs(placement.height))));

	clipTask = std::make_shared<ClipTask>();
	clipTask->asset = visual->asset;
	clipTask->clip = visual->id;
	clipTask->isTracking = true;
	clipTask->item = item->id;
	clipTask->markSeconds = now;
	MediaInfo info = visual->asset->info;
	double seconds = visual->ToFile(now - visual->startSeconds);
	std::shared_ptr<ClipTask> task = clipTask;
	clipTask->worker = std::thread([task, info, seconds, x, y, size]()
	{
		auto report = [&task](float progress) { task->progress = progress; };
		task->isDone = FollowObject(info, seconds, x, y, size, task->motion, task->isCanceled, report);
		task->isFinished = true;
	});
	UpdateTextPanel();
	UpdateClipFrame();
}

/* The way of the object through the file becomes one on the canvas, for the time the text is shown. */
void QuickCut::EditorPage::FinishTextTracking(const ClipTask& task)
{
	const TimelineItem* item = timeline->GetScene().FindItem(task.item);
	SceneVisual visual;
	if (item == nullptr || timeline->GetScene().GetVisual(task.clip, visual) == false)
	{
		UpdateTextPanel();
		return;
	}
	if (task.isDone == false)
	{
		UpdateTextPanel();
		UpdateClipFrame();
		ShowMessage(window, Tr(L"The video couldn't be read."), Tr(L"Tracking"), MB_OK | MB_ICONWARNING);
		return;
	}

	float aspect = GetPreviewAspectRatio();
	auto getPlace = [&](double seconds)
	{
		/* Outside of the clip the object stays where it was seen last. */
		double inside = std::max(visual.startSeconds, std::min(visual.startSeconds + visual.durationSeconds - 0.001, seconds));
		MotionSample sample = task.motion.GetSample(visual.ToFile(inside - visual.startSeconds));
		return ToCanvas(GetPlacementAt(visual, inside, aspect), aspect, sample.x - 0.5f, sample.y - 0.5f);
	};
	std::shared_ptr<MotionTrack> track = std::make_shared<MotionTrack>();
	track->step = 1.0 / 30.0;
	int count = (int)std::ceil(item->durationSeconds / track->step) + 1;
	for (int i = 0; i < count; i++)
	{
		Point place = getPlace(item->startSeconds + i * track->step);
		track->samples.push_back({ place.x, place.y, 0.0f });
	}
	Point mark = getPlace(task.markSeconds);

	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		TimelineItem* changed = scene.FindItem(task.item);
		changed->track = track;
		changed->trackStart = 0.0;
		changed->trackX = mark.x;
		changed->trackY = mark.y;
	});
	OnSceneEdited(false);
}




void QuickCut::EditorPage::StartSpeech(bool isAudition)
{
	const TimelineItem* item = timeline->GetSelectedItem();
	if (speechTask != nullptr || item == nullptr)
		return;

	auditionStream.Stop();
	speechTask = std::make_shared<SpeechTask>();
	speechTask->isAudition = isAudition;
	speechTask->item = item->id;
	speechTask->path = GetSpeechPath(isAudition);
	speechTask->text = item->text;
	SpeechSettings settings = itemPanel->GetSpeech();
	std::wstring text = isAudition ? item->text.substr(0, 80) : item->text;
	std::shared_ptr<SpeechTask> task = speechTask;
	speechTask->worker = std::thread([task, settings, text]()
	{
		task->isDone = CreateSpeech(text, settings.voice, settings.speed, settings.pitch, task->path);
		task->isFinished = true;
	});
	UpdateTextPanel();
}

/* The recording is played, or it becomes a sound below the text. */
void QuickCut::EditorPage::PollSpeechTask()
{
	if (speechTask == nullptr || speechTask->isFinished == false)
		return;

	speechTask->worker.join();
	std::shared_ptr<SpeechTask> task = speechTask;
	speechTask.reset();
	UpdateTextPanel();
	std::shared_ptr<MediaAsset> asset = std::make_shared<MediaAsset>();
	if (task->isDone == false || ImportMediaAsset(task->path, *asset) == false)
	{
		ShowMessage(window, Tr(L"This voice couldn't read the text."), Tr(L"Text to speech"), MB_OK | MB_ICONWARNING);
		return;
	}

	if (task->isAudition)
	{
		if (isPlaying)
			StopPlayback(true);
		auditionStream.Start(asset->info.path, asset->info, 0.0);
		return;
	}

	const TimelineItem* item = timeline->GetScene().FindItem(task->item);
	double start = item != nullptr ? item->startSeconds : timeline->GetPlayheadSeconds();
	SaveUndoState(L"");
	TimelineItem sound;
	sound.id = nextId++;
	sound.kind = TimelineItemKind::Sound;
	sound.text = task->text.substr(0, 40);
	std::replace(sound.text.begin(), sound.text.end(), L'\n', L' ');
	sound.asset = asset;
	sound.startSeconds = start;
	sound.durationSeconds = std::max(0.1, asset->info.durationSeconds);
	bool isLengthFitted = itemPanel->GetSpeech().isLengthFitted;
	timeline->ChangeScene([&](Scene& scene)
	{
		TimelineItem* text = scene.FindItem(task->item);
		if (text != nullptr && isLengthFitted)
		{
			/* Never into the next one on the same track. */
			double longest = sound.durationSeconds;
			for (const TimelineItem& other : scene.items)
			{
				if (other.id != text->id && other.layer == text->layer && other.IsVisual() && other.startSeconds >= text->GetEndSeconds() - 0.001)
					longest = std::min(longest, other.startSeconds - text->startSeconds);
			}
			text->durationSeconds = std::max(0.3, longest);
		}
		sound.layer = scene.FindFreeLayer(sound, 0);
		scene.items.push_back(sound);
	});
	OnSceneEdited(true);
}




/* The user's own looks behind the ones that come with the program. */
void QuickCut::EditorPage::AddPresetTiles(std::vector<LibraryTile>& tiles, const std::wstring& text, float size) const
{
	std::vector<std::wstring> presets = ProjectFile::GetTextPresets();
	for (int i = 0; i < (int)presets.size(); i++)
	{
		TimelineItem sample;
		if (ProjectFile::LoadTextPreset(presets[(size_t)i], sample) == false)
			continue;

		sample.text = text;
		sample.size = size;
		sample.textSettings.scaleX = sample.textSettings.scaleY = 100.0f;
		LibraryTile tile;
		tile.id = presetTile + i;
		tile.name = presets[(size_t)i];
		tile.paint = [sample](Graphics& graphics, const Rect& area, Color)
		{
			graphics.FillLinearGradient(area, Color::FromArgb(255, 74, 104, 116), Color::FromArgb(255, 44, 64, 74), true);
			PaintTimelineItem(*graphics.Native(), sample, area);
		};
		tiles.push_back(tile);
	}
}

void QuickCut::EditorPage::ShowTileMenu(int id, Point point)
{
	std::vector<std::wstring> presets = ProjectFile::GetTextPresets();
	if (id < presetTile || id - presetTile >= (int)presets.size())
		return;

	std::wstring name = presets[(size_t)(id - presetTile)];
	std::vector<MenuItem> menu = { MenuItem::Create(Tr(L"Delete the preset"), [this, name]()
	{
		ProjectFile::DeleteTextPreset(name);
		UpdateTabTiles();
	}) };
	MenuPopup::Open(libraryGrid, menu, point);
}

/* All subtitles get the look, and so do the ones that come later. */
void QuickCut::EditorPage::ChooseSubtitleStyle(int id)
{
	TimelineItem look;
	std::vector<std::wstring> presets = ProjectFile::GetTextPresets();
	if (id >= presetTile)
	{
		if (id - presetTile >= (int)presets.size() || ProjectFile::LoadTextPreset(presets[(size_t)(id - presetTile)], look) == false)
			return;
	}
	else
		GetSubtitleStyles()[(size_t)id].apply(look);
	subtitleLook = look;

	const Scene& scene = timeline->GetScene();
	const TimelineItem* selected = timeline->GetSelectedItem();
	bool isSubtitleSelected = selected != nullptr && selected->kind == TimelineItemKind::Subtitle;
	auto isSubtitle = [](const TimelineItem& item) { return item.kind == TimelineItemKind::Subtitle; };
	if (std::none_of(scene.items.begin(), scene.items.end(), isSubtitle))
	{
		AddSubtitle(); // There's something to look at right away.
		return;
	}

	SaveUndoState(L"");
	bool isOnlySelected = isSubtitleSelected && selected->hasOwnLook;
	timeline->ChangeScene([&, isOnlySelected](Scene& changed)
	{
		for (TimelineItem& item : changed.items)
		{
			if (item.kind == TimelineItemKind::Subtitle && (isOnlySelected ? timeline->IsSelected(item.id) : item.hasOwnLook == false))
				CopyTextLook(look, item);
		}
	});
	OnSceneEdited(false);
	if (isSubtitleSelected)
		return;

	/* The player shows one of them. */
	double now = timeline->GetPlayheadSeconds();
	const TimelineItem* closest = nullptr;
	for (const TimelineItem& item : timeline->GetScene().items)
	{
		if (isSubtitle(item) && (closest == nullptr || std::fabs(item.startSeconds - now) < std::fabs(closest->startSeconds - now)))
			closest = &item;
	}
	if (closest != nullptr && closest->IsActiveAt(now) == false)
		timeline->SetPlayheadSeconds(closest->startSeconds + closest->durationSeconds * 0.5);
}




/* The page that writes the subtitles down automatically. */
void QuickCut::EditorPage::UpdateCaptionRows()
{
	if (isBuilt == false || captionList->visible == false)
		return;
	if (subtitlePage == SubtitlePage::Translation)
	{
		UpdateTranslationRows();
		return;
	}

	bool isRunning = fileTask != nullptr;
	std::vector<PropertyRow> rows;
	auto add = [&rows](PropertyRowKind kind, const std::wstring& name) -> PropertyRow&
	{
		PropertyRow row;
		row.kind = kind;
		row.name = name;
		rows.push_back(row);
		return rows.back();
	};

	add(PropertyRowKind::Note, L"").hint = Tr(L"QuickCut listens to the video and writes the subtitles by itself. Everything happens on this computer.");
	PropertyRow& what = add(PropertyRowKind::Choice, Tr(L"What's wanted"));
	what.options = { Tr(L"What's said"), Tr(L"Only the times, without words") };
	what.selectedIndex = captionRequest.isTextWanted ? 0 : 1;
	what.isEnabled = isRunning == false;
	what.onChosen = [this](int index)
	{
		captionRequest.isTextWanted = index == 0;
		UpdateCaptionRows();
	};

	if (captionRequest.isTextWanted)
	{
		PropertyRow& language = add(PropertyRowKind::Choice, Tr(L"Spoken language"));
		for (const CaptionLanguage& known : GetCaptionLanguages())
			language.options.push_back(known.code == L"auto" ? Tr(L"Find out") : known.name);
		language.selectedIndex = captionLanguage;
		language.isEnabled = isRunning == false;
		language.onChosen = [this](int index)
		{
			captionLanguage = index;
			UpdateCaptionRows();
		};

		PropertyRow& model = add(PropertyRowKind::Choice, Tr(L"Quality"));
		for (int i = 0; i < (int)GetCaptionModels().size(); i++)
		{
			int missing = GetMissingCaptionMegabytes(i);
			model.options.push_back(Tr(GetCaptionModels()[(size_t)i].name) + (missing > 0 ? L" (" + Tr(L"download: ") + std::to_wstring(missing) + Tr(L" MB") + L")" : L""));
		}
		model.selectedIndex = captionRequest.model;
		model.isEnabled = isRunning == false;
		model.onChosen = [this](int index)
		{
			captionRequest.model = index;
			UpdateCaptionRows();
		};

		PropertyRow& length = add(PropertyRowKind::Slider, Tr(L"Letters in one subtitle"));
		PropertyNumber number;
		number.value = (float)captionRequest.longestLine;
		number.minimum = 12.0f;
		number.maximum = 90.0f;
		number.defaultValue = 42.0f;
		number.onChanged = [this](float value) { captionRequest.longestLine = (int)value; };
		length.numbers.push_back(number);
		length.isEnabled = isRunning == false;
	}

	PropertyRow& only = add(PropertyRowKind::Toggle, Tr(L"Only the selected clip"));
	only.isChecked = isCaptionForClip;
	only.isEnabled = isRunning == false;
	only.onChecked = [this](bool isOn)
	{
		isCaptionForClip = isOn;
		UpdateCaptionRows();
	};
	PropertyRow& replace = add(PropertyRowKind::Toggle, Tr(L"Replace the subtitles that are there"));
	replace.isChecked = isCaptionReplacing;
	replace.isEnabled = isRunning == false;
	replace.onChecked = [this](bool isOn)
	{
		isCaptionReplacing = isOn;
		UpdateCaptionRows();
	};

	PropertyRow& start = add(PropertyRowKind::Command, isRunning ? Tr(L"Cancel") : Tr(L"Create the subtitles"));
	start.progress = isRunning ? fileTask->progress.load() : -1.0f;
	start.onChosen = [this, isRunning](int)
	{
		if (isRunning)
			StopFileTask();
		else
			StartCaptions();
	};
	if (isRunning)
		add(PropertyRowKind::Note, L"").hint = fileTask->GetTitle();
	if (captionList->IsBusy() == false)
		captionList->SetRows(rows, false);
}

void QuickCut::EditorPage::StartCaptions()
{
	const Scene& scene = timeline->GetScene();
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	double from = 0.0;
	double to = scene.GetEndSeconds();
	if (isCaptionForClip && (clip != nullptr || (item != nullptr && item->HasSettings())))
	{
		from = clip != nullptr ? clip->startSeconds : item->startSeconds;
		to = clip != nullptr ? clip->GetEndSeconds() : item->GetEndSeconds();
	}
	else if (isCaptionForClip)
	{
		ShowError(Tr(L"Select a clip on the timeline first."), Tr(L"Subtitles"));
		return;
	}

	CaptionRequest request = captionRequest;
	request.sounds = CollectSounds(from > 0.0 || to < scene.GetEndSeconds() ? CutScene(scene, from, to) : scene, true);
	request.totalSeconds = to - from;
	request.language = GetCaptionLanguages()[(size_t)captionLanguage].code;
	if (request.sounds.empty())
	{
		ShowError(Tr(L"There's no sound that could be listened to."), Tr(L"Subtitles"));
		return;
	}

	/* Nothing is downloaded without asking. */
	int missing = request.isTextWanted ? GetMissingCaptionMegabytes(request.model) : 0;
	if (missing > 0)
	{
		std::wstring question = Tr(L"The speech recognition \"Whisper\" is needed for this. It's free and is downloaded once from github.com and huggingface.co, then it works without the internet.") + L"\n\n" + Tr(L"Size: ") + std::to_wstring(missing) + Tr(L" MB") + L"\n\n" + Tr(L"Download it now?");
		if (ShowMessage(window, question, Tr(L"Subtitles"), MB_YESNO | MB_ICONQUESTION) != IDYES)
			return;
	}

	std::shared_ptr<std::vector<Caption>> captions = std::make_shared<std::vector<Caption>>();
	std::shared_ptr<std::wstring> error = std::make_shared<std::wstring>();
	StartFileTask(Tr(L"Creating subtitles"), [=](FileTask& task)
	{
		return CreateCaptions(request, *captions, *error, task.isCanceled, [&task](const std::wstring& title, float progress)
		{
			task.SetTitle(title);
			task.progress = progress;
		});
	}, [=, this](bool isDone)
	{
		if (isDone == false || captions->empty())
			ShowError(isDone ? Tr(L"Nobody could be heard speaking.") : *error, Tr(L"Subtitles"));
		else
			AddCaptions(*captions, from, to);
	});
	UpdateCaptionRows();
}

void QuickCut::EditorPage::AddCaptions(const std::vector<Caption>& captions, double from, double to)
{
	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		/* They look like the ones that are there. */
		TimelineItem look;
		CopyTextLook(subtitleLook, look);
		look.kind = TimelineItemKind::Subtitle;
		look.size = 0.065f;
		look.centerY = 0.88f;
		int layer = 1;
		for (const TimelineItem& other : scene.items)
		{
			if (other.kind == TimelineItemKind::Subtitle && (look.id == 0 || look.hasOwnLook))
				look = other;
			if (other.IsVisual())
				layer = std::max(layer, other.layer + 1);
		}
		if (look.id != 0)
			layer = look.layer;
		look.hasOwnLook = false;
		if (isCaptionReplacing)
			scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [=](const TimelineItem& item) { return item.kind == TimelineItemKind::Subtitle && item.GetEndSeconds() > from + 0.01 && item.startSeconds < to - 0.01; }), scene.items.end());

		for (const Caption& caption : captions)
		{
			TimelineItem item = look;
			item.id = nextId++;
			item.text = caption.text;
			item.startSeconds = from + caption.startSeconds;
			item.durationSeconds = std::max(0.2, std::min(to, from + caption.endSeconds) - item.startSeconds);
			item.wordTimes.clear();
			for (const CaptionWord& word : caption.words)
				item.wordTimes.push_back({ (float)(word.startSeconds - caption.startSeconds), (float)(word.endSeconds - caption.startSeconds) });
			item.layer = scene.FindFreeLayer(item, layer);
			scene.items.push_back(item);
		}
		scene.TidyLayers();
	});
	subtitlePage = SubtitlePage::List;
	OnSceneEdited(false);
	if (activeTab == subtitleTab)
	{
		UpdateTab();
		LayoutLeftPanel();
	}
}




/* The page that translates the subtitles there are. */
void QuickCut::EditorPage::UpdateTranslationRows()
{
	bool isRunning = fileTask != nullptr;
	std::vector<PropertyRow> rows;
	auto add = [&rows](PropertyRowKind kind, const std::wstring& name) -> PropertyRow&
	{
		PropertyRow row;
		row.kind = kind;
		row.name = name;
		rows.push_back(row);
		return rows.back();
	};

	std::vector<std::wstring> sources = Translator::GetSourceLanguages();
	if (sources.empty())
	{
		add(PropertyRowKind::Note, L"").hint = Tr(L"The translator is missing. Install QuickCut again.");
		captionList->SetRows(rows, false);
		return;
	}

	std::vector<int> ids;
	std::wstring all;
	for (const Caption& caption : GetSubtitleCaptions(ids))
		all += caption.text + L' ';
	std::wstring found = Translator::FindLanguage(all);
	std::wstring from = translateFrom.empty() ? found : translateFrom;

	add(PropertyRowKind::Note, L"").hint = ids.empty() ? Tr(L"There are no subtitles yet. Create them first, then they can be translated here.") : Tr(L"Translates all subtitles on this computer, nothing is sent anywhere. Whole sentences are translated and divided again.");
	PropertyRow& source = add(PropertyRowKind::Choice, Tr(L"Translate from"));
	source.options.push_back(Tr(L"Find out") + (found.empty() ? L"" : L" (" + Translator::GetLanguageName(found) + L")"));
	source.selectedIndex = 0;
	for (size_t i = 0; i < sources.size(); i++)
	{
		source.options.push_back(Translator::GetLanguageName(sources[i]));
		if (sources[i] == translateFrom)
			source.selectedIndex = (int)i + 1;
	}
	source.isEnabled = isRunning == false;
	source.onChosen = [this, sources](int index)
	{
		translateFrom = index > 0 ? sources[(size_t)index - 1] : L"";
		UpdateCaptionRows();
	};

	std::vector<std::wstring> targets = Translator::GetTargetLanguages(from);
	if (std::find(targets.begin(), targets.end(), translateTo) == targets.end())
		translateTo = std::find(targets.begin(), targets.end(), Language::GetCode()) != targets.end() ? Language::GetCode() : targets.empty() ? L"" : from == L"en" ? L"es" : targets.front();
	if (targets.empty() == false)
	{
		PropertyRow& target = add(PropertyRowKind::Choice, Tr(L"Translate into"));
		for (size_t i = 0; i < targets.size(); i++)
		{
			target.options.push_back(Translator::GetLanguageName(targets[i]));
			if (targets[i] == translateTo)
				target.selectedIndex = (int)i;
		}
		target.isEnabled = isRunning == false;
		target.onChosen = [this, targets](int index)
		{
			translateTo = targets[(size_t)index];
			UpdateCaptionRows();
		};

		PropertyRow& below = add(PropertyRowKind::Toggle, Tr(L"Keep the original above it"));
		below.isChecked = isTranslationBelow;
		below.isEnabled = isRunning == false;
		below.onChecked = [this](bool isOn)
		{
			isTranslationBelow = isOn;
			UpdateCaptionRows();
		};
	}
	else if (ids.empty() == false)
		add(PropertyRowKind::Note, L"").hint = from.empty() ? Tr(L"The language isn't clear. Choose it above.") : Tr(L"The translator can't read this language yet. If you speak another one in the video, choose it above.");

	PropertyRow& start = add(PropertyRowKind::Command, isRunning ? Tr(L"Cancel") : Tr(L"Translate the subtitles"));
	start.progress = isRunning ? fileTask->progress.load() : -1.0f;
	start.isEnabled = isRunning || (ids.empty() == false && targets.empty() == false);
	start.onChosen = [this, isRunning](int)
	{
		if (isRunning)
			StopFileTask();
		else
			StartTranslation();
	};
	if (isRunning)
		add(PropertyRowKind::Note, L"").hint = fileTask->GetTitle();
	if (captionList->IsBusy() == false)
		captionList->SetRows(rows, false);
}

/* All subtitles from the first to the last. When two languages stand below each other, only the upper one counts. */
std::vector<QuickCut::Caption> QuickCut::EditorPage::GetSubtitleCaptions(std::vector<int>& ids) const
{
	std::vector<const TimelineItem*> items;
	for (const TimelineItem& item : timeline->GetScene().items)
	{
		if (item.kind == TimelineItemKind::Subtitle && item.text.empty() == false)
			items.push_back(&item);
	}
	std::stable_sort(items.begin(), items.end(), [](const TimelineItem* a, const TimelineItem* b) { return a->startSeconds < b->startSeconds; });

	std::wstring upper;
	std::wstring lower;
	for (const TimelineItem* item : items)
	{
		size_t line = item->text.rfind(L'\n');
		upper += item->text.substr(0, line) + L' ';
		if (line != std::wstring::npos)
			lower += item->text.substr(line + 1) + L' ';
	}
	std::wstring first = Translator::FindLanguage(upper);
	std::wstring second = Translator::FindLanguage(lower);
	bool isTwice = first.empty() == false && second.empty() == false && first != second;

	ids.clear();
	std::vector<Caption> captions;
	for (const TimelineItem* item : items)
	{
		ids.push_back(item->id);
		captions.push_back({ item->startSeconds, item->GetEndSeconds(), isTwice ? item->text.substr(0, item->text.rfind(L'\n')) : item->text, {} });
	}
	return captions;
}

void QuickCut::EditorPage::StartTranslation()
{
	std::vector<int> ids;
	std::vector<Caption> captions = GetSubtitleCaptions(ids);
	std::wstring all;
	for (const Caption& caption : captions)
		all += caption.text + L' ';
	std::wstring from = translateFrom.empty() ? Translator::FindLanguage(all) : translateFrom;
	std::wstring to = translateTo;
	bool isBelow = isTranslationBelow;

	std::shared_ptr<std::vector<Caption>> translated = std::make_shared<std::vector<Caption>>();
	std::shared_ptr<std::wstring> error = std::make_shared<std::wstring>();
	StartFileTask(Tr(L"Translating the subtitles"), [=](FileTask& task)
	{
		return Translator::Translate(captions, from, to, *translated, *error, task.isCanceled, [&task](float progress) { task.progress = progress; });
	}, [=, this](bool isDone)
	{
		if (isDone == false)
			ShowError(*error, Tr(L"Subtitles"));
		else
		{
			ApplyTranslation(ids, captions, *translated, isBelow);
			subtitlePage = SubtitlePage::List;
			if (activeTab == subtitleTab)
			{
				UpdateTab();
				LayoutLeftPanel();
			}
		}
	});
	UpdateCaptionRows();
}

/* The user may have changed something in the meantime, so every subtitle is looked for. When nothing was left for one of them, the one before it stays longer. */
void QuickCut::EditorPage::ApplyTranslation(const std::vector<int>& ids, const std::vector<Caption>& captions, const std::vector<Caption>& translated, bool isBelow)
{
	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		int lastId = 0;
		for (size_t i = 0; i < ids.size() && i < translated.size(); i++)
		{
			TimelineItem* item = scene.FindItem(ids[i]);
			if (item == nullptr)
				continue;

			if (translated[i].text.empty() && isBelow == false)
			{
				double end = item->GetEndSeconds();
				TimelineItem* last = scene.FindItem(lastId);
				if (last != nullptr && last->layer == item->layer)
					last->durationSeconds = std::max(last->durationSeconds, end - last->startSeconds);
				int id = ids[i];
				scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [id](const TimelineItem& other) { return other.id == id; }), scene.items.end());
				continue;
			}

			item->text = isBelow ? captions[i].text + (translated[i].text.empty() ? L"" : L"\n" + translated[i].text) : translated[i].text;
			item->wordTimes.clear(); // They belong to the words of the other language.
			lastId = ids[i];
		}
		scene.TidyLayers();
	});
	OnSceneEdited(false);
}
