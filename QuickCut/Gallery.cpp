#include "Gallery.h"

#include <algorithm>
#include <cmath>
#include <functional>


using namespace LightWinUI3;

static const wchar_t* const stateNames[5] = { L"Rest", L"Pointer over", L"Pressed", L"Keyboard focus", L"Disabled" };

/* Path of a file next to the executable. */
static std::wstring GetExecutableDirectory()
{
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	std::wstring directory = path;
	size_t separator = directory.find_last_of(L"\\/");
	return separator == std::wstring::npos ? L"" : directory.substr(0, separator + 1);
}

static std::wstring GetSampleImagePath()
{
	return GetExecutableDirectory() + L"Resources\\sample.png";
}

static Label* AddCaption(Control* parent, const std::wstring& text, float x, float y, float width, float height = 16.0f, TextLevel level = TextLevel::Secondary, HorizontalAlignment alignment = HorizontalAlignment::Left)
{
	Label* label = parent->Add(std::make_unique<Label>(text, TextStyle::Caption, level));
	label->horizontalAlignment = alignment;
	label->SetBounds(x, y, width, height);
	return label;
}

static Label* AddBody(Control* parent, const std::wstring& text, float x, float y, float width, float height, TextLevel level = TextLevel::Primary)
{
	Label* label = parent->Add(std::make_unique<Label>(text, TextStyle::Body, level));
	label->SetBounds(x, y, width, height);
	return label;
}

static std::unique_ptr<Card> MakeCard(const std::wstring& header, TextStyle headerStyle = TextStyle::BodyStrong)
{
	auto card = std::make_unique<Card>();
	card->header = header;
	card->headerStyle = headerStyle;
	return card;
}

/* Pins a control to one of the preview states: 0 live, 1 pointer over, 2 pressed, 3 keyboard focus, 4 disabled. */
static void SetCellState(Control* control, int state)
{
	switch (state)
	{
		case 1:
			control->forcedState = VisualState::PointerOver;
			break;

		case 2:
			control->forcedState = VisualState::Pressed;
			break;

		case 3:
			control->forcedState = VisualState::Rest;
			control->forceFocusVisual = true;
			break;

		case 4:
			control->forcedState = VisualState::Rest;
			control->enabled = false;
			break;

		default:
			break;
	}
}

using StateCell = std::pair<std::wstring, std::unique_ptr<Control>>;

/* Adds a row of labelled controls in the given states, returns the bottom y of the row. */
static float AddStateCells(Card* card, float x, float y, float cellWidth, float controlHeight, float gap, std::vector<StateCell>& cells, float controlWidth = 0.0f)
{
	float usedWidth = controlWidth > 0.0f ? controlWidth : cellWidth;
	for (size_t i = 0; i < cells.size(); i++)
	{
		float cellX = x + i * (cellWidth + gap);
		AddCaption(card, cells[i].first, cellX, y, cellWidth, 16.0f);
		cells[i].second->SetBounds(cellX, y + 20.0f, usedWidth, controlHeight);
		card->Add(std::move(cells[i].second));
	}

	return y + 20.0f + controlHeight;
}

/* Creates one control per preview state (live, hover, pressed, focus, disabled). */
template<typename T, typename Setup>
static float AddStandardStateRow(Card* card, float x, float y, float cellWidth, float controlHeight, float gap, Setup setup, float controlWidth = 0.0f)
{
	std::vector<StateCell> cells;
	for (int state = 0; state < 5; state++)
	{
		auto control = std::make_unique<T>();
		setup(control.get());
		SetCellState(control.get(), state);
		cells.push_back({ stateNames[state], std::move(control) });
	}

	return AddStateCells(card, x, y, cellWidth, controlHeight, gap, cells, controlWidth);
}




namespace QuickCut
{
	GalleryPage::GalleryPage()
{
	this->scrollBar = this->Add(std::make_unique<ScrollBar>());
	this->scrollBar->visible = false;
	this->scrollBar->SetOrientation(Orientation::Vertical);
	this->scrollBar->onValueChanged = [this]()
	{
		if (this->isSyncingScroll)
			return;

		this->SetScroll((float)this->scrollBar->GetValue());
	};
}

void GalleryPage::BeginLayout()
{
	for (auto it = this->children.begin(); it != this->children.end();)
	{
		if (it->get() == this->scrollBar)
		{
			++it;
			continue;
		}

		(*it)->AttachWindow(nullptr);
		it = this->children.erase(it);
	}

	this->content.clear();
	this->columnHeights[0] = 24.0f;
	this->columnHeights[1] = 24.0f;
	this->contentHeight = 0.0f;
	this->scrollY = 0.0f;
}

void GalleryPage::ShiftCardChildren(Control* card, float dx, float dy)
{
	for (std::unique_ptr<Control>& child : card->children)
	{
		child->bounds.x += dx;
		child->bounds.y += dy;
	}
}

LightWinUI3::Card* GalleryPage::PlaceCardAt(std::unique_ptr<Card> card, float x, float y, float width, float contentHeight)
{
	Card* raw = card.get();
	float padding = raw->GetPadding();
	float headerHeight = raw->header.empty() ? 0.0f : Graphics::MeasureText(raw->header, Typography::GetFont(raw->headerStyle)).height + 12.0f;
	float cardHeight = padding + headerHeight + contentHeight + padding;

	raw->SetBounds(x, y, width, cardHeight);
	this->ShiftCardChildren(raw, padding, padding + headerHeight);
	this->AddChild(std::move(card));
	this->content.push_back(raw);
	this->contentHeight = std::max(this->contentHeight, y + cardHeight + 24.0f);
	return raw;
}

LightWinUI3::Card* GalleryPage::PlaceCard(std::unique_ptr<Card> card, float x, float y, float width, float contentHeight)
{
	return this->PlaceCardAt(std::move(card), 24.0f + x, 24.0f + y, width, contentHeight);
}

/* Moves the columns of a card that don't fit into its width to new lines below. Returns the new height of the content. */
static float WrapColumns(Card* card, float availableWidth, float contentHeight)
{
	const float lineGap = 16.0f;
	std::vector<Control*> controls;
	for (std::unique_ptr<Control>& child : card->children)
		controls.push_back(child.get());
	std::stable_sort(controls.begin(), controls.end(), [](Control* a, Control* b) { return a->bounds.x < b->bounds.x; });

	/* Controls above each other form a column and stay together. */
	float lineStart = 0.0f;
	int line = 0;
	for (size_t i = 0; i < controls.size();)
	{
		float left = controls[i]->bounds.x;
		float right = left;
		size_t end = i;
		while (end < controls.size() && (end == i || controls[end]->bounds.x < right))
		{
			right = std::max(right, controls[end]->bounds.Right());
			end++;
		}

		if (left > lineStart && right - lineStart > availableWidth)
		{
			lineStart = left;
			line++;
		}

		for (; i < end; i++)
		{
			controls[i]->bounds.x -= lineStart;
			controls[i]->bounds.y += line * (contentHeight + lineGap);
		}
	}

	return contentHeight + line * (contentHeight + lineGap);
}

LightWinUI3::Card* GalleryPage::AddCard(std::unique_ptr<Card> card, float contentWidth, float contentHeight, bool fullWidth)
{
	float padding = card->GetPadding();
	float headerHeight = card->header.empty() ? 0.0f : Graphics::MeasureText(card->header, Typography::GetFont(card->headerStyle)).height + 12.0f;
	bool useTwoColumns = this->bounds.width >= 1264.0f;
	float cardWidth = fullWidth ? std::max(600.0f, this->bounds.width - 48.0f) : std::min(600.0f, std::max(320.0f, this->bounds.width - 48.0f));
	contentHeight = WrapColumns(card.get(), cardWidth - padding * 2.0f, contentHeight);
	float cardHeight = padding + headerHeight + contentHeight + padding;
	float x = 24.0f;
	float y = 24.0f;

	if (fullWidth)
	{
		y = std::max(this->columnHeights[0], this->columnHeights[1]);
		this->columnHeights[0] = y + cardHeight + 16.0f;
		this->columnHeights[1] = y + cardHeight + 16.0f;
	}
	else if (useTwoColumns)
	{
		int column = this->columnHeights[0] <= this->columnHeights[1] ? 0 : 1;
		x = 24.0f + column * (600.0f + 16.0f);
		y = this->columnHeights[column];
		this->columnHeights[column] += cardHeight + 16.0f;
	}
	else
	{
		y = std::max(this->columnHeights[0], this->columnHeights[1]);
		this->columnHeights[0] = y + cardHeight + 16.0f;
		this->columnHeights[1] = y + cardHeight + 16.0f;
	}

	this->contentHeight = std::max(std::max(this->columnHeights[0], this->columnHeights[1]) + 8.0f, 24.0f + cardHeight + 24.0f);
	return this->PlaceCardAt(std::move(card), x, y, cardWidth, contentHeight);
}

LightWinUI3::Control* GalleryPage::AddDirect(std::unique_ptr<Control> control, float x, float y, float width, float height)
{
	Control* raw = control.get();
	raw->SetBounds(24.0f + x, 24.0f + y, width, height);
	this->AddChild(std::move(control));
	this->content.push_back(raw);
	this->contentHeight = std::max(this->contentHeight, 24.0f + y + height + 24.0f);
	return raw;
}

void GalleryPage::FinishLayout()
{
	if (this->scrollBar != nullptr)
	{
		auto found = std::find_if(this->children.begin(), this->children.end(), [this](const std::unique_ptr<Control>& item) { return item.get() == this->scrollBar; });
		if (found != this->children.end())
		{
			std::unique_ptr<Control> scrollPointer = std::move(*found);
			this->children.erase(found);
			this->children.push_back(std::move(scrollPointer));
		}

		bool needsScroll = this->contentHeight > this->bounds.height + 1.0f;
		this->scrollBar->visible = needsScroll;
		if (needsScroll)
		{
			this->scrollBar->SetBounds(this->bounds.width - 16.0f, 4.0f, 16.0f, this->bounds.height - 8.0f);
			this->scrollBar->SetState(0, (int)std::ceil(this->contentHeight), (int)this->bounds.height, 0);
		}
	}

	this->scrollY = 0.0f;
	this->Invalidate();
}

void GalleryPage::SetScroll(float value)
{
	float maximum = std::max(0.0f, this->contentHeight - this->bounds.height);
	value = std::max(0.0f, std::min(maximum, value));
	float delta = value - this->scrollY;
	if (delta == 0.0f)
		return;

	this->scrollY = value;
	for (Control* child : this->content)
		child->bounds.y -= delta;

	if (this->scrollBar != nullptr)
	{
		this->isSyncingScroll = true;
		this->scrollBar->SetState(0, (int)std::ceil(this->contentHeight), (int)this->bounds.height, (int)std::lround(this->scrollY));
		this->isSyncingScroll = false;
	}

	this->Invalidate();
}

void GalleryPage::OnPaint(Graphics& graphics)
{
	const Palette& palette = this->GetPalette();
	Color layer = Rendering::Compose(palette.layerFill, palette.solidBackgroundBase);
	this->surfaceColor = layer;
	graphics.FillRectangle(layer, Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height));
}

bool GalleryPage::OnMouseWheel(const MouseEventArgs& e)
{
	if (this->contentHeight <= this->bounds.height + 1.0f)
		return false;

	this->SetScroll(this->scrollY - (e.wheelDelta > 0 ? 80.0f : -80.0f));
	return true;
}




TimelineView::TimelineView()
{
	this->cursor = CursorType::Hand;
}

float TimelineView::GetTrackLeft() const
{
	return 56.0f;
}

float TimelineView::GetTrackWidth() const
{
	return std::max(1.0f, this->bounds.width - 56.0f - 16.0f);
}

float TimelineView::GetPlayhead() const
{
	return this->playhead;
}

void TimelineView::SetPlayhead(float value)
{
	this->playhead = std::max(0.0f, std::min(1.0f, value));
	this->Invalidate();
}

void TimelineView::OnPaint(Graphics& graphics)
{
	const Palette& palette = this->GetPalette();
	bool isEnabled = this->IsEffectivelyEnabled();
	Color surface = Rendering::Compose(palette.cardBackgroundSecondary, this->GetParentSurfaceColor());
	Rect bounds(0.0f, 0.0f, this->bounds.width, this->bounds.height);
	graphics.FillRoundedRectangle(surface, bounds, 8.0f);
	graphics.DrawRoundedRectangle(palette.cardStroke, bounds, 8.0f, 1.0f);

	float left = this->GetTrackLeft();
	float trackWidth = this->GetTrackWidth();
	Font caption = Typography::GetFont(TextStyle::Caption);
	Font body = Typography::GetFont(TextStyle::Body);

	/* Ruler with time marks. */
	for (int mark = 0; mark <= 6; mark++)
	{
		float x = left + trackWidth * mark / 6.0f;
		graphics.FillRectangle(Rendering::Compose(palette.dividerStroke, surface), Rect(x, 8.0f, 1.0f, 12.0f));
		wchar_t timeText[16] = {};
		swprintf_s(timeText, L"0:%02d", mark * 6);
		TextFormat format;
		Rect labelRect(x - 24.0f, 18.0f, 48.0f, 16.0f);
		if (mark == 0)
		{
			format.horizontal = TextHorizontalAlignment::Left;
			labelRect = Rect(x, 18.0f, 48.0f, 16.0f);
		}
		else if (mark == 6)
		{
			format.horizontal = TextHorizontalAlignment::Right;
			labelRect = Rect(x - 48.0f, 18.0f, 48.0f, 16.0f);
		}
		else
		{
			format.horizontal = TextHorizontalAlignment::Center;
		}

		graphics.DrawText(timeText, caption, labelRect, Rendering::Compose(palette.textTertiary, surface), surface, format);
	}

	/* Tracks with clip rectangles. */
	const wchar_t* trackNames[3] = { L"V1", L"V2", L"A1" };
	const wchar_t* clipNames[3][2] = { { L"Intro", L"Scene 02" }, { L"Overlay", L"Titles" }, { L"Music.mp3", L"" } };
	const float clipRanges[3][4] = { { 0.00f, 0.32f, 0.36f, 0.70f }, { 0.08f, 0.46f, 0.52f, 0.88f }, { 0.00f, 0.80f, 0.0f, 0.0f } };
	const int clipCounts[3] = { 2, 2, 1 };

	for (int track = 0; track < 3; track++)
	{
		float laneY = 42.0f + track * 44.0f;
		Color laneFill = Rendering::Compose(palette.controlFillTertiary, surface);
		graphics.FillRoundedRectangle(laneFill, Rect(left, laneY, trackWidth, 36.0f), 6.0f);

		TextFormat nameFormat;
		nameFormat.horizontal = TextHorizontalAlignment::Center;
		graphics.DrawText(trackNames[track], caption, Rect(4.0f, laneY, 44.0f, 36.0f), Rendering::Compose(palette.textSecondary, surface), surface, nameFormat);

		for (int clip = 0; clip < clipCounts[track]; clip++)
		{
			float from = clipRanges[track][clip * 2];
			float to = clipRanges[track][clip * 2 + 1];
			Rect clipRect(left + trackWidth * from + 2.0f, laneY + 4.0f, std::max(4.0f, trackWidth * (to - from) - 4.0f), 28.0f);
			Color clipFill = isEnabled ? (track == 2 ? palette.accentTertiary : clip == 0 ? palette.accentDefault : palette.accentSecondary) : palette.accentDisabled;
			graphics.FillRoundedRectangle(clipFill, clipRect, 5.0f);

			Color clipText = Rendering::Compose(palette.textOnAccentPrimary, clipFill);
			TextFormat clipFormat;
			clipFormat.vertical = VerticalAlignment::Center;
			graphics.DrawText(clipNames[track][clip], body, Rect(clipRect.x + 8.0f, clipRect.y, std::max(0.0f, clipRect.width - 16.0f), clipRect.height), clipText, clipFormat);
		}
	}

	/* Playhead: the marker stays in the ruler band and the line only crosses the tracks, so time labels stay readable. */
	float playheadX = left + trackWidth * this->playhead;
	graphics.FillRectangle(palette.accentTextPrimary, Rect(playheadX - 1.0f, 42.0f, 2.0f, this->bounds.height - 48.0f));
	std::vector<Point> marker = { Point(playheadX - 6.0f, 3.0f), Point(playheadX + 6.0f, 3.0f), Point(playheadX + 6.0f, 12.0f), Point(playheadX, 17.0f), Point(playheadX - 6.0f, 12.0f) };
	graphics.FillPolygon(palette.accentTextPrimary, marker);
}

bool TimelineView::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1 || this->IsEffectivelyEnabled() == false)
		return false;

	this->SetPlayhead((e.location.x - this->GetTrackLeft()) / this->GetTrackWidth());
	return true;
}

void TimelineView::OnMouseMove(const MouseEventArgs& e)
{
	if (this->isPressed)
		this->SetPlayhead((e.location.x - this->GetTrackLeft()) / this->GetTrackWidth());
}




/* Builds the editor preview page: a mock of the QuickCut editor made only from LightWinUI3 controls. */
static void BuildEditorPreview(GalleryPage* page)
{
	/* In a narrow page the properties go below the media instead of beside the preview. */
	float width = std::max(640.0f, page->bounds.width - 48.0f);
	bool isNarrow = width < 900.0f;

	auto menu = std::make_unique<MenuBar>();
	MenuItem exitItem = MenuItem::Create(L"Exit", nullptr, L"Alt+F4");
	menu->AddMenu(L"File", { MenuItem::Create(L"New project", nullptr, L"Ctrl+N"), MenuItem::Create(L"Open project...", nullptr, L"Ctrl+O"), MenuItem::Create(L"Save", nullptr, L"Ctrl+S"), MenuItem::Separator(), exitItem });
	MenuItem wrapItem = MenuItem::Create(L"Word wrap");
	wrapItem.checkable = true;
	wrapItem.checked = true;
	wrapItem.isToggle = true;
	menu->AddMenu(L"Edit", { MenuItem::Create(L"Undo", nullptr, L"Ctrl+Z"), MenuItem::Create(L"Redo", nullptr, L"Ctrl+Y"), MenuItem::Separator(), MenuItem::Create(L"Cut", nullptr, L"Ctrl+X"), MenuItem::Create(L"Copy", nullptr, L"Ctrl+C"), MenuItem::Create(L"Paste", nullptr, L"Ctrl+V") });
	menu->AddMenu(L"View", { wrapItem, MenuItem::Create(L"Full screen", nullptr, L"F11") });
	menu->AddMenu(L"Help", { MenuItem::Create(L"About QuickCut") });
	page->AddDirect(std::move(menu), 0.0f, 0.0f, width, 32.0f);

	auto toolBar = std::make_unique<ToolBar>();
	toolBar->AddButton(L"New");
	toolBar->AddButton(L"Open");
	toolBar->AddButton(L"Save");
	toolBar->AddSeparator();
	toolBar->AddButton(L"Undo");
	toolBar->AddButton(L"Redo");
	toolBar->AddSeparator();
	toolBar->AddToggle(L"Snap", true);
	toolBar->AddToggle(L"Guides", false);
	page->AddDirect(std::move(toolBar), 0.0f, 36.0f, width, 36.0f);

	float top = 88.0f;
	float leftWidth = isNarrow ? 300.0f : 232.0f;
	float rightWidth = 300.0f;
	float centerX = leftWidth + 16.0f;
	float centerWidth = isNarrow ? width - centerX : std::max(360.0f, width - leftWidth - rightWidth - 32.0f);
	float rightX = isNarrow ? 0.0f : centerX + centerWidth + 16.0f;

	/* Media panel. */
	auto mediaCard = MakeCard(L"Media");
	auto* mediaList = mediaCard->Add(std::make_unique<ListBox>());
	mediaList->SetItems({ L"Intro.mp4", L"Scene 02.mp4", L"Music.mp3", L"Logo.png" });
	mediaList->SetSelectedIndex(0, false);
	mediaList->SetBounds(0.0f, 0.0f, leftWidth - 32.0f, 180.0f);
	auto* importButton = mediaCard->Add(std::make_unique<Button>(L"Import...", ButtonStyle::Accent));
	importButton->SetBounds(0.0f, 188.0f, 96.0f, 32.0f);
	auto* removeButton = mediaCard->Add(std::make_unique<Button>(L"Remove", ButtonStyle::Subtle));
	removeButton->SetBounds(104.0f, 188.0f, 96.0f, 32.0f);
	Card* placedMedia = page->PlaceCard(std::move(mediaCard), 0.0f, top, leftWidth, 220.0f);

	/* Preview panel. */
	auto previewCard = MakeCard(L"Preview");
	auto* picture = previewCard->Add(std::make_unique<PictureBox>());
	picture->LoadFromFile(GetSampleImagePath());
	picture->SetBounds(0.0f, 0.0f, centerWidth - 32.0f, 250.0f);
	auto* playButton = previewCard->Add(std::make_unique<Button>(L"Play", ButtonStyle::Accent));
	playButton->SetBounds(0.0f, 262.0f, 84.0f, 32.0f);
	auto* pauseButton = previewCard->Add(std::make_unique<Button>(L"Pause", ButtonStyle::Standard));
	pauseButton->SetBounds(92.0f, 262.0f, 76.0f, 32.0f);
	auto* stopButton = previewCard->Add(std::make_unique<Button>(L"Stop", ButtonStyle::Standard));
	stopButton->SetBounds(176.0f, 262.0f, 72.0f, 32.0f);
	auto* timeLabel = previewCard->Add(std::make_unique<Label>(L"00:12 / 00:34", TextStyle::Body, TextLevel::Secondary));
	timeLabel->horizontalAlignment = HorizontalAlignment::Right;
	timeLabel->SetBounds(centerWidth - 32.0f - (isNarrow ? 104.0f : 140.0f), 262.0f, isNarrow ? 104.0f : 140.0f, 32.0f);
	auto* progress = previewCard->Add(std::make_unique<ProgressBar>());
	progress->SetValue(35);
	progress->SetBounds(0.0f, 310.0f, centerWidth - 32.0f, 8.0f);
	auto* timelineCaption = previewCard->Add(std::make_unique<Label>(L"Drag the playhead in the timeline below", TextStyle::Caption, TextLevel::Secondary));
	timelineCaption->SetBounds(0.0f, 330.0f, centerWidth - 32.0f, 18.0f);
	Card* placedPreview = page->PlaceCard(std::move(previewCard), centerX, top, centerWidth, 356.0f);

	/* Properties panel. */
	auto properties = MakeCard(L"Properties");
	AddCaption(properties.get(), L"Position", 0.0f, 0.0f, 120.0f);
	auto* position = properties->Add(std::make_unique<VectorBox>(2));
	position->SetValues(1.25, -0.5, 0.0);
	position->SetBounds(0.0f, 18.0f, 268.0f, 32.0f);
	AddCaption(properties.get(), L"Scale", 0.0f, 62.0f, 120.0f);
	auto* scale = properties->Add(std::make_unique<Slider>());
	scale->SetValue(80.0);
	scale->SetBounds(0.0f, 80.0f, 268.0f, 32.0f);
	AddCaption(properties.get(), L"Volume", 0.0f, 120.0f, 120.0f);
	auto* volume = properties->Add(std::make_unique<Slider>());
	volume->SetValue(65.0);
	volume->SetBounds(0.0f, 138.0f, 268.0f, 32.0f);
	auto* mute = properties->Add(std::make_unique<ToggleSwitch>());
	mute->onContent = L"Muted";
	mute->offContent = L"Sound on";
	mute->SetBounds(0.0f, 178.0f, 268.0f, 32.0f);
	AddCaption(properties.get(), L"Clip color", 0.0f, 218.0f, 120.0f);
	auto* clipColor = properties->Add(std::make_unique<ColorPickerButton>());
	clipColor->showColorText = true;
	clipColor->SetColor(Color::FromArgb(255, 231, 72, 86), false);
	clipColor->SetBounds(0.0f, 236.0f, 150.0f, 32.0f);
	AddCaption(properties.get(), L"Fit", 0.0f, 276.0f, 120.0f);
	auto* fit = properties->Add(std::make_unique<ComboBox>());
	fit->SetItems({ L"Fit", L"Fill", L"Stretch" });
	fit->SetSelectedIndex(0, false);
	fit->SetBounds(0.0f, 294.0f, 180.0f, 32.0f);
	Card* placedProperties = page->PlaceCard(std::move(properties), rightX, isNarrow ? placedMedia->bounds.Bottom() - 24.0f + 16.0f : top, rightWidth, 334.0f);

	/* Timeline strip. */
	float timelineY = std::max(placedPreview->bounds.Bottom(), placedProperties->bounds.Bottom()) - 24.0f + 16.0f; // The bounds already have the margin of the page.
	auto timelineCard = MakeCard(L"Timeline");
	auto* timeline = timelineCard->Add(std::make_unique<TimelineView>());
	timeline->SetBounds(0.0f, 0.0f, width - 32.0f, 180.0f);
	page->PlaceCard(std::move(timelineCard), 0.0f, timelineY, width, 180.0f);
}

static void BuildButtons(GalleryPage* page)
{
	const wchar_t* names[4] = { L"Button", L"Accent button", L"Subtle button", L"Hyperlink button" };

	for (int row = 0; row < 4; row++)
	{
		auto card = MakeCard(names[row]);
		float y = 0.0f;
		if (row < 3)
		{
			ButtonStyle style = row == 0 ? ButtonStyle::Standard : row == 1 ? ButtonStyle::Accent : ButtonStyle::Subtle;
			y = AddStandardStateRow<Button>(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, [style](Button* button)
			{
				button->text = L"Button";
				button->style = style;
			}, 120.0f);
		}
		else
		{
			y = AddStandardStateRow<HyperlinkButton>(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, [](HyperlinkButton* button)
			{
				button->text = L"Hyperlink";
			}, 120.0f);
		}

		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* A button with custom colors, showing the per-state color overrides. */
	auto customCard = MakeCard(L"Custom colors");
	auto* purple = customCard->Add(std::make_unique<Button>(L"Purple", ButtonStyle::Accent));
	purple->fillColors.defaultColor = Color::FromArgb(0xFF7A3EDB);
	purple->fillColors.hoveredColor = Color::FromArgb(0xFF8E55E6);
	purple->fillColors.pressedColor = Color::FromArgb(0xFF652FC0);
	purple->fillColors.disabledColor = Color::FromArgb(0x407A3EDB);
	purple->textColors.defaultColor = Color::FromArgb(255, 255, 255, 255);
	purple->SetBounds(0.0f, 0.0f, 120.0f, 32.0f);
	auto* blue = customCard->Add(std::make_unique<Button>(L"Blue", ButtonStyle::Standard));
	blue->SetBounds(136.0f, 0.0f, 120.0f, 32.0f);
	blue->forcedState = VisualState::PointerOver;
	auto* defaultButton = customCard->Add(std::make_unique<Button>(L"Default", ButtonStyle::Standard));
	defaultButton->isDefault = true;
	defaultButton->SetBounds(272.0f, 0.0f, 120.0f, 32.0f);
	page->AddCard(std::move(customCard), 568.0f, 32.0f, false);
}

static void BuildToggles(GalleryPage* page)
{
	struct ToggleRow
	{
		const wchar_t* title;
		int kind; // 0 check box, 1 check box checked, 2 check box indeterminate, 3 radio, 4 radio selected, 5 switch, 6 switch on
	};

	const ToggleRow rows[] =
	{
		{ L"Check box", 0 },
		{ L"Check box, checked", 1 },
		{ L"Check box, indeterminate", 2 },
		{ L"Radio button", 3 },
		{ L"Radio button, selected", 4 },
		{ L"Toggle switch", 5 },
		{ L"Toggle switch, on", 6 },
	};

	for (const ToggleRow& row : rows)
	{
		auto card = MakeCard(row.title);
		std::vector<StateCell> cells;
		for (int state = 0; state < 5; state++)
		{
			std::unique_ptr<Control> control;
			if (row.kind <= 2)
			{
				auto checkBox = std::make_unique<CheckBox>(row.kind == 0 ? L"Unchecked" : row.kind == 1 ? L"Checked" : L"Partly");
				if (row.kind == 1)
					checkBox->SetChecked(true);
				if (row.kind == 2)
				{
					checkBox->threeState = true;
					checkBox->SetCheckState(CheckState::Indeterminate);
				}

				control = std::move(checkBox);
			}
			else if (row.kind <= 4)
			{
				auto radio = std::make_unique<RadioButton>(row.kind == 3 ? L"Option" : L"Selected");
				if (row.kind == 4)
					radio->SetChecked(true);
				control = std::move(radio);
			}
			else
			{
				auto toggle = std::make_unique<ToggleSwitch>();
				if (row.kind == 6)
					toggle->SetIsOn(true);
				control = std::move(toggle);
			}

			SetCellState(control.get(), state);
			cells.push_back({ stateNames[state], std::move(control) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, cells, 150.0f);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}
}

static void BuildTextInput(GalleryPage* page)
{
	/* Text box, full width with all five states in one row. */
	{
		auto card = MakeCard(L"Text box");
		std::vector<StateCell> cells;
		for (int i = 0; i < 5; i++)
		{
			auto box = std::make_unique<TextBox>();
			box->placeholder = L"Placeholder";
			int state = 0;
			if (i == 1) state = 1;
			if (i == 2) state = 3;
			if (i == 3) { box->SetText(L"Typed text"); state = 0; }
			if (i == 4) state = 4;
			SetCellState(box.get(), state);
			const wchar_t* label = i == 2 ? L"Focused" : i == 3 ? L"With text" : stateNames[state];
			cells.push_back({ label, std::move(box) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, cells);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Password box. */
	{
		auto card = MakeCard(L"Password box");
		std::vector<StateCell> cells;
		for (int i = 0; i < 3; i++)
		{
			auto box = std::make_unique<TextBox>();
			box->isPassword = true;
			box->SetText(L"password");
			int state = i == 0 ? 0 : i == 1 ? 3 : 4;
			SetCellState(box.get(), state);
			cells.push_back({ i == 1 ? L"Focused" : stateNames[state], std::move(box) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 184.0f, 32.0f, 8.0f, cells);
		page->AddCard(std::move(card), 568.0f, y, false);
	}

	/* Number box. */
	{
		auto card = MakeCard(L"Number box");
		std::vector<StateCell> cells;
		for (int i = 0; i < 4; i++)
		{
			auto box = std::make_unique<NumberBox>();
			box->SetValue(42.0);
			int state = i == 0 ? 0 : i == 1 ? 1 : i == 2 ? 3 : 4;
			SetCellState(box.get(), state);
			cells.push_back({ i == 2 ? L"Focused" : stateNames[state], std::move(box) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, cells);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Draggable number box without spin buttons. */
	{
		auto card = MakeCard(L"Number box, draggable, no spin buttons");
		std::vector<StateCell> cells;
		for (int i = 0; i < 4; i++)
		{
			auto box = std::make_unique<NumberBox>();
			box->SetValue(42.0);
			box->isDraggable = true;
			box->spinButtonPlacement = SpinButtonPlacement::Hidden;
			int state = i == 0 ? 0 : i == 1 ? 1 : i == 2 ? 3 : 4;
			SetCellState(box.get(), state);
			cells.push_back({ i == 2 ? L"Focused" : stateNames[state], std::move(box) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, cells);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Multi-line text box. */
	{
		auto card = MakeCard(L"Multiline text box");
		std::vector<StateCell> cells;
		for (int i = 0; i < 3; i++)
		{
			auto box = std::make_unique<TextBox>();
			box->multiline = true;
			box->SetText(L"First line\nSecond line");
			int state = i == 0 ? 0 : i == 1 ? 3 : 4;
			SetCellState(box.get(), state);
			cells.push_back({ i == 1 ? L"Focused" : stateNames[state], std::move(box) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 176.0f, 96.0f, 8.0f, cells);
		page->AddCard(std::move(card), 568.0f, y, false);
	}

	/* Vector box. */
	{
		auto card = MakeCard(L"Vector box");
		std::vector<StateCell> cells;
		for (int i = 0; i < 3; i++)
		{
			auto vector = std::make_unique<VectorBox>(3);
			vector->SetValues(1.25, -0.50, 3.00);
			int state = i == 0 ? 0 : i == 1 ? 0 : 4;
			if (i == 1)
				vector->GetComponent(1)->forceFocusVisual = true;
			SetCellState(vector.get(), state);
			cells.push_back({ i == 0 ? L"Rest" : i == 1 ? L"Second box focused" : L"Disabled", std::move(vector) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 380.0f, 32.0f, 8.0f, cells, 360.0f);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Vector box for colors: no axis colors. */
	{
		auto card = MakeCard(L"Vector box, color");
		std::vector<StateCell> cells;
		for (int i = 0; i < 3; i++)
		{
			auto vector = std::make_unique<VectorBox>(4);
			vector->SetLabels(L"RGBA");
			vector->SetRange(0.0, 255.0);
			vector->SetDecimalPlaces(0);
			vector->SetValues(255.0, 128.0, 64.0, 255.0);
			for (int c = 0; c < 4; c++)
				vector->GetComponent(c)->accentColor = Color::Empty();
			SetCellState(vector.get(), i == 2 ? 4 : 0);
			cells.push_back({ i == 0 ? L"Rest" : i == 1 ? L"No axis colors" : L"Disabled", std::move(vector) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 380.0f, 32.0f, 8.0f, cells, 360.0f);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}
}

static std::unique_ptr<ComboBox> MakeColorCombo()
{
	auto combo = std::make_unique<ComboBox>();
	combo->placeholder = L"Pick an option";
	combo->SetItems({ L"Red", L"Green", L"Blue", L"Yellow" });
	return combo;
}

static void BuildSelection(GalleryPage* page)
{
	/* Combo box states. */
	{
		auto card = MakeCard(L"Combo box");
		std::vector<StateCell> cells;
		for (int i = 0; i < 6; i++)
		{
			auto combo = MakeColorCombo();
			int state = 0;
			if (i == 1) combo->SetSelectedIndex(1, false);
			if (i == 2) { combo->SetSelectedIndex(1, false); state = 1; }
			if (i == 3) { combo->SetSelectedIndex(1, false); state = 2; }
			if (i == 4) { combo->SetSelectedIndex(1, false); state = 3; }
			if (i == 5) { combo->SetSelectedIndex(1, false); state = 4; }
			SetCellState(combo.get(), state);
			const wchar_t* label = i == 0 ? L"Placeholder" : i == 1 ? L"Selected" : i == 4 ? L"Keyboard focus" : stateNames[state];
			cells.push_back({ label, std::move(combo) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 190.0f, 32.0f, 8.0f, cells);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Combo box with its list open (the rounded list is embedded as a child so it renders in previews too). */
	{
		auto card = MakeCard(L"Combo box, open list");
		auto combo = MakeColorCombo();
		combo->SetSelectedIndex(1, false);
		ComboBox* comboPointer = card->Add(std::move(combo));
		comboPointer->SetBounds(0.0f, 0.0f, 220.0f, 32.0f);

		auto popup = std::make_unique<ListPopup>();
		popup->listWidth = 220.0f;
		popup->SetItems({ L"Red", L"Green", L"Blue", L"Yellow" }, 1);
		popup->SetHotIndex(2);
		popup->onItemChosen = [comboPointer](int index) { comboPointer->SetSelectedIndex(index, true); };
		float popupWidth = popup->bounds.width;
		float popupHeight = popup->bounds.height;
		popup->SetBounds(0.0f, 40.0f, popupWidth, popupHeight);
		card->Add(std::move(popup));

		page->AddCard(std::move(card), 568.0f, 40.0f + popupHeight, false);
	}

	/* Editable combo box. */
	{
		auto card = MakeCard(L"Editable combo box");
		std::vector<StateCell> cells;
		for (int i = 0; i < 5; i++)
		{
			auto combo = std::make_unique<ComboBox>();
			combo->editable = true;
			combo->placeholder = L"Type or pick a color";
			combo->SetItems({ L"Turquoise", L"Green", L"Blue" });
			int state = 0;
			if (i == 1) state = 1;
			if (i == 2) state = 3;
			if (i == 3) combo->SetSelectedIndex(0, false);
			if (i == 4) state = 4;
			SetCellState(combo.get(), state);
			const wchar_t* label = i == 0 ? L"Placeholder" : i == 1 ? L"Pointer over" : i == 2 ? L"Focused" : i == 3 ? L"With text" : L"Disabled";
			cells.push_back({ label, std::move(combo) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, cells);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* List boxes. */
	{
		auto card = MakeCard(L"List box");
		const std::vector<std::wstring> items = { L"Home", L"Documents", L"Pictures", L"Music", L"Videos" };
		const wchar_t* labels[3] = { L"Rest", L"Check boxes", L"Disabled" };

		for (int i = 0; i < 3; i++)
		{
			float x = i * 256.0f;
			AddCaption(card.get(), labels[i], x, 0.0f, 240.0f);
			auto list = std::make_unique<ListBox>();
			list->SetItems(items);
			if (i == 0)
				list->SetSelectedIndex(1, false);
			if (i == 1)
			{
				list->checkBoxes = true;
				list->SetItemChecked(0, true);
				list->SetItemChecked(2, true);
				list->SetSelectedIndex(2, false);
			}
			if (i == 2)
			{
				list->SetSelectedIndex(1, false);
				list->enabled = false;
			}

			list->SetBounds(x, 20.0f, 240.0f, 180.0f);
			card->Add(std::move(list));
		}

		page->AddCard(std::move(card), 1200.0f, 200.0f, true);
	}
}

static void BuildRanges(GalleryPage* page)
{
	/* Slider states. */
	{
		auto card = MakeCard(L"Slider");
		float y = AddStandardStateRow<Slider>(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, [](Slider* slider) { slider->SetValue(40.0); }, 200.0f);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Slider with ticks. */
	{
		auto card = MakeCard(L"Slider with ticks");
		std::vector<StateCell> cells;
		for (int i = 0; i < 2; i++)
		{
			auto slider = std::make_unique<Slider>();
			slider->SetValue(70.0);
			slider->tickFrequency = 10.0;
			SetCellState(slider.get(), i == 0 ? 0 : 4);
			cells.push_back({ stateNames[i == 0 ? 0 : 4], std::move(slider) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 280.0f, 32.0f, 8.0f, cells, 200.0f);
		page->AddCard(std::move(card), 568.0f, y, false);
	}

	/* Slider with header and labels. */
	{
		auto card = MakeCard(L"Slider with header and labels");
		std::vector<StateCell> cells;
		for (int i = 0; i < 2; i++)
		{
			auto slider = std::make_unique<Slider>();
			slider->header = L"Volume";
			slider->SetValue(50.0);
			slider->tickFrequency = 10.0;
			slider->minorTickFrequency = 2.0;
			slider->tickPlacement = TickPlacement::Inline;
			slider->showTickLabels = true;
			SetCellState(slider.get(), i == 0 ? 0 : 4);
			cells.push_back({ stateNames[i == 0 ? 0 : 4], std::move(slider) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 280.0f, 72.0f, 8.0f, cells, 200.0f);
		page->AddCard(std::move(card), 568.0f, y, false);
	}

	/* Slider with passed ticks highlighted. */
	{
		auto card = MakeCard(L"Slider with passed ticks highlighted");
		std::vector<StateCell> cells;
		for (int i = 0; i < 2; i++)
		{
			auto slider = std::make_unique<Slider>();
			slider->SetValue(50.0);
			slider->tickFrequency = 10.0;
			slider->minorTickFrequency = 2.0;
			slider->showTickLabels = true;
			slider->highlightPassedTicks = true;
			SetCellState(slider.get(), i == 0 ? 0 : 4);
			cells.push_back({ stateNames[i == 0 ? 0 : 4], std::move(slider) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 280.0f, 52.0f, 8.0f, cells, 200.0f);
		page->AddCard(std::move(card), 568.0f, y, false);
	}

	/* Track bar states. */
	{
		auto card = MakeCard(L"Track bar");
		float y = AddStandardStateRow<TrackBar>(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, [](TrackBar* trackBar) { trackBar->SetValue(6); }, 200.0f);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Track bar with ticks on both sides. */
	{
		auto card = MakeCard(L"Track bar, ticks on both sides");
		std::vector<StateCell> cells;
		for (int i = 0; i < 2; i++)
		{
			auto trackBar = std::make_unique<TrackBar>();
			trackBar->SetValue(3);
			trackBar->tickStyle = TrackBarTickStyle::Both;
			SetCellState(trackBar.get(), i == 0 ? 0 : 4);
			cells.push_back({ stateNames[i == 0 ? 0 : 4], std::move(trackBar) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 280.0f, 32.0f, 8.0f, cells, 200.0f);
		page->AddCard(std::move(card), 568.0f, y, false);
	}

	/* Progress bar states. */
	{
		auto card = MakeCard(L"Progress bar");
		std::vector<StateCell> cells;
		const wchar_t* labels[6] = { L"Empty", L"40%", L"Paused", L"Error", L"Indeterminate", L"Disabled" };
		for (int i = 0; i < 6; i++)
		{
			auto bar = std::make_unique<ProgressBar>();
			if (i == 1) bar->SetValue(40);
			if (i == 2) { bar->SetValue(60); bar->state = ProgressState::Paused; }
			if (i == 3) { bar->SetValue(80); bar->state = ProgressState::Error; }
			if (i == 4) { bar->isIndeterminate = true; bar->forcedPhase = 0.35f; }
			if (i == 5) { bar->SetValue(40); bar->enabled = false; }
			cells.push_back({ labels[i], std::move(bar) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 192.0f, 4.0f, 8.0f, cells, 192.0f);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Progress ring states. */
	{
		auto card = MakeCard(L"Progress ring");
		std::vector<StateCell> cells;
		const wchar_t* labels[3] = { L"Indeterminate", L"65%", L"Disabled" };
		for (int i = 0; i < 3; i++)
		{
			auto ring = std::make_unique<ProgressRing>();
			if (i == 0) ring->forcedPhase = 0.3f;
			if (i == 1) { ring->SetIsIndeterminate(false); ring->SetValue(65); }
			if (i == 2) { ring->forcedPhase = 0.3f; ring->enabled = false; }
			cells.push_back({ labels[i], std::move(ring) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 100.0f, 32.0f, 8.0f, cells, 32.0f);
		page->AddCard(std::move(card), 568.0f, y, false);
	}

	/* Scroll bars. */
	{
		auto card = MakeCard(L"Scroll bar");
		for (int i = 0; i < 2; i++)
		{
			float x = i * 36.0f;
			AddCaption(card.get(), i == 0 ? L"Rest" : L"Pointer over", x, 0.0f, 100.0f);
			auto bar = std::make_unique<ScrollBar>();
			bar->SetOrientation(Orientation::Vertical);
			bar->SetRange(0, 100);
			bar->SetLargeChange(20);
			bar->SetValue(30);
			bar->forcedState = i == 0 ? VisualState::Rest : VisualState::PointerOver;
			bar->SetBounds(x, 20.0f, 16.0f, 120.0f);
			card->Add(std::move(bar));
		}

		for (int i = 0; i < 2; i++)
		{
			float x = 120.0f;
			float y = 20.0f + i * 48.0f;
			AddCaption(card.get(), i == 0 ? L"Horizontal" : L"Horizontal, pointer over", x, y, 200.0f);
			auto bar = std::make_unique<ScrollBar>();
			bar->SetOrientation(Orientation::Horizontal);
			bar->SetRange(0, 100);
			bar->SetLargeChange(20);
			bar->SetValue(30);
			bar->forcedState = i == 0 ? VisualState::Rest : VisualState::PointerOver;
			bar->SetBounds(x, y + 20.0f, 200.0f, 16.0f);
			card->Add(std::move(bar));
		}

		page->AddCard(std::move(card), 568.0f, 160.0f, false);
	}

	/* Range slider states. */
	{
		auto card = MakeCard(L"Range slider");
		float y = AddStandardStateRow<RangeSlider>(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, [](RangeSlider* slider) { slider->SetValues(25.0, 70.0); }, 200.0f);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Range slider with header. */
	{
		auto card = MakeCard(L"Range slider with header");
		std::vector<StateCell> cells;
		for (int i = 0; i < 2; i++)
		{
			auto slider = std::make_unique<RangeSlider>();
			slider->header = L"Price";
			slider->SetRange(0.0, 500.0);
			slider->stepFrequency = 10.0;
			slider->SetValues(120.0, 380.0);
			SetCellState(slider.get(), i == 0 ? 0 : 4);
			cells.push_back({ stateNames[i == 0 ? 0 : 4], std::move(slider) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 280.0f, 56.0f, 8.0f, cells, 200.0f);
		page->AddCard(std::move(card), 568.0f, y, false);
	}
}

static void BuildColorPicker(GalleryPage* page)
{
	/* Color picker buttons. */
	{
		auto card = MakeCard(L"Color picker button");
		float y = AddStandardStateRow<ColorPickerButton>(card.get(), 0.0f, 0.0f, 224.0f, 32.0f, 8.0f, [](ColorPickerButton* button)
		{
			button->SetColor(Color::FromArgb(255, 0, 120, 212), false);
		}, 72.0f);
		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Color picker buttons with hex code. */
	{
		auto card = MakeCard(L"Color picker button with hex code");
		std::vector<StateCell> cells;
		for (int i = 0; i < 3; i++)
		{
			auto button = std::make_unique<ColorPickerButton>();
			button->showColorText = true;
			button->SetColor(Color::FromArgb(255, 231, 72, 86), false);
			SetCellState(button.get(), i == 0 ? 0 : i == 1 ? 1 : 4);
			cells.push_back({ stateNames[i == 0 ? 0 : i == 1 ? 1 : 4], std::move(button) });
		}

		float y = AddStateCells(card.get(), 0.0f, 0.0f, 180.0f, 32.0f, 8.0f, cells, 150.0f);
		page->AddCard(std::move(card), 568.0f, y, false);
	}

	/* Three pickers: default, opacity and previous color, HSV channels. */
	{
		auto card = MakeCard(L"Color picker");
		const wchar_t* labels[3] = { L"Default", L"Opacity and previous color", L"HSV channels" };
		float maxHeight = 0.0f;
		for (int i = 0; i < 3; i++)
		{
			float x = i * 336.0f;
			AddCaption(card.get(), labels[i], x, 0.0f, 312.0f);
			auto picker = std::make_unique<ColorPicker>();
			picker->SetWidth(312.0f);
			if (i == 0)
				picker->SetColor(Color::FromArgb(255, 231, 72, 86), false);
			if (i == 1)
			{
				picker->SetAlphaEnabled(true);
				picker->SetAlphaSliderVisible(true);
				picker->SetColor(Color::FromArgb(0xB0, 0x2D, 0x9C, 0xDB), false);
				picker->SetPreviousColor(Color::FromArgb(255, 0x60, 0xCD, 0xFF));
			}
			if (i == 2)
			{
				picker->SetChannelMode(ColorChannelMode::Hsv);
				picker->SetColor(Color::FromArgb(255, 231, 72, 86), false);
			}

			float height = picker->GetPreferredHeight();
			picker->SetBounds(x, 20.0f, 312.0f, height);
			maxHeight = std::max(maxHeight, height);
			card->Add(std::move(picker));
		}

		page->AddCard(std::move(card), 1200.0f, 20.0f + maxHeight, true);
	}

	/* Disabled picker. */
	{
		auto card = MakeCard(L"Color picker, disabled");
		auto picker = std::make_unique<ColorPicker>();
		picker->SetWidth(312.0f);
		picker->SetColor(Color::FromArgb(255, 231, 72, 86), false);
		picker->enabled = false;
		float height = picker->GetPreferredHeight();
		picker->SetBounds(0.0f, 20.0f, 312.0f, height);
		card->Add(std::move(picker));
		page->AddCard(std::move(card), 568.0f, 20.0f + height, false);
	}

	/* An opened color picker button: the flyout and its picker rendered in place. */
	{
		auto card = MakeCard(L"Color picker button, open");
		auto flyout = std::make_unique<Flyout>();
		auto picker = flyout->Add(std::make_unique<ColorPicker>());
		picker->SetWidth(280.0f);
		picker->SetColor(Color::FromArgb(255, 0x6C, 0xCB, 0x5F), false);
		picker->SetChannelTextInputVisible(false);
		float pickerHeight = picker->GetPreferredHeight();
		picker->SetBounds(flyout->ContentLeft(), flyout->ContentTop(), 280.0f, pickerHeight);
		float flyoutWidth = flyout->ContentLeft() + 280.0f + flyout->padding + flyout->shadowMargin;
		float flyoutHeight = flyout->ContentTop() + pickerHeight + flyout->padding + flyout->shadowMargin;
		flyout->SetBounds(0.0f, 0.0f, flyoutWidth, flyoutHeight);
		card->Add(std::move(flyout));
		page->AddCard(std::move(card), 568.0f, flyoutHeight, false);
	}
}

static void BuildPictures(GalleryPage* page)
{
	{
		auto card = MakeCard(L"Picture box");
		AddCaption(card.get(), L"Zoom", 0.0f, 0.0f, 200.0f);
		auto picture = std::make_unique<PictureBox>();
		picture->LoadFromFile(GetSampleImagePath());
		picture->scaling = ImageScaling::Zoom;
		picture->SetBounds(0.0f, 20.0f, 568.0f, 240.0f);
		card->Add(std::move(picture));
		page->AddCard(std::move(card), 568.0f, 260.0f, false);
	}

	{
		auto card = MakeCard(L"Picture box, stretch and center");
		AddCaption(card.get(), L"Stretch", 0.0f, 0.0f, 270.0f);
		auto stretch = std::make_unique<PictureBox>();
		stretch->LoadFromFile(GetSampleImagePath());
		stretch->scaling = ImageScaling::Stretch;
		stretch->SetBounds(0.0f, 20.0f, 276.0f, 140.0f);
		card->Add(std::move(stretch));

		AddCaption(card.get(), L"Center", 292.0f, 0.0f, 270.0f);
		auto center = std::make_unique<PictureBox>();
		center->LoadFromFile(GetSampleImagePath());
		center->scaling = ImageScaling::Center;
		center->SetBounds(292.0f, 20.0f, 276.0f, 140.0f);
		card->Add(std::move(center));
		page->AddCard(std::move(card), 568.0f, 160.0f, false);
	}
}

static void BuildContainers(GalleryPage* page)
{
	/* Card. */
	{
		auto outer = MakeCard(L"Card");
		auto inner = std::make_unique<Card>();
		inner->header = L"General";
		inner->headerStyle = TextStyle::BodyStrong;
		AddBody(inner.get(), L"Cards group related settings.", 16.0f, 48.0f, 260.0f, 20.0f);
		auto toggle = std::make_unique<ToggleSwitch>();
		toggle->SetIsOn(true);
		toggle->SetBounds(16.0f, 76.0f, 150.0f, 32.0f);
		inner->Add(std::move(toggle));
		inner->SetBounds(0.0f, 0.0f, 300.0f, 124.0f);
		outer->Add(std::move(inner));
		page->AddCard(std::move(outer), 568.0f, 124.0f, false);
	}

	/* Expanders. */
	{
		auto card = MakeCard(L"Expander");
		AddCaption(card.get(), L"Expanded", 0.0f, 0.0f, 280.0f);
		auto expanded = std::make_unique<Expander>();
		expanded->header = L"Advanced options";
		auto check = std::make_unique<CheckBox>(L"Show hidden files");
		check->SetBounds(16.0f, 60.0f, 220.0f, 32.0f);
		expanded->Add(std::move(check));
		expanded->SetBounds(0.0f, 20.0f, 280.0f, 120.0f);
		card->Add(std::move(expanded));

		AddCaption(card.get(), L"Collapsed", 288.0f, 0.0f, 280.0f);
		auto collapsed = std::make_unique<Expander>();
		collapsed->header = L"Advanced options";
		collapsed->SetBounds(288.0f, 20.0f, 280.0f, 120.0f);
		collapsed->SetIsExpanded(false);
		card->Add(std::move(collapsed));
		page->AddCard(std::move(card), 568.0f, 140.0f, false);
	}

	/* Info bars in a 2x2 grid. */
	{
		auto card = MakeCard(L"Info bar");
		const wchar_t* labels[4] = { L"Informational", L"Success", L"Warning", L"Error" };
		const InfoBarSeverity severities[4] = { InfoBarSeverity::Informational, InfoBarSeverity::Success, InfoBarSeverity::Warning, InfoBarSeverity::Error };
		for (int i = 0; i < 4; i++)
		{
			float x = (i % 2) * 486.0f;
			float y = (i / 2) * 76.0f;
			AddCaption(card.get(), labels[i], x, y, 470.0f);
			auto bar = std::make_unique<InfoBar>();
			bar->severity = severities[i];
			bar->title = L"Title";
			bar->message = L"A short message about something.";
			bar->SetBounds(x, y + 20.0f, 470.0f, 48.0f);
			card->Add(std::move(bar));
		}

		page->AddCard(std::move(card), 1200.0f, 144.0f, true);
	}

	/* Tab control. */
	{
		auto card = MakeCard(L"Tab control");
		auto tabs = std::make_unique<TabControl>();
		tabs->SetTabs({ L"General", L"Display", L"About" });
		auto content = std::make_unique<Label>(L"General page content", TextStyle::Body, TextLevel::Primary);
		content->SetBounds(12.0f, 48.0f, 300.0f, 24.0f);
		Label* contentPointer = content.get();
		tabs->Add(std::move(content));
		tabs->onSelectedIndexChanged = [tabsPointer = tabs.get(), contentPointer]()
		{
			static const wchar_t* pageNames[3] = { L"General page content", L"Display page content", L"About page content" };
			contentPointer->text = pageNames[std::max(0, std::min(2, tabsPointer->GetSelectedIndex()))];
			contentPointer->Invalidate();
		};
		tabs->SetBounds(0.0f, 0.0f, 568.0f, 110.0f);
		card->Add(std::move(tabs));
		page->AddCard(std::move(card), 568.0f, 110.0f, false);
	}

	/* Tab view with three tabs. */
	{
		auto card = MakeCard(L"Tab view");
		auto tabView = std::make_unique<TabView>();
		tabView->AddTab(L"Home", false, L"Home page content");
		tabView->AddTab(L"Documents", true, L"Documents page content");
		tabView->AddTab(L"Settings", true, L"Settings page content");
		tabView->SetBounds(0.0f, 0.0f, 420.0f, 170.0f);
		card->Add(std::move(tabView));
		page->AddCard(std::move(card), 568.0f, 170.0f, false);
	}

	/* Tab view with more tabs than room. */
	{
		auto card = MakeCard(L"Tab view, more tabs than room");
		auto tabView = std::make_unique<TabView>();
		const wchar_t* names[] = { L"Home", L"Documents", L"Settings", L"Downloads", L"Pictures", L"Music", L"Videos", L"Projects", L"Archive" };
		for (int i = 0; i < 9; i++)
			tabView->AddTab(names[i], i != 0, std::wstring(names[i]) + L" page content");

		tabView->SetBounds(0.0f, 0.0f, 560.0f, 170.0f);
		card->Add(std::move(tabView));
		page->AddCard(std::move(card), 568.0f, 170.0f, false);
	}

	/* Flyout presenter. */
	{
		auto card = MakeCard(L"Flyout");
		auto flyout = std::make_unique<Flyout>();
		auto message = std::make_unique<Label>(L"All items will be removed. Do you want to continue?", TextStyle::Body, TextLevel::Primary);
		message->wrap = true;
		message->verticalAlignment = VerticalAlignment::Top;
		message->SetBounds(flyout->ContentLeft(), flyout->ContentTop(), 240.0f, 44.0f);
		flyout->Add(std::move(message));
		auto button = std::make_unique<Button>(L"Yes, empty my cart", ButtonStyle::Accent);
		button->SetBounds(flyout->ContentLeft(), flyout->ContentTop() + 52.0f, 160.0f, 32.0f);
		flyout->Add(std::move(button));
		float flyoutWidth = flyout->ContentLeft() + 240.0f + flyout->padding + flyout->shadowMargin;
		float flyoutHeight = flyout->ContentTop() + 52.0f + 32.0f + flyout->padding + flyout->shadowMargin;
		flyout->SetBounds(0.0f, 0.0f, flyoutWidth, flyoutHeight);
		card->Add(std::move(flyout));
		page->AddCard(std::move(card), 568.0f, flyoutHeight, false);
	}

	/* Separators. */
	{
		auto card = MakeCard(L"Separator");
		auto plain = std::make_unique<Separator>();
		plain->SetBounds(0.0f, 0.0f, 568.0f, 16.0f);
		card->Add(std::move(plain));

		const wchar_t* labels[3] = { L"Left", L"Center", L"Right" };
		const HorizontalAlignment alignments[3] = { HorizontalAlignment::Left, HorizontalAlignment::Center, HorizontalAlignment::Right };
		for (int i = 0; i < 3; i++)
		{
			AddCaption(card.get(), labels[i], 0.0f, 22.0f + i * 44.0f, 568.0f);
			auto separator = std::make_unique<Separator>();
			separator->SetHeader(L"Advanced");
			separator->SetHeaderAlignment(alignments[i]);
			separator->SetBounds(0.0f, 40.0f + i * 44.0f, 568.0f, 20.0f);
			card->Add(std::move(separator));
		}

		AddCaption(card.get(), L"Disabled", 0.0f, 154.0f, 568.0f);
		auto disabled = std::make_unique<Separator>();
		disabled->SetHeader(L"Advanced");
		disabled->enabled = false;
		disabled->SetBounds(0.0f, 172.0f, 568.0f, 20.0f);
		card->Add(std::move(disabled));
		page->AddCard(std::move(card), 568.0f, 200.0f, false);
	}
}

static void BuildText(GalleryPage* page)
{
	/* Text styles. */
	{
		auto card = MakeCard(L"Text styles");
		const TextStyle styles[] = { TextStyle::Caption, TextStyle::Body, TextStyle::BodyStrong, TextStyle::BodyLarge, TextStyle::Subtitle, TextStyle::Title, TextStyle::TitleLarge, TextStyle::Display };
		const wchar_t* names[] = { L"Caption", L"Body", L"Body strong", L"Body large", L"Subtitle", L"Title", L"Title large", L"Display" };
		const wchar_t* samples[] = { L"Caption text", L"Body text", L"Body strong text", L"Body large text", L"Subtitle text", L"Title text", L"Title large text", L"Display text" };

		float y = 0.0f;
		for (int i = 0; i < 8; i++)
		{
			Font font = Typography::GetFont(styles[i]);
			float rowHeight = std::max(24.0f, Graphics::GetFontHeight(font) + 12.0f);
			AddCaption(card.get(), names[i], 0.0f, y, 160.0f, rowHeight);
			auto sample = std::make_unique<Label>(samples[i], styles[i], TextLevel::Primary);
			sample->SetBounds(170.0f, y, 900.0f, rowHeight);
			card->Add(std::move(sample));
			y += rowHeight;
		}

		page->AddCard(std::move(card), 1200.0f, y, true);
	}

	/* Text levels. */
	{
		auto card = MakeCard(L"Text levels");
		const TextLevel levels[] = { TextLevel::Primary, TextLevel::Secondary, TextLevel::Tertiary, TextLevel::Disabled, TextLevel::Accent };
		const wchar_t* names[] = { L"Primary", L"Secondary", L"Tertiary", L"Disabled", L"Accent" };
		for (int i = 0; i < 5; i++)
		{
			AddCaption(card.get(), names[i], 0.0f, i * 28.0f, 120.0f, 24.0f);
			auto sample = std::make_unique<Label>(names[i], TextStyle::Body, levels[i]);
			sample->SetBounds(140.0f, i * 28.0f, 300.0f, 24.0f);
			card->Add(std::move(sample));
		}

		page->AddCard(std::move(card), 568.0f, 140.0f, false);
	}
}

static void BuildData(GalleryPage* page)
{
	/* List views. */
	{
		auto card = MakeCard(L"List view");
		for (int i = 0; i < 2; i++)
		{
			float x = i * 288.0f;
			AddCaption(card.get(), i == 0 ? L"Rest" : L"Disabled", x, 0.0f, 280.0f);
			auto list = std::make_unique<ListView>();
			list->AddColumn(L"Name", 120.0f);
			list->AddColumn(L"Type", 100.0f);
			list->AddColumn(L"Size", 60.0f);
			list->AddRow({ L"Report.docx", L"Document", L"24 KB" });
			list->AddRow({ L"Photo.png", L"Image", L"2.1 MB" });
			list->AddRow({ L"Notes.txt", L"Text", L"3 KB" });
			list->SetSelectedIndex(1, false);
			if (i == 1)
				list->enabled = false;
			list->SetBounds(x, 20.0f, 280.0f, 128.0f);
			card->Add(std::move(list));
		}

		page->AddCard(std::move(card), 568.0f, 148.0f, false);
	}

	/* Tree views. */
	{
		auto card = MakeCard(L"Tree view");
		for (int i = 0; i < 2; i++)
		{
			float x = i * 288.0f;
			AddCaption(card.get(), i == 0 ? L"Rest" : L"Disabled", x, 0.0f, 280.0f);
			auto tree = std::make_unique<TreeView>();
			TreeNode* project = tree->AddRoot(L"Project");
			tree->AddChild(project, L"Source");
			TreeNode* assets = tree->AddChild(project, L"Assets");
			tree->AddChild(assets, L"Logo.png");
			tree->AddChild(assets, L"Music.mp3");
			assets->expanded = false;
			tree->AddChild(project, L"Settings");
			tree->SetSelectedIndex(2, false);
			if (i == 1)
				tree->enabled = false;
			tree->SetBounds(x, 20.0f, 280.0f, 192.0f);
			card->Add(std::move(tree));
		}

		page->AddCard(std::move(card), 568.0f, 212.0f, false);
	}

	/* Data grid. */
	{
		auto card = MakeCard(L"Data grid view");
		auto grid = std::make_unique<DataGrid>();
		grid->AddColumn(L"Name", 160.0f);
		grid->AddColumn(L"Type", 130.0f);
		grid->AddColumn(L"Size", 110.0f);
		grid->AddRow({ L"Budget.xlsx", L"Spreadsheet", L"48 KB" });
		grid->AddRow({ L"Holiday.jpg", L"Image", L"3.4 MB" });
		grid->AddRow({ L"Notes.txt", L"Text", L"2 KB" });
		grid->SetSelectedIndex(0, false);
		grid->SetBounds(0.0f, 0.0f, 400.0f, 144.0f);
		card->Add(std::move(grid));
		page->AddCard(std::move(card), 568.0f, 144.0f, false);
	}

	/* Sparklines. */
	{
		auto card = MakeCard(L"Sparkline");
		const std::vector<double> values = { 12, 14, 13, 17, 21, 19, 24, 28, 26, 22, 25, 31, 35, 33, 29, 34, 38, 41, 37, 40, 44, 42, 47, 45 };
		const wchar_t* labels[5] = { L"Line", L"Area", L"Bars", L"Overlay text", L"Disabled" };
		for (int i = 0; i < 5; i++)
		{
			float x = i * 216.0f;
			AddCaption(card.get(), labels[i], x, 0.0f, 200.0f);
			auto chart = std::make_unique<Sparkline>();
			chart->SetValues(values);
			chart->SetBounds(x, 20.0f, 200.0f, 64.0f);
			if (i == 1)
				chart->chartStyle = SparklineStyle::Area;
			if (i == 2)
				chart->chartStyle = SparklineStyle::Bars;
			if (i == 3)
				chart->overlayText = L"Frame time 16.4 ms";
			if (i == 4)
				chart->enabled = false;
			card->Add(std::move(chart));
		}

		page->AddCard(std::move(card), 1200.0f, 84.0f, true);
	}
}

static void BuildMenus(GalleryPage* page)
{
	/* Menu bar. */
	{
		auto card = MakeCard(L"Menu strip");
		auto menu = std::make_unique<MenuBar>();
		MenuItem wrapItem = MenuItem::Create(L"Word wrap");
		wrapItem.checkable = true;
		wrapItem.checked = true;
		wrapItem.isToggle = true;
		menu->AddMenu(L"File", { MenuItem::Create(L"New", nullptr, L"Ctrl+N"), MenuItem::Create(L"Open...", nullptr, L"Ctrl+O"), MenuItem::Create(L"Save", nullptr, L"Ctrl+S"), MenuItem::Separator(), MenuItem::Create(L"Exit") });
		menu->AddMenu(L"Edit", { MenuItem::Create(L"Undo", nullptr, L"Ctrl+Z"), MenuItem::Create(L"Redo", nullptr, L"Ctrl+Y"), MenuItem::Separator(), MenuItem::Create(L"Cut", nullptr, L"Ctrl+X"), MenuItem::Create(L"Copy", nullptr, L"Ctrl+C"), MenuItem::Create(L"Paste", nullptr, L"Ctrl+V") });
		menu->AddMenu(L"View", { wrapItem, MenuItem::Create(L"Full screen", nullptr, L"F11") });
		menu->SetBounds(0.0f, 0.0f, 568.0f, 36.0f);
		card->Add(std::move(menu));
		page->AddCard(std::move(card), 568.0f, 36.0f, false);
	}

	/* Tool bar. */
	{
		auto card = MakeCard(L"Tool strip");
		auto toolBar = std::make_unique<ToolBar>();
		toolBar->AddButton(L"Open");
		toolBar->AddToggle(L"Save", true);
		toolBar->AddSeparator();
		toolBar->AddDropDownButton(L"More");
		toolBar->SetBounds(0.0f, 0.0f, 568.0f, 36.0f);
		card->Add(std::move(toolBar));
		page->AddCard(std::move(card), 568.0f, 36.0f, false);
	}

	/* Context menu rendered in place. */
	{
		auto card = MakeCard(L"Context menu");
		auto menu = std::make_unique<MenuPopup>();
		MenuItem wrapItem = MenuItem::Create(L"Word wrap");
		wrapItem.checkable = true;
		wrapItem.checked = true;
		wrapItem.isToggle = true;
		MenuItem disabledItem = MenuItem::Create(L"Properties");
		disabledItem.enabled = false;
		MenuItem sortItem = MenuItem::Create(L"Sort by");
		sortItem.children = { MenuItem::Create(L"Name"), MenuItem::Create(L"Date"), MenuItem::Create(L"Size") };
		menu->SetItems({ MenuItem::Create(L"Cut", nullptr, L"Ctrl+X"), MenuItem::Create(L"Copy", nullptr, L"Ctrl+C"), MenuItem::Create(L"Paste", nullptr, L"Ctrl+V"), MenuItem::Separator(), wrapItem, sortItem, disabledItem });
		float menuWidth = menu->bounds.width;
		float menuHeight = menu->bounds.height;
		menu->SetBounds(0.0f, 0.0f, menuWidth, menuHeight);
		card->Add(std::move(menu));
		page->AddCard(std::move(card), 568.0f, menuHeight, false);
	}

	/* Tooltip bubble and a live tooltip button. */
	{
		auto card = MakeCard(L"Tool tip");
		AddCaption(card.get(), L"Hover the button for a live tooltip", 0.0f, 0.0f, 400.0f);
		auto button = std::make_unique<Button>(L"Hover me", ButtonStyle::Standard);
		button->toolTipText = L"Renders every control in every state.";
		button->SetBounds(0.0f, 20.0f, 140.0f, 32.0f);
		card->Add(std::move(button));

		auto bubble = std::make_unique<ToolTipBubble>(L"Renders every control in every state.");
		float bubbleWidth = bubble->bounds.width;
		float bubbleHeight = bubble->bounds.height;
		bubble->SetBounds(0.0f, 68.0f, bubbleWidth, bubbleHeight);
		card->Add(std::move(bubble));
		page->AddCard(std::move(card), 568.0f, 68.0f + bubbleHeight, false);
	}
}

static void BuildGroup(GalleryPage* page, int groupIndex)
{
	switch (groupIndex)
	{
		case 0: BuildEditorPreview(page); break;
		case 1: BuildButtons(page); break;
		case 2: BuildToggles(page); break;
		case 3: BuildTextInput(page); break;
		case 4: BuildSelection(page); break;
		case 5: BuildRanges(page); break;
		case 6: BuildColorPicker(page); break;
		case 7: BuildPictures(page); break;
		case 8: BuildContainers(page); break;
		case 9: BuildText(page); break;
		case 10: BuildData(page); break;
		case 11: BuildMenus(page); break;
		default: break;
	}
}




Gallery::Gallery(Window* window) : window(window)
{
	showsHover = false;
}

std::vector<std::wstring> Gallery::GetGroupNames()
{
	return { L"Editor preview", L"Buttons", L"Toggles", L"Text input", L"Selection", L"Ranges", L"Color picker", L"Pictures", L"Containers", L"Text", L"Data", L"Menus" };
}

void Gallery::Build()
{
	this->isBuilt = false;
	this->surfaceColor = Theme::GetPalette().solidBackgroundBase;

	auto header = this->Add(std::make_unique<Panel>());
	header->SetBounds(0.0f, 0.0f, 1280.0f, 56.0f);

	this->homeButton = header->Add(std::make_unique<Button>(L"Projects", ButtonStyle::Subtle));
	this->homeButton->SetBounds(8.0f, 12.0f, 96.0f, 32.0f);
	this->homeButton->onClick = [this]()
	{
		if (this->onBackToHome)
			this->onBackToHome();
	};

	this->titleLabel = header->Add(std::make_unique<Label>(L"QuickCut", TextStyle::Subtitle, TextLevel::Primary));
	this->titleLabel->SetBounds(116.0f, 10.0f, 120.0f, 36.0f);
	auto subtitle = header->Add(std::make_unique<Label>(L"Controls preview - LightWinUI3CPP", TextStyle::Body, TextLevel::Secondary));
	subtitle->SetBounds(240.0f, 16.0f, 500.0f, 24.0f);

	const wchar_t* themeNames[3] = { L"Light", L"Dark", L"Black" };
	const ThemeMode themeModes[3] = { ThemeMode::Light, ThemeMode::Dark, ThemeMode::Black };
	for (int i = 0; i < 3; i++)
	{
		auto button = header->Add(std::make_unique<Button>(themeNames[i], ButtonStyle::Standard));
		button->SetBounds(0.0f, 12.0f, 76.0f, 32.0f);
		ThemeMode mode = themeModes[i];
		Window* targetWindow = this->window;
		button->onClick = [mode, targetWindow]()
		{
			Theme::SetMode(mode);
			if (targetWindow != nullptr)
				targetWindow->Invalidate();
		};
		this->themeButtons.push_back(button);
	}

	this->navigation = this->Add(std::make_unique<ListBox>());
	this->navigation->SetItems(GetGroupNames());
	this->navigation->SetSelectedIndex(0, false);
	this->navigation->onSelectedIndexChanged = [this]()
	{
		this->SelectGroup(this->navigation->GetSelectedIndex());
	};

	this->page = this->Add(std::make_unique<GalleryPage>());

	this->OnBoundsChanged();
	this->isBuilt = true;
	this->SelectGroup(0);
}

void Gallery::RebuildPage()
{
	if (this->page == nullptr)
		return;

	this->page->BeginLayout();
	BuildGroup(this->page, this->currentGroup);
	this->page->FinishLayout();
}

void Gallery::SelectGroup(int index)
{
	std::vector<std::wstring> names = GetGroupNames();
	if (index < 0 || index >= (int)names.size())
		return;

	this->currentGroup = index;
	if (this->navigation != nullptr && this->navigation->GetSelectedIndex() != index)
		this->navigation->SetSelectedIndex(index, false);

	this->RebuildPage();
}

int Gallery::GetCurrentGroup() const
{
	return this->currentGroup;
}

void Gallery::OnBoundsChanged()
{
	float width = this->bounds.width;
	float height = this->bounds.height;
	if (width <= 0.0f || height <= 0.0f || this->navigation == nullptr)
		return;

	for (std::unique_ptr<Control>& child : this->children)
	{
		if (child.get() == this->navigation)
			child->SetBounds(0.0f, 56.0f, 200.0f, std::max(1.0f, height - 56.0f));
		else if (child.get() == this->page)
			child->SetBounds(200.0f, 56.0f, std::max(1.0f, width - 200.0f), std::max(1.0f, height - 56.0f));
		else
		{
			Panel* header = dynamic_cast<Panel*>(child.get());
			if (header != nullptr)
			{
				header->SetBounds(0.0f, 0.0f, width, 56.0f);
				for (size_t i = 0; i < this->themeButtons.size(); i++)
				{
					float x = width - 16.0f - (float)(this->themeButtons.size() * 76 + (this->themeButtons.size() - 1) * 8) + (float)i * 84.0f;
					this->themeButtons[i]->SetBounds(x, 12.0f, 76.0f, 32.0f);
				}
			}
		}
	}

	if (this->isBuilt)
		this->RebuildPage();
}

bool Gallery::ExportGroup(const std::wstring& group, ThemeMode mode, const std::wstring& pngPath)
{
	std::vector<std::wstring> names = GetGroupNames();
	int index = -1;
	for (int i = 0; i < (int)names.size(); i++)
	{
		if (names[i] == group)
		{
			index = i;
			break;
		}
	}

	if (index < 0)
		return false;

	Theme::SetMode(mode);

	GalleryPage page;
	page.SetBounds(0.0f, 0.0f, 1280.0f, 10.0f);
	page.BeginLayout();
	BuildGroup(&page, index);
	float height = std::ceil(std::max(120.0f, page.contentHeight));
	page.bounds.height = height;
	page.FinishLayout();
	page.SetScroll(0.0f);

	return Window::RenderToBitmap(&page, 1280, (int)height, 1.0f, pngPath);
}

bool Gallery::ExportAll(const std::wstring& folder, const std::vector<std::wstring>& groups)
{
	struct ThemeName
	{
		const wchar_t* suffix;
		ThemeMode mode;
	};

	const ThemeName themes[] = { { L"light", ThemeMode::Light }, { L"dark", ThemeMode::Dark }, { L"black", ThemeMode::Black } };

	for (const std::wstring& group : groups)
	{
		std::wstring fileStem;
		for (wchar_t character : group)
		{
			if (character == L' ')
				fileStem += L'-';
			else if (character == L',' || character == L'.')
				continue;
			else
				fileStem += (wchar_t)std::towlower(character);
		}

		for (const ThemeName& theme : themes)
		{
			std::wstring path = folder + L"\\" + fileStem + L"-" + theme.suffix + L".png";
			if (Gallery::ExportGroup(group, theme.mode, path) == false)
				return false;
		}
	}

	return true;
}
}
