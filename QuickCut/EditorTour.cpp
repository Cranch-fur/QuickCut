#include "EditorTour.h"

#include <algorithm>
#include <cmath>

#include "Core/Rendering.h"
#include "Core/Typography.h"
#include "Core/Window.h"
#include "Language.h"






QuickCut::EditorTour::EditorTour()
{
	showsHover = false;
	visible = false;
	cursor = CursorType::Arrow;
	skipButton = Add(std::make_unique<Button>(L""));
	backButton = Add(std::make_unique<Button>(L""));
	nextButton = Add(std::make_unique<Button>(L""));
	nextButton->style = ButtonStyle::Accent;
	skipButton->onClick = [this]() { End(); };
	backButton->onClick = [this]() { ShowStep(step - 1); };
	nextButton->onClick = [this]()
	{
		if (step + 1 < (int)steps.size())
			ShowStep(step + 1);
		else
			End();
	};
}

void QuickCut::EditorTour::Start(std::vector<TourStep> newSteps)
{
	steps = std::move(newSteps);
	if (steps.empty())
		return;

	visible = true;
	ShowStep(0);
	if (window != nullptr)
		window->SetFocusControl(this, false);
}

void QuickCut::EditorTour::End()
{
	if (visible == false)
		return;

	visible = false;
	if (window != nullptr)
	{
		window->SetFocusControl(nullptr);
		window->Invalidate();
	}
	if (onEnded)
		onEnded();
}

QuickCut::Rect QuickCut::EditorTour::GetTargetBounds() const
{
	if (step >= (int)steps.size())
		return Rect();

	for (const Control* target : steps[(size_t)step].targets)
	{
		if (target == nullptr || target->visible == false || target->bounds.width < 4.0f)
			continue;

		Point corner = WindowToLocal(target->LocalToWindow(Point(0.0f, 0.0f)));
		return Rect(corner.x, corner.y, target->bounds.width, target->bounds.height);
	}
	return Rect();
}

void QuickCut::EditorTour::ShowStep(int index)
{
	step = std::max(0, std::min((int)steps.size() - 1, index));
	bool isLast = step + 1 == (int)steps.size();
	Accessibility::Announce(window, steps[(size_t)step].title + L". " + steps[(size_t)step].text);
	skipButton->text = Tr(L"Skip");
	skipButton->visible = isLast == false;
	backButton->text = Tr(L"Back");
	backButton->visible = step > 1;
	nextButton->text = step == 0 ? Tr(L"Show me") : isLast ? Tr(L"Done") : Tr(L"Next");
	Layout();
	if (window != nullptr)
		window->Invalidate();
}

/* The card stands beside what it's about, on the side with the most room. */
void QuickCut::EditorTour::Layout()
{
	if (visible == false || steps.empty())
		return;

	const float gap = 14.0f;
	float textWidth = cardWidth - cardPadding * 2.0f;
	float textHeight = std::ceil(Graphics::MeasureWrappedText(steps[(size_t)step].text, Typography::GetFont(TextStyle::Body), textWidth).height) + 4.0f;
	float height = cardPadding + 28.0f + textHeight + 18.0f + 32.0f + cardPadding;
	Rect target = GetTargetBounds();
	float x = (bounds.width - cardWidth) * 0.5f;
	float y = (bounds.height - height) * 0.5f;
	if (target.IsEmpty() == false)
	{
		float sides[4] = { bounds.width - target.Right() - cardWidth, target.x - cardWidth, bounds.height - target.Bottom() - height, target.y - height };
		int best = (int)(std::max_element(sides, sides + 4) - sides);
		if (best < 2)
		{
			x = best == 0 ? target.Right() + gap : target.x - gap - cardWidth;
			y = target.y + std::min(24.0f, (target.height - height) * 0.5f);
		}
		else
		{
			x = target.x + (target.width - cardWidth) * 0.5f;
			y = best == 2 ? target.Bottom() + gap : target.y - gap - height;
		}
	}
	card = Rect(std::round(std::max(12.0f, std::min(bounds.width - cardWidth - 12.0f, x))), std::round(std::max(12.0f, std::min(bounds.height - height - 12.0f, y))), cardWidth, height);

	const float buttonWidth = 88.0f;
	float top = card.Bottom() - cardPadding - 32.0f;
	float right = card.Right() - cardPadding;
	nextButton->SetBounds(right - buttonWidth, top, buttonWidth, 32.0f);
	backButton->SetBounds(right - buttonWidth * 2.0f - 8.0f, top, buttonWidth, 32.0f);
	skipButton->SetBounds(step > 1 ? card.x + cardPadding : right - buttonWidth * 2.0f - 8.0f, top, buttonWidth, 32.0f);
}

void QuickCut::EditorTour::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	const Color shade = Color::FromArgb(150, 0, 0, 0);
	Rect target = GetTargetBounds();
	if (target.IsEmpty())
		graphics.FillRectangle(shade, GetLocalBounds());
	else
	{
		float left = std::max(0.0f, target.x - 3.0f);
		float top = std::max(0.0f, target.y - 3.0f);
		float right = std::min(bounds.width, target.Right() + 3.0f);
		float bottom = std::min(bounds.height, target.Bottom() + 3.0f);
		graphics.FillRectangle(shade, Rect(0.0f, 0.0f, bounds.width, top));
		graphics.FillRectangle(shade, Rect(0.0f, bottom, bounds.width, bounds.height - bottom));
		graphics.FillRectangle(shade, Rect(0.0f, top, left, bottom - top));
		graphics.FillRectangle(shade, Rect(right, top, bounds.width - right, bottom - top));
		graphics.DrawRoundedRectangle(palette.accentDefault, Rect(left, top, right - left, bottom - top), 6.0f, 2.0f);
	}
	if (steps.empty())
		return;


	surfaceColor = Rendering::Compose(palette.flyoutBackground, palette.solidBackgroundSecondary);
	for (Button* button : { skipButton, backButton, nextButton })
		button->surfaceColor = surfaceColor;
	graphics.FillRoundedRectangle(surfaceColor, card, 8.0f);
	graphics.DrawRoundedRectangle(Rendering::Compose(palette.flyoutStroke, surfaceColor), card, 8.0f, 1.0f);
	const TourStep& shown = steps[(size_t)step];
	Color strong = Rendering::Compose(palette.textPrimary, surfaceColor);
	Color weak = Rendering::Compose(palette.textSecondary, surfaceColor);
	float textWidth = card.width - cardPadding * 2.0f;
	graphics.DrawText(shown.title, Typography::GetFont(TextStyle::BodyStrong), Rect(card.x + cardPadding, card.y + cardPadding - 2.0f, textWidth - 40.0f, 24.0f), strong, surfaceColor);

	TextFormat wrapped;
	wrapped.singleLine = false;
	graphics.DrawText(shown.text, Typography::GetFont(TextStyle::Body), Rect(card.x + cardPadding, card.y + cardPadding + 28.0f, textWidth, card.height - cardPadding * 2.0f - 28.0f - 44.0f), weak, surfaceColor, wrapped);
	if (step > 0)
	{
		TextFormat atEnd;
		atEnd.horizontal = TextHorizontalAlignment::Right;
		std::wstring number = std::to_wstring(step) + L" / " + std::to_wstring(steps.size() - 1);
		graphics.DrawText(number, Typography::GetFont(TextStyle::Caption), Rect(card.Right() - cardPadding - 60.0f, card.y + cardPadding, 60.0f, 18.0f), weak, surfaceColor, atEnd);
	}
}

void QuickCut::EditorTour::OnBoundsChanged()
{
	Layout();
}

/* Nothing below it reacts meanwhile. */
bool QuickCut::EditorTour::OnMouseDown(const MouseEventArgs&)
{
	return true;
}

bool QuickCut::EditorTour::OnMouseWheel(const MouseEventArgs&)
{
	return true;
}

bool QuickCut::EditorTour::HandleKey(int virtualKey)
{
	if (visible == false)
		return false;

	if (virtualKey == VK_ESCAPE)
		End();
	else if (virtualKey == VK_RIGHT)
		nextButton->onClick();
	else if (virtualKey == VK_LEFT && step > 0)
		ShowStep(step - 1);
	else
		return false;
	return true;
}

bool QuickCut::EditorTour::OnKeyDown(const KeyEventArgs& e)
{
	if (e.virtualKey == VK_RETURN || e.virtualKey == VK_SPACE)
		nextButton->onClick();
	else
		HandleKey(e.virtualKey);
	return e.virtualKey != VK_TAB;
}

bool QuickCut::EditorTour::OnChildKeyDown(const KeyEventArgs& e)
{
	return HandleKey(e.virtualKey);
}
