#include "EditorTranscript.h"

#include <algorithm>
#include <cmath>

#include "Core/Rendering.h"
#include "Core/Typography.h"
#include "Language.h"






QuickCut::EditorTranscript::EditorTranscript()
{
	focusable = true;
	navigatesParts = true;
	cursor = CursorType::IBeam;
}

void QuickCut::EditorTranscript::SetItems(const std::vector<TimelineItem>& items)
{
	std::vector<Word> old = std::move(words);
	words.clear();
	std::vector<const TimelineItem*> spoken;
	for (const TimelineItem& item : items)
	{
		if (item.kind == TimelineItemKind::Subtitle && item.wordTimes.empty() == false)
			spoken.push_back(&item);
	}
	std::sort(spoken.begin(), spoken.end(), [](const TimelineItem* a, const TimelineItem* b) { return a->startSeconds < b->startSeconds; });

	double end = -10.0;
	for (const TimelineItem* item : spoken)
	{
		std::vector<std::wstring> texts(1);
		for (wchar_t character : item->text)
		{
			if (character != L' ' && character != L'\n')
				texts.back() += character;
			else if (texts.back().empty() == false)
				texts.push_back(L"");
		}
		if (texts.back().empty())
			texts.pop_back();
		if (texts.size() != item->wordTimes.size())
			continue; // Its text was changed, nobody knows the times any more.

		for (size_t i = 0; i < texts.size(); i++)
		{
			Word word;
			word.text = texts[i];
			word.startSeconds = item->startSeconds + item->wordTimes[i].first;
			word.endSeconds = std::min(item->GetEndSeconds(), item->startSeconds + (double)item->wordTimes[i].second);
			word.isParagraph = word.startSeconds - end > 1.2;
			end = word.endSeconds;
			words.push_back(word);
		}
	}

	bool isSame = old.size() == words.size() && std::equal(old.begin(), old.end(), words.begin(), [](const Word& a, const Word& b) { return a.text == b.text; });
	if (isSame == false)
		anchor = last = -1;
	current = -1;
	Arrange();
}

bool QuickCut::EditorTranscript::HasWords() const
{
	return words.empty() == false;
}

bool QuickCut::EditorTranscript::HasSelection() const
{
	return anchor >= 0 && last >= 0;
}

void QuickCut::EditorTranscript::ClearSelection()
{
	anchor = last = -1;
	Invalidate();
}

void QuickCut::EditorTranscript::Arrange()
{
	const float lineHeight = 24.0f;
	Font font = Typography::GetFont(TextStyle::Body);
	float room = std::max(60.0f, bounds.width - scrollBarRoom - 6.0f);
	float space = 5.0f;
	float x = 4.0f;
	float y = 4.0f;
	for (Word& word : words)
	{
		float width = std::ceil(Graphics::MeasureText(word.text, font).width);
		bool isNewLine = (word.isParagraph && x > 4.0f) || x + width > room;
		if (isNewLine)
		{
			y += lineHeight + (word.isParagraph ? 10.0f : 0.0f);
			x = 4.0f;
		}
		word.bounds = Rect(x, y, width, lineHeight);
		x += width + space;
	}
	contentHeight = words.empty() ? 0.0f : y + lineHeight + 8.0f;
	UpdateScroll();
	Invalidate();
}

int QuickCut::EditorTranscript::WordAt(Point point) const
{
	float y = point.y + scrollY;
	int best = -1;
	for (int i = 0; i < (int)words.size(); i++)
	{
		const Rect& area = words[(size_t)i].bounds;
		if (y < area.y || y >= area.Bottom())
			continue;
		if (point.x >= area.x - 3.0f)
			best = i;
	}
	return best;
}

/* The word that's said now, the text follows it. */
void QuickCut::EditorTranscript::SetTime(double seconds)
{
	int found = -1;
	for (int i = 0; i < (int)words.size() && words[(size_t)i].startSeconds <= seconds + 0.01; i++)
		found = i;
	if (found >= 0 && seconds > words[(size_t)found].endSeconds + 0.6)
		found = -1;
	if (found == current)
		return;

	current = found;
	if (current >= 0 && isDragging == false && HasSelection() == false)
		ShowRange(words[(size_t)current].bounds.y - 24.0f, words[(size_t)current].bounds.Bottom() + 24.0f);
	Invalidate();
}

/* Up to the next word, so no breath is left of what was taken out. */
void QuickCut::EditorTranscript::RemoveSelection()
{
	if (HasSelection() == false)
		return;

	size_t first = (size_t)std::min(anchor, last);
	size_t end = (size_t)std::max(anchor, last);
	double from = words[first].startSeconds;
	double to = words[end].endSeconds;
	if (end + 1 < words.size() && words[end + 1].startSeconds - to < 1.0)
		to = words[end + 1].startSeconds;
	else if (first > 0 && from - words[first - 1].endSeconds < 1.0)
		from = words[first - 1].endSeconds;
	anchor = last = -1;
	if (onRemoved && to - from > 0.02)
		onRemoved({ { from, to } });
}

void QuickCut::EditorTranscript::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color surface = GetParentSurfaceColor();
	Font font = Typography::GetFont(TextStyle::Body);
	graphics.PushClip(GetLocalBounds());
	if (words.empty())
	{
		TextFormat format;
		format.singleLine = false;
		format.vertical = VerticalAlignment::Top;
		graphics.DrawText(Tr(L"Here you can cut the video by its text. First create subtitles from speech in \"Automatic\", then everything that's said is written here."), Typography::GetFont(TextStyle::Caption), Rect(4.0f, 8.0f, std::max(40.0f, bounds.width - 16.0f), 120.0f), Rendering::Compose(palette.textSecondary, surface), surface, format);
		graphics.PopClip();
		return;
	}

	int first = HasSelection() ? std::min(anchor, last) : -1;
	int end = HasSelection() ? std::max(anchor, last) : -2;
	for (int i = 0; i < (int)words.size(); i++)
	{
		Rect area = words[(size_t)i].bounds;
		area.y -= scrollY;
		if (area.Bottom() < 0.0f || area.y > bounds.height)
			continue;

		bool isMarked = i >= first && i <= end;
		Color back = surface;
		if (isMarked || i == current)
		{
			/* What's marked is one area without gaps. */
			bool isJoined = isMarked && i < end && words[(size_t)i + 1].bounds.y == words[(size_t)i].bounds.y;
			back = isMarked ? palette.accentDefault : Rendering::Compose(palette.controlFillTertiary, surface);
			Rect fill(area.x - 2.0f, area.y + 1.0f, isJoined ? words[(size_t)i + 1].bounds.x - area.x : area.width + 4.0f, area.height - 2.0f);
			if (isMarked)
				graphics.FillRectangle(back, fill);
			else
				graphics.FillRoundedRectangle(back, fill, 3.0f);
		}
		Color color = isMarked ? palette.textOnAccentPrimary : i == current ? palette.accentTextPrimary : palette.textPrimary;
		graphics.DrawText(words[(size_t)i].text, font, Rect(area.x, area.y, area.width + 4.0f, area.height), Rendering::Compose(color, back), back);
	}
	graphics.PopClip();
}

void QuickCut::EditorTranscript::OnBoundsChanged()
{
	Arrange();
}

bool QuickCut::EditorTranscript::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1)
		return false;

	int word = WordAt(e.location);
	bool isExtended = (GetKeyState(VK_SHIFT) & 0x8000) != 0 && anchor >= 0;
	if (word < 0)
		anchor = last = -1;
	else
	{
		if (isExtended == false)
			anchor = word;
		last = isExtended ? word : -1;
		isDragging = true;
		if (onSeek && isExtended == false)
			onSeek(words[(size_t)word].startSeconds + 0.001);
	}
	Invalidate();
	return true;
}

void QuickCut::EditorTranscript::OnMouseMove(const MouseEventArgs& e)
{
	if (isDragging == false)
		return;

	int word = WordAt(e.location);
	if (word >= 0 && word != last && (word != anchor || last >= 0))
	{
		last = word;
		Invalidate();
	}
}

void QuickCut::EditorTranscript::OnMouseUp(const MouseEventArgs&)
{
	isDragging = false;
	Invalidate();
}

bool QuickCut::EditorTranscript::OnKeyDown(const KeyEventArgs& e)
{
	if (e.virtualKey == VK_DELETE || e.virtualKey == VK_BACK)
	{
		/* A single word is marked by the click on it. */
		if (last < 0 && anchor >= 0)
			last = anchor;
		RemoveSelection();
		return true;
	}
	if (e.virtualKey == VK_ESCAPE && HasSelection())
	{
		anchor = last = -1;
		Invalidate();
		return true;
	}
	if (e.virtualKey == 'A' && (GetKeyState(VK_CONTROL) & 0x8000) != 0 && words.empty() == false)
	{
		anchor = 0;
		last = (int)words.size() - 1;
		Invalidate();
		return true;
	}
	return false;
}

void QuickCut::EditorTranscript::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::List;
	element.name = Tr(L"Transcript");
}

int QuickCut::EditorTranscript::GetAccessiblePartCount() const
{
	return (int)words.size();
}

void QuickCut::EditorTranscript::DescribePart(int part, AccessibleElement& element) const
{
	const Word& word = words[(size_t)part];
	element.role = AccessibleRole::ListItem;
	element.name = word.text;
	element.canClick = true;
	element.selectState = anchor >= 0 && part >= std::min(anchor, last < 0 ? anchor : last) && part <= std::max(anchor, last) ? 1 : 0;
	element.bounds = word.bounds.Offset(0.0f, -scrollY);
}
