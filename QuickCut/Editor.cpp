#include "Editor.h"
#include "EditorParts.h"
#include "MessageBox.h"
#include "Settings.h"
#include "SettingsDialog.h"

#include <algorithm>
#include <cwctype>
#include <set>
#include <shobjidl.h>

#pragma comment(lib, "ole32.lib")






/* The editor itself: it makes the panels, brings them together and keeps the project. */
namespace QuickCut
{
	using namespace LightWinUI3;
	using namespace EditorParts;

	static const wchar_t* const kQualityNames[4] = { L"Full", L"High", L"Medium", L"Low" };

	/* The filter of a file dialog: names and patterns, each followed by a zero. */
	static std::wstring MakeFileFilter(const std::vector<std::pair<std::wstring, std::wstring>>& types)
	{
		std::wstring filter;
		for (const auto& type : types)
		{
			filter += type.first;
			filter.push_back(L'\0');
			filter += type.second;
			filter.push_back(L'\0');
		}

		filter.push_back(L'\0');
		return filter;
	}

	/* The media files the import dialog offers: everything (-1), video (0), audio (1) or pictures (2). */
	static std::wstring MakeFileFilter(int kind)
	{
		const std::wstring video = GetMediaFilePatterns(MediaType::Video);
		const std::wstring audio = GetMediaFilePatterns(MediaType::Audio);
		const std::wstring pictures = GetMediaFilePatterns(MediaType::Image);
		std::vector<std::pair<std::wstring, std::wstring>> types;
		if (kind < 0)
			types.push_back({ Tr(L"All media files"), video + L";" + audio + L";" + pictures });
		if (kind < 0 || kind == 0)
			types.push_back({ Tr(L"Video"), video });
		if (kind < 0 || kind == 1)
			types.push_back({ Tr(L"Audio"), audio });
		if (kind < 0 || kind == 2)
			types.push_back({ Tr(L"Pictures"), pictures });
		types.push_back({ Tr(L"All files"), L"*.*" });
		return MakeFileFilter(types);
	}
	static const double kExportLoudnessValues[3] = { 0.0, -14.0, -23.0 };
	static const int kExportGifColorValues[3] = { 256, 128, 64 };
	static const int kExportLoopValues[4] = { 0, 1, 3, 5 };

	/* Taskbar button: a progress bar while the export runs and a yellow check that flashes when it's ready. */
	class TaskbarStatus
	{
	public:
		static TaskbarStatus& Get()
		{
			static TaskbarStatus instance;
			return instance;
		}

		void SetProgress(HWND hwnd, float progress)
		{
			if (hwnd == nullptr)
				return;
			ITaskbarList3* bar = GetTaskbar();
			if (bar == nullptr)
				return;
			if (progressHwnd != hwnd || isProgressShown == false)
			{
				if (bar->SetProgressState(hwnd, TBPF_NORMAL) != S_OK)
					return;
				progressHwnd = hwnd;
				isProgressShown = true;
				lastProgress = -1;
			}
			progress = std::max(0.0f, std::min(1.0f, progress));
			int value = (int)std::lround(progress * 1000.0f);
			if (value == lastProgress)
				return;
			lastProgress = value;
			bar->SetProgressValue(hwnd, (ULONGLONG)value, 1000);
		}

		void ClearProgress(HWND hwnd)
		{
			if (hwnd == nullptr)
				return;
			ITaskbarList3* bar = GetTaskbar();
			if (bar != nullptr)
				bar->SetProgressState(hwnd, TBPF_NOPROGRESS);
			if (progressHwnd == hwnd)
			{
				progressHwnd = nullptr;
				isProgressShown = false;
				lastProgress = -1;
			}
		}

		void ShowFinished(HWND hwnd, const std::wstring& description)
		{
			if (hwnd == nullptr)
				return;
			ClearProgress(hwnd);
			ITaskbarList3* bar = GetTaskbar();
			HICON icon = GetReadyIcon();
			if (bar != nullptr && icon != nullptr)
				bar->SetOverlayIcon(hwnd, icon, description.c_str());

			FLASHWINFO flash = {};
			flash.cbSize = sizeof(flash);
			flash.hwnd = hwnd;
			flash.dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG;
			flash.uCount = 5;
			flash.dwTimeout = 0;
			FlashWindowEx(&flash);
		}

		void ClearOverlay(HWND hwnd)
		{
			if (hwnd == nullptr)
				return;
			ITaskbarList3* bar = GetTaskbar();
			if (bar != nullptr)
				bar->SetOverlayIcon(hwnd, nullptr, nullptr);
			FLASHWINFO flash = {};
			flash.cbSize = sizeof(flash);
			flash.hwnd = hwnd;
			flash.dwFlags = FLASHW_STOP;
			flash.dwTimeout = 0;
			FlashWindowEx(&flash);
		}

	private:
		ITaskbarList3* GetTaskbar()
		{
			if (taskbar != nullptr || isTried)
				return taskbar;
			isTried = true;
			ITaskbarList3* created = nullptr;
			if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskbarList3, reinterpret_cast<void**>(&created))) && created != nullptr)
			{
				if (SUCCEEDED(created->HrInit()))
					taskbar = created;
				else
					created->Release();
			}
			return taskbar;
		}

		HICON GetReadyIcon()
		{
			if (readyIcon != nullptr)
				return readyIcon;

			Gdiplus::Bitmap bitmap(32, 32, PixelFormat32bppARGB);
			{
				Gdiplus::Graphics graphics(&bitmap);
				graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
				graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
				graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
				Gdiplus::SolidBrush circle(Gdiplus::Color(255, 255, 185, 0));
				graphics.FillEllipse(&circle, 3.0f, 3.0f, 26.0f, 26.0f);
				Gdiplus::Pen check(Gdiplus::Color(255, 255, 255, 255), 3.4f);
				check.SetStartCap(Gdiplus::LineCapRound);
				check.SetEndCap(Gdiplus::LineCapRound);
				check.SetLineJoin(Gdiplus::LineJoinRound);
				const Gdiplus::PointF points[3] = { Gdiplus::PointF(9.5f, 16.5f), Gdiplus::PointF(14.0f, 21.0f), Gdiplus::PointF(23.0f, 11.5f) };
				graphics.DrawLines(&check, points, 3);
			}
			bitmap.GetHICON(&readyIcon);
			return readyIcon;
		}

		ITaskbarList3* taskbar = nullptr;
		bool isTried = false;
		HWND progressHwnd = nullptr;
		bool isProgressShown = false;
		int lastProgress = -1;
		HICON readyIcon = nullptr;
	};

	/* A soft two-note chime made in memory, so it sounds the same on every computer without a sound file. */
	static void PlayExportFinishedSound()
	{
		static std::vector<BYTE> wav;
		if (wav.empty())
		{
			const int sampleRate = 44100;
			const double seconds = 0.72;
			const int sampleCount = (int)(sampleRate * seconds);
			const int dataSize = sampleCount * 2;
			wav.resize(44 + (size_t)dataSize);
			BYTE* bytes = wav.data();
			auto put32 = [bytes](size_t offset, uint32_t value) { memcpy(bytes + offset, &value, 4); };
			auto put16 = [bytes](size_t offset, uint16_t value) { memcpy(bytes + offset, &value, 2); };
			memcpy(wav.data(), "RIFF", 4);
			put32(4, (uint32_t)(36 + dataSize));
			memcpy(wav.data() + 8, "WAVE", 4);
			memcpy(wav.data() + 12, "fmt ", 4);
			put32(16, 16);
			put16(20, 1);
			put16(22, 1);
			put32(24, (uint32_t)sampleRate);
			put32(28, (uint32_t)(sampleRate * 2));
			put16(32, 2);
			put16(34, 16);
			memcpy(wav.data() + 36, "data", 4);
			put32(40, (uint32_t)dataSize);

			struct Tone
			{
				double start;
				double length;
				double frequency;
				double gain;
				double decay;
			};
			const Tone tones[2] =
			{
				{ 0.0, 0.42, 587.33, 0.72, 0.13 },
				{ 0.14, 0.56, 880.0, 0.82, 0.18 },
			};
			const double twoPi = 6.28318530717958647692;
			for (int i = 0; i < sampleCount; i++)
			{
				double time = i / (double)sampleRate;
				double sample = 0.0;
				for (const Tone& tone : tones)
				{
					if (time < tone.start || time >= tone.start + tone.length)
						continue;
					double local = time - tone.start;
					double attack = std::min(1.0, local / 0.008);
					double release = std::min(1.0, (tone.length - local) / 0.08);
					double envelope = attack * release * std::exp(-local / tone.decay);
					double phase = twoPi * tone.frequency * local;

					/* A warm bell: the fundamental is strong, the overtones only shade it. */
					double wave = std::sin(phase) + 0.20 * std::sin(2.0 * phase) + 0.05 * std::sin(3.0 * phase);
					sample += tone.gain * envelope * wave;
				}
				sample *= 0.26;
				sample = std::max(-1.0, std::min(1.0, sample));
				int16_t pcm = (int16_t)std::lround(sample * 32767.0);
				memcpy(wav.data() + 44 + (size_t)i * 2, &pcm, 2);
			}
		}
		PlaySoundW(reinterpret_cast<LPCWSTR>(wav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
	}




	EditorPage::EditorPage(Window* window) : window(window)
	{
		this->showsHover = false;
	}

	EditorPage::~EditorPage()
	{
		this->StopClipTask();
		if (this->exportJob)
		{
			this->exportJob->cancelRequested = true;
			if (this->exportJob->worker.joinable())
				this->exportJob->worker.join();
			this->exportJob.reset();
		}
		this->frameLoader.SetFilmstripsPaused(false);
		this->frameStream.Stop();
		this->StopStreams();
		this->StopClipTask();
		this->StopFileTask();
		if (this->speechTask != nullptr && this->speechTask->worker.joinable())
			this->speechTask->worker.join();
		Animator::Unsubscribe(this);
	}

	void EditorPage::Build()
	{
		this->isBuilt = false;
		this->isPlaying = false;
		this->playbackTick = false;
		this->previewShowsSource = false;
		this->previewSourceItem = -1;
		this->previewPending = false;
		this->previewQuality = 0;
		this->previewCache.SetMemoryLimit(PreviewCache::GetMemoryForPreset(GetCacheSizePreset()));
		this->previewZoom = 1.0f;
		this->previewPanX = 0.0f;
		this->previewPanY = 0.0f;
		this->previewAspect = 0;
		this->shortsPlatform = 0;
		this->showEmptyAreas = Settings::GetNumber(L"EmptyAreas", 0) != 0;
		this->hardwareDecoder = GetMediaHardwareDecoder();
		this->hardwareEncoder = GetMediaHardwareEncoder();
		this->sourceAnimating = false;

		this->hotkeys.Load();
		HotkeySettings::onImported = [this]() { this->hotkeys.Load(); };

		/* The top bar: menu, save status, the name of the project, layout, shortcuts and export. */
		this->menuButton = this->Add(std::make_unique<EditorMenuButton>());
		this->menuButton->toolTipText = Tr(L"Menu");
		this->projectTitle = this->Add(std::make_unique<EditorProjectTitle>());
		this->projectTitle->SetProjectName(this->projectName);
		this->projectTitle->toolTipText = Tr(L"Click to rename the project");
		this->projectTitle->onNameCommitted = [this](const std::wstring& name) { this->RenameProject(name); };
		this->projectTitle->onEditingChanged = [this]() { this->LayoutChildren(); };
		this->layoutButton = this->Add(std::make_unique<EditorIconButton>(EditorGlyph::Layout, 16.0f));
		this->shortcutsButton = this->Add(std::make_unique<EditorIconButton>(EditorGlyph::Keyboard, 16.0f));
		this->saveIcon = this->Add(std::make_unique<EditorSaveIcon>());
		this->saveLabel = this->Add(std::make_unique<Label>(L"", TextStyle::Caption, TextLevel::Secondary));
		this->exportButton = this->Add(std::make_unique<EditorCommandButton>(Tr(L"Export"), EditorGlyph::Export, EditorButtonStyle::Accent));

		/* Left panel: the categories with the media browser and the libraries. */
		this->leftPanel = this->Add(std::make_unique<EditorPanel>());
		this->tabBar = this->leftPanel->Add(std::make_unique<EditorTabBar>());
		this->tabBar->SetTabs({ Tr(L"Media"), Tr(L"Sound"), Tr(L"Text"), Tr(L"Stickers"), Tr(L"Effects"), Tr(L"Transitions"), Tr(L"Subtitles"), Tr(L"Filters"), Tr(L"Correction") });
		this->tabBar->SetSelectedIndex(0, false);
		this->importButton = this->leftPanel->Add(std::make_unique<EditorCommandButton>(Tr(L"Import"), EditorGlyph::Import, EditorButtonStyle::Standard));
		this->importButton->toolTipText = Tr(L"Import video, audio and pictures: MP4, MOV, MKV, MP3, WAV, FLAC, PNG, JPG, WebP, GIF, SVG and others");
		this->recordButton = this->leftPanel->Add(std::make_unique<EditorCommandButton>(Tr(L"Record"), EditorGlyph::Camera, EditorButtonStyle::Standard));
		this->recordButton->toolTipText = Tr(L"Record the screen");
		this->searchBox = this->leftPanel->Add(std::make_unique<TextBox>());
		this->searchBox->placeholder = Tr(L"Search");
		this->viewButton = this->leftPanel->Add(std::make_unique<EditorIconButton>(EditorGlyph::List, 18.0f));
		this->sortButton = this->leftPanel->Add(std::make_unique<EditorIconButton>(EditorGlyph::Sort, 18.0f));
		this->filterButton = this->leftPanel->Add(std::make_unique<EditorIconButton>(EditorGlyph::Filter, 18.0f));
		this->mediaList = this->leftPanel->Add(std::make_unique<EditorMediaList>());
		this->BuildCameras();

		/* Center panel: player with transport controls. */
		this->previewPanel = this->Add(std::make_unique<EditorPanel>());
		this->previewPanel->SetTitle(Tr(L"Player"), false);
		this->previewPanel->onBackgroundClicked = [this]()
		{
			if (this->timeline != nullptr)
				this->timeline->Select(0);
		};
		this->levelMeter = this->previewPanel->Add(std::make_unique<EditorLevelMeter>());
		this->previewMoreButton = this->previewPanel->Add(std::make_unique<EditorIconButton>(EditorGlyph::More, 16.0f));
		this->previewMoreButton->toolTipText = Tr(L"More");
		this->previewPicture = this->previewPanel->Add(std::make_unique<PictureBox>());
		this->previewPicture->scaling = ImageScaling::Contain;
		this->previewPicture->backgroundColor = this->previewPanel->GetPanelFillColor();
		this->emptyAreasOverlay = this->previewPanel->Add(std::make_unique<EditorEmptyAreasOverlay>());
		this->itemsLayer = this->previewPanel->Add(std::make_unique<EditorItemsLayer>());
		this->platformOverlay = this->previewPanel->Add(std::make_unique<EditorPreviewOverlay>());
		this->scopes = this->previewPanel->Add(std::make_unique<EditorScopes>());
		this->scopes->SetKind((ScopeKind)std::max(0, std::min((int)ScopeKind::Count - 1, Settings::GetNumber(L"scopes", 0))));
		this->scopes->onKindChanged = [](ScopeKind kind) { Settings::SetNumber(L"scopes", (int)kind); };
		this->previewMinimap = this->previewPanel->Add(std::make_unique<EditorPreviewMinimap>());
		this->previewMinimap->onViewportMoved = [this](float x, float y) { this->SetPreviewViewCenter(x, y); };
		this->currentTimeLabel = this->previewPanel->Add(std::make_unique<Label>(L"00:00:00:00", TextStyle::Caption, TextLevel::Accent));
		this->totalTimeLabel = this->previewPanel->Add(std::make_unique<Label>(L"/ 00:00:31:21", TextStyle::Caption, TextLevel::Secondary));
		this->playButton = this->previewPanel->Add(std::make_unique<EditorIconButton>(EditorGlyph::Play, 16.0f));
		this->playButton->toolTipText = Tr(L"Play");
		this->qualityButton = this->previewPanel->Add(std::make_unique<EditorCommandButton>(Tr(L"Full"), EditorGlyph::None, EditorButtonStyle::Standard));
		this->qualityButton->toolTipText = Tr(L"Preview quality");
		this->fitButton = this->previewPanel->Add(std::make_unique<EditorIconButton>(EditorGlyph::Fit, 16.0f));
		this->fitButton->toolTipText = Tr(L"Preview zoom");
		this->aspectRatioButton = this->previewPanel->Add(std::make_unique<EditorCommandButton>(Tr(L"Ratio"), EditorGlyph::None, EditorButtonStyle::Standard));
		this->aspectRatioButton->toolTipText = Tr(L"Aspect ratio");
		this->emptyAreasButton = this->previewPanel->Add(std::make_unique<EditorIconButton>(EditorGlyph::EmptyAreas, 16.0f));
		this->emptyAreasButton->toolTipText = Tr(L"Show empty areas");
		this->emptyAreasButton->SetChecked(this->showEmptyAreas);
		this->platformButton = this->previewPanel->Add(std::make_unique<EditorIconButton>(EditorGlyph::Platform, 16.0f));
		this->platformButton->toolTipText = Tr(L"Preview on platforms");
		this->platformButton->visible = false;
		this->fullscreenButton = this->previewPanel->Add(std::make_unique<EditorIconButton>(EditorGlyph::Fullscreen, 16.0f));
		this->fullscreenButton->toolTipText = Tr(L"Full screen");

		/* Right panel: project details. */
		this->detailsPanel = this->Add(std::make_unique<EditorDetailsPanel>());
		this->editButton = this->detailsPanel->Add(std::make_unique<EditorCommandButton>(Tr(L"Edit"), EditorGlyph::None, EditorButtonStyle::Standard));

		this->itemPanel = this->Add(std::make_unique<EditorTextPanel>());
		this->itemPanel->visible = false;

		this->clipPanel = this->Add(std::make_unique<EditorClipPanel>());
		this->clipPanel->visible = false;
		this->transitionPanel = this->Add(std::make_unique<EditorTransitionPanel>());
		this->transitionPanel->visible = false;

		/* Bottom panel: timeline. */
		this->timeline = this->Add(std::make_unique<EditorTimeline>());
		this->timelineTabs = this->Add(std::make_unique<EditorTimelineTabs>());
		this->timelineTabs->visible = false;
		this->voicePanel = this->Add(std::make_unique<EditorVoicePanel>());
		this->voicePanel->visible = false;
		this->tour = this->Add(std::make_unique<EditorTour>());
		this->tour->onEnded = []() { Settings::SetNumber(L"IsTourSeen", 1); };

		this->BuildTabs();
		this->BuildClipPanel();
		WarmLibraryPreviewCache();

		/* Callbacks are wired after all controls exist. */
		this->menuButton->onClick = [this]() { this->ShowMainMenu(); };
		this->layoutButton->onClick = [this]() { this->ShowLayoutMenu(); };
		this->shortcutsButton->onClick = [this]() { this->ShowHotkeysDialog(); };
		this->exportButton->onClick = [this]() { this->exportQueue.empty() ? this->ExportVideo() : this->ShowExportQueue(); };
		this->tabBar->onTabChanged = [this](int index) { this->ApplyTab(index); };

		this->importButton->onClick = [this]() { this->ImportMedia(); };
		this->recordButton->onClick = [this]() { this->RecordScreen(); };
		this->searchBox->onTextChanged = [this]()
		{
			this->mediaList->SetSearch(this->activeTab == 0 ? this->searchBox->GetText() : L"");
			this->libraryGrid->SetSearch(this->searchBox->GetText());
		};
		this->viewButton->onClick = [this]() { this->ShowMediaMenu(0); };
		this->sortButton->onClick = [this]() { this->ShowMediaMenu(1); };
		this->filterButton->onClick = [this]() { this->ShowMediaMenu(2); };
		this->mediaList->onSelectionChanged = [this](int index) { this->OnMediaSelectionChanged(index); };
		this->mediaList->onImport = [this]() { this->ImportMedia(); };
		this->mediaList->onActivate = [this](int index) { this->AddMediaToTimeline(index); };
		this->mediaList->onDragged = [this](int index, Point point, bool isDropped) { this->DragMedia(index, point, isDropped); };

		this->previewMoreButton->onClick = [this]() { this->ShowPreviewMenu(); };
		this->playButton->onClick = [this]() { this->TogglePlayback(); };
		this->qualityButton->onClick = [this]() { this->ShowQualityMenu(); };
		this->fitButton->onClick = [this]() { this->ShowZoomPopup(); };
		this->aspectRatioButton->onClick = [this]() { this->ShowAspectMenu(); };
		this->emptyAreasButton->onClick = [this]() { this->ToggleEmptyAreas(); };
		this->platformButton->onClick = [this]() { this->ShowPlatformMenu(); };
		this->fullscreenButton->onClick = [this]() { this->ToggleFullscreen(); };
		this->editButton->onClick = [this]() { this->ShowDetailsMenu(); };
		this->timeline->onPlayheadChanged = [this](float seconds)
		{
			/* A shortcut or a click moved the playhead during playback: it goes on from there. */
			if (this->isPlaying && this->playbackTick == false)
				this->RestartPlayback();
			this->LeaveSourcePreview();
			this->UpdateTimecode(seconds);
			this->itemsLayer->SetTime(seconds);
			this->UpdateLookTarget(false);
			this->UpdateClipTime();
			if (this->isPlaying == false)
				this->SchedulePreview(seconds);
		};

		this->UpdateTexts();
		this->isBuilt = true;
		if (this->window != nullptr)
		{
			this->window->onShortcut = [this](const KeyEventArgs& e) { return this->HandleHotkey(e); };
			Animator::Subscribe(this, [this]() { this->OnAnimationTick(); });
		}
		this->SetProject(L"");
		this->LayoutChildren();
	}

	const std::wstring& EditorPage::GetProjectName() const
	{
		return this->projectName;
	}

	int EditorPage::GetActiveTab() const
	{
		return this->activeTab;
	}

	bool EditorPage::IsFullscreen() const
	{
		return this->isFullscreen;
	}

	bool EditorPage::IsDetailsVisible() const
	{
		return this->detailsVisible;
	}

	/* Every text that's kept in a control. What's painted directly asks for its translation itself. */
	void EditorPage::UpdateTexts()
	{
		this->menuButton->toolTipText = Tr(L"Menu");
		this->projectTitle->toolTipText = Tr(L"Click to rename the project");
		this->layoutButton->toolTipText = Tr(L"Layout");
		this->shortcutsButton->toolTipText = Tr(L"Keyboard shortcuts");
		this->UpdateExportButton();
		this->tabBar->SetTabs({ Tr(L"Media"), Tr(L"Sound"), Tr(L"Text"), Tr(L"Stickers"), Tr(L"Effects"), Tr(L"Transitions"), Tr(L"Subtitles"), Tr(L"Filters"), Tr(L"Correction") });
		this->tabBar->SetSelectedIndex(this->activeTab, false);
		this->tabBar->ShowSelected();
		this->tabBar->accessibleName = Tr(L"Library");
		this->clipPanel->accessibleName = Tr(L"Clip settings");
		this->itemPanel->accessibleName = Tr(L"Text settings");
		this->transitionPanel->accessibleName = Tr(L"Transition settings");
		this->previewPanel->SetTitle(Tr(L"Player"), false);
		this->UpdateSaveLabel();

		this->importButton->SetText(Tr(L"Import"));
		this->importButton->toolTipText = Tr(L"Import video, audio and pictures: MP4, MOV, MKV, MP3, WAV, FLAC, PNG, JPG, WebP, GIF, SVG and others");
		this->recordButton->SetText(Tr(L"Record"));
		this->recordButton->toolTipText = Tr(L"Record the screen");
		this->searchBox->placeholder = Tr(L"Search");
		this->viewButton->toolTipText = Tr(L"Tiles or rows");
		this->sortButton->toolTipText = Tr(L"Sort");
		this->filterButton->toolTipText = Tr(L"What's shown");

		this->previewMoreButton->toolTipText = Tr(L"More");
		this->playButton->toolTipText = Tr(L"Play");
		this->qualityButton->toolTipText = Tr(L"Preview quality");
		this->fitButton->toolTipText = Tr(L"Preview zoom");
		this->aspectRatioButton->toolTipText = Tr(L"Aspect ratio");
		this->emptyAreasButton->toolTipText = Tr(L"Show empty areas");
		this->platformButton->toolTipText = Tr(L"Preview on platforms");
		this->fullscreenButton->toolTipText = Tr(L"Full screen");
		this->editButton->SetText(Tr(L"Edit"));
	}

	void EditorPage::ApplyLanguage()
	{
		if (this->isBuilt == false)
			return;

		this->UpdateTexts();
		this->UpdateDetailsFromTimeline();
		this->UpdateAccelerationDetails();
		this->UpdatePreviewToolbar();
		this->itemPanel->UpdateTexts();
		this->transitionPanel->UpdateTexts();
		this->voicePanel->UpdateTexts();
		this->clipPanel->UpdateTexts();
		this->UpdateTab();
		this->LayoutChildren();
		this->Invalidate();
	}

	void EditorPage::ShowTab(int index)
	{
		this->ApplyTab(index);
	}

	void EditorPage::UpdatePreviewScaling()
	{
		if (this->previewPicture != nullptr)
		{
			this->previewPicture->scaling = ImageScaling::Contain;
			this->previewPicture->zoom = this->previewZoom;
			this->previewPicture->panX = this->previewPanX;
			this->previewPicture->panY = this->previewPanY;
			this->itemsLayer->zoom = this->previewZoom;
			this->itemsLayer->Invalidate();
			this->previewPicture->Invalidate();
		}

		this->UpdatePreviewToolbar();
		this->LayoutPreviewPanel();
		this->UpdatePreviewView();
		if (this->previewPanel != nullptr)
			this->previewPanel->Invalidate();
	}

	void EditorPage::UpdatePreviewToolbar()
	{
		if (this->qualityButton != nullptr)
			this->qualityButton->SetText(Tr(kQualityNames[std::max(0, std::min(3, this->previewQuality))]));
		if (this->aspectRatioButton != nullptr)
			this->aspectRatioButton->SetText(this->GetPreviewAspectButtonLabel());
		if (this->emptyAreasButton != nullptr)
			this->emptyAreasButton->SetChecked(this->showEmptyAreas);
		if (this->platformButton != nullptr)
		{
			this->platformButton->visible = this->previewAspect == 7;
			this->platformButton->SetChecked(this->shortsPlatform != 0);
		}
		if (this->platformOverlay != nullptr)
		{
			this->platformOverlay->SetPlatform(this->shortsPlatform);
			this->platformOverlay->visible = this->previewAspect == 7 && this->shortsPlatform > 0;
		}
	}

	float EditorPage::GetPreviewAspectRatio() const
	{
		if (this->previewAspect > 0 && this->previewAspect < 11)
			return kAspectRatios[this->previewAspect];

		/* Original: the selected source media or the first visual clip defines the canvas proportions. */
		const MediaInfo* info = nullptr;
		if (this->previewShowsSource && this->mediaList != nullptr)
		{
			const EditorMediaItem* item = this->mediaList->GetItem(this->previewSourceItem);
			if (item != nullptr && item->asset != nullptr)
				info = &item->asset->info;
		}
		else if (this->timeline != nullptr)
		{
			for (const EditorTimelineClip& clip : this->timeline->GetScene().clips)
			{
				if (clip.asset != nullptr && clip.asset->info.mediaType != MediaType::Audio && clip.asset->info.width > 0 && clip.asset->info.height > 0)
				{
					info = &clip.asset->info;
					break;
				}
			}
		}

		if (info != nullptr && info->width > 0 && info->height > 0)
			return (float)info->width / (float)info->height;
		return 16.0f / 9.0f;
	}

	std::wstring EditorPage::GetPreviewAspectLabel() const
	{
		if (this->previewAspect <= 0 || this->previewAspect >= 11)
			return Tr(L"Original");
		return Tr(kAspectNames[this->previewAspect]);
	}

	std::wstring EditorPage::GetPreviewAspectButtonLabel() const
	{
		if (this->previewAspect <= 0 || this->previewAspect >= 11)
			return Tr(L"Ratio");
		if (this->previewAspect == 1)
			return Tr(L"Custom");
		return Tr(kAspectNames[this->previewAspect]);
	}

	void EditorPage::SetPreviewQuality(int quality)
	{
		quality = std::max(0, std::min(3, quality));
		this->previewQuality = quality;
		this->previewCache.SetFormat(0, 0, this->GetPlayerFrameRate());
		this->UpdatePreviewToolbar();

		/* The current picture is decoded again in the new resolution. */
		if (this->isPlaying)
			this->RestartPlayback();
		else if (this->previewShowsSource)
			this->PreviewSourceFrame();
		else
			this->SchedulePreview(this->timeline->GetPlayheadSeconds());

		this->Invalidate();
	}

	void EditorPage::SetPreviewAspect(int aspect)
	{
		aspect = std::max(0, std::min(10, aspect));
		if (this->previewAspect == aspect)
		{
			this->UpdatePreviewToolbar();
			return;
		}

		this->previewAspect = aspect;
		this->previewPanX = 0.0f;
		this->previewPanY = 0.0f;
		this->UpdatePreviewScaling();
		this->OnSceneEdited(false);
		this->Invalidate();
	}

	/* Turns the moving checkerboard in the player on and off: it shows where no clip or item reaches. */
	void EditorPage::ToggleEmptyAreas()
	{
		this->showEmptyAreas = this->showEmptyAreas == false;
		Settings::SetNumber(L"EmptyAreas", this->showEmptyAreas ? 1 : 0);
		if (this->emptyAreasOverlay != nullptr)
		{
			this->emptyAreasOverlay->ClearMask();
			this->emptyAreasOverlay->visible = false;
		}
		this->UpdatePreviewToolbar();
		if (this->showEmptyAreas && this->previewShowsSource == false)
		{
			if (this->isPlaying)
				this->RestartPlayback();
			else
				this->SchedulePreview(this->timeline->GetPlayheadSeconds());
		}
		this->Invalidate();
	}

	/* The fitted picture inside the stage of the player, at zoom 1. */
	Rect EditorPage::GetPreviewBaseImageBounds() const
	{
		if (this->previewPicture == nullptr)
			return Rect();
		const Rect& stage = this->previewPicture->bounds;
		return GetPreviewCanvasRect(stage.width, stage.height, this->GetPreviewAspectRatio(), 1.0f, 0.0f, 0.0f);
	}

	Rect EditorPage::GetPreviewImageBounds() const
	{
		if (this->previewPicture == nullptr)
			return Rect();
		const Rect& stage = this->previewPicture->bounds;
		return GetPreviewCanvasRect(stage.width, stage.height, this->GetPreviewAspectRatio(), this->previewZoom, this->previewPanX, this->previewPanY);
	}

	/* Gives every control of the player the same picture rectangle, and shows the map when the picture is larger than the stage. */
	void EditorPage::UpdatePreviewView()
	{
		if (this->previewPicture == nullptr || this->previewPanel == nullptr)
			return;
		Rect stage = this->previewPicture->bounds;
		if (stage.width <= 0.0f || stage.height <= 0.0f)
			return;
		float aspect = std::max(0.05f, this->GetPreviewAspectRatio());
		ClampPreviewPan(stage.width, stage.height, aspect, this->previewZoom, this->previewPanX, this->previewPanY);

		this->previewPicture->scaling = ImageScaling::Contain;
		this->previewPicture->zoom = this->previewZoom;
		this->previewPicture->panX = this->previewPanX;
		this->previewPicture->panY = this->previewPanY;
		this->previewPicture->backgroundColor = this->previewPanel->GetPanelFillColor();
		this->previewPicture->Invalidate();

		Rect canvas = GetPreviewCanvasRect(stage.width, stage.height, aspect, this->previewZoom, this->previewPanX, this->previewPanY);
		if (this->itemsLayer != nullptr)
		{
			this->itemsLayer->zoom = this->previewZoom;
			this->itemsLayer->aspect = aspect;
			this->itemsLayer->pan = Point(this->previewPanX, this->previewPanY);
			this->itemsLayer->Invalidate();
		}
		if (this->platformOverlay != nullptr)
		{
			this->platformOverlay->SetCanvasRect(canvas);
			this->platformOverlay->Invalidate();
		}
		if (this->emptyAreasOverlay != nullptr)
		{
			this->emptyAreasOverlay->SetCanvasRect(canvas);
			bool isShown = this->showEmptyAreas && this->previewShowsSource == false && this->emptyAreasOverlay->HasMask();
			this->emptyAreasOverlay->visible = isShown;
			if (isShown)
				this->emptyAreasOverlay->Invalidate();
		}
		if (this->previewMinimap != nullptr)
		{
			bool isShown = canvas.width > stage.width + 0.5f || canvas.height > stage.height + 0.5f;
			this->previewMinimap->visible = isShown;
			if (isShown)
			{
				const float padding = 6.0f;
				const float largestWidth = 132.0f;
				const float largestHeight = 92.0f;
				float imageWidth = largestWidth;
				float imageHeight = imageWidth / aspect;
				if (imageHeight > largestHeight)
				{
					imageHeight = largestHeight;
					imageWidth = imageHeight * aspect;
				}
				float width = std::round(imageWidth + padding * 2.0f);
				float height = std::round(imageHeight + padding * 2.0f);
				const float margin = 12.0f;
				this->previewMinimap->SetBounds(std::round(stage.Right() - margin - width), std::round(stage.Bottom() - margin - height), width, height);
				this->previewMinimap->SetImageAspect(aspect);
				this->previewMinimap->SetViewport(GetPreviewVisiblePart(stage.width, stage.height, aspect, this->previewZoom, this->previewPanX, this->previewPanY));
				this->previewMinimap->Invalidate();
			}
		}
	}

	void EditorPage::SetPreviewZoomAt(float zoom, Point anchor)
	{
		zoom = std::max(0.5f, std::min(3.0f, zoom));
		if (this->previewPicture != nullptr)
		{
			const Rect& stage = this->previewPicture->bounds;
			float panX = this->previewPanX;
			float panY = this->previewPanY;
			ZoomPreviewAround(stage.width, stage.height, this->GetPreviewAspectRatio(), this->previewZoom, this->previewPanX, this->previewPanY, zoom, anchor, panX, panY);
			this->previewZoom = zoom;
			this->previewPanX = panX;
			this->previewPanY = panY;
		}
		else
		{
			this->previewZoom = zoom;
		}
		this->UpdatePreviewView();
	}

	void EditorPage::SetPreviewZoom(float zoom)
	{
		if (this->previewPicture != nullptr)
			this->SetPreviewZoomAt(zoom, Point(this->previewPicture->bounds.width * 0.5f, this->previewPicture->bounds.height * 0.5f));
		else
			this->SetPreviewZoomAt(zoom, Point());
	}

	/* The minimap was dragged: the picture point under its blue middle comes to the middle of the player. */
	void EditorPage::SetPreviewViewCenter(float x, float y)
	{
		if (this->previewPicture == nullptr)
			return;
		x = std::max(0.0f, std::min(1.0f, x));
		y = std::max(0.0f, std::min(1.0f, y));
		Rect base = this->GetPreviewBaseImageBounds();
		float width = base.width * this->previewZoom;
		float height = base.height * this->previewZoom;
		this->previewPanX = (0.5f - x) * width;
		this->previewPanY = (0.5f - y) * height;
		this->UpdatePreviewView();
	}

	bool EditorPage::OnMouseWheel(const MouseEventArgs& e)
	{
		if ((GetKeyState(VK_CONTROL) & 0x8000) == 0)
			return false;
		if (this->previewPicture == nullptr || this->previewPanel == nullptr)
			return false;
		const Rect& stage = this->previewPicture->bounds;
		Rect onPage(this->previewPanel->bounds.x + stage.x, this->previewPanel->bounds.y + stage.y, stage.width, stage.height);
		if (onPage.Contains(e.location) == false)
			return false;
		int steps = e.wheelDelta / WHEEL_DELTA;
		if (steps == 0)
			steps = e.wheelDelta > 0 ? 1 : -1;
		float next = this->previewZoom * std::pow(1.12f, (float)steps);
		this->SetPreviewZoomAt(next, Point(e.location.x - onPage.x, e.location.y - onPage.y));
		return true;
	}

	void EditorPage::SetShortsPlatform(int platform)
	{
		this->shortsPlatform = std::max(0, std::min(3, platform));
		this->UpdatePreviewScaling();
		this->Invalidate();
	}

	void EditorPage::SetHardwareDecoder(MediaHardwareDecoder decoder)
	{
		if (this->hardwareDecoder == decoder)
			return;
		this->hardwareDecoder = decoder;
		SetMediaHardwareDecoder(decoder);
		this->UpdateAccelerationDetails();

		/* Restart or re-decode the current picture through the newly selected decoder. */
		if (this->isPlaying && this->timeline != nullptr)
		{
			this->RestartPlayback();
		}
		else if (this->previewShowsSource)
		{
			this->PreviewSourceFrame();
			if (this->sourceAnimating)
			{
				const EditorMediaItem* item = this->mediaList != nullptr ? this->mediaList->GetItem(this->previewSourceItem) : nullptr;
				if (item != nullptr && item->asset != nullptr)
				{
					int width = 0;
					int height = 0;
					this->GetSourceSize(width, height);
					this->frameStream.Stop();
					if (this->frameStream.Start(item->asset->info.path, item->asset->info, this->previewSourceSeconds, width, height, 15))
					{
						this->sourceStreamClock = GetTickCount64();
						this->sourceAnimStartClock = this->sourceStreamClock - (ULONGLONG)(this->previewSourceSeconds * 1000.0);
					}
				}
			}
		}
		else if (this->timeline != nullptr)
		{
			this->SchedulePreview(this->timeline->GetPlayheadSeconds());
		}
		this->Invalidate();
	}

	void EditorPage::SetHardwareEncoder(MediaHardwareEncoder encoder)
	{
		if (this->hardwareEncoder == encoder)
			return;
		this->hardwareEncoder = encoder;
		SetMediaHardwareEncoder(encoder);
		this->UpdateAccelerationDetails();
		this->Invalidate();
	}

	void EditorPage::SetExportCodec(MediaVideoExportCodec codec)
	{
		if (this->exportCodec == codec)
			return;
		this->exportCodec = codec;
		this->UpdateAccelerationDetails();
		this->Invalidate();
	}

	std::wstring EditorPage::GetAccelerationDetailsText() const
	{
		std::wstring decoder = GetMediaHardwareDecoderActiveLabel(this->hardwareDecoder);
		std::wstring encoder = GetMediaHardwareEncoderActiveLabel(this->hardwareEncoder, this->exportCodec);
		return decoder + L" · " + encoder;
	}

	void EditorPage::UpdateAccelerationDetails()
	{
		if (this->detailsPanel != nullptr)
			this->detailsPanel->SetAccelerationText(this->GetAccelerationDetailsText());
	}

	void EditorPage::StopSourceAnimation()
	{
		if (this->sourceAnimating == false)
			return;
		this->sourceAnimating = false;
		this->frameStream.Stop();
	}

	std::vector<std::wstring> ChooseMediaFiles(HWND owner, int kind, bool isMultiple)
	{
		std::vector<wchar_t> buffer(65536, L'\0');
		OPENFILENAMEW dialog = {};
		dialog.lStructSize = sizeof(dialog);
		dialog.hwndOwner = owner;
		std::wstring filter = MakeFileFilter(kind);
		dialog.lpstrFilter = filter.c_str();
		dialog.nFilterIndex = 1;
		dialog.lpstrFile = buffer.data();
		dialog.nMaxFile = (DWORD)buffer.size();
		std::wstring dialogTitle = Tr(L"Import media");
		dialog.lpstrTitle = dialogTitle.c_str();
		dialog.Flags = (isMultiple ? OFN_ALLOWMULTISELECT : 0) | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
		if (GetOpenFileNameW(&dialog) == FALSE)
			return {};

		std::vector<std::wstring> paths;
		const wchar_t* cursor = buffer.data();
		std::wstring first = cursor;
		cursor += first.size() + 1;
		if (*cursor == L'\0')
		{
			paths.push_back(first);
		}
		else
		{
			while (*cursor != L'\0')
			{
				std::wstring name = cursor;
				cursor += name.size() + 1;
				paths.push_back(first + L"\\" + name);
			}
		}

		return paths;
	}

	void EditorPage::ImportMedia()
	{
		this->ImportMediaFiles(ChooseMediaFiles(this->window != nullptr ? this->window->GetHandle() : nullptr, -1, true));
	}

	int EditorPage::GetMediaCount() const
	{
		return this->mediaList != nullptr ? this->mediaList->GetItemCount() : 0;
	}

	void EditorPage::ApplyPreviewFrame(const MediaDecodedFrame& frame)
	{
		if (this->previewPicture == nullptr || frame.width <= 0 || frame.height <= 0)
			return;

		bool showGrid = false;
		if (this->previewShowsSource && this->mediaList != nullptr)
		{
			const EditorMediaItem* item = this->mediaList->GetItem(this->previewSourceItem);
			showGrid = item != nullptr && item->asset != nullptr && item->asset->info.hasAlpha && item->asset->info.mediaType != MediaType::Audio;
		}

		this->previewPicture->showTransparencyGrid = showGrid;
		this->previewPicture->isVideo = showGrid == false;
		this->previewPicture->LoadFromPixels(frame.width, frame.height, frame.pixels);
		this->previewPicture->Invalidate();
		if (this->emptyAreasOverlay != nullptr)
		{
			this->emptyAreasOverlay->ClearMask();
			this->emptyAreasOverlay->visible = false;
		}
		if (this->previewMinimap != nullptr)
			this->previewMinimap->SetPicture(frame.width, frame.height, frame.pixels);
		this->scopes->SetPicture(frame.pixels, frame.width, frame.height, this->isPlaying);
	}

	void EditorPage::ToggleFullscreen()
	{
		if (this->isFullscreen == false)
		{
			this->detailsBeforeFullscreen = this->detailsVisible;
			this->isFullscreen = true;
		}
		else
		{
			this->isFullscreen = false;
			this->detailsVisible = this->detailsBeforeFullscreen;
		}

		if (this->onFullscreenChanged)
			this->onFullscreenChanged();
		this->LayoutChildren();
		this->Invalidate();
	}

	void EditorPage::ToggleMediaPanel()
	{
		if (this->isFullscreen)
			return;

		this->mediaPanelVisible = !this->mediaPanelVisible;
		this->LayoutChildren();
		this->Invalidate();
	}

	void EditorPage::RenameProject(const std::wstring& name)
	{
		std::wstring value = name;
		size_t first = value.find_first_not_of(L" \t\r\n");
		size_t last = value.find_last_not_of(L" \t\r\n");
		if (first == std::wstring::npos)
			value = this->projectName;
		else
			value = value.substr(first, last - first + 1);
		if (value.empty())
			value = Tr(L"Untitled project");

		this->projectName = value;
		if (this->projectTitle != nullptr)
			this->projectTitle->SetProjectName(value);
		if (this->detailsPanel != nullptr)
			this->detailsPanel->SetProjectName(value);
		this->MarkChanged();
		this->LayoutChildren();
		this->Invalidate();
	}

	void EditorPage::DeleteSelectedMedia()
	{
		if (this->mediaList == nullptr)
			return;

		this->StopSourceAnimation();
		if (this->isPlaying)
			this->StopPlayback(false);
		this->LeaveSourcePreview();
		this->mediaList->RemoveSelected();
		this->LeaveSourcePreview();
		this->MarkChanged();
		this->UpdateTimecode(this->timeline->GetPlayheadSeconds());
	}

	/* Runs an action whose keyboard shortcut matches the key event; returns true when the key was consumed. */
	bool EditorPage::HandleHotkey(const KeyEventArgs& e)
	{
		if (this->tour->visible)
			return this->visible && this->tour->HandleKey(e.virtualKey);

		if (this->isBuilt == false || this->visible == false)
			return false;
		if (this->projectTitle != nullptr && this->projectTitle->IsEditing())
			return false;

		/* After Tab the arrow keys, Enter and Space are for the control with the focus. A click with the mouse gives them back to the player. */
		Control* focus = this->window != nullptr ? this->window->GetFocusControl() : nullptr;

		/* Tab alone shows and hides the media panel. Ctrl+Tab goes into the controls, and from then on Tab goes on. With a screen reader it always does. */
		if (e.virtualKey == VK_TAB && e.alt == false && this->window != nullptr && (e.control || (focus != nullptr && focus->IsFocusVisible()) || Accessibility::IsScreenReaderRunning()))
		{
			this->window->FocusNext(e.shift == false);
			return true;
		}
		if (focus != nullptr && focus->IsFocusVisible() && e.control == false && e.alt == false)
		{
			static const int keys[] = { VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_HOME, VK_END, VK_PRIOR, VK_NEXT, VK_RETURN, VK_SPACE, VK_DELETE, 'F', 'K', VK_OEM_4, VK_OEM_6 };
			if (std::find(std::begin(keys), std::end(keys), e.virtualKey) != std::end(keys) && focus->OnKeyDown(e))
				return true;
		}

		if (this->isCameraMode && e.virtualKey >= '1' && e.virtualKey <= '9' && e.control == false && e.shift == false && e.alt == false)
		{
			this->ChooseCamera(e.virtualKey - '1');
			return true;
		}

		int actionIndex = this->hotkeys.FindAction(e);
		if (actionIndex < 0 && e.virtualKey == VK_DELETE && e.control == false && e.alt == false)
		{
			this->DeleteSelection();
			return true;
		}
		if (actionIndex < 0 && e.virtualKey == 'Y' && e.control && e.shift == false && e.alt == false)
		{
			this->Redo();
			return true;
		}
		if (actionIndex < 0)
			return false;

		const std::vector<HotkeyActionInfo>& actions = GetHotkeyActions();
		if (actionIndex >= (int)actions.size())
			return false;

		switch (actions[actionIndex].action)
		{
			case HotkeyAction::ZoomIn: this->timeline->Zoom(1.4f); return true;
			case HotkeyAction::ZoomOut: this->timeline->Zoom(1.0f / 1.4f); return true;
			case HotkeyAction::FitTimeline: this->timeline->Fit(); return true;
			case HotkeyAction::MagnetMainTrack: this->timeline->ToggleMagnet(); return true;
			case HotkeyAction::SnapToggle: this->timeline->ToggleSnap(); return true;
			case HotkeyAction::Split: this->SplitSelection(); return true;
			case HotkeyAction::SplitAll: this->SplitEverything(); return true;
			case HotkeyAction::DeleteLeft: this->TrimToPlayhead(true); return true;
			case HotkeyAction::DeleteRight: this->TrimToPlayhead(false); return true;
			case HotkeyAction::LastTrimPoint: this->GoToCut(-1); return true;
			case HotkeyAction::NextTrimPoint: this->GoToCut(1); return true;
			case HotkeyAction::ExtractAudio: this->DetachSound(); return true;
			case HotkeyAction::Freeze: this->FreezeFrame(); return true;
			case HotkeyAction::SelectTool: this->timeline->SetTool(TimelineTool::Select); return true;
			case HotkeyAction::SplitTool: this->timeline->SetTool(TimelineTool::Split); return true;
			case HotkeyAction::SlipTool: this->timeline->SetTool(TimelineTool::Slip); return true;
			case HotkeyAction::SlideTool: this->timeline->SetTool(TimelineTool::Slide); return true;
			case HotkeyAction::SelectEverything: this->timeline->SelectSide(0); return true;
			case HotkeyAction::SelectLeft: this->timeline->SelectSide(-1); return true;
			case HotkeyAction::SelectRight: this->timeline->SelectSide(1); return true;
			case HotkeyAction::Marker: this->timeline->ToggleMarker(); return true;
			case HotkeyAction::Group: this->GroupSelection(true); return true;
			case HotkeyAction::Compound: this->MakeCompound(); return true;
			case HotkeyAction::PreparePreview: this->PreparePreview(); return true;
			case HotkeyAction::Ungroup: this->GroupSelection(false); return true;
			case HotkeyAction::ToggleAxis: this->timeline->ToggleAxis(); return true;
			case HotkeyAction::ToggleLink:
			{
				LinkSettings links = this->timeline->GetLinks();
				links.isOn = links.isOn == false;
				this->timeline->SetLinks(links);
				return true;
			}
			case HotkeyAction::ToggleClip: this->ToggleClip(); return true;
			case HotkeyAction::SelectRange: this->SelectClipRange(); return true;
			case HotkeyAction::AddKeyframe: this->AddKeyframes(); return true;
			case HotkeyAction::SpeedPanel: this->clipPanel->ShowPage(ClipPage::Speed); return true;
			case HotkeyAction::Copy: this->CopySelection(); return true;
			case HotkeyAction::Cut: this->CutSelection(); return true;
			case HotkeyAction::Paste: this->PasteSelection(); return true;
			case HotkeyAction::CopyParams: this->CopySelection(); return true;
			case HotkeyAction::PasteAttributes: this->PasteAttributes(); return true;
			case HotkeyAction::Redo: this->Redo(); return true;
			case HotkeyAction::Save: this->SaveProject(); return true;
			case HotkeyAction::SaveAs: this->SaveProjectAs(); return true;
			case HotkeyAction::OpenProject:
				if (this->onOpenProject)
					this->onOpenProject(L"");
				return true;
			case HotkeyAction::ExportFrame: this->ExportCurrentFrame(); return true;
			case HotkeyAction::VolumeUp: this->ChangeVolume(1.0f); return true;
			case HotkeyAction::VolumeDown: this->ChangeVolume(-1.0f); return true;
			case HotkeyAction::OpenFileFolder: this->ShowSelectedFile(); return true;
			case HotkeyAction::VoiceOver: this->RecordMedia(); return true;

			case HotkeyAction::PrevFrame:
				if (this->timeline != nullptr)
					this->StepFrames(-1);
				return true;

			case HotkeyAction::NextFrame:
				if (this->timeline != nullptr)
					this->StepFrames(1);
				return true;

			case HotkeyAction::StepBackward:
				if (this->timeline != nullptr)
					this->StepFrames(-5);
				return true;

			case HotkeyAction::StepForward:
				if (this->timeline != nullptr)
					this->StepFrames(5);
				return true;

			case HotkeyAction::FirstFrame:
				if (this->timeline != nullptr)
					this->timeline->SetPlayheadSeconds(0.0f);
				return true;

			case HotkeyAction::LastFrame:
				if (this->timeline != nullptr)
					this->timeline->SetPlayheadSeconds(this->timeline->GetTotalSeconds());
				return true;

			case HotkeyAction::SlideLeft: this->Shuttle(-1); return true;
			case HotkeyAction::SlideStop: this->Shuttle(0); return true;
			case HotkeyAction::SlideRight: this->Shuttle(1); return true;

			case HotkeyAction::PlayPause:
				this->TogglePlayback();
				return true;

			case HotkeyAction::ToggleFullscreen:
			case HotkeyAction::Fullscreen:
				this->ToggleFullscreen();
				return true;

			case HotkeyAction::ExitFullscreen:
				if (this->isFullscreen)
				{
					this->ToggleFullscreen();
					return true;
				}
				return false;

			case HotkeyAction::ZoomPlayerIn:
				this->SetPreviewZoom(this->previewZoom + 0.15f);
				return true;

			case HotkeyAction::ZoomPlayerOut:
				this->SetPreviewZoom(this->previewZoom - 0.15f);
				return true;

			case HotkeyAction::ZoomPlayerFit:
				this->SetPreviewZoom(1.0f);
				return true;

			case HotkeyAction::DeleteItem:
				this->DeleteSelection();
				return true;

			case HotkeyAction::Undo:
				this->Undo();
				return true;

			case HotkeyAction::Deselect:
				this->timeline->Select(0);
				return true;

			case HotkeyAction::ImportMedia:
				this->ImportMedia();
				return true;

			case HotkeyAction::Export:
				this->ExportVideo();
				return true;

			case HotkeyAction::NewProject:
				if (this->onNewProject)
					this->onNewProject();
				return true;

			case HotkeyAction::ToggleMediaPanel:
				this->ToggleMediaPanel();
				return true;

			case HotkeyAction::Exit:
				SettingsDialog::isQuitting = true;
				if (this->window != nullptr)
					this->window->Close();
				return true;

			default:
				return false;
		}
	}

	void EditorPage::ResetProjectSettings()
	{
		this->StopPlayback(false);
		this->SetLayoutScheme(0);
		this->timeline->Reset();
		this->UpdateAccelerationDetails();
		this->previewQuality = 0;
		this->previewZoom = 1.0f;
		this->previewPanX = 0.0f;
		this->previewPanY = 0.0f;
		this->previewAspect = 0;
		this->shortsPlatform = 0;
		this->UpdatePreviewScaling();
		this->OnSceneEdited(true);
		this->Invalidate();
	}

	/* Builds a safe default file name from the project title and appends the extension. */
	static std::wstring MakeExportFileName(const std::wstring& projectName, const wchar_t* extension)
	{
		return SanitizeExportBaseName(projectName) + extension;
	}

	void EditorPage::ExportVideo()
	{
		if (this->timeline == nullptr || (this->timeline->GetScene().clips.empty() && this->timeline->GetScene().items.empty()))
		{
			ShowMessage(this->window, Tr(L"Add clips to the timeline to export a video."), Tr(L"Video export"), MB_OK | MB_ICONINFORMATION);
			return;
		}
		if (this->exportJob)
		{
			ShowMessage(this->window, Tr(L"An export is already running. Wait until it's done or cancel it."), Tr(L"Video export"), MB_OK | MB_ICONINFORMATION);
			return;
		}

		this->ShowExportSettingsPopup();
	}

	void EditorPage::ExportCurrentFrame()
	{
		HWND owner = this->window != nullptr ? this->window->GetHandle() : nullptr;
		MediaDecodedFrame frame;
		if (this->GetCurrentPreviewFrame(1920, 1080, frame) == false)
		{
			ShowMessage(this->window, Tr(L"There's no frame to export. Add a clip to the timeline or select a media file."), Tr(L"Frame export"), MB_OK | MB_ICONINFORMATION);
			return;
		}

		wchar_t fileBuffer[MAX_PATH] = {};
		std::wstring suggested = MakeExportFileName(this->projectName, L".png");
		wcsncpy_s(fileBuffer, suggested.c_str(), _TRUNCATE);
		OPENFILENAMEW dialog = {};
		dialog.lStructSize = sizeof(dialog);
		dialog.hwndOwner = owner;
		std::wstring filter = MakeFileFilter({ { Tr(L"PNG picture"), L"*.png" }, { Tr(L"JPEG picture"), L"*.jpg;*.jpeg" } });
		dialog.lpstrFilter = filter.c_str();
		dialog.nFilterIndex = 1;
		dialog.lpstrFile = fileBuffer;
		dialog.nMaxFile = (DWORD)(sizeof(fileBuffer) / sizeof(fileBuffer[0]));
		dialog.lpstrDefExt = L"png";
		std::wstring dialogTitle = Tr(L"Export the current frame");
		dialog.lpstrTitle = dialogTitle.c_str();
		dialog.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
		if (GetSaveFileNameW(&dialog) == FALSE)
			return;

		/* The kind that's chosen in the list decides unless the name says something else. */
		std::wstring file = fileBuffer;
		std::wstring ending = file.substr(std::min(file.size(), file.find_last_of(L".")));
		bool isJpeg = _wcsicmp(ending.c_str(), L".jpg") == 0 || _wcsicmp(ending.c_str(), L".jpeg") == 0;
		if (isJpeg == false && dialog.nFilterIndex == 2)
		{
			file = file.substr(0, file.size() - ending.size()) + L".jpg";
			isJpeg = true;
		}
		wcsncpy_s(fileBuffer, file.c_str(), _TRUNCATE);

		std::wstring error;
		if ((isJpeg ? SaveMediaFrameToJpeg(frame, fileBuffer) : SaveMediaFrameToPng(frame, fileBuffer, &error)) == false)
		{
			ShowMessage(this->window, error.empty() ? Tr(L"Couldn't save the frame.") : error, Tr(L"Frame export"), MB_OK | MB_ICONWARNING);
			return;
		}
		ShowMessage(this->window, Tr(L"Frame saved:\n") + std::wstring(fileBuffer), Tr(L"Frame export"), MB_OK | MB_ICONINFORMATION);
	}

	/* Takes everything an export needs from the timeline. */
	bool EditorPage::PrepareExport(const EditorExportRequest& request, QueuedExport& prepared)
	{
		if (this->timeline == nullptr)
			return false;

		this->StopPlayback(false);
		this->StopSourceAnimation();

		MediaExportProject project = this->CreateExportProject(request.videoEnabled == false || request.subtitlesIndex != 1);
		if (project.clips.empty() && project.durationSeconds <= 0.0)
			return false;

		/* Nothing may be written over a file that's needed for the export. */
		std::set<std::wstring> sources;
		auto toLower = [](std::wstring text)
		{
			std::transform(text.begin(), text.end(), text.begin(), [](wchar_t character) { return (wchar_t)std::towlower(character); });
			return text;
		};
		for (const EditorMediaItem& item : this->mediaList->GetItems())
		{
			if (item.asset != nullptr)
				sources.insert(toLower(item.asset->info.path));
		}
		std::vector<std::wstring> files = GetExportFiles(request);
		for (const std::wstring& file : files)
		{
			if (sources.find(toLower(file)) != sources.end())
			{
				ShowMessage(this->window, Tr(L"This file is used in the project itself. Choose another name or folder.") + L"\n\n" + file, Tr(L"Export"), MB_OK | MB_ICONWARNING);
				return false;
			}
		}
		SHCreateDirectoryExW(nullptr, request.directory.c_str(), nullptr);
		if (request.videoEnabled && request.subtitlesIndex > 0 && this->WriteExportSubtitles(files.back()) == false)
		{
			ShowMessage(this->window, Tr(L"Couldn't save the file.") + L"\n\n" + files.back(), Tr(L"Subtitles"), MB_OK | MB_ICONWARNING);
			return false;
		}

		prepared.request = request;
		prepared.aspect = (double)this->GetPreviewAspectRatio();
		prepared.projectName = this->projectName;
		this->GetShownFrame(prepared.picture);
		prepared.project = std::move(project);
		return true;
	}

	void EditorPage::StartExport(const EditorExportRequest& request)
	{
		EditorExportRequest unique = request;
		unique.name = FindAvailableExportName(unique, this->GetReservedExportFiles());
		QueuedExport prepared;
		if (this->PrepareExport(unique, prepared))
			this->RunExport(prepared);
	}

	void EditorPage::RunExport(const QueuedExport& prepared)
	{
		const EditorExportRequest& request = prepared.request;
		const MediaExportProject& project = prepared.project;
		const MediaDecodedFrame& previewFrame = prepared.picture;
		double aspect = prepared.aspect;
		double duration = project.durationSeconds;

		auto job = std::make_shared<EditorExportJob>();
		job->request = request;
		job->outputDirectory = request.directory;
		job->estimatedSizeMB = EstimateExportSizeMB(request, aspect, duration);
		this->exportJob = job;
		this->exportPreviewSerial = 0;
		if (this->window != nullptr)
		{
			HWND hwnd = this->window->GetHandle();
			TaskbarStatus::Get().ClearOverlay(hwnd);
			TaskbarStatus::Get().SetProgress(hwnd, 0.0f);
		}
		this->frameLoader.SetFilmstripsPaused(true); // Decoding filmstrips would take the cores the export needs.
		std::shared_ptr<MediaExportProject> projectCopy = std::make_shared<MediaExportProject>(project);
		auto publishPreview = [job](const std::vector<BYTE>& pixels, int width, int height, double)
		{
			if (pixels.empty() || width <= 0 || height <= 0)
				return;
			std::lock_guard<std::mutex> lock(job->previewMutex);
			job->previewPixels = pixels;
			job->previewWidth = width;
			job->previewHeight = height;
			job->previewSerial++;
		};

		job->worker = std::thread([job, projectCopy, request, aspect, publishPreview]()
		{
			int taskCount = (request.videoEnabled ? 1 : 0) + (request.gifEnabled ? 1 : 0) + (request.apngEnabled ? 1 : 0) + (request.IsOnlySound() ? 1 : 0);
			if (taskCount == 0)
			{
				job->result.ok = false;
				job->result.error = Tr(L"No export format is selected");
				job->finished.store(true);
				return;
			}

			std::wstring baseName = SanitizeExportBaseName(request.name);
			std::wstring directory = EnsureTrailingSeparator(request.directory);
			std::wstring encoderLabel;
			std::wstring codecLabels;
			std::wstring firstError;
			bool allOk = true;
			bool cancelled = false;
			int taskIndex = 0;

			auto appendCodec = [&codecLabels](const std::wstring& label)
			{
				if (label.empty())
					return;
				if (codecLabels.empty() == false)
					codecLabels += L" + ";
				codecLabels += label;
			};

			if (request.videoEnabled && cancelled == false)
			{
				job->stageKind.store(0);
				MediaExportSettings videoSettings;
				int resolutionIndex = std::max(0, std::min(5, request.resolutionIndex));
				ComputeExportDimensions(aspect, kExportResolutionSides[resolutionIndex], videoSettings.width, videoSettings.height);
				videoSettings.outputPath = directory + baseName + GetMediaExportExtension((MediaExportContainer)request.formatIndex);
				videoSettings.codec = request.codec;
				videoSettings.color = (MediaExportColor)request.colorIndex;
				videoSettings.lights = (HdrLights)request.lightsIndex;
				videoSettings.encoder = request.encoder;
				videoSettings.frameRate = kExportFrameRateValues[std::max(0, std::min(kExportFrameRateCount - 1, request.frameRateIndex))];
				videoSettings.bitrateMode = std::max(0, std::min(3, request.bitrateMode));
				int customLow = std::max(100, std::min(500000, request.customBitrateKbps));
				int customHigh = std::max(0, std::min(500000, request.customBitrateMaxKbps));
				bool isCustomRange = request.bitrateMode == 3 && request.customRateControl == 1 && customHigh > customLow;
				videoSettings.customBitRateKbps = request.bitrateMode == 4 ? GetExportVideoBitrateKbps(request, videoSettings.width, videoSettings.height) : customLow;
				videoSettings.customBitRateMaxKbps = isCustomRange ? customHigh : 0;
				videoSettings.customCbr = request.bitrateMode == 3 && request.customRateControl == 0;
				videoSettings.maximumBytes = request.bitrateMode == 4 ? request.wantedMegabytes * 1048576ll : 0;
				videoSettings.loudness = kExportLoudnessValues[request.loudnessIndex];
				videoSettings.audioEnabled = request.audioEnabled;
				videoSettings.audioCodec = (MediaExportAudio)request.audioFormatIndex;
				videoSettings.audioBitRateKbps = kExportAudioBitrateValues[std::max(0, std::min(3, request.audioBitrateIndex))];
				videoSettings.container = (MediaExportContainer)request.formatIndex;

				MediaExportResult videoResult;
				int capturedIndex = taskIndex;
				ExportTimelineVideo(*projectCopy, videoSettings, videoResult, &job->cancelRequested, [job, capturedIndex, taskCount](float local)
				{
					job->progress.store((capturedIndex + std::max(0.0f, std::min(1.0f, local))) / (float)taskCount);
				}, publishPreview);
				if (videoResult.cancelled)
				{
					cancelled = true;
				}
				else if (videoResult.ok == false)
				{
					allOk = false;
					if (firstError.empty())
						firstError = videoResult.error;
				}
				else
				{
					encoderLabel = videoResult.encoderLabel;
					appendCodec(videoResult.codecLabel);
				}
				taskIndex++;
			}

			if (request.IsOnlySound())
			{
				job->stageKind.store(3);
				MediaExportSettings soundSettings;
				soundSettings.audioCodec = (MediaExportAudio)request.audioFormatIndex;
				soundSettings.audioBitRateKbps = kExportAudioBitrateValues[std::max(0, std::min(3, request.audioBitrateIndex))];
				soundSettings.loudness = kExportLoudnessValues[request.loudnessIndex];
				soundSettings.outputPath = directory + baseName + GetMediaExportExtension(soundSettings.audioCodec);
				MediaExportResult soundResult;
				ExportTimelineSound(*projectCopy, soundSettings, soundResult, &job->cancelRequested, [job](float local) { job->progress.store(std::max(0.0f, std::min(1.0f, local))); });
				cancelled = soundResult.cancelled;
				allOk = soundResult.ok;
				firstError = soundResult.error;
				encoderLabel = soundResult.encoderLabel;
				appendCodec(soundResult.codecLabel);
			}

			if (request.gifEnabled && cancelled == false)
			{
				job->stageKind.store(1);
				MediaAnimationExportSettings gifSettings;
				gifSettings.outputPath = directory + baseName + L".gif";
				gifSettings.format = MediaAnimationFormat::Gif;
				int resolutionIndex = std::max(0, std::min(3, request.gifResolutionIndex));
				ComputeExportDimensions(aspect, kExportGifResolutionSides[resolutionIndex], gifSettings.width, gifSettings.height);
				gifSettings.frameRate = kExportGifFpsValues[std::max(0, std::min(5, request.gifFrameRateIndex))];
				gifSettings.maxColors = kExportGifColorValues[std::max(0, std::min(2, request.gifColorsIndex))];
				gifSettings.dither = std::max(0, std::min(2, request.gifDitherIndex));
				gifSettings.loopCount = kExportLoopValues[std::max(0, std::min(3, request.gifLoopIndex))];

				MediaExportResult gifResult;
				int capturedIndex = taskIndex;
				ExportTimelineAnimation(*projectCopy, gifSettings, gifResult, &job->cancelRequested, [job, capturedIndex, taskCount](float local)
				{
					job->progress.store((capturedIndex + std::max(0.0f, std::min(1.0f, local))) / (float)taskCount);
				}, publishPreview);
				if (gifResult.cancelled)
				{
					cancelled = true;
				}
				else if (gifResult.ok == false)
				{
					allOk = false;
					if (firstError.empty())
						firstError = L"GIF: " + gifResult.error;
				}
				else
				{
					appendCodec(L"GIF");
				}
				taskIndex++;
			}

			if (request.apngEnabled && cancelled == false)
			{
				job->stageKind.store(2);
				MediaAnimationExportSettings apngSettings;
				apngSettings.outputPath = directory + baseName + L".apng";
				apngSettings.format = MediaAnimationFormat::Apng;
				int resolutionIndex = std::max(0, std::min(4, request.apngResolutionIndex));
				ComputeExportDimensions(aspect, kExportApngResolutionSides[resolutionIndex], apngSettings.width, apngSettings.height);
				apngSettings.frameRate = kExportGifFpsValues[std::max(0, std::min(5, request.apngFrameRateIndex))];
				apngSettings.loopCount = kExportLoopValues[std::max(0, std::min(3, request.apngLoopIndex))];
				apngSettings.prediction = std::max(0, std::min(5, request.apngPredictionIndex));

				MediaExportResult apngResult;
				int capturedIndex = taskIndex;
				ExportTimelineAnimation(*projectCopy, apngSettings, apngResult, &job->cancelRequested, [job, capturedIndex, taskCount](float local)
				{
					job->progress.store((capturedIndex + std::max(0.0f, std::min(1.0f, local))) / (float)taskCount);
				}, publishPreview);
				if (apngResult.cancelled)
				{
					cancelled = true;
				}
				else if (apngResult.ok == false)
				{
					allOk = false;
					if (firstError.empty())
						firstError = L"APNG: " + apngResult.error;
				}
				else
				{
					appendCodec(L"APNG");
				}
				taskIndex++;
			}

			job->result.ok = allOk && cancelled == false;
			job->result.cancelled = cancelled;
			job->result.error = firstError;
			job->result.outputPath = GetExportFiles(request).front();
			job->result.codecLabel = codecLabels;
			if (encoderLabel.empty())
				encoderLabel = request.gifEnabled ? L"GIF" : L"APNG";
			job->result.encoderLabel = encoderLabel;
			if (job->result.ok)
				job->progress.store(1.0f);
			job->finished.store(true);
		});

		auto popup = std::make_unique<EditorExportProgressPopup>(request, aspect, duration, previewFrame, this->projectName);
		popup->onCancel = [this]()
		{
			if (this->exportJob)
				this->exportJob->cancelRequested = true;
		};
		popup->onDismiss = [this]()
		{
			if (this->exportJob && this->exportJob->finished.load() == false)
			{
				this->exportJob->cancelRequested = true;
				return;
			}
			if (this->window != nullptr)
				this->window->ClosePopup();
		};
		popup->popupClosedCallback = [this]()
		{
			this->exportProgressPopup = nullptr;
			if (this->window != nullptr)
				TaskbarStatus::Get().ClearOverlay(this->window->GetHandle());
			if (this->exportJob && this->exportJob->finished.load() == false)
			{
				this->exportJob->dismissed = true;
				this->exportJob->cancelRequested = true;
			}
		};

		this->exportProgressPopup = popup.get();
		popup.release()->Show(this->window);
		this->Invalidate();
	}

	/* Polls the background export worker from the UI timer and updates the progress dialog until the user closes it. */
	void EditorPage::PollExportJob()
	{
		if (this->exportJob == nullptr)
			return;

		std::shared_ptr<EditorExportJob> job = this->exportJob;
		if (job->finished.load())
		{
			if (job->worker.joinable())
				job->worker.join();
			this->frameLoader.SetFilmstripsPaused(false);
			if (job->result.ok)
			{
				if (job->request.videoEnabled)
					this->SaveCoverBeside(job->result.outputPath);
				PlayExportFinishedSound(); // The soft ding that says the file is ready.
			}

			/* The taskbar shows a yellow check and flashes until the user looks at the window. */
			if (this->window != nullptr)
			{
				HWND hwnd = this->window->GetHandle();
				if (job->result.ok)
					TaskbarStatus::Get().ShowFinished(hwnd, Tr(L"Export finished"));
				else
				{
					TaskbarStatus::Get().ClearProgress(hwnd);
					TaskbarStatus::Get().ClearOverlay(hwnd);
				}
			}
			if (this->exportProgressPopup != nullptr)
			{
				std::wstring status;
				if (job->result.ok)
					status = Tr(L"Export finished");
				else if (job->result.cancelled)
					status = Tr(L"Export canceled");
				else
					status = Tr(L"Error: ") + (job->result.error.empty() ? std::wstring(Tr(L"the export failed")) : job->result.error);
				this->exportProgressPopup->filePath = job->result.outputPath;
				double bytes = 0.0;
				for (const std::wstring& file : GetExportFiles(job->request))
				{
					WIN32_FILE_ATTRIBUTE_DATA data = {};
					if (GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data) != FALSE)
						bytes += data.nFileSizeHigh * 4294967296.0 + data.nFileSizeLow;
				}
				if (job->result.ok)
					this->exportProgressPopup->SetFileSize(bytes / 1048576.0);
				{
					std::vector<BYTE> pixels;
					int previewWidth = 0;
					int previewHeight = 0;
					long long serial = 0;
					{
						std::lock_guard<std::mutex> lock(job->previewMutex);
						serial = job->previewSerial;
						if (serial != this->exportPreviewSerial)
						{
							pixels = job->previewPixels;
							previewWidth = job->previewWidth;
							previewHeight = job->previewHeight;
						}
					}
					if (serial != this->exportPreviewSerial)
					{
						this->exportPreviewSerial = serial;
						this->exportProgressPopup->SetPicture(previewWidth, previewHeight, pixels);
					}
				}
				this->exportProgressPopup->SetState(status, job->result.ok ? 1.0f : job->progress.load(), true, job->result.ok);
				this->exportProgressPopup->Invalidate();
			}
			bool isCanceled = job->result.cancelled;
			this->exportJob.reset();
			this->Invalidate();
			if (this->isQueueRunning)
			{
				this->queueDoneCount++;
				if (isCanceled || this->exportQueue.empty())
					this->isQueueRunning = false;
				else
				{
					if (this->exportProgressPopup != nullptr && this->window != nullptr)
						this->window->ClosePopup(this->exportProgressPopup);
					this->exportProgressPopup = nullptr;
					this->StartNextExport();
				}
			}
			this->UpdateExportButton();
			return;
		}

		float progress = job->progress.load();
		if (this->window != nullptr)
			TaskbarStatus::Get().SetProgress(this->window->GetHandle(), progress);
		if (this->exportProgressPopup != nullptr)
		{
			/* The newest picture of what's being made right now. */
			std::vector<BYTE> pixels;
			int previewWidth = 0;
			int previewHeight = 0;
			long long serial = 0;
			{
				std::lock_guard<std::mutex> lock(job->previewMutex);
				serial = job->previewSerial;
				if (serial != this->exportPreviewSerial)
				{
					pixels = job->previewPixels;
					previewWidth = job->previewWidth;
					previewHeight = job->previewHeight;
				}
			}
			if (serial != this->exportPreviewSerial)
			{
				this->exportPreviewSerial = serial;
				this->exportProgressPopup->SetPicture(previewWidth, previewHeight, pixels);
			}

			std::wstring status;
			if (job->cancelRequested.load())
			{
				status = Tr(L"Canceling the export...");
			}
			else
			{
				int kind = job->stageKind.load();
				if (kind == 0)
				{
					std::wstring codecName = kExportCodecNames[(int)job->request.codec];
					status = Tr(L"Encoding: ") + GetMediaHardwareEncoderActiveLabel(job->request.encoder, job->request.codec) + L" · " + codecName;
				}
				else if (kind == 3)
				{
					status = Tr(L"Exporting the sound...");
				}
				else if (kind == 1)
				{
					status = Tr(L"Exporting the GIF...");
				}
				else
				{
					status = Tr(L"Exporting the APNG...");
				}
			}
			/* The time left follows the speed of the last few seconds, not the average since the start, which is off while the first frames are prepared. */
			double elapsed = (GetTickCount64() - job->startTime) / 1000.0;
			if (elapsed - job->estimateTime >= 0.5)
			{
				double step = elapsed - job->estimateTime;
				float change = progress - job->estimateProgress;
				if (step > 0.05 && change > 0.0f)
				{
					double speed = change / step;
					job->estimateSpeed = job->estimateSpeed <= 0.0 ? speed : job->estimateSpeed * 0.7 + speed * 0.3;
				}
				job->estimateTime = elapsed;
				job->estimateProgress = progress;
			}
			if (progress > 0.01f && elapsed > 3.0 && job->cancelRequested.load() == false && job->estimateSpeed > 0.0001)
			{
				int remaining = (int)std::ceil((1.0 - progress) / job->estimateSpeed);
				if (remaining > 0)
					status += L" \u00B7 " + Tr(L"Time left: ") + (remaining < 60 ? std::to_wstring(remaining) + Tr(L" s") : std::to_wstring((remaining + 30) / 60) + Tr(L" min"));
			}
			this->exportProgressPopup->SetState(status, progress, false, false);
			this->exportProgressPopup->Invalidate();
		}
	}

	void EditorPage::ShowHotkeysDialog()
	{
		if (this->window == nullptr)
			return;

		auto dialog = std::make_unique<HotkeysDialog>(this->hotkeys);
		dialog->onSave = [this](const HotkeySettings& settings)
		{
			this->hotkeys = settings;
			this->hotkeys.Save();
		};
		HotkeysDialog* rawDialog = dialog.release();
		rawDialog->ShowAt(this->window);
	}

	void EditorPage::LayoutPreviewPanel()
	{
		if (this->previewPanel == nullptr)
			return;

		float w = this->previewPanel->bounds.width;
		float h = this->previewPanel->bounds.height;
		if (w <= 0.0f || h <= 0.0f)
			return;

		const float padding = 12.0f;
		const float buttonH = 28.0f;
		float titleH = this->previewPanel->GetTitleHeight();
		this->previewMoreButton->SetBounds(w - 8.0f - buttonH, 4.0f, buttonH, buttonH);

		float contentW = std::max(40.0f, w - padding * 2.0f);
		float transportH = 44.0f;
		float transportY = h - transportH;
		float stageTop = titleH + 4.0f;
		float stageH = std::max(40.0f, transportY - stageTop);

		/* The stage is the whole room between the title and the buttons. The picture fits inside it, and the rest is the panel's color. */
		float aspect = std::max(0.2f, std::min(5.0f, this->GetPreviewAspectRatio()));
		float pw = contentW;
		float ph = pw / aspect;
		if (ph > stageH)
		{
			ph = stageH;
			pw = ph * aspect;
		}

		pw = std::max(1.0f, std::round(pw));
		ph = std::max(1.0f, std::round(ph));
		this->previewPicture->SetBounds(std::round(padding), std::round(stageTop), std::max(1.0f, std::round(contentW)), std::max(1.0f, std::round(stageH)));
		this->itemsLayer->SetBounds(this->previewPicture->bounds);
		if (this->emptyAreasOverlay != nullptr)
			this->emptyAreasOverlay->SetBounds(this->previewPicture->bounds);
		if (this->platformOverlay != nullptr)
		{
			this->platformOverlay->SetBounds(this->previewPicture->bounds);
			this->platformOverlay->visible = this->previewAspect == 7 && this->shortsPlatform > 0;
		}


		/*
			The buttons on the right. In a narrow panel they first come closer together, then the total time and the aspect ratio go.
			The play button is in the middle of the panel as long as nothing is in its way.
		*/
		const float playSize = 32.0f;
		const float buttonGap = 4.0f;
		Font timeFont = Typography::GetFont(TextStyle::Caption);
		std::wstring widest = this->isTimecodeWide ? L"00:00:00:000" : L"00:00:00:00"; // From 100 pictures a second on their numbers have three digits.
		float currentW = std::ceil(Graphics::MeasureText(widest, timeFont).width) + 4.0f;
		float totalW = std::ceil(Graphics::MeasureText(L"/ " + widest, timeFont).width) + 4.0f;
		bool showPlatform = this->previewAspect == 7;
		bool showTotal = true;
		bool showAspect = true;
		float textPadding = 12.0f;
		float qualityW = 0.0f;
		float aspectW = 0.0f;
		float groupW = 0.0f;

		for (int step = 0; step < 4; step++)
		{
			textPadding = step >= 1 ? 8.0f : 12.0f;
			showTotal = step < 2;
			showAspect = step < 3;
			qualityW = this->qualityButton->GetPreferredWidth(textPadding);
			aspectW = std::min(140.0f, this->aspectRatioButton->GetPreferredWidth(textPadding));
			groupW = qualityW + buttonGap + buttonH + buttonGap + buttonH + buttonGap + buttonH + (showAspect ? aspectW + buttonGap : 0.0f) + (showPlatform ? buttonH + buttonGap : 0.0f);
			float needed = currentW + (showTotal ? totalW : 0.0f) + 12.0f + playSize + 12.0f + groupW;
			if (needed <= contentW)
				break;
		}

		float cy = transportY + (transportH - buttonH) * 0.5f;
		float leftEnd = padding + currentW + (showTotal ? totalW : 0.0f);
		float rightStart = w - padding - groupW;
		this->currentTimeLabel->SetBounds(padding, cy, currentW, buttonH);
		this->totalTimeLabel->visible = showTotal;
		this->totalTimeLabel->SetBounds(padding + currentW, cy, totalW, buttonH);

		float playX = (w - playSize) * 0.5f;
		if (playX < leftEnd + 12.0f || playX + playSize > rightStart - 12.0f)
			playX = (leftEnd + rightStart - playSize) * 0.5f;
		this->playButton->SetBounds(std::round(playX), transportY + (transportH - playSize) * 0.5f, playSize, playSize);

		/* Between the play button and the time, or the buttons, wherever there's room. */
		const float meterW = 72.0f;
		float meterLeft = this->playButton->bounds.x - 14.0f - meterW;
		this->levelMeter->visible = meterLeft > leftEnd + 8.0f;
		this->levelMeter->SetBounds(std::round(meterLeft), transportY + (transportH - 11.0f) * 0.5f, meterW, 11.0f);
		float scopeW = std::min(272.0f, std::max(120.0f, pw * 0.42f));
		float scopeH = std::round((scopeW - 16.0f) * 0.5f) + 28.0f;
		this->scopes->SetBounds(padding, std::max(stageTop, transportY - scopeH - 6.0f), scopeW, scopeH);

		/* From left to right: platforms (only for the 9:16 format), quality, zoom, aspect ratio, empty areas, fullscreen. */
		float x = rightStart;
		auto place = [&](Control* control, float width, bool isShown)
		{
			control->visible = isShown;
			if (isShown == false)
				return;

			control->SetBounds(x, cy, width, buttonH);
			x += width + buttonGap;
		};
		place(this->platformButton, buttonH, showPlatform);
		place(this->qualityButton, qualityW, true);
		place(this->fitButton, buttonH, true);
		place(this->aspectRatioButton, aspectW, showAspect);
		place(this->emptyAreasButton, buttonH, true);
		place(this->fullscreenButton, buttonH, true);
		this->UpdatePreviewView();
	}

	void EditorPage::LayoutDetailsPanel()
	{
		float w = this->detailsPanel->bounds.width;
		float h = this->detailsPanel->bounds.height;
		float buttonW = this->editButton->GetPreferredWidth(16.0f);
		this->editButton->SetBounds(w - 12.0f - buttonW, h - 12.0f - 28.0f, buttonW, 28.0f);
	}

	bool EditorPage::IsSettingsPanelShown() const
	{
		return this->detailsPanel->visible || this->itemPanel->visible || this->clipPanel->visible || this->transitionPanel->visible;
	}

	/* The gap beside the media panel, beside the details, above the timeline, or below the player of a tall window. */
	Rect EditorPage::GetEdgeBounds(PanelEdge edge) const
	{
		if (this->isBuilt == false || this->isFullscreen)
			return Rect();

		const Rect& preview = this->previewPanel->bounds;
		const Rect& timeline = this->timeline->bounds;
		switch (edge)
		{
			case PanelEdge::Media:
				if (this->isTall && this->IsSettingsPanelShown() == false)
					return Rect();
				return this->mediaPanelVisible && (this->layoutScheme != 3 || this->isTall) ? Rect(this->leftPanel->bounds.Right(), this->leftPanel->bounds.y, 6.0f, this->leftPanel->bounds.height) : Rect();

			case PanelEdge::Details:
				return this->IsSettingsPanelShown() && this->layoutScheme != 3 && this->isTall == false ? Rect(this->detailsPanel->bounds.x - 6.0f, preview.y, 6.0f, this->detailsPanel->bounds.height) : Rect();

			case PanelEdge::Timeline:
				return Rect(timeline.x, timeline.y - 6.0f, timeline.width, 6.0f);

			case PanelEdge::Player:
				return this->isTall && (this->mediaPanelVisible || this->IsSettingsPanelShown()) ? Rect(preview.x, preview.Bottom(), preview.width, 6.0f) : Rect();

			default:
				return Rect();
		}
	}

	EditorPage::PanelEdge EditorPage::EdgeAt(Point point) const
	{
		for (PanelEdge edge : { PanelEdge::Media, PanelEdge::Details, PanelEdge::Timeline, PanelEdge::Player })
		{
			if (this->GetEdgeBounds(edge).Contains(point))
				return edge;
		}

		return PanelEdge::None;
	}

	void EditorPage::OnMouseMove(const MouseEventArgs& e)
	{
		switch (this->draggedEdge)
		{
			case PanelEdge::Media:
				this->mediaWidth = std::max(1.0f, std::min(e.location.x - this->edgeOffset, this->bounds.width * (this->isTall ? 0.8f : 0.5f)));
				break;

			case PanelEdge::Details:
				this->detailsWidth = std::max(1.0f, std::min(this->edgeOffset - e.location.x, this->bounds.width * 0.5f));
				break;

			case PanelEdge::Timeline:
				this->timelineHeight = std::max(1.0f, this->edgeOffset - e.location.y);
				break;

			case PanelEdge::Player:
				this->playerHeight = std::max(1.0f, e.location.y - this->edgeOffset);
				break;

			default:
			{
				PanelEdge edge = this->EdgeAt(e.location);
				this->cursor = edge == PanelEdge::None ? CursorType::Arrow : edge == PanelEdge::Timeline || edge == PanelEdge::Player ? CursorType::SizeNS : CursorType::SizeWE;
				if (edge != this->hotEdge)
				{
					this->hotEdge = edge;
					this->Invalidate();
				}
				return;
			}
		}

		this->LayoutChildren();
		this->Invalidate();
	}

	void EditorPage::OnMouseLeave()
	{
		this->hotEdge = PanelEdge::None;
		Control::OnMouseLeave();
	}

	bool EditorPage::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return false;

		this->draggedEdge = this->EdgeAt(e.location);
		if (this->draggedEdge == PanelEdge::Media)
			this->edgeOffset = e.location.x - this->leftPanel->bounds.width;
		else if (this->draggedEdge == PanelEdge::Details)
			this->edgeOffset = e.location.x + this->detailsPanel->bounds.width;
		else if (this->draggedEdge == PanelEdge::Timeline)
			this->edgeOffset = e.location.y + this->timeline->bounds.height;
		else if (this->draggedEdge == PanelEdge::Player)
			this->edgeOffset = e.location.y - this->previewPanel->bounds.height;

		this->Invalidate();
		return this->draggedEdge != PanelEdge::None;
	}

	/* What was really possible is kept, so dragging back starts moving right away. */
	void EditorPage::OnMouseUp(const MouseEventArgs&)
	{
		if (this->draggedEdge == PanelEdge::Media && this->mediaWidth > 0.0f)
			this->mediaWidth = this->leftPanel->bounds.width;
		else if (this->draggedEdge == PanelEdge::Details && this->detailsWidth > 0.0f)
			this->detailsWidth = this->detailsPanel->bounds.width;
		else if (this->draggedEdge == PanelEdge::Timeline && this->timelineHeight > 0.0f)
			this->timelineHeight = this->timeline->bounds.height;
		else if (this->draggedEdge == PanelEdge::Player && this->playerHeight > 0.0f)
			this->playerHeight = this->previewPanel->bounds.height;

		this->draggedEdge = PanelEdge::None;
		this->Invalidate();
	}

	void EditorPage::OnCaptureLost()
	{
		this->draggedEdge = PanelEdge::None;
		Control::OnCaptureLost();
	}

	void EditorPage::OnDoubleClick(const MouseEventArgs& e)
	{
		PanelEdge edge = this->EdgeAt(e.location);
		if (edge == PanelEdge::Media)
			this->mediaWidth = 0.0f;
		else if (edge == PanelEdge::Details)
			this->detailsWidth = 0.0f;
		else if (edge == PanelEdge::Timeline)
			this->timelineHeight = 0.0f;
		else if (edge == PanelEdge::Player)
			this->playerHeight = 0.0f;

		this->draggedEdge = PanelEdge::None;
		this->LayoutChildren();
		this->Invalidate();
	}

	/* When the window changes its size, the dialogs stay in the middle of it. Small popups belong to a button that has moved, those are closed. */
	void EditorPage::FitOpenPopup()
	{
		Control* popup = this->window != nullptr && this->visible ? this->window->GetPopup() : nullptr;
		if (popup == nullptr)
			return;

		Size client = this->window->GetLogicalSize();
		if (EditorExportPopup* exportPopup = dynamic_cast<EditorExportPopup*>(popup))
			exportPopup->FitInto(client);
		else if (EditorExportProgressPopup* progressPopup = dynamic_cast<EditorExportProgressPopup*>(popup))
			progressPopup->FitInto(client);
		else if (HotkeysDialog* hotkeysDialog = dynamic_cast<HotkeysDialog*>(popup))
			hotkeysDialog->FitInto(client);
		else
			this->window->ClosePopup();
	}

	void EditorPage::OnBoundsChanged()
	{
		if (this->isBuilt == false)
			return;

		this->LayoutChildren();
		this->FitOpenPopup();
	}
}
