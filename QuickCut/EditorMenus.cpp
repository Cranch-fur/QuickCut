#include "Editor.h"

#include "AgentDialog.h"
#include "EditorParts.h"
#include "Settings.h"
#include "SettingsDialog.h"
#include "Templates.h"

#include <algorithm>






/* The menus of the editor and the popups that open from its buttons. */
namespace QuickCut
{
	using namespace LightWinUI3;
	using namespace EditorParts;

	static MenuItem MakeEditorMenuItem(const std::wstring& text, std::function<void()> onClick = nullptr, bool enabled = true, bool checkable = false, bool checked = false)
	{
		MenuItem item = MenuItem::Create(text, std::move(onClick));
		item.enabled = enabled;
		item.checkable = checkable;
		item.checked = checked;
		return item;
	}

	static MenuItem MakeEditorSubMenu(const std::wstring& text, const std::vector<MenuItem>& children)
	{
		MenuItem item = MenuItem::Create(text);
		item.children = children;
		return item;
	}


	std::vector<MenuItem> EditorPage::BuildMainMenuItems()
	{
		auto withShortcut = [this](MenuItem item, HotkeyAction action)
		{
			item.shortcut = FormatHotkeyBinding(this->hotkeys.GetBinding(action), true);
			return item;
		};

		bool hasSelection = this->timeline->GetSelectedId() != 0;
		std::vector<MenuItem> fileItems;
		fileItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"New project"), [this]() { if (this->onNewProject) this->onNewProject(); }), HotkeyAction::NewProject));
		fileItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Open a project..."), [this]() { if (this->onOpenProject) this->onOpenProject(L""); }), HotkeyAction::OpenProject));
		fileItems.push_back(MenuItem::Separator());
		fileItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Import"), [this]() { this->ImportMedia(); }), HotkeyAction::ImportMedia));
		fileItems.push_back(MakeEditorMenuItem(Tr(L"Import subtitles..."), [this]() { this->ImportSubtitles(); }));
		fileItems.push_back(MenuItem::Separator());
		fileItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Save now"), [this]() { this->SaveProject(); }, this->projectPath.empty() == false), HotkeyAction::Save));
		fileItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Save as..."), [this]() { this->SaveProjectAs(); }, this->projectPath.empty() == false), HotkeyAction::SaveAs));
		fileItems.push_back(MakeEditorMenuItem(Tr(L"Earlier versions..."), [this]() { this->ShowVersions(); }, this->projectPath.empty() == false));
		fileItems.push_back(MakeEditorMenuItem(Tr(L"Pack the project with its files..."), [this]() { this->PackProject(); }, this->projectPath.empty() == false && this->fileTask == nullptr));
		fileItems.push_back(MakeEditorMenuItem(Tr(L"Save as a template..."), [this]() { this->SaveAsTemplate(); }, this->timeline->GetTotalSeconds() > 0.0f && this->fileTask == nullptr));
		fileItems.push_back(MakeEditorMenuItem(Tr(L"Open the project folder"), []() { ShellExecuteW(nullptr, L"open", ProjectFile::GetFolder().c_str(), nullptr, nullptr, SW_SHOWNORMAL); }));
		fileItems.push_back(MenuItem::Separator());
		fileItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Export"), [this]() { this->ExportVideo(); }), HotkeyAction::Export));
		fileItems.push_back(MakeEditorMenuItem(Tr(L"Export the current frame"), [this]() { this->ExportCurrentFrame(); }));
		fileItems.push_back(MakeEditorMenuItem(Tr(L"Chapters for YouTube..."), [this]() { this->ShowChapters(); }, this->timeline->GetTotalSeconds() > 0.0f));

		std::vector<MenuItem> editItems;
		editItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Undo"), [this]() { this->Undo(); }, this->undoStates.empty() == false), HotkeyAction::Undo));
		editItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Redo"), [this]() { this->Redo(); }, this->redoStates.empty() == false), HotkeyAction::Redo));
		editItems.push_back(MenuItem::Separator());
		editItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Split"), [this]() { this->SplitSelection(); }, this->GetCutTarget() != 0), HotkeyAction::Split));
		editItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Split all"), [this]() { this->SplitEverything(); }), HotkeyAction::SplitAll));
		editItems.push_back(MenuItem::Separator());
		editItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Cut"), [this]() { this->CutSelection(); }, hasSelection), HotkeyAction::Cut));
		editItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Copy"), [this]() { this->CopySelection(); }, hasSelection), HotkeyAction::Copy));
		editItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Paste"), [this]() { this->PasteSelection(); }, this->copiedClips.empty() == false || this->copiedItems.empty() == false), HotkeyAction::Paste));
		editItems.push_back(MakeEditorMenuItem(Tr(L"Duplicate"), [this]() { this->DuplicateSelection(); }, hasSelection));
		editItems.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Delete"), [this]() { this->DeleteSelection(); }, hasSelection), HotkeyAction::DeleteItem));

		std::vector<MenuItem> languageItems;
		languageItems.push_back(MakeEditorMenuItem(Tr(L"Automatic"), []() { Language::Set(Language::automaticCode); }, true, true, Language::IsAutomatic()));
		languageItems.push_back(MenuItem::Separator());
		for (const LanguageInfo& language : Language::GetLanguages())
		{
			std::wstring code = language.code;
			languageItems.push_back(MakeEditorMenuItem(language.name, [code]() { Language::Set(code); }, true, true, Language::IsAutomatic() == false && code == Language::GetCode()));
		}

		Window* targetWindow = this->window;
		std::vector<MenuItem> items;
		items.push_back(MakeEditorSubMenu(Tr(L"File"), fileItems));
		items.push_back(MakeEditorSubMenu(Tr(L"Edit"), editItems));
		items.push_back(MakeEditorMenuItem(Tr(L"Cover of the video..."), [this]() { this->ShowCoverDialog(); }));
		items.push_back(MenuItem::Separator());
		items.push_back(MakeEditorMenuItem(Tr(L"Settings..."), [this]() { this->ShowSettings(); }));
		items.push_back(MakeEditorMenuItem(Tr(L"AI agents..."), [this]() { AgentDialog::Open(this->window); }));
		items.push_back(MakeEditorSubMenu(Tr(L"Language"), languageItems));
		items.push_back(MakeEditorMenuItem(Tr(L"Keyboard shortcuts"), [this]() { this->ShowHotkeysDialog(); }));
		items.push_back(MakeEditorMenuItem(Tr(L"Show the tour"), [this]() { this->StartTour(); }));
		items.push_back(MakeEditorMenuItem(Tr(L"Hardware acceleration..."), [this]() { this->ShowAccelerationDialog(); }));
		std::vector<MenuItem> cacheItems;
		int cachePreset = GetCacheSizePreset();
		const wchar_t* cacheNames[4] = { L"Full", L"Lots", L"Medium", L"Little" };
		for (int i = 0; i < 4; i++)
		{
			int chosen = i;
			cacheItems.push_back(MakeEditorMenuItem(Tr(cacheNames[i]), [this, chosen]() { this->SetCacheSizePreset(chosen); }, true, true, cachePreset == i));
		}
		cacheItems.push_back(MenuItem::Separator());
		cacheItems.push_back(MakeEditorMenuItem(Tr(L"Reset the preview cache"), [this]() { this->ResetPreviewCache(); }));
		items.push_back(MakeEditorSubMenu(Tr(L"Preview cache"), cacheItems));
		items.push_back(MenuItem::Separator());
		items.push_back(MakeEditorMenuItem(Tr(L"Back to the start screen"), [this]() { if (this->onBackToHome) this->onBackToHome(); }));
		items.push_back(withShortcut(MakeEditorMenuItem(Tr(L"Exit"), [targetWindow]() { SettingsDialog::isQuitting = true; if (targetWindow != nullptr) targetWindow->Close(); }), HotkeyAction::Exit));
		return items;
	}

	std::vector<MenuItem> EditorPage::BuildDetailsMenuItems()
	{
		std::vector<MenuItem> items;
		items.push_back(MakeEditorMenuItem(Tr(L"Rename the project"), [this]()
		{
			if (this->projectTitle != nullptr)
				this->projectTitle->BeginEditing();
		}));
		items.push_back(MakeEditorMenuItem(Tr(L"Open the project folder"), []() { ShellExecuteW(nullptr, L"open", ProjectFile::GetFolder().c_str(), nullptr, nullptr, SW_SHOWNORMAL); }));
		items.push_back(MenuItem::Separator());
		items.push_back(MakeEditorMenuItem(Tr(L"Reset the settings"), [this]() { this->ResetProjectSettings(); }));
		return items;
	}

	std::vector<MenuItem> EditorPage::BuildPreviewMenuItems()
	{
		std::vector<MenuItem> items;
		items.push_back(MakeEditorMenuItem(Tr(L"Export the current frame"), [this]() { this->ExportCurrentFrame(); }));
		items.push_back(MakeEditorMenuItem(Tr(L"Full screen"), [this]()
		{
			if (this->isFullscreen == false)
				this->ToggleFullscreen();
		}));
		items.push_back(MenuItem::Separator());
		items.push_back(MakeEditorMenuItem(Tr(L"Reset the aspect ratio"), [this]()
		{
			this->SetPreviewAspect(0);
		}));
		items.push_back(MakeEditorMenuItem(Tr(L"Reset the zoom"), [this]()
		{
			this->SetPreviewZoom(1.0f);
		}));
		items.push_back(MenuItem::Separator());
		std::vector<MenuItem> kinds;
		for (int i = 0; i < (int)ScopeKind::Count; i++)
		{
			MenuItem kind = MenuItem::Create(Tr(GetScopeName((ScopeKind)i)), [this, i]()
			{
				this->scopes->SetKind((ScopeKind)i);
				Settings::SetNumber(L"scopes", i);
				this->SchedulePreview(this->timeline->GetPlayheadSeconds());
			});
			kind.checkable = true;
			kind.checked = (int)this->scopes->GetKind() == i;
			kinds.push_back(kind);
		}
		items.push_back(MenuItem::CreateSubMenu(Tr(L"Scopes"), kinds));
		items.push_back(MenuItem::Separator());
		MenuItem reframe = MakeEditorMenuItem(Tr(L"Fit all clips to this aspect ratio"), [this]() { this->ReframeClips(true); });
		reframe.enabled = this->timeline->GetScene().clips.empty() == false && this->fileTask == nullptr;
		items.push_back(reframe);
		return items;
	}

	void EditorPage::ShowMainMenu()
	{
		if (this->window == nullptr || this->menuButton == nullptr)
			return;

		auto menu = std::make_unique<MenuPopup>();
		menu->SetItems(this->BuildMainMenuItems());
		menu->popupClosedCallback = [this]()
		{
			if (this->menuButton != nullptr)
				this->menuButton->SetOpen(false);
		};
		this->menuButton->SetOpen(true);
		Point anchor = this->menuButton->LocalToWindow(Point(0.0f, this->menuButton->bounds.height + 4.0f));
		MenuPopup* rawMenu = menu.release();
		rawMenu->ShowAt(this->window, anchor);
	}

	void EditorPage::ShowDetailsMenu()
	{
		if (this->window == nullptr || this->editButton == nullptr)
			return;

		auto menu = std::make_unique<MenuPopup>();
		menu->SetItems(this->BuildDetailsMenuItems());
		float contentWidth = menu->bounds.width - menu->shadowMargin * 2.0f;
		Point corner = this->editButton->LocalToWindow(Point(this->editButton->bounds.width, this->editButton->bounds.height + 4.0f));
		MenuPopup* rawMenu = menu.release();
		rawMenu->ShowAt(this->window, Point(corner.x - contentWidth, corner.y));
	}

	void EditorPage::ShowPreviewMenu()
	{
		if (this->window == nullptr || this->previewMoreButton == nullptr)
			return;

		auto menu = std::make_unique<MenuPopup>();
		menu->SetItems(this->BuildPreviewMenuItems());
		float contentWidth = menu->bounds.width - menu->shadowMargin * 2.0f;
		Point corner = this->previewMoreButton->LocalToWindow(Point(this->previewMoreButton->bounds.width, this->previewMoreButton->bounds.height + 4.0f));
		MenuPopup* rawMenu = menu.release();
		rawMenu->ShowAt(this->window, Point(corner.x - contentWidth, corner.y));
	}

	void EditorPage::ShowQualityMenu()
	{
		if (this->window == nullptr || this->qualityButton == nullptr)
			return;

		auto popup = std::make_unique<EditorQualityPopup>(this->previewQuality, Settings::GetNumber(L"PreviewFrameRate", 30), this->reachedFrameRate);
		popup->onChosen = [this](int quality) { this->SetPreviewQuality(quality); };
		popup->onRateChosen = [this](int framesPerSecond) { this->SetPreviewFrameRate(framesPerSecond); };
		float contentWidth = popup->bounds.width - popup->shadowMargin * 2.0f;
		float contentHeight = popup->bounds.height - popup->shadowMargin * 2.0f;
		Point buttonPos = this->qualityButton->LocalToWindow(Point(0.0f, 0.0f));
		Size client = this->window->GetLogicalSize();
		float x = std::max(8.0f, std::min(buttonPos.x, client.width - contentWidth - 8.0f));
		float y = buttonPos.y + this->qualityButton->bounds.height + 4.0f;
		if (y + contentHeight > client.height - 8.0f)
			y = std::max(8.0f, buttonPos.y - contentHeight - 4.0f);
		EditorQualityPopup* rawPopup = popup.release();
		rawPopup->ShowAt(this->window, Point(x, y));
	}

	void EditorPage::ShowAspectMenu()
	{
		if (this->window == nullptr || this->aspectRatioButton == nullptr)
			return;

		auto popup = std::make_unique<EditorAspectPopup>(this->previewAspect);
		popup->onChosen = [this](int aspect) { this->SetPreviewAspect(aspect); };
		float contentWidth = popup->bounds.width - popup->shadowMargin * 2.0f;
		float contentHeight = popup->bounds.height - popup->shadowMargin * 2.0f;
		Point buttonPos = this->aspectRatioButton->LocalToWindow(Point(0.0f, 0.0f));
		Size client = this->window->GetLogicalSize();
		float x = buttonPos.x + this->aspectRatioButton->bounds.width - contentWidth;
		x = std::max(8.0f, std::min(x, client.width - contentWidth - 8.0f));
		float y = buttonPos.y + this->aspectRatioButton->bounds.height + 4.0f;
		if (y + contentHeight > client.height - 8.0f)
			y = std::max(8.0f, buttonPos.y - contentHeight - 4.0f);
		EditorAspectPopup* rawPopup = popup.release();
		rawPopup->ShowAt(this->window, Point(x, y));
	}

	void EditorPage::ShowPlatformMenu()
	{
		if (this->window == nullptr || this->platformButton == nullptr)
			return;

		auto popup = std::make_unique<EditorPlatformPopup>(this->shortsPlatform);
		popup->onChosen = [this](int platform) { this->SetShortsPlatform(platform); };
		float contentWidth = popup->bounds.width - popup->shadowMargin * 2.0f;
		float contentHeight = popup->bounds.height - popup->shadowMargin * 2.0f;
		Point buttonPos = this->platformButton->LocalToWindow(Point(0.0f, 0.0f));
		Size client = this->window->GetLogicalSize();
		float x = std::max(8.0f, std::min(buttonPos.x, client.width - contentWidth - 8.0f));
		float y = buttonPos.y + this->platformButton->bounds.height + 4.0f;
		if (y + contentHeight > client.height - 8.0f)
			y = std::max(8.0f, buttonPos.y - contentHeight - 4.0f);
		EditorPlatformPopup* rawPopup = popup.release();
		rawPopup->ShowAt(this->window, Point(x, y));
	}

	void EditorPage::ShowZoomPopup()
	{
		if (this->window == nullptr || this->fitButton == nullptr)
			return;

		auto popup = std::make_unique<EditorZoomPopup>(this->previewZoom, 0.5f, 3.0f);
		popup->onZoomChanged = [this](float zoom) { this->SetPreviewZoom(zoom); };
		float contentWidth = popup->bounds.width - popup->shadowMargin * 2.0f;
		float contentHeight = popup->bounds.height - popup->shadowMargin * 2.0f;
		Point buttonPos = this->fitButton->LocalToWindow(Point(0.0f, 0.0f));
		Size client = this->window->GetLogicalSize();
		float x = buttonPos.x + this->fitButton->bounds.width * 0.5f - contentWidth * 0.5f;
		x = std::max(8.0f, std::min(x, client.width - contentWidth - 8.0f));
		float y = buttonPos.y + this->fitButton->bounds.height + 4.0f;
		if (y + contentHeight > client.height - 8.0f)
			y = std::max(8.0f, buttonPos.y - contentHeight - 4.0f);
		EditorZoomPopup* rawPopup = popup.release();
		rawPopup->ShowAt(this->window, Point(x, y));
	}

	void EditorPage::ShowAccelerationDialog()
	{
		if (this->window == nullptr)
			return;

		/* The first open runs real device and encoder tests, which takes a moment on the UI thread. */
		SetCursor(LoadCursorW(nullptr, IDC_WAIT));
		MediaHardwareCapabilities capabilities = ProbeMediaHardwareCapabilities();
		SetCursor(LoadCursorW(nullptr, IDC_ARROW));

		auto dialog = std::make_unique<EditorAccelerationDialog>(this->hardwareDecoder, this->hardwareEncoder, capabilities);
		dialog->onDecoderChosen = [this](MediaHardwareDecoder decoder) { this->SetHardwareDecoder(decoder); };
		dialog->onEncoderChosen = [this](MediaHardwareEncoder encoder) { this->SetHardwareEncoder(encoder); };
		OpenInMiddle(this->window, std::move(dialog));
	}

	void EditorPage::ShowExportSettingsPopup()
	{
		if (this->AreCompoundsReady() == false)
		{
			this->ShowError(Tr(L"A compound clip is still being made. Its progress is above the timeline."), Tr(L"Export"));
			this->UpdateCompounds();
			return;
		}
		if (this->window == nullptr || this->exportButton == nullptr)
			return;
		if (this->isPlaying)
			this->StopPlayback(true);

		/* The graphics card is only looked at when the export starts, and the picture is the one of the player. So the window is there at once.
		   Everything else is the same as the last time, also after the program was closed. */
		if (this->exportDirectory.empty())
		{
			this->exportRequest.FromText(Settings::GetText(L"Export"));
			this->exportDirectory = Settings::GetText(L"ExportFolder");
			this->exportCodec = this->exportRequest.codec;
		}
		EditorExportRequest request = this->exportRequest;
		request.directory = this->exportDirectory.empty() ? GetDefaultExportDirectory() : this->exportDirectory;
		request.name = this->projectName;
		request.encoder = this->hardwareEncoder;
		request.codec = this->exportCodec;

		double aspect = (double)this->GetPreviewAspectRatio();
		double duration = this->timeline != nullptr ? (double)this->timeline->GetTotalSeconds() : 0.0;
		double rangeStart = 0.0;
		double rangeEnd = 0.0;
		if (this->timeline != nullptr && this->timeline->GetRange(rangeStart, rangeEnd))
			duration = rangeEnd - rangeStart;
		MediaDecodedFrame previewFrame;
		this->GetShownFrame(previewFrame);

		auto popup = std::make_unique<EditorExportPopup>(request, aspect, duration, this->projectName, previewFrame);
		popup->onExport = [this](const EditorExportRequest& result)
		{
			this->exportRequest = result;
			this->exportDirectory = result.directory;
			Settings::SetText(L"Export", result.ToText());
			Settings::SetText(L"ExportFolder", result.directory);
			this->SetHardwareEncoder(result.encoder);
			this->SetExportCodec(result.codec);
			this->StartExport(result);
		};
		popup->onQueued = [this](const EditorExportRequest& result)
		{
			this->exportRequest = result;
			this->exportDirectory = result.directory;
			Settings::SetText(L"Export", result.ToText());
			Settings::SetText(L"ExportFolder", result.directory);
			this->QueueExport(result);
		};
		popup->popupClosedCallback = [this]() { this->exportPopup = nullptr; };

		this->exportPopup = popup.release();
		this->exportPopup->Show(this->window);
	}
}
