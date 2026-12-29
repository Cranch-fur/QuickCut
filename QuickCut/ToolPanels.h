#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Controls/Popup.h"
#include "PropertyList.h"






/* What belongs to the tool bar of the timeline: the small windows of its buttons, the tabs of the timelines and the window for a voice-over. */
namespace QuickCut
{
	class EditorCommandButton;
	class EditorIconButton;




	/* Settings below a button. The rows are made again after every change, so a row only has to know its own value. */
	class EditorToolPopup : public Popup
	{
	private:
		static constexpr float listWidth = 268.0f;

		EditorPropertyList* list = nullptr;
		std::function<std::vector<PropertyRow>(EditorToolPopup&)> buildRows;


	public:
		std::function<void()> onClosed;


		explicit EditorToolPopup(const std::function<std::vector<PropertyRow>(EditorToolPopup&)>& build);
		~EditorToolPopup() override;

		void Refresh();
		void FocusText();

		bool OnChildKeyDown(const KeyEventArgs& e) override;
	};




	/* One tab for every timeline of the project. */
	class EditorTimelineTabs : public Control
	{
	private:
		std::vector<std::wstring> names;
		int selected = 0;
		int hot = -1;
		int pressed = -1;
		float scroll = 0.0f;

		std::vector<Rect> GetTabs() const;      // The last one is the button for a new timeline.
		static Rect GetMenuBounds(const Rect& tab);
		int TabAt(Point point) const;


	public:
		std::function<void(int)> onChosen;
		std::function<void()> onAdded;
		std::function<void(int, Point)> onMenu; // In window coordinates.


		EditorTimelineTabs();

		void SetTabs(const std::vector<std::wstring>& newNames, int newSelected);

		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;
		bool OnContextMenu(Point windowPoint) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};




	struct VoiceOptions
	{
		int device = -1;              // -1 = the one Windows prefers.
		float volume = 100.0f;
		bool isProjectMuted = false;
		bool isEnhanced = false;
		bool isCountedDown = true;
	};




	/* The window for a voice-over: the button, how long it's been and how loud it is, and below them the settings. */
	class EditorVoicePanel : public Control
	{
	private:
		static constexpr float headerHeight = 44.0f;
		static constexpr float stageHeight = 128.0f;
		static constexpr int levelCount = 40;

		EditorIconButton* closeButton = nullptr;
		EditorPropertyList* list = nullptr;
		std::vector<std::wstring> devices;
		std::vector<float> levels;    // The last ones, the newest at the end.
		int countdown = 0;
		bool isRecording = false;
		double seconds = 0.0;
		bool isButtonHot = false;
		bool isButtonPressed = false;

		Rect GetButtonBounds() const;
		void UpdateRows();


	public:
		static constexpr float width = 300.0f;

		VoiceOptions options;
		std::function<void()> onToggled;
		std::function<void()> onClosed;


		EditorVoicePanel();

		void UpdateTexts();
		void SetDevices(const std::vector<std::wstring>& newDevices);
		void SetState(bool isNowRecording, int newCountdown, double newSeconds, float level);
		float GetPreferredHeight() const;

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};
}
