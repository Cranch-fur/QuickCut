#include "Home.h"
#include "MessageBox.h"
#include "Templates.h"
#include "SettingsDialog.h"
#include "Icons.h"
#include "Editor.h"

#include <algorithm>
#include <cmath>
#include <cwctype>


namespace QuickCut
{
	using namespace LightWinUI3;

/* Small helper for the plus glyph and other strokes that need rounded caps. */
static void DrawRoundLine(Graphics& graphics, Color color, Point from, Point to, float width)
{
	graphics.DrawLine(color, from, to, width, true);
}




HomeIconButton::HomeIconButton(HomeIcon icon) : icon(icon)
{
	this->focusable = true;
	this->cursor = CursorType::Hand;
}

void HomeIconButton::SetChecked(bool value)
{
	if (this->isChecked == value)
		return;

	this->isChecked = value;
	this->Invalidate();
}

bool HomeIconButton::IsChecked() const
{
	return this->isChecked;
}

void HomeIconButton::PaintIcon(Graphics& graphics, Color color)
{
	QuickCut::EditorGlyph glyph = QuickCut::EditorGlyph::Picture;
	switch (this->icon)
	{
		case HomeIcon::Search: glyph = QuickCut::EditorGlyph::Search; break;
		case HomeIcon::Grid: glyph = QuickCut::EditorGlyph::Grid; break;
		case HomeIcon::List: glyph = QuickCut::EditorGlyph::List; break;
		case HomeIcon::Trash: glyph = QuickCut::EditorGlyph::Trash; break;
		case HomeIcon::Language: glyph = QuickCut::EditorGlyph::Globe; break;
		case HomeIcon::Open: glyph = QuickCut::EditorGlyph::Folder; break;
		case HomeIcon::Settings: glyph = QuickCut::EditorGlyph::Settings; break;
		default: break;
	}
	QuickCut::PaintEditorGlyph(graphics, glyph, Point(this->bounds.width / 2.0f, this->bounds.height / 2.0f), 20.0f, color, 1.35f);
}

void HomeIconButton::OnPaint(Graphics& graphics)
{
	const Palette& palette = this->GetPalette();
	bool isEnabled = this->IsEffectivelyEnabled();
	VisualState state = this->GetCurrentState();
	Rect bounds(0.0f, 0.0f, this->bounds.width, this->bounds.height);
	float radius = Rendering::controlCornerRadius;

	Color fill = Color::Transparent();
	if (isEnabled)
	{
		if (state == VisualState::Pressed)
			fill = palette.subtleFillTertiary;
		else if (state == VisualState::PointerOver || this->isChecked)
			fill = palette.subtleFillSecondary;
	}

	graphics.FillRoundedRectangle(fill, bounds, radius);
	Color color = isEnabled == false ? palette.textDisabled : this->isChecked ? palette.accentTextPrimary : state == VisualState::Pressed ? palette.textSecondary : palette.textPrimary;
	this->PaintIcon(graphics, Rendering::Compose(color, this->GetParentSurfaceColor()));

	if (this->IsFocusVisible())
		Rendering::DrawFocusVisual(graphics, bounds, radius, 1.0f);
}

bool HomeIconButton::OnKeyDown(const KeyEventArgs& e)
{
	if (e.virtualKey == VK_SPACE)
	{
		this->SetPressed(true);
		return true;
	}

	if (e.virtualKey == VK_RETURN)
	{
		this->PerformClick();
		return true;
	}

	return false;
}

bool HomeIconButton::OnKeyUp(const KeyEventArgs& e)
{
	if (e.virtualKey == VK_SPACE && this->GetCurrentState() == VisualState::Pressed)
	{
		this->SetPressed(false);
		this->PerformClick();
		return true;
	}

	return false;
}

void HomeIconButton::OnMouseUp(const MouseEventArgs& e)
{
	if (e.button != 1)
		return;

	bool wasPressed = this->isPressed;
	this->SetPressed(false);

	if (wasPressed && Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height).Contains(e.location))
		this->OnClick(e);
}




CreateProjectBanner::CreateProjectBanner()
{
	this->focusable = true;
	this->cursor = CursorType::Hand;
}

void CreateProjectBanner::PaintPlus(Graphics& graphics, Point center, float size, Color color)
{
	float half = size / 2.0f;
	float stroke = 3.0f;
	DrawRoundLine(graphics, color, Point(center.x - half, center.y), Point(center.x + half, center.y), stroke);
	DrawRoundLine(graphics, color, Point(center.x, center.y - half), Point(center.x, center.y + half), stroke);
}

void CreateProjectBanner::OnPaint(Graphics& graphics)
{
	const Palette& palette = this->GetPalette();
	bool isEnabled = this->IsEffectivelyEnabled();
	VisualState state = this->GetCurrentState();
	Rect bounds(0.0f, 0.0f, this->bounds.width, this->bounds.height);
	float radius = Rendering::overlayCornerRadius;

	Color fill = isEnabled == false ? palette.accentDisabled : state == VisualState::Pressed ? palette.accentTertiary : state == VisualState::PointerOver ? palette.accentSecondary : palette.accentDefault;
	Color bottom = Rendering::BlendColors(fill, state == VisualState::Pressed ? palette.accentDefault : palette.accentTertiary, 0.45f);

	/* The soft gradient fills the rounded shape directly, so its corners stay smooth, then the raised WinUI border goes on top. */
	graphics.FillRoundedRectangleLinearGradient(bounds, radius, fill, bottom, true);
	Rendering::DrawElevationBorder(graphics, bounds, radius, palette.controlStrokeOnAccentDefault, palette.controlStrokeOnAccentSecondary, 1.0f);

	Color textColor = isEnabled == false ? palette.textOnAccentDisabled : state == VisualState::Pressed ? palette.textOnAccentSecondary : palette.textOnAccentPrimary;
	Font font = Typography::GetFont(TextStyle::Title);
	Size textSize = Graphics::MeasureText(Tr(L"Create project"), font);
	float plusSize = 22.0f;
	float gap = 14.0f;
	float total = plusSize + gap + textSize.width;
	float startX = (this->bounds.width - total) / 2.0f;
	float centerY = this->bounds.height / 2.0f;

	this->PaintPlus(graphics, Point(startX + plusSize / 2.0f, centerY), plusSize, textColor);

	TextFormat format;
	format.vertical = VerticalAlignment::Center;
	format.singleLine = true;
	graphics.DrawText(Tr(L"Create project"), font, Rect(startX + plusSize + gap, 0.0f, textSize.width + 8.0f, this->bounds.height), textColor, format);

	if (this->IsFocusVisible())
		Rendering::DrawFocusVisual(graphics, bounds, radius, 1.0f);
}

bool CreateProjectBanner::OnKeyDown(const KeyEventArgs& e)
{
	if (e.virtualKey == VK_SPACE)
	{
		this->SetPressed(true);
		return true;
	}

	if (e.virtualKey == VK_RETURN)
	{
		this->PerformClick();
		return true;
	}

	return false;
}

bool CreateProjectBanner::OnKeyUp(const KeyEventArgs& e)
{
	if (e.virtualKey == VK_SPACE && this->GetCurrentState() == VisualState::Pressed)
	{
		this->SetPressed(false);
		this->PerformClick();
		return true;
	}

	return false;
}

void CreateProjectBanner::OnMouseUp(const MouseEventArgs& e)
{
	if (e.button != 1)
		return;

	bool wasPressed = this->isPressed;
	this->SetPressed(false);

	if (wasPressed && Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height).Contains(e.location))
		this->OnClick(e);
}




ProjectCard::ProjectCard(const ProjectInfo& project) : project(project)
{
	this->focusable = true;
	this->cursor = CursorType::Hand;
}

void ProjectCard::SetSelected(bool value)
{
	if (this->isSelected == value)
		return;

	this->isSelected = value;
	this->Invalidate();
}

bool ProjectCard::IsSelected() const
{
	return this->isSelected;
}

void ProjectCard::SetListMode(bool value)
{
	if (this->isListMode == value)
		return;

	this->isListMode = value;
	this->Invalidate();
}

bool ProjectCard::IsListMode() const
{
	return this->isListMode;
}

const ProjectInfo& ProjectCard::GetProject() const
{
	return this->project;
}

void ProjectCard::SetNameVisible(bool value)
{
	this->isNameVisible = value;
	this->Invalidate();
}

/* Where the name is, it can be changed there. */
Rect ProjectCard::GetNameBounds() const
{
	float inset = ProjectCard::tilePadding;
	if (this->isListMode)
		return Rect(108.0f, this->bounds.height * 0.5f - 26.0f, std::min(360.0f, std::max(40.0f, this->bounds.width - 124.0f)), 28.0f);
	return Rect(inset, this->bounds.height - ProjectCard::captionHeight + 3.0f, this->bounds.width - inset * 2.0f, 28.0f);
}

/* The picture fills the tile. A project without a picture yet shows a strip of film. */
void ProjectCard::PaintThumbnail(Graphics& graphics, const Rect& bounds, float radius)
{
	if (bounds.width <= 2.0f || bounds.height <= 2.0f)
		return;

	const Palette& palette = this->GetPalette();
	Gdiplus::GraphicsPath path;
	Rendering::CreateRoundedRectanglePath(bounds, radius, path);
	graphics.PushClip(path);
	Color base = Rendering::Compose(palette.solidBackgroundTertiary, palette.solidBackgroundBase);
	graphics.FillRectangle(this->project.picture != nullptr ? Color::FromArgb(255, 0, 0, 0) : base, bounds);
	if (this->project.picture != nullptr)
	{
		float width = (float)this->project.picture->GetWidth();
		float height = (float)this->project.picture->GetHeight();
		float scale = std::min(bounds.width / width, bounds.height / height);
		if (std::fabs(width / height - bounds.width / bounds.height) < 0.1f)
			scale = std::max(bounds.width / width, bounds.height / height);
		graphics.DrawImage(this->project.picture.get(), Rect(bounds.x + (bounds.width - width * scale) * 0.5f, bounds.y + (bounds.height - height * scale) * 0.5f, width * scale, height * scale));
	}
	else
	{
		Color line = Rendering::Compose(palette.textDisabled, base);
		float unit = std::min(bounds.width, bounds.height * 1.6f) * 0.32f;
		Rect film(bounds.x + (bounds.width - unit) * 0.5f, bounds.y + (bounds.height - unit * 0.7f) * 0.5f, unit, unit * 0.7f);
		graphics.DrawRoundedRectangle(line, film, 3.0f, 1.5f);
		for (int i = 0; i < 4; i++)
		{
			float x = film.x + film.width * (0.14f + 0.24f * i) - 1.0f;
			graphics.FillRectangle(line, Rect(x, film.y + film.height * 0.12f, 2.0f, 2.0f));
			graphics.FillRectangle(line, Rect(x, film.y + film.height * 0.88f - 2.0f, 2.0f, 2.0f));
		}
	}
	graphics.PopClip();
}

void ProjectCard::PaintGrid(Graphics& graphics)
{
	const Palette& palette = this->GetPalette();
	float width = this->bounds.width;
	float height = this->bounds.height;
	Rect full(0.0f, 0.0f, width, height);

	if (this->isHovered || this->isPressed || this->isSelected)
	{
		Color fill = this->isPressed ? palette.subtleFillTertiary : palette.subtleFillSecondary;
		graphics.FillRoundedRectangle(fill, full, Rendering::overlayCornerRadius);
	}

	float inset = ProjectCard::tilePadding;
	Rect thumb(inset, inset, std::max(1.0f, width - inset * 2.0f), std::max(24.0f, height - inset - ProjectCard::captionHeight));
	this->PaintThumbnail(graphics, thumb, 6.0f);

	if (this->isSelected)
		graphics.DrawRoundedRectangle(palette.accentDefault, thumb, 6.0f, 2.0f);
	else
		graphics.DrawRoundedRectangle(palette.cardStroke, thumb, 6.0f, 1.0f);

	TextFormat titleFormat;
	titleFormat.vertical = VerticalAlignment::Center;
	titleFormat.singleLine = true;
	titleFormat.ellipsis = true;
	if (this->isNameVisible)
		graphics.DrawText(this->project.name, Typography::GetFont(TextStyle::BodyStrong), Rect(thumb.x + 2.0f, thumb.Bottom() + 6.0f, thumb.width - 4.0f, 22.0f), palette.textPrimary, titleFormat);

	std::wstring meta = this->project.date + L"  |  " + GetMediaDurationLabel(this->project.durationSeconds);
	graphics.DrawText(meta, Typography::GetFont(TextStyle::Caption), Rect(thumb.x + 2.0f, thumb.Bottom() + 28.0f, thumb.width - 4.0f, 18.0f), palette.textSecondary, titleFormat);
}

void ProjectCard::PaintList(Graphics& graphics)
{
	const Palette& palette = this->GetPalette();
	float width = this->bounds.width;
	float height = this->bounds.height;
	Rect full(0.0f, 0.0f, width, height);

	if (this->isHovered || this->isPressed || this->isSelected)
	{
		Color fill = this->isPressed ? palette.subtleFillTertiary : palette.subtleFillSecondary;
		graphics.FillRoundedRectangle(fill, full, Rendering::overlayCornerRadius);
	}

	float thumbWidth = 88.0f;
	float thumbHeight = 50.0f;
	Rect thumb(8.0f, (height - thumbHeight) / 2.0f, thumbWidth, thumbHeight);
	this->PaintThumbnail(graphics, thumb, 4.0f);
	graphics.DrawRoundedRectangle(this->isSelected ? palette.accentDefault : palette.cardStroke, thumb, 4.0f, this->isSelected ? 2.0f : 1.0f);

	TextFormat titleFormat;
	titleFormat.vertical = VerticalAlignment::Center;
	titleFormat.singleLine = true;
	titleFormat.ellipsis = true;
	float textX = thumbWidth + 24.0f;
	if (this->isNameVisible)
		graphics.DrawText(this->project.name, Typography::GetFont(TextStyle::BodyStrong), Rect(textX, height * 0.5f - 22.0f, std::max(0.0f, width - textX - 16.0f), 22.0f), palette.textPrimary, titleFormat);

	std::wstring meta = this->project.date + L"  |  " + GetMediaDurationLabel(this->project.durationSeconds);
	graphics.DrawText(meta, Typography::GetFont(TextStyle::Caption), Rect(textX, height * 0.5f + 1.0f, std::max(0.0f, width - textX - 16.0f), 18.0f), palette.textSecondary, titleFormat);
}

void ProjectCard::OnPaint(Graphics& graphics)
{
	if (this->isListMode)
		this->PaintList(graphics);
	else
		this->PaintGrid(graphics);
}

void ProjectCard::OnMouseUp(const MouseEventArgs& e)
{
	if (e.button != 1)
		return;

	bool wasPressed = this->isPressed;
	this->SetPressed(false);

	if (wasPressed && Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height).Contains(e.location))
		this->OnClick(e);
}

void ProjectCard::OnDoubleClick(const MouseEventArgs& e)
{
	if (Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height).Contains(e.location) == false)
		return;

	if (this->onActivate)
		this->onActivate();
}




HomePage::HomePage()
{
	showsHover = false;
	this->scrollBar = this->Add(std::make_unique<ScrollBar>());
	this->scrollBar->visible = false;
	this->scrollBar->SetAlwaysWide(true); // It has to be seen that there are more projects below.
	this->scrollBar->SetOrientation(Orientation::Vertical);
	this->scrollBar->onValueChanged = [this]()
	{
		if (this->isSyncingScroll)
			return;

		this->SetScroll((float)this->scrollBar->GetValue());
	};
}

void HomePage::Build()
{
	this->projectView = this->Add(std::make_unique<Control>());

	this->banner = this->Add(std::make_unique<CreateProjectBanner>());
	this->banner->onClick = [this]() { this->CreateProject(); };

	this->templateButton = this->Add(std::make_unique<Button>());
	this->templateButton->onClick = [this]() { this->ChooseTemplate(); };

	this->headingLabel = this->Add(std::make_unique<Label>(L"", TextStyle::Subtitle, TextLevel::Primary));

	this->searchBox = this->Add(std::make_unique<TextBox>());
	this->searchBox->onTextChanged = [this]()
	{
		this->searchText = this->searchBox->GetText();
		this->ApplyFilterAndLayout();
	};

	this->gridButton = this->Add(std::make_unique<HomeIconButton>(HomeIcon::Grid));
	this->gridButton->onClick = [this]() { this->SetListMode(false); };

	this->listButton = this->Add(std::make_unique<HomeIconButton>(HomeIcon::List));
	this->listButton->onClick = [this]() { this->SetListMode(true); };

	this->deleteButton = this->Add(std::make_unique<HomeIconButton>(HomeIcon::Trash));
	this->deleteButton->onClick = [this]() { this->DeleteSelected(); };

	this->galleryButton = this->Add(std::make_unique<HomeIconButton>(HomeIcon::Gallery));
	this->galleryButton->onClick = [this]()
	{
		if (this->onOpenGallery)
			this->onOpenGallery();
	};

	this->languageButton = this->Add(std::make_unique<HomeIconButton>(HomeIcon::Language));
	this->languageButton->onClick = [this]() { this->ShowLanguageMenu(); };

	this->openButton = this->Add(std::make_unique<HomeIconButton>(HomeIcon::Open));
	this->openButton->onClick = [this]()
	{
		std::wstring path = ChooseProject(this->window);
		if (path.empty() == false && this->onOpenProject)
			this->onOpenProject(path, false);
	};

	this->settingsButton = this->Add(std::make_unique<HomeIconButton>(HomeIcon::Settings));
	this->settingsButton->onClick = [this]() { SettingsDialog::Open(this->window); };

	this->emptyLabel = this->projectView->Add(std::make_unique<Label>(L"", TextStyle::Body, TextLevel::Secondary));
	this->emptyLabel->horizontalAlignment = HorizontalAlignment::Center;
	this->emptyLabel->visible = false;

	this->renameBox = this->projectView->Add(std::make_unique<EditorProjectTitle>());
	this->renameBox->visible = false;
	this->renameBox->onNameCommitted = [this](const std::wstring& name)
	{
		if (this->selectedProject < 0 || name == this->projects[this->selectedProject].name)
			return;

		std::wstring path = ProjectFile::Rename(this->projects[this->selectedProject].path, name);
		this->Refresh();
		this->SelectPath(path);
	};
	this->renameBox->onEditingChanged = [this]()
	{
		bool isEditing = this->renameBox->IsEditing();
		this->renameBox->visible = isEditing;
		for (int i = 0; i < (int)this->cards.size(); i++)
			this->cards[i]->SetNameVisible(isEditing == false || i != this->selectedProject);
		this->Invalidate();
	};

	this->gridButton->SetChecked(true);
	this->UpdateTexts();
	this->isBuilt = true;
	this->Refresh();
}

void HomePage::UpdateTexts()
{
	this->headingLabel->text = Tr(L"Projects");
	this->templateButton->text = Tr(L"From a template...");
	this->templateButton->toolTipText = Tr(L"A new project with a ready-made intro, titles and music");
	this->searchBox->placeholder = Tr(L"Search projects");
	this->gridButton->toolTipText = Tr(L"Grid view");
	this->listButton->toolTipText = Tr(L"List view");
	this->deleteButton->toolTipText = Tr(L"Delete the selected project");
	this->galleryButton->toolTipText = Tr(L"Controls gallery");
	this->languageButton->toolTipText = Tr(L"Language");
	this->openButton->toolTipText = Tr(L"Open a project from another folder");
	this->settingsButton->toolTipText = Tr(L"Settings");
	this->emptyLabel->text = this->projects.empty() ? Tr(L"Your projects will be here. Create the first one with the button above.") : Tr(L"No projects found");
}

void HomePage::ApplyLanguage()
{
	if (this->isBuilt == false)
		return;

	this->UpdateTexts();
	this->Invalidate();
}

void HomePage::ShowLanguageMenu()
{
	if (this->window == nullptr)
		return;

	MenuItem automatic = MenuItem::Create(Tr(L"Automatic"), []() { Language::Set(Language::automaticCode); });
	automatic.checkable = true;
	automatic.checked = Language::IsAutomatic();
	std::vector<MenuItem> items = { automatic, MenuItem::Separator() };
	for (const LanguageInfo& language : Language::GetLanguages())
	{
		std::wstring code = language.code;
		MenuItem item = MenuItem::Create(language.name, [code]() { Language::Set(code); });
		item.checkable = true;
		item.checked = Language::IsAutomatic() == false && code == Language::GetCode();
		items.push_back(item);
	}

	auto menu = std::make_unique<MenuPopup>();
	menu->SetItems(items);
	float width = menu->bounds.width - menu->shadowMargin * 2.0f;
	Point corner = this->languageButton->LocalToWindow(Point(this->languageButton->bounds.width, this->languageButton->bounds.height + 4.0f));
	menu.release()->ShowAt(this->window, Point(corner.x - width, corner.y));
}

void HomePage::RefreshLayout()
{
	if (this->isBuilt)
		this->ApplyFilterAndLayout();
}

int HomePage::GetProjectCount() const
{
	return (int)this->projects.size();
}

void HomePage::Refresh()
{
	if (this->isBuilt == false)
		return;

	std::wstring selected = this->selectedProject >= 0 ? this->projects[this->selectedProject].path : L"";
	for (ProjectCard* card : this->cards)
		this->projectView->RemoveChild(card);
	this->cards.clear();
	this->projects = ProjectFile::GetProjects();
	for (const ProjectInfo& project : this->projects)
		this->AddProjectCard(project);

	this->UpdateTexts();
	this->SelectPath(selected);
	this->ApplyFilterAndLayout();
}

void HomePage::SelectPath(const std::wstring& path)
{
	int index = -1;
	for (int i = 0; i < (int)this->projects.size(); i++)
	{
		if (this->projects[i].path == path)
			index = i;
	}
	this->SelectProject(index);
}

void HomePage::CreateNewProject()
{
	this->CreateProject();
}

bool HomePage::MatchesSearch(const ProjectInfo& project) const
{
	if (this->searchText.empty())
		return true;

	std::wstring name = project.name;
	std::wstring query = this->searchText;
	for (wchar_t& character : name)
		character = (wchar_t)std::towlower(character);
	for (wchar_t& character : query)
		character = (wchar_t)std::towlower(character);

	return name.find(query) != std::wstring::npos;
}

std::vector<int> HomePage::GetVisibleProjects() const
{
	std::vector<int> visible;
	for (int i = 0; i < (int)this->projects.size(); i++)
	{
		if (this->MatchesSearch(this->projects[i]))
			visible.push_back(i);
	}

	return visible;
}

void HomePage::AddProjectCard(const ProjectInfo& project)
{
	ProjectCard* card = this->projectView->Add(std::make_unique<ProjectCard>(project));
	card->projectIndex = (int)this->cards.size();
	card->onClick = [this, card]()
	{
		/* One click opens the project as soon as the button is released. */
		this->SelectProject(card->projectIndex);
		if (this->onOpenProject)
			this->onOpenProject(card->GetProject().path, false);
	};
	card->onActivate = [this, card]()
	{
		if (this->onOpenProject)
			this->onOpenProject(card->GetProject().path, false);
	};
	card->onSelected = [this, card]() { this->SelectProject(card->projectIndex); };
	card->onContextMenu = [this, card](Point point)
	{
		this->SelectProject(card->projectIndex);
		this->ShowProjectMenu(point);
	};
	this->cards.push_back(card);
}

void HomePage::ShowProjectMenu(Point point)
{
	if (this->window == nullptr || this->selectedProject < 0)
		return;

	std::wstring path = this->projects[this->selectedProject].path;
	std::vector<MenuItem> items;
	items.push_back(MenuItem::Create(Tr(L"Open"), [this, path]() { if (this->onOpenProject) this->onOpenProject(path, false); }));
	items.push_back(MenuItem::Create(Tr(L"Rename"), [this]() { this->StartRenaming(); }, L"F2"));
	items.push_back(MenuItem::Create(Tr(L"Duplicate"), [this]() { this->DuplicateSelected(); }));
	std::vector<MenuItem> versions;
	for (const ProjectVersion& version : ProjectFile::GetVersions(path))
	{
		if (versions.size() >= 16)
			break;
		std::wstring file = version.path;
		versions.push_back(MenuItem::Create(version.date + L"   " + GetMediaDurationLabel(version.durationSeconds), [this, path, file]()
		{
			if (ProjectFile::RestoreVersion(path, file) && this->onOpenProject)
				this->onOpenProject(path, false);
		}));
	}
	if (versions.empty() == false)
		items.push_back(MenuItem::CreateSubMenu(Tr(L"Earlier versions"), versions));
	items.push_back(MenuItem::Create(Tr(L"Show in the Explorer"), [path]() { ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + path + L"\"").c_str(), nullptr, SW_SHOWNORMAL); }));
	items.push_back(MenuItem::Separator());
	items.push_back(MenuItem::Create(Tr(L"Delete"), [this]() { this->DeleteSelected(); }, L"Del"));
	MenuPopup::Open(this, items, point);
}

void HomePage::StartRenaming()
{
	if (this->selectedProject < 0 || this->cards[this->selectedProject]->visible == false)
		return;

	const ProjectCard* card = this->cards[this->selectedProject];
	Rect name = card->GetNameBounds();
	this->renameBox->SetProjectName(this->projects[this->selectedProject].name);
	this->renameBox->SetBounds(card->bounds.x + name.x, card->bounds.y + name.y, name.width, name.height);
	this->renameBox->visible = true;

	/* The tiles were added after it. */
	std::vector<std::unique_ptr<Control>>& views = this->projectView->children;
	auto box = std::find_if(views.begin(), views.end(), [this](const std::unique_ptr<Control>& control) { return control.get() == this->renameBox; });
	std::rotate(box, box + 1, views.end());
	this->renameBox->BeginEditing();
}

std::wstring HomePage::ChooseProject(const Window* window)
{
	std::vector<wchar_t> file(4096, L'\0');
	std::wstring filter = Tr(L"QuickCut projects") + std::wstring(1, L'\0') + L"*.qcproj" + std::wstring(2, L'\0');
	std::wstring folder = ProjectFile::GetFolder();
	OPENFILENAMEW dialog = {};
	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = window != nullptr ? window->GetHandle() : nullptr;
	dialog.lpstrFilter = filter.c_str();
	dialog.lpstrFile = file.data();
	dialog.nMaxFile = (DWORD)file.size();
	dialog.lpstrInitialDir = folder.c_str();
	dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	return GetOpenFileNameW(&dialog) != FALSE ? file.data() : L"";
}

void HomePage::DuplicateSelected()
{
	if (this->selectedProject < 0)
		return;

	std::wstring path = ProjectFile::Duplicate(this->projects[this->selectedProject].path);
	this->Refresh();
	this->SelectPath(path);
}

void HomePage::ApplyFilterAndLayout()
{
	if (this->isBuilt == false || this->banner == nullptr || this->bounds.width <= 0.0f || this->bounds.height <= 0.0f)
		return;

	float padding = 24.0f;
	float width = this->bounds.width;
	float height = this->bounds.height;
	float contentWidth = std::max(120.0f, width - padding * 2.0f);

	/* Create project banner: an accent strip across the whole page, lower in a small window so the projects get the room. */
	float bannerHeight = std::round(std::min(112.0f, std::max(72.0f, height * 0.12f)));
	const float templateWidth = std::min(200.0f, contentWidth * 0.3f);
	this->banner->SetBounds(padding, padding, contentWidth - templateWidth - 12.0f, bannerHeight);
	this->templateButton->SetBounds(width - padding - templateWidth, padding, templateWidth, bannerHeight);

	/* Heading row: Projects on the left, search box and icon buttons on the right. */
	float headerY = padding + bannerHeight + 20.0f;
	float rightControls = 7.0f * 32.0f + 7.0f * 8.0f;
	float searchWidth = std::max(80.0f, std::min(280.0f, contentWidth - 120.0f - rightControls));
	float headingWidth = std::max(60.0f, contentWidth - searchWidth - rightControls - 16.0f);
	this->headingLabel->SetBounds(padding, headerY, headingWidth, 32.0f);

	float x = width - padding;
	auto placeRight = [&](Control* control)
	{
		x -= 32.0f;
		control->SetBounds(x, headerY, 32.0f, 32.0f);
		x -= 8.0f;
	};

	placeRight(this->settingsButton);
	placeRight(this->languageButton);
	placeRight(this->galleryButton);
	placeRight(this->openButton);
	placeRight(this->deleteButton);
	placeRight(this->listButton);
	placeRight(this->gridButton);
	this->searchBox->SetBounds(x - searchWidth, headerY, searchWidth, 32.0f);

	/* The tiles scroll in a view of their own below the heading. It's a little wider than the page, so the pictures line up with the banner and not the frames around them. */
	float inset = ProjectCard::tilePadding;
	float viewTop = headerY + 32.0f + 10.0f;
	float viewWidth = contentWidth + inset * 2.0f;
	this->projectView->SetBounds(padding - inset, viewTop, viewWidth, std::max(1.0f, height - viewTop));

	float top = -this->scrollY;
	std::vector<int> visible = this->GetVisibleProjects();
	for (ProjectCard* card : this->cards)
		card->visible = false;

	float endY = 0.0f;
	this->emptyLabel->visible = visible.empty();
	if (visible.empty())
	{
		this->emptyLabel->SetBounds(0.0f, top + 24.0f, viewWidth, 24.0f);
		endY = 72.0f;
	}
	else if (this->isListMode)
	{
		const float rowHeight = 64.0f;
		const float rowGap = 4.0f;
		for (int i = 0; i < (int)visible.size(); i++)
		{
			ProjectCard* card = this->cards[visible[i]];
			card->SetListMode(true);
			card->visible = true;
			card->SetBounds(0.0f, top + i * (rowHeight + rowGap), viewWidth, rowHeight);
		}

		endY = visible.size() * (rowHeight + rowGap) - rowGap;
	}
	else
	{
		/* As many columns as fit, their tiles share the width that's left over. */
		const float minimumTileWidth = 196.0f;
		const float tileGap = 4.0f;
		const float rowGap = 8.0f;
		int columns = std::max(1, (int)((viewWidth + tileGap) / (minimumTileWidth + tileGap)));
		float tileWidth = (viewWidth - (columns - 1) * tileGap) / (float)columns;
		float tileHeight = std::round((tileWidth - inset * 2.0f) * 9.0f / 16.0f) + inset + ProjectCard::captionHeight;
		for (int i = 0; i < (int)visible.size(); i++)
		{
			ProjectCard* card = this->cards[visible[i]];
			card->SetListMode(false);
			card->visible = true;
			card->SetBounds((i % columns) * (tileWidth + tileGap), top + (i / columns) * (tileHeight + rowGap), tileWidth, tileHeight);
		}

		int rows = ((int)visible.size() + columns - 1) / columns;
		endY = rows * (tileHeight + rowGap) - rowGap;
	}

	this->contentHeight = endY + padding;
	float maximumScroll = std::max(0.0f, this->contentHeight - this->projectView->bounds.height);
	if (this->scrollY > maximumScroll)
		this->SetScroll(maximumScroll);

	this->UpdateScrollBar();
	this->Invalidate();
}

void HomePage::UpdateScrollBar()
{
	if (this->scrollBar == nullptr)
		return;

	if (this->projectView == nullptr)
		return;

	const Rect& view = this->projectView->bounds;
	bool needsScroll = this->contentHeight > view.height + 1.0f;
	this->scrollBar->visible = needsScroll;
	if (needsScroll == false)
		return;

	this->scrollBar->SetBounds(this->bounds.width - 16.0f, view.y, 16.0f, std::max(1.0f, view.height - 4.0f));
	this->isSyncingScroll = true;
	this->scrollBar->SetState(0, (int)std::ceil(this->contentHeight), (int)view.height, (int)std::lround(this->scrollY));
	this->isSyncingScroll = false;
}

void HomePage::SetScroll(float value)
{
	float maximum = std::max(0.0f, this->contentHeight - this->projectView->bounds.height);
	value = std::max(0.0f, std::min(maximum, value));
	float delta = value - this->scrollY;
	if (delta == 0.0f)
		return;

	this->scrollY = value;
	for (ProjectCard* card : this->cards)
	{
		if (card->visible)
			card->SetBounds(card->bounds.x, card->bounds.y - delta, card->bounds.width, card->bounds.height);
	}

	if (this->emptyLabel != nullptr && this->emptyLabel->visible)
		this->emptyLabel->SetBounds(this->emptyLabel->bounds.x, this->emptyLabel->bounds.y - delta, this->emptyLabel->bounds.width, this->emptyLabel->bounds.height);

	this->UpdateScrollBar();
	this->Invalidate();
}

void HomePage::SelectProject(int index)
{
	if (index < 0 || index >= (int)this->projects.size())
		index = -1;

	this->selectedProject = index;
	for (int i = 0; i < (int)this->cards.size(); i++)
		this->cards[i]->SetSelected(i == index);

	/* The one Tab has reached comes into sight. */
	if (index >= 0 && index < (int)this->cards.size() && this->cards[index]->IsFocusVisible())
	{
		const Rect& card = this->cards[index]->bounds;
		float height = this->projectView->bounds.height;
		if (card.y < 0.0f)
			this->SetScroll(this->scrollY + card.y - 8.0f);
		else if (card.Bottom() > height)
			this->SetScroll(this->scrollY + card.Bottom() - height + 8.0f);
	}

	if (this->deleteButton != nullptr)
		this->deleteButton->enabled = index >= 0;

	this->Invalidate();
}

void HomePage::SetListMode(bool value)
{
	if (this->isListMode == value)
		return;

	this->isListMode = value;
	if (this->gridButton != nullptr)
		this->gridButton->SetChecked(value == false);
	if (this->listButton != nullptr)
		this->listButton->SetChecked(value);

	this->scrollY = 0.0f;
	this->ApplyFilterAndLayout();
}

/* Writes an empty project and opens it. */
void HomePage::CreateProject()
{
	if (this->searchBox->GetText().empty() == false)
		this->searchBox->SetText(L"");

	ProjectData project;
	project.name = ProjectFile::CreateName();
	std::wstring path = ProjectFile::CreatePath(project.name);
	if (ProjectFile::Save(path, project) == false)
	{
		ShowMessage(this->window, Tr(L"The project couldn't be saved") + L":\n" + path, L"QuickCut", MB_OK | MB_ICONWARNING);
		return;
	}
	if (this->onOpenProject)
		this->onOpenProject(path, true);
}

void HomePage::ChooseTemplate()
{
	std::unique_ptr<ChooseTemplateDialog> dialog = std::make_unique<ChooseTemplateDialog>();
	dialog->onChosen = [this](const std::wstring& path) { this->UseTemplate(path); };
	OpenInMiddle(this->window, std::move(dialog));
}

/* Without any files the places stay empty, they can be filled in the editor too. */
void HomePage::UseTemplate(const std::wstring& path)
{
	HWND owner = this->window != nullptr ? this->window->GetHandle() : nullptr;
	std::vector<std::wstring> files = ChooseMediaFiles(owner, -1, true);
	HCURSOR previous = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
	std::wstring created = CreateFromTemplate(path, files);
	SetCursor(previous);
	if (created.empty())
	{
		ShowMessage(this->window, Tr(L"The project couldn't be made from this template."), L"QuickCut", MB_OK | MB_ICONWARNING);
		this->Refresh();
		return;
	}
	if (this->onOpenProject)
		this->onOpenProject(created, false);
}

/* The files of the videos aren't touched, only the project goes into the recycle bin. */
void HomePage::DeleteSelected()
{
	if (this->selectedProject < 0 || this->selectedProject >= (int)this->projects.size())
		return;

	const ProjectInfo& project = this->projects[this->selectedProject];
	std::wstring text = Tr(L"Move this project to the recycle bin?") + L"\n\n" + project.name + L"\n\n" + Tr(L"Your videos, pictures and sounds stay where they are.");
	if (ShowMessage(this->window, text, Tr(L"Delete the project"), MB_YESNO | MB_ICONQUESTION) != IDYES)
		return;

	ProjectFile::Delete(project.path);
	this->Refresh();
}

/* The keys for the selected project. */
bool HomePage::OnChildKeyDown(const KeyEventArgs& e)
{
	if (this->renameBox->IsEditing() || this->searchBox->isFocused || e.control || e.alt)
		return false;

	/* Also without a mouse wheel. */
	float page = std::max(96.0f, this->projectView->bounds.height - 96.0f);
	switch (e.virtualKey)
	{
		case VK_NEXT: this->SetScroll(this->scrollY + page); return true;
		case VK_PRIOR: this->SetScroll(this->scrollY - page); return true;
		case VK_HOME: this->SetScroll(0.0f); return true;
		case VK_END: this->SetScroll(this->contentHeight); return true;
		default: break;
	}
	if (this->selectedProject < 0)
		return false;

	switch (e.virtualKey)
	{
		case VK_DELETE: this->DeleteSelected(); return true;
		case VK_F2: this->StartRenaming(); return true;
		default: return false;
	}
}

void HomePage::OnPaint(Graphics& graphics)
{
	const Palette& palette = this->GetPalette();
	this->surfaceColor = palette.solidBackgroundBase;
	graphics.FillRectangle(palette.solidBackgroundBase, Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height));
}

void HomePage::OnBoundsChanged()
{
	if (this->isBuilt)
		this->ApplyFilterAndLayout();
}

bool HomePage::OnMouseWheel(const MouseEventArgs& e)
{
	if (this->projectView == nullptr || this->contentHeight <= this->projectView->bounds.height + 1.0f)
		return false;

	this->SetScroll(this->scrollY - (e.wheelDelta > 0 ? 96.0f : -96.0f));
	return true;
}
}

void QuickCut::HomeIconButton::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Button;
	element.canClick = true;
	if (isChecked)
		element.checkState = 1;
}

void QuickCut::CreateProjectBanner::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Button;
	element.canClick = true;
	element.name = Tr(L"Create project");
}

void QuickCut::ProjectCard::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::ListItem;
	element.canClick = true;
	element.name = project.name;
	element.help = project.date + (project.durationSeconds > 0.0 ? L", " + GetMediaDurationLabel(project.durationSeconds) : L"");
	element.selectState = isSelected ? 1 : 0;
}

/* With the keyboard the focus chooses a project, and Enter opens it. */
bool QuickCut::ProjectCard::OnKeyDown(const KeyEventArgs& e)
{
	if (e.virtualKey != VK_RETURN && e.virtualKey != VK_SPACE)
		return false;
	if (onActivate)
		onActivate();
	return true;
}

void QuickCut::ProjectCard::OnFocusChanged(bool focused)
{
	Control::OnFocusChanged(focused);
	if (focused && showFocusCues && isSelected == false && onSelected)
		onSelected();
	Invalidate();
}

void QuickCut::ProjectCard::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (action == AccessibleAction::Select && onSelected)
		onSelected();
	else if (action == AccessibleAction::Click && onActivate)
		onActivate();
}
