#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Controls/Buttons.h"
#include "Core/Control.h"






/*
	A short look around for those who open their first project. It darkens the editor, leaves one part of it bright and says what it's for.
	It can be left at any time, and the menu shows it again.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	struct TourStep
	{
		std::vector<const Control*> targets; // The first visible one is shown. None of them: the text stands in the middle.
		std::wstring title;
		std::wstring text;
	};




	class EditorTour : public Control
	{
	private:
		static constexpr float cardWidth = 340.0f;
		static constexpr float cardPadding = 18.0f;

		std::vector<TourStep> steps;
		int step = 0;
		Rect card;
		Button* skipButton = nullptr;
		Button* backButton = nullptr;
		Button* nextButton = nullptr;

		Rect GetTargetBounds() const;
		void ShowStep(int index);
		void Layout();


	public:
		std::function<void()> onEnded;


		EditorTour();

		void Start(std::vector<TourStep> newSteps);
		void End();
		bool HandleKey(int virtualKey); // The keys that turn the pages, before the hotkeys of the editor get them.

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;
		bool OnKeyDown(const KeyEventArgs& e) override;
		bool OnChildKeyDown(const KeyEventArgs& e) override;
	};
}
