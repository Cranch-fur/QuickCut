#include "Editor.h"
#include "MessageBox.h"

#include <algorithm>

#include "Settings.h"
#include "Cover.h"
#include "SettingsDialog.h"
#include "Templates.h"






/*
	The file of the open project: saving it by itself or by hand, earlier versions, what's left after a crash, files that were moved
	and a copy with everything the project needs.
*/
void QuickCut::EditorPage::MarkChanged()
{
	bool isFirst = isUnsaved == false;
	isUnsaved = true;
	lastEditTime = GetTickCount64();
	if (isFirst && Settings::GetSaveMode() != SaveMode::EveryChange)
		UpdateSaveLabel();
}

/*
	A moment after the last change the project is written, so nothing gets lost and nobody has to think about it.
	Whoever wants to save less often still gets a second file that's only used after a crash.
*/
void QuickCut::EditorPage::PollAutosave()
{
	ULONGLONG now = GetTickCount64();
	if (isUnsaved == false || projectPath.empty() || timeline->IsDragging() || now - lastEditTime < 1500 || now - lastSaveAttempt < 1500)
		return;

	/* After a failure not every second again. */
	if (isSaveFailed && now - lastSaveAttempt < 15000)
		return;

	SaveMode mode = Settings::GetSaveMode();
	ULONGLONG pause = mode == SaveMode::EveryMinute ? 60000 : mode == SaveMode::EveryFiveMinutes ? 300000 : 0;
	if (mode != SaveMode::ByHand && now - lastSaveTime >= pause)
	{
		SaveProject();
		return;
	}
	if (recoveredEditTime != lastEditTime)
	{
		recoveredEditTime = lastEditTime;
		ProjectFile::Save(ProjectFile::GetRecoveryPath(projectPath), CreateProjectData());
	}
}

QuickCut::ProjectData QuickCut::EditorPage::CreateProjectData()
{
	ProjectData project;
	project.name = projectName;
	project.aspect = previewAspect;
	project.cover = cover;
	project.sourcePath = projectPath;
	project.playheadSeconds = timeline->GetPlayheadSeconds();
	project.scene = timeline->GetScene();
	project.timelineIndex = activeTimeline;
	for (int i = 0; i < (int)timelines.size(); i++)
	{
		if (i == activeTimeline)
		{
			project.timelineName = timelines[(size_t)i].name;
			project.timelineId = timelines[(size_t)i].id;
		}
		else
			project.otherTimelines.push_back({ timelines[(size_t)i].name, timelines[(size_t)i].playheadSeconds, timelines[(size_t)i].scene, timelines[(size_t)i].id });
	}
	for (const EditorMediaItem& item : mediaList->GetItems())
	{
		if (item.asset != nullptr)
			project.media.push_back(item.asset);
	}
	return project;
}

/* The one from before the first change is always kept, then one every few minutes. */
void QuickCut::EditorPage::KeepVersionBeforeSaving()
{
	int minutes = Settings::GetBackupMinutes();
	ULONGLONG now = GetTickCount64();
	if (minutes == 0 || (lastVersionTime != 0 && now - lastVersionTime < (ULONGLONG)minutes * 60000))
		return;

	ProjectFile::KeepVersion(projectPath);
	lastVersionTime = now;
}

bool QuickCut::EditorPage::SaveProject()
{
	if (projectPath.empty())
		return false;

	KeepVersionBeforeSaving();
	lastSaveAttempt = GetTickCount64();
	isSaveFailed = ProjectFile::Save(projectPath, CreateProjectData()) == false;
	DWORD problem = isSaveFailed ? GetLastError() : 0;
	if (isSaveFailed == false)
	{
		isUnsaved = false;
		isSaveProblemShown = false;
		lastSaveTime = GetTickCount64();
		DeleteFileW(ProjectFile::GetRecoveryPath(projectPath).c_str());

		/* For the start screen until the project is closed and gets a real one. */
		const std::vector<EditorTimelineClip>& clips = timeline->GetScene().clips;
		std::shared_ptr<Gdiplus::Bitmap> thumbnail = clips.empty() == false && clips.front().asset != nullptr ? clips.front().asset->thumbnail : nullptr;
		if (thumbnail != nullptr && ProjectFile::HasPicture(projectPath) == false)
			ProjectFile::SavePicture(projectPath, { (int)thumbnail->GetWidth(), (int)thumbnail->GetHeight(), GetBitmapPixels(thumbnail.get()) });
		SYSTEMTIME time = {};
		GetLocalTime(&time);
		wchar_t text[16] = {};
		swprintf(text, 16, L"%02d:%02d:%02d", (int)time.wHour, (int)time.wMinute, (int)time.wSecond);
		saveTime = text;
	}
	UpdateSaveLabel();
	if (isSaveFailed && isSaveProblemShown == false)
	{
		/* Once and not every few seconds, the mark in the top bar stays. */
		isSaveProblemShown = true;
		std::wstring reason = problem == ERROR_DISK_FULL || problem == ERROR_HANDLE_DISK_FULL ? Tr(L"The disk is full.") : problem == ERROR_ACCESS_DENIED || problem == ERROR_WRITE_PROTECT ? Tr(L"QuickCut isn't allowed to write there.") : Tr(L"Check whether the folder can still be reached.");
		ShowError(Tr(L"The project couldn't be saved") + L":\n" + projectPath + L"\n\n" + reason + L"\n" + Tr(L"The last saved version is still there. QuickCut keeps trying."), Tr(L"Save now"));
	}
	return isSaveFailed == false;
}

void QuickCut::EditorPage::UpdateSaveLabel()
{
	if (isSaveFailed)
		saveLabel->text = Tr(L"The project couldn't be saved");
	else if (agentChangeTime != 0)
		saveLabel->text = Tr(L"Changed by an AI agent");
	else if (isUnsaved && Settings::GetSaveMode() != SaveMode::EveryChange)
		saveLabel->text = Tr(L"Not saved yet");
	else
		saveLabel->text = saveTime.empty() ? L"" : Tr(L"Saved: ") + saveTime;
	saveIcon->visible = saveLabel->text.empty() == false;
	saveIcon->isProblem = isSaveFailed;
	if (isBuilt && isFullscreen == false)
		LayoutTopBar();
	saveIcon->Invalidate();
	saveLabel->Invalidate();
}

/* Before the editor is left: writes what's still open and the picture for the start screen. A project nobody did anything with isn't kept. */
bool QuickCut::EditorPage::IsExportRunning() const
{
	return this->exportJob != nullptr || this->exportProgressPopup != nullptr;
}

bool QuickCut::EditorPage::CloseProject()
{
	if (this->IsExportRunning())
		return false;
	if (projectPath.empty())
		return true;

	if (isPlaying)
		StopPlayback(false);
	StopRecording();
	const Scene& scene = timeline->GetScene();
	bool isEmpty = timelines.size() < 2 && scene.clips.empty() && scene.items.empty() && mediaList->GetItems().empty();
	if (isEmpty && isNewProject)
	{
		ProjectFile::Delete(projectPath);
		projectPath.clear();
		isUnsaved = false;
		return true;
	}

	bool isWanted = true;
	if (isUnsaved && Settings::GetSaveMode() == SaveMode::ByHand)
	{
		int answer = ShowMessage(window, Tr(L"Save the changes?") + L"\n\n" + projectName, L"QuickCut", MB_YESNOCANCEL | MB_ICONQUESTION);
		if (answer == IDCANCEL)
			return false;
		isWanted = answer == IDYES;
	}
	if (isWanted && isUnsaved)
	{
		isSaveProblemShown = true;
		if (SaveProject() == false && ShowMessage(window, Tr(L"The project couldn't be saved") + L":\n" + projectPath + L"\n\n" + Tr(L"Close it anyway? The last changes will be lost."), L"QuickCut", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
			return false;
	}

	MediaDecodedFrame frame;
	if (isWanted && cover.isChosen == false && RenderTimelineFrame(std::min(1.0, scene.GetEndSeconds() * 0.25), 480, 270, frame))
		ProjectFile::SavePicture(projectPath, frame);
	DeleteFileW(ProjectFile::GetRecoveryPath(projectPath).c_str());
	projectPath.clear();
	isUnsaved = false;
	return true;
}




/* Whoever moved the videos only has to show the folder, everything below it is searched for files with the same names. */
void QuickCut::EditorPage::AskAboutMissingFiles(ProjectData& project)
{
	HWND owner = window != nullptr ? window->GetHandle() : nullptr;
	std::wstring path = projectPath;
	while (project.missingFiles.empty() == false && owner != nullptr)
	{
		std::wstring text = Tr(L"These files weren't found:") + L"\n";
		for (size_t i = 0; i < project.missingFiles.size() && i < 12; i++)
			text += L"\n" + project.missingFiles[i];
		if (project.missingFiles.size() > 12)
			text += L"\n...";
		text += L"\n\n" + Tr(L"Look for them in another folder? Otherwise their clips stay on the timeline and come back when the files are at their old place.");
		if (ShowMessage(window, text, Tr(L"Missing files"), MB_YESNO | MB_ICONWARNING) != IDYES)
			return;

		std::wstring folder = ChooseFolder(owner, Tr(L"The folder with the files"));
		if (folder.empty())
			return;

		HCURSOR previous = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
		ProjectData found;
		size_t before = project.missingFiles.size();
		if (ProjectFile::Load(path, found, folder) && found.missingFiles.size() < before)
		{
			project = found;
			isUnsaved = true; // With the new places.
		}
		SetCursor(previous);
	}
}

bool QuickCut::EditorPage::OpenProject(const std::wstring& path, bool isNew)
{
	HWND owner = window != nullptr ? window->GetHandle() : nullptr;
	std::wstring source = path;
	bool isRecovered = false;
	if (ProjectFile::HasRecovery(path) && owner != nullptr)
	{
		isRecovered = ShowMessage(window, Tr(L"QuickCut wasn't closed properly the last time. Go on with the changes that weren't saved?"), L"QuickCut", MB_YESNO | MB_ICONQUESTION) == IDYES;
		if (isRecovered)
			source = ProjectFile::GetRecoveryPath(path);
	}

	ProjectData project;
	if (ProjectFile::Load(source, project) == false && (isRecovered == false || ProjectFile::Load(path, project) == false))
	{
		/* A damaged file: perhaps the last version before it is fine. */
		std::vector<ProjectVersion> versions = ProjectFile::GetVersions(path);
		if (versions.empty() || owner == nullptr)
			return false;
		std::wstring text = Tr(L"This project is damaged. Open the version from this time instead?") + L"\n\n" + versions.front().date;
		if (ShowMessage(window, text, L"QuickCut", MB_YESNO | MB_ICONWARNING) != IDYES || ProjectFile::Load(versions.front().path, project) == false)
			return false;
		isRecovered = true;
	}

	SetProject(project.name);
	projectPath = path;
	isNewProject = isNew;
	isUnsaved = false;
	AskAboutMissingFiles(project);
	bool isChanged = isUnsaved || isRecovered;
	detailsPanel->SetProjectPath(path);
	previewAspect = std::max(0, std::min(10, project.aspect));
	cover = project.cover;
	coverPicture = cover.isChosen ? ProjectFile::LoadCover(path) : nullptr;
	timeline->SetCover(coverPicture);
	std::vector<EditorMediaItem> items;
	for (const std::shared_ptr<MediaAsset>& asset : project.media)
		items.push_back(CreateMediaItem(asset));
	mediaList->SetItems(items);
	SetTimelines(project);
	timeline->SetScene(project.scene, false);
	timeline->Fit();
	timeline->SetPlayheadSeconds((float)project.playheadSeconds);
	OnSceneEdited(true);
	UpdatePreviewScaling();
	isUnsaved = isChanged;
	lastVersionTime = 0;
	lastSaveTime = GetTickCount64();
	UpdateSaveLabel();
	return true;
}




/* From then on the new file is the open project, the old one stays as it was saved. */
void QuickCut::EditorPage::SaveProjectAs()
{
	if (projectPath.empty())
		return;

	HWND owner = window != nullptr ? window->GetHandle() : nullptr;
	std::wstring suggested = ProjectFile::CreatePath(projectName);
	std::vector<wchar_t> file(4096, L'\0');
	std::copy(suggested.begin(), suggested.end(), file.begin());
	std::wstring filter = Tr(L"QuickCut projects") + std::wstring(1, L'\0') + L"*.qcproj" + std::wstring(2, L'\0');
	OPENFILENAMEW dialog = {};
	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = owner;
	dialog.lpstrFilter = filter.c_str();
	dialog.lpstrFile = file.data();
	dialog.nMaxFile = (DWORD)file.size();
	dialog.lpstrDefExt = L"qcproj";
	dialog.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	if (GetSaveFileNameW(&dialog) == FALSE)
		return;

	std::wstring target = file.data();
	if (_wcsicmp(target.c_str(), projectPath.c_str()) == 0)
	{
		SaveProject();
		return;
	}

	std::wstring name = target.substr(target.find_last_of(L"\\/") + 1);
	name = name.substr(0, name.find_last_of(L'.'));
	ProjectData project = CreateProjectData();
	project.name = name;
	if (ProjectFile::Save(target, project) == false)
	{
		ShowError(Tr(L"The project couldn't be saved") + L":\n" + target, Tr(L"Save as..."));
		return;
	}

	/* What wasn't saved yet belongs to the new one, unless the old one is saved by itself. */
	if (isUnsaved && Settings::GetSaveMode() != SaveMode::ByHand)
		SaveProject();
	DeleteFileW(ProjectFile::GetRecoveryPath(projectPath).c_str());
	projectPath = target;
	if (coverPicture != nullptr)
		SetCover(cover, coverPicture);
	isNewProject = false;
	lastVersionTime = 0;
	if (_wcsicmp(target.substr(0, target.find_last_of(L"\\/") + 1).c_str(), ProjectFile::GetFolder().c_str()) != 0)
		Settings::AddOtherProject(target);
	detailsPanel->SetProjectPath(target);
	RenameProject(name);
	SaveProject();
}

void QuickCut::EditorPage::ShowVersions()
{
	std::vector<MenuItem> menu;
	for (const ProjectVersion& version : ProjectFile::GetVersions(projectPath))
	{
		if (menu.size() >= 16)
			break;
		std::wstring file = version.path;
		menu.push_back(MenuItem::Create(version.date + L"   " + GetMediaDurationLabel(version.durationSeconds), [this, file, date = version.date]()
		{
			std::wstring path = projectPath;
			std::wstring text = Tr(L"Go back to this version? The project as it is now is kept as a version too.") + L"\n\n" + date;
			if (ShowMessage(window, text, Tr(L"Earlier versions"), MB_YESNO | MB_ICONQUESTION) != IDYES || (isUnsaved && SaveProject() == false))
				return;
			if (ProjectFile::RestoreVersion(path, file) == false || OpenProject(path, false) == false)
				ShowError(Tr(L"This version couldn't be opened."), Tr(L"Earlier versions"));
		}));
	}
	if (menu.empty())
	{
		menu.push_back(MenuItem::Create(Tr(L"There are no earlier versions yet")));
		menu.back().enabled = false;
	}
	MenuPopup::Open(menuButton, menu, menuButton->LocalToWindow(Point(0.0f, menuButton->Height() + 4.0f)));
}

/* For another computer or an archive. The copying runs beside the work. */
void QuickCut::EditorPage::PackProject()
{
	HWND owner = window != nullptr ? window->GetHandle() : nullptr;
	std::wstring folder = ChooseFolder(owner, Tr(L"Where should the copy of the project go?"));
	if (folder.empty())
		return;

	ProjectData project = CreateProjectData();
	std::shared_ptr<std::wstring> result = std::make_shared<std::wstring>();
	StartFileTask(Tr(L"Copying the files of the project..."), [project, folder, result](FileTask& task)
	{
		*result = ProjectFile::Pack(project, folder, task.isCanceled, [&task](float progress) { task.progress = progress; });
		return result->empty() == false;
	}, [this, result](bool isDone)
	{
		if (isDone)
			ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + *result + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
		else
			ShowError(Tr(L"The copy couldn't be made. Perhaps there isn't enough room on the disk."), Tr(L"Pack the project with its files..."));
	});
}

void QuickCut::EditorPage::SaveAsTemplate()
{
	std::unique_ptr<SaveTemplateDialog> dialog = std::make_unique<SaveTemplateDialog>(projectName, GetTemplateClips(timeline->GetScene()));
	dialog->onAccepted = [this](const std::wstring& name, const std::vector<int>& places)
	{
		ProjectData project = CreateProjectData();
		std::shared_ptr<MediaDecodedFrame> picture = std::make_shared<MediaDecodedFrame>();
		RenderTimelineFrame(std::min(1.0, timeline->GetTotalSeconds() * 0.1), 640, 360, *picture);
		StartFileTask(Tr(L"Saving the template..."), [project, name, places, picture](FileTask& task)
		{
			return SaveTemplate(project, name, places, *picture, task.isCanceled, [&task](float progress) { task.progress = progress; });
		}, [this](bool isDone)
		{
			if (isDone)
				ShowMessage(window, Tr(L"The template is saved. You'll find it on the start screen under From a template."), Tr(L"Save as a template"), MB_OK | MB_ICONINFORMATION);
			else
				ShowError(Tr(L"The template couldn't be saved. Perhaps there isn't enough room on the disk."), Tr(L"Save as a template"));
		});
	};
	OpenInMiddle(window, std::move(dialog));
}

void QuickCut::EditorPage::ShowSettings()
{
	SettingsDialog::Open(window);
}

/* The projects were moved into another folder, the open one with them. */
void QuickCut::EditorPage::OnProjectsMoved(const std::wstring& from, const std::wstring& to)
{
	if (projectPath.size() <= from.size() || _wcsnicmp(projectPath.c_str(), from.c_str(), from.size()) != 0 || GetFileAttributesW(projectPath.c_str()) != INVALID_FILE_ATTRIBUTES)
		return;

	projectPath = to + projectPath.substr(from.size());
	detailsPanel->SetProjectPath(projectPath);
	MarkChanged();
}




/* The pencil in front of the main track. */
void QuickCut::EditorPage::ShowCoverDialog()
{
	if (window == nullptr || projectPath.empty())
		return;

	if (isPlaying)
		StopPlayback(true);
	CoverSource source;
	source.durationSeconds = timeline->GetScene().GetEndSeconds();
	GetCanvasSize(1920, 1080, source.width, source.height);
	source.render = [this](double seconds, int maxWidth, int maxHeight) -> std::shared_ptr<Gdiplus::Bitmap>
	{
		/* The canvas swaps the sides of an upright video itself. */
		MediaDecodedFrame frame;
		if (RenderTimelineFrame(seconds, std::max(maxWidth, maxHeight), std::min(maxWidth, maxHeight), frame) == false || frame.pixels.empty())
			return nullptr;
		return CreateMediaBitmap(frame.width, frame.height, frame.pixels);
	};
	source.getQuickPicture = [this](double seconds) -> std::shared_ptr<Gdiplus::Bitmap>
	{
		/* The main track first, what lies on it is often only a part of the picture. */
		const Scene& scene = timeline->GetScene();
		std::vector<SceneVisual> visuals = scene.GetVisualsAt(seconds);
		std::stable_partition(visuals.begin(), visuals.end(), [&scene](const SceneVisual& visual) { return scene.FindClip(visual.id) < 0; });
		for (auto visual = visuals.rbegin(); visual != visuals.rend(); visual++)
		{
			if (visual->asset == nullptr || visual->asset->thumbnail == nullptr)
				continue;
			std::shared_ptr<MediaFilmstrip> frames = visual->asset->filmstrip;
			if (frames == nullptr || frames->isReady == false || frames->frames.empty())
				return visual->asset->thumbnail;
			double place = visual->ToFile(seconds - visual->startSeconds) / std::max(0.001, frames->step);
			return frames->frames[(size_t)std::max(0, std::min((int)frames->frames.size() - 1, (int)place))];
		}
		return nullptr;
	};

	ProjectCover start = cover;
	if (start.isChosen == false)
		start.seconds = timeline->GetPlayheadSeconds();
	std::unique_ptr<CoverDialog> dialog = std::make_unique<CoverDialog>(start, source, window->GetLogicalSize());
	dialog->onSaved = [this](const ProjectCover& chosen, std::shared_ptr<Gdiplus::Bitmap> picture)
	{
		SetCover(chosen, picture);
		MarkChanged();
	};
	dialog->onRemoved = [this]()
	{
		SetCover(ProjectCover(), nullptr);
		MarkChanged();
	};
	OpenInMiddle(window, std::move(dialog));
}

/* The start screen shows it instead of the picture that's taken from the video. */
void QuickCut::EditorPage::SetCover(const ProjectCover& newCover, std::shared_ptr<Gdiplus::Bitmap> picture)
{
	cover = newCover;
	coverPicture = std::move(picture);
	timeline->SetCover(coverPicture);
	if (projectPath.empty())
		return;
	if (coverPicture == nullptr)
	{
		ProjectFile::DeleteCover(projectPath);
		return;
	}

	ProjectFile::SaveCover(projectPath, { (int)coverPicture->GetWidth(), (int)coverPicture->GetHeight(), GetBitmapPixels(coverPicture.get()) });
	float scale = std::min(1.0f, 480.0f / std::max(1u, std::max(coverPicture->GetWidth(), coverPicture->GetHeight())));
	Gdiplus::Bitmap reduced(std::max(1, (int)(coverPicture->GetWidth() * scale)), std::max(1, (int)(coverPicture->GetHeight() * scale)), PixelFormat32bppARGB);
	{
		Gdiplus::Graphics graphics(&reduced);
		graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
		graphics.DrawImage(coverPicture.get(), 0, 0, (INT)reduced.GetWidth(), (INT)reduced.GetHeight());
	}
	ProjectFile::SavePicture(projectPath, { (int)reduced.GetWidth(), (int)reduced.GetHeight(), GetBitmapPixels(&reduced) });
}

/* For the websites the video is uploaded to. */
void QuickCut::EditorPage::SaveCoverBeside(const std::wstring& videoPath)
{
	if (cover.isChosen == false || cover.isExported == false || coverPicture == nullptr)
		return;

	MediaDecodedFrame frame;
	frame.width = (int)coverPicture->GetWidth();
	frame.height = (int)coverPicture->GetHeight();
	frame.pixels = GetBitmapPixels(coverPicture.get());
	SaveMediaFrameToJpeg(frame, videoPath.substr(0, videoPath.find_last_of(L'.')) + L" - cover.jpg");
}
