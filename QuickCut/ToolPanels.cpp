#include "ToolPanels.h"

#include "Core/Rendering.h"
#include "Core/Typography.h"
#include "Core/Window.h"
#include "Editor.h"
#include "Language.h"






QuickCut::EditorToolPopup::EditorToolPopup(const std::function<std::vector<PropertyRow>(EditorToolPopup&)>& build)
{
	buildRows = build;
	list = Add(std::make_unique<EditorPropertyList>());
	list->SetRows(buildRows(*this), true);
	list->SetBounds(ContentLeft(), ContentTop() + 4.0f, listWidth, 400.0f);
	float height = std::max(40.0f, std::min(460.0f, list->GetPreferredHeight()));
	list->SetBounds(ContentLeft(), ContentTop() + 4.0f, listWidth, height);
	SetBounds(0.0f, 0.0f, ContentLeft() * 2.0f + listWidth, ContentTop() * 2.0f + height + 8.0f);
}

QuickCut::EditorToolPopup::~EditorToolPopup()
{
	if (onClosed)
		onClosed();
}

void QuickCut::EditorToolPopup::Refresh()
{
	list->SetRows(buildRows(*this), false);
}

void QuickCut::EditorToolPopup::FocusText()
{
	list->FocusText();
}

bool QuickCut::EditorToolPopup::OnChildKeyDown(const KeyEventArgs& e)
{
	if (e.virtualKey != VK_RETURN || window == nullptr)
		return Popup::OnChildKeyDown(e);

	window->ClosePopup(this);
	return true;
}




QuickCut::EditorTimelineTabs::EditorTimelineTabs()
{
	focusable = true;
	navigatesParts = true;
	cursor = CursorType::Arrow;
}

void QuickCut::EditorTimelineTabs::SetTabs(const std::vector<std::wstring>& newNames, int newSelected)
{
	names = newNames;
	selected = newSelected;

	/* The open one is always in sight. */
	std::vector<Rect> tabs = GetTabs();
	if (selected >= 0 && selected < (int)names.size() && bounds.width > 0.0f)
	{
		const Rect& tab = tabs[(size_t)selected];
		if (tab.Right() > bounds.width)
			scroll += tab.Right() - bounds.width;
		else if (tab.x < 0.0f)
			scroll += tab.x;
	}
	Invalidate();
}

std::vector<LightWinUI3::Rect> QuickCut::EditorTimelineTabs::GetTabs() const
{
	std::vector<Rect> tabs;
	Font font = Typography::GetFont(TextStyle::Caption);
	float x = -scroll;
	for (const std::wstring& name : names)
	{
		float width = std::min(220.0f, std::ceil(Graphics::MeasureText(name, font).width) + 44.0f);
		tabs.push_back(Rect(x, 0.0f, width, bounds.height));
		x += width + 2.0f;
	}
	tabs.push_back(Rect(x + 2.0f, 1.0f, bounds.height - 2.0f, bounds.height - 2.0f));
	return tabs;
}

LightWinUI3::Rect QuickCut::EditorTimelineTabs::GetMenuBounds(const Rect& tab)
{
	return Rect(tab.Right() - 27.0f, tab.y + (tab.height - 22.0f) * 0.5f, 22.0f, 22.0f);
}

int QuickCut::EditorTimelineTabs::TabAt(Point point) const
{
	std::vector<Rect> tabs = GetTabs();
	for (int i = 0; i < (int)tabs.size(); i++)
	{
		if (tabs[(size_t)i].Contains(point))
			return i;
	}
	return -1;
}

void QuickCut::EditorTimelineTabs::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color surface = GetSurfaceColor();
	graphics.PushClip(GetLocalBounds());
	std::vector<Rect> tabs = GetTabs();
	for (int i = 0; i < (int)tabs.size(); i++)
	{
		const Rect& tab = tabs[(size_t)i];
		bool isNew = i == (int)names.size();
		bool isOpen = i == selected && isNew == false;
		Color fill = isOpen ? palette.cardBackground : i == hot ? palette.subtleFillSecondary : Color::Transparent();
		graphics.FillRoundedRectangle(fill, tab, 6.0f);
		Color tabSurface = Rendering::Compose(fill, surface);
		Color color = Rendering::Compose(isOpen || i == hot ? palette.textPrimary : palette.textSecondary, tabSurface);
		if (isNew)
		{
			PaintEditorGlyph(graphics, EditorGlyph::Add, Point(tab.x + tab.width * 0.5f, tab.y + tab.height * 0.5f), 16.0f, color);
			continue;
		}

		if (isOpen)
			graphics.DrawRoundedRectangle(palette.cardStroke, tab.Inflate(-0.5f, -0.5f), 6.0f, 1.0f);
		graphics.DrawText(names[(size_t)i], Typography::GetFont(TextStyle::Caption), Rect(tab.x + 12.0f, tab.y, tab.width - 42.0f, tab.height), color, tabSurface);
		Rect menu = GetMenuBounds(tab);
		PaintEditorGlyph(graphics, EditorGlyph::Menu, Point(menu.x + 11.0f, menu.y + 11.0f), 14.0f, color);
	}
	graphics.PopClip();
}

void QuickCut::EditorTimelineTabs::OnMouseMove(const MouseEventArgs& e)
{
	int tab = TabAt(e.location);
	toolTipText = tab == (int)names.size() ? Tr(L"New timeline") : tab >= 0 ? names[(size_t)tab] : L"";
	if (tab == hot)
		return;

	hot = tab;
	Invalidate();
}

void QuickCut::EditorTimelineTabs::OnMouseLeave()
{
	hot = -1;
	Invalidate();
}

bool QuickCut::EditorTimelineTabs::OnMouseDown(const MouseEventArgs& e)
{
	pressed = TabAt(e.location);
	return true;
}

void QuickCut::EditorTimelineTabs::OnMouseUp(const MouseEventArgs& e)
{
	int tab = TabAt(e.location);
	bool isClick = tab >= 0 && tab == pressed;
	pressed = -1;
	if (isClick == false)
		return;

	Rect bounds = GetTabs()[(size_t)tab];
	if (tab == (int)names.size())
		onAdded();
	else if (GetMenuBounds(bounds).Contains(e.location))
		onMenu(tab, LocalToWindow(Point(bounds.Right() - 27.0f, bounds.Bottom() + 2.0f)));
	else if (tab != selected)
		onChosen(tab);
}

bool QuickCut::EditorTimelineTabs::OnMouseWheel(const MouseEventArgs& e)
{
	Rect last = GetTabs().back();
	float longest = std::max(0.0f, last.Right() + scroll - bounds.width);
	scroll = std::max(0.0f, std::min(longest, scroll - e.wheelDelta * 60.0f));
	Invalidate();
	return true;
}

bool QuickCut::EditorTimelineTabs::OnContextMenu(Point windowPoint)
{
	int tab = TabAt(WindowToLocal(windowPoint));
	if (tab >= 0 && tab < (int)names.size())
		onMenu(tab, windowPoint);
	return true;
}




QuickCut::EditorVoicePanel::EditorVoicePanel()
{
	showsHover = false;
	focusable = true;
	navigatesParts = true;
	levels.assign(levelCount, 0.0f);
	closeButton = Add(std::make_unique<EditorIconButton>(EditorGlyph::Close, 14.0f));
	closeButton->onClick = [this]()
	{
		if (onClosed)
			onClosed();
	};
	list = Add(std::make_unique<EditorPropertyList>());
	UpdateRows();
}

void QuickCut::EditorVoicePanel::UpdateTexts()
{
	UpdateRows();
	Invalidate();
}

void QuickCut::EditorVoicePanel::SetDevices(const std::vector<std::wstring>& newDevices)
{
	devices = newDevices;
	if (options.device >= (int)devices.size())
		options.device = -1;
	UpdateRows();
}

void QuickCut::EditorVoicePanel::SetState(bool isNowRecording, int newCountdown, double newSeconds, float level)
{
	bool isOther = isNowRecording != isRecording || newCountdown != countdown;
	if (isOther == false && isRecording == false)
		return;

	if (isNowRecording && isRecording == false)
		levels.assign(levelCount, 0.0f);
	isRecording = isNowRecording;
	countdown = newCountdown;
	seconds = newSeconds;
	if (isRecording)
	{
		levels.erase(levels.begin());
		levels.push_back(level);
	}
	if (isOther)
		UpdateRows();
	Invalidate();
}

float QuickCut::EditorVoicePanel::GetPreferredHeight() const
{
	return headerHeight + stageHeight + list->GetPreferredHeight() + 12.0f;
}

void QuickCut::EditorVoicePanel::UpdateRows()
{
	std::vector<PropertyRow> rows;
	bool isFree = isRecording == false && countdown == 0;
	PropertyRow device;
	device.kind = PropertyRowKind::Choice;
	device.name = Tr(L"Input device");
	device.isEnabled = isFree;
	device.options.push_back(Tr(L"Default of Windows"));
	device.options.insert(device.options.end(), devices.begin(), devices.end());
	device.selectedIndex = options.device + 1;
	device.onChosen = [this](int index)
	{
		options.device = index - 1;
		UpdateRows();
	};
	rows.push_back(device);

	PropertyRow volume;
	volume.name = Tr(L"Recording volume");
	volume.isEnabled = isFree;
	PropertyNumber number;
	number.value = options.volume;
	number.maximum = 300.0f;
	number.defaultValue = 100.0f;
	number.unit = L"%";
	number.onChanged = [this](float value)
	{
		options.volume = value;
		UpdateRows();
	};
	volume.numbers.push_back(number);
	rows.push_back(volume);

	auto addToggle = [&](const std::wstring& name, const std::wstring& hint, bool VoiceOptions::* value)
	{
		PropertyRow row;
		row.kind = PropertyRowKind::Toggle;
		row.name = name;
		row.hint = hint;
		row.isEnabled = isFree;
		row.isCheckable = true;
		row.isChecked = options.*value;
		row.onChecked = [this, value](bool isOn)
		{
			options.*value = isOn;
			UpdateRows();
		};
		rows.push_back(row);
	};
	addToggle(Tr(L"Mute the project"), Tr(L"Without headphones the microphone would hear it."), &VoiceOptions::isProjectMuted);
	addToggle(Tr(L"Enhance the voice"), Tr(L"Clearer and with less noise. It can be changed later."), &VoiceOptions::isEnhanced);
	addToggle(Tr(L"Count down"), L"", &VoiceOptions::isCountedDown);
	list->SetRows(rows, false);
}

LightWinUI3::Rect QuickCut::EditorVoicePanel::GetButtonBounds() const
{
	const float size = 52.0f;
	return Rect((bounds.width - size) * 0.5f, headerHeight + 6.0f, size, size);
}

void QuickCut::EditorVoicePanel::OnBoundsChanged()
{
	closeButton->SetBounds(bounds.width - 40.0f, 8.0f, 30.0f, 30.0f);
	float top = headerHeight + stageHeight;
	list->SetBounds(4.0f, top, std::max(0.0f, bounds.width - 8.0f), std::max(0.0f, bounds.height - top - 8.0f));
}

void QuickCut::EditorVoicePanel::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color fill = palette.flyoutBackground;
	Rect area = GetLocalBounds();
	graphics.FillRoundedRectangle(fill, area, 8.0f);
	graphics.DrawRoundedRectangle(palette.flyoutStroke, area.Inflate(-0.5f, -0.5f), 8.0f, 1.0f);
	graphics.DrawText(Tr(L"Voice-over"), Typography::GetFont(TextStyle::BodyStrong), Rect(16.0f, 0.0f, bounds.width - 64.0f, headerHeight), palette.textPrimary, fill);

	/* A red dot starts it, a red square ends it. */
	Rect button = GetButtonBounds();
	Point center(button.x + button.width * 0.5f, button.y + button.height * 0.5f);
	Color red = isButtonPressed ? Color::FromArgb(255, 190, 44, 52) : isButtonHot ? Color::FromArgb(255, 246, 84, 90) : Color::FromArgb(255, 232, 62, 70);
	graphics.DrawCircle(Rendering::Compose(palette.controlStrongStrokeDefault, fill), center, button.width * 0.5f - 1.0f, 2.0f);
	if (isRecording || countdown > 0)
		graphics.FillRoundedRectangle(red, Rect(center.x - 10.0f, center.y - 10.0f, 20.0f, 20.0f), 4.0f);
	else
		graphics.FillCircle(red, center, button.width * 0.5f - 6.0f);

	int total = (int)seconds;
	wchar_t time[32] = {};
	swprintf(time, 32, L"%02d:%02d.%d", total / 60, total % 60, (int)((seconds - total) * 10.0));
	std::wstring text = countdown > 0 ? Tr(L"Starts in") + L" " + std::to_wstring(countdown) : isRecording ? std::wstring(time) : Tr(L"Click to record from the playhead on");
	TextFormat format;
	format.horizontal = TextHorizontalAlignment::Center;
	graphics.DrawText(text, Typography::GetFont(TextStyle::Caption), Rect(8.0f, button.Bottom() + 6.0f, bounds.width - 16.0f, 20.0f), isRecording ? palette.textPrimary : palette.textSecondary, fill, format);

	float step = 6.0f;
	float left = (bounds.width - levelCount * step) * 0.5f;
	float middle = button.Bottom() + 42.0f;
	for (int i = 0; i < levelCount; i++)
	{
		float height = isRecording ? std::max(3.0f, std::sqrt(levels[(size_t)i]) * 26.0f) : 3.0f;
		graphics.FillRoundedRectangle(isRecording && height > 3.0f ? palette.accentDefault : Rendering::Compose(palette.controlStrongStrokeDefault, fill), Rect(left + i * step, middle - height * 0.5f, 3.0f, height), 1.5f);
	}
}

void QuickCut::EditorVoicePanel::OnMouseMove(const MouseEventArgs& e)
{
	bool isHot = GetButtonBounds().Contains(e.location);
	toolTipText = isHot ? Tr(isRecording || countdown > 0 ? L"Stop" : L"Record the microphone") : L"";
	if (isHot == isButtonHot)
		return;

	isButtonHot = isHot;
	Invalidate();
}

void QuickCut::EditorVoicePanel::OnMouseLeave()
{
	isButtonHot = false;
	Invalidate();
}

bool QuickCut::EditorVoicePanel::OnMouseDown(const MouseEventArgs& e)
{
	isButtonPressed = GetButtonBounds().Contains(e.location);
	Invalidate();
	return true;
}

void QuickCut::EditorVoicePanel::OnMouseUp(const MouseEventArgs& e)
{
	bool isClick = isButtonPressed && GetButtonBounds().Contains(e.location);
	isButtonPressed = false;
	Invalidate();
	if (isClick && onToggled)
		onToggled();
}

bool QuickCut::EditorVoicePanel::OnMouseWheel(const MouseEventArgs&)
{
	return true; // What's below it stays where it is.
}

void QuickCut::EditorTimelineTabs::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::TabList;
	element.name = Tr(L"Timeline");
}

int QuickCut::EditorTimelineTabs::GetAccessiblePartCount() const
{
	return (int)names.size() + 1;
}

void QuickCut::EditorTimelineTabs::DescribePart(int part, AccessibleElement& element) const
{
	bool isNew = part == (int)names.size();
	element.role = isNew ? AccessibleRole::Button : AccessibleRole::Tab;
	element.name = isNew ? Tr(L"New timeline") : names[(size_t)part];
	element.canClick = true;
	if (isNew == false)
		element.selectState = part == selected ? 1 : 0;
	element.bounds = GetTabs()[(size_t)part];
}

void QuickCut::EditorVoicePanel::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Dialog;
	element.name = Tr(L"Voice-over");
}

int QuickCut::EditorVoicePanel::GetAccessiblePartCount() const
{
	return 1;
}

void QuickCut::EditorVoicePanel::DescribePart(int part, AccessibleElement& element) const
{
	element.role = AccessibleRole::Button;
	element.canClick = true;
	element.name = Tr(isRecording || countdown > 0 ? L"Stop" : L"Record the microphone");
	element.bounds = GetButtonBounds();
}
