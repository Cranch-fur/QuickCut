#include "Editor.h"
#include "MessageBox.h"

#include <atomic>
#include <thread>

#include "Settings.h"






/*
	The editor page itself: its top bar, the arrangement of the panels, the media list and opening projects.
	The schemes of the layout decide which panel gets the whole height of the window.
*/
void QuickCut::EditorPage::SetProject(const std::wstring& name)
{
	projectName = name.empty() ? Tr(L"Untitled project") : name;
	projectPath.clear();
	isUnsaved = false;
	isSaveFailed = false;
	saveTime.clear();
	StopSourceAnimation();
	StopClipTask();
	StopFileTask();
	timeline->SetRange(-1.0, -1.0);
	StopStreams();
	StopAudition();
	isPlaying = false;
	previewShowsSource = false;
	previewSourceItem = -1;
	previewPending = false;
	previewZoom = 1.0f;
	previewPanX = 0.0f;
	previewPanY = 0.0f;
	previewAspect = 0;
	shortsPlatform = 0;
	nextId = 1;
	timelines.assign(1, { Tr(L"Timeline") + L" 1", Scene(), 0.0, {}, {} });
	activeTimeline = 0;
	undoStates.clear();
	redoStates.clear();
	sceneRenderer.Forget();
	sceneRenderer.isOnCard = true;
	GraphicsCard::Prepare();

	projectTitle->SetProjectName(projectName);
	detailsPanel->SetProjectName(projectName);
	detailsPanel->SetProjectPath(L"");
	playButton->SetGlyph(EditorGlyph::Play);
	mediaList->SetItems({});
	timeline->SetScene(Scene(), false);
	timeline->Reset();
	timeline->SetPlayheadSeconds(0.0);
	OnSelectionChanged();
	ApplyTab(0);
	OnSceneEdited(false);
	UpdateAccelerationDetails();
	UpdatePreviewScaling();
	UpdateSaveLabel();
	isUnsaved = false;
	Invalidate();
}

QuickCut::EditorMediaItem QuickCut::EditorPage::CreateMediaItem(const std::shared_ptr<MediaAsset>& asset)
{
	const MediaInfo& info = asset->info;
	EditorMediaItem item;
	item.name = info.fileName;
	item.kind = info.mediaType == MediaType::Audio ? 1 : info.mediaType == MediaType::Image ? 2 : 0;
	if (info.mediaType != MediaType::Image || info.isAnimated)
		item.duration = GetMediaDurationLabel(GetMediaTimelineDuration(info));
	item.seed = 20 + ++importCount * 3;
	item.asset = asset;
	PrepareAsset(asset);
	return item;
}

/* The small pictures for the timeline are made in the background. */
void QuickCut::EditorPage::PrepareAsset(const std::shared_ptr<MediaAsset>& asset)
{
	proxyFiles.Prepare(*asset);
	if (asset->info.mediaType != MediaType::Video || asset->filmstrip != nullptr || asset->thumbnail == nullptr)
		return;

	asset->filmstrip = std::make_shared<MediaFilmstrip>();
	frameLoader.AddFilmstrip(*asset);
}

int QuickCut::EditorPage::ImportMediaFiles(const std::vector<std::wstring>& paths, std::wstring* problems)
{
	if (paths.empty())
		return 0;

	if (IsMediaBackendAvailable() == false)
	{
		std::wstring message = Tr(L"The built-in FFmpeg wasn't found. Reinstall QuickCut or put ffmpeg.exe and ffprobe.exe into the ffmpeg folder next to QuickCut.exe.");
		if (problems != nullptr)
			*problems = message;
		else if (window != nullptr)
			ShowMessage(window, message, Tr(L"Import media"), MB_OK | MB_ICONWARNING);
		return 0;
	}

	/* A few files at once, most of the time goes into starting FFmpeg for each of them. */
	std::vector<std::shared_ptr<MediaAsset>> assets(paths.size());
	std::vector<std::wstring> errors(paths.size());
	std::atomic<size_t> next{ 0 };
	std::vector<std::thread> threads;
	for (size_t i = 0; i < std::min((size_t)4, paths.size()); i++)
	{
		threads.emplace_back([&]()
		{
			for (size_t index = next++; index < paths.size(); index = next++)
			{
				std::shared_ptr<MediaAsset> asset = std::make_shared<MediaAsset>();
				std::wstring path = ConvertPictureFile(paths[index], errors[index]);
				if (path.empty() == false && ImportMediaAsset(path, *asset, &errors[index]))
					assets[index] = asset;
			}
		});
	}
	for (std::thread& thread : threads)
		thread.join();

	int imported = 0;
	std::wstring found;
	for (size_t i = 0; i < paths.size(); i++)
	{
		if (assets[i] == nullptr)
		{
			found += paths[i] + L"\n  " + (errors[i].empty() ? Tr(L"import error") : errors[i]) + L"\n\n";
			continue;
		}
		mediaList->AddItem(CreateMediaItem(assets[i]));
		imported++;
	}
	if (imported > 0)
		MarkChanged();
	if (problems != nullptr)
		*problems = found;
	else if (found.empty() == false && window != nullptr)
		ShowMessage(window, Tr(L"Couldn't import:\n\n") + found, Tr(L"Import media"), MB_OK | MB_ICONWARNING);
	return imported;
}

/* The first media file of what's dragged from the Explorer, also when a folder is among it. */
namespace
{
	std::wstring GetNameOfPath(const std::wstring& path)
	{
		size_t separator = path.find_last_of(L"\\/");
		return separator == std::wstring::npos ? path : path.substr(separator + 1);
	}

	std::wstring FindFirstDraggedMedia(const std::vector<std::wstring>& paths)
	{
		for (const std::wstring& path : paths)
		{
			if (QuickCut::IsSupportedMediaExtension(path))
				return path;
			DWORD attributes = GetFileAttributesW(path.c_str());
			if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
				continue;

			WIN32_FIND_DATAW found = {};
			HANDLE search = FindFirstFileW((path + L"\\*").c_str(), &found);
			while (search != INVALID_HANDLE_VALUE)
			{
				if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 && QuickCut::IsSupportedMediaExtension(found.cFileName))
				{
					FindClose(search);
					return path + L"\\" + found.cFileName;
				}
				if (FindNextFileW(search, &found) == FALSE)
				{
					FindClose(search);
					break;
				}
			}
		}
		return L"";
	}
}

/* Files from the Explorer are dragged over the window: the timeline shows where the first one would go before the button is released. */
void QuickCut::EditorPage::DragFilesOver(const std::vector<std::wstring>& paths, Point point)
{
	if (isBuilt == false || visible == false || timeline == nullptr)
	{
		DragFilesLeft();
		return;
	}

	std::wstring path = FindFirstDraggedMedia(paths);
	if (path.empty())
	{
		DragFilesLeft();
		return;
	}

	if (path != draggedFilePath)
	{
		draggedFilePath = path;
		draggedFileName = GetNameOfPath(path);
		draggedFileDuration = 5.0;
		draggedFileIsSound = false;

		/* A file that's already in the media list knows its length; a new one is probed once, while it's dragged. */
		bool isKnown = false;
		for (const EditorMediaItem& item : mediaList->GetItems())
		{
			if (item.asset == nullptr || _wcsicmp(item.asset->info.path.c_str(), path.c_str()) != 0)
				continue;
			draggedFileName = item.name;
			draggedFileDuration = GetMediaTimelineDuration(item.asset->info);
			draggedFileIsSound = item.asset->info.mediaType == MediaType::Audio;
			isKnown = true;
			break;
		}
		if (isKnown == false)
		{
			MediaInfo info;
			if (ProbeMediaFile(path, info, nullptr))
			{
				if (info.fileName.empty() == false)
					draggedFileName = info.fileName;
				draggedFileDuration = GetMediaTimelineDuration(info);
				draggedFileIsSound = info.mediaType == MediaType::Audio;
			}
			else
				draggedFileIsSound = GetMediaTypeForPath(path) == MediaType::Audio;
		}
	}

	timeline->ShowMediaDrop(timeline->WindowToLocal(point), draggedFileName, draggedFileDuration, draggedFileIsSound);
}

void QuickCut::EditorPage::DragFilesLeft()
{
	draggedFilePath.clear();
	draggedFileName.clear();
	draggedFileDuration = 0.0;
	draggedFileIsSound = false;
	if (timeline != nullptr)
		timeline->CancelMediaDrop();
}

/* Files from the Explorer: dropped on the timeline they go there right away, everywhere else they're only imported. */
void QuickCut::EditorPage::DropFiles(const std::vector<std::wstring>& paths, Point point)
{
	std::vector<std::wstring> files;
	for (const std::wstring& path : paths)
	{
		DWORD attributes = GetFileAttributesW(path.c_str());
		if (IsSupportedMediaExtension(path))
			files.push_back(path);
		else if (IsSubtitleFile(path))
			ImportSubtitleFile(path);
		else if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
		{
			/* Everything QuickCut can read in the folder, but not in the ones below it. */
			WIN32_FIND_DATAW found = {};
			HANDLE search = FindFirstFileW((path + L"\\*").c_str(), &found);
			while (search != INVALID_HANDLE_VALUE)
			{
				if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 && QuickCut::IsSupportedMediaExtension(found.cFileName))
					files.push_back(path + L"\\" + found.cFileName);
				if (FindNextFileW(search, &found) == FALSE)
				{
					FindClose(search);
					break;
				}
			}
		}
	}

	int before = GetMediaCount();
	int count = ImportMediaFiles(files);
	bool isOnTimeline = timeline->GetLocalBounds().Contains(timeline->WindowToLocal(point));
	for (int i = 0; i < count && isOnTimeline; i++)
	{
		if (i == 0)
		{
			DragMedia(before, point, true);
			continue;
		}
		AddMediaToTimeline(before + i);
	}
	if (count > 0 && isOnTimeline == false)
		ApplyTab(0);
	DragFilesLeft();
}

QuickCut::EditorTimelineClip QuickCut::EditorPage::CreateClip(const EditorMediaItem& item)
{
	EditorTimelineClip clip;
	clip.name = item.name;
	clip.asset = item.asset;
	clip.durationSeconds = clip.sourceSeconds = GetMediaTimelineDuration(item.asset->info);
	return clip;
}

/* A double click or the plus: videos and pictures go to the end of the main track, sounds to the playhead on a track of their own. */
void QuickCut::EditorPage::AddMediaToTimeline(int itemIndex)
{
	const EditorMediaItem* item = mediaList->GetItem(itemIndex);
	if (item == nullptr || item->asset == nullptr)
		return;

	if (isPlaying)
		StopPlayback(false);
	StopSourceAnimation();
	LeaveSourcePreview();
	if (item->asset->info.mediaType == MediaType::Audio)
	{
		AddSound(item->name, item->asset);
		return;
	}

	SaveUndoState(L"");
	EditorTimelineClip clip = CreateClip(*item);
	clip.id = nextId++;
	clip.startSeconds = timeline->GetScene().GetClipsEnd();
	InsertClip(clip, (int)timeline->GetScene().clips.size());

	/* Its settings open right away, like those of a new text. */
	timeline->Select(clip.id);
	timeline->SetPlayheadSeconds(clip.startSeconds);
	timeline->ShowPlayhead();
	OnSceneEdited(true);
}

void QuickCut::EditorPage::DragMedia(int itemIndex, Point point, bool isDropped)
{
	const EditorMediaItem* item = mediaList->GetItem(itemIndex);
	if (item == nullptr || item->asset == nullptr)
		return;

	bool isSound = item->asset->info.mediaType == MediaType::Audio;
	bool isOver = timeline->ShowMediaDrop(timeline->WindowToLocal(point), item->name, GetMediaTimelineDuration(item->asset->info), isSound);
	if (isDropped == false || isOver == false)
		return;

	if (isPlaying)
		StopPlayback(false);
	LeaveSourcePreview();
	timeline->DropMedia(CreateClip(*item), nextId++);
}

/* A transition from the list is pulled to a cut of the main track. */
void QuickCut::EditorPage::DragTransitionTile(int transitionId, Point point, bool isDropped)
{
	LookTransition transition = (LookTransition)transitionId;
	bool isOver = timeline->ShowTransitionDrop(timeline->WindowToLocal(point), transition, Tr(GetLookTransitionName(transition)));
	if (isDropped == false)
		return;

	if (isOver == false)
	{
		timeline->CancelTransitionDrop();
		return;
	}
	if (isPlaying)
		StopPlayback(false);
	LeaveSourcePreview();
	timeline->DropTransition(transition);
}

void QuickCut::EditorPage::SeekTo(float seconds)
{
	LeaveSourcePreview();
	timeline->SetPlayheadSeconds(seconds);
	SchedulePreview(timeline->GetPlayheadSeconds());
	UpdateTimecode(timeline->GetPlayheadSeconds());
	Invalidate();
}

/* The player shows the file by itself. */
void QuickCut::EditorPage::OnMediaSelectionChanged(int itemIndex)
{
	if (isBuilt == false)
		return;

	StopSourceAnimation();
	if (isPlaying)
		StopPlayback(false);
	const EditorMediaItem* item = mediaList->GetItem(itemIndex);
	if (item == nullptr || item->asset == nullptr)
	{
		LeaveSourcePreview();
		return;
	}

	timeline->Select(0);
	previewShowsSource = true;
	previewSourceItem = itemIndex;
	previewSourceSeconds = 0.0f;
	previewPending = false;
	UpdateItemViews();
	const MediaInfo& info = item->asset->info;
	detailsPanel->SetColorSpace(GetMediaColorSpaceLabel(info.colorSpace));
	detailsPanel->SetTimelineFormat(GetMediaAspectRatioLabel(info), GetMediaResolutionLabel(info), GetMediaFrameRateLabel(info));
	UpdatePreviewScaling();
	PreviewSourceFrame();

	/* Animated GIF, APNG and WebP play right away. */
	if (info.mediaType == MediaType::Image && info.isAnimated)
	{
		int width = 0;
		int height = 0;
		GetSourceSize(width, height);
		sourceAnimating = frameStream.Start(info.path, info, 0.0, width, height, 15);
		sourceAnimStartClock = GetTickCount64();
		sourceStreamClock = sourceAnimStartClock;
	}
	UpdateTimecode(0.0f);
}

void QuickCut::EditorPage::PreviewSourceFrame()
{
	const EditorMediaItem* item = mediaList->GetItem(previewSourceItem);
	if (item == nullptr || item->asset == nullptr)
		return;

	int width = 0;
	int height = 0;
	GetSourceSize(width, height);
	sourceWidth = width;
	sourceHeight = height;
	const MediaInfo& info = item->asset->info;
	sourceRequest.clear();
	if (info.mediaType == MediaType::Audio)
	{
		MediaDecodedFrame frame;
		if (BuildAudioPreviewFrame(info, item->asset->waveform, previewSourceSeconds, std::min(width, 960), std::min(height, 540), frame))
			ApplyPreviewFrame(frame);
		return;
	}

	/* The window goes on working until the picture is there. */
	FrameRequest request;
	request.info = info;
	request.seconds = previewSourceSeconds;
	request.maxWidth = width;
	request.maxHeight = height;
	request.key = L"source|" + info.path + L"|" + std::to_wstring(previewSourceSeconds) + L"|" + std::to_wstring(width) + L"x" + std::to_wstring(height);
	sourceRequest = request.key;
	frameLoader.Request({ request });
}

void QuickCut::EditorPage::PollSourceFrame()
{
	if (previewShowsSource == false)
		return;

	/* In a player of another size it's needed again. */
	int width = 0;
	int height = 0;
	GetSourceSize(width, height);
	if (width != sourceWidth || height != sourceHeight)
		PreviewSourceFrame();
	if (sourceRequest.empty())
		return;

	std::shared_ptr<const MediaDecodedFrame> frame = frameLoader.Find(sourceRequest);
	if (frame == nullptr)
		return;

	sourceRequest.clear();
	if (frame->width > 0)
		ApplyPreviewFrame(*frame);
}

bool QuickCut::EditorPage::GetCurrentPreviewFrame(int maxWidth, int maxHeight, MediaDecodedFrame& frame)
{
	const EditorMediaItem* item = previewShowsSource ? mediaList->GetItem(previewSourceItem) : nullptr;
	if (item == nullptr || item->asset == nullptr)
		return RenderTimelineFrame(timeline->GetPlayheadSeconds(), maxWidth, maxHeight, frame);

	const MediaInfo& info = item->asset->info;
	if (info.mediaType == MediaType::Audio)
		return BuildAudioPreviewFrame(info, item->asset->waveform, previewSourceSeconds, std::min(maxWidth, 1280), std::min(maxHeight, 720), frame);
	return DecodeMediaFrame(info.path, info, previewSourceSeconds, maxWidth, maxHeight, frame);
}

/* The player goes back from a file of the media list to the timeline, whose picture can have another shape. */
void QuickCut::EditorPage::LeaveSourcePreview()
{
	if (previewShowsSource == false)
		return;

	StopSourceAnimation();
	previewShowsSource = false;
	previewSourceItem = -1;
	UpdateDetailsFromTimeline();
	UpdatePreviewScaling();
	UpdateItemViews();
	SchedulePreview(timeline->GetPlayheadSeconds());
}

void QuickCut::EditorPage::UpdateDetailsFromTimeline()
{
	const std::vector<EditorTimelineClip>& clips = timeline->GetScene().clips;
	detailsPanel->SetDuration(timeline->GetTotalSeconds());
	if (clips.empty() || clips.front().asset == nullptr)
	{
		detailsPanel->SetColorSpace(L"Rec. 709 SDR");
		detailsPanel->SetTimelineFormat(GetPreviewAspectLabel(), Tr(L"Adapted"), Tr(L"30.00 fps"));
		return;
	}

	const MediaInfo& info = clips.front().asset->info;
	detailsPanel->SetColorSpace(GetMediaColorSpaceLabel(info.colorSpace));
	detailsPanel->SetTimelineFormat(previewAspect <= 0 ? GetMediaAspectRatioLabel(info) : GetPreviewAspectLabel(), GetMediaResolutionLabel(info), GetMediaFrameRateLabel(info));
}

void QuickCut::EditorPage::UpdateTimecode(float seconds)
{
	/* Nobody can read more than this. */
	double clock = Animator::PreciseClock();
	if (isPlaying && clock - lastTimecodeUpdate < 30.0)
		return;
	lastTimecodeUpdate = clock;

	const EditorMediaItem* item = previewShowsSource ? mediaList->GetItem(previewSourceItem) : nullptr;
	double total = item != nullptr && item->asset != nullptr ? item->asset->info.durationSeconds : timeline->GetTotalSeconds();
	int rate = item != nullptr && item->asset != nullptr && item->asset->info.frameRate >= 1.0 ? (int)std::lround(item->asset->info.frameRate) : GetProjectFrameRate();
	currentTimeLabel->text = FormatTimecode(item != nullptr ? previewSourceSeconds : seconds, rate);
	if (isTimecodeWide != (rate > 100))
	{
		isTimecodeWide = rate > 100;
		LayoutPreviewPanel();
	}
	std::wstring totalText = L"/ " + FormatTimecode(total, rate);
	timeline->SetFrameRate(GetProjectFrameRate());
	currentTimeLabel->Invalidate();
	if (totalTimeLabel->text != totalText)
	{
		totalTimeLabel->text = totalText;
		totalTimeLabel->Invalidate();

	}
}

void QuickCut::EditorPage::ApplyTab(int index)
{
	if (index < 0 || index >= (int)tabBar->GetTitles().size())
		return;

	activeTab = index;
	tabBar->SetSelectedIndex(index, false);
	searchBox->SetText(L"");
	StopAudition();
	UpdateTab();
	if (mediaPanelVisible)
		LayoutLeftPanel();
}




void QuickCut::EditorPage::StartTour()
{
	if (isFullscreen)
		ToggleFullscreen();
	if (isPlaying)
		StopPlayback(true);
	tour->Start(
	{
		{ {}, Tr(L"Welcome to QuickCut"), Tr(L"Shall I show you where everything is? It takes less than a minute. You can skip it at any time.") },
		{ { leftPanel }, Tr(L"Your files"), Tr(L"Drop videos, pictures and music here, or record your screen. Then drag them onto the timeline.") },
		{ { tabBar }, Tr(L"Effects, texts and more"), Tr(L"Every tab has presets of its own. Point at a tile to see it move, click it to use it.") },
		{ { previewPanel }, Tr(L"The player"), Tr(L"Space starts and stops it. Click a clip in the picture to move it or to change its size.") },
		{ { timeline }, Tr(L"The timeline"), Tr(L"Drag the edges of a clip to make it shorter. The buttons above it cut it at the white line.") },
		{ { clipPanel, itemPanel, transitionPanel, detailsPanel }, Tr(L"Settings"), Tr(L"Click a clip and everything about it is here: size, speed, sound, colors and animations.") },
		{ { exportButton }, Tr(L"Your video"), Tr(L"Export makes the finished video. Your work is saved by itself. The menu shows this tour again.") },
	});
}

void QuickCut::EditorPage::OfferTour()
{
	if (Settings::GetNumber(L"IsTourSeen", 0) == 0)
		StartTour();
}

/* The name at the left end of the title bar, on every page the same. */
void QuickCut::PaintProgramName(Graphics& graphics, const Rect& area, Color surface)
{
	const Palette& palette = Theme::GetPalette();
	TextFormat format;
	format.vertical = VerticalAlignment::Center;
	format.singleLine = true;
	graphics.DrawText(L"QuickCut", Typography::GetFont(TextStyle::BodyStrong), Rect(area.x + 14.0f, area.y, area.width - 14.0f, area.height), Rendering::Compose(palette.textPrimary, surface), surface, format);
}

/* The schemes of the layout, and the button that hides the panel on the right. */
void QuickCut::EditorPage::ShowLayoutMenu()
{
	static const wchar_t* const names[5] = { L"Default", L"Media", L"Attributes", L"Vertical", L"Tall window" };
	static const wchar_t* const hints[5] = { L"Changes by itself when the window is higher than wide", L"The media panel is as high as the window", L"The settings are as high as the window", L"The player is as high as the window", L"The player is at the top, the tools are below it" };
	std::vector<MenuItem> items;
	for (int i = 0; i < 5; i++)
	{
		std::wstring text = Tr(names[i]) + L"  \u2013  " + Tr(hints[i]);
		MenuItem item = MenuItem::Create(text, [this, i]() { SetLayoutScheme(i); });
		item.checkable = true;
		item.checked = i == layoutScheme;
		items.push_back(item);
	}
	items.push_back(MenuItem::Separator());
	MenuItem details = MenuItem::Create(Tr(L"Show the details of the project"), [this]()
	{
		detailsVisible = detailsVisible == false;
		LayoutChildren();
		Invalidate();
	});
	details.checkable = true;
	details.checked = detailsVisible;
	items.push_back(details);
	items.push_back(MenuItem::Separator());
	items.push_back(MenuItem::Create(Tr(L"Reset the selected layout"), [this]()
	{
		mediaWidth = detailsWidth = timelineHeight = playerHeight = 0.0f;
		LayoutChildren();
		Invalidate();
	}));

	std::unique_ptr<MenuPopup> menu = std::make_unique<MenuPopup>();
	menu->SetItems(items);
	float width = menu->bounds.width - menu->shadowMargin * 2.0f;
	Point corner = layoutButton->LocalToWindow(Point(layoutButton->bounds.width, layoutButton->bounds.height + 4.0f));
	menu.release()->ShowAt(window, Point(corner.x - width, corner.y));
}

void QuickCut::EditorPage::SetLayoutScheme(int scheme)
{
	layoutScheme = std::max(0, std::min(4, scheme));
	mediaWidth = detailsWidth = timelineHeight = playerHeight = 0.0f;
	LayoutChildren();
	Invalidate();
}

/* From left to right: the menu and when the project was saved, its name in the middle of the window, the layout, the shortcuts and the export. */
void QuickCut::EditorPage::LayoutTopBar()
{
	const float buttonHeight = 28.0f;
	const float y = (topBarHeight - buttonHeight) * 0.5f;
	const float gap = 8.0f;
	float width = bounds.width;
	menuButton->SetBounds(nameWidth, y, 78.0f, buttonHeight);
	float right = width - windowButtonsWidth - gap;
	float exportWidth = exportButton->GetPreferredWidth(14.0f);
	exportButton->SetBounds(right - exportWidth, y, exportWidth, buttonHeight);
	shortcutsButton->SetBounds(exportButton->bounds.x - gap - buttonHeight, y, buttonHeight, buttonHeight);
	layoutButton->SetBounds(shortcutsButton->bounds.x - 4.0f - buttonHeight, y, buttonHeight, buttonHeight);

	/* Only as wide as its text, the bar beside it moves the window. */
	Font font = Typography::GetFont(TextStyle::BodyStrong);
	float left = menuButton->bounds.Right() + gap;
	float room = layoutButton->bounds.x - gap - left;
	float wanted = projectTitle->IsEditing() ? 320.0f : std::ceil(Graphics::MeasureText(projectTitle->GetProjectName(), font).width) + 28.0f;
	float titleWidth = std::min(wanted, std::min(420.0f, std::max(room * 0.6f, std::min(280.0f, room - 28.0f))));
	float titleX = std::max(left, std::min(layoutButton->bounds.x - gap - titleWidth, std::round((width - titleWidth) * 0.5f)));
	projectTitle->SetBounds(titleX, y, titleWidth, buttonHeight);

	float labelRoom = titleX - gap * 2.0f - left - 20.0f;
	float labelWidth = std::ceil(Graphics::MeasureText(saveLabel->text, Typography::GetFont(TextStyle::Caption)).width) + 4.0f;
	saveLabel->visible = isFullscreen == false && labelRoom > labelWidth;
	saveIcon->SetBounds(left + 4.0f, y, 16.0f, buttonHeight);
	saveLabel->SetBounds(left + 24.0f, y, labelWidth, buttonHeight);
}

void QuickCut::EditorPage::LayoutChildren()
{
	if (isBuilt == false || bounds.width <= 0.0f || bounds.height <= 0.0f)
		return;

	struct TourLayout
	{
		EditorTour* tour;
		Rect area;
		~TourLayout() { tour->SetBounds(area); tour->OnBoundsChanged(); } // It looks where the others are, so it comes last.
	} tourLayout = { tour, GetLocalBounds() };

	const float margin = 8.0f;
	const float gap = 6.0f;
	float width = bounds.width;
	float height = bounds.height;
	for (Control* control : std::vector<Control*>{ menuButton, projectTitle, layoutButton, shortcutsButton, exportButton, timeline })
		control->visible = isFullscreen == false;
	saveIcon->visible = isFullscreen == false && saveLabel->text.empty() == false;
	timelineTabs->visible = false;
	previewPanel->visible = true;
	if (isFullscreen)
	{
		saveLabel->visible = false;
		leftPanel->visible = false;
		cameraPanel->visible = false;
		detailsPanel->visible = false;
		itemPanel->visible = false;
		clipPanel->visible = false;
		transitionPanel->visible = false;
		previewPanel->SetBounds(0.0f, 0.0f, width, height);
		LayoutPreviewPanel();
		return;
	}
	LayoutTopBar();


	ClipSettings shownSettings;
	ClipContext shownContext;
	bool isClipShown = GetSelectedSettings(shownSettings, shownContext);
	bool isItemShown = timeline->GetSelectedItem() != nullptr && isClipShown == false;
	bool isTransitionShown = timeline->GetSelectedTransition() != nullptr || timeline->GetSelectedTransitionItem() != nullptr;
	bool isDetailsShown = detailsVisible || isClipShown || isItemShown || isTransitionShown;
	leftPanel->visible = mediaPanelVisible && isCameraMode == false;
	cameraPanel->visible = mediaPanelVisible && isCameraMode;
	clipPanel->visible = isClipShown;
	itemPanel->visible = isItemShown;
	transitionPanel->visible = isTransitionShown;
	detailsPanel->visible = isDetailsShown && isClipShown == false && isItemShown == false && isTransitionShown == false;

	/* The player gets what the panels at its sides leave. In a narrow window the media panel gives way first, then the settings. */
	const float minimumMedia = 276.0f;
	const float minimumDetails = isClipShown || isItemShown || isTransitionShown ? 288.0f : 264.0f;
	const float minimumPreview = 360.0f;
	float top = topBarHeight;
	float room = width - margin * 2.0f;
	float left = mediaPanelVisible ? std::max(minimumMedia, mediaWidth > 0.0f ? mediaWidth : std::min(560.0f, width * 0.31f)) : 0.0f;
	float right = isDetailsShown ? std::max(minimumDetails, detailsWidth > 0.0f ? detailsWidth : isClipShown || isItemShown || isTransitionShown ? std::min(460.0f, width * 0.27f) : std::min(360.0f, width * 0.22f)) : 0.0f;
	float gaps = (mediaPanelVisible ? gap : 0.0f) + (isDetailsShown ? gap : 0.0f);
	isTall = layoutScheme == 4 || width < 900.0f || (layoutScheme == 0 && height > width * 1.05f);
	bool isVertical = layoutScheme == 3 && isTall == false;
	float missing = left + right + gaps + minimumPreview - room;
	if (missing > 0.0f && mediaPanelVisible)
	{
		float shrunk = std::max(minimumMedia, left - missing);
		missing -= left - shrunk;
		left = shrunk;
	}
	if (missing > 0.0f && isDetailsShown)
		right = std::max(minimumDetails, right - missing);
	left = std::round(left);
	right = std::round(right);

	/* The timeline needs room for a few tracks, the panels above it for their buttons and some content. */
	float body = height - top - margin;
	float wanted = timelineHeight > 0.0f ? timelineHeight : std::min(460.0f, body * 0.42f);
	float lower = std::round(std::max(210.0f, std::min(body - gap - 240.0f, wanted)));
	float upper = std::max(1.0f, body - gap - lower);
	Rect media(margin, top, left, layoutScheme == 1 && isTall == false ? body : upper);
	Rect details(width - margin - right, top, right, layoutScheme == 2 && isTall == false ? body : upper);
	Rect preview(margin + (mediaPanelVisible ? left + gap : 0.0f), top, std::max(1.0f, room - left - right - gaps), upper);
	Rect lanes(margin, top + upper + gap, room, lower);
	if (isTall)
	{
		/* From top to bottom: the player as wide as the window, the media beside the settings, the timeline. The player is as high as its picture needs. */
		const float lowestPanels = 176.0f;
		const float lowestPlayer = 170.0f;
		const float controls = 92.0f; // The title and the buttons of the player.
		float usual = std::min(body * 0.45f, (room - 24.0f) / std::max(0.2f, GetPreviewAspectRatio()) + controls);
		lower = std::round(std::max(170.0f, std::min(body - gap * 2.0f - lowestPanels - lowestPlayer, timelineHeight > 0.0f ? timelineHeight : body * 0.27f)));
		float player = std::round(std::max(lowestPlayer, std::min(body - gap * 2.0f - lowestPanels - lower, playerHeight > 0.0f ? playerHeight : usual)));
		float middle = std::max(1.0f, body - gap * 2.0f - lower - player);
		preview = Rect(margin, top, room, player);
		left = mediaPanelVisible == false ? 0.0f : isDetailsShown == false ? room : std::max(minimumMedia, std::min(room - gap - minimumDetails, mediaWidth > 0.0f ? mediaWidth : std::round(room * 0.52f)));
		media = Rect(margin, preview.Bottom() + gap, left, middle);
		details = Rect(margin + (mediaPanelVisible ? left + gap : 0.0f), media.y, 0.0f, middle);
		details.width = std::max(1.0f, margin + room - details.x);
		if (mediaPanelVisible == false && isDetailsShown == false)
			preview.height += middle + gap;
		lanes = Rect(margin, media.y + middle + gap, room, lower);
	}
	else if (layoutScheme == 1 && mediaPanelVisible)
		lanes = Rect(preview.x, lanes.y, width - margin - preview.x, lower);
	else if (layoutScheme == 2 && isDetailsShown)
		lanes.width = details.x - gap - margin;
	else if (isVertical)
	{
		/* The player at the right edge, made for videos that are higher than wide. */
		float player = std::round(std::max(300.0f, std::min(room - left - right - gaps, (body - 80.0f) * std::min(1.0f, GetPreviewAspectRatio()) + 24.0f)));
		preview = Rect(width - margin - player, top, player, body);
		float rest = preview.x - gap - margin;
		if (mediaPanelVisible && isDetailsShown)
			media.width = std::max(minimumMedia, rest - gap - std::max(right, rest * 0.42f));
		else if (mediaPanelVisible)
			media.width = rest;
		details = Rect(media.x + (mediaPanelVisible ? media.width + gap : 0.0f), top, 0.0f, upper);
		details.width = preview.x - gap - details.x;
		lanes.width = rest;
	}

	leftPanel->SetBounds(media);
	cameraPanel->SetBounds(media);
	previewPanel->SetBounds(preview);
	if (isDetailsShown)
	{
		detailsPanel->SetBounds(details);
		itemPanel->SetBounds(details);
		clipPanel->SetBounds(details);
		transitionPanel->SetBounds(details);
	}
	bool hasTabs = timelines.size() > 1;
	timelineTabs->visible = hasTabs;
	if (hasTabs)
	{
		const float tabHeight = 30.0f;
		timelineTabs->SetBounds(lanes.x, lanes.y, lanes.width, tabHeight);
		lanes.y += tabHeight + 2.0f;
		lanes.height -= tabHeight + 2.0f;
	}
	timeline->SetBounds(lanes);
	voicePanel->SetBounds(width - EditorVoicePanel::width - 20.0f, topBarHeight + 8.0f, EditorVoicePanel::width, std::min(voicePanel->GetPreferredHeight(), height - topBarHeight - 24.0f));
	if (mediaPanelVisible)
		LayoutLeftPanel();
	LayoutPreviewPanel();
	LayoutDetailsPanel();
}

void QuickCut::EditorPage::LayoutLeftPanel()
{
	const float padding = 12.0f;
	const float gap = 8.0f;
	const float rowHeight = 28.0f;
	const float top = 56.0f;
	float width = leftPanel->bounds.width;
	float height = leftPanel->bounds.height;
	tabBar->SetBounds(1.0f, 3.0f, std::max(1.0f, width - 2.0f), 46.0f);
	if (activeTab != 0)
	{
		LayoutTab(top);
		return;
	}

	/* Buttons and search in one row. When the search gets too short, the buttons lose their texts one after the other. */
	const float minimumSearch = 184.0f; // Together with the filter.
	float room = width - padding * 2.0f - gap * 2.0f;
	float importWidth = importButton->GetPreferredWidth();
	float recordWidth = recordButton->GetPreferredWidth();
	bool isRecordTextShown = recorder.IsRecording() || room - importWidth - recordWidth >= minimumSearch;
	if (isRecordTextShown == false)
		recordWidth = rowHeight;
	bool isImportTextShown = room - importWidth - recordWidth >= minimumSearch;
	if (isImportTextShown == false)
		importWidth = rowHeight;
	recordButton->SetIconOnly(isRecordTextShown == false);
	importButton->SetIconOnly(isImportTextShown == false);

	float x = padding;
	importButton->SetBounds(x, top, importWidth, rowHeight);
	x += importWidth + gap;
	recordButton->SetBounds(x, top, recordWidth, rowHeight);
	x += recordWidth + gap;
	float right = width - padding + 4.0f;
	for (EditorIconButton* button : { filterButton, sortButton, viewButton })
	{
		right -= rowHeight;
		button->SetBounds(right, top, rowHeight, rowHeight);
	}
	searchBox->SetBounds(x, top, std::max(40.0f, right - x - 4.0f), rowHeight);

	/* The list has 6 pixels of its own around its items, those are taken off here so everything lines up. */
	float listTop = top + rowHeight + 6.0f;
	mediaList->SetBounds(padding - 6.0f, listTop, std::max(60.0f, width - padding + 3.0f), std::max(40.0f, height - listTop - 6.0f));
}

void QuickCut::EditorPage::OnThemeChanged()
{
	/* The stage around the picture has the color of the panel, which is different in every theme. */
	Control::OnThemeChanged();
	this->UpdatePreviewView();
}

void QuickCut::EditorPage::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	surfaceColor = palette.solidBackgroundBase;
	graphics.FillRectangle(surfaceColor, GetLocalBounds());
	if (isFullscreen == false)
		PaintProgramName(graphics, Rect(0.0f, 0.0f, nameWidth, topBarHeight), surfaceColor);

	/* A line in the gap that's about to be dragged. */
	PanelEdge edge = draggedEdge != PanelEdge::None ? draggedEdge : hotEdge;
	Rect gap = GetEdgeBounds(edge);
	if (gap.IsEmpty())
		return;

	Color color = Rendering::Compose(draggedEdge != PanelEdge::None ? palette.accentDefault : palette.controlStrongStrokeDefault, surfaceColor);
	if (edge == PanelEdge::Timeline || edge == PanelEdge::Player)
		graphics.FillRoundedRectangle(color, Rect(gap.x + gap.width * 0.5f - 20.0f, gap.y + gap.height * 0.5f - 1.0f, 40.0f, 2.0f), 1.0f);
	else
		graphics.FillRoundedRectangle(color, Rect(gap.x + gap.width * 0.5f - 1.0f, gap.y + gap.height * 0.5f - 20.0f, 2.0f, 40.0f), 1.0f);
}
