#include "Editor.h"
#include "EditorParts.h"

#include <algorithm>






/* What's known about the project or a file, and its name in the title bar. */
namespace QuickCut
{
	using namespace LightWinUI3;
	using namespace EditorParts;

	EditorDetailsPanel::EditorDetailsPanel()
	{
		this->showsHover = false;
		this->scrollBar = this->Add(std::make_unique<ScrollBar>());
		this->scrollBar->focusable = false;
		this->scrollBar->visible = false;
		this->scrollBar->onValueChanged = [this]()
		{
			this->scrollY = (float)this->scrollBar->GetValue();
			this->Invalidate();
		};
	}

	void EditorDetailsPanel::SetProjectName(const std::wstring& value)
	{
		if (this->projectName == value)
			return;

		this->projectName = value;
		this->Invalidate();
	}

	void EditorDetailsPanel::SetProjectPath(const std::wstring& value)
	{
		this->projectPath = value;
		this->Invalidate();
	}

	void EditorDetailsPanel::SetDuration(double seconds)
	{
		std::wstring text = GetMediaDurationLabel(seconds);
		if (this->duration == text)
			return;

		this->duration = text;
		this->Invalidate();
	}

	void EditorDetailsPanel::SetColorSpace(const std::wstring& value)
	{
		if (this->colorSpace == value)
			return;

		this->colorSpace = value;
		this->Invalidate();
	}

	void EditorDetailsPanel::SetTimelineFormat(const std::wstring& aspectRatio, const std::wstring& resolution, const std::wstring& frameRate)
	{
		if (this->aspectRatio == aspectRatio && this->resolution == resolution && this->frameRate == frameRate)
			return;

		this->aspectRatio = aspectRatio;
		this->resolution = resolution;
		this->frameRate = frameRate;
		this->Invalidate();
	}

	void EditorDetailsPanel::SetAccelerationText(const std::wstring& value)
	{
		if (this->accelerationText == value)
			return;

		this->accelerationText = value;
		this->Invalidate();
	}

	std::vector<EditorDetailsPanel::DetailRow> EditorDetailsPanel::GetRows() const
	{
		return
		{
			{ Tr(L"Name"), this->projectName },
			{ Tr(L"Path"), this->projectPath },
			{ Tr(L"Imported media"), Tr(L"Keep in the original place") },
			{ L"", L"" },
			{ Tr(L"Duration"), this->duration },
			{ Tr(L"Aspect ratio"), this->aspectRatio },
			{ Tr(L"Resolution"), this->resolution },
			{ Tr(L"Frame rate"), this->frameRate },
			{ Tr(L"Color space"), this->colorSpace },
			{ Tr(L"Acceleration"), this->accelerationText },
		};
	}

	/* Two columns, and every row is as tall as its texts need at this width. Returns the height of all rows, without a graphics object nothing is painted. */
	float EditorDetailsPanel::LayOutRows(Graphics* graphics, float top) const
	{
		const Palette& palette = this->GetPalette();
		const float side = 12.0f;
		const float columnGap = 12.0f;
		const float rowGap = 10.0f;
		Color fill = this->surfaceColor.IsEmpty() ? this->GetParentSurfaceColor() : this->surfaceColor;
		Font font = Typography::GetFont(TextStyle::Caption);
		float contentWidth = std::max(80.0f, this->bounds.width - side * 2.0f - 4.0f);
		float longestWord = 0.0f; // The labels only wrap between words.
		for (const DetailRow& row : this->GetRows())
		{
			std::wistringstream words(row.label);
			std::wstring word;
			while (words >> word)
				longestWord = std::max(longestWord, Graphics::MeasureText(word, font).width);
		}
		float labelWidth = std::round(std::min(contentWidth * 0.6f, std::max(longestWord + 6.0f, std::min(160.0f, contentWidth * 0.44f))));
		float valueX = side + labelWidth + columnGap;
		float valueWidth = std::max(20.0f, contentWidth - labelWidth - columnGap);

		TextFormat format;
		format.vertical = VerticalAlignment::Top;
		format.singleLine = false;
		format.ellipsis = false;

		float y = top;
		for (const DetailRow& row : this->GetRows())
		{
			if (row.label.empty())
			{
				if (graphics != nullptr)
					graphics->FillRectangle(Rendering::Compose(palette.dividerStroke, fill), Rect(side, y, std::max(0.0f, this->bounds.width - side * 2.0f), 1.0f));
				y += 1.0f + rowGap;
				continue;
			}

			/* A little more room than measured, so rounding never moves the last word into a line that isn't there. */
			float height = std::max(Graphics::MeasureWrappedText(row.label, font, labelWidth - 2.0f).height, Graphics::MeasureWrappedText(row.value, font, valueWidth - 2.0f).height);
			if (graphics != nullptr)
			{
				graphics->DrawText(row.label, font, Rect(side, y, labelWidth, height + 4.0f), Rendering::Compose(palette.textSecondary, fill), fill, format);
				graphics->DrawText(row.value, font, Rect(valueX, y, valueWidth, height + 4.0f), Rendering::Compose(palette.textPrimary, fill), fill, format);
			}
			y += height + rowGap;
		}

		return y - top;
	}

	float EditorDetailsPanel::GetViewHeight() const
	{
		return std::max(1.0f, this->bounds.height - headerHeight - footerHeight);
	}

	void EditorDetailsPanel::SetScroll(float value)
	{
		float maximum = std::max(0.0f, this->LayOutRows(nullptr, 0.0f) - this->GetViewHeight());
		this->scrollY = std::max(0.0f, std::min(maximum, value));
		this->Invalidate();
	}

	bool EditorDetailsPanel::OnMouseWheel(const MouseEventArgs& e)
	{
		float previous = this->scrollY;
		this->SetScroll(this->scrollY - (e.wheelDelta > 0 ? 48.0f : -48.0f));
		return this->scrollY != previous;
	}

	/* The heading and the edit button stay where they are, the rows between them scroll when they don't fit. */
	void EditorDetailsPanel::OnPaint(Graphics& graphics)
	{
		const Palette& palette = this->GetPalette();
		Rect bounds(0.0f, 0.0f, this->bounds.width, this->bounds.height);
		Color fill = Rendering::Compose(palette.solidBackgroundTertiary, this->GetParentSurfaceColor());
		this->surfaceColor = fill;
		graphics.FillRoundedRectangle(fill, bounds, 6.0f);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.dividerStroke, fill), bounds, 6.0f, 1.0f);

		TextFormat headerFormat;
		headerFormat.vertical = VerticalAlignment::Center;
		headerFormat.singleLine = true;
		graphics.DrawText(Tr(L"Details"), Typography::GetFont(TextStyle::BodyStrong), Rect(12.0f, 8.0f, std::max(0.0f, this->bounds.width - 24.0f), 28.0f), Rendering::Compose(palette.accentTextPrimary, fill), fill, headerFormat);


		float rowsHeight = this->LayOutRows(nullptr, 0.0f);
		float viewHeight = this->GetViewHeight();
		float maximum = std::max(0.0f, rowsHeight - viewHeight);
		this->scrollY = std::min(this->scrollY, maximum);

		graphics.PushClip(Rect(0.0f, headerHeight, this->bounds.width, viewHeight));
		this->LayOutRows(&graphics, headerHeight - this->scrollY);
		graphics.PopClip();


		this->scrollBar->visible = maximum > 0.5f;
		if (this->scrollBar->visible == false)
			return;

		graphics.FillRectangle(Rendering::Compose(palette.dividerStroke, fill), Rect(1.0f, headerHeight + viewHeight, std::max(0.0f, this->bounds.width - 2.0f), 1.0f));
		std::function<void()> handler = std::move(this->scrollBar->onValueChanged);
		this->scrollBar->onValueChanged = nullptr;
		this->scrollBar->SetBounds(this->bounds.width - 16.0f, headerHeight, 16.0f, viewHeight);
		this->scrollBar->SetState(0, (int)std::ceil(rowsHeight), (int)viewHeight, (int)std::lround(this->scrollY));
		this->scrollBar->onValueChanged = std::move(handler);
	}




	EditorProjectTitle::EditorProjectTitle()
	{
		this->cursor = CursorType::IBeam;
		this->maxLength = 80;
	}

	void EditorProjectTitle::SetProjectName(const std::wstring& value)
	{
		this->committedText = value;
		this->isEditing = false;
		TextBox::SetText(value);
		this->Invalidate();
	}

	const std::wstring& EditorProjectTitle::GetProjectName() const
	{
		return this->committedText;
	}

	bool EditorProjectTitle::IsEditing() const
	{
		return this->isEditing;
	}

	void EditorProjectTitle::BeginEditing()
	{
		if (this->isEditing)
			return;

		this->isEditing = true;
		this->toolTipText.clear();
		if (this->onEditingChanged)
			this->onEditingChanged();
		if (this->window != nullptr)
			this->window->HideToolTip();
		TextBox::SetText(this->committedText);
		this->SelectAll();
		if (this->window != nullptr)
			this->window->SetFocusControl(this, false);
		this->Invalidate();
	}

	void EditorProjectTitle::CancelEditing()
	{
		this->FinishEditing(false);
		if (this->window != nullptr)
			this->window->SetFocusControl(nullptr, false);
	}

	void EditorProjectTitle::FinishEditing(bool commit)
	{
		if (this->isEditing == false)
			return;

		this->isEditing = false;
		if (commit)
		{
			std::wstring value = this->GetText();
			size_t first = value.find_first_not_of(L" \t\r\n");
			size_t last = value.find_last_not_of(L" \t\r\n");
			if (first == std::wstring::npos)
				value = this->committedText;
			else
				value = value.substr(first, last - first + 1);

			this->committedText = value;
			TextBox::SetText(value);
			if (this->onNameCommitted)
				this->onNameCommitted(value);
		}
		else
			TextBox::SetText(this->committedText);

		this->toolTipText = Tr(L"Click to rename the project");
		if (this->onEditingChanged)
			this->onEditingChanged();
		this->Invalidate();
	}

	void EditorSaveIcon::OnPaint(Graphics& graphics)
	{
		const Palette& palette = this->GetPalette();
		Color color = Rendering::Compose(this->isProblem ? palette.critical : palette.textSecondary, this->GetParentSurfaceColor());
		Point center(this->bounds.width * 0.5f, this->bounds.height * 0.5f);
		if (this->isProblem == false)
		{
			PaintEditorGlyph(graphics, EditorGlyph::Saved, center, 14.0f, color, 1.4f);
			return;
		}

		graphics.DrawCircle(color, center, 7.0f, 1.4f);
		graphics.DrawLine(color, Point(center.x, center.y - 3.5f), Point(center.x, center.y + 1.0f), 1.6f, true);
		graphics.FillCircle(color, Point(center.x, center.y + 3.6f), 1.0f);
	}

	void EditorProjectTitle::OnPaint(Graphics& graphics)
	{
		if (this->isEditing)
		{
			TextBox::OnPaint(graphics);
			return;
		}

		const Palette& palette = this->GetPalette();
		Color surface = this->GetParentSurfaceColor();
		Rect bounds(0.0f, 0.0f, this->bounds.width, this->bounds.height);
		if (this->isHovered)
			graphics.FillRoundedRectangle(palette.subtleFillSecondary, bounds, 4.0f);

		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		format.vertical = VerticalAlignment::Center;
		format.singleLine = true;
		format.ellipsis = true;
		graphics.DrawText(this->committedText, Typography::GetFont(TextStyle::BodyStrong), bounds, Rendering::Compose(palette.textPrimary, surface), surface, format);
	}

	bool EditorProjectTitle::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return false;

		if (this->isEditing == false)
		{
			this->BeginEditing();
			return true;
		}

		return TextBox::OnMouseDown(e);
	}

	bool EditorProjectTitle::OnKeyDown(const KeyEventArgs& e)
	{
		if (this->isEditing)
		{
			if (e.virtualKey == VK_RETURN)
			{
				this->FinishEditing(true);
				if (this->window != nullptr)
					this->window->SetFocusControl(nullptr, false);
				return true;
			}

			if (e.virtualKey == VK_ESCAPE)
			{
				this->FinishEditing(false);
				if (this->window != nullptr)
					this->window->SetFocusControl(nullptr, false);
				return true;
			}
		}

		return TextBox::OnKeyDown(e);
	}

	void EditorProjectTitle::OnFocusChanged(bool focused)
	{
		if (focused == false && this->isEditing)
			this->FinishEditing(true);

		TextBox::OnFocusChanged(focused);
	}
}

void QuickCut::EditorDetailsPanel::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Text;
	for (const DetailRow& row : GetRows())
	{
		if (row.label.empty() == false)
			element.name += (element.name.empty() ? L"" : L"\n") + row.label + L" " + row.value;
	}
}

void QuickCut::EditorProjectTitle::Describe(AccessibleElement& element) const
{
	TextBox::Describe(element);
	element.name = Tr(L"Name");
	element.value = isEditing ? GetText() : committedText;
}
