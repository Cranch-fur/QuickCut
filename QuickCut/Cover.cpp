#include "Cover.h"
#include "MessageBox.h"

#include <commdlg.h>
#include <algorithm>
#include <cmath>

#include "Controls/Buttons.h"
#include "Controls/Ranges.h"
#include "Controls/Text.h"
#include "Controls/TextInputs.h"
#include "Controls/Toggles.h"
#include "Core/Window.h"
#include "Editor.h"
#include "Language.h"
#include "Media.h"
#include "TextSettings.h"

#pragma comment(lib, "comdlg32.lib")






QuickCut::CoverCanvas::CoverCanvas(float aspect)
{
	this->aspect = std::max(0.1f, aspect);
	focusable = true;
}

void QuickCut::CoverCanvas::SetPicture(std::shared_ptr<Gdiplus::Bitmap> newPicture)
{
	picture = std::move(newPicture);
	Invalidate();
}

const std::shared_ptr<Gdiplus::Bitmap>& QuickCut::CoverCanvas::GetPicture() const
{
	return picture;
}

LightWinUI3::Rect QuickCut::CoverCanvas::GetPictureArea() const
{
	float width = std::min(bounds.width, bounds.height * aspect);
	float height = width / aspect;
	return Rect(std::round((bounds.width - width) * 0.5f), std::round((bounds.height - height) * 0.5f), width, height);
}

void QuickCut::CoverCanvas::Paint(Gdiplus::Graphics& graphics, Gdiplus::Bitmap* picture, const std::vector<TimelineItem>& texts, const Rect& area)
{
	if (picture != nullptr && picture->GetWidth() > 0 && picture->GetHeight() > 0)
	{
		float scale = std::max(area.width / picture->GetWidth(), area.height / picture->GetHeight());
		float width = area.width / scale;
		float height = area.height / scale;
		Gdiplus::RectF target(area.x, area.y, area.width, area.height);
		Gdiplus::InterpolationMode previous = graphics.GetInterpolationMode();
		graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
		graphics.DrawImage(picture, target, (picture->GetWidth() - width) * 0.5f, (picture->GetHeight() - height) * 0.5f, width, height, Gdiplus::UnitPixel);
		graphics.SetInterpolationMode(previous);
	}
	for (const TimelineItem& item : texts)
		PaintTimelineItem(graphics, item, area);
}

void QuickCut::CoverCanvas::OnPaint(Graphics& graphics)
{
	Rect area = GetPictureArea();
	graphics.FillRectangle(Color::FromArgb(255, 0, 0, 0), area);
	graphics.PushClip(area);
	Paint(*graphics.Native(), picture.get(), texts, area);
	graphics.PopClip();
	if (isEditing && selected >= 0 && selected < (int)texts.size())
	{
		Rect frame = GetTimelineItemBounds(texts[(size_t)selected], area).Inflate(4.0f, 4.0f);
		graphics.DrawRoundedRectangle(Color::FromArgb(180, 0, 0, 0), frame.Inflate(1.0f, 1.0f), 3.0f, 1.0f);
		graphics.DrawRoundedRectangle(Color::FromArgb(255, 255, 255, 255), frame, 3.0f, 1.5f);
	}
}

/* The one in front wins. */
int QuickCut::CoverCanvas::TextAt(Point point) const
{
	Rect area = GetPictureArea();
	for (int i = (int)texts.size() - 1; isEditing && i >= 0; i--)
	{
		if (GetTimelineItemBounds(texts[(size_t)i], area).Inflate(6.0f, 6.0f).Contains(point))
			return i;
	}
	return -1;
}

void QuickCut::CoverCanvas::OnMouseMove(const MouseEventArgs& e)
{
	if (isDragging && selected >= 0 && selected < (int)texts.size())
	{
		Rect area = GetPictureArea();
		TimelineItem& item = texts[(size_t)selected];
		item.centerX = std::max(0.0f, std::min(1.0f, (e.location.x + grabbed.x - area.x) / area.width));
		item.centerY = std::max(0.0f, std::min(1.0f, (e.location.y + grabbed.y - area.y) / area.height));

		/* The middle is easy to find. */
		if (std::fabs(item.centerX - 0.5f) < 0.012f)
			item.centerX = 0.5f;
		if (std::fabs(item.centerY - 0.5f) < 0.012f)
			item.centerY = 0.5f;
		Invalidate();
		return;
	}
	cursor = TextAt(e.location) >= 0 ? CursorType::SizeAll : CursorType::Arrow;
}

bool QuickCut::CoverCanvas::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1 || isEditing == false)
		return false;

	selected = TextAt(e.location);
	isDragging = selected >= 0;
	if (isDragging)
	{
		Rect area = GetPictureArea();
		const TimelineItem& item = texts[(size_t)selected];
		grabbed = Point(area.x + item.centerX * area.width - e.location.x, area.y + item.centerY * area.height - e.location.y);
	}
	Invalidate();
	if (onSelected)
		onSelected();
	return true;
}

void QuickCut::CoverCanvas::OnMouseUp(const MouseEventArgs&)
{
	isDragging = false;
}

void QuickCut::CoverCanvas::OnCaptureLost()
{
	isDragging = false;
	Control::OnCaptureLost();
}

bool QuickCut::CoverCanvas::OnKeyDown(const KeyEventArgs& e)
{
	if (isEditing == false || texts.empty())
		return false;
	if (e.virtualKey == VK_PRIOR || e.virtualKey == VK_NEXT)
	{
		int direction = e.virtualKey == VK_PRIOR ? -1 : 1;
		selected = (std::max(0, selected) + direction + (int)texts.size()) % (int)texts.size();
		if (onSelected)
			onSelected();
		Invalidate();
		return true;
	}
	if (selected < 0 || selected >= (int)texts.size())
		return false;

	float step = e.shift ? 0.05f : 0.01f;
	float dx = e.virtualKey == VK_LEFT ? -step : e.virtualKey == VK_RIGHT ? step : 0.0f;
	float dy = e.virtualKey == VK_UP ? -step : e.virtualKey == VK_DOWN ? step : 0.0f;
	if (dx == 0.0f && dy == 0.0f)
		return false;

	TimelineItem& item = texts[(size_t)selected];
	item.centerX = std::max(0.0f, std::min(1.0f, item.centerX + dx));
	item.centerY = std::max(0.0f, std::min(1.0f, item.centerY + dy));
	Invalidate();
	return true;
}

void QuickCut::CoverCanvas::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Picture;
	element.name = Tr(L"Choose a cover");
	if (isEditing && selected >= 0 && selected < (int)texts.size())
		element.help = Tr(L"Text") + L": " + texts[(size_t)selected].text;
}

int QuickCut::CoverCanvas::GetAccessiblePartCount() const
{
	return isEditing ? (int)texts.size() : 0;
}

void QuickCut::CoverCanvas::DescribePart(int part, AccessibleElement& element) const
{
	if (isEditing == false || part < 0 || part >= (int)texts.size())
		return;
	element.role = AccessibleRole::ListItem;
	element.name = texts[(size_t)part].text;
	element.canClick = true;
	element.selectState = part == selected ? 1 : 0;
	element.position = part + 1;
	element.count = (int)texts.size();
	element.bounds = Rect(0.0f, 0.0f, bounds.width, bounds.height);
}

int QuickCut::CoverCanvas::GetActivePart() const
{
	return isEditing ? selected : -1;
}

void QuickCut::CoverCanvas::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (isEditing == false || part < 0 || part >= (int)texts.size())
		return;
	selected = part;
	if (onSelected)
		onSelected();
	Invalidate();
}




QuickCut::CoverStrip::CoverStrip(const CoverSource& source, double seconds) : source(source), seconds(std::max(0.0, std::min(source.durationSeconds, seconds)))
{
	focusable = true;
	cursor = CursorType::SizeWE;
}

double QuickCut::CoverStrip::GetSeconds() const
{
	return seconds;
}

void QuickCut::CoverStrip::MoveTo(float x)
{
	seconds = std::max(0.0f, std::min(1.0f, x / std::max(1.0f, bounds.width))) * source.durationSeconds;
	Invalidate();
	if (onMoved)
		onMoved(seconds);
}

void QuickCut::CoverStrip::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	const float top = 8.0f;
	Rect area(0.0f, top, bounds.width, bounds.height - top);
	Gdiplus::GraphicsPath path;
	Rendering::CreateRoundedRectanglePath(area, 4.0f, path);
	graphics.PushClip(path);
	graphics.FillRectangle(Color::FromArgb(255, 40, 44, 54), area);
	float width = std::max(20.0f, std::round(area.height * std::max(0.5f, std::min(1.8f, source.width / (float)std::max(1, source.height)))));
	for (float x = 0.0f; x < bounds.width && source.getQuickPicture; x += width)
	{
		Rect tile(x, area.y, width - 1.0f, area.height);
		std::shared_ptr<Gdiplus::Bitmap> picture = source.getQuickPicture(std::min(1.0, (x + width * 0.5) / bounds.width) * source.durationSeconds);
		if (picture == nullptr || picture->GetWidth() == 0 || picture->GetHeight() == 0)
			continue;

		float scale = std::max(tile.width / picture->GetWidth(), tile.height / picture->GetHeight());
		Size size(picture->GetWidth() * scale, picture->GetHeight() * scale);
		graphics.PushClip(tile);
		graphics.DrawImage(picture.get(), Rect(tile.x + (tile.width - size.width) * 0.5f, tile.y + (tile.height - size.height) * 0.5f, size.width, size.height));
		graphics.PopClip();
	}
	graphics.PopClip();

	float x = std::max(5.0f, std::min(bounds.width - 5.0f, (float)(seconds / std::max(0.01, source.durationSeconds) * bounds.width)));
	Color white = Color::FromArgb(255, 255, 255, 255);
	graphics.FillRectangle(Color::FromArgb(150, 0, 0, 0), Rect(x - 2.0f, top, 4.0f, area.height));
	graphics.FillRectangle(white, Rect(x - 1.0f, top, 2.0f, area.height));
	graphics.FillRoundedRectangle(palette.accentDefault, Rect(x - 5.0f, 0.0f, 10.0f, 12.0f), 3.0f);
	graphics.DrawRoundedRectangle(white, Rect(x - 5.0f, 0.0f, 10.0f, 12.0f), 3.0f, 1.5f);
}

void QuickCut::CoverStrip::OnMouseMove(const MouseEventArgs& e)
{
	if (isDragging)
		MoveTo(e.location.x);
}

bool QuickCut::CoverStrip::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1)
		return false;

	isDragging = true;
	MoveTo(e.location.x);
	return true;
}

void QuickCut::CoverStrip::OnMouseUp(const MouseEventArgs&)
{
	isDragging = false;
}

void QuickCut::CoverStrip::OnCaptureLost()
{
	isDragging = false;
	Control::OnCaptureLost();
}

/* One picture, or a second together with Shift. */
bool QuickCut::CoverStrip::OnKeyDown(const KeyEventArgs& e)
{
	if (e.virtualKey != VK_LEFT && e.virtualKey != VK_RIGHT)
		return Control::OnKeyDown(e);

	double step = (e.shift ? 1.0 : 1.0 / 30.0) * (e.virtualKey == VK_LEFT ? -1.0 : 1.0);
	MoveTo((float)((seconds + step) / std::max(0.01, source.durationSeconds) * bounds.width));
	return true;
}

void QuickCut::CoverStrip::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Slider;
	element.name = Tr(L"From the video");
	element.value = FormatTimecode(seconds);
	element.hasNumber = true;
	element.number = seconds;
	element.minimum = 0.0;
	element.maximum = source.durationSeconds;
	element.step = 0.1;
}

void QuickCut::CoverStrip::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (action == AccessibleAction::SetNumber)
		MoveTo((float)(number / std::max(0.01, source.durationSeconds) * bounds.width));
	else
		Control::UseAccessible(part, action, text, number);
}




QuickCut::CoverStyles::CoverStyles()
{
	focusable = true;
	navigatesParts = true;
}

LightWinUI3::Rect QuickCut::CoverStyles::GetTileBounds(int index) const
{
	return Rect(index * (tileSize + gap) - scroll, 0.0f, tileSize, tileSize);
}

int QuickCut::CoverStyles::TileAt(Point point) const
{
	int index = (int)std::floor((point.x + scroll) / (tileSize + gap));
	return index >= 0 && index < (int)GetTextPresets().size() && GetTileBounds(index).Contains(point) ? index : -1;
}

void QuickCut::CoverStyles::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	graphics.PushClip(GetLocalBounds());
	for (int i = 0; i < (int)GetTextPresets().size(); i++)
	{
		Rect tile = GetTileBounds(i);
		if (tile.Right() < 0.0f || tile.x > bounds.width)
			continue;

		TimelineItem sample;
		sample.text = L"Aa";
		sample.size = 0.5f;
		sample.durationSeconds = 1.0;
		ApplyTextPreset(i, sample.textSettings, sample.color);
		graphics.FillRoundedRectangle(ToColor(GetTextPresets()[(size_t)i].tile), tile, 5.0f);
		PaintTimelineItem(*graphics.Native(), sample, tile);
		if (i == hotIndex)
			graphics.DrawRoundedRectangle(palette.accentDefault, tile.Inflate(-1.0f, -1.0f), 5.0f, 2.0f);
	}
	graphics.PopClip();
}

void QuickCut::CoverStyles::OnMouseMove(const MouseEventArgs& e)
{
	int index = TileAt(e.location);
	cursor = index >= 0 ? CursorType::Hand : CursorType::Arrow;
	if (index != hotIndex)
		Invalidate();
	hotIndex = index;
}

void QuickCut::CoverStyles::OnMouseLeave()
{
	hotIndex = -1;
	Invalidate();
}

bool QuickCut::CoverStyles::OnMouseDown(const MouseEventArgs& e)
{
	return e.button == 1;
}

void QuickCut::CoverStyles::OnMouseUp(const MouseEventArgs& e)
{
	int index = e.button == 1 ? TileAt(e.location) : -1;
	if (index >= 0 && onChosen)
		onChosen(index);
}

bool QuickCut::CoverStyles::OnMouseWheel(const MouseEventArgs& e)
{
	float longest = std::max(0.0f, GetTextPresets().size() * (tileSize + gap) - gap - bounds.width);
	scroll = std::max(0.0f, std::min(longest, scroll + (e.wheelDelta > 0 ? -1.0f : 1.0f) * (tileSize + gap) * 2.0f));
	Invalidate();
	return true;
}

void QuickCut::CoverStyles::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::List;
	element.name = Tr(L"Style");
}

int QuickCut::CoverStyles::GetAccessiblePartCount() const
{
	return (int)GetTextPresets().size();
}

void QuickCut::CoverStyles::DescribePart(int part, AccessibleElement& element) const
{
	element.role = AccessibleRole::ListItem;
	element.name = Tr(L"Style") + L" " + std::to_wstring(part + 1);
	element.canClick = true;
	element.position = part + 1;
	element.count = (int)GetTextPresets().size();
	element.bounds = GetTileBounds(part);
}




QuickCut::CoverDialog::CoverDialog(const ProjectCover& cover, const CoverSource& source, Size client) : cover(cover), source(source)
{
	cornerRadius = 8.0f;
	padding = 20.0f;
	contentWidth = std::max(560.0f, std::min(700.0f, client.width - 72.0f));
	float height = std::max(500.0f, std::min(660.0f, client.height - 64.0f));
	float left = ContentLeft();
	float top = ContentTop();
	Label* title = Add(std::make_unique<Label>(Tr(L"Choose a cover"), TextStyle::Subtitle, TextLevel::Primary));
	title->SetBounds(left, top, contentWidth, 32.0f);

	/* From the bottom up everything has its fixed height, the picture gets the rest. */
	float footer = top + height - 32.0f;
	float controls = footer - 152.0f;
	canvas = Add(std::make_unique<CoverCanvas>((float)source.width / std::max(1, source.height)));
	canvas->SetBounds(left, top + 42.0f, contentWidth, controls - top - 54.0f);
	canvas->texts = cover.texts;
	canvas->onSelected = [this]() { ShowText(); };


	fromVideoButton = Add(std::make_unique<Button>(Tr(L"From the video")));
	fromVideoButton->SetBounds(left + contentWidth * 0.5f - 164.0f, controls, 160.0f, 32.0f);
	fromVideoButton->onClick = [this]() { SetFromFile(false); };
	fromFileButton = Add(std::make_unique<Button>(Tr(L"From a file")));
	fromFileButton->SetBounds(left + contentWidth * 0.5f + 4.0f, controls, 160.0f, 32.0f);
	fromFileButton->onClick = [this]() { SetFromFile(true); };
	strip = Add(std::make_unique<CoverStrip>(this->source, cover.seconds));
	strip->SetBounds(left, controls + 42.0f, contentWidth, 60.0f);
	strip->onMoved = [this](double seconds)
	{
		/* A picture that's there already until the mark stays where it is. */
		this->cover.seconds = seconds;
		std::shared_ptr<Gdiplus::Bitmap> quick = this->source.getQuickPicture ? this->source.getQuickPicture(seconds) : nullptr;
		if (quick != nullptr)
			canvas->SetPicture(quick);
		movedTime = GetTickCount64();
		isWaiting = true;
	};
	fileButton = Add(std::make_unique<Button>(Tr(L"Choose a picture...")));
	fileButton->SetBounds(left, controls + 54.0f, 200.0f, 32.0f);
	fileButton->onClick = [this]() { ChooseFile(); };
	fileLabel = Add(std::make_unique<Label>(L"", TextStyle::Caption, TextLevel::Secondary));
	fileLabel->SetBounds(left + 212.0f, controls + 61.0f, contentWidth - 212.0f, 18.0f);
	exportBox = Add(std::make_unique<CheckBox>(Tr(L"Save it as a picture beside the exported video")));
	exportBox->SetBounds(left, controls + 110.0f, contentWidth, 28.0f);
	exportBox->SetChecked(cover.isExported);


	/* The texts on the picture. */
	textBox = Add(std::make_unique<TextBox>());
	textBox->placeholder = Tr(L"Text");
	textBox->SetBounds(left, controls, contentWidth - 260.0f, 32.0f);
	textBox->onTextChanged = [this]()
	{
		if (isUpdating || canvas->selected < 0)
			return;
		canvas->texts[(size_t)canvas->selected].text = textBox->GetText();
		canvas->Invalidate();
	};
	addButton = Add(std::make_unique<Button>(Tr(L"Add a text")));
	addButton->SetBounds(left + contentWidth - 252.0f, controls, 140.0f, 32.0f);
	addButton->onClick = [this]() { AddText(); };
	deleteButton = Add(std::make_unique<Button>(Tr(L"Delete")));
	deleteButton->SetBounds(left + contentWidth - 104.0f, controls, 104.0f, 32.0f);
	deleteButton->onClick = [this]()
	{
		if (canvas->selected < 0)
			return;
		canvas->texts.erase(canvas->texts.begin() + canvas->selected);
		canvas->selected = (int)canvas->texts.size() - 1;
		canvas->Invalidate();
		ShowText();
	};
	styles = Add(std::make_unique<CoverStyles>());
	styles->SetBounds(left, controls + 44.0f, contentWidth, 42.0f);
	styles->onChosen = [this](int index)
	{
		if (canvas->selected < 0)
			return;
		TimelineItem& item = canvas->texts[(size_t)canvas->selected];
		ApplyTextPreset(index, item.textSettings, item.color);
		canvas->Invalidate();
	};
	sizeLabel = Add(std::make_unique<Label>(Tr(L"Size"), TextStyle::Body, TextLevel::Primary));
	sizeLabel->SetBounds(left, controls + 102.0f, 110.0f, 28.0f);
	sizeSlider = Add(std::make_unique<Slider>());
	sizeSlider->SetRange(3.0, 40.0);
	sizeSlider->SetBounds(left + 118.0f, controls + 100.0f, contentWidth - 118.0f, 32.0f);
	sizeSlider->onValueChanged = [this]()
	{
		if (isUpdating || canvas->selected < 0)
			return;
		canvas->texts[(size_t)canvas->selected].size = (float)sizeSlider->GetValue() / 100.0f;
		canvas->Invalidate();
	};


	Button* cancel = Add(std::make_unique<Button>(Tr(L"Cancel")));
	cancel->SetBounds(left + contentWidth - 104.0f, footer, 104.0f, 32.0f);
	cancel->onClick = [this]()
	{
		if (window != nullptr)
			window->ClosePopup(this);
	};
	saveButton = Add(std::make_unique<Button>(Tr(L"Save"), ButtonStyle::Accent));
	saveButton->SetBounds(left + contentWidth - 216.0f, footer, 104.0f, 32.0f);
	saveButton->onClick = [this]() { Save(); };
	editButton = Add(std::make_unique<Button>(L""));
	editButton->SetBounds(left + contentWidth - 392.0f, footer, 168.0f, 32.0f);
	editButton->onClick = [this]()
	{
		isEditing = isEditing == false;
		if (isEditing && canvas->texts.empty())
			AddText();
		else if (isEditing)
			canvas->selected = (int)canvas->texts.size() - 1;
		ShowControls();
	};
	removeButton = Add(std::make_unique<Button>(Tr(L"Remove the cover")));
	removeButton->SetBounds(left, footer, std::min(168.0f, contentWidth - 400.0f), 32.0f);
	removeButton->onClick = [this]()
	{
		std::function<void()> notify = onRemoved;
		if (window != nullptr)
			window->ClosePopup(this);
		if (notify)
			notify();
	};
	SetBounds(0.0f, 0.0f, left * 2.0f + contentWidth, top + height + ContentTop());


	if (source.durationSeconds <= 0.0)
		this->cover.isFromFile = true;
	fromVideoButton->SetEnabled(source.durationSeconds > 0.0);
	LoadPicture();
	ShowControls();
	Animator::Subscribe(this, [this]()
	{
		if (isWaiting && GetTickCount64() - movedTime > 140)
			RenderPicture();
	});
}

QuickCut::CoverDialog::~CoverDialog()
{
	Animator::Unsubscribe(this);
}

/* Either the source of the picture or the texts on it. */
void QuickCut::CoverDialog::ShowControls()
{
	for (Control* control : { (Control*)fromVideoButton, (Control*)fromFileButton, (Control*)exportBox })
		control->SetVisible(isEditing == false);
	strip->SetVisible(isEditing == false && cover.isFromFile == false);
	fileButton->SetVisible(isEditing == false && cover.isFromFile);
	fileLabel->SetVisible(isEditing == false && cover.isFromFile);
	for (Control* control : { (Control*)textBox, (Control*)addButton, (Control*)deleteButton, (Control*)styles, (Control*)sizeLabel, (Control*)sizeSlider })
		control->SetVisible(isEditing);

	fromVideoButton->style = cover.isFromFile ? ButtonStyle::Standard : ButtonStyle::Accent;
	fromFileButton->style = cover.isFromFile ? ButtonStyle::Accent : ButtonStyle::Standard;
	fileLabel->text = cover.file.substr(cover.file.find_last_of(L"\\/") + 1);
	editButton->text = isEditing ? Tr(L"Back") : Tr(L"Edit the cover");
	removeButton->SetVisible(isEditing == false && cover.isChosen);
	bool hasPicture = canvas->GetPicture() != nullptr;
	editButton->SetEnabled(hasPicture);
	saveButton->SetEnabled(hasPicture);
	canvas->isEditing = isEditing;
	ShowText();
	Invalidate();
}

void QuickCut::CoverDialog::ShowText()
{
	bool isSelected = canvas->selected >= 0 && canvas->selected < (int)canvas->texts.size();
	isUpdating = true;
	textBox->SetText(isSelected ? canvas->texts[(size_t)canvas->selected].text : L"");
	if (isSelected)
		sizeSlider->SetValue(canvas->texts[(size_t)canvas->selected].size * 100.0);
	isUpdating = false;
	textBox->SetEnabled(isSelected);
	sizeSlider->SetEnabled(isSelected);
	deleteButton->SetEnabled(isSelected);
	styles->SetEnabled(isSelected);
}

void QuickCut::CoverDialog::SetFromFile(bool isFromFile)
{
	if (cover.isFromFile == isFromFile)
		return;

	cover.isFromFile = isFromFile;
	LoadPicture();
	ShowControls();
	if (isFromFile && cover.file.empty())
		ChooseFile();
}

void QuickCut::CoverDialog::ChooseFile()
{
	wchar_t file[4096] = {};
	std::wstring filter = Tr(L"Pictures") + std::wstring(1, L'\0') + L"*.png;*.jpg;*.jpeg;*.webp;*.bmp;*.tif;*.tiff;*.avif;*.heic" + std::wstring(2, L'\0');
	OPENFILENAMEW dialog = {};
	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = window != nullptr ? window->GetHandle() : nullptr;
	dialog.lpstrFilter = filter.c_str();
	dialog.lpstrFile = file;
	dialog.nMaxFile = 4096;
	dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	if (GetOpenFileNameW(&dialog) == FALSE)
		return;

	cover.file = file;
	LoadPicture();
	ShowControls();
	if (canvas->GetPicture() == nullptr)
		ShowMessage(window, Tr(L"This picture couldn't be opened.") + L"\n\n" + cover.file, Tr(L"Choose a cover"), MB_OK | MB_ICONWARNING);
}

/* The one the cover starts with: from the file, or from the video at the chosen time. */
void QuickCut::CoverDialog::LoadPicture()
{
	isWaiting = false;
	if (cover.isFromFile == false)
	{
		RenderPicture();
		return;
	}

	std::shared_ptr<Gdiplus::Bitmap> picture;
	MediaInfo info;
	MediaDecodedFrame frame;
	if (cover.file.empty() == false && ProbeMediaFile(cover.file, info) && DecodeMediaFrame(cover.file, info, 0.0, 3840, 3840, frame) && frame.width > 0 && frame.pixels.empty() == false)
		picture = CreateMediaBitmap(frame.width, frame.height, frame.pixels);
	canvas->SetPicture(picture);
}

void QuickCut::CoverDialog::RenderPicture()
{
	isWaiting = false;
	canvas->SetPicture(source.render && source.durationSeconds > 0.0 ? source.render(cover.seconds, 960, 960) : nullptr);
}

void QuickCut::CoverDialog::AddText()
{
	TimelineItem item;
	item.text = Tr(L"Text");
	item.size = source.width < source.height ? 0.08f : 0.14f;
	item.centerY = canvas->texts.empty() ? 0.75f : std::max(0.15f, 0.75f - 0.2f * (canvas->texts.size() % 4));
	ApplyTextPreset(1, item.textSettings, item.color);
	canvas->texts.push_back(item);
	canvas->selected = (int)canvas->texts.size() - 1;
	canvas->Invalidate();
	ShowText();
	if (window != nullptr && textBox->visible)
		window->SetFocusControl(textBox, false);
}

/* In its full size, the picture of the dialog was only as large as it had to be. */
void QuickCut::CoverDialog::Save()
{
	std::shared_ptr<Gdiplus::Bitmap> base = cover.isFromFile || source.render == nullptr ? canvas->GetPicture() : source.render(cover.seconds, source.width, source.height);
	if (base == nullptr)
		return;

	cover.isChosen = true;
	cover.isExported = exportBox->IsChecked();
	cover.texts.clear();
	for (const TimelineItem& item : canvas->texts)
	{
		if (item.text.find_first_not_of(L" \t\r\n") != std::wstring::npos)
			cover.texts.push_back(item);
	}
	std::shared_ptr<Gdiplus::Bitmap> result = std::make_shared<Gdiplus::Bitmap>(source.width, source.height, PixelFormat32bppARGB);
	{
		Gdiplus::Graphics graphics(result.get());
		graphics.Clear(Gdiplus::Color(255, 0, 0, 0));
		graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		CoverCanvas::Paint(graphics, base.get(), cover.texts, Rect(0.0f, 0.0f, (float)source.width, (float)source.height));
	}

	std::function<void(const ProjectCover&, std::shared_ptr<Gdiplus::Bitmap>)> notify = onSaved;
	ProjectCover chosen = cover;
	if (window != nullptr)
		window->ClosePopup(this);
	if (notify)
		notify(chosen, result);
}
