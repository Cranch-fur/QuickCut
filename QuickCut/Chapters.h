#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Controls/Popup.h"
#include "Scene.h"

namespace LightWinUI3
{
	class Button;
	class Label;
	class TextBox;
}






/*
	The chapters of a video on YouTube are lines in its description, a time and a name. In the editor they're the markers with names.
	YouTube only takes them when the first one is at 0:00, there are three or more and each of them lasts at least ten seconds.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class ChapterProblem
	{
		None,
		NotReadable, // A line without a time or a name.
		TooFew,
		NoStart,     // The first one isn't at 0:00.
		NotSorted,
		TooShort,
		TooLate,     // Behind the end of the video.
	};

	const wchar_t* GetChapterProblemText(ChapterProblem problem); // English, for Tr.

	/* The markers between the two times as lines. Those without a name only when none of them has one. */
	std::wstring WriteChapters(const std::vector<TimelineMarker>& markers, double from, double to);

	/* Gives the markers the names of the lines. A line without a marker at its time gets a new one, a marker without a line loses its name. */
	void ReadChapters(const std::wstring& text, double from, double to, std::vector<TimelineMarker>& markers);
	ChapterProblem CheckChapters(const std::wstring& text, double durationSeconds);




	class ChaptersDialog : public Popup
	{
	private:
		static constexpr float contentWidth = 460.0f;

		TextBox* textBox = nullptr;
		Label* stateLabel = nullptr;
		Button* copyButton = nullptr;
		double durationSeconds = 0.0;
		ULONGLONG copyTime = 0;

		void UpdateState();
		bool Copy();


	public:
		std::function<void(const std::wstring&)> onAccepted;


		ChaptersDialog(const std::wstring& text, double durationSeconds);
		~ChaptersDialog() override;

		static void Open(Window* window, const std::wstring& text, double durationSeconds, const std::function<void(const std::wstring&)>& accepted);
	};
}
