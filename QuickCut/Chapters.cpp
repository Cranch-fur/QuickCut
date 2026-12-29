#include "Chapters.h"

#include "Settings.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

#include "Controls/Buttons.h"
#include "Controls/Text.h"
#include "Controls/TextInputs.h"
#include "Core/Animator.h"
#include "Core/Window.h"
#include "Language.h"






namespace QuickCut
{
	struct ChapterLine
	{
		int seconds = -1; // Negative when the line can't be read.
		std::wstring name;
	};

	/* "1:02:03 Name", also with a dash or a bracket between them. */
	static std::vector<ChapterLine> ParseLines(const std::wstring& text)
	{
		std::vector<ChapterLine> lines;
		size_t start = 0;
		while (start < text.size())
		{
			size_t end = std::min(text.find(L'\n', start), text.size());
			std::wstring line = text.substr(start, end - start);
			start = end + 1;
			while (line.empty() == false && std::iswspace(line.back()))
				line.pop_back();
			size_t place = 0;
			while (place < line.size() && (std::iswspace(line[place]) || line[place] == L'(' || line[place] == L'['))
				place++;
			if (place >= line.size())
				continue;

			ChapterLine chapter;
			int number = 0;
			int total = 0;
			int parts = 0;
			bool hasDigit = false;
			bool isWrong = false;
			for (; place <= line.size(); place++)
			{
				wchar_t character = place < line.size() ? line[place] : L' ';
				if (character >= L'0' && character <= L'9')
				{
					number = std::min(100000, number * 10 + (character - L'0'));
					hasDigit = true;
					continue;
				}

				isWrong = isWrong || hasDigit == false || (parts > 0 && number > 59);
				total = total * 60 + number;
				parts++;
				number = 0;
				hasDigit = false;
				if (character != L':' || parts > 3)
					break;
			}
			while (place < line.size() && (std::iswspace(line[place]) || std::wcschr(L")]-|.\u2013\u2014", line[place]) != nullptr))
				place++;
			chapter.name = place < line.size() ? line.substr(place) : L"";
			if (isWrong == false && parts >= 2 && parts <= 3)
				chapter.seconds = total;
			lines.push_back(chapter);
		}
		return lines;
	}

	static std::wstring FormatChapterTime(int seconds, bool hasHours)
	{
		wchar_t buffer[32] = {};
		if (hasHours)
			swprintf(buffer, 32, L"%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
		else
			swprintf(buffer, 32, L"%d:%02d", seconds / 60, seconds % 60);
		return buffer;
	}

	static int GetChapterSecond(double seconds, double from)
	{
		return (int)std::floor(seconds - from + 0.02);
	}
}

const wchar_t* QuickCut::GetChapterProblemText(ChapterProblem problem)
{
	switch (problem)
	{
		case ChapterProblem::NotReadable: return L"Every line needs a time and a name, for example 1:25 Unboxing.";
		case ChapterProblem::TooFew: return L"YouTube wants at least three chapters.";
		case ChapterProblem::NoStart: return L"The first chapter has to start at 0:00.";
		case ChapterProblem::NotSorted: return L"The times have to go up from line to line.";
		case ChapterProblem::TooShort: return L"Every chapter has to be at least 10 seconds long.";
		case ChapterProblem::TooLate: return L"A chapter starts behind the end of the video.";
		default: return L"YouTube will accept these chapters.";
	}
}

std::wstring QuickCut::WriteChapters(const std::vector<TimelineMarker>& markers, double from, double to)
{
	bool hasNames = std::any_of(markers.begin(), markers.end(), [&](const TimelineMarker& marker) { return marker.name.empty() == false && marker.seconds >= from - 0.02 && marker.seconds < to; });
	bool hasHours = to - from >= 3600.0;
	std::wstring text;
	int number = 0;
	for (const TimelineMarker& marker : markers)
	{
		if (marker.seconds < from - 0.02 || marker.seconds >= to || (hasNames && marker.name.empty()))
			continue;

		int seconds = GetChapterSecond(marker.seconds, from);
		if (number == 0 && seconds > 0)
		{
			text = FormatChapterTime(0, hasHours) + L" " + Tr(L"Intro") + L"\n";
			number++;
		}
		number++;
		text += FormatChapterTime(seconds, hasHours) + L" " + (marker.name.empty() ? number == 1 ? Tr(L"Intro") : Tr(L"Chapter") + L" " + std::to_wstring(number) : marker.name) + L"\n";
	}
	if (text.empty() == false)
		text.pop_back();
	return text;
}

void QuickCut::ReadChapters(const std::wstring& text, double from, double to, std::vector<TimelineMarker>& markers)
{
	for (TimelineMarker& marker : markers)
	{
		if (marker.seconds >= from - 0.02 && marker.seconds < to)
			marker.name.clear();
	}
	for (const ChapterLine& line : ParseLines(text))
	{
		if (line.seconds < 0 || line.name.empty() || from + line.seconds >= to)
			continue;

		auto found = std::find_if(markers.begin(), markers.end(), [&](const TimelineMarker& marker) { return marker.seconds >= from - 0.02 && marker.name.empty() && GetChapterSecond(marker.seconds, from) == line.seconds; });
		if (found != markers.end())
			found->name = line.name;
		else
			markers.push_back({ from + line.seconds, 0, line.name });
	}
	std::stable_sort(markers.begin(), markers.end(), [](const TimelineMarker& a, const TimelineMarker& b) { return a.seconds < b.seconds; });
}

QuickCut::ChapterProblem QuickCut::CheckChapters(const std::wstring& text, double durationSeconds)
{
	std::vector<ChapterLine> lines = ParseLines(text);
	for (const ChapterLine& line : lines)
	{
		if (line.seconds < 0 || line.name.empty())
			return ChapterProblem::NotReadable;
	}
	if (lines.size() < 3)
		return ChapterProblem::TooFew;
	if (lines.front().seconds != 0)
		return ChapterProblem::NoStart;
	for (size_t i = 0; i < lines.size(); i++)
	{
		if (lines[i].seconds >= durationSeconds)
			return ChapterProblem::TooLate;
		double next = i + 1 < lines.size() ? lines[i + 1].seconds : durationSeconds;
		if (next <= lines[i].seconds)
			return ChapterProblem::NotSorted;
		if (next - lines[i].seconds < 10.0)
			return ChapterProblem::TooShort;
	}
	return ChapterProblem::None;
}




QuickCut::ChaptersDialog::ChaptersDialog(const std::wstring& text, double durationSeconds) : durationSeconds(durationSeconds)
{
	cornerRadius = 8.0f;
	padding = 24.0f;
	float left = ContentLeft();
	float y = ContentTop();
	Label* title = Add(std::make_unique<Label>(Tr(L"Chapters for YouTube"), TextStyle::Subtitle, TextLevel::Primary));
	title->SetBounds(left, y, contentWidth, 32.0f);
	y += 40.0f;
	Label* hint = Add(std::make_unique<Label>(Tr(L"Change the names here. Then copy the lines and paste them into the description of your video. Every line belongs to a marker on the timeline, new lines get a new one."), TextStyle::Caption, TextLevel::Secondary));
	hint->wrap = true;
	hint->verticalAlignment = VerticalAlignment::Top;
	hint->SetBounds(left, y, contentWidth, 50.0f);
	y += 56.0f;

	textBox = Add(std::make_unique<TextBox>(text));
	textBox->multiline = true;
	textBox->wordWrap = false;
	textBox->ShowScrollBar();
	textBox->placeholder = Tr(L"0:00 Intro");
	textBox->SetBounds(left, y, contentWidth, 220.0f);
	textBox->onTextChanged = [this]() { UpdateState(); };
	y += 228.0f;
	stateLabel = Add(std::make_unique<Label>(L"", TextStyle::Caption, TextLevel::Secondary));
	stateLabel->SetBounds(left, y, contentWidth, 18.0f);
	y += 34.0f;

	copyButton = Add(std::make_unique<Button>(Tr(L"Copy the lines")));
	copyButton->style = ButtonStyle::Accent;
	copyButton->SetBounds(left + contentWidth - 268.0f, y, 130.0f, 32.0f);
	copyButton->onClick = [this]() { Copy(); };
	Button* done = Add(std::make_unique<Button>(Tr(L"Done")));
	done->SetBounds(left + contentWidth - 130.0f, y, 130.0f, 32.0f);
	done->onClick = [this]()
	{
		if (onAccepted)
			onAccepted(textBox->GetText());
		if (window != nullptr)
			window->ClosePopup(this);
	};
	SetBounds(0.0f, 0.0f, left * 2.0f + contentWidth, y + 32.0f + ContentTop());
	UpdateState();
}

QuickCut::ChaptersDialog::~ChaptersDialog()
{
	Animator::Unsubscribe(this);
}

void QuickCut::ChaptersDialog::UpdateState()
{
	ChapterProblem problem = CheckChapters(textBox->GetText(), durationSeconds);
	stateLabel->text = Tr(GetChapterProblemText(problem));
	stateLabel->Invalidate();
	copyButton->SetEnabled(textBox->GetText().empty() == false);
}

/* The button says for a moment that it worked. */
bool QuickCut::ChaptersDialog::Copy()
{
	std::wstring text;
	for (wchar_t character : textBox->GetText())
		text += character == L'\n' ? L"\r\n" : std::wstring(1, character);
	bool isCopied = CopyToClipboard(window != nullptr ? window->GetHandle() : nullptr, text);
	if (onAccepted)
		onAccepted(textBox->GetText());
	if (isCopied == false)
		return false;

	copyTime = GetTickCount64();
	copyButton->text = Tr(L"Copied");
	copyButton->Invalidate();
	Animator::Subscribe(this, [this]()
	{
		if (GetTickCount64() - copyTime < 1600)
			return;
		copyButton->text = Tr(L"Copy the lines");
		copyButton->Invalidate();
		Animator::Unsubscribe(this);
	});
	return true;
}

void QuickCut::ChaptersDialog::Open(Window* window, const std::wstring& text, double durationSeconds, const std::function<void(const std::wstring&)>& accepted)
{
	if (window == nullptr)
		return;

	std::unique_ptr<ChaptersDialog> dialog = std::make_unique<ChaptersDialog>(text, durationSeconds);
	dialog->onAccepted = accepted;
	Size client = window->GetLogicalSize();
	Point place(std::max(0.0f, std::round((client.width - dialog->Width()) * 0.5f)), std::max(0.0f, std::round((client.height - dialog->Height()) * 0.5f)));
	window->OpenPopup(std::move(dialog), place);
}
