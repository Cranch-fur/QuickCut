#include "SettingsDialog.h"
#include "MessageBox.h"

#include <shellapi.h>
#include <algorithm>

#include "Controls/Buttons.h"
#include "Controls/Containers.h"
#include "Controls/Selection.h"
#include "Controls/Toggles.h"
#include "Core/Typography.h"
#include "Downloads.h"
#include "GraphicsCard.h"
#include "Hotkeys.h"
#include "Language.h"
#include "ProjectFile.h"
#include "ProxyFiles.h"
#include "Settings.h"
#include "TextPanel.h"






QuickCut::SettingsDialog::SettingsDialog(float windowWidth)
{
	cornerRadius = 8.0f;
	padding = 20.0f;
	contentWidth = std::max(560.0f, std::min(contentWidth, windowWidth - padding * 2.0f - 24.0f));
	float left = ContentLeft();
	float top = ContentTop();
	Label* title = Add(std::make_unique<Label>(Tr(L"Settings"), TextStyle::Subtitle, TextLevel::Primary));
	title->SetBounds(left, top, contentWidth, 32.0f);
	top += 38.0f;


	/* Every tab gets the room of the highest one, so the buttons below stay where they are. */
	tabs = Add(std::make_unique<TabControl>());
	tabs->SetTabs({ Tr(L"General"), Tr(L"Projects"), Tr(L"Speed") });
	float pagesHeight = 0.0f;
	StartPage(0);
	BuildGeneral();
	pagesHeight = std::max(pagesHeight, nextY);
	StartPage(1);
	BuildProjects();
	pagesHeight = std::max(pagesHeight, nextY);
	StartPage(2);
	BuildSpeed();
	pagesHeight = std::max(pagesHeight, nextY);
	tabs->SetBounds(left - pageLeft, top, contentWidth + pageLeft * 2.0f, TabControl::stripHeight + pagesHeight);
	tabs->SetSelectedIndex(openPage, false);
	tabs->onSelectedIndexChanged = [this]() { openPage = tabs->GetSelectedIndex(); };


	nextY = top + TabControl::stripHeight + pagesHeight + 6.0f;
	std::wstring licenses = GetBundledFolder(L"Licenses");
	bool hasLicenses = FileExists(licenses);
	float buttonsWidth = 120.0f + (hasLicenses ? 108.0f : 0.0f);
	float textWidth = contentWidth - buttonsWidth - (UpdateCheck::IsPossible() ? 232.0f : 16.0f);
	versionLabel = Add(std::make_unique<Label>(L"", TextStyle::Caption, TextLevel::Secondary));
	versionLabel->SetBounds(left, nextY + (hasLicenses ? -1.0f : 7.0f), textWidth, 18.0f);
	if (hasLicenses)
	{
		std::wstring makers = L"FFmpeg, AMD FSR, Intel XeSS, NVIDIA DLSS, ONNX, whisper.cpp, Firefox";
		Label* label = Add(std::make_unique<Label>(makers, TextStyle::Caption, TextLevel::Secondary));
		label->SetBounds(left, nextY + 16.0f, textWidth, 18.0f);
		label->toolTipText = makers;
		Button* open = Add(std::make_unique<Button>(Tr(L"Licenses")));
		open->SetBounds(left + contentWidth - 228.0f, nextY, 100.0f, 32.0f);
		open->onClick = [licenses]() { ShellExecuteW(nullptr, L"open", licenses.c_str(), nullptr, nullptr, SW_SHOWNORMAL); };
	}
	if (UpdateCheck::IsPossible())
	{
		updateButton = Add(std::make_unique<Button>(Tr(L"Look for updates")));
		updateButton->SetBounds(left + contentWidth - buttonsWidth - 216.0f, nextY, 208.0f, 32.0f);
		updateButton->onClick = [this]() { OnUpdateClicked(); };
		Animator::Subscribe(this, [this]() { ShowUpdateState(); });
	}
	ShowUpdateState();
	Button* done = Add(std::make_unique<Button>(Tr(L"Done")));
	done->SetBounds(left + contentWidth - 120.0f, nextY, 120.0f, 32.0f);
	done->style = ButtonStyle::Accent;
	done->onClick = [this]()
	{
		if (window != nullptr)
			window->ClosePopup(this);
	};
	SetBounds(0.0f, 0.0f, left * 2.0f + contentWidth, nextY + 32.0f + ContentTop());
}

void QuickCut::SettingsDialog::StartPage(int index)
{
	page = tabs->GetPage(index);
	nextY = 14.0f;
}

void QuickCut::SettingsDialog::BuildGeneral()
{
	std::vector<std::wstring> names = { Tr(L"Automatic") };
	std::vector<std::wstring> codes = { Language::automaticCode };
	int selected = 0;
	for (const LanguageInfo& language : Language::GetLanguages())
	{
		if (Language::IsAutomatic() == false && language.code == Language::GetCode())
			selected = (int)codes.size();
		names.push_back(language.name);
		codes.push_back(language.code);
	}
	ComboBox* languages = AddChoice(Tr(L"Language"), L"", names, selected);
	languages->onSelectedIndexChanged = [this, languages, codes]()
	{
		/* Every open popup is closed by it, so this one comes back with the new texts. */
		Window* place = window;
		Language::Set(codes[(size_t)std::max(0, languages->GetSelectedIndex())]);
		Open(place);
	};

	static const ThemeMode themes[] = { ThemeMode::Dark, ThemeMode::Black, ThemeMode::Light, ThemeMode::System };
	int theme = (int)(std::find(std::begin(themes), std::end(themes), Settings::GetTheme()) - std::begin(themes));
	ComboBox* looks = AddChoice(Tr(L"Theme"), L"", { Tr(L"Dark"), Tr(L"Black"), Tr(L"Light"), Tr(L"Like Windows") }, theme);
	looks->onSelectedIndexChanged = [looks]() { Settings::SetTheme(themes[(size_t)std::max(0, looks->GetSelectedIndex())]); };

	std::wstring defaultFont = Language::GetFontFamily().empty() ? Typography::GetDefaultFamily() : Language::GetFontFamily();
	std::wstring font = Settings::GetText(L"Font");
	float height = 32.0f;
	AddLabels(Tr(L"Font"), L"", height);
	Button* fonts = page->Add(std::make_unique<Button>(Typography::IsFamilyInstalled(font) ? font : Tr(L"Default") + L" (" + defaultFont + L")"));
	fonts->SetBounds(pageLeft + contentWidth - boxWidth, nextY, boxWidth, 32.0f);
	nextY += 40.0f;
	FontPreview* preview = page->Add(std::make_unique<FontPreview>());
	preview->SetBounds(pageLeft, nextY, contentWidth, 84.0f);
	preview->SetFamily(font);
	fonts->onClick = [this, fonts, preview]() { ShowFonts(fonts, preview); };
	nextY += 94.0f;

	/* Smoothing applies to the whole program at once, so the window repaints with the new hint right away. */
	CheckBox* smooth = page->Add(std::make_unique<CheckBox>(Tr(L"Smooth fonts")));
	smooth->SetBounds(pageLeft, nextY, contentWidth, 28.0f);
	smooth->SetChecked(Settings::GetFontSmoothing());
	smooth->onCheckStateChanged = [smooth]() { Settings::SetFontSmoothing(smooth->IsChecked()); };
	nextY += 28.0f;
	std::wstring smoothHint = Tr(L"Smoothes the edges of letters. When it's off, text is drawn without smoothing.");
	Label* smoothNote = page->Add(std::make_unique<Label>(smoothHint, TextStyle::Caption, TextLevel::Secondary));
	smoothNote->wrap = true;
	smoothNote->verticalAlignment = VerticalAlignment::Top;
	float smoothHeight = std::ceil(Graphics::MeasureWrappedText(smoothHint, Typography::GetFont(TextStyle::Caption), contentWidth).height) + 2.0f;
	smoothNote->SetBounds(pageLeft, nextY, contentWidth, smoothHeight);
	nextY += smoothHeight + 10.0f;

	HotkeySettings hotkeys;
	hotkeys.Load();
	std::vector<std::wstring> profiles;
	for (int i = 0; i < HotkeySettings::GetPresetCount(); i++)
		profiles.push_back(HotkeySettings::GetPresetName(i));
	ComboBox* keys = AddChoice(Tr(L"Keyboard shortcuts"), Tr(L"The keys of every profile can be changed in the menu under Keyboard shortcuts."), profiles, hotkeys.GetPreset());
	keys->onSelectedIndexChanged = [keys]()
	{
		HotkeySettings changed;
		changed.Load();
		changed.SetPreset(std::max(0, keys->GetSelectedIndex()));
		changed.Save();
		if (HotkeySettings::onImported)
			HotkeySettings::onImported();
	};

	AddLabels(Tr(L"Settings file"), Tr(L"All settings and keyboard shortcuts in one file, for another computer or as a copy."), height);
	Button* take = page->Add(std::make_unique<Button>(Tr(L"Import")));
	take->SetBounds(pageLeft + contentWidth - 240.0f, nextY, 116.0f, 32.0f);
	take->onClick = [this]() { ImportSettings(); };
	Button* give = page->Add(std::make_unique<Button>(Tr(L"Export")));
	give->SetBounds(pageLeft + contentWidth - 116.0f, nextY, 116.0f, 32.0f);
	give->onClick = [this]() { ExportSettings(); };
	nextY += height + 8.0f;
}

void QuickCut::SettingsDialog::BuildProjects()
{
	Label* name = page->Add(std::make_unique<Label>(Tr(L"Folder of the projects"), TextStyle::Body, TextLevel::Primary));
	name->SetBounds(pageLeft, nextY, contentWidth - 252.0f, 20.0f);
	folderLabel = page->Add(std::make_unique<Label>(ProjectFile::GetFolder(), TextStyle::Caption, TextLevel::Secondary));
	folderLabel->SetBounds(pageLeft, nextY + 21.0f, contentWidth - 252.0f, 18.0f);
	folderLabel->toolTipText = ProjectFile::GetFolder();
	Button* open = page->Add(std::make_unique<Button>(Tr(L"Open")));
	open->SetBounds(pageLeft + contentWidth - 240.0f, nextY + 3.0f, 116.0f, 32.0f);
	open->onClick = []() { ShellExecuteW(nullptr, L"open", ProjectFile::GetFolder().c_str(), nullptr, nullptr, SW_SHOWNORMAL); };
	Button* change = page->Add(std::make_unique<Button>(Tr(L"Change...")));
	change->SetBounds(pageLeft + contentWidth - 116.0f, nextY + 3.0f, 116.0f, 32.0f);
	change->onClick = [this]() { ChangeFolder(); };
	nextY += 47.0f;

	ComboBox* saving = AddChoice(Tr(L"Save automatically"), Tr(L"Changes also survive a crash when they aren't saved yet."), { Tr(L"After every change"), Tr(L"Every minute"), Tr(L"Every 5 minutes"), Tr(L"Only by hand (Ctrl+S)") }, (int)Settings::GetSaveMode());
	saving->onSelectedIndexChanged = [saving]() { Settings::SetNumber(L"SaveMode", std::max(0, saving->GetSelectedIndex())); };

	static const int minutes[] = { 5, 15, 60, 0 };
	int chosen = (int)(std::find(std::begin(minutes), std::end(minutes), Settings::GetBackupMinutes()) - std::begin(minutes));
	ComboBox* versions = AddChoice(Tr(L"Keep earlier versions"), Tr(L"They're in the menu of a project. Older ones are thinned out by themselves."), { Tr(L"Every 5 minutes"), Tr(L"Every 15 minutes"), Tr(L"Every hour"), Tr(L"Never") }, std::min(3, chosen));
	versions->onSelectedIndexChanged = [versions]() { Settings::SetNumber(L"BackupMinutes", minutes[std::max(0, versions->GetSelectedIndex())]); };
}

void QuickCut::SettingsDialog::BuildSpeed()
{
	static const int uses[3] = { 1, 2, 0 };
	ComboBox* cards = AddChoice(Tr(L"Use the graphics card"), GraphicsCard::GetState(), { Tr(L"Player and export"), Tr(L"Only the player"), Tr(L"Never") }, GraphicsCard::GetUse() == 1 ? 0 : GraphicsCard::GetUse() == 2 ? 1 : 2);
	cards->onSelectedIndexChanged = [cards]() { GraphicsCard::SetUse(uses[std::max(0, cards->GetSelectedIndex())]); };
	ComboBox* proxies = AddChoice(Tr(L"Small copies of large videos"), Tr(L"The player shows them below full quality, or when the original is too slow for this computer. The export always takes the originals."), { Tr(L"When they're needed"), Tr(L"Always"), Tr(L"Never") }, (int)ProxyFiles::GetMode());
	proxies->onSelectedIndexChanged = [proxies]() { ProxyFiles::SetMode((ProxyMode)std::max(0, proxies->GetSelectedIndex())); };
	ComboBox* previews = AddChoice(Tr(L"Keep the preview ready"), Tr(L"The yellow line on the timeline shows what is ready: it plays and moves without waiting."), { Tr(L"Always"), Tr(L"Only what was played"), Tr(L"Never") }, std::max(0, std::min(2, Settings::GetNumber(L"PreviewCache", 0))));
	previews->onSelectedIndexChanged = [previews]() { Settings::SetNumber(L"PreviewCache", std::max(0, previews->GetSelectedIndex())); };
	int count = 0;
	double megabytes = ProxyFiles::GetSize(count) / 1048576.0;
	wchar_t sizeText[96] = {};
	swprintf(sizeText, 96, Tr(L"Copies on this computer: %d, %.0f MB").c_str(), count, megabytes);
	Label* copies = page->Add(std::make_unique<Label>(sizeText, TextStyle::Caption, TextLevel::Secondary));
	copies->SetBounds(pageLeft, nextY + 7.0f, contentWidth - 256.0f, 18.0f);
	Button* clean = page->Add(std::make_unique<Button>(Tr(L"Delete the copies")));
	clean->SetBounds(pageLeft + contentWidth - 240.0f, nextY, 240.0f, 32.0f);
	clean->SetEnabled(count > 0);
	clean->onClick = [copies, clean]()
	{
		ProxyFiles::DeleteAll();
		int rest = 0;
		double size = ProxyFiles::GetSize(rest) / 1048576.0;
		wchar_t text[96] = {};
		swprintf(text, 96, Tr(L"Copies on this computer: %d, %.0f MB").c_str(), rest, size);
		copies->text = text;
		copies->Invalidate();
		clean->SetEnabled(rest > 0);
	};
	nextY += 43.0f;
}

QuickCut::SettingsDialog::~SettingsDialog()
{
	Animator::Unsubscribe(this);
}

void QuickCut::SettingsDialog::ShowUpdateState()
{
	std::wstring text = std::wstring(L"QuickCut ") + programVersion;
	std::wstring button = Tr(L"Look for updates");
	bool isEnabled = true;
	switch (updates.GetState())
	{
		case UpdateCheck::State::Looking:
			text = Tr(L"Looking for updates...");
			isEnabled = false;
			break;
		case UpdateCheck::State::Newest:
			text += L" \u2014 " + Tr(L"this is the newest version");
			break;
		case UpdateCheck::State::Found:
			text = Tr(L"New version: ") + updates.GetUpdate().version;
			button = Tr(L"Download");
			break;
		case UpdateCheck::State::Downloading:
			text = Tr(L"Downloading: ") + std::to_wstring((int)(updates.GetProgress() * 100.0f)) + L"%";
			isEnabled = false;
			break;
		case UpdateCheck::State::Downloaded:
			text = Tr(L"New version: ") + updates.GetUpdate().version;
			button = Tr(L"Close and install");
			break;
		case UpdateCheck::State::Failed:
			text = Tr(L"That didn't work. Is the computer connected to the internet?");
			break;
		default:
			break;
	}
	if (versionLabel->text != text)
	{
		versionLabel->text = text;
		versionLabel->toolTipText = text;
		versionLabel->Invalidate();
	}
	if (updateButton != nullptr && (updateButton->text != button || updateButton->enabled != isEnabled))
	{
		updateButton->text = button;
		updateButton->SetEnabled(isEnabled);
		updateButton->Invalidate();
	}
}

void QuickCut::SettingsDialog::OnUpdateClicked()
{
	if (updates.GetState() == UpdateCheck::State::Found)
		updates.Download();
	else if (updates.GetState() == UpdateCheck::State::Downloaded)
	{
		/* The installer waits until the program has ended. Closing the window still asks for unsaved work. */
		HWND handle = window != nullptr ? window->GetHandle() : nullptr;
		if (updates.Install() && handle != nullptr)
		{
			isQuitting = true;
			PostMessageW(handle, WM_CLOSE, 0, 0);
		}
	}
	else
		updates.Look();
	ShowUpdateState();
}

/* The name of a setting on the left and what it does below it. The height is that of the whole row. */
void QuickCut::SettingsDialog::AddLabels(const std::wstring& name, const std::wstring& hint, float& height)
{
	float textWidth = contentWidth - boxWidth - 16.0f;
	Label* label = page->Add(std::make_unique<Label>(name, TextStyle::Body, TextLevel::Primary));
	label->SetBounds(pageLeft, nextY + (hint.empty() ? 6.0f : 0.0f), textWidth, 20.0f);
	height = 32.0f;
	if (hint.empty())
		return;

	float hintHeight = std::ceil(Graphics::MeasureWrappedText(hint, Typography::GetFont(TextStyle::Caption), textWidth).height) + 2.0f;
	Label* more = page->Add(std::make_unique<Label>(hint, TextStyle::Caption, TextLevel::Secondary));
	more->wrap = true;
	more->verticalAlignment = VerticalAlignment::Top;
	more->SetBounds(pageLeft, nextY + 21.0f, textWidth, hintHeight);
	height = std::max(height, 21.0f + hintHeight);
}

LightWinUI3::ComboBox* QuickCut::SettingsDialog::AddChoice(const std::wstring& name, const std::wstring& hint, const std::vector<std::wstring>& options, int selected)
{
	float height = 0.0f;
	AddLabels(name, hint, height);
	ComboBox* box = page->Add(std::make_unique<ComboBox>());
	box->SetItems(options);
	box->SetSelectedIndex(selected, false);
	box->SetBounds(pageLeft + contentWidth - boxWidth, nextY, boxWidth, 32.0f);
	nextY += height + 8.0f;
	return box;
}

/* The preview already shows a font while the pointer is on it. The program only changes with a click. */
void QuickCut::SettingsDialog::ShowFonts(Button* button, FontPreview* preview)
{
	if (window == nullptr)
		return;

	std::wstring defaultFont = Language::GetFontFamily().empty() ? Typography::GetDefaultFamily() : Language::GetFontFamily();
	std::wstring chosen = Settings::GetText(L"Font");
	if (Typography::IsFamilyInstalled(chosen) == false)
		chosen.clear();
	std::unique_ptr<EditorFontPopup> popup = std::make_unique<EditorFontPopup>(chosen, 300.0f, defaultFont);
	popup->onFontHovered = [preview](const std::wstring& name) { preview->SetFamily(name); };
	popup->popupClosedCallback = [preview, chosen]() { preview->SetFamily(chosen); };
	popup->onFontChosen = [this](const std::wstring& name)
	{
		/* Every open popup is closed by it, so this one comes back in the new font. */
		Window* place = window;
		Settings::SetText(L"Font", name);
		if (Language::onChanged)
			Language::onChanged();
		Open(place);
	};
	Point position = popup->GetPositionAt(button, Point(button->bounds.width - 300.0f, button->bounds.height + 2.0f));
	window->OpenPopup(std::move(popup), position, button);
}

void QuickCut::SettingsDialog::ExportSettings()
{
	HWND owner = window != nullptr ? window->GetHandle() : nullptr;
	std::wstring path = ChooseSettingsFile(owner, true);
	if (path.empty() == false && Settings::Export(path) == false)
		ShowMessage(window, Tr(L"QuickCut isn't allowed to write there."), Tr(L"Settings file"), MB_OK | MB_ICONWARNING);
}

void QuickCut::SettingsDialog::ImportSettings()
{
	Window* place = window;
	HWND owner = place != nullptr ? place->GetHandle() : nullptr;
	std::wstring path = ChooseSettingsFile(owner, false);
	if (path.empty())
		return;

	if (Settings::Import(path) == false)
	{
		ShowMessage(place, Tr(L"This file has no settings of QuickCut."), Tr(L"Settings file"), MB_OK | MB_ICONWARNING);
		return;
	}
	Open(place);
}

void QuickCut::SettingsDialog::ChangeFolder()
{
	HWND owner = window != nullptr ? window->GetHandle() : nullptr;
	std::wstring current = ProjectFile::GetFolder();
	std::wstring folder = ChooseFolder(owner, Tr(L"Folder of the projects"), current);
	if (folder.empty() || _wcsicmp((folder + L"\\").c_str(), current.c_str()) == 0)
		return;

	size_t count = ProjectFile::GetProjectPaths(current).size();
	int answer = IDNO;
	if (count > 0)
		answer = ShowMessage(window, Tr(L"Move the projects that are there now to the new folder too?") + L"\n\n" + Tr(L"Projects: ") + std::to_wstring(count), Tr(L"Folder of the projects"), MB_YESNOCANCEL | MB_ICONQUESTION);
	if (answer == IDCANCEL)
		return;

	if (Settings::SetProjectsFolder(folder, answer == IDYES) == false)
		ShowMessage(window, Tr(L"QuickCut isn't allowed to write there, or not every project could be moved. Those that couldn't are still in the old folder."), Tr(L"Folder of the projects"), MB_OK | MB_ICONWARNING);
	folderLabel->text = ProjectFile::GetFolder();
	folderLabel->toolTipText = folderLabel->text;
	Invalidate();
}

void QuickCut::SettingsDialog::Open(Window* window)
{
	if (window == nullptr)
		return;

	Size client = window->GetLogicalSize();
	std::unique_ptr<SettingsDialog> dialog = std::make_unique<SettingsDialog>(client.width);
	Point place(std::max(0.0f, std::round((client.width - dialog->Width()) * 0.5f)), std::max(-dialog->shadowMargin, std::round((client.height - dialog->Height()) * 0.5f)));
	window->OpenPopup(std::move(dialog), place);
}




void QuickCut::FontPreview::SetFamily(const std::wstring& newFamily)
{
	std::wstring wanted = newFamily;
	if (Typography::IsFamilyInstalled(wanted) == false)
		wanted = Language::GetFontFamily().empty() ? Typography::GetDefaultFamily() : Language::GetFontFamily();
	if (wanted == family)
		return;

	family = wanted;
	Invalidate();
}

/* A title, a text, numbers and a button: every size the program uses most. */
void QuickCut::FontPreview::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color surface = GetParentSurfaceColor();
	Color fill = Rendering::Compose(palette.cardBackground, surface);
	Rect area = GetLocalBounds();
	graphics.FillRoundedRectangle(fill, area, 6.0f);
	graphics.DrawRoundedRectangle(Rendering::Compose(palette.cardStroke, fill), area, 6.0f, 1.0f);

	const float buttonWidth = 120.0f;
	float textWidth = area.width - buttonWidth - 48.0f;
	graphics.DrawText(L"QuickCut", Typography::GetFont(TextStyle::Subtitle, family), Rect(16.0f, 8.0f, textWidth, 26.0f), Rendering::Compose(palette.textPrimary, fill), fill);
	graphics.DrawText(Tr(L"This is how the program would look."), Typography::GetFont(TextStyle::Body, family), Rect(16.0f, 34.0f, textWidth, 20.0f), Rendering::Compose(palette.textPrimary, fill), fill);
	graphics.DrawText(family + L"  \u00B7  00:01:23:45  \u00B7  6789", Typography::GetFont(TextStyle::Caption, family), Rect(16.0f, 56.0f, textWidth, 18.0f), Rendering::Compose(palette.textSecondary, fill), fill);

	Rect button(area.width - buttonWidth - 16.0f, 26.0f, buttonWidth, 32.0f);
	TextFormat format;
	format.horizontal = TextHorizontalAlignment::Center;
	graphics.FillRoundedRectangle(palette.accentDefault, button, 4.0f);
	graphics.DrawText(Tr(L"Export"), Typography::GetFont(TextStyle::Body, family), button, palette.textOnAccentPrimary, palette.accentDefault, format);
}

void QuickCut::FontPreview::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Text;
	element.name = family;
}
