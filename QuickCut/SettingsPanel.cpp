#include "SettingsPanel.h"

#include <algorithm>
#include <cmath>

#include "Core/Window.h"
#include "Editor.h"






void QuickCut::PaintNoneTile(Graphics& graphics, const Rect& area, Color background)
{
	Color color = Rendering::Compose(Theme::GetPalette().textSecondary, background);
	Point center(area.x + area.width * 0.5f, area.y + area.height * 0.5f);
	graphics.DrawCircle(color, center, 10.0f, 1.6f);
	graphics.DrawLine(color, Point(center.x - 7.0f, center.y - 7.0f), Point(center.x + 7.0f, center.y + 7.0f), 1.6f);
}




QuickCut::EditorSettingsPanel::EditorSettingsPanel()
{
	showsHover = false;
	focusable = true;
	navigatesParts = true;
	list = Add(std::make_unique<EditorPropertyList>());
	list->onChangeStarted = [this]() { changeCount++; };
	pinnedList = Add(std::make_unique<EditorPropertyList>());
	pinnedList->onChangeStarted = [this]() { changeCount++; };
	pinnedList->visible = false;
}

QuickCut::EditorCommandButton* QuickCut::EditorSettingsPanel::AddFooterButton()
{
	footerButtons.push_back(Add(std::make_unique<EditorCommandButton>(L"", EditorGlyph::None, EditorButtonStyle::Standard)));
	footerButtons.back()->visible = false;
	return footerButtons.back();
}

int QuickCut::EditorSettingsPanel::GetPageNumber() const
{
	std::vector<TabInfo> tabs = GetTabs();
	size_t index = (size_t)std::min(selectedTab, (int)tabs.size() - 1);
	int page = index < selectedPages.size() ? selectedPages[index] : 0;
	return tabs[index].pages[(size_t)std::min(page, (int)tabs[index].pages.size() - 1)].second;
}

void QuickCut::EditorSettingsPanel::OnPageChanged()
{
}

void QuickCut::EditorSettingsPanel::SelectPage(int tab, int page)
{
	if ((int)selectedPages.size() <= tab)
		selectedPages.resize((size_t)tab + 1);
	selectedTab = tab;
	if (page >= 0)
		selectedPages[(size_t)tab] = page;
	UpdateRows(true);
	Layout();
	OnPageChanged();
}

bool QuickCut::EditorSettingsPanel::ShowPageNumber(int page)
{
	std::vector<TabInfo> tabs = GetTabs();
	for (int i = 0; i < (int)tabs.size(); i++)
	{
		for (int j = 0; j < (int)tabs[(size_t)i].pages.size(); j++)
		{
			if (tabs[(size_t)i].pages[(size_t)j].second != page || GetPageNumber() == page)
				continue;

			SelectPage(i, j);
			return true;
		}
	}

	return false;
}

void QuickCut::EditorSettingsPanel::ShowSectionOf(int page, const std::wstring& name)
{
	ShowPageNumber(page);
	closedSections.erase(std::to_wstring(page) + name);
	UpdateRows(false);
	list->ShowHeader(name);
}

void QuickCut::EditorSettingsPanel::KeepPage(int page)
{
	selectedTab = 0;
	tabScroll = 0.0f;
	selectedPages.assign(selectedPages.size(), 0);
	std::vector<TabInfo> tabs = GetTabs();
	selectedPages.resize(std::max(selectedPages.size(), tabs.size()));
	for (int i = 0; i < (int)tabs.size(); i++)
	{
		for (int j = 0; j < (int)tabs[(size_t)i].pages.size(); j++)
		{
			if (tabs[(size_t)i].pages[(size_t)j].second == page)
			{
				selectedTab = i;
				selectedPages[(size_t)i] = j;
			}
		}
	}
}

void QuickCut::EditorSettingsPanel::UpdateRows(bool isOtherPage)
{
	rows.clear();
	pinnedRows.clear();
	BuildRows();
	pinnedList->visible = pinnedRows.empty() == false;
	pinnedList->SetRows(pinnedRows, isOtherPage);
	list->SetRows(rows, isOtherPage);
	Layout();
	Invalidate();
}

void QuickCut::EditorSettingsPanel::UpdateTexts()
{
	UpdateRows(false);
}

void QuickCut::EditorSettingsPanel::FocusTextRow()
{
	list->FocusText();
}




QuickCut::PropertyRow& QuickCut::EditorSettingsPanel::AddRow(PropertyRowKind kind, const std::wstring& name)
{
	PropertyRow row;
	row.kind = kind;
	row.name = name;
	rows.push_back(row);
	return rows.back();
}

/* A heading that can be closed. The panel remembers which ones are. */
QuickCut::PropertyRow& QuickCut::EditorSettingsPanel::AddSection(const std::wstring& name)
{
	PropertyRow& row = AddRow(PropertyRowKind::Header, name);
	std::wstring key = std::to_wstring(GetPageNumber()) + name;
	row.isExpandable = true;
	row.isExpanded = closedSections.find(key) == closedSections.end();
	row.onExpanded = [this, key]()
	{
		if (closedSections.erase(key) == 0)
			closedSections.insert(key);
		UpdateRows(false);
	};
	return row;
}

void QuickCut::EditorSettingsPanel::AddDivider()
{
	AddRow(PropertyRowKind::Divider, L"");
}

void QuickCut::EditorSettingsPanel::AddNote(const std::wstring& text)
{
	AddRow(PropertyRowKind::Note, L"").hint = text;
}

QuickCut::PropertyNumber QuickCut::EditorSettingsPanel::CreatePlainNumber(float value, float minimum, float maximum, float defaultValue, int decimalPlaces, const std::wstring& unit, const std::function<void(float)>& onChanged)
{
	PropertyNumber number;
	number.value = value;
	number.minimum = minimum;
	number.maximum = maximum;
	number.defaultValue = defaultValue;
	number.decimalPlaces = decimalPlaces;
	number.step = std::pow(10.0f, (float)-decimalPlaces);
	number.unit = unit;
	number.onChanged = onChanged;
	return number;
}




/* When the tabs don't fit beside each other they can be scrolled, the selected one is always in sight. */
std::vector<LightWinUI3::Rect> QuickCut::EditorSettingsPanel::GetTabBounds() const
{
	std::vector<Rect> tabs;
	Font font = Typography::GetFont(TextStyle::Caption);
	std::vector<float> widths;
	float sum = 0.0f;
	for (const TabInfo& tab : GetTabs())
	{
		widths.push_back(std::ceil(Graphics::MeasureText(Tr(tab.name), font).width) + 4.0f);
		sum += widths.back();
	}

	float room = bounds.width - 20.0f;
	float gap = std::max(8.0f, std::min(20.0f, (room - sum) / widths.size()));
	float x = 10.0f - tabScroll;
	for (float width : widths)
	{
		tabs.push_back(Rect(x, 0.0f, width + gap, tabHeight));
		x += width + gap;
	}
	return tabs;
}

LightWinUI3::Rect QuickCut::EditorSettingsPanel::GetPageBounds(int index, int count) const
{
	float width = (bounds.width - 24.0f) / count;
	return Rect(12.0f + index * width, tabHeight + 8.0f, width, 28.0f);
}

float QuickCut::EditorSettingsPanel::GetListTop() const
{
	std::vector<TabInfo> tabs = GetTabs();
	return tabHeight + (tabs[(size_t)std::min(selectedTab, (int)tabs.size() - 1)].pages.size() > 1 ? 40.0f : 2.0f);
}

bool QuickCut::EditorSettingsPanel::HasFooter() const
{
	return std::any_of(footerButtons.begin(), footerButtons.end(), [](const EditorCommandButton* button) { return button->visible; });
}

void QuickCut::EditorSettingsPanel::Layout()
{
	std::vector<Rect> tabs = GetTabBounds();
	if (tabs.empty() == false && bounds.width > 0.0f)
	{
		Rect selected = tabs[(size_t)std::min(selectedTab, (int)tabs.size() - 1)];
		float maximum = std::max(0.0f, tabs.back().Right() + tabScroll - bounds.width + 6.0f);
		if (selected.x < 10.0f)
			tabScroll -= 10.0f - selected.x + (selectedTab > 0 ? 24.0f : 0.0f);
		else if (selected.Right() > bounds.width - 10.0f)
			tabScroll += selected.Right() - bounds.width + 10.0f + (selectedTab + 1 < (int)tabs.size() ? 24.0f : 0.0f);
		tabScroll = std::max(0.0f, std::min(maximum, tabScroll));
	}

	float top = GetListTop();
	float bottom = bounds.height - (HasFooter() ? footerHeight : 4.0f);
	if (pinnedList->visible)
	{
		float width = std::max(20.0f, bounds.width - 4.0f);
		float height = pinnedList->GetPreferredHeight() + 1.0f;
		pinnedList->SetBounds(1.0f, bottom - height, width, height);
		bottom -= height;
	}
	list->SetBounds(1.0f, top, std::max(20.0f, bounds.width - 4.0f), std::max(20.0f, bottom - top));

	/* The first button is the one at the right edge. */
	float x = bounds.width - 12.0f;
	for (EditorCommandButton* button : footerButtons)
	{
		if (button->visible == false)
			continue;

		float width = button->GetPreferredWidth(12.0f);
		x -= width;
		button->SetBounds(x, bounds.height - footerHeight + 10.0f, width, 28.0f);
		x -= 8.0f;
	}
}

void QuickCut::EditorSettingsPanel::OnBoundsChanged()
{
	Layout();
}

void QuickCut::EditorSettingsPanel::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Rect area = GetLocalBounds();
	Color fill = Rendering::Compose(palette.solidBackgroundTertiary, GetParentSurfaceColor());
	surfaceColor = fill;
	graphics.FillRoundedRectangle(fill, area, 6.0f);
	graphics.DrawRoundedRectangle(Rendering::Compose(palette.dividerStroke, fill), area, 6.0f, 1.0f);
	Color line = Rendering::Compose(palette.dividerStroke, fill);
	Font font = Typography::GetFont(TextStyle::Caption);
	TextFormat centered;
	centered.horizontal = TextHorizontalAlignment::Center;

	std::vector<TabInfo> tabs = GetTabs();
	std::vector<Rect> tabBounds = GetTabBounds();
	int selected = std::min(selectedTab, (int)tabs.size() - 1);
	graphics.PushClip(Rect(6.0f, 0.0f, std::max(0.0f, bounds.width - 12.0f), tabHeight));
	for (int i = 0; i < (int)tabs.size(); i++)
	{
		const Rect& tab = tabBounds[(size_t)i];
		Color text = i == selected ? palette.accentTextPrimary : i == hotTab ? palette.textPrimary : palette.textSecondary;
		centered.ellipsis = false;
		graphics.DrawText(Tr(tabs[(size_t)i].name), font, tab, Rendering::Compose(text, fill), fill, centered);
		if (i == selected)
			graphics.FillRoundedRectangle(palette.accentDefault, Rect(tab.x + tab.width * 0.5f - 9.0f, tabHeight - 4.0f, 18.0f, 3.0f), 1.5f);
	}
	graphics.PopClip();
	graphics.FillRectangle(line, Rect(1.0f, tabHeight, std::max(0.0f, bounds.width - 2.0f), 1.0f));

	const std::vector<std::pair<const wchar_t*, int>>& pages = tabs[(size_t)selected].pages;
	centered.ellipsis = true;
	if (pages.size() > 1)
	{
		Rect strip(12.0f, tabHeight + 8.0f, bounds.width - 24.0f, 28.0f);
		Color stripFill = Rendering::Compose(palette.controlAltFillSecondary, fill);
		graphics.FillRoundedRectangle(stripFill, strip, 4.0f);
		for (int i = 0; i < (int)pages.size(); i++)
		{
			Rect button = GetPageBounds(i, (int)pages.size());
			bool isSelected = pages[(size_t)i].second == GetPageNumber();
			Color background = Rendering::Compose(isSelected ? palette.controlFillSecondary : i == hotPage ? palette.subtleFillSecondary : Color::Empty(), stripFill);
			if (isSelected || i == hotPage)
				graphics.FillRoundedRectangle(background, button, 4.0f);
			if (isSelected)
				graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeSecondary, fill), button, 4.0f, 1.0f);
			graphics.DrawText(Tr(pages[(size_t)i].first), font, button.Inflate(-3.0f, 0.0f), Rendering::Compose(isSelected ? palette.textPrimary : palette.textSecondary, background), background, centered);
		}
	}

	if (HasFooter())
		graphics.FillRectangle(line, Rect(1.0f, bounds.height - footerHeight, std::max(0.0f, bounds.width - 2.0f), 1.0f));
	if (pinnedList->visible)
		graphics.FillRectangle(line, Rect(1.0f, pinnedList->bounds.y, std::max(0.0f, bounds.width - 2.0f), 1.0f));
}

void QuickCut::EditorSettingsPanel::OnMouseMove(const MouseEventArgs& e)
{
	std::vector<Rect> tabs = GetTabBounds();
	int tab = -1;
	for (int i = 0; i < (int)tabs.size(); i++)
	{
		if (tabs[(size_t)i].Contains(e.location))
			tab = i;
	}

	int count = (int)GetTabs()[(size_t)std::min(selectedTab, (int)tabs.size() - 1)].pages.size();
	int page = -1;
	for (int i = 0; count > 1 && i < count; i++)
	{
		if (GetPageBounds(i, count).Contains(e.location))
			page = i;
	}

	cursor = tab >= 0 || page >= 0 ? CursorType::Hand : CursorType::Arrow;
	if (tab == hotTab && page == hotPage)
		return;

	hotTab = tab;
	hotPage = page;
	Invalidate();
}

void QuickCut::EditorSettingsPanel::OnMouseLeave()
{
	hotTab = -1;
	hotPage = -1;
	Invalidate();
}

bool QuickCut::EditorSettingsPanel::OnMouseDown(const MouseEventArgs& e)
{
	OnMouseMove(e);
	if (e.button != 1 || (hotTab < 0 && hotPage < 0))
		return false;

	SelectPage(hotTab >= 0 ? hotTab : selectedTab, hotTab >= 0 ? -1 : hotPage);
	return true;
}

/* The wheel above the tabs goes to the next one. */
bool QuickCut::EditorSettingsPanel::OnMouseWheel(const MouseEventArgs& e)
{
	if (e.location.y > tabHeight)
		return false;

	int count = (int)GetTabs().size();
	int next = std::max(0, std::min(count - 1, selectedTab + (e.wheelDelta > 0 ? -1 : 1)));
	if (next != selectedTab)
		SelectPage(next, -1);
	return true;
}

void QuickCut::EditorSettingsPanel::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Group;
	element.name = accessibleName.empty() ? Tr(L"Settings") : accessibleName;
}

/* The tabs, and the pages of the open one. */
int QuickCut::EditorSettingsPanel::GetAccessiblePartCount() const
{
	std::vector<TabInfo> tabs = GetTabs();
	if (tabs.empty())
		return 0;
	int pages = (int)tabs[(size_t)std::min(selectedTab, (int)tabs.size() - 1)].pages.size();
	return (int)tabs.size() + (pages > 1 ? pages : 0);
}

void QuickCut::EditorSettingsPanel::DescribePart(int part, AccessibleElement& element) const
{
	std::vector<TabInfo> tabs = GetTabs();
	int tab = std::min(selectedTab, (int)tabs.size() - 1);
	int page = part - (int)tabs.size();
	element.role = AccessibleRole::Tab;
	if (page < 0)
	{
		element.name = Tr(tabs[(size_t)part].name);
		element.selectState = part == tab ? 1 : 0;
		element.position = part + 1;
		element.count = (int)tabs.size();
		element.bounds = GetTabBounds()[(size_t)part];
		return;
	}
	const std::vector<std::pair<const wchar_t*, int>>& pages = tabs[(size_t)tab].pages;
	element.name = Tr(pages[(size_t)page].first);
	element.selectState = pages[(size_t)page].second == GetPageNumber() ? 1 : 0;
	element.position = page + 1;
	element.count = (int)pages.size();
	element.bounds = GetPageBounds(page, (int)pages.size());
}

void QuickCut::EditorSettingsPanel::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	int tabs = (int)GetTabs().size();
	if (part < 0 || part >= GetAccessiblePartCount())
		return;
	if (action == AccessibleAction::ScrollTo)
	{
		if (activePart != part)
		{
			activePart = part;
			Invalidate();
		}
		return;
	}
	SelectPage(part < tabs ? part : selectedTab, part < tabs ? -1 : part - tabs);
	activePart = part;
}
