#pragma once
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "PropertyList.h"






/*
	What the settings of clips, texts and transitions have in common: tabs with pages, the list of rows below them
	and at the bottom a row that stays in sight and the buttons.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	class EditorCommandButton;




	class EditorSettingsPanel : public Control
	{
	private:
		static constexpr float tabHeight = 40.0f;
		static constexpr float footerHeight = 48.0f;

		std::set<std::wstring> closedSections;
		EditorPropertyList* pinnedList = nullptr;
		std::vector<EditorCommandButton*> footerButtons;
		int selectedTab = 0;
		std::vector<int> selectedPages;
		float tabScroll = 0.0f;
		int hotTab = -1;
		int hotPage = -1;

		std::vector<Rect> GetTabBounds() const;
		Rect GetPageBounds(int index, int count) const;
		float GetListTop() const;
		bool HasFooter() const;
		void SelectPage(int tab, int page);


	protected:
		struct TabInfo
		{
			const wchar_t* name; // English, for Tr.
			std::vector<std::pair<const wchar_t*, int>> pages;
		};

		EditorPropertyList* list = nullptr;
		std::vector<PropertyRow> rows;
		std::vector<PropertyRow> pinnedRows; // Below the list, they don't scroll with it.
		int changeCount = 0;                 // Everything between two presses of the mouse is undone together.

		virtual std::vector<TabInfo> GetTabs() const = 0;
		virtual void BuildRows() = 0;
		virtual void OnPageChanged();

		int GetPageNumber() const;
		bool ShowPageNumber(int page);
		void ShowSectionOf(int page, const std::wstring& name); // Opens the page and scrolls to the heading.
		void KeepPage(int page);             // After the tabs have changed: stays on the page if there still is one.
		void UpdateRows(bool isOtherPage);
		void Layout();
		void FocusTextRow();
		EditorCommandButton* AddFooterButton();

		/* Every one of them adds a row and returns it. */
		PropertyRow& AddRow(PropertyRowKind kind, const std::wstring& name);
		PropertyRow& AddSection(const std::wstring& name);
		void AddDivider();
		void AddNote(const std::wstring& text);
		static PropertyNumber CreatePlainNumber(float value, float minimum, float maximum, float defaultValue, int decimalPlaces, const std::wstring& unit, const std::function<void(float)>& onChanged);


	public:
		EditorSettingsPanel();

		void UpdateTexts();

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};




	/* A circle with a line through it, for a tile that means nothing. */
	void PaintNoneTile(Graphics& graphics, const Rect& area, Color background);
}
