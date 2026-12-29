#pragma once
#include <functional>
#include <vector>

#include "EditorLibrary.h"






namespace QuickCut
{
	/*
		Everything that's said as running text. A click goes to a word, a part that's marked can be cut out of the video with the key Delete.
		The words come from the subtitles that were made from speech.
	*/
	class EditorTranscript : public EditorScrollView
	{
	private:
		struct Word
		{
			std::wstring text;
			double startSeconds = 0.0;
			double endSeconds = 0.0;
			bool isParagraph = false; // It begins a new line.
			Rect bounds;              // Without the scrolling.
		};

		std::vector<Word> words;
		int anchor = -1;
		int last = -1;
		int current = -1;
		bool isDragging = false;

		void Arrange();
		int WordAt(Point point) const;


	public:
		std::function<void(double)> onSeek;
		std::function<void(const std::vector<std::pair<double, double>>&)> onRemoved;


		EditorTranscript();

		void SetItems(const std::vector<TimelineItem>& items);
		void SetTime(double seconds);
		bool HasWords() const;
		bool HasSelection() const;
		void ClearSelection();
		void RemoveSelection();

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		bool OnKeyDown(const KeyEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};
}
