#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Controls/Popup.h"
#include "Core/Window.h"
#include "Language.h"


/*
	Keyboard shortcuts of QuickCut: the action catalogue, the editable binding presets and the
	"Keyboard shortcuts" dialog with the Timeline / Player / Main / Other tabs.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class HotkeyCategory
	{
		Timeline,
		Player,
		Main,
		Other,
	};




	enum class HotkeyAction
	{
		None,
		Split,
		SplitAll,
		MagnetMainTrack,
		SnapToggle,
		ZoomIn,
		ZoomOut,
		ZoomScroll,
		ScrollVertical,
		ScrollHorizontal,
		ExtractAudio,
		PrevFrame,
		NextFrame,
		FirstFrame,
		LastFrame,
		LastTrimPoint,
		NextTrimPoint,
		Deselect,
		SpeedPanel,
		VolumeUp,
		VolumeDown,
		SlideLeft,
		SlideStop,
		SlideRight,
		DeleteLeft,
		DeleteRight,
		AddKeyframe,
		StepForward,
		StepBackward,
		FitTimeline,
		Freeze,
		OpenFileFolder,
		VoiceOver,
		PlayPause,
		ToggleFullscreen,
		ZoomPlayerIn,
		ZoomPlayerOut,
		ZoomPlayerFit,
		Copy,
		Cut,
		Paste,
		CopyParams,
		PasteAttributes,
		DeleteItem,
		Undo,
		Redo,
		ImportMedia,
		ExportFrame,
		Export,
		NewProject,
		ToggleMediaPanel,
		Exit,
		Fullscreen,
		ExitFullscreen,
		Save,
		ToggleClip,
		SelectRange,
		SelectTool,
		SplitTool,
		SelectLeft,
		SelectRight,
		Marker,
		ToggleAxis,
		ToggleLink,
		OpenProject,
		SaveAs,
		Group,
		Ungroup,
		Compound,
		PreparePreview,
		SelectEverything,
		SlipTool,
		SlideTool,
	};




	/* Virtual key codes used for shortcuts that are not ordinary keyboard keys. */
	enum class HotkeySpecialKey
	{
		None = 0,
		Scroll = 0x2F0,
		HoldControl = 0x2F1,
		MouseLeft = 0x2F2,
	};




	struct HotkeyBinding
	{
		bool control = false;
		bool shift = false;
		bool alt = false;
		int key = 0;

		bool IsAssigned() const;
		bool operator==(const HotkeyBinding& other) const;
		bool operator!=(const HotkeyBinding& other) const;
	};




	struct HotkeyActionInfo
	{
		HotkeyAction action;
		HotkeyCategory category;
		std::wstring label; // English.
		HotkeyBinding defaultBinding;

		std::wstring GetLabel() const { return Tr(this->label.c_str()); }
	};




	const std::vector<HotkeyActionInfo>& GetHotkeyActions();
	int GetHotkeyActionIndex(HotkeyAction action);
	std::wstring GetHotkeyCategoryName(HotkeyCategory category);
	std::wstring GetHotkeyKeyLabel(int key);
	std::wstring FormatHotkeyBinding(const HotkeyBinding& binding, bool compact = false);
	bool IsHotkeyModifierKey(int virtualKey);
	bool HotkeyBindingMatches(const HotkeyBinding& binding, const KeyEventArgs& e);
	HotkeyBinding HotkeyBindingFromKeyEvent(const KeyEventArgs& e);




	/* The profiles of the keyboard shortcuts. Every one can be changed and brings its own keys back when it's reset. */
	enum class HotkeyProfile
	{
		QuickCut,
		Premiere,
		Resolve,
		Own, // Starts with the keys of QuickCut.
		Count,
	};




	/* Keyboard shortcut profiles: editable binding tables, one active at a time. */
	class HotkeySettings
	{
	private:
		static constexpr int presetCount = (int)HotkeyProfile::Count;
		int activePreset = 0;
		std::vector<HotkeyBinding> presets[presetCount];

		static const std::vector<HotkeyBinding>& GetDefaults(int preset);
		void EnsureSized();


	public:
		static std::function<void()> onImported; // The file was changed from outside, whoever has a copy has to load it again.


		HotkeySettings();

		int GetPreset() const;
		void SetPreset(int preset);
		static int GetPresetCount();
		static std::wstring GetPresetName(int preset);

		HotkeyBinding GetBinding(HotkeyAction action) const;
		const HotkeyBinding& GetBindingAt(int actionIndex) const;
		void SetBinding(int actionIndex, const HotkeyBinding& binding, bool clearConflicts = true);
		void ClearBinding(int actionIndex);
		int FindConflict(int actionIndex, const HotkeyBinding& binding) const;
		int FindAction(const KeyEventArgs& e) const;
		void ResetCategory(HotkeyCategory category);
		void ResetAll();

		/* They're kept in %APPDATA%\QuickCut. */
		void Load();
		void Save() const;

		/* Together with the settings of the program, in a file for another computer. */
		static bool Export(const std::wstring& path);
		static bool Import(const std::wstring& path); // False when there are none in it.

		bool operator==(const HotkeySettings& other) const;
		bool operator!=(const HotkeySettings& other) const;
	};




	/*
		The "Keyboard shortcuts" dialog: category tabs, preset selector, a scrollable two-column list of actions
		with key caps and a capture mode, plus Reset / Save / Cancel buttons. It is a single custom painted popup.
	*/
	class HotkeysDialog : public Popup
	{
	private:
		struct RowLayout
		{
			int leftAction = -1;
			int rightAction = -1;
			float top = 0.0f;
			float height = 0.0f;
		};

		float contentWidth = 800.0f;             // Less in a narrow window.
		static constexpr float maxListHeight = 444.0f;
		float listHeightLimit = maxListHeight; // Less in a low window.
		static constexpr float rowLineHeight = 17.0f;
		static constexpr float rowMinHeight = 36.0f;
		static constexpr float panelTop = 92.0f;
		static constexpr float panelSide = 16.0f;
		static constexpr float panelPadding = 8.0f;
		static constexpr float keyAreaWidth = 140.0f;
		static constexpr float fieldWidth = 140.0f;
		static constexpr float clearWidth = 22.0f;
		static constexpr float scrollBarWidth = 6.0f;

		HotkeySettings original;
		HotkeySettings working;
		HotkeyCategory activeCategory = HotkeyCategory::Timeline;
		bool presetOpen = false;
		int presetHot = -1;
		float scrollY = 0.0f;
		int hotPart = 0;
		int hotAction = -1;
		int hotCategory = -1;
		int hotFooter = -1;
		int hotPresetOption = -1;
		bool hotClear = false;
		int pressedPart = 0;
		int pressedAction = -1;
		int pressedCategory = -1;
		int pressedFooter = -1;
		int pressedPresetOption = -1;
		bool pressedClear = false;
		int captureAction = -1;
		bool isDraggingScroll = false;
		float dragGrabOffset = 0.0f;

		std::vector<int> GetCategoryActions(HotkeyCategory category) const;
		mutable std::map<std::wstring, std::vector<std::wstring>> wrappedLabels;
		const std::vector<std::wstring>& WrapLabel(const std::wstring& text, float maxWidth) const;
		std::vector<RowLayout> BuildRows(HotkeyCategory category, float& totalHeight) const;
		float GetLabelWidth() const;
		float GetPanelHeight() const;
		float GetContentHeight() const;
		float GetMaxScroll() const;
		void SetScroll(float value);
		void UpdateDialogHeight();
		bool IsDirty() const;

		Rect GetCloseBounds() const;
		Rect GetTabBounds(int index) const;
		int GetTabAt(Point point) const;
		Rect GetPresetBounds() const;
		Rect GetPresetOptionBounds(int index) const;
		Rect GetPanelBounds() const;
		Rect GetListBounds() const;
		float GetDividerX() const;
		Rect GetColumnRowBounds(bool rightColumn, const RowLayout& row) const;
		Rect GetKeyAreaBounds(bool rightColumn, const Rect& rowBounds) const;
		Rect GetFieldBounds(bool rightColumn, const Rect& rowBounds) const;
		Rect GetClearBounds(bool rightColumn, const Rect& rowBounds) const;
		Rect GetFooterButtonBounds(int index) const;
		int GetFooterButtonAt(Point point) const;
		Rect GetScrollTrackBounds() const;
		Rect GetScrollThumbBounds() const;
		int FindRowIndexForAction(const std::vector<RowLayout>& rows, int actionIndex) const;
		int RowActionAt(Point point, bool& onClear, Rect& rowBounds) const;

		void SelectCategory(HotkeyCategory category);
		void SelectPreset(int preset);
		void BeginCapture(int actionIndex);
		void CancelCapture();
		void FinishCapture(const HotkeyBinding& binding);
		void ClearAction(int actionIndex);
		void PerformClose();

		void PaintTab(Graphics& graphics, int index, const Rect& bounds, bool selected, bool hot, bool pressed, Color surface);
		void PaintKeycaps(Graphics& graphics, const HotkeyBinding& binding, const Rect& area);
		void PaintMouseKeycap(Graphics& graphics, const Rect& bounds);
		void PaintRowContent(Graphics& graphics, int actionIndex, const Rect& rowBounds, bool rightColumn, bool hot, bool capturing, Color surface);
		void PaintFooterButton(Graphics& graphics, const Rect& bounds, const std::wstring& text, bool accent, bool enabled, bool hot, bool pressed, Color surface);
		void PaintPresetDropdown(Graphics& graphics, Color surface);
		void PaintTooltip(Graphics& graphics, Color surface);


	public:
		std::function<void(const HotkeySettings&)> onSave;


		explicit HotkeysDialog(const HotkeySettings& settings);

		void FitInto(Size client);
		void ShowAt(Window* window);
		const HotkeySettings& GetWorkingSettings() const;

		void OnThemeChanged() override;
		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;
		bool OnKeyDown(const KeyEventArgs& e) override;
		bool OnChar(wchar_t character) override;

		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};
}
