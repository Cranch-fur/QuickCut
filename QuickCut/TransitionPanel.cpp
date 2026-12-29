#include "TransitionPanel.h"

#include "Editor.h"






QuickCut::EditorTransitionPanel::EditorTransitionPanel()
{
	applyButton = AddFooterButton();
	applyButton->onClick = [this]()
	{
		if (onApplyToAll)
			onApplyToAll();
	};
	removeButton = AddFooterButton();
	removeButton->onClick = [this]()
	{
		if (onChanged)
			onChanged(L"", LookTransition::None, seconds);
	};
}

std::vector<QuickCut::EditorTransitionPanel::TabInfo> QuickCut::EditorTransitionPanel::GetTabs() const
{
	return { { L"Transition", { { L"Transition", 0 } } } };
}

void QuickCut::EditorTransitionPanel::SetTransition(int newClipId, LookTransition newTransition, float newSeconds, float newLongest)
{
	bool isOther = newClipId != clipId;
	clipId = newClipId;
	transition = newTransition;
	seconds = newSeconds;
	longest = newLongest;
	UpdateRows(isOther);
}

void QuickCut::EditorTransitionPanel::BuildRows()
{
	auto change = [this](LookTransition newTransition, float newSeconds)
	{
		if (onChanged)
			onChanged(L"transition " + std::to_wstring(clipId) + L" " + std::to_wstring(changeCount), newTransition, newSeconds);
	};

	PropertyRow& header = AddSection(Tr(L"Settings of the transition"));
	bool isExpanded = header.isExpanded;
	header.onReset = [this, change]() { change(transition, std::min(longest, ClipLook().transitionSeconds)); };
	if (isExpanded)
	{
		PropertyRow& name = AddRow(PropertyRowKind::Choice, Tr(L"Name"));
		for (int i = 1; i < (int)LookTransition::Count; i++)
			name.options.push_back(Tr(GetLookTransitionName((LookTransition)i)));
		name.selectedIndex = (int)transition - 1;
		name.onChosen = [this, change](int index)
		{
			changeCount++;
			change((LookTransition)(index + 1), seconds);
		};

		PropertyRow& length = AddRow(PropertyRowKind::Slider, Tr(L"Duration"));
		length.numbers.push_back(CreatePlainNumber(std::min(seconds, longest), 0.1f, longest, std::min(longest, ClipLook().transitionSeconds), 2, Tr(L" s"), [this, change](float value) { change(transition, value); }));
		length.numbers.back().step = 0.1f;
		AddNote(Tr(L"The length can also be dragged at the right edge of the transition on the timeline."));
	}

	applyButton->visible = true;
	removeButton->visible = true;
	applyButton->SetText(Tr(L"Apply to all"));
	removeButton->SetText(Tr(L"Remove"));
}
