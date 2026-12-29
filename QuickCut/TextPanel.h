#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Controls/Popup.h"
#include "SettingsPanel.h"
#include "SpeechVoices.h"






/*
	The settings of the text, subtitle or sticker that's selected on the timeline:
	its font and decoration, bubbles, effects, animations, what it follows in the picture and a voice that reads it.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class TextPage
	{
		Basic,
		Bubble,
		Effects,
		AnimationIn,
		AnimationOut,
		AnimationLoop,
		Tracking,
		Speech,
	};




	/* What the panel can't do by itself. */
	enum class TextCommand
	{
		Track,
		CancelTask,
		SavePreset,
		ListenToVoice,
		CreateSpeech,
		OpenSpeechSettings,
	};




	struct TextContext
	{
		double seconds = 0.0;         // The playhead on the timeline.
		double totalSeconds = 60.0;
		float canvasAspect = 16.0f / 9.0f;
		float taskProgress = -1.0f;   // Of the tracking, negative = nothing is running.
		bool isSpeaking = false;      // A voice is being recorded.
		bool canTrack = false;        // There's a video below the text.
	};




	/* The settings of the voice, they aren't a part of the text. */
	struct SpeechSettings
	{
		std::wstring voice;
		float speed = 1.0f;
		float pitch = 0.0f;
		bool isLengthFitted = true;
	};




	class EditorTextPanel : public EditorSettingsPanel
	{
	private:
		TimelineItem item;    // As it's saved.
		TimelineItem shown;   // With the values it has at the playhead.
		TextContext context;
		std::wstring search;
		int voiceLanguage = 0;
		SpeechSettings speech;
		EditorCommandButton* presetButton = nullptr;

		std::vector<TabInfo> GetTabs() const override;
		void BuildRows() override;
		void OnPageChanged() override;

		bool HasText() const;
		void Change(const std::wstring& name, const std::function<void(TimelineItem&)>& apply);
		void Run(TextCommand command);

		void SetKeys(PropertyRow& row, const std::vector<ItemProperty>& properties);
		PropertyNumber CreateNumber(ItemProperty property);
		PropertyRow& AddHeader(const std::wstring& name, bool TextSettings::* flag, const std::vector<ItemProperty>& properties, const std::function<void(TimelineItem&)>& reset);
		PropertyRow& AddSlider(ItemProperty property, bool isEnabled = true);
		PropertyRow& AddNumbers(const std::wstring& name, const std::vector<ItemProperty>& properties, bool isEnabled = true);
		PropertyRow& AddColor(const std::wstring& name, ItemProperty first, bool isEnabled = true);
		void AddShapes(const std::vector<std::wstring>& names, int selected, bool isEnabled, const std::function<void(Graphics&, const Rect&, Color, int)>& paint, const std::function<void(TimelineItem&, int)>& apply);
		void AddSearch();
		bool IsFound(const wchar_t* name) const;

		void AddFontRows();
		void AddTransformRows();
		void AddDecorationRows();
		void AddTimeRows();
		void AddBubbleRows();
		void AddSpokenRows();
		void AddEffectRows();
		void AddAnimationRows(TextAnimationKind kind);
		void AddTrackingRows();
		void AddSpeechRows();


	public:
		std::function<void(const std::wstring&, const TimelineItem&)> onItemChanged; // The name of the change, equal ones after each other are undone together.
		std::function<void(double)> onSeek;                                          // To a time of the timeline.
		std::function<void(TextCommand)> onCommand;
		std::function<void()> onPageChanged;


		EditorTextPanel();

		void SetItem(const TimelineItem& newItem, const TextContext& newContext);
		int GetItemId() const;
		TextPage GetPage() const;
		void ShowPage(TextPage page);
		const SpeechSettings& GetSpeech() const;
		void FocusText();
	};




	/* All fonts in their own letters with a box to search in. With the name of a default font it's for the program: that one comes first, and fonts nobody could read the menus in are left out. */
	class EditorFontPopup : public Popup
	{
	public:
		std::function<void(const std::wstring&)> onFontChosen;
		std::function<void(const std::wstring&)> onFontHovered; // The chosen one again when the pointer is on none.


		EditorFontPopup(const std::wstring& selected, float width, const std::wstring& defaultFont = L"");
	};

	const std::vector<std::wstring>& GetFontFamilies();
	const std::vector<std::wstring>& GetProgramFonts(); // Only those with letters.
}
