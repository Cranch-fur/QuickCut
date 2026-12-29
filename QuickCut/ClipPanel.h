#pragma once
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "ClipSettings.h"
#include "SettingsPanel.h"
#include "Upscaler.h"






/*
	The settings of the clip that's selected on the timeline, in place of the project details: picture, sound, speed, animation, tracking and colors.
	An added sound uses it too, it only has the pages about sound.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class ClipKind
	{
		Video,
		Picture,
		Sound,
		Adjustment,
	};




	/* What the panel can't do by itself. */
	enum class ClipCommand
	{
		PickKeyColor,
		PickHue,
		ChooseLut,
		FindColors,    // For the automatic correction.
		MatchColors,   // With the id of another clip.
		Stabilize,
		Track,
		CancelTask,
		RemoveBackground, // With the kind of the subject.
		DownloadUpscaler, // With the number of the library.
		ShowUpscalerLicense,
		RetryUpscaler,
		UpscaleAll,
		Reframe,
		ApplyToAll,
		SavePreset,
		LoadPreset,    // With its index.
		LevelVolume,
	};




	/* The panel's current page, the player shows handles that belong to it. */
	enum class ClipPage
	{
		Basic,
		Cutout,
		Mask,
		Retouch,
		Sound,
		Voice,
		Speed,
		SpeedCurve,
		AnimationIn,
		AnimationOut,
		AnimationCombo,
		Tracking,
		Effects, // The applied effects of the clip, each on a section of its own.
		Colors,
		Hsl,
		Curves,
		ColorMask,
	};




	struct ClipContext
	{
		ClipKind kind = ClipKind::Video;
		int id = -1;
		bool isOverlay = false;      // On a layer of its own instead of the main track.
		std::wstring name;
		double localSeconds = 0.0;   // Of the playhead inside of the clip.
		double sourceStart = 0.0;    // Of the part of the file that's used.
		double sourceSeconds = 0.0;
		double durationSeconds = 0.0;
		bool hasSound = false;
		int channelCount = 2;
		std::vector<std::wstring> audioTracks; // Only when there are several, the last entry stands for all together.
		float pictureAspect = 16.0f / 9.0f;
		int fileWidth = 0;
		int fileHeight = 0;
		float canvasAspect = 16.0f / 9.0f;
		std::shared_ptr<Gdiplus::Bitmap> thumbnail;
		std::vector<std::pair<int, std::wstring>> otherClips;
		ClipLook look;               // The effects, their strengths and keyframes of the clip.
		bool isPicking = false;
		float taskProgress = -1.0f;  // Of the stabilization or tracking, negative = nothing is running.
	};




	/* The picture of a tile the way the animation shows it. */
	void PaintAnimationTile(Graphics& graphics, const Rect& area, const std::shared_ptr<Gdiplus::Bitmap>& picture, const AnimationState& state);




	class EditorClipPanel : public EditorSettingsPanel
	{
	private:
		ClipSettings settings;
		ClipContext context;
		ClipLook look;               // Kept beside the settings, it's changed through onLookChanged.
		int animationCategory = 0;
		std::wstring animationSearch;
		int hueIndex = 0;
		int curveIndex = 0;
		bool isPainting = true;      // The mask is painted in the player.
		bool isErasing = false;
		float brushSize = 12.0f;     // Percent of the picture's height.

		EditorCommandButton* applyButton = nullptr;
		EditorCommandButton* presetButton = nullptr;
		EditorCommandButton* resetButton = nullptr;

		std::vector<TabInfo> GetTabs() const override;
		void BuildRows() override;
		void OnPageChanged() override;
		void ShowFooterMenu();

		void Change(const std::wstring& name, const std::function<void(ClipSettings&)>& apply);
		void ChangeLook(const std::wstring& name, const std::function<void(ClipLook&)>& apply);
		void Run(ClipCommand command, int value = 0);

		/* Every one of them adds a row and returns it. */
		PropertyRow& AddHeader(const std::wstring& name, bool ClipSettings::* flag, const std::vector<ClipProperty>& properties, const std::function<void(ClipSettings&)>& reset);
		PropertyRow& AddSlider(ClipProperty property, bool isEnabled = true);
		PropertyRow& AddNumbers(const std::wstring& name, const std::vector<ClipProperty>& properties, bool isEnabled = true);
		PropertyRow& AddValueSlider(const std::wstring& name, float value, float minimum, float maximum, float defaultValue, int decimalPlaces, const std::wstring& unit, const std::function<void(ClipSettings&, float)>& apply);
		PropertyRow& AddToggle(const std::wstring& name, const std::wstring& hint, bool isChecked, const std::function<void(ClipSettings&, bool)>& apply);
		PropertyRow& AddChoice(const std::wstring& name, const std::vector<std::wstring>& options, int selected, const std::function<void(ClipSettings&, int)>& apply);
		void SetKeys(PropertyRow& row, const std::vector<ClipProperty>& properties);
		PropertyNumber CreateNumber(ClipProperty property);

		void AddBasicRows();
		void AddCutoutRows();
		void AddUpscaleRows();
		void AddUpscaleState(UpscaleState state, const std::wstring& text, int library);
		void AddMaskRows(bool isForColors);
		void AddBrushRows(bool isForColors, bool isUsed);
		void AddRetouchRows();
		void AddSoundRows();
		void AddVoiceRows();
		void AddSpeedRows();
		void AddSpeedCurveRows();
		void AddAnimationRows(ClipAnimationKind kind);
		void AddTrackingRows();
		void AddEffectRows();
		void AddEffectStrength(LookEffect effect);
		void AddColorRows();
		void AddHslRows();
		void AddCurveRows();


	public:
		std::function<void(const std::wstring&, const ClipSettings&)> onSettingsChanged; // The name of the change, equal ones after each other are undone together.
		std::function<void(const std::wstring&, const std::function<void(ClipLook&)>&)> onLookChanged; // The same for the effects of the clip.
		std::function<void(double)> onSeek;                 // To a time of the clip.
		std::function<void(double)> onDurationChanged;      // Of a still picture.
		std::function<void(ClipCommand, int)> onCommand;
		std::function<void()> onPageChanged;


		EditorClipPanel();

		void SetClip(const ClipSettings& newSettings, const ClipContext& newContext);
		void SetTime(double localSeconds);
		ClipPage GetPage() const;
		int GetHueIndex() const;
		bool IsPainting() const; // On the page of a mask that's painted.
		bool IsErasing() const;
		float GetBrushSize() const; // A part of the picture's height.
		static MaskSettings ClipSettings::* GetMaskOf(ClipPage page);
		void SetHueIndex(int index);
		void ShowPage(ClipPage page);
		void ShowSection(ClipPage page, const std::wstring& name);
	};
}
