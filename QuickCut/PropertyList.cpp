#include "PropertyList.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cstdlib>

#include "Controls/Menus.h"
#include "Core/Accessibility.h"
#include "Core/Animator.h"
#include "Core/Window.h"
#include "Icons.h"






namespace QuickCut
{
	static constexpr float boxWidth = 56.0f;
	static constexpr float stepWidth = 14.0f;
	static constexpr float keysWidth = 40.0f;

	/* Six ways to line up a picture: left, middle and right, then top, middle and bottom. */
	static void PaintAlignGlyph(Graphics& graphics, int glyph, Point center, Color color)
	{
		bool isVertical = glyph >= 3;
		int place = glyph % 3 - 1;
		auto bar = [&](float along, float across, float length, float width)
		{
			Rect rect = isVertical ? Rect(center.x + across - length * 0.5f, center.y + along - width * 0.5f, length, width) : Rect(center.x + along - width * 0.5f, center.y + across - length * 0.5f, width, length);
			graphics.FillRectangle(color, rect);
		};
		bar(place * 6.5f, 0.0f, 13.0f, 1.0f);
		for (int i = 0; i < 2; i++)
		{
			float length = i == 0 ? 9.0f : 6.0f;
			float along = place == 0 ? 0.0f : place * (5.0f - length * 0.5f);
			Rect rect = isVertical ? Rect(center.x - 4.0f + i * 5.0f, center.y + along - length * 0.5f, 3.0f, length) : Rect(center.x + along - length * 0.5f, center.y - 4.0f + i * 5.0f, length, 3.0f);
			graphics.FillRectangle(color, rect);
		}
	}

	static void PaintButtonGlyph(Graphics& graphics, int glyph, const Rect& button, Color color, Color background)
	{
		Point center(button.x + button.width * 0.5f, button.y + button.height * 0.5f);
		if (glyph < (int)ButtonGlyph::Bold)
		{
			PaintAlignGlyph(graphics, glyph, center, color);
			return;
		}

		if (glyph < (int)ButtonGlyph::AlignText)
		{
			static const wchar_t* const letters[] = { L"B", L"I", L"U", L"TT", L"tt", L"Tt" };
			Font font = Typography::GetFont(TextStyle::Body);
			font.bold = glyph == (int)ButtonGlyph::Bold;
			TextFormat format;
			format.horizontal = TextHorizontalAlignment::Center;
			if (glyph == (int)ButtonGlyph::Italic)
			{
				graphics.DrawLine(color, Point(center.x - 1.8f, center.y + 5.5f), Point(center.x + 1.8f, center.y - 5.5f), 1.5f, true);
				return;
			}
			graphics.DrawText(letters[glyph - (int)ButtonGlyph::Bold], font, button, color, background, format);
			if (glyph == (int)ButtonGlyph::Underlined)
				graphics.FillRectangle(color, Rect(center.x - 5.0f, center.y + 8.0f, 10.0f, 1.0f));
			return;
		}

		/* Lines of a text, the last three stand upright. */
		int alignment = glyph - (int)ButtonGlyph::AlignText;
		int place = alignment % 3;
		static const float lengths[4] = { 13.0f, 8.0f, 13.0f, 6.0f };
		for (int i = 0; i < 4; i++)
		{
			float start = -6.5f + (13.0f - lengths[i]) * 0.5f * place;
			float side = -5.5f + i * 3.7f;
			Rect line = alignment < 3 ? Rect(center.x + start, center.y + side, lengths[i], 1.3f) : Rect(center.x - side - 1.3f, center.y + start, 1.3f, lengths[i]);
			graphics.FillRectangle(color, line);
		}
	}

	static void PaintPipette(Graphics& graphics, Point center, Color color)
	{
		PaintEditorGlyph(graphics, EditorGlyph::Pipette, center, 17.0f, color);
	}

	static void PaintResetGlyph(Graphics& graphics, Point center, Color color)
	{
		PaintEditorGlyph(graphics, EditorGlyph::Reset, center, 16.0f, color);
	}
}

void QuickCut::PaintKeyframeMark(Graphics& graphics, Point center, float size, Color color, bool isFilled)
{
	std::vector<Point> points = { Point(center.x, center.y - size), Point(center.x + size, center.y), Point(center.x, center.y + size), Point(center.x - size, center.y) };
	if (isFilled)
		graphics.FillPolygon(color, points);
	points.push_back(points.front());
	points.push_back(points[1]);
	graphics.DrawLines(color, points, 1.3f);
}




QuickCut::PropertyValueBox::PropertyValueBox()
{
	visible = false;
	textAlignment = HorizontalAlignment::Center;
}

void QuickCut::PropertyValueBox::Open(const Rect& area, const std::wstring& value)
{
	isClosing = false;
	SetBounds(area);
	visible = true;
	SetText(value);
	if (window != nullptr)
		window->SetFocusControl(this, false);
	SelectAll();
}

void QuickCut::PropertyValueBox::Close(bool isAccepted)
{
	if (isClosing || visible == false)
		return;

	isClosing = true;
	visible = false;
	if (window != nullptr && window->GetFocusControl() == this)
		window->SetFocusControl(nullptr, false);
	if (onClosed)
		onClosed(isAccepted);
}

bool QuickCut::PropertyValueBox::OnKeyDown(const KeyEventArgs& e)
{
	if (e.virtualKey == VK_RETURN || e.virtualKey == VK_TAB || e.virtualKey == VK_ESCAPE)
	{
		Close(e.virtualKey != VK_ESCAPE);
		return true;
	}

	return TextBox::OnKeyDown(e);
}

void QuickCut::PropertyValueBox::OnFocusChanged(bool focused)
{
	TextBox::OnFocusChanged(focused);
	if (focused == false)
		Close(true);
}




QuickCut::EditorPropertyList::EditorPropertyList()
{
	focusable = true;
	valueBox = Add(std::make_unique<PropertyValueBox>());
	valueBox->onClosed = [this](bool isAccepted)
	{
		int row = editedRow;
		editedRow = -1;
		Invalidate();
		if (isAccepted == false || row < 0 || row >= (int)rows.size() || editedNumber >= (int)rows[(size_t)row].numbers.size())
			return;

		std::wstring typed = valueBox->GetText();
		std::replace(typed.begin(), typed.end(), L',', L'.');
		wchar_t* end = nullptr;
		float value = std::wcstof(typed.c_str(), &end);
		if (end == typed.c_str() || typed == FormatNumber(rows[(size_t)row].numbers[(size_t)editedNumber]))
			return;

		if (onChangeStarted)
			onChangeStarted();
		ChangeNumber(row, editedNumber, value);
	};

	textBox = Add(std::make_unique<TextBox>());
	textBox->visible = false;
	textBox->onTextChanged = [this]()
	{
		for (const PropertyRow& row : rows)
		{
			if (isUpdating == false && row.kind == PropertyRowKind::Text && row.onTextChanged)
			{
				std::function<void(const std::wstring&)> notify = row.onTextChanged; // The rows are built again while it runs.
				notify(textBox->GetText());
				return;
			}
		}
	};

}

QuickCut::EditorPropertyList::~EditorPropertyList()
{
	Animator::Unsubscribe(this);
}

void QuickCut::EditorPropertyList::SetRows(std::vector<PropertyRow> newRows, bool isOtherPage)
{
	rows = std::move(newRows);
	if (isOtherPage)
	{
		scrollY = 0.0f;
		editedRow = -1;
		valueBox->visible = false;
		isDragging = false;
		focusedRow = -1;
		hot = Area();
		pressed = Area();
		UpdateAnimation();
	}

	isUpdating = true;
	bool hasText = false;
	colorRows.clear();
	for (int i = 0; i < (int)rows.size(); i++)
	{
		const PropertyRow& row = rows[(size_t)i];
		if (row.kind == PropertyRowKind::Text)
		{
			hasText = true;
			textBox->multiline = row.isMultiline;
			textBox->placeholder = row.placeholder;
			textBox->accessibleName = row.accessibleName.empty() ? (row.name.empty() ? (row.placeholder.empty() ? Tr(L"Text") : row.placeholder) : row.name) : row.accessibleName;
			if (textBox->GetText() != row.text)
				textBox->SetText(row.text);
			textBox->SetEnabled(row.isEnabled);
		}
		if (row.kind == PropertyRowKind::Color)
		{
			if (colorRows.size() == colorButtons.size())
			{
				int index = (int)colorButtons.size();
				colorButtons.push_back(Add(std::make_unique<ColorPickerButton>()));
				colorButtons.back()->onColorChanged = [this, index](Color color)
				{
					if (isUpdating || index >= (int)colorRows.size())
						return;

					std::function<void(Color)> notify = rows[(size_t)colorRows[(size_t)index]].onColorChanged;
					if (notify)
						notify(color);
				};
			}
			ColorPickerButton* button = colorButtons[colorRows.size()];
			button->accessibleName = row.accessibleName.empty() ? (row.name.empty() ? Tr(L"Color") : row.name) : row.accessibleName;
			button->SetColor(row.color);
			button->SetEnabled(row.isEnabled);
			colorRows.push_back(i);
		}
	}
	if (hasText == false && window != nullptr && window->GetFocusControl() == textBox)
		window->SetFocusControl(nullptr, false);
	textBox->visible = hasText;
	for (size_t i = 0; i < colorButtons.size(); i++)
		colorButtons[i]->visible = i < colorRows.size();
	isUpdating = false;
	Layout();
	Invalidate();
}

/* While something is dragged or typed the rows have to stay the same ones. */
bool QuickCut::EditorPropertyList::IsBusy() const
{
	return isDragging || editedRow >= 0;
}

float QuickCut::EditorPropertyList::GetPreferredHeight() const
{
	return contentHeight;
}

void QuickCut::EditorPropertyList::ShowHeader(const std::wstring& name)
{
	for (int i = 0; i < (int)rows.size(); i++)
	{
		if (rows[(size_t)i].kind == PropertyRowKind::Header && rows[(size_t)i].name == name)
		{
			SetScroll(GetRowBounds(i).y + scrollY);
			return;
		}
	}
}

void QuickCut::EditorPropertyList::FocusText()
{
	if (window == nullptr || textBox->visible == false)
		return;

	window->SetFocusControl(textBox, false);
	textBox->SelectAll();
}

float QuickCut::EditorPropertyList::GetRowWidth() const
{
	return std::max(120.0f, bounds.width - scrollBarRoom - 12.0f);
}

int QuickCut::EditorPropertyList::GetTileColumns(const PropertyRow& row) const
{
	if (row.isCompact)
		return std::max(4, std::min(12, (int)((GetRowWidth() + 6.0f) / 36.0f)));
	return std::max(2, (int)((GetRowWidth() + 8.0f) / 76.0f));
}

float QuickCut::EditorPropertyList::GetTileSize(const PropertyRow& row) const
{
	if (row.isCompact)
		return std::min(40.0f, (GetRowWidth() + 6.0f) / GetTileColumns(row) - 6.0f);
	return std::min(76.0f, (GetRowWidth() + 8.0f) / GetTileColumns(row) - 8.0f);
}

/* From one row of tiles to the next. */
float QuickCut::EditorPropertyList::GetTileStep(const PropertyRow& row) const
{
	return GetTileSize(row) + (row.isCompact ? 6.0f : 26.0f);
}

float QuickCut::EditorPropertyList::GetRowHeight(const PropertyRow& row) const
{
	float hintHeight = 0.0f;
	if (row.hint.empty() == false)
		hintHeight = std::ceil(Graphics::MeasureWrappedText(row.hint, Typography::GetFont(TextStyle::Caption), GetRowWidth() - (row.kind == PropertyRowKind::Toggle ? 56.0f : 0.0f)).height) + 4.0f;

	switch (row.kind)
	{
		case PropertyRowKind::Header: return 38.0f + hintHeight;
		case PropertyRowKind::Slider: return 47.0f;
		case PropertyRowKind::Numbers: return 38.0f;
		case PropertyRowKind::Toggle: return 36.0f + hintHeight;
		case PropertyRowKind::Choice: return row.name.empty() ? 38.0f : 58.0f;
		case PropertyRowKind::Color: return 42.0f;
		case PropertyRowKind::Tiles: return ((int)row.tiles.size() + GetTileColumns(row) - 1) / GetTileColumns(row) * GetTileStep(row) + (row.isCompact ? 8.0f : 4.0f);
		case PropertyRowKind::Buttons: return 40.0f;
		case PropertyRowKind::Swatches: return 42.0f;
		case PropertyRowKind::Curve: return std::min(300.0f, GetRowWidth() * (row.isSpeedCurve ? 0.55f : 0.8f)) + 12.0f;
		case PropertyRowKind::Equalizer: return 176.0f;
		case PropertyRowKind::Text: return (row.name.empty() ? 42.0f : 60.0f) + (row.isMultiline ? 42.0f : 0.0f);
		case PropertyRowKind::Command: return row.progress >= 0.0f ? 50.0f : 42.0f;
		case PropertyRowKind::Note: return hintHeight + 8.0f;
		default: return 13.0f;
	}
}

LightWinUI3::Rect QuickCut::EditorPropertyList::GetRowBounds(int row) const
{
	float y = 6.0f - scrollY;
	for (int i = 0; i < row; i++)
		y += GetRowHeight(rows[(size_t)i]);
	return Rect(12.0f, y, GetRowWidth(), GetRowHeight(rows[(size_t)row]));
}

void QuickCut::EditorPropertyList::Layout()
{
	contentHeight = 14.0f;
	for (const PropertyRow& row : rows)
		contentHeight += GetRowHeight(row);
	UpdateScroll();
	OnScrolled();
}

void QuickCut::EditorPropertyList::OnScrolled()
{
	/* Scrolling moves the tiles under the pointer: stop the running preview until the pointer moves again. */
	if (hot.part != Part::None || toolTipText.empty() == false)
	{
		hot = Area();
		toolTipText.clear();
		UpdateAnimation();
	}
	for (int i = 0; i < (int)rows.size(); i++)
	{
		Rect row = GetRowBounds(i);
		if (rows[(size_t)i].kind == PropertyRowKind::Text)
			textBox->SetBounds(row.x, row.Bottom() - (rows[(size_t)i].isMultiline ? 80.0f : 38.0f), row.width, rows[(size_t)i].isMultiline ? 74.0f : 32.0f);
	}
	for (size_t i = 0; i < colorRows.size() && i < colorButtons.size(); i++)
	{
		Rect row = GetRowBounds(colorRows[i]);
		colorButtons[i]->SetBounds(row.x + (rows[(size_t)colorRows[i]].hasPicker ? 124.0f : 88.0f), row.y + 5.0f, 56.0f, 30.0f);
	}
	if (editedRow >= 0 && valueBox->visible)
	{
		for (const Area& area : areas)
		{
			if (area.row == editedRow && area.part == Part::Number && area.index == editedNumber)
				valueBox->SetBounds(area.bounds.Inflate(1.0f, 1.0f));
		}
	}
	Invalidate();
}




void QuickCut::EditorPropertyList::AddArea(const Rect& bounds, int row, Part part, int index)
{
	areas.push_back({ bounds, row, part, index });
}

QuickCut::EditorPropertyList::Area QuickCut::EditorPropertyList::AreaAt(Point point) const
{
	for (size_t i = areas.size(); i-- > 0;)
	{
		if (areas[i].bounds.Contains(point))
			return areas[i];
	}

	return Area();
}

bool QuickCut::EditorPropertyList::IsHot(int row, Part part, int index) const
{
	return hot.row == row && hot.part == part && hot.index == index;
}

/* Between a value and its place on the slider, from 0 to 1. */
float QuickCut::EditorPropertyList::ToPart(const PropertyRow& row, float value)
{
	const PropertyNumber& number = row.numbers.front();
	if (row.ticks.size() < 2)
		return std::max(0.0f, std::min(1.0f, (value - number.minimum) / std::max(0.0001f, number.maximum - number.minimum)));

	for (size_t i = 0; i + 1 < row.ticks.size(); i++)
	{
		if (value <= row.ticks[i + 1])
			return (i + std::max(0.0f, (value - row.ticks[i]) / (row.ticks[i + 1] - row.ticks[i]))) / (row.ticks.size() - 1);
	}
	return 1.0f;
}

float QuickCut::EditorPropertyList::FromPart(const PropertyRow& row, float part)
{
	const PropertyNumber& number = row.numbers.front();
	part = std::max(0.0f, std::min(1.0f, part));
	if (row.ticks.size() < 2)
		return number.minimum + (number.maximum - number.minimum) * part;

	float position = part * (row.ticks.size() - 1);
	size_t index = std::min(row.ticks.size() - 2, (size_t)position);
	return row.ticks[index] + (row.ticks[index + 1] - row.ticks[index]) * (position - index);
}

std::wstring QuickCut::EditorPropertyList::FormatNumber(const PropertyNumber& number)
{
	if (number.unit == L" dB" && number.minimum <= -60.0f && number.value <= number.minimum)
		return L"-\u221E"; // Nothing is heard any more.

	wchar_t buffer[48] = {};
	swprintf(buffer, 48, L"%.*f", number.decimalPlaces, number.value);
	std::wstring text = buffer;
	return text.find_first_not_of(L"-0.") == std::wstring::npos && text[0] == L'-' ? text.substr(1) : text;
}

void QuickCut::EditorPropertyList::ChangeNumber(int row, int index, float value)
{
	PropertyNumber& number = rows[(size_t)row].numbers[(size_t)index];
	float power = std::pow(10.0f, (float)number.decimalPlaces);
	value = std::max(number.minimum, std::min(number.maximum, std::round(value * power) / power));
	if (value == number.value)
		return;

	number.value = value;
	Invalidate();
	std::function<void(float)> notify = number.onChanged;
	if (notify)
		notify(value);
}

void QuickCut::EditorPropertyList::DragTo(Point point)
{
	if (pressed.row < 0 || pressed.row >= (int)rows.size())
		return;

	PropertyRow& row = rows[(size_t)pressed.row];
	switch (pressed.part)
	{
		case Part::Slider:
		{
			const PropertyNumber& number = row.numbers.front();
			float value = FromPart(row, (point.x - dragBounds.x) / std::max(1.0f, dragBounds.width));

			/* It's easy to come back to where the slider does nothing. */
			if (std::fabs(ToPart(row, value) - ToPart(row, number.defaultValue)) < 0.015f)
				value = number.defaultValue;
			ChangeNumber(pressed.row, 0, value);
			return;
		}

		case Part::Band:
		{
			const PropertyNumber& number = row.numbers[(size_t)pressed.index];
			float part = std::max(0.0f, std::min(1.0f, 1.0f - (point.y - dragBounds.y) / std::max(1.0f, dragBounds.height)));
			float value = number.minimum + (number.maximum - number.minimum) * part;
			ChangeNumber(pressed.row, pressed.index, std::fabs(value - number.defaultValue) < (number.maximum - number.minimum) * 0.025f ? number.defaultValue : value);
			return;
		}

		case Part::Dial:
		{
			Point center(dragBounds.x + dragBounds.width * 0.5f, dragBounds.y + dragBounds.height * 0.5f);
			float angle = std::atan2(point.y - center.y, IsMirrored() ? center.x - point.x : point.x - center.x) * 180.0f / 3.14159265f;
			const PropertyNumber& number = row.numbers.front();

			/* Goes on after a whole turn instead of jumping back. */
			angle += std::round((number.value - angle) / 360.0f) * 360.0f;
			if (std::fabs(angle - std::round(angle / 45.0f) * 45.0f) < 2.5f)
				angle = std::round(angle / 45.0f) * 45.0f;
			ChangeNumber(pressed.row, 0, angle);
			return;
		}

		case Part::CurvePoint:
		{
			if (pressed.index >= (int)row.points.size())
				return;

			std::pair<float, float>& moved = row.points[(size_t)pressed.index];
			float x = GetChartSide(std::max(0.0f, std::min(1.0f, (point.x - dragBounds.x) / dragBounds.width)));
			float y = std::max(0.0f, std::min(1.0f, 1.0f - (point.y - dragBounds.y) / dragBounds.height));
			bool isFirst = pressed.index == 0;
			bool isLast = pressed.index + 1 == (int)row.points.size();
			if (row.isSpeedCurve && (isFirst || isLast))
				x = moved.first;
			if (isFirst == false)
				x = std::max(x, row.points[(size_t)pressed.index - 1].first + 0.02f);
			if (isLast == false)
				x = std::min(x, row.points[(size_t)pressed.index + 1].first - 0.02f);
			if (row.isSpeedCurve && std::fabs(y - 0.5f) < 0.02f)
				y = 0.5f;
			moved = { x, y };
			Invalidate();
			CurvePoints changed = row.points;
			std::function<void(const CurvePoints&)> notify = row.onCurveChanged;
			if (notify)
				notify(changed);
			return;
		}

		default:
			return;
	}
}

/* Keyboard editing of a curve uses the same limits as dragging its points. */
void QuickCut::EditorPropertyList::MoveCurvePoint(int row, int index, float changeX, float changeY)
{
	if (row < 0 || row >= (int)rows.size())
		return;
	PropertyRow& property = rows[(size_t)row];
	if (property.kind != PropertyRowKind::Curve || index < 0 || index >= (int)property.points.size())
		return;

	std::pair<float, float> moved = property.points[(size_t)index];
	float x = std::max(0.0f, std::min(1.0f, moved.first + changeX));
	float y = std::max(0.0f, std::min(1.0f, moved.second + changeY));
	bool isFirst = index == 0;
	bool isLast = index + 1 == (int)property.points.size();
	if (property.isSpeedCurve && (isFirst || isLast))
		x = moved.first;
	if (isFirst == false)
		x = std::max(x, property.points[(size_t)index - 1].first + 0.02f);
	if (isLast == false)
		x = std::min(x, property.points[(size_t)index + 1].first - 0.02f);
	if (property.isSpeedCurve && std::fabs(y - 0.5f) < 0.02f)
		y = 0.5f;
	if (x == moved.first && y == moved.second)
		return;

	property.points[(size_t)index] = { x, y };
	CurvePoints changed = property.points;
	std::function<void(const CurvePoints&)> notify = property.onCurveChanged;
	if (notify)
		notify(changed);
}

bool QuickCut::EditorPropertyList::AddCurvePoint(int row)
{
	if (row < 0 || row >= (int)rows.size())
		return false;
	PropertyRow& property = rows[(size_t)row];
	if (property.kind != PropertyRowKind::Curve || property.points.size() < 2 || property.points.size() >= 16)
		return false;

	int widest = -1;
	float widestGap = 0.0f;
	for (int i = 0; i + 1 < (int)property.points.size(); i++)
	{
		float gap = property.points[(size_t)i + 1].first - property.points[(size_t)i].first;
		if (gap > widestGap)
		{
			widestGap = gap;
			widest = i;
		}
	}
	if (widest < 0 || widestGap < 0.06f)
		return false;

	float x = (property.points[(size_t)widest].first + property.points[(size_t)widest + 1].first) * 0.5f;
	float y = GetCurveValue(property.points, x);
	property.points.insert(property.points.begin() + widest + 1, { x, y });
	focusedIndex = widest + 1;
	CurvePoints changed = property.points;
	std::function<void(const CurvePoints&)> notify = property.onCurveChanged;
	if (notify)
		notify(changed);
	return true;
}

bool QuickCut::EditorPropertyList::RemoveCurvePoint(int row)
{
	if (row < 0 || row >= (int)rows.size())
		return false;
	PropertyRow& property = rows[(size_t)row];
	if (property.kind != PropertyRowKind::Curve || property.points.size() <= 2 || focusedIndex <= 0 || focusedIndex + 1 >= (int)property.points.size())
		return false;

	property.points.erase(property.points.begin() + focusedIndex);
	focusedIndex = std::min(focusedIndex, (int)property.points.size() - 1);
	CurvePoints changed = property.points;
	std::function<void(const CurvePoints&)> notify = property.onCurveChanged;
	if (notify)
		notify(changed);
	return true;
}

/* The star of an animation tile, for keyboards and screen readers. */
bool QuickCut::EditorPropertyList::ToggleFavorite(int row)
{
	if (row < 0 || row >= (int)rows.size())
		return false;
	PropertyRow& property = rows[(size_t)row];
	if (property.kind != PropertyRowKind::Tiles || property.hasFavorites == false || property.onFavoriteChanged == nullptr || focusedIndex < 0 || focusedIndex >= (int)property.tiles.size())
		return false;

	std::wstring name = property.tiles[(size_t)focusedIndex].name;
	bool isFavorite = property.tiles[(size_t)focusedIndex].isFavorite == false;
	std::function<void(int, bool)> notify = property.onFavoriteChanged;
	int index = focusedIndex;
	notify(index, isFavorite);
	if (window != nullptr)
		Accessibility::Announce(window, Tr(isFavorite ? L"Added to the favorites" : L"Removed from the favorites"));
	if (row < (int)rows.size() && rows[(size_t)row].kind == PropertyRowKind::Tiles)
	{
		for (int i = 0; i < (int)rows[(size_t)row].tiles.size(); i++)
		{
			if (rows[(size_t)row].tiles[(size_t)i].name == name)
			{
				focusedIndex = i;
				break;
			}
		}
	}
	Invalidate();
	return true;
}

void QuickCut::EditorPropertyList::OpenValueBox(int row, int index, const Rect& area)
{
	editedRow = row;
	editedNumber = index;
	valueBox->Open(area.Inflate(1.0f, 1.0f), FormatNumber(rows[(size_t)row].numbers[(size_t)index]));
	Invalidate();
}

/* A tile moves while the pointer is above it. */
void QuickCut::EditorPropertyList::UpdateAnimation()
{
	bool isMoving = hot.part == Part::Option && hot.row >= 0 && hot.row < (int)rows.size() && rows[(size_t)hot.row].kind == PropertyRowKind::Tiles;
	if (isMoving == Animator::IsSubscribed(this))
		return;

	if (isMoving)
		Animator::Subscribe(this, [this]() { Invalidate(); });
	else
		Animator::Unsubscribe(this);
}




void QuickCut::EditorPropertyList::PaintKeys(Graphics& graphics, int row, float right, float centerY, Color surface)
{
	const PropertyRow& property = rows[(size_t)row];
	if (property.isAnimatable == false)
		return;

	const Palette& palette = GetPalette();
	auto getColor = [&](bool isUsable, Part part) { return Rendering::Compose(isUsable == false || property.isEnabled == false ? palette.textDisabled : IsHot(row, part) ? palette.textPrimary : palette.textSecondary, surface); };
	Rendering::DrawChevron(graphics, Point(right - keysWidth + 5.0f, centerY), 7.0f, Rendering::ChevronDirection::Left, getColor(property.hasPreviousKey, Part::KeyBefore), 1.3f);
	Rendering::DrawChevron(graphics, Point(right - 4.0f, centerY), 7.0f, Rendering::ChevronDirection::Right, getColor(property.hasNextKey, Part::KeyBehind), 1.3f);

	Color mark = property.keyState == PropertyKeyState::None ? getColor(true, Part::Key) : Rendering::Compose(palette.accentTextPrimary, surface);
	PaintKeyframeMark(graphics, Point(right - keysWidth * 0.5f + 0.5f, centerY), IsHot(row, Part::Key) ? 5.5f : 4.8f, mark, property.keyState == PropertyKeyState::On);
	if (property.isEnabled == false)
		return;

	AddArea(Rect(right - keysWidth * 0.5f - 7.0f, centerY - 10.0f, 15.0f, 20.0f), row, Part::Key);
	if (property.hasPreviousKey)
		AddArea(Rect(right - keysWidth - 2.0f, centerY - 10.0f, 14.0f, 20.0f), row, Part::KeyBefore);
	if (property.hasNextKey)
		AddArea(Rect(right - 11.0f, centerY - 10.0f, 13.0f, 20.0f), row, Part::KeyBehind);
}

/* The value and the two small buttons behind it. */
void QuickCut::EditorPropertyList::PaintNumber(Graphics& graphics, int row, int index, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	const PropertyNumber& number = property.numbers[(size_t)index];
	Rect box(bounds.x, bounds.y, bounds.width - stepWidth - 2.0f, bounds.height);
	Color fill = Rendering::Compose(IsHot(row, Part::Number, index) && property.isEnabled ? palette.controlFillSecondary : palette.controlFillDefault, surface);
	graphics.FillRoundedRectangle(fill, box, 4.0f);
	TextFormat format;
	format.horizontal = TextHorizontalAlignment::Center;
	Font font = Typography::GetFont(TextStyle::Caption);
	float labelWidth = number.label.empty() ? 0.0f : number.label.size() == 1 ? 14.0f : std::ceil(Graphics::MeasureText(number.label, font).width) + 6.0f;
	if (labelWidth > 0.0f)
		graphics.DrawText(number.label, font, Rect(box.x + 6.0f, box.y, labelWidth, box.height), Rendering::Compose(palette.textTertiary, fill), fill);
	graphics.DrawText(FormatNumber(number) + number.unit, font, Rect(box.x + labelWidth, box.y, box.width - labelWidth, box.height), Rendering::Compose(property.isEnabled ? palette.textPrimary : palette.textDisabled, fill), fill, format);
	if (property.isEnabled)
		AddArea(box, row, Part::Number, index);

	for (int i = 0; i < 2; i++)
	{
		Part part = i == 0 ? Part::StepUp : Part::StepDown;
		Rect button(bounds.Right() - stepWidth, bounds.y + i * bounds.height * 0.5f, stepWidth, bounds.height * 0.5f);
		Color color = property.isEnabled == false ? palette.textDisabled : IsHot(row, part, index) ? palette.textPrimary : palette.textSecondary;
		Rendering::DrawChevron(graphics, Point(button.x + button.width * 0.5f, button.y + button.height * 0.5f + (i == 0 ? 1.0f : -1.0f)), 6.0f, i == 0 ? Rendering::ChevronDirection::Up : Rendering::ChevronDirection::Down, Rendering::Compose(color, surface), 1.3f);
		if (property.isEnabled)
			AddArea(button, row, part, index);
	}
}

void QuickCut::EditorPropertyList::PaintHeader(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	float centerY = bounds.y + 19.0f;
	float x = bounds.x;
	if (property.isCheckable)
	{
		Rect box(x, centerY - 8.0f, 16.0f, 16.0f);
		VisualState state = IsHot(row, Part::Check) ? VisualState::PointerOver : VisualState::Rest;
		Rendering::DrawCheckBox(graphics, box, property.isChecked ? 1 : 0, state, property.isEnabled, surface, 1.0f);
		x += 24.0f;
	}

	float right = bounds.Right();
	if (property.isAnimatable)
	{
		PaintKeys(graphics, row, right, centerY, surface);
		right -= keysWidth + 6.0f;
	}
	if (property.onReset)
	{
		bool isUsable = property.isEnabled && (property.isCheckable == false || property.isChecked);
		Color color = isUsable == false ? palette.textDisabled : IsHot(row, Part::Reset) ? palette.textPrimary : palette.textSecondary;
		PaintResetGlyph(graphics, Point(right - 9.0f, centerY), Rendering::Compose(color, surface));
		if (isUsable)
			AddArea(Rect(right - 20.0f, centerY - 11.0f, 22.0f, 22.0f), row, Part::Reset);
		right -= 24.0f;
	}

	Font font = Typography::GetFont(TextStyle::Caption);
	font.bold = true;
	float textWidth = std::min(std::ceil(Graphics::MeasureText(property.name, font).width) + 2.0f, std::max(20.0f, right - x - 18.0f));
	graphics.DrawText(property.name, font, Rect(x, bounds.y, textWidth, 38.0f), Rendering::Compose(property.isEnabled ? palette.textPrimary : palette.textDisabled, surface), surface);
	if (property.isExpandable)
		Rendering::DrawChevron(graphics, Point(x + textWidth + 9.0f, centerY), 7.0f, property.isExpanded ? Rendering::ChevronDirection::Up : Rendering::ChevronDirection::Down, Rendering::Compose(palette.textSecondary, surface), 1.3f);
	if (property.hint.empty() == false)
	{
		TextFormat format;
		format.singleLine = false;
		format.vertical = VerticalAlignment::Top;
		graphics.DrawText(property.hint, Typography::GetFont(TextStyle::Caption), Rect(bounds.x, bounds.y + 34.0f, bounds.width, bounds.height - 34.0f), Rendering::Compose(palette.textTertiary, surface), surface, format);
	}

	if (property.isEnabled == false)
		return;
	if (property.isCheckable)
		AddArea(property.isExpandable ? Rect(bounds.x - 4.0f, centerY - 12.0f, 26.0f, 24.0f) : Rect(bounds.x - 4.0f, centerY - 12.0f, x - bounds.x + textWidth + 8.0f, 24.0f), row, Part::Check);
	if (property.isExpandable)
		AddArea(Rect(x, centerY - 12.0f, textWidth + 20.0f, 24.0f), row, Part::Expand);
}

void QuickCut::EditorPropertyList::PaintSlider(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	const PropertyNumber& number = property.numbers.front();
	float right = bounds.Right();
	float centerY = bounds.y + 29.0f;
	graphics.DrawText(property.name, Typography::GetFont(TextStyle::Caption), Rect(bounds.x, bounds.y + 1.0f, bounds.width, 17.0f), Rendering::Compose(property.isEnabled ? palette.textSecondary : palette.textDisabled, surface), surface);

	if (property.isAnimatable)
	{
		PaintKeys(graphics, row, right, centerY, surface);
		right -= keysWidth + 6.0f;
	}
	Rect box(right - boxWidth - stepWidth, centerY - 11.0f, boxWidth + stepWidth, 22.0f);
	PaintNumber(graphics, row, 0, box, surface);

	Rect track(bounds.x + 7.0f, centerY - 1.5f, std::max(20.0f, box.x - bounds.x - 24.0f), 3.0f);
	float knobX = track.x + track.width * ToPart(property, number.value);
	float zeroX = track.x + track.width * ToPart(property, number.minimum < 0.0f && number.maximum > 0.0f ? number.defaultValue : number.minimum);
	Color accent = property.isEnabled ? palette.accentDefault : Rendering::Compose(palette.accentDisabled, surface);
	if (property.gradient.size() >= 2)
	{
		size_t count = property.gradient.size() - 1;
		for (size_t i = 0; i < count; i++)
			graphics.FillLinearGradient(Rect(track.x + track.width * i / count, track.y, track.width / count + 0.5f, track.height), property.gradient[i], property.gradient[i + 1], false);
	}
	else
	{
		graphics.FillRoundedRectangle(Rendering::Compose(palette.controlStrongFillDefault.WithAlphaFactor(property.isEnabled ? 0.55f : 0.25f), surface), track, 1.5f);
		graphics.FillRoundedRectangle(accent, Rect(std::min(zeroX, knobX), track.y, std::fabs(knobX - zeroX), track.height), 1.5f);
	}
	for (size_t i = 0; i < property.ticks.size(); i++)
		graphics.FillRectangle(Rendering::Compose(palette.textTertiary, surface), Rect(track.x + track.width * i / (property.ticks.size() - 1) - 0.5f, centerY - 5.0f, 1.0f, 10.0f));

	Point center(knobX, centerY);
	bool isHot = property.isEnabled && (IsHot(row, Part::Slider) || (isDragging && pressed.row == row));
	graphics.FillCircle(Rendering::Compose(palette.controlSolidFill, surface), center, 7.0f);
	graphics.DrawCircle(Rendering::Compose(palette.controlStrokeSecondary, surface), center, 7.0f, 1.0f);
	graphics.FillCircle(accent, center, isHot ? 5.0f : 4.0f);
	if (IsFocusVisible() && row == focusedRow)
		graphics.DrawRoundedRectangle(palette.focusStrokeOuter, bounds.Inflate(3.0f, -1.0f), 4.0f, 2.0f);
	if (property.isEnabled)
		AddArea(Rect(track.x - 7.0f, centerY - 10.0f, track.width + 14.0f, 20.0f), row, Part::Slider);
}

void QuickCut::EditorPropertyList::PaintNumbers(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	float centerY = bounds.y + bounds.height * 0.5f;
	float right = bounds.Right();
	if (property.isAnimatable)
	{
		PaintKeys(graphics, row, right, centerY, surface);
		right -= keysWidth + 6.0f;
	}

	float nameWidth = property.name.empty() ? 0.0f : std::min(118.0f, bounds.width * 0.32f);
	graphics.DrawText(property.name, Typography::GetFont(TextStyle::Caption), Rect(bounds.x, bounds.y, nameWidth, bounds.height), Rendering::Compose(property.isEnabled ? palette.textSecondary : palette.textDisabled, surface), surface);
	float room = right - bounds.x - nameWidth - (property.isDialShown ? 34.0f : 0.0f);
	float width = std::min(property.name.empty() ? 170.0f : 88.0f, (room - 6.0f * (property.numbers.size() - 1)) / property.numbers.size());
	float x = bounds.x + nameWidth;
	for (int i = 0; i < (int)property.numbers.size(); i++)
	{
		PaintNumber(graphics, row, i, Rect(x, centerY - 12.0f, width, 24.0f), surface);
		x += width + 6.0f;
	}

	if (property.isDialShown)
	{
		Rect dial(x + 6.0f, centerY - 10.0f, 20.0f, 20.0f);
		Point center(dial.x + 10.0f, dial.y + 10.0f);
		float angle = property.numbers.front().value * 3.14159265f / 180.0f;
		float side = std::cos(angle) * (IsMirrored() ? -1.0f : 1.0f);
		graphics.FillCircle(Rendering::Compose(palette.controlFillDefault, surface), center, 10.0f);
		graphics.DrawCircle(Rendering::Compose(IsHot(row, Part::Dial) ? palette.textSecondary : palette.controlStrongStrokeDefault, surface), center, 10.0f, 1.0f);
		graphics.DrawLine(Rendering::Compose(palette.textPrimary, surface), Point(center.x + side * 4.0f, center.y + std::sin(angle) * 4.0f), Point(center.x + side * 8.5f, center.y + std::sin(angle) * 8.5f), 2.0f, true);
		if (property.isEnabled)
			AddArea(dial.Inflate(3.0f, 3.0f), row, Part::Dial);
	}
}

void QuickCut::EditorPropertyList::PaintChoice(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	Font font = Typography::GetFont(TextStyle::Caption);
	if (property.name.empty() == false)
		graphics.DrawText(property.name, font, Rect(bounds.x, bounds.y + 1.0f, bounds.width, 18.0f), Rendering::Compose(property.isEnabled ? palette.textSecondary : palette.textDisabled, surface), surface);

	Rect box(bounds.x, bounds.Bottom() - 34.0f, bounds.width, 28.0f);
	Color fill = Rendering::Compose(IsHot(row, Part::Option) && property.isEnabled ? palette.controlFillSecondary : palette.controlFillDefault, surface);
	graphics.FillRoundedRectangle(fill, box, 4.0f);
	graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeDefault, surface), box, 4.0f, 1.0f);
	std::wstring text = property.selectedIndex >= 0 && property.selectedIndex < (int)property.options.size() ? property.options[(size_t)property.selectedIndex] : property.text;
	graphics.DrawText(text, font, Rect(box.x + 10.0f, box.y, box.width - 34.0f, box.height), Rendering::Compose(property.isEnabled ? palette.textPrimary : palette.textDisabled, fill), fill);
	Rendering::DrawChevron(graphics, Point(box.Right() - 14.0f, box.y + 14.0f), 8.0f, Rendering::ChevronDirection::Down, Rendering::Compose(property.isEnabled ? palette.textSecondary : palette.textDisabled, fill), 1.3f);
	if (property.isEnabled)
		AddArea(box, row, Part::Option);
}

void QuickCut::EditorPropertyList::PaintTiles(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	int columns = GetTileColumns(property);
	int count = (int)property.tiles.size();
	if (count == 0)
		return;
	float size = GetTileSize(property);
	float step = GetTileStep(property);
	float radius = property.isCompact ? 4.0f : 6.0f;
	float horizontalStep = size + (property.isCompact ? 6.0f : 8.0f);
	TextFormat format;
	format.horizontal = TextHorizontalAlignment::Center;

	/* Only the rows of tiles that can be seen are painted and added to the hit areas. */
	int firstRow = std::max(0, (int)std::ceil((-bounds.y - size - 20.0f) / step));
	int lastRow = std::min((count + columns - 1) / columns - 1, (int)std::floor((this->bounds.height - bounds.y) / step));
	for (int tileRow = firstRow; tileRow <= lastRow; tileRow++)
	{
		int first = tileRow * columns;
		int last = std::min(count, first + columns);
		for (int i = first; i < last; i++)
		{
			Rect area(bounds.x + (i % columns) * horizontalStep, bounds.y + tileRow * step, size, size);

			bool isSelected = i == property.selectedIndex;
		bool isHot = property.isEnabled && IsHot(row, Part::Option, i);
		Color fill = Rendering::Compose(isHot ? palette.controlFillSecondary : palette.controlFillDefault, surface);
		Gdiplus::GraphicsPath path;
		Rendering::CreateRoundedRectanglePath(area, radius, path);
		graphics.FillRoundedRectangle(fill, area, radius);
		graphics.PushClip(path);
		if (property.tiles[(size_t)i].paint)
		{
			/* What's in a tile is a picture: a curve would show the opposite when it's mirrored. */
			float seconds = isHot ? (float)(GetTickCount64() - hoverStart) / 1000.0f : -1.0f;
			graphics.DrawUpright(area, [&]() { property.tiles[(size_t)i].paint(graphics, area, fill, seconds); });
		}
		if (property.isEnabled == false)
			graphics.FillRectangle(surface.WithAlpha(150), area);
		graphics.PopClip();
		if (isSelected)
			graphics.DrawRoundedRectangle(property.isEnabled ? palette.accentDefault : Rendering::Compose(palette.accentDisabled, surface), area.Inflate(-0.5f, -0.5f), radius, 2.0f);
		if (property.isCompact)
		{
			if (property.isEnabled)
				AddArea(area, row, Part::Option, i);
			continue;
		}

		Color text = property.isEnabled == false ? palette.textDisabled : isSelected ? palette.accentTextPrimary : palette.textSecondary;
		graphics.DrawText(property.tiles[(size_t)i].name, Typography::GetFont(TextStyle::Caption), Rect(area.x - 3.0f, area.Bottom() + 1.0f, size + 6.0f, 18.0f), Rendering::Compose(text, surface), surface, format);
		bool isStarHot = property.isEnabled && IsHot(row, Part::Favorite, i);
		if (property.hasFavorites && (property.tiles[(size_t)i].isFavorite || isHot || isStarHot))
		{
			Rect star(area.Right() - 22.0f, area.y + 2.0f, 20.0f, 20.0f);
			Point center(star.x + star.width * 0.5f, star.y + star.height * 0.5f);
			Gdiplus::PointF points[10];
			for (int point = 0; point < 10; point++)
			{
				float angle = (point * 36.0f - 90.0f) * 3.14159265f / 180.0f;
				float radius = point % 2 == 0 ? 6.5f : 2.9f;
				points[point] = Gdiplus::PointF(center.x + std::cos(angle) * radius, center.y + 0.5f + std::sin(angle) * radius);
			}
			Gdiplus::GraphicsPath shape;
			shape.AddPolygon(points, 10);
			graphics.FillCircle(Color::FromArgb(isStarHot ? 200 : 140, 0, 0, 0), center, 10.0f);
			Gdiplus::SolidBrush gold(Gdiplus::Color(255, 255, 200, 40));
			Gdiplus::Pen white(Gdiplus::Color(255, 255, 255, 255), 1.2f);
			if (property.tiles[(size_t)i].isFavorite)
				graphics.Native()->FillPath(&gold, &shape);
			else
				graphics.Native()->DrawPath(&white, &shape);
		}
		if (property.isEnabled)
			AddArea(Rect(area.x, area.y, size, size + 20.0f), row, Part::Option, i);
		if (property.hasFavorites && property.isEnabled)
			AddArea(Rect(area.Right() - 24.0f, area.y, 24.0f, 24.0f), row, Part::Favorite, i);
		}
	}
}

void QuickCut::EditorPropertyList::PaintButtons(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	float nameWidth = property.name.empty() ? 0.0f : std::min(118.0f, bounds.width * 0.32f);
	if (nameWidth > 0.0f)
		graphics.DrawText(property.name, Typography::GetFont(TextStyle::Caption), Rect(bounds.x, bounds.y, nameWidth - 4.0f, bounds.height), Rendering::Compose(property.isEnabled ? palette.textSecondary : palette.textDisabled, surface), surface);

	/* Many buttons get narrower where the panel has no room for them. */
	int count = 0;
	float gaps = 0.0f;
	for (int glyph : property.glyphs)
	{
		count += glyph < 0 ? 0 : 1;
		gaps += glyph < 0 ? 9.0f : 0.0f;
	}
	float buttonWidth = std::min(34.0f, std::floor((bounds.width - nameWidth - gaps) / std::max(1, count)));
	Rect strip(bounds.x + nameWidth, bounds.y + 6.0f, 0.0f, 28.0f);
	for (int glyph : property.glyphs)
		strip.width += glyph < 0 ? 9.0f : buttonWidth;
	Color fill = Rendering::Compose(palette.controlFillDefault, surface);
	graphics.FillRoundedRectangle(fill, strip, 4.0f);
	float x = strip.x;
	for (int i = 0; i < (int)property.glyphs.size(); i++)
	{
		if (property.glyphs[(size_t)i] < 0)
		{
			graphics.FillRectangle(Rendering::Compose(palette.controlStrongStrokeDisabled, fill), Rect(x + 4.0f, strip.y + 6.0f, 1.0f, 16.0f));
			x += 9.0f;
			continue;
		}

		Rect button(x, strip.y, buttonWidth, 28.0f);
		bool isPressed = i < (int)property.toggled.size() && property.toggled[(size_t)i];
		Color background = isPressed ? (property.isEnabled ? palette.accentDefault : Rendering::Compose(palette.accentDisabled, fill)) : IsHot(row, Part::Option, i) ? Rendering::Compose(palette.subtleFillSecondary, fill) : fill;
		if (isPressed || IsHot(row, Part::Option, i))
			graphics.FillRoundedRectangle(background, button.Inflate(-2.0f, -2.0f), 3.0f);
		PaintButtonGlyph(graphics, property.glyphs[(size_t)i], button, isPressed ? palette.textOnAccentPrimary : Rendering::Compose(property.isEnabled ? palette.textPrimary : palette.textDisabled, fill), background);
		if (property.isEnabled)
			AddArea(button, row, Part::Option, i);
		x += buttonWidth;
	}
}

void QuickCut::EditorPropertyList::PaintSwatches(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	float x = bounds.x;
	float centerY = bounds.y + bounds.height * 0.5f;
	if (property.kind == PropertyRowKind::Color)
	{
		graphics.DrawText(property.name, Typography::GetFont(TextStyle::Caption), Rect(x, bounds.y, 84.0f, bounds.height), Rendering::Compose(property.isEnabled ? palette.textSecondary : palette.textDisabled, surface), surface);
		x += 88.0f;
		PaintKeys(graphics, row, bounds.Right(), centerY, surface);
	}

	if (property.hasPicker)
	{
		Rect button(x, centerY - 14.0f, 28.0f, 28.0f);
		Color fill = property.isPicking ? palette.accentDefault : Rendering::Compose(IsHot(row, Part::Picker) ? palette.controlFillSecondary : palette.controlFillDefault, surface);
		graphics.FillRoundedRectangle(fill, button, 4.0f);
		PaintPipette(graphics, Point(button.x + 14.0f, button.y + 14.0f), property.isPicking ? palette.textOnAccentPrimary : Rendering::Compose(property.isEnabled ? palette.textPrimary : palette.textDisabled, fill));
		if (property.isEnabled)
			AddArea(button, row, Part::Picker);
		x += 36.0f;
	}

	if (property.swatches.empty())
		return;

	float step = std::min(32.0f, (bounds.Right() - x) / property.swatches.size());
	float radius = std::min(10.0f, step * 0.5f - 2.5f);
	for (int i = 0; i < (int)property.swatches.size(); i++)
	{
		Point center(x + step * (i + 0.5f), centerY);
		if (i == property.selectedIndex)
		{
			graphics.FillCircle(property.swatches[(size_t)i], center, radius - 2.0f);
			graphics.DrawCircle(Rendering::Compose(palette.textPrimary, surface), center, radius + 0.5f, 1.5f);
		}
		else
			graphics.DrawCircle(property.swatches[(size_t)i], center, IsHot(row, Part::Option, i) ? radius : radius - 1.0f, 3.0f);
		if (property.isEnabled)
			AddArea(Rect(center.x - step * 0.5f, centerY - 16.0f, step, 32.0f), row, Part::Option, i);
	}
}

/* Charts and dials aren't mirrored with the page in languages that are written from right to left: 0 is on the left everywhere. */
float QuickCut::EditorPropertyList::GetChartSide(float part) const
{
	return IsMirrored() ? 1.0f - part : part;
}

void QuickCut::EditorPropertyList::PaintCurve(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	Rect frame(bounds.x, bounds.y, bounds.width, bounds.height - 12.0f);
	Color fill = Rendering::Compose(palette.solidBackgroundBase, surface);
	graphics.FillRoundedRectangle(fill, frame, 4.0f);
	Rect chart = frame.Inflate(-10.0f, -10.0f);
	Color line = Rendering::Compose(palette.controlStrongStrokeDisabled.WithAlphaFactor(0.6f), fill);
	for (int i = 0; i <= 4; i++)
	{
		if (property.isSpeedCurve == false)
			graphics.FillRectangle(line, Rect(chart.x + chart.width * i / 4.0f, chart.y, 1.0f, chart.height));
		if (property.isSpeedCurve == false || i % 2 == 0)
			graphics.FillRectangle(line, Rect(chart.x, chart.y + chart.height * i / 4.0f, chart.width, 1.0f));
	}
	if (property.isSpeedCurve)
	{
		Font font = Typography::GetFont(TextStyle::Caption);
		Color text = Rendering::Compose(palette.textTertiary, fill);
		graphics.DrawText(L"10x", font, Rect(chart.x, chart.y, 40.0f, 16.0f), text, fill);
		graphics.DrawText(L"1x", font, Rect(chart.x, chart.y + chart.height * 0.5f - 17.0f, 40.0f, 16.0f), text, fill);
		graphics.DrawText(L"0.1x", font, Rect(chart.x, chart.Bottom() - 17.0f, 40.0f, 16.0f), text, fill);
	}
	if (property.marker >= 0.0f)
		graphics.FillRectangle(Rendering::Compose(palette.textSecondary, fill), Rect(chart.x + chart.width * GetChartSide(property.marker), chart.y, 1.0f, chart.height));

	std::vector<Point> points;
	int count = std::max(2, (int)(chart.width / 3.0f));
	for (int i = 0; i <= count; i++)
	{
		float x = (float)i / count;
		points.push_back(Point(chart.x + chart.width * GetChartSide(x), chart.y + chart.height * (1.0f - std::max(0.0f, std::min(1.0f, GetCurveValue(property.points, x))))));
	}
	graphics.DrawLines(property.isEnabled ? property.curveColor : Rendering::Compose(palette.textDisabled, fill), points, 1.8f);
	if (property.isEnabled == false)
		return;

	AddArea(chart.Inflate(8.0f, 8.0f), row, Part::CurveArea);
	for (int i = 0; i < (int)property.points.size(); i++)
	{
		Point center(chart.x + chart.width * GetChartSide(property.points[(size_t)i].first), chart.y + chart.height * (1.0f - property.points[(size_t)i].second));
		bool isHot = IsHot(row, Part::CurvePoint, i) || (isDragging && pressed.row == row && pressed.part == Part::CurvePoint && pressed.index == i);
		graphics.FillCircle(property.curveColor, center, isHot ? 6.5f : 5.0f);
		graphics.FillCircle(fill, center, isHot ? 3.5f : 2.5f);
		AddArea(Rect(center.x - 9.0f, center.y - 9.0f, 18.0f, 18.0f), row, Part::CurvePoint, i);
	}
}

/* The bands beside each other, connected by a line, and their frequencies below. */
void QuickCut::EditorPropertyList::PaintEqualizer(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	Font font = Typography::GetFont(TextStyle::Caption);
	Rect frame(bounds.x, bounds.y, bounds.width, bounds.height - 12.0f);
	Color fill = Rendering::Compose(palette.solidBackgroundBase, surface);
	Color line = Rendering::Compose(palette.controlStrongStrokeDisabled.WithAlphaFactor(0.6f), fill);
	graphics.FillRoundedRectangle(fill, frame, 4.0f);
	Rect chart(frame.x + 6.0f, frame.y + 20.0f, frame.width - 12.0f, frame.height - 44.0f);
	graphics.FillRectangle(line, Rect(chart.x, chart.y + chart.height * 0.5f, chart.width, 1.0f));

	TextFormat centered;
	centered.horizontal = TextHorizontalAlignment::Center;
	float step = chart.width / std::max((size_t)1, property.numbers.size());
	Color accent = property.isEnabled ? palette.accentDefault : Rendering::Compose(palette.textDisabled, fill);
	std::vector<Point> points;
	for (int i = 0; i < (int)property.numbers.size(); i++)
	{
		const PropertyNumber& number = property.numbers[(size_t)i];
		float part = (number.value - number.minimum) / std::max(0.001f, number.maximum - number.minimum);
		points.push_back(Point(chart.x + chart.width * GetChartSide((i + 0.5f) / property.numbers.size()), chart.Bottom() - chart.height * part));
	}
	for (int i = 0; i < (int)points.size(); i++)
	{
		const PropertyNumber& number = property.numbers[(size_t)i];
		float middle = chart.y + chart.height * 0.5f;
		graphics.FillRoundedRectangle(line, Rect(points[(size_t)i].x - 1.0f, chart.y, 2.0f, chart.height), 1.0f);
		graphics.FillRoundedRectangle(accent.WithAlphaFactor(0.55f), Rect(points[(size_t)i].x - 1.5f, std::min(middle, points[(size_t)i].y), 3.0f, std::fabs(points[(size_t)i].y - middle)), 1.5f);
		std::wstring label = number.label;
		graphics.DrawText(label, font, Rect(points[(size_t)i].x - step * 0.5f - 4.0f, chart.Bottom() + 6.0f, step + 8.0f, 16.0f), Rendering::Compose(palette.textTertiary, fill), fill, centered);
	}
	if (points.size() > 1)
		graphics.DrawLines(accent.WithAlphaFactor(0.8f), points, 1.4f);
	for (int i = 0; i < (int)points.size(); i++)
	{
		bool isHot = IsHot(row, Part::Band, i) || (isDragging && pressed.row == row && pressed.part == Part::Band && pressed.index == i);
		graphics.FillCircle(accent, points[(size_t)i], isHot ? 6.5f : 5.0f);
		graphics.FillCircle(fill, points[(size_t)i], isHot ? 3.0f : 2.2f);
		if (isHot)
		{
			wchar_t text[16] = {};
			swprintf(text, 16, L"%+.1f", property.numbers[(size_t)i].value);
			graphics.DrawText(text, font, Rect(points[(size_t)i].x - 24.0f, frame.y + 1.0f, 48.0f, 16.0f), Rendering::Compose(palette.textPrimary, fill), fill, centered);
		}
		if (property.isEnabled)
			AddArea(Rect(points[(size_t)i].x - step * 0.5f, chart.y - 8.0f, step, chart.height + 16.0f), row, Part::Band, i);
	}
}

void QuickCut::EditorPropertyList::PaintCommand(Graphics& graphics, int row, const Rect& bounds, Color surface)
{
	const Palette& palette = GetPalette();
	const PropertyRow& property = rows[(size_t)row];
	Font font = Typography::GetFont(TextStyle::Caption);
	float width = std::min(bounds.width, std::ceil(Graphics::MeasureText(property.name, font).width) + 32.0f);
	Rect button(bounds.x, bounds.y + 6.0f, width, 28.0f);
	Color fill = Rendering::Compose(IsHot(row, Part::Command) && property.isEnabled ? palette.controlFillSecondary : palette.controlFillDefault, surface);
	graphics.FillRoundedRectangle(fill, button, 4.0f);
	graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeSecondary, surface), button, 4.0f, 1.0f);
	TextFormat format;
	format.horizontal = TextHorizontalAlignment::Center;
	graphics.DrawText(property.name, font, button, Rendering::Compose(property.isEnabled ? palette.textPrimary : palette.textDisabled, fill), fill, format);
	if (property.isEnabled)
		AddArea(button, row, Part::Command);
	if (property.progress < 0.0f)
		return;

	Rect track(bounds.x, button.Bottom() + 7.0f, bounds.width, 3.0f);
	graphics.FillRoundedRectangle(Rendering::Compose(palette.controlStrongFillDisabled, surface), track, 1.5f);
	graphics.FillRoundedRectangle(palette.accentDefault, Rect(track.x, track.y, track.width * std::min(1.0f, property.progress), track.height), 1.5f);
}

void QuickCut::EditorPropertyList::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color surface = GetParentSurfaceColor();
	Font font = Typography::GetFont(TextStyle::Caption);
	areas.clear();
	graphics.PushClip(GetLocalBounds());
	float y = 6.0f - scrollY;
	for (int i = 0; i < (int)rows.size(); i++)
	{
		const PropertyRow& row = rows[(size_t)i];
		Rect area(12.0f, y, GetRowWidth(), GetRowHeight(row));
		y = area.Bottom();
		if (area.Bottom() < 0.0f || area.y > bounds.height)
			continue;

		Color text = Rendering::Compose(row.isEnabled ? palette.textSecondary : palette.textDisabled, surface);
		TextFormat wrapped;
		wrapped.singleLine = false;
		wrapped.vertical = VerticalAlignment::Top;
		switch (row.kind)
		{
			case PropertyRowKind::Header: PaintHeader(graphics, i, area, surface); break;
			case PropertyRowKind::Slider: PaintSlider(graphics, i, area, surface); break;
			case PropertyRowKind::Numbers: PaintNumbers(graphics, i, area, surface); break;
			case PropertyRowKind::Choice: PaintChoice(graphics, i, area, surface); break;
			case PropertyRowKind::Tiles: PaintTiles(graphics, i, area, surface); break;
			case PropertyRowKind::Buttons: PaintButtons(graphics, i, area, surface); break;
			case PropertyRowKind::Color:
			case PropertyRowKind::Swatches: PaintSwatches(graphics, i, area, surface); break;
			case PropertyRowKind::Curve: PaintCurve(graphics, i, area, surface); break;
			case PropertyRowKind::Equalizer: PaintEqualizer(graphics, i, area, surface); break;
			case PropertyRowKind::Command: PaintCommand(graphics, i, area, surface); break;
			case PropertyRowKind::Divider: graphics.FillRectangle(Rendering::Compose(palette.dividerStroke, surface), Rect(area.x, area.y + 6.0f, area.width, 1.0f)); break;
			case PropertyRowKind::Note: graphics.DrawText(row.hint, font, Rect(area.x, area.y + 2.0f, area.width, area.height), Rendering::Compose(palette.textTertiary, surface), surface, wrapped); break;

			case PropertyRowKind::Text:
				if (row.name.empty() == false)
					graphics.DrawText(row.name, font, Rect(area.x, area.y + 1.0f, area.width, 18.0f), text, surface);
				break;

			case PropertyRowKind::Toggle:
			{
				graphics.DrawText(row.name, font, Rect(area.x, area.y, area.width - 56.0f, 36.0f), text, surface);
				if (row.hint.empty() == false)
					graphics.DrawText(row.hint, font, Rect(area.x, area.y + 30.0f, area.width - 56.0f, area.height - 30.0f), Rendering::Compose(palette.textTertiary, surface), surface, wrapped);
				Rect track(area.Right() - 38.0f, area.y + 9.0f, 36.0f, 18.0f);
				bool isHot = IsHot(i, Part::Check);
				if (row.isChecked)
					graphics.FillRoundedRectangle(row.isEnabled ? palette.accentDefault : Rendering::Compose(palette.accentDisabled, surface), track, 9.0f);
				else
					graphics.DrawRoundedRectangle(Rendering::Compose(row.isEnabled ? palette.controlStrongStrokeDefault : palette.controlStrongStrokeDisabled, surface), track, 9.0f, 1.0f);
				Color knob = row.isChecked ? palette.textOnAccentPrimary : Rendering::Compose(row.isEnabled ? palette.textSecondary : palette.textDisabled, surface);
				graphics.FillCircle(knob, Point(row.isChecked ? track.Right() - 9.0f : track.x + 9.0f, track.y + 9.0f), isHot ? 6.5f : 5.5f);
				if (row.isEnabled)
					AddArea(Rect(area.x, area.y + 4.0f, area.width, 28.0f), i, Part::Check);
				break;
			}

			default: break;
		}
	}
	/* Where the arrow keys are. A slider shows it itself. */
	if (IsFocusVisible() && focusedRow >= 0 && focusedRow < (int)rows.size() && rows[(size_t)focusedRow].kind != PropertyRowKind::Slider)
	{
		Rect mark = GetRowBounds(focusedRow);
		for (const Area& area : areas)
		{
			bool isPart = area.part == Part::Option || area.part == Part::Number || area.part == Part::Band || area.part == Part::Command;
			if (area.row == focusedRow && isPart && area.index == (GetChoiceCount(rows[(size_t)focusedRow]) > 0 ? focusedIndex : 0))
				mark = area.bounds;
		}
		Rendering::DrawFocusVisual(graphics, mark, 4.0f, 1.0f);
	}
	graphics.PopClip();
}

void QuickCut::EditorPropertyList::OnBoundsChanged()
{
	Layout();
}




void QuickCut::EditorPropertyList::OnMouseMove(const MouseEventArgs& e)
{
	if (isDragging)
	{
		DragTo(e.location);
		return;
	}

	Area area = AreaAt(e.location);
	cursor = area.part == Part::Number ? CursorType::IBeam : area.part == Part::None ? CursorType::Arrow : CursorType::Hand;
	if (area.row == hot.row && area.part == hot.part && area.index == hot.index)
		return;

	hot = area;
	hoverStart = GetTickCount64();
	toolTipText.clear();
	if (area.row >= 0)
	{
		const PropertyRow& row = rows[(size_t)area.row];
		switch (area.part)
		{
			case Part::KeyBefore: toolTipText = Tr(L"Previous keyframe"); break;
			case Part::KeyBehind: toolTipText = Tr(L"Next keyframe"); break;
			case Part::Key: toolTipText = row.keyState == PropertyKeyState::On ? Tr(L"Remove the keyframe") : Tr(L"Add a keyframe"); break;
			case Part::Reset: toolTipText = Tr(L"Reset"); break;
			case Part::Picker: toolTipText = Tr(L"Pick a color in the player"); break;
			case Part::Band: toolTipText = row.numbers[(size_t)area.index].label + L": " + FormatNumber(row.numbers[(size_t)area.index]) + L". " + Tr(L"Double-click to reset it."); break;
			case Part::CurveArea: toolTipText = Tr(L"Click to add a point"); break;
			case Part::CurvePoint: toolTipText = Tr(L"Double-click to remove the point"); break;

			case Part::Favorite:
				toolTipText = Tr(row.tiles[(size_t)area.index].isFavorite ? L"Remove from the favorites" : L"Add to the favorites");
				break;

			case Part::Option:
				if (row.kind == PropertyRowKind::Tiles)
					toolTipText = row.tiles[(size_t)area.index].name;
				else if (row.kind == PropertyRowKind::Buttons || row.kind == PropertyRowKind::Swatches)
					toolTipText = area.index < (int)row.options.size() ? row.options[(size_t)area.index] : L"";
				break;

			default: break;
		}
	}
	UpdateAnimation();
	Invalidate();
}

void QuickCut::EditorPropertyList::OnMouseLeave()
{
	hot = Area();
	toolTipText.clear();
	UpdateAnimation();
	Invalidate();
}

bool QuickCut::EditorPropertyList::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1)
		return false;

	pressed = AreaAt(e.location);
	if (pressed.row < 0)
		return true;

	int row = pressed.row;
	PropertyRow& property = rows[(size_t)row];
	focusedRow = row;
	if (onChangeStarted)
		onChangeStarted();

	switch (pressed.part)
	{
		case Part::Slider:
		case Part::Dial:
		case Part::Band:
			isDragging = true;
			dragBounds = pressed.part == Part::Band ? pressed.bounds.Inflate(0.0f, -8.0f) : pressed.bounds;
			if (pressed.part == Part::Slider)
				dragBounds = Rect(pressed.bounds.x + 7.0f, pressed.bounds.y, pressed.bounds.width - 14.0f, pressed.bounds.height);
			DragTo(e.location);
			break;

		case Part::StepUp:
		case Part::StepDown:
		{
			const PropertyNumber& number = property.numbers[(size_t)pressed.index];
			ChangeNumber(row, pressed.index, number.value + (pressed.part == Part::StepUp ? number.step : -number.step));
			break;
		}

		case Part::CurveArea:
		case Part::CurvePoint:
		{
			for (const Area& area : areas)
			{
				if (area.row == row && area.part == Part::CurveArea)
					dragBounds = area.bounds.Inflate(-8.0f, -8.0f);
			}

			if (pressed.part == Part::CurveArea)
			{
				/* A new point on the line, which is dragged right away. */
				float x = GetChartSide(std::max(0.0f, std::min(1.0f, (e.location.x - dragBounds.x) / dragBounds.width)));
				size_t index = 0;
				while (index < property.points.size() && property.points[index].first < x)
					index++;
				bool isTooClose = (index > 0 && x - property.points[index - 1].first < 0.03f) || (index < property.points.size() && property.points[index].first - x < 0.03f);
				if (isTooClose || property.points.size() >= 16)
					break;

				property.points.insert(property.points.begin() + (std::ptrdiff_t)index, { x, GetCurveValue(property.points, x) });
				pressed.part = Part::CurvePoint;
				pressed.index = (int)index;
			}
			isDragging = true;
			DragTo(e.location);
			break;
		}

		default:
			break;
	}

	Invalidate();
	return true;
}

/* The callbacks build the rows again, so they are copied before they're called. */
void QuickCut::EditorPropertyList::OnMouseUp(const MouseEventArgs& e)
{
	Area released = AreaAt(e.location);
	Area start = pressed;
	bool wasDragging = isDragging;
	isDragging = false;
	pressed = Area();
	Invalidate();
	if (wasDragging || start.row < 0 || start.row >= (int)rows.size() || released.row != start.row || released.part != start.part || released.index != start.index)
		return;

	UseArea(start);
}

/* What a click on a part does. */
void QuickCut::EditorPropertyList::UseArea(const Area& start)
{
	PropertyRow row = rows[(size_t)start.row];
	switch (start.part)
	{
		case Part::Check:
			if (row.onChecked)
				row.onChecked(row.isChecked == false);
			break;

		case Part::Expand:
			if (row.onExpanded)
				row.onExpanded();
			break;

		case Part::Reset:
			if (row.onReset)
				row.onReset();
			break;

		case Part::Key:
			if (row.onKeyToggled)
				row.onKeyToggled();
			break;

		case Part::KeyBefore:
		case Part::KeyBehind:
			if (row.onKeyStep)
				row.onKeyStep(start.part == Part::KeyBefore ? -1 : 1);
			break;

		case Part::Number:
			OpenValueBox(start.row, start.index, start.bounds);
			break;

		case Part::Picker:
			if (row.onChosen)
				row.onChosen(-1);
			break;

		case Part::Command:
			if (row.onChosen)
				row.onChosen(0);
			break;

		case Part::Favorite:
			if (row.onFavoriteChanged && start.index >= 0 && start.index < (int)row.tiles.size())
				row.onFavoriteChanged(start.index, row.tiles[(size_t)start.index].isFavorite == false);
			break;

		case Part::Option:
		{
			if (row.onOpened)
			{
				row.onOpened(start.bounds);
				break;
			}
			if (row.kind != PropertyRowKind::Choice)
			{
				if (row.onChosen)
					row.onChosen(start.index);
				break;
			}

			std::vector<MenuItem> items;
			for (int i = 0; i < (int)row.options.size(); i++)
			{
				std::function<void(int)> choose = row.onChosen;
				MenuItem item = MenuItem::Create(row.options[(size_t)i], [choose, i]() { if (choose) choose(i); });
				item.checkable = true;
				item.checked = i == row.selectedIndex;
				items.push_back(item);
			}
			if (items.empty() == false)
				MenuPopup::Open(this, items, LocalToWindow(Point(start.bounds.x, start.bounds.Bottom() + 2.0f)));
			break;
		}

		default:
			break;
	}
}

/* Sliders go back to their default value, points of curves disappear. */
void QuickCut::EditorPropertyList::OnDoubleClick(const MouseEventArgs& e)
{
	Area area = AreaAt(e.location);
	isDragging = false;
	if (area.row < 0)
		return;

	PropertyRow& row = rows[(size_t)area.row];
	if (area.part == Part::Slider)
		ChangeNumber(area.row, 0, row.numbers.front().defaultValue);
	else if (area.part == Part::Band)
		ChangeNumber(area.row, area.index, row.numbers[(size_t)area.index].defaultValue);
	else if (area.part == Part::StepUp || area.part == Part::StepDown)
		OnMouseDown(e);
	else if (area.part == Part::CurvePoint && area.index > 0 && area.index + 1 < (int)row.points.size())
	{
		row.points.erase(row.points.begin() + area.index);
		CurvePoints changed = row.points;
		std::function<void(const CurvePoints&)> notify = row.onCurveChanged;
		if (notify)
			notify(changed);
	}
}

void QuickCut::EditorPropertyList::OnCaptureLost()
{
	isDragging = false;
	pressed = Area();
	Control::OnCaptureLost();
}

bool QuickCut::EditorPropertyList::IsUsable(int row) const
{
	if (row < 0 || row >= (int)rows.size() || rows[(size_t)row].isEnabled == false)
		return false;
	switch (rows[(size_t)row].kind)
	{
		case PropertyRowKind::Header: return rows[(size_t)row].isCheckable || rows[(size_t)row].isExpandable;
		case PropertyRowKind::Color:  // They have a control of their own.
		case PropertyRowKind::Text:
		case PropertyRowKind::Note:
		case PropertyRowKind::Divider: return false;
		default: return true;
	}
}

int QuickCut::EditorPropertyList::GetChoiceCount(const PropertyRow& row) const
{
	switch (row.kind)
	{
		case PropertyRowKind::Tiles: return (int)row.tiles.size();
		case PropertyRowKind::Buttons: return (int)row.glyphs.size();
		case PropertyRowKind::Swatches: return (int)row.swatches.size();
		case PropertyRowKind::Curve: return (int)row.points.size();
		case PropertyRowKind::Numbers:
		case PropertyRowKind::Equalizer: return (int)row.numbers.size();
		default: return 0;
	}
}

std::wstring QuickCut::EditorPropertyList::FormatWithUnit(const PropertyNumber& number)
{
	return FormatNumber(number) + number.unit;
}

/* Glyphs and colors have no name on the screen, a screen reader needs one. */
std::wstring QuickCut::EditorPropertyList::GetChoiceName(const PropertyRow& row, int index) const
{
	if (index < 0 || index >= GetChoiceCount(row))
		return L"";
	if (row.kind == PropertyRowKind::Tiles)
		return row.tiles[(size_t)index].name;
	if (row.kind == PropertyRowKind::Swatches)
		return index < (int)row.options.size() && row.options[(size_t)index].empty() == false ? row.options[(size_t)index] : ColorPicker::FormatColor(row.swatches[(size_t)index], false);
	if (row.kind != PropertyRowKind::Buttons)
	{
		const PropertyNumber& number = row.numbers[(size_t)index];
		return number.label + (number.label.empty() ? L"" : L" ") + FormatWithUnit(number);
	}

	static const wchar_t* const names[(int)ButtonGlyph::Count] =
	{
		L"Align left", L"Center horizontally", L"Align right", L"Align top", L"Center vertically", L"Align bottom",
		L"Bold", L"Italic", L"Underlined", L"Capital letters", L"Small letters", L"Every word with a capital letter",
		L"Align left", L"Center horizontally", L"Align right", L"Align top", L"Center vertically", L"Align bottom",
	};
	int glyph = row.glyphs[(size_t)index];
	return glyph >= 0 && glyph < (int)ButtonGlyph::Count ? Tr(names[glyph]) : L"";
}

/* The arrow keys start at what's chosen. Changes in different rows are undone one by one. */
void QuickCut::EditorPropertyList::FocusRow(int row)
{
	if (row != focusedRow)
	{
		focusedRow = row;
		const PropertyRow& property = rows[(size_t)row];
		focusedIndex = std::max(0, std::min(GetChoiceCount(property) - 1, property.selectedIndex));
		if (onChangeStarted)
			onChangeStarted();
	}
	Rect area = GetRowBounds(row);
	ShowRange(area.y + scrollY, area.Bottom() + scrollY);
	Invalidate();
}

/* Enter, Space, or what a screen reader asks for. */
void QuickCut::EditorPropertyList::UseRow(bool isSpace)
{
	const PropertyRow& row = rows[(size_t)focusedRow];
	Rect bounds = GetRowBounds(focusedRow);
	if (onChangeStarted)
		onChangeStarted();

	Area area;
	area.row = focusedRow;
	area.index = focusedIndex;
	area.bounds = Rect(bounds.x, bounds.Bottom() - 34.0f, bounds.width, 28.0f);
	switch (row.kind)
	{
		case PropertyRowKind::Header: area.part = row.isCheckable && (isSpace || row.isExpandable == false) ? Part::Check : Part::Expand; break;
		case PropertyRowKind::Toggle: area.part = Part::Check; break;
		case PropertyRowKind::Command: area.part = Part::Command; break;
		case PropertyRowKind::Choice:
		case PropertyRowKind::Tiles:
		case PropertyRowKind::Buttons:
		case PropertyRowKind::Swatches: area.part = Part::Option; break;

		default:
			/* A number is typed where it's shown. */
			for (const Area& shown : areas)
			{
				if (shown.row == focusedRow && shown.part == Part::Number && (shown.index == focusedIndex || row.numbers.size() == 1))
				{
					OpenValueBox(focusedRow, shown.index, shown.bounds);
					return;
				}
			}
			return;
	}
	UseArea(area);
}

/* Up and Down go through the rows. Left and Right change a slider, or go to the tile or number beside it, Page Up and Page Down change that one. */
bool QuickCut::EditorPropertyList::OnKeyDown(const KeyEventArgs& e)
{
	if (rows.empty() || e.control || e.alt)
		return false;

	/* Curves, favorites and keyframes have keys of their own while their row has the focus. */
	if (focusedRow >= 0 && focusedRow < (int)rows.size())
	{
		const PropertyRow& focused = rows[(size_t)focusedRow];
		if (focused.kind == PropertyRowKind::Curve && focused.points.empty() == false)
		{
			focusedIndex = std::max(0, std::min((int)focused.points.size() - 1, focusedIndex));
			switch (e.virtualKey)
			{
				case VK_LEFT:
				case VK_RIGHT:
					if (e.shift)
					{
						MoveCurvePoint(focusedRow, focusedIndex, e.virtualKey == VK_LEFT ? -0.02f : 0.02f, 0.0f);
					}
					else
					{
						int next = focusedIndex + (e.virtualKey == VK_LEFT ? -1 : 1);
						if (next >= 0 && next < (int)focused.points.size())
						{
							focusedIndex = next;
							Invalidate();
						}
					}
					return true;

				case VK_UP:
				case VK_DOWN:
				{
					float step = e.shift ? 0.1f : 0.02f;
					MoveCurvePoint(focusedRow, focusedIndex, 0.0f, e.virtualKey == VK_UP ? step : -step);
					return true;
				}

				case VK_HOME:
				case VK_END:
					focusedIndex = e.virtualKey == VK_HOME ? 0 : (int)focused.points.size() - 1;
					Invalidate();
					return true;

				case VK_RETURN:
				case VK_SPACE:
					AddCurvePoint(focusedRow);
					return true;

				case VK_DELETE:
					RemoveCurvePoint(focusedRow);
					return true;

				default:
					break;
			}
		}
		if (e.virtualKey == 'F' && e.shift == false && focused.kind == PropertyRowKind::Tiles && focused.hasFavorites)
		{
			ToggleFavorite(focusedRow);
			return true;
		}
		if (e.virtualKey == 'K' && e.shift == false && focused.isAnimatable && focused.onKeyToggled)
		{
			std::function<void()> notify = focused.onKeyToggled;
			notify();
			return true;
		}
		if ((e.virtualKey == VK_OEM_4 || e.virtualKey == VK_OEM_6) && focused.isAnimatable && focused.onKeyStep)
		{
			std::function<void(int)> notify = focused.onKeyStep;
			notify(e.virtualKey == VK_OEM_4 ? -1 : 1);
			return true;
		}
	}

	switch (e.virtualKey)
	{
		case VK_UP:
		case VK_DOWN:
		{
			int step = e.virtualKey == VK_UP ? -1 : 1;
			int target = focusedRow < 0 ? (step > 0 ? 0 : (int)rows.size() - 1) : focusedRow + step;
			while (target >= 0 && target < (int)rows.size() && IsUsable(target) == false)
				target += step;
			if (IsUsable(target))
				FocusRow(target);
			return true;
		}

		case VK_LEFT:
		case VK_RIGHT:
		case VK_PRIOR:
		case VK_NEXT:
		{
			if (IsUsable(focusedRow) == false)
				return false;

			const PropertyRow& row = rows[(size_t)focusedRow];
			bool isBack = e.virtualKey == VK_LEFT || e.virtualKey == VK_NEXT;
			bool isPage = e.virtualKey == VK_PRIOR || e.virtualKey == VK_NEXT;
			int count = GetChoiceCount(row);
			if (row.kind == PropertyRowKind::Slider || row.numbers.size() == 1 || (isPage && row.numbers.empty() == false))
			{
				int index = row.kind == PropertyRowKind::Slider ? 0 : std::min(focusedIndex, (int)row.numbers.size() - 1);
				const PropertyNumber& number = row.numbers[(size_t)index];
				float step = number.step * (isPage && row.kind == PropertyRowKind::Slider ? 10.0f : 1.0f);
				ChangeNumber(focusedRow, index, number.value + (isBack ? -step : step));
				return true;
			}
			if (count == 0 || isPage)
				return false;

			int target = focusedIndex + (isBack ? -1 : 1);
			while (target >= 0 && target < count && row.kind == PropertyRowKind::Buttons && row.glyphs[(size_t)target] < 0)
				target += isBack ? -1 : 1;
			if (target >= 0 && target < count)
				focusedIndex = target;
			Invalidate();
			return true;
		}

		case VK_RETURN:
		case VK_SPACE:
			if (IsUsable(focusedRow) == false)
				return false;
			UseRow(e.virtualKey == VK_SPACE);
			return true;

		default:
			return false;
	}
}

void QuickCut::EditorPropertyList::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::List;
	element.name = accessibleName.empty() ? Tr(L"Settings") : accessibleName;
}

int QuickCut::EditorPropertyList::GetAccessiblePartCount() const
{
	return (int)rows.size();
}

void QuickCut::EditorPropertyList::DescribePart(int part, AccessibleElement& element) const
{
	const PropertyRow& row = rows[(size_t)part];
	if (row.kind == PropertyRowKind::Divider || row.kind == PropertyRowKind::Color || row.kind == PropertyRowKind::Text)
		return;

	int index = part == focusedRow ? focusedIndex : row.selectedIndex;
	element.role = AccessibleRole::Button;
	element.name = row.accessibleName.empty() ? row.name : row.accessibleName;
	element.help = row.hint;
	element.isEnabled = row.isEnabled;
	element.bounds = GetRowBounds(part);
	switch (row.kind)
	{
		case PropertyRowKind::Header:
			if (row.isCheckable)
			{
				element.role = AccessibleRole::CheckBox;
				element.checkState = row.isChecked ? 1 : 0;
			}
			else if (row.isExpandable == false)
				element.role = AccessibleRole::Text;
			if (row.isExpandable)
				element.expandState = row.isExpanded ? 1 : 0;
			break;

		case PropertyRowKind::Toggle:
			element.role = AccessibleRole::CheckBox;
			element.checkState = row.isChecked ? 1 : 0;
			break;

		case PropertyRowKind::Slider:
		case PropertyRowKind::Numbers:
		case PropertyRowKind::Equalizer:
		{
			if (row.numbers.empty())
				break;
			int chosen = row.kind == PropertyRowKind::Slider ? 0 : std::max(0, std::min((int)row.numbers.size() - 1, index));
			const PropertyNumber& number = row.numbers[(size_t)chosen];
			element.role = AccessibleRole::Slider;
			if (row.kind == PropertyRowKind::Equalizer)
			{
				if (element.name.empty())
					element.name = Tr(L"Equalizer");
				element.name += L" " + number.label + L" Hz";
			}
			else if (number.label.empty() == false)
				element.name = element.name.empty() ? number.label : element.name + L" " + number.label;
			element.value = FormatWithUnit(number);
			element.hasNumber = true;
			element.number = number.value;
			element.minimum = number.minimum;
			element.maximum = number.maximum;
			element.step = number.step;
			if (row.keyState != PropertyKeyState::None)
				element.help = Tr(row.keyState == PropertyKeyState::On ? L"There's a keyframe here" : L"With keyframes");
			break;
		}

		case PropertyRowKind::Choice:
			element.role = AccessibleRole::ComboBox;
			element.value = row.selectedIndex >= 0 && row.selectedIndex < (int)row.options.size() ? row.options[(size_t)row.selectedIndex] : row.text;
			element.expandState = 0;
			break;

		case PropertyRowKind::Tiles:
		case PropertyRowKind::Buttons:
		case PropertyRowKind::Swatches:
		{
			/* A row of buttons has no chosen item, so it names the first button or the one that's pressed. */
			if (row.kind == PropertyRowKind::Buttons && (index < 0 || index >= (int)row.glyphs.size() || row.glyphs[(size_t)index] < 0))
			{
				index = -1;
				for (int i = 0; i < (int)row.toggled.size() && i < (int)row.glyphs.size(); i++)
				{
					if (row.toggled[(size_t)i] && row.glyphs[(size_t)i] >= 0)
					{
						index = i;
						break;
					}
				}
				for (int i = 0; index < 0 && i < (int)row.glyphs.size(); i++)
				{
					if (row.glyphs[(size_t)i] >= 0)
						index = i;
				}
			}
			std::wstring choice = GetChoiceName(row, index);
			bool isPressed = row.kind == PropertyRowKind::Buttons && index >= 0 && index < (int)row.toggled.size() && row.toggled[(size_t)index];
			element.role = AccessibleRole::ListItem;
			element.name += (element.name.empty() || choice.empty() ? L"" : L": ") + choice;
			element.canClick = true;
			element.selectState = isPressed || (index >= 0 && index == row.selectedIndex) ? 1 : 0;
			element.position = index >= 0 ? index + 1 : 0;
			element.count = GetChoiceCount(row);
			if (row.kind == PropertyRowKind::Tiles && row.hasFavorites && index >= 0 && index < (int)row.tiles.size())
			{
				std::wstring favorite = Tr(row.tiles[(size_t)index].isFavorite ? L"Remove from the favorites" : L"Add to the favorites");
				element.help = element.help.empty() ? favorite : element.help + L". " + favorite;
				element.keys = L"F";
			}
			break;
		}

		case PropertyRowKind::Curve:
		{
			if (row.points.empty())
				break;
			int chosen = std::max(0, std::min((int)row.points.size() - 1, index));
			element.role = AccessibleRole::Slider;
			element.name = (element.name.empty() ? Tr(L"Curve") : element.name) + L" " + std::to_wstring(chosen + 1);
			element.value = std::to_wstring((int)std::lround(row.points[(size_t)chosen].first * 100.0f)) + L"%, " + std::to_wstring((int)std::lround(row.points[(size_t)chosen].second * 100.0f)) + L"%";
			element.hasNumber = true;
			element.number = row.points[(size_t)chosen].second;
			element.minimum = 0.0;
			element.maximum = 1.0;
			element.step = 0.02;
			element.help = Tr(L"Arrow keys choose a point. Up and Down change it. Enter adds a point, Delete removes it.");
			break;
		}

		case PropertyRowKind::Command:
			element.canClick = true;
			if (row.progress >= 0.0f)
				element.value = std::to_wstring((int)std::lround(row.progress * 100.0f)) + L" %";
			break;

		case PropertyRowKind::Note:
			element.role = AccessibleRole::Text;
			element.name = row.hint;
			element.help.clear();
			break;

		default: break;
	}
	if (row.isAnimatable && row.onKeyToggled)
	{
		element.keys = L"K";
		std::wstring keyHelp = Tr(L"K adds or removes a keyframe. [ and ] go to the keyframe before or behind.");
		element.help = element.help.empty() ? keyHelp : element.help + L". " + keyHelp;
	}
}

int QuickCut::EditorPropertyList::GetActivePart() const
{
	return focusedRow;
}

void QuickCut::EditorPropertyList::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (part < 0 || part >= (int)rows.size())
		return;
	if (action == AccessibleAction::ScrollTo)
	{
		FocusRow(part);
		return;
	}
	if (IsUsable(part) == false)
	{
		Rect area = GetRowBounds(part);
		ShowRange(area.y + scrollY, area.Bottom() + scrollY);
		return;
	}

	FocusRow(part);
	if (rows[(size_t)part].kind == PropertyRowKind::Curve)
	{
		if (action == AccessibleAction::SetNumber && rows[(size_t)part].points.empty() == false)
		{
			focusedIndex = std::max(0, std::min((int)rows[(size_t)part].points.size() - 1, focusedIndex));
			float current = rows[(size_t)part].points[(size_t)focusedIndex].second;
			MoveCurvePoint(part, focusedIndex, 0.0f, (float)number - current);
		}
		return;
	}
	if (action == AccessibleAction::SetNumber)
		ChangeNumber(part, std::min(focusedIndex, (int)rows[(size_t)part].numbers.size() - 1), (float)number);
	else if (action != AccessibleAction::Select)
		UseRow(action == AccessibleAction::Toggle);
}
