#include "Editor.h"
#include "EditorParts.h"

#include <algorithm>






/* The buttons, the tabs and the panels the editor is made of. */
namespace QuickCut
{
	using namespace LightWinUI3;
	using namespace EditorParts;

	/* Paints an abstract video still (two-tone sky, sun and mountain ridges) clipped to rounded corners. */
	void PaintMiniScene(Graphics& graphics, const Rect& bounds, int seed, int frame, float radius)
	{
		if (bounds.width <= 1.0f || bounds.height <= 1.0f)
			return;

		Gdiplus::GraphicsPath path;
		Rendering::CreateRoundedRectanglePath(bounds, radius, path);
		graphics.PushClip(path);

		double hue = std::fmod(seed * 53.0 + frame * 5.0 + 200.0, 360.0);
		Color skyTop = HsvColor{ hue, 0.55, 0.62 }.ToColor(255);
		Color skyBottom = HsvColor{ std::fmod(hue + 40.0, 360.0), 0.70, 0.24 }.ToColor(255);
		graphics.FillLinearGradient(bounds, skyTop, skyBottom, true);

		float sunX = bounds.x + bounds.width * (0.18f + 0.05f * (float)((seed + frame) % 5));
		float sunY = bounds.y + bounds.height * 0.32f;
		float sunRadius = bounds.height * 0.15f;
		Color sunColor = HsvColor{ std::fmod(hue + 180.0, 360.0), 0.35, 0.95 }.ToColor(235);
		graphics.FillCircle(sunColor, Point(sunX, sunY), sunRadius);

		Color ridgeBack = HsvColor{ std::fmod(hue + 25.0, 360.0), 0.60, 0.32 }.ToColor(255);
		Color ridgeFront = HsvColor{ std::fmod(hue + 15.0, 360.0), 0.65, 0.16 }.ToColor(255);
		float baseY = bounds.Bottom();
		float shift = (float)((seed * 7 + frame * 11) % 17) / 17.0f * 0.18f;
		float peak1 = bounds.x + bounds.width * (0.22f + shift);
		float peak2 = bounds.x + bounds.width * (0.62f + shift * 0.7f);

		graphics.FillPolygon(ridgeBack, { Point(bounds.x - 2.0f, baseY), Point(peak1, bounds.y + bounds.height * 0.46f), Point(peak1 + bounds.width * 0.46f, baseY) });
		graphics.FillPolygon(ridgeBack, { Point(peak1 + bounds.width * 0.10f, baseY), Point(peak2, bounds.y + bounds.height * 0.38f), Point(bounds.Right() + 2.0f, baseY) });
		graphics.FillPolygon(ridgeFront, { Point(bounds.x - 2.0f, baseY), Point(bounds.x + bounds.width * 0.55f, bounds.y + bounds.height * 0.60f), Point(bounds.Right() + 2.0f, baseY) });

		graphics.PopClip();
	}

	std::wstring FormatTimecode(double seconds, int framesPerSecond)
	{
		if (seconds < 0.0)
			seconds = 0.0;

		long long totalFrames = (long long)std::llround(seconds * framesPerSecond);
		int frames = (int)(totalFrames % framesPerSecond);
		long long totalSeconds = totalFrames / framesPerSecond;
		int sec = (int)(totalSeconds % 60);
		int min = (int)((totalSeconds / 60) % 60);
		int hours = (int)(totalSeconds / 3600);

		wchar_t buffer[32] = {};
		swprintf_s(buffer, L"%02d:%02d:%02d:%02d", hours, min, sec, frames);
		return buffer;
	}

	EditorIconButton::EditorIconButton(EditorGlyph glyph, float glyphSize) : glyph(glyph), glyphSize(glyphSize)
	{
		this->focusable = true;
		this->cursor = CursorType::Hand;
	}

	void EditorIconButton::SetGlyph(EditorGlyph value)
	{
		if (this->glyph == value)
			return;

		this->glyph = value;
		this->Invalidate();
	}

	EditorGlyph EditorIconButton::GetGlyph() const
	{
		return this->glyph;
	}

	void EditorIconButton::SetChecked(bool value)
	{
		if (this->isChecked == value)
			return;

		this->isChecked = value;
		this->Invalidate();
	}

	bool EditorIconButton::IsChecked() const
	{
		return this->isChecked;
	}

	void EditorIconButton::OnPaint(Graphics& graphics)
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
		Color background = Rendering::Compose(fill, this->GetParentSurfaceColor());
		Color color = isEnabled == false ? palette.textDisabled : this->isChecked ? palette.accentTextPrimary : palette.textPrimary;
		PaintEditorGlyph(graphics, this->glyph, Point(bounds.width * 0.5f, bounds.height * 0.5f), this->glyphSize, Rendering::Compose(color, background), 1.5f);

		if (this->IsFocusVisible())
			Rendering::DrawFocusVisual(graphics, bounds, radius, 1.0f);
	}

	bool EditorIconButton::OnKeyDown(const KeyEventArgs& e)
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

	bool EditorIconButton::OnKeyUp(const KeyEventArgs& e)
	{
		if (e.virtualKey == VK_SPACE && this->GetCurrentState() == VisualState::Pressed)
		{
			this->SetPressed(false);
			this->PerformClick();
			return true;
		}

		return false;
	}

	void EditorIconButton::OnMouseUp(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return;

		bool wasPressed = this->isPressed;
		this->SetPressed(false);
		if (wasPressed && Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height).Contains(e.location))
			this->OnClick(e);
	}




	EditorCommandButton::EditorCommandButton(const std::wstring& text, EditorGlyph glyph, EditorButtonStyle style) : text(text), glyph(glyph), style(style)
	{
		this->focusable = true;
		this->cursor = CursorType::Hand;
	}

	void EditorCommandButton::SetText(const std::wstring& value)
	{
		if (this->text == value)
			return;

		this->text = value;
		this->Invalidate();
	}

	const std::wstring& EditorCommandButton::GetText() const
	{
		return this->text;
	}

	/* Without its text the button is as wide as it's tall, for places where the text doesn't fit. */
	void EditorCommandButton::SetIconOnly(bool value)
	{
		if (this->isIconOnly == value)
			return;

		this->isIconOnly = value;
		this->Invalidate();
	}

	/* As wide as the content needs with this much room on both sides of it. */
	float EditorCommandButton::GetPreferredWidth(float sidePadding) const
	{
		float textWidth = Graphics::MeasureText(this->text, Typography::GetFont(TextStyle::Caption)).width;
		return std::ceil(textWidth) + (this->glyph == EditorGlyph::None ? 0.0f : 20.0f) + sidePadding * 2.0f;
	}

	void EditorCommandButton::OnPaint(Graphics& graphics)
	{
		const Palette& palette = this->GetPalette();
		bool isEnabled = this->IsEffectivelyEnabled();
		VisualState state = this->GetCurrentState();
		Rect bounds(0.0f, 0.0f, this->bounds.width, this->bounds.height);
		float radius = Rendering::controlCornerRadius;

		Color fill = Color::Transparent();
		Color borderTop = Color::Transparent();
		Color borderBottom = Color::Transparent();
		Color textColor = palette.textPrimary;

		if (this->style == EditorButtonStyle::Accent)
		{
			fill = isEnabled == false ? palette.accentDisabled : state == VisualState::Pressed ? palette.accentTertiary : state == VisualState::PointerOver ? palette.accentSecondary : palette.accentDefault;
			borderTop = palette.controlStrokeOnAccentDefault;
			borderBottom = palette.controlStrokeOnAccentSecondary;
			textColor = isEnabled == false ? palette.textOnAccentDisabled : state == VisualState::Pressed ? palette.textOnAccentSecondary : palette.textOnAccentPrimary;
		}
		else if (this->style == EditorButtonStyle::Standard)
		{
			fill = isEnabled == false ? palette.controlFillDisabled : state == VisualState::Pressed ? palette.controlFillTertiary : state == VisualState::PointerOver ? palette.controlFillSecondary : palette.controlFillDefault;
			borderTop = palette.controlStrokeDefault;
			borderBottom = palette.controlStrokeSecondary;
			textColor = isEnabled ? palette.textPrimary : palette.textDisabled;
		}
		else
		{
			fill = isEnabled == false ? Color::Transparent() : state == VisualState::Pressed ? palette.subtleFillTertiary : state == VisualState::PointerOver ? palette.subtleFillSecondary : Color::Transparent();
			textColor = isEnabled ? palette.textPrimary : palette.textDisabled;
		}

		graphics.FillRoundedRectangle(fill, bounds, radius);
		if (this->style != EditorButtonStyle::Subtle)
			Rendering::DrawElevationBorder(graphics, bounds, radius, borderTop, borderBottom, 1.0f);

		Color background = Rendering::Compose(fill, this->GetParentSurfaceColor());
		Color composedText = Rendering::Compose(textColor, background);
		Font font = Typography::GetFont(TextStyle::Caption);
		std::wstring shownText = this->isIconOnly ? L"" : this->text;
		float textWidth = shownText.empty() ? 0.0f : Graphics::MeasureText(shownText, font).width;
		float glyphSize = 14.0f;
		float gap = this->glyph == EditorGlyph::None || shownText.empty() ? 0.0f : 6.0f;
		float total = (this->glyph == EditorGlyph::None ? 0.0f : glyphSize) + gap + textWidth;
		float startX = (bounds.width - total) * 0.5f;
		if (startX < 4.0f)
			startX = 4.0f;

		float textX = startX;
		if (this->glyph != EditorGlyph::None)
		{
			PaintEditorGlyph(graphics, this->glyph, Point(startX + glyphSize * 0.5f, bounds.height * 0.5f), glyphSize, composedText, 1.4f);
			textX = startX + glyphSize + gap;
		}

		TextFormat format;
		format.vertical = VerticalAlignment::Center;
		format.singleLine = true;
		format.ellipsis = true;
		graphics.DrawText(shownText, font, Rect(textX, 0.0f, std::max(0.0f, bounds.width - textX - 4.0f), bounds.height), composedText, background, format);

		if (this->IsFocusVisible())
			Rendering::DrawFocusVisual(graphics, bounds, radius, 1.0f);
	}

	bool EditorCommandButton::OnKeyDown(const KeyEventArgs& e)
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

	bool EditorCommandButton::OnKeyUp(const KeyEventArgs& e)
	{
		if (e.virtualKey == VK_SPACE && this->GetCurrentState() == VisualState::Pressed)
		{
			this->SetPressed(false);
			this->PerformClick();
			return true;
		}

		return false;
	}

	void EditorCommandButton::OnMouseUp(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return;

		bool wasPressed = this->isPressed;
		this->SetPressed(false);
		if (wasPressed && Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height).Contains(e.location))
			this->OnClick(e);
	}




	EditorMenuButton::EditorMenuButton()
	{
		this->focusable = true;
		this->cursor = CursorType::Hand;
	}

	void EditorMenuButton::SetOpen(bool value)
	{
		if (this->isOpen == value)
			return;

		this->isOpen = value;
		this->Invalidate();
	}

	bool EditorMenuButton::IsOpen() const
	{
		return this->isOpen;
	}

	void EditorMenuButton::OnPaint(Graphics& graphics)
	{
		const Palette& palette = this->GetPalette();
		bool isEnabled = this->IsEffectivelyEnabled();
		VisualState state = this->GetCurrentState();
		Rect bounds(0.0f, 0.0f, this->bounds.width, this->bounds.height);
		float radius = Rendering::controlCornerRadius;

		Color fill = palette.controlFillTertiary;
		if (isEnabled == false)
			fill = Color::Transparent();
		else if (this->isOpen || state == VisualState::Pressed)
			fill = palette.subtleFillTertiary;
		else if (state == VisualState::PointerOver)
			fill = palette.subtleFillSecondary;

		graphics.FillRoundedRectangle(fill, bounds, radius);
		Color background = Rendering::Compose(fill, this->GetParentSurfaceColor());
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeDefault, background), bounds, radius, 1.0f);

		Color color = Rendering::Compose(isEnabled ? palette.textPrimary : palette.textDisabled, background);
		Font font = Typography::GetFont(TextStyle::Caption);
		Size textSize = Graphics::MeasureText(Tr(L"Menu"), font);
		float total = textSize.width + 18.0f;
		float startX = (bounds.width - total) * 0.5f;

		TextFormat format;
		format.vertical = VerticalAlignment::Center;
		format.singleLine = true;
		graphics.DrawText(Tr(L"Menu"), font, Rect(startX, 0.0f, textSize.width + 4.0f, bounds.height), color, background, format);
		Rendering::DrawChevron(graphics, Point(startX + textSize.width + 10.0f, bounds.height * 0.5f), 8.0f, this->isOpen ? Rendering::ChevronDirection::Up : Rendering::ChevronDirection::Down, color, 1.2f);

		if (this->IsFocusVisible())
			Rendering::DrawFocusVisual(graphics, bounds, radius, 1.0f);
	}

	bool EditorMenuButton::OnKeyDown(const KeyEventArgs& e)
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

	bool EditorMenuButton::OnKeyUp(const KeyEventArgs& e)
	{
		if (e.virtualKey == VK_SPACE && this->GetCurrentState() == VisualState::Pressed)
		{
			this->SetPressed(false);
			this->PerformClick();
			return true;
		}

		return false;
	}

	void EditorMenuButton::OnMouseUp(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return;

		bool wasPressed = this->isPressed;
		this->SetPressed(false);
		if (wasPressed && Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height).Contains(e.location))
			this->OnClick(e);
	}




	EditorTabBar::EditorTabBar()
	{
		this->focusable = true;
		this->cursor = CursorType::Hand;
		this->titles = { Tr(L"Media"), Tr(L"Sound"), Tr(L"Text"), Tr(L"Stickers"), Tr(L"Effects"), Tr(L"Transitions"), Tr(L"Subtitles"), Tr(L"Filters"), Tr(L"Correction") };
	}

	void EditorTabBar::SetTabs(const std::vector<std::wstring>& newTitles)
	{
		this->titles = newTitles;
		this->selectedIndex = std::max(0, std::min((int)this->titles.size() - 1, this->selectedIndex));
		this->hotIndex = -1;
		this->pressedIndex = -1;
		this->Invalidate();
	}

	const std::vector<std::wstring>& EditorTabBar::GetTitles() const
	{
		return this->titles;
	}

	int EditorTabBar::GetSelectedIndex() const
	{
		return this->selectedIndex;
	}

	void EditorTabBar::SetSelectedIndex(int index, bool notify)
	{
		if (this->titles.empty())
			return;

		index = std::max(0, std::min((int)this->titles.size() - 1, index));
		if (index == this->selectedIndex)
			return;

		this->selectedIndex = index;
		this->Invalidate();
		if (notify && this->onTabChanged)
			this->onTabChanged(index);
	}

	const std::wstring& EditorTabBar::GetSelectedTitle() const
	{
		static const std::wstring empty;
		return this->selectedIndex >= 0 && this->selectedIndex < (int)this->titles.size() ? this->titles[this->selectedIndex] : empty;
	}

	/* As wide as their texts. What doesn't fit is reached with the wheel or the arrows at the ends. */
	std::vector<Rect> EditorTabBar::GetTabs() const
	{
		Font font = Typography::GetFont(TextStyle::Caption);
		std::vector<Rect> tabs;
		float sum = 0.0f;
		for (const std::wstring& title : this->titles)
		{
			tabs.push_back(Rect(0.0f, 0.0f, std::max(50.0f, std::ceil(Graphics::MeasureText(title, font).width) + 14.0f), this->bounds.height));
			sum += tabs.back().width;
		}

		float extra = tabs.empty() ? 0.0f : std::max(0.0f, std::min(16.0f, (this->bounds.width - 8.0f - sum) / tabs.size()));
		float x = 4.0f - this->scroll;
		for (Rect& tab : tabs)
		{
			tab.x = x;
			tab.width += extra;
			x += tab.width;
		}
		return tabs;
	}

	float EditorTabBar::GetMaximumScroll() const
	{
		std::vector<Rect> tabs = this->GetTabs();
		return tabs.empty() ? 0.0f : std::max(0.0f, tabs.back().Right() + this->scroll + 4.0f - this->bounds.width);
	}

	void EditorTabBar::SetScroll(float value)
	{
		this->scroll = std::max(0.0f, std::min(this->GetMaximumScroll(), value));
		this->Invalidate();
	}

	void EditorTabBar::ShowSelected()
	{
		std::vector<Rect> tabs = this->GetTabs();
		if (this->selectedIndex < 0 || this->selectedIndex >= (int)tabs.size() || this->bounds.width <= 0.0f)
			return;

		const float room = 26.0f; // Of an arrow.
		const Rect& tab = tabs[(size_t)this->selectedIndex];
		if (tab.x < room)
			this->SetScroll(this->scroll + tab.x - room);
		else if (tab.Right() > this->bounds.width - room)
			this->SetScroll(this->scroll + tab.Right() - this->bounds.width + room);
		else
			this->SetScroll(this->scroll);
	}

	void EditorTabBar::OnBoundsChanged()
	{
		this->ShowSelected();
	}

	bool EditorTabBar::OnMouseWheel(const MouseEventArgs& e)
	{
		if (this->GetMaximumScroll() <= 0.0f)
			return false;

		this->SetScroll(this->scroll + (e.wheelDelta > 0 ? -60.0f : 60.0f));
		return true;
	}

	/* -1 and 1 for the arrows at the ends, 0 beside them. */
	int EditorTabBar::ArrowAt(Point point) const
	{
		if (this->scroll > 0.5f && point.x < 22.0f)
			return -1;
		return this->scroll < this->GetMaximumScroll() - 0.5f && point.x > this->bounds.width - 22.0f ? 1 : 0;
	}

	int EditorTabBar::TabAt(Point point) const
	{
		if (this->ArrowAt(point) != 0)
			return -1;

		std::vector<Rect> tabs = this->GetTabs();
		for (int i = 0; i < (int)tabs.size(); i++)
		{
			if (tabs[i].Contains(point))
				return i;
		}

		return -1;
	}

	/* Category icons above the tab labels: media, audio, text, stickers, effects, transitions, subtitles, filters, adjust. */
	void EditorTabBar::PaintTabGlyph(Graphics& graphics, int index, Point center, Color color)
	{
		static const EditorGlyph glyphs[9] = { EditorGlyph::Media, EditorGlyph::Sound, EditorGlyph::Text, EditorGlyph::Sticker, EditorGlyph::Effects, EditorGlyph::Transition, EditorGlyph::Subtitles, EditorGlyph::Filters, EditorGlyph::Adjust };
		PaintEditorGlyph(graphics, glyphs[std::max(0, std::min(8, index))], center, 20.0f, color, 1.35f);
	}

	void EditorTabBar::OnPaint(Graphics& graphics)
	{
		const Palette& palette = this->GetPalette();
		bool isEnabled = this->IsEffectivelyEnabled();
		Color surface = this->GetParentSurfaceColor();
		Font font = Typography::GetFont(TextStyle::Caption);

		graphics.PushClip(this->GetLocalBounds());
		std::vector<Rect> tabs = this->GetTabs();
		for (int i = 0; i < (int)this->titles.size(); i++)
		{
			const Rect& tab = tabs[i];
			bool isSelected = i == this->selectedIndex;
			bool isHot = i == this->hotIndex;
			bool isPressed = i == this->pressedIndex && isHot;

			if (isHot || isPressed)
			{
				Color fill = isPressed ? palette.subtleFillTertiary : palette.subtleFillSecondary;
				graphics.FillRoundedRectangle(fill, Rect(tab.x + 2.0f, 0.0f, tab.width - 4.0f, tab.height - 6.0f), 6.0f);
			}

			Color color = isEnabled == false ? palette.textDisabled : isSelected ? palette.accentTextPrimary : isHot ? palette.textPrimary : palette.textSecondary;
			Color composed = Rendering::Compose(color, surface);
			this->PaintTabGlyph(graphics, i, Point(tab.x + tab.width * 0.5f, 13.0f), composed);

			TextFormat format;
			format.horizontal = TextHorizontalAlignment::Center;
			format.vertical = VerticalAlignment::Center;
			format.singleLine = true;
			format.ellipsis = true;
			graphics.DrawText(this->titles[i], font, Rect(tab.x + 2.0f, 24.0f, tab.width - 4.0f, 18.0f), composed, surface, format);

			if (isSelected)
			{
				Rect underline(tab.x + (tab.width - 24.0f) * 0.5f, tab.height - 3.0f, 24.0f, 3.0f);
				graphics.FillRoundedRectangle(isEnabled ? palette.accentDefault : palette.accentDisabled, underline, 1.5f);
			}
		}

		for (int side = -1; side <= 1; side += 2)
		{
			if (side < 0 ? this->scroll <= 0.5f : this->scroll >= this->GetMaximumScroll() - 0.5f)
				continue;

			Rect arrow(side < 0 ? 0.0f : this->bounds.width - 22.0f, 0.0f, 22.0f, this->bounds.height - 3.0f);
			graphics.FillRectangle(surface, arrow);
			Rendering::DrawChevron(graphics, Point(arrow.x + 11.0f, arrow.height * 0.5f), 9.0f, side < 0 ? Rendering::ChevronDirection::Left : Rendering::ChevronDirection::Right, Rendering::Compose(palette.textSecondary, surface), 1.4f);
		}
		graphics.PopClip();

		std::vector<Rect> places = this->GetTabs();
		if (this->IsFocusVisible() && this->selectedIndex >= 0 && this->selectedIndex < (int)places.size())
			Rendering::DrawFocusVisual(graphics, places[(size_t)this->selectedIndex], 4.0f, 1.0f);
	}

	void EditorTabBar::OnMouseMove(const MouseEventArgs& e)
	{
		int index = this->TabAt(e.location);
		if (index != this->hotIndex)
		{
			this->hotIndex = index;
			this->Invalidate();
		}
	}

	void EditorTabBar::OnMouseLeave()
	{
		this->hotIndex = -1;
		this->pressedIndex = -1;
		this->Invalidate();
	}

	bool EditorTabBar::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1 || this->IsEffectivelyEnabled() == false)
			return false;

		int arrow = this->ArrowAt(e.location);
		if (arrow != 0)
		{
			this->SetScroll(this->scroll + arrow * this->bounds.width * 0.5f);
			return true;
		}

		int index = this->TabAt(e.location);
		if (index < 0)
			return false;

		this->pressedIndex = index;
		this->hotIndex = index;
		this->Invalidate();
		return true;
	}

	void EditorTabBar::OnMouseUp(const MouseEventArgs& e)
	{
		int index = this->pressedIndex;
		this->pressedIndex = -1;
		if (index >= 0 && index == this->TabAt(e.location))
			this->SetSelectedIndex(index, true);

		this->Invalidate();
	}

	bool EditorTabBar::OnKeyDown(const KeyEventArgs& e)
	{
		if (this->titles.empty())
			return false;

		if (e.virtualKey == VK_LEFT || e.virtualKey == VK_RIGHT)
		{
			int count = (int)this->titles.size();
			int direction = e.virtualKey == VK_RIGHT ? 1 : -1;
			this->SetSelectedIndex((this->selectedIndex + direction + count) % count, true);
			return true;
		}

		return false;
	}




	EditorPanel::EditorPanel()
	{
		this->showsHover = false;
	}

	void EditorPanel::SetTitle(const std::wstring& value, bool accent)
	{
		this->title = value;
		this->accentTitle = accent;
		this->Invalidate();
	}

	const std::wstring& EditorPanel::GetTitle() const
	{
		return this->title;
	}

	float EditorPanel::GetTitleHeight() const
	{
		return this->title.empty() ? 0.0f : this->titleHeight;
	}

	Color EditorPanel::GetPanelFillColor() const
	{
		const Palette& palette = this->GetPalette();
		return Rendering::Compose(palette.solidBackgroundTertiary, this->GetParentSurfaceColor());
	}

	void EditorPanel::OnPaint(Graphics& graphics)
	{
		const Palette& palette = this->GetPalette();
		Rect bounds(0.0f, 0.0f, this->bounds.width, this->bounds.height);
		Color fill = this->GetPanelFillColor();
		this->surfaceColor = fill;
		graphics.FillRoundedRectangle(fill, bounds, 6.0f);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.dividerStroke, fill), bounds, 6.0f, 1.0f);

		if (this->title.empty() == false)
		{
			Font font = Typography::GetBodyFont();
			Color color = this->accentTitle ? palette.accentTextPrimary : palette.textSecondary;
			TextFormat format;
			format.vertical = VerticalAlignment::Center;
			format.singleLine = true;
			format.ellipsis = true;
			graphics.DrawText(this->title, font, Rect(12.0f, 4.0f, std::max(0.0f, bounds.width - 48.0f), this->titleHeight - 6.0f), Rendering::Compose(color, fill), fill, format);
		}
	}

	bool EditorPanel::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button == 1 && this->onBackgroundClicked)
		{
			this->onBackgroundClicked();
			return true;
		}
		return Control::OnMouseDown(e);
	}
}

void QuickCut::EditorIconButton::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Button;
	element.canClick = true;
	if (isChecked)
		element.checkState = 1;
}

void QuickCut::EditorCommandButton::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Button;
	element.canClick = true;
	element.name = text;
}

void QuickCut::EditorMenuButton::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Button;
	element.canClick = true;
	element.expandState = isOpen ? 1 : 0;
}

void QuickCut::EditorTabBar::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::TabList;
}

int QuickCut::EditorTabBar::GetAccessiblePartCount() const
{
	return (int)titles.size();
}

void QuickCut::EditorTabBar::DescribePart(int part, AccessibleElement& element) const
{
	element.role = AccessibleRole::Tab;
	element.name = titles[(size_t)part];
	element.selectState = part == selectedIndex ? 1 : 0;
	element.position = part + 1;
	element.count = (int)titles.size();
	element.bounds = GetTabs()[(size_t)part];
}

int QuickCut::EditorTabBar::GetActivePart() const
{
	return selectedIndex;
}

void QuickCut::EditorTabBar::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (part >= 0 && part < (int)titles.size())
		SetSelectedIndex(part);
}

void QuickCut::EditorPanel::Describe(AccessibleElement& element) const
{
	element.role = title.empty() ? AccessibleRole::None : AccessibleRole::Group;
	element.name = title;
}
