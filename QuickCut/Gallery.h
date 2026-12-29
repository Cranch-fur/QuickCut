#pragma once
#include <cwctype>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Core/Window.h"
#include "Controls/Buttons.h"
#include "Controls/ColorPicker.h"
#include "Controls/Containers.h"
#include "Controls/Data.h"
#include "Controls/Menus.h"
#include "Controls/PictureBox.h"
#include "Controls/Ranges.h"
#include "Controls/Selection.h"
#include "Controls/Text.h"
#include "Controls/TextInputs.h"
#include "Controls/Toggles.h"


/*
	The controls gallery of QuickCut: a navigation list on the left, theme buttons in the header and a scrollable page
	with cards of controls in every visual state. The same pages can be rendered to PNG files without a window (--export).
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	class GalleryPage : public Control
	{
	private:
		float columnHeights[2] = {};
		std::vector<Control*> content;
		bool isSyncingScroll = false;

		void ShiftCardChildren(Control* card, float dx, float dy);
		Card* PlaceCardAt(std::unique_ptr<Card> card, float x, float y, float width, float contentHeight);


	public:
		ScrollBar* scrollBar = nullptr;
		float contentHeight = 0.0f;
		float scrollY = 0.0f;

		GalleryPage();

		void BeginLayout();
		Card* AddCard(std::unique_ptr<Card> card, float contentWidth, float contentHeight, bool fullWidth);
		Card* PlaceCard(std::unique_ptr<Card> card, float x, float y, float width, float contentHeight);
		Control* AddDirect(std::unique_ptr<Control> control, float x, float y, float width, float height);
		void FinishLayout();
		void SetScroll(float value);

		void OnPaint(Graphics& graphics) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;
	};




	/* Mock timeline strip of the editor preview: ruler, three tracks with clips and a draggable playhead. */
	class TimelineView : public Control
	{
	private:
		float playhead = 0.34f;
		float GetTrackLeft() const;
		float GetTrackWidth() const;


	public:
		TimelineView();

		float GetPlayhead() const;
		void SetPlayhead(float value);

		void OnPaint(Graphics& graphics) override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseMove(const MouseEventArgs& e) override;
	};




	class Gallery : public Control
	{
	private:
		Window* window = nullptr;
		ListBox* navigation = nullptr;
		GalleryPage* page = nullptr;
		Label* titleLabel = nullptr;
		Button* homeButton = nullptr;
		std::vector<Button*> themeButtons;
		int currentGroup = 0;
		bool isBuilt = false;

		void RebuildPage();


	public:
		std::function<void()> onBackToHome;


		explicit Gallery(Window* window);

		void Build();
		void SelectGroup(int index);
		int GetCurrentGroup() const;

		static std::vector<std::wstring> GetGroupNames();
		static bool ExportGroup(const std::wstring& group, ThemeMode mode, const std::wstring& pngPath);
		static bool ExportAll(const std::wstring& folder, const std::vector<std::wstring>& groups);

		void OnBoundsChanged() override;
	};
}
