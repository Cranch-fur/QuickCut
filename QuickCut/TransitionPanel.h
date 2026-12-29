#pragma once
#include "Looks.h"
#include "SettingsPanel.h"






/* The settings of the transition that's selected on the timeline. */
namespace QuickCut
{
	using namespace LightWinUI3;

	class EditorTransitionPanel : public EditorSettingsPanel
	{
	private:
		LookTransition transition = LookTransition::Fade;
		float seconds = 0.6f;
		float longest = 3.0f;
		int clipId = 0;
		EditorCommandButton* applyButton = nullptr;
		EditorCommandButton* removeButton = nullptr;

		std::vector<TabInfo> GetTabs() const override;
		void BuildRows() override;


	public:
		std::function<void(const std::wstring&, LookTransition, float)> onChanged; // The name of the change, equal ones after each other are undone together.
		std::function<void()> onApplyToAll;


		EditorTransitionPanel();

		void SetTransition(int newClipId, LookTransition newTransition, float newSeconds, float newLongest);
	};
}
