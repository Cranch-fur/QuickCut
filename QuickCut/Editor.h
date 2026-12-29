#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "Cameras.h"
#include "Captions.h"
#include "ClipPanel.h"
#include "TextPanel.h"
#include "TransitionPanel.h"
#include "Translator.h"
#include "ScreenRecorder.h"
#include "ToolPanels.h"
#include "ClipRenderer.h"
#include "EditorTour.h"
#include "GraphicsCard.h"
#include "AgentProtocol.h"
#include "StutterFinder.h"
#include "Controls/ColorPicker.h"
#include "Controls/Containers.h"
#include "Controls/Menus.h"
#include "Controls/PictureBox.h"
#include "Controls/Selection.h"
#include "Controls/Text.h"
#include "Controls/Toggles.h"
#include "Controls/TextInputs.h"
#include "Core/Window.h"
#include "EditorLibrary.h"
#include "FrameLoader.h"
#include "Hotkeys.h"
#include "Icons.h"
#include "Language.h"
#include "Media.h"
#include "ProjectFile.h"
#include "Scene.h"
#include "SoundLibrary.h"
#include "CrashReport.h"
#include "EditorMeters.h"
#include "EditorTranscript.h"
#include "PreviewCache.h"
#include "ProxyFiles.h"
#include "SoundAnalysis.h"
#include "SoundMixer.h"
#include "SubjectFinder.h"
#include "SoundRecorder.h"
#include "Timeline.h"
#include "TimelineItems.h"

#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")


/*
	The project editor of QuickCut: a header with the main menu and category tabs, a media browser on the left,
	a player in the center, project details on the right and the multi-track timeline along the bottom.
	The layout follows the CapCut-like sketch, every control is painted by LightWinUI3 itself.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	/* A small painted landscape, the picture of media without a file. */
	void PaintMiniScene(Graphics& graphics, const Rect& bounds, int seed, int frame, float radius);

	/* Makes the preview pictures of the look tabs in the background and frees them before GDI+ shuts down. */
	void WarmLibraryPreviewCache();
	void StopLibraryPreviewCache();
	void StopAnimationPreviewCache();



	enum class EditorButtonStyle
	{
		Subtle,
		Standard,
		Accent,
	};




	/* Lets the user choose files: everything (-1), video (0), audio (1) or pictures (2). An empty list means the dialog was canceled. */
	std::vector<std::wstring> ChooseMediaFiles(HWND owner, int kind, bool isMultiple);




	/* Small square icon button of the editor toolbars (header, player, timeline). */
	class EditorIconButton : public Control
	{
	private:
		EditorGlyph glyph = EditorGlyph::None;
		bool isChecked = false;
		float glyphSize = 16.0f;


	public:
		explicit EditorIconButton(EditorGlyph glyph, float glyphSize = 16.0f);

		void SetGlyph(EditorGlyph value);
		EditorGlyph GetGlyph() const;
		void SetChecked(bool value);
		bool IsChecked() const;

		void OnPaint(Graphics& graphics) override;
		bool OnKeyDown(const KeyEventArgs& e) override;
		bool OnKeyUp(const KeyEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
	};




	/* Compact text button with an optional glyph, used for the editor commands (Import, Record, Export, Edit...). */
	class EditorCommandButton : public Control
	{
	private:
		std::wstring text;
		EditorGlyph glyph = EditorGlyph::None;
		EditorButtonStyle style = EditorButtonStyle::Subtle;
		bool isIconOnly = false;


	public:
		explicit EditorCommandButton(const std::wstring& text, EditorGlyph glyph = EditorGlyph::None, EditorButtonStyle style = EditorButtonStyle::Subtle);

		void SetText(const std::wstring& value);
		const std::wstring& GetText() const;
		void SetIconOnly(bool value);
		float GetPreferredWidth(float sidePadding = 12.0f) const;

		void OnPaint(Graphics& graphics) override;
		bool OnKeyDown(const KeyEventArgs& e) override;
		bool OnKeyUp(const KeyEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
	};




	/* The pill shaped "Меню" button in the top-left corner of the editor header. */
	class EditorMenuButton : public Control
	{
	private:
		bool isOpen = false;


	public:
		EditorMenuButton();

		void SetOpen(bool value);
		bool IsOpen() const;

		void OnPaint(Graphics& graphics) override;
		bool OnKeyDown(const KeyEventArgs& e) override;
		bool OnKeyUp(const KeyEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
	};




	/* The categories at the top of the media panel: glyphs above the labels and an accent underline of the active tab. */
	class EditorTabBar : public Control
	{
	private:
		std::vector<std::wstring> titles;
		int selectedIndex = 0;
		int hotIndex = -1;
		int pressedIndex = -1;

		float scroll = 0.0f;

		std::vector<Rect> GetTabs() const;
		float GetMaximumScroll() const;
		void SetScroll(float value);
		int ArrowAt(Point point) const;
		int TabAt(Point point) const;
		void PaintTabGlyph(Graphics& graphics, int index, Point center, Color color);


	public:
		std::function<void(int)> onTabChanged;


		EditorTabBar();

		void SetTabs(const std::vector<std::wstring>& newTitles);
		const std::vector<std::wstring>& GetTitles() const;
		int GetSelectedIndex() const;
		void SetSelectedIndex(int index, bool notify = true);
		const std::wstring& GetSelectedTitle() const;
		void ShowSelected();

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		bool OnMouseWheel(const MouseEventArgs& e) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		bool OnKeyDown(const KeyEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		int GetActivePart() const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};




	/* Rounded surface panel of the editor, optionally with a title line at the top. */
	class EditorPanel : public Control
	{
	private:
		std::wstring title;
		bool accentTitle = false;
		float titleHeight = 32.0f;


	public:
		std::function<void()> onBackgroundClicked; // A click on the panel itself, not on its controls.


		EditorPanel();

		void SetTitle(const std::wstring& value, bool accent = false);
		const std::wstring& GetTitle() const;
		float GetTitleHeight() const;
		Color GetPanelFillColor() const;

		void OnPaint(Graphics& graphics) override;
		bool OnMouseDown(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
	};




	/* Narrow vertical category rail on the left of the media browser (Подпроекты / Ваши / Библиотека). */
	class EditorMediaRail : public Control
	{
	private:
		std::vector<std::wstring> items;
		int selectedIndex = 1;
		int hotIndex = -1;
		int pressedIndex = -1;
		float rowHeight = 30.0f;

		Rect GetRowBounds(int index) const;
		int RowAt(Point point) const;


	public:
		std::function<void(int)> onSelectedIndexChanged;


		EditorMediaRail();

		void SetItems(const std::vector<std::wstring>& newItems);

		int GetSelectedIndex() const;
		void SetSelectedIndex(int index, bool notify = true);

		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
		void OnActivePartChanged() override;
	};




	struct EditorMediaItem
	{
		std::wstring name;
		std::wstring duration;
		int kind = 0; // 0 = video, 1 = audio, 2 = image.
		int seed = 0;
		std::shared_ptr<MediaAsset> asset; // Imported media: real metadata and thumbnail; empty for the demo strips.
	};




	/* Scrollable media tiles: a picture or waveform with a duration badge, and the name below. There are as many columns as fit into the width. */
	enum class MediaSort
	{
		Added,
		Name,
		Kind,
		Length,
	};




	class EditorMediaList : public Control
	{
	private:
		bool isList = false;           // Every file in a row of its own with all of its pictures.
		MediaSort sort = MediaSort::Added;
		bool isDescending = false;
		std::set<std::wstring> usedPaths;
		std::vector<EditorMediaItem> items;
		std::vector<int> visibleItems;
		int selectedItem = -1;
		int hotRow = -1;
		int pressedRow = -1;
		Point pressPoint;
		bool isDragging = false;
		int filterKind = -1;
		std::wstring searchText;
		float scrollY = 0.0f;
		float contentHeight = 0.0f;
		int columnCount = 1;
		float tileWidth = 120.0f;
		float tileHeight = 100.0f;
		ScrollBar* scrollBar = nullptr;

		void RebuildVisible();
		void UpdateTiles();
		void UpdateScrollBar();
		bool Matches(const EditorMediaItem& item) const;
		Rect GetRowBounds(int row) const;
		int RowAt(Point point) const;
		int RowOfItem(int itemIndex) const;
		float GetMaximumScroll() const;
		void ClampScroll();
		void EnsureSelectionVisible();
		void PaintItem(Graphics& graphics, int row, const EditorMediaItem& item, const Rect& bounds, Color surface);
		void PaintWaveform(Graphics& graphics, const Rect& strip, int seed, Color surface, const std::vector<float>* peaks = nullptr);
		void PaintDuration(Graphics& graphics, const Rect& strip, const std::wstring& duration);
		void PaintUsedMark(Graphics& graphics, const Rect& strip);
		void PaintRow(Graphics& graphics, int row, const EditorMediaItem& item, const Rect& bounds, Color surface);
		void PaintAssetStrip(Graphics& graphics, const Rect& strip, const std::shared_ptr<Gdiplus::Bitmap>& bitmap);


	public:
		std::function<void(int)> onSelectionChanged;
		std::function<void(int)> onActivate;
		std::function<void()> onImport; // A click into the empty list.
		std::function<void(int, Point, bool)> onDragged; // An item, the pointer in the window, and whether it was let go.


		EditorMediaList();

		void SetItems(const std::vector<EditorMediaItem>& newItems);
		void AddItem(const EditorMediaItem& item);
		int GetItemCount() const;
		int GetSelectedItem() const;
		const EditorMediaItem* GetItem(int index) const;
		const EditorMediaItem* GetSelectedMedia() const;
		void SetFilter(int kind);
		void SetList(bool isOn);
		bool IsList() const;
		void SetSort(MediaSort newSort, bool isNewDescending);
		MediaSort GetSort() const;
		bool IsDescending() const;
		void SetUsed(const std::set<std::wstring>& paths); // What's on a timeline gets a mark.
		int GetFilter() const;
		void SetSearch(const std::wstring& text);
		std::wstring GetSelectedName() const;
		const std::vector<EditorMediaItem>& GetItems() const;
		void RemoveSelected();

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnDoubleClick(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
		void OnActivePartChanged() override;
	};




	/* Project details panel on the right: name, path, colour space and timeline parameters. */
	class EditorDetailsPanel : public Control
	{
	private:
		std::wstring projectName;
		std::wstring projectPath;
		std::wstring duration;
		std::wstring colorSpace = L"Rec. 709 SDR";
		std::wstring aspectRatio = Tr(L"Original");
		std::wstring resolution = Tr(L"Adapted");
		std::wstring frameRate = Tr(L"30.00 fps");
		std::wstring accelerationText = Tr(L"Auto");

		float scrollY = 0.0f;
		ScrollBar* scrollBar = nullptr;

		struct DetailRow
		{
			std::wstring label; // Empty for the line between two groups.
			std::wstring value;
		};

		std::vector<DetailRow> GetRows() const;
		float LayOutRows(Graphics* graphics, float top) const;
		float GetViewHeight() const;
		void SetScroll(float value);


	public:
		static constexpr float headerHeight = 44.0f;
		static constexpr float footerHeight = 52.0f; // The room for the edit button.

		EditorDetailsPanel();

		void SetProjectName(const std::wstring& value);
		void SetProjectPath(const std::wstring& value);
		void SetDuration(double seconds);
		void SetColorSpace(const std::wstring& value);
		void SetTimelineFormat(const std::wstring& aspectRatio, const std::wstring& resolution, const std::wstring& frameRate);
		void SetAccelerationText(const std::wstring& value);

		void OnPaint(Graphics& graphics) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
	};




	/* Click-to-edit project title in the editor header: looks like a centered label and becomes a text box when clicked. */
	class EditorProjectTitle : public TextBox
	{
	private:
		std::wstring committedText;
		bool isEditing = false;

		void FinishEditing(bool commit);


	public:
		std::function<void(const std::wstring&)> onNameCommitted;
		std::function<void()> onEditingChanged; // It started or ended, whether the name was changed or not.


		EditorProjectTitle();

		void SetProjectName(const std::wstring& value);
		const std::wstring& GetProjectName() const;
		bool IsEditing() const;
		void BeginEditing();
		void CancelEditing();

		void OnPaint(Graphics& graphics) override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		bool OnKeyDown(const KeyEventArgs& e) override;
		void OnFocusChanged(bool focused) override;

		void Describe(AccessibleElement& element) const override;
	};




	/* Flyout with a minus button, a zoom slider and a plus button for the preview scale. */
	class EditorZoomPopup : public Popup
	{
	private:
		float value = 1.0f;
		float minimum = 0.5f;
		float maximum = 3.0f;
		bool isDragging = false;
		int hotPart = 0;
		int pressedPart = 0;

		Rect GetMinusBounds() const;
		Rect GetPlusBounds() const;
		Rect GetSliderBounds() const;
		float GetTrackLeft() const;
		float GetTrackRight() const;
		float ValueFromX(float x) const;
		float GetKnobX() const;
		void SetValueFromX(float x);
		void NotifyValue();


	public:
		std::function<void(float)> onZoomChanged;


		EditorZoomPopup(float initialValue, float minimumValue, float maximumValue);

		void ShowAt(Window* window, Point contentWindowPoint);

		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;

		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};




	/* Preview quality drop-down: four two-line options with a check mark on the active one. */
	class EditorQualityPopup : public Popup // With the frame rate of the player below.
	{
	private:
		std::vector<std::wstring> titles;
		std::vector<std::wstring> descriptions;
		int selectedIndex = 0;
		int hotIndex = -1;
		int pressedIndex = -1;
		int frameRate = 30;
		int hotRate = -1;
		int pressedRate = -1;
		std::wstring rateText;
		float contentWidth = 560.0f;

		Rect GetRateBounds(int index) const;
		int RateAt(Point point) const;
		float GetRowHeight() const;
		Rect GetRowBounds(int index) const;
		int RowAt(Point point) const;
		void UpdateSize();
		void Choose(int index);


	public:
		static constexpr int rateCount = 8;
		static constexpr int rates[rateCount] = { 0, 24, 30, 60, 120, 144, 165, 240 }; // 0 = like the video.

		std::function<void(int)> onChosen;
		std::function<void(int)> onRateChosen;


		EditorQualityPopup(int selected, int frameRate, int reachedFrameRate);

		void ShowAt(Window* window, Point contentWindowPoint);
		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		bool OnKeyDown(const KeyEventArgs& e) override;

		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};




	/* Aspect ratio drop-down: original, custom, landscape ratios, portrait ratios and 1:1 with frame icons. */
	class EditorAspectPopup : public Popup
	{
	private:
		std::vector<int> items;
		int selectedIndex = 0;
		int hotItem = -1;
		int pressedItem = -1;
		float contentWidth = 236.0f;

		float GetRowHeight(int item) const;
		Rect GetRowBounds(int item) const;
		int ItemAt(Point point) const;
		void UpdateSize();
		void Choose(int aspect);


	public:
		std::function<void(int)> onChosen;


		EditorAspectPopup(int selected);

		void ShowAt(Window* window, Point contentWindowPoint);
		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};




	/* Shorts platforms drop-down shown for the 9:16 format: TikTok, YouTube Shorts, Instagram Reels or none. */
	class EditorPlatformPopup : public Popup
	{
	private:
		int selectedIndex = 0;
		int hotIndex = -1;
		int pressedIndex = -1;
		float contentWidth = 276.0f;

		Rect GetHeaderBounds() const;
		Rect GetRowBounds(int index) const;
		int RowAt(Point point) const;
		void UpdateSize();
		void Choose(int index);


	public:
		std::function<void(int)> onChosen;


		EditorPlatformPopup(int selected);

		void ShowAt(Window* window, Point contentWindowPoint);
		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};




	/* Draws the phone UI mock-up of TikTok, YouTube Shorts or Instagram Reels over the 9:16 preview. */
	class EditorPreviewOverlay : public Control
	{
	private:
		int platform = 0;
		Rect canvas; // Where the picture lies inside of the control, after zoom and pan.


	public:
		EditorPreviewOverlay();

		void SetPlatform(int value);
		int GetPlatform() const;
		void SetCanvasRect(const Rect& value);

		void OnPaint(Graphics& graphics) override;
	};




	/* Covers what no clip or item reaches with a black and pink checkerboard that moves diagonally, so no gap goes unnoticed. */
	class EditorEmptyAreasOverlay : public Control
	{
	private:
		int maskWidth = 0;
		int maskHeight = 0;
		std::vector<BYTE> mask;    // A byte per canvas pixel: 0 = empty, anything else = covered.
		std::vector<BYTE> pixels;  // The checkerboard of the last paint.
		std::vector<BYTE> pattern; // Two rows of the checkerboard, one for each kind of row.
		Rect canvas;               // Where the picture lies inside of the control, after zoom and pan.


	public:
		EditorEmptyAreasOverlay();

		void SetMask(int width, int height, const std::vector<BYTE>& coverage); // An empty or wrong sized coverage clears it.
		void ClearMask();
		bool HasMask() const;
		void SetCanvasRect(const Rect& value);

		void OnPaint(Graphics& graphics) override;
	};




	/* What decodes the videos in the player and what encodes the export. It looks like the settings, only what this computer has can be chosen. */
	class EditorAccelerationDialog : public Popup
	{
	private:
		static constexpr float contentWidth = 600.0f;
		static constexpr float boxWidth = 280.0f;

		MediaHardwareCapabilities capabilities;
		float nextY = 0.0f;

		std::wstring GetAutomaticDecoder() const; // What "Auto" stands for on this computer.
		std::wstring GetAutomaticEncoder() const;
		ComboBox* AddChoice(const std::wstring& name, const std::vector<std::wstring>& options, const std::vector<std::wstring>& missing, int selected);


	public:
		std::function<void(MediaHardwareDecoder)> onDecoderChosen;
		std::function<void(MediaHardwareEncoder)> onEncoderChosen;


		EditorAccelerationDialog(MediaHardwareDecoder decoder, MediaHardwareEncoder encoder, const MediaHardwareCapabilities& capabilities);
	};




	/* Identifiers of the dropdown fields of the export dialog. */
	enum class ExportFieldId
	{
		None,
		Preset,
		Resolution,
		Bitrate,
		Codec,
		Format,
		FrameRate,
		AudioFormat,
		AudioBitrate,
		Loudness,
		Subtitles,
		ColorSpace,
		Lights, // Only for HDR.
		GifResolution,
		GifFps,
		GifColors,
		GifDither,
		GifLoop,
		ApngResolution,
		ApngFps,
		ApngLoop,
		ApngPrediction,
	};




	/* Collapsible sections of the export dialog: main video, embedded audio, GIF and APNG outputs. */
	enum class ExportSectionId
	{
		Video,
		Audio,
		Gif,
		Apng,
	};




	/* All settings chosen in the export dialog; also copied into the background export job. */
	struct EditorExportRequest
	{
		std::wstring directory;
		std::wstring name;
		bool videoEnabled = true;
		bool audioEnabled = true;
		bool gifEnabled = false;
		bool apngEnabled = false;
		int resolutionIndex = 2; // 480P, 720P, 1080P, 2K, 4K, 8K.
		int presetIndex = 0;     // See exportPresets, 0 = chosen by hand.
		int bitrateMode = 1; // 0 lower, 1 recommended, 2 higher, 3 custom, 4 whatever fits into the size.
		int customBitrateKbps = 12000; // Fixed bitrate, or the lower end of a range.
		int customBitrateMaxKbps = 0;  // The upper end of a range; 0 keeps the old variable bitrate around customBitrateKbps.
		int wantedMegabytes = 25;
		double durationSeconds = 0.0; // Of what's exported, for the bitrate that belongs to a size.
		int customRateControl = 1; // 0 CBR, 1 VBR.
		MediaVideoExportCodec codec = MediaVideoExportCodec::H264;
		int formatIndex = 0; // See MediaExportContainer.
		int colorIndex = 0;  // See MediaExportColor.
		int lightsIndex = 0; // See HdrLights.
		int frameRateIndex = 8; // 60, see kExportFrameRateValues.
		int audioFormatIndex = 0; // See MediaExportAudio.
		int loudnessIndex = 0;   // As it was edited, websites, television.
		int subtitlesIndex = 0;  // In the picture, in a file, both.
		int audioBitrateIndex = 1; // 128, 192, 256, 320 kbps.
		int gifResolutionIndex = 1; // 240P, 360P, 480P, 720P.
		int gifFrameRateIndex = 2; // 10, 12, 15, 20, 24, 30 fps.
		int gifColorsIndex = 0; // 256, 128, 64 colors.
		int gifDitherIndex = 0; // sierra2_4a, bayer, none.
		int gifLoopIndex = 0; // infinite, once, 3, 5.
		int apngResolutionIndex = 2; // 240P, 360P, 480P, 720P, 1080P.
		int apngFrameRateIndex = 2; // 10, 12, 15, 20, 24, 30 fps.
		int apngLoopIndex = 0; // infinite, once, 3, 5.
		int apngPredictionIndex = 0; // mixed, paeth, sub, up, avg, none.
		MediaHardwareEncoder encoder = MediaHardwareEncoder::Auto;

		bool IsOnlySound() const;
		void ApplyPreset(int index);
		void FitTogether(ExportFieldId changed); // Not every codec can be in every kind of file.
		std::wstring ToText() const;               // For the settings.
		void FromText(const std::wstring& text);
	};




	/* One interactive row of the export dialog layout, in popup coordinates after scrolling. */
	struct ExportRowLayout
	{
		ExportFieldId field = ExportFieldId::None;
		Rect bounds;
		Rect control;
		bool dropdown = false;
		bool enabled = true;
	};




	/* Geometry of the export dialog built for the current section expansion and scroll offset. */
	struct ExportLayout
	{
		float contentHeight = 0.0f;
		std::vector<ExportRowLayout> rows;
		Rect videoHeader;
		Rect videoCheck;
		Rect audioHeader;
		Rect audioCheck;
		Rect gifHeader;
		Rect gifCheck;
		Rect apngHeader;
		Rect apngCheck;
		Rect nameRow;
		Rect pathRow;
		Rect pathBrowse;
		Rect customBitrateRow;
		Rect customBitrateBox;
		Rect customBitrateMaxRow;
		Rect customBitrateMaxBox;
		Rect customCbr;
		Rect customVbr;
		Rect preview;
		Rect form;
		Rect footer;
		Rect exportButton;
		Rect cancelButton;
	};




	/* Export dialog modeled after the CapCut window: preview on the left, scrollable form and summary footer. */
	class EditorExportPopup : public Popup
	{
	private:
		EditorExportRequest request;
		double aspectRatio = 16.0 / 9.0;
		double durationSeconds = 0.0;
		std::wstring projectName;
		PictureBox* previewPicture = nullptr;
		TextBox* nameBox = nullptr;
		TextBox* pathBox = nullptr;
		TextBox* customBitrateBox = nullptr; // Or the size in megabytes, or the lower end of a range.
		TextBox* customBitrateMaxBox = nullptr; // The upper end of a range.
		bool videoExpanded = true;
		bool audioExpanded = false;
		bool gifExpanded = false;
		bool apngExpanded = false;
		float scrollOffset = 0.0f;
		float contentHeight = 0.0f;
		ExportFieldId openField = ExportFieldId::None;
		int firstOption = 0; // Of the open list, when it's longer than the window.
		int hotId = 0;
		int pressedId = 0;
		float contentWidth = 752.0f;
		float headerHeight = 44.0f;
		float bodyHeight = 540.0f;
		float footerHeight = 56.0f;

		float GetInnerLeft() const;
		float GetInnerTop() const;
		float GetPreviewWidth() const;
		float GetPreviewHeight() const;
		float GetFormLeft() const;
		float GetFormWidth() const;
		Rect GetHeaderBounds() const;
		Rect GetPreviewBounds() const;
		Rect GetFormBounds() const;
		Rect GetFooterBounds() const;
		Rect GetExportButtonBounds() const;
		Rect GetCancelButtonBounds() const;
		float GetScrollMax() const;
		void ClampScroll();
		void BuildLayout(ExportLayout& layout) const;
		void UpdateChildBounds();
		bool IsSectionEnabled(ExportSectionId section) const;
		bool IsSectionExpanded(ExportSectionId section) const;
		void ToggleSection(ExportSectionId section, bool checkboxClicked);
		std::vector<std::wstring> GetFieldOptions(ExportFieldId field) const;
		int GetFieldSelectedIndex(ExportFieldId field) const;
		void SetFieldSelectedIndex(ExportFieldId field, int index);
		std::wstring GetFieldValueText(ExportFieldId field) const;
		bool IsFieldEnabled(ExportFieldId field) const;
		Rect GetDropdownBounds(const ExportLayout& layout) const;
		int GetShownOptionCount(const Rect& menu) const;
		int HitTestDropdown(Point point, const ExportLayout& layout) const;
		int HitTest(Point point, const ExportLayout& layout) const;
		void Activate(int id);
		void ChooseOption(int index);
		void UpdateBitrateBox();
		void BrowseDirectory();
		void TriggerExport(bool isQueued = false);
		Rect GetQueueButtonBounds() const;
		std::wstring GetSummaryText() const;


	public:
		std::function<void(const EditorExportRequest&)> onExport;
		std::function<void(const EditorExportRequest&)> onQueued; // To be exported later, together with others.


		EditorExportPopup(const EditorExportRequest& initial, double aspectRatio, double durationSeconds, const std::wstring& projectName, const MediaDecodedFrame& previewFrame);

		void SetPicture(int width, int height, const std::vector<BYTE>& pixels);

		void FitInto(Size client);
		void Show(Window* window);
		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;

		std::vector<std::pair<int, Rect>> GetAccessibleParts() const; // The numbers of HitTest, 200 and more are the options of the open list.
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;

		bool OnKeyDown(const KeyEventArgs& e) override;
	};




	/* Progress dialog of a running export: preview, summary card, progress bar, Cancel and Done buttons. */
	class EditorExportProgressPopup : public Popup
	{
	private:
		EditorExportRequest request;
		std::wstring projectName;
		double durationSeconds = 0.0;
		double estimatedSizeMB = 0.0;
		bool isSizeKnown = false;
		int videoWidth = 1920;
		int videoHeight = 1080;
		int videoBitrateKbps = 0;
		std::wstring codecText;
		std::wstring formatText;
		std::wstring resolutionText;
		std::wstring bitrateText;
		std::wstring frameRateText;
		std::wstring statusText = Tr(L"Preparing...");
		float progress = 0.0f;
		bool finished = false;
		bool succeeded = false;
		bool cancelHot = false;
		bool cancelPressed = false;
		bool doneHot = false;
		bool donePressed = false;
		PictureBox* previewPicture = nullptr;
		float contentWidth = 752.0f;
		float headerHeight = 44.0f;
		float bodyHeight = 300.0f;
		float footerHeight = 94.0f;

		float GetInnerLeft() const;
		float GetInnerTop() const;
		Rect GetHeaderBounds() const;
		Rect GetPreviewBounds() const;
		Rect GetSummaryBounds() const;
		Rect GetProgressBarBounds() const;
		Rect GetDoneButtonBounds() const;
		Rect GetCancelButtonBounds() const;
		void UpdateSize();


	public:
		std::function<void()> onCancel;
		std::function<void()> onDismiss;
		std::wstring filePath; // What was exported, once it's finished.


		EditorExportProgressPopup(const EditorExportRequest& request, double aspectRatio, double durationSeconds, const MediaDecodedFrame& previewFrame, const std::wstring& projectName);

		void SetState(const std::wstring& statusText, float progress, bool finished, bool succeeded);
		void SetFileSize(double megabytes); // The real one.
		void SetPicture(int width, int height, const std::vector<BYTE>& pixels); // What the export is making right now.
		void FitInto(Size client);
		void Show(Window* window);
		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};




	/* State shared between the UI thread and the background export worker (video, GIF and APNG outputs). */
	struct EditorExportJob
	{
		std::atomic<bool> finished{ false };
		std::atomic<bool> cancelRequested{ false };
		std::atomic<bool> dismissed{ false };
		std::atomic<float> progress{ 0.0f };
		std::atomic<int> stageKind{ 0 }; // 0 video, 1 GIF, 2 APNG, 3 only the sound.
		ULONGLONG startTime = GetTickCount64();
		double estimateTime = 0.0;     // The last moment the speed of the progress was measured at.
		float estimateProgress = 0.0f;
		double estimateSpeed = 0.0;    // Parts of the export per second.
		MediaExportResult result;
		std::thread worker;
		EditorExportRequest request;
		std::wstring outputDirectory;
		double estimatedSizeMB = 0.0;

		/* The newest picture of what the export draws, for the window that shows how far it is. */
		std::mutex previewMutex;
		std::vector<BYTE> previewPixels;
		int previewWidth = 0;
		int previewHeight = 0;
		long long previewSerial = 0;
	};




	/* Root control of the project editor page; the Shell switches between it, the start screen and the gallery. */
	std::wstring FormatTimecode(double seconds, int framesPerSecond = 30);
	std::vector<BYTE> GetBitmapPixels(Gdiplus::Bitmap* bitmap);
	void PaintProgramName(Graphics& graphics, const Rect& area, Color surface);




	/* The state of the saving in the top bar: a check mark, or a warning when it didn't work. */
	class EditorSaveIcon : public Control
	{
	public:
		bool isProblem = false;

		void OnPaint(Graphics& graphics) override;
	};




	class EditorPage : public Control
	{
	private:
		Window* window = nullptr;
		std::wstring projectName;
		std::wstring projectPath;        // Empty = no project is open.
		bool isNewProject = false;       // Nothing is kept of it when nobody did anything with it.
		bool isUnsaved = false;
		bool isSaveFailed = false;
		std::wstring saveTime;
		ULONGLONG lastEditTime = 0;
		ULONGLONG lastSaveAttempt = 0;
		ULONGLONG lastSaveTime = 0;
		ULONGLONG lastVersionTime = 0;     // 0 = none since the project was opened.
		ULONGLONG recoveredEditTime = 0;   // The change that\'s already in the recovery file.
		bool isSaveProblemShown = false;
		bool isBuilt = false;
		bool detailsVisible = true;
		bool mediaPanelVisible = true;
		bool isFullscreen = false;
		bool detailsBeforeFullscreen = true;
		bool isPlaying = false;
		double playSpeed = 1.0;          // Of the playback.
		double shuttleSpeed = 0.0;       // Without sound, backwards or very fast. The player shows as many pictures as it can.
		int activeTab = 0;
		int layoutScheme = 0;
		int importCount = 0;
		int nextId = 1;                  // Of clips and items.
		HotkeySettings hotkeys;
		ProjectCover cover;
		std::shared_ptr<Gdiplus::Bitmap> coverPicture; // In its full size.

		MediaFrameStream frameStream;
		bool playbackTick = false;
		double playStartClock = 0.0;     // See Animator::PreciseClock.
		double lastPlaybackUpdate = 0.0;
		double lastTimecodeUpdate = 0.0;
		bool isTimecodeWide = false;     // The numbers of the pictures have three digits.
		double lastMeterUpdate = 0.0;
		float playStartSeconds = 0.0f;
		bool previewShowsSource = false;
		bool showEmptyAreas = false;     // The player marks what no clip or item reaches with a moving checkerboard.
		int previewSourceItem = -1;
		float previewSourceSeconds = 0.0f;
		bool previewPending = false;     // The player doesn't show the timeline as it is yet.
		std::wstring requestedFrames;    // The frame loader is working on these.
		int shownWidth = 0;              // Of the picture in the player.
		ULONGLONG previewRequestTime = 0;
		float previewRequestSeconds = 0.0f;
		float previewOtherSeconds = -1.0f; // A second picture beside the first one, while a clip is slipped or slid.
		std::wstring draggedFilePath;    // The media from the Explorer that's dragged over the window, see DragFilesOver.
		std::wstring draggedFileName;
		double draggedFileDuration = 0.0;
		bool draggedFileIsSound = false;
		int previewQuality = 0;
		float previewZoom = 1.0f;
		float previewPanX = 0.0f; // The zoomed picture's offset from the middle of the player.
		float previewPanY = 0.0f;
		int previewAspect = 0;
		int shortsPlatform = 0;
		MediaHardwareDecoder hardwareDecoder = MediaHardwareDecoder::Auto;
		MediaHardwareEncoder hardwareEncoder = MediaHardwareEncoder::Auto;
		MediaVideoExportCodec exportCodec = MediaVideoExportCodec::H264;
		EditorExportRequest exportRequest;
		std::wstring exportDirectory;
		std::shared_ptr<EditorExportJob> exportJob;
		long long exportPreviewSerial = 0; // The picture the export window shows now.

		/* Exports that wait for the ones before them. Each has everything it needs, so the timelines can be changed or closed meanwhile. */
		struct QueuedExport
		{
			EditorExportRequest request;
			MediaExportProject project;
			MediaDecodedFrame picture;
			std::wstring projectName;
			double aspect = 16.0 / 9.0;
		};
		std::list<QueuedExport> exportQueue;
		EditorExportPopup* exportPopup = nullptr; // While it's open.
		bool isQueueRunning = false;
		int queueDoneCount = 0;
		EditorExportProgressPopup* exportProgressPopup = nullptr;
		bool sourceAnimating = false;
		ULONGLONG sourceAnimStartClock = 0;
		ULONGLONG sourceStreamClock = 0;

		/* What's played at the moment, by the ids of the clips and items. See EditorPlayer.cpp. */
		struct PlayedClip
		{
			std::unique_ptr<MediaFrameStream> stream; // None for still pictures.
			MediaDecodedFrame frame;
			double startSeconds = 0.0; // On the timeline, where the stream begins.
			bool isStarted = false;
			bool isShown = false;
			bool isReduced = false;    // Without the frames no others depend on.
		};

		static constexpr int maximumFrameRate = 240;
		FrameLoader frameLoader;
		SceneRenderer sceneRenderer;
		std::map<int, PlayedClip> playedClips;

		/* The pictures that are ready, see EditorCache.cpp. */
		enum class CacheMode
		{
			Always,
			Playing, // Only what was played is kept.
			Never,
		};
		PreviewCache previewCache;
		PreviewFiller previewFiller{ previewCache };

		/* What the pictures of a second depend on, see EditorCache.cpp. Only what changes the picture takes part in it. */
		struct CachedVisualElement
		{
			std::wstring hash;
			std::wstring baseHash;           // The same without the transition at its start.
			double startSeconds = 0.0;
			double endSeconds = 0.0;
			double transitionLength = 0.0;   // The active transition at its start, 0 without one.
			int lane = 0;
		};
		std::map<long long, std::wstring> cacheKeys;
		std::map<int, CachedVisualElement> cachedClips;
		std::map<int, CachedVisualElement> cachedItems;
		std::map<int, bool> cachedHiddenLanes;
		std::set<long long> dirtyCacheSeconds; // Seconds whose key has to be made again.
		bool isPlayedFromCache = false;
		double cacheEndSeconds = 0.0;    // Until there the pictures come from the cache.
		long long shownCacheIndex = -1;
		int shownCacheVersion = -1;
		int cachedRevision = -1;         // Of the timeline, the keys are made for it.
		int cachedUpscaleAnswers = -1;   // Of the upscaler, the keys know it too.
		ULONGLONG cacheChangeTime = 0;
		ULONGLONG readyPartsTime = 0;
		long long fillerFrom = -1;
		double fillerStart = 0.0;
		double fillerEnd = 0.0;
		bool isPlaybackReduced = false;  // This computer can't draw the full size fast enough.
		std::wstring sourceRequest;      // The picture of a file from the media list that's being decoded.
		int sourceWidth = 0;             // The size it was decoded for.
		int sourceHeight = 0;
		SoundMixer soundMixer;
		ProxyFiles proxyFiles;
		std::map<int, std::wstring> soundKeys;
		bool isSoundEdited = false;      // Volumes or effects may be different now.
		std::wstring streamedScene;      // Everything the streams depend on, see GetStreamKey.
		int streamFrameRate = 30;
		int shownPictures = 0;           // Counted for reachedFrameRate.
		double countingSince = 0.0;
		int reachedFrameRate = 0;        // How many pictures a second were shown the last time, 0 = nothing was played yet.
		double renderMilliseconds = 0.0; // How long a picture of the scene takes on average.
		static constexpr ULONGLONG prerollDelay = 120; // Milliseconds without another jump before the streams start again.
		bool isPrerolling = false;                     // The streams have started, the clock hasn't.
		ULONGLONG prerollClock = 0;
		int lastMainClip = 0;            // The clip that was played before, transitions start with its last picture.
		MediaDecodedFrame lastMainFrame;
		std::map<int, MediaDecodedFrame> lastClipFrames; // The same for clips and items on the other tracks.
		double lastSceneRender = 0.0;
		bool isPictureWaiting = false;   // Something is new, but it was too early to show it.
		int shownItemCount = 0;
		bool wasInTransition = false;
		int shownFilmstrips = 0;
		float shownAspect = 0.0f;

		SoundRecorder recorder;
		double recordingStart = 0.0;
		bool isVoiceEnhanced = false;    // Of the recording that runs.
		bool isProjectMuted = false;
		ULONGLONG voiceStartTime = 0;    // The end of the countdown, 0 = nothing is about to start.

		EditorMenuButton* menuButton = nullptr;
		EditorProjectTitle* projectTitle = nullptr;
		EditorSaveIcon* saveIcon = nullptr;
		Label* saveLabel = nullptr;
		EditorIconButton* layoutButton = nullptr;
		EditorIconButton* shortcutsButton = nullptr;
		EditorCommandButton* exportButton = nullptr;
		EditorTabBar* tabBar = nullptr;

		EditorPanel* leftPanel = nullptr;
		EditorCommandButton* importButton = nullptr;
		EditorCommandButton* recordButton = nullptr;
		TextBox* searchBox = nullptr;
		EditorIconButton* viewButton = nullptr;
		EditorIconButton* sortButton = nullptr;
		EditorIconButton* filterButton = nullptr;
		EditorMediaList* mediaList = nullptr;

		/* The tabs behind the media: every one of them uses some of these. */
		EditorCommandButton* tabButtons[3] = {};
		EditorMediaRail* libraryRail = nullptr;
		EditorLibraryGrid* libraryGrid = nullptr;
		EditorSliderList* lookSliders = nullptr;
		EditorSubtitleList* subtitleList = nullptr;
		EditorTranscript* transcript = nullptr;
		EditorTour* tour = nullptr;       // Lies above everything else.
		Label* targetLabel = nullptr;
		CheckBox* musicBox = nullptr;     // Whether the effects on the beat follow the music.
		int soundCategory = 1; // 0 = favorites, 1 = music, 2 = sound effects, 3 = imported.

		/* What's chosen in the list beside the tiles, see GetCategories.
		   Sound: 0 = favorites, 1 = music, 2 = sound effects, 3 = imported.
		   Text: 0 = favorites, 1 = all, 2 = basic, 3..22 = GetTrendTextCategories, 23 = my presets.
		   Stickers: 0 = favorites, 1 = all.
		   Effects: 0 = favorites, 1 = ready looks, 2 = all, then the groups of GetLookEffectCategories() from 1 on.
		   Transitions and filters: 0 = favorites, 1 = all, then the groups of their category lists. */
		int textCategory = 1;
		int stickerCategory = 1;
		int effectCategory = 2;
		int transitionCategory = 1;
		int filterCategory = 1;
		int lookTargetClip = -2;
		int shownEffectRows = 0;
		int shownUpscaleAnswers = 0;
		int shownBeatAnswers = 0;
		int lastAddedTile = -1;
		ULONGLONG lastAddTime = 0;
		MediaAudioStream auditionStream; // Plays a sound of the library.

		EditorTextPanel* itemPanel = nullptr;
		EditorClipPanel* clipPanel = nullptr;
		EditorTransitionPanel* transitionPanel = nullptr;

		/* What the settings of the selected clip need, see EditorClips.cpp. */
		struct ClipTask
		{
			std::thread worker;
			std::atomic<bool> isCanceled{ false };
			std::atomic<bool> isFinished{ false };
			std::atomic<float> progress{ 0.0f };
			std::shared_ptr<MediaAsset> asset;
			int clip = 0;
			bool isTracking = false;
			int item = 0;             // The text that follows the object, 0 = the clip itself.
			double markSeconds = 0.0; // The time of the timeline when the object was marked.
			bool isDone = false;
			MotionTrack motion;
		};

		/* A voice that reads a text, see EditorTexts.cpp. */
		struct SpeechTask
		{
			std::thread worker;
			std::atomic<bool> isFinished{ false };
			bool isDone = false;
			bool isAudition = false;
			int item = 0;
			std::wstring path;
			std::wstring text;
		};

		std::shared_ptr<SpeechTask> speechTask;

		/* A longer work on files with its progress above the timeline, see EditorTasks.cpp. One at a time. */
		struct FileTask
		{
			std::thread worker;
			std::atomic<bool> isCanceled{ false };
			std::atomic<bool> isFinished{ false };
			std::atomic<float> progress{ 0.0f };
			std::mutex lock;
			std::wstring title;               // Guarded by the lock, it can change on the way.
			bool isDone = false;
			std::function<void(bool)> finish; // On the thread of the window, whether it worked.

			void SetTitle(const std::wstring& text);
			std::wstring GetTitle();
		};

		std::shared_ptr<FileTask> fileTask;
		QuietSettings quietSettings;
		StutterSettings stutterSettings;

		/* What an AI agent has started, see EditorAgent.cpp. */
		struct AgentTask
		{
			std::string name;
			JsonValue result;
			std::string problem;
			std::shared_ptr<FileTask> work;         // Nothing once it's finished.
			std::shared_ptr<EditorExportJob> job;   // Of an export.
		};
		std::map<int, AgentTask> agentTasks;
		int nextAgentTask = 1;
		ULONGLONG agentChangeTime = 0; // The top bar shows for a moment that it was an agent.
		std::shared_ptr<int> lifetime = std::make_shared<int>(0); // For popups that may be open longer than the page exists.

		/* The pages of the tab "Subtitles": what there is, writing them down automatically and what they look like. */
		enum class SubtitlePage
		{
			List,
			Transcript,
			Automatic,
			Translation,
			Styles,
		};

		static constexpr int presetTile = 1000; // The numbers of the user's own presets among the tiles start here.
		static constexpr int trendTextTile = 5000;
		static constexpr int readyLookTile = 6000;

		SubtitlePage subtitlePage = SubtitlePage::List;
		EditorPropertyList* captionList = nullptr;
		CaptionRequest captionRequest;
		int captionLanguage = 0;
		std::wstring translateFrom;     // Empty = it's found out.
		std::wstring translateTo;
		bool isTranslationBelow = false; // Both languages are shown.
		bool isCaptionForClip = false;
		bool isCaptionReplacing = true;
		TimelineItem subtitleLook;      // For the next subtitles when there are none yet.
		static constexpr int subtitleTab = 6;
		std::shared_ptr<ClipTask> clipTask;
		float shownTaskProgress = -1.0f;
		int pickedCommand = -1;          // The color of what's clicked in the player is for this ClipCommand.
		ClipSettings dragSettings;
		EditorCameraPanel* cameraPanel = nullptr;
		bool isCameraMode = false;       // The cameras are shown in place of the media.
		int paintedClip = 0;             // The whole picture of this clip is shown while its mask is painted.
		int strokeCount = 0;             // Every stroke is undone by itself.
		EditorItemsLayer* itemsLayer = nullptr;

		std::vector<Scene> undoStates;
		std::vector<Scene> redoStates;
		std::wstring lastChange;     // Changes of the same kind right after each other are undone together.
		ULONGLONG lastChangeTime = 0;

		std::vector<EditorTimelineClip> copiedClips; // Only one of them has something.
		std::vector<TimelineItem> copiedItems;

		EditorPanel* previewPanel = nullptr;
		EditorIconButton* previewMoreButton = nullptr;
		PictureBox* previewPicture = nullptr;
		Label* currentTimeLabel = nullptr;
		Label* totalTimeLabel = nullptr;
		EditorIconButton* playButton = nullptr;
		EditorCommandButton* qualityButton = nullptr;
		EditorIconButton* fitButton = nullptr;
		EditorCommandButton* aspectRatioButton = nullptr;
		EditorIconButton* emptyAreasButton = nullptr;
		EditorIconButton* platformButton = nullptr;
		EditorIconButton* fullscreenButton = nullptr;
		EditorPreviewOverlay* platformOverlay = nullptr;
		EditorEmptyAreasOverlay* emptyAreasOverlay = nullptr;
		EditorPreviewMinimap* previewMinimap = nullptr;
		EditorLevelMeter* levelMeter = nullptr;
		EditorScopes* scopes = nullptr;

		EditorDetailsPanel* detailsPanel = nullptr;
		EditorCommandButton* editButton = nullptr;

		EditorTimeline* timeline = nullptr;
		EditorTimelineTabs* timelineTabs = nullptr;
		EditorVoicePanel* voicePanel = nullptr;
		ScreenRecorder screenRecorder;

		/* The timelines of the project. What's in the entry of the open one is old, its scene is in the control. */
		struct TimelineState
		{
			std::wstring name;
			Scene scene;
			double playheadSeconds = 0.0;
			int id = 0; // For the compound clips that are made of it.
			std::vector<Scene> undoStates;
			std::vector<Scene> redoStates;
		};

		std::vector<TimelineState> timelines;

		/* A piece of the timeline that was drawn beforehand, see EditorCompounds.cpp. */
		struct PreparedPart
		{
			double from = 0.0;
			double to = 0.0;
			std::wstring key;
			std::wstring path;
			MediaInfo info;
			bool isValid = true;
		};
		std::vector<std::shared_ptr<PreparedPart>> preparedParts;
		MediaFrameStream preparedStream;
		const PreparedPart* preparedPlaying = nullptr;
		double preparedStart = 0.0;
		int activeTimeline = 0;

		/* The gaps between the panels can be dragged, a double click makes the sizes follow the window again. */
		enum class PanelEdge
		{
			None,
			Media,
			Details,
			Timeline,
			Player, // Below the player of a tall window.
		};

		static constexpr float nameWidth = 90.0f; // Of the program's name in the top bar.

		float mediaWidth = 0.0f;     // 0 = follows the window.
		float detailsWidth = 0.0f;
		float timelineHeight = 0.0f;
		float playerHeight = 0.0f;
		bool isTall = false;         // The window is higher than wide: the player is at the top and everything else below it.
		PanelEdge hotEdge = PanelEdge::None;
		PanelEdge draggedEdge = PanelEdge::None;
		float edgeOffset = 0.0f;     // Between the pointer and the size it changes.

		bool IsSettingsPanelShown() const;
		Rect GetEdgeBounds(PanelEdge edge) const;
		PanelEdge EdgeAt(Point point) const;
		void FitOpenPopup();
		void LayoutChildren();
		void LayoutTopBar();
		void ShowLayoutMenu();
		void SetLayoutScheme(int scheme);
		void LayoutLeftPanel();
		void LayoutPreviewPanel();
		void LayoutDetailsPanel();
		void ApplyTab(int index);
		void UpdateTexts();
		void BuildTabs();
		void LayoutTab(float top);
		void UpdateTab();
		void UpdateTabTiles();
		void ChooseReadyLook(int index, bool isForAllClips);
		int* GetCategory();
		std::vector<std::wstring> GetCategories() const;
		int GetTileCategory(int id) const;
		std::wstring GetFavoriteKind() const;
		static std::vector<std::wstring> GetFavorites();
		void ChangeFavorite(int id, bool isFavorite);
		void UpdateLookTarget(bool isForced);
		void UpdateItemViews();
		std::vector<const EditorMediaItem*> GetImportedSounds() const;
		void OnTabButton(int index);
		void OnTileClicked(int id);
		void OnTileAdded(int id);
		void OnLookSliderChanged(int row, float value);
		void OnLookKeyToggled(int row);
		void OnLookKeyStep(int row, int direction);
		void ChangeLook(const std::wstring& change, const std::function<void(ClipLook&)>& apply, bool isForAllClips = false);
		int GetTargetClip() const;
		SceneVisual GetTargetVisual() const;
		std::vector<BYTE> CreateSamplePixels(const std::shared_ptr<MediaAsset>& asset, int seed, int width, int height) const;

		void BuildClipPanel();
		bool GetSelectedSettings(ClipSettings& settings, ClipContext& context) const;
		void UpdateClipPanel();
		void UpdateClipTime();
		void UpdateClipFrame();
		void OnClipFrameChanged(const CanvasFrame& changed);
		void UpdateBrush();
		void OnBrushed(Point point, bool isStarting);
		void SetClipSettings(int id, const ClipSettings& settings, double durationSeconds);
		void ApplySettings(int id, const ClipSettings& settings);
		void ChangeSelectedSettings(const std::wstring& change, const ClipSettings& settings);
		void ChangeSelectedLook(const std::wstring& change, const std::function<void(ClipLook&)>& apply);
		void ChangeColors(const std::wstring& change, const std::function<void(ClipSettings&)>& apply, bool isForAllClips = false);
		void OnClipCommand(ClipCommand command, int value);
		void OnColorPicked(Point point);
		void StartClipTask(bool isTracking);

		void StartFileTask(const std::wstring& title, const std::function<bool(FileTask&)>& run, const std::function<void(bool)>& finish);
		void StopFileTask();
		void DownloadUpscaler(UpscaleLibrary library);
		void UpdateCaptionRows();
		void StartCaptions();
		void AddCaptions(const std::vector<Caption>& captions, double from, double to);
		void UpdateTranslationRows();
		std::vector<Caption> GetSubtitleCaptions(std::vector<int>& ids) const;
		void StartTranslation();
		void ApplyTranslation(const std::vector<int>& ids, const std::vector<Caption>& captions, const std::vector<Caption>& translated, bool isBelow);
		void ChooseSubtitleStyle(int id);
		void AddPresetTiles(std::vector<LibraryTile>& tiles, const std::wstring& text, float size) const;
		void ShowTileMenu(int id, Point point);
		void PollFileTask();
		std::vector<std::pair<double, double>> FindPauses(bool isWaiting) const;
		void ShowPausePopup(Point point);
		void FindClipStutters(Point point);
		void ShowStutterPopup(Point point, const std::map<int, StutterReport>& reports);

		JsonValue DescribeProject() const;
		JsonValue DescribeClip(int id) const;
		const EditorMediaItem& FindAgentMedia(const JsonValue& arguments) const;
		void ChangeForAgent(const std::function<void(Scene&, int&)>& change);
		AgentAnswer AnswerWithItems(const std::vector<int>& ids) const;
		AgentAnswer ImportForAgent(const JsonValue& arguments);
		AgentAnswer AddForAgent(const std::string& tool, const JsonValue& arguments);
		AgentAnswer ChangeItemsForAgent(const JsonValue& arguments);
		AgentAnswer CutForAgent(const std::string& tool, const JsonValue& arguments);
		AgentAnswer ShowFramesToAgent(const JsonValue& arguments);
		AgentAnswer StartAgentTask(const std::string& name, const std::wstring& title, const std::function<bool(FileTask&, std::wstring&)>& run, const std::function<void(AgentTask&)>& finish);
		AgentAnswer FindMomentsForAgent(const JsonValue& arguments);
		AgentAnswer ListenForAgent(const JsonValue& arguments);
		AgentAnswer TranslateForAgent(const JsonValue& arguments);
		AgentAnswer ExportForAgent(const JsonValue& arguments);
		AgentAnswer GetTaskForAgent(const std::string& tool, const JsonValue& arguments);
		AgentAnswer SetProjectForAgent(const JsonValue& arguments);
		void RemoveTimeParts(const std::vector<std::pair<double, double>>& parts);
		void ToggleBeats();
		static std::wstring CreateMadeFile(const std::wstring& source, const std::wstring& addition, const std::wstring& extension);
		void ReplaceAsset(int id, const std::shared_ptr<MediaAsset>& before, const std::shared_ptr<MediaAsset>& made, double start, double seconds, bool isSamePicture);
		void ReverseClip();
		bool AskForSubjectFinder(SubjectKind kind, const std::wstring& title) const; // Nothing is downloaded without a yes.
		void RemoveClipBackground(SubjectKind kind);
		void ReframeClips(bool isForAll);
		void SplitByScenes();
		void ReplaceClip();
		void ToggleClip();
		void SelectClipRange();
		void ExportSelection();
		void ShowError(const std::wstring& text, const std::wstring& title) const;
		std::vector<MediaExportSound> CollectSounds(const Scene& scene, bool isWithClips) const;

		void BuildTools();
		std::wstring GetCommandTip(TimelineCommand command) const;
		bool IsClipCommandShown(TimelineCommand command) const;
		void ShowCommandMenu(TimelineCommand command, Point point);
		void OpenToolPopup(Point point, const std::function<std::vector<PropertyRow>(EditorToolPopup&)>& build, const std::function<void()>& onClosed = nullptr, bool isAboveTimeline = false);
		void ChangeSelectedFlag(bool ClipSettings::* flag, bool isOn);
		void RotateClip();
		Scene* FindNestedScene(int id);
		MediaExportSettings GetCacheSettings(const Scene& scene, bool isForPlayer) const;
		void MakeCompound();
		void StartNestedRender(const Scene& scene, int id, const std::wstring& name, const std::shared_ptr<MediaAsset>& asset, const std::function<void(bool)>& finish);
		void UpdateCompounds();
		bool AreCompoundsReady();
		void OpenCompound();
		void BreakCompound();
		void PreparePreview();
		bool PrepareExport(const EditorExportRequest& request, QueuedExport& prepared);
		void RunExport(const QueuedExport& prepared);
		void QueueExport(const EditorExportRequest& request);
		void StartNextExport();
		std::vector<std::wstring> GetReservedExportFiles() const;
		void ShowExportQueue();
		void UpdateExportButton();
		void Shuttle(int direction);
		void SynchronizeSelection();
		void ShowLevelVolumePopup(Point point);
		void LevelSoundVolume(float offsetDb = 0.0f);
		void UpdateMeters();
		void UpdatePreparedParts();
		const PreparedPart* FindPreparedPart(double seconds) const;
		void ForgetPreparedParts();
		bool UpdatePreparedPicture(double seconds);
		void AddTimeline(bool isCopy);
		void OpenTimeline(int index);
		void StoreTimeline();
		void ShowTimelineTabMenu(int index, Point point);
		void DeleteTimeline(int index);
		void UpdateTimelineTabs();
		void SetTimelines(const ProjectData& project);
		void BuildCameras();
		void MakeMultiCamera();
		void ShowCameras(bool isShown);
		const EditorTimelineClip* GetCameraClip() const;
		const TimelineItem* GetCameraSound(int& camera) const;
		void UpdateCameras();
		void ChooseCamera(int camera);
		void ShowCameraSounds(Point point);
		void SaveAsTemplate();
		void ShowMarkerName(int index, Point point);
		void ShowChapters();
		void ShowVoicePanel();
		void ToggleVoiceRecording();
		void StartVoiceRecording();
		void PollVoicePanel();
		void ShowMediaMenu(int kind);
		void RecordScreen();

		void BuildTransitionPanel();
		void UpdateTransitionPanel();
		void ChangeTransition(const std::wstring& change, LookTransition transition, float seconds, bool isForAllClips);
		void BuildTextPanel();
		void UpdateTextPanel();
		void OnTextCommand(TextCommand command);
		bool GetTrackingFrame(CanvasFrame& frame) const;
		const SceneVisual* FindVideoBelow(const std::vector<SceneVisual>& visuals, const TimelineItem& item) const;
		void StartTextTracking();
		void FinishTextTracking(const ClipTask& task);
		void StartSpeech(bool isAudition);
		void PollSpeechTask();
		void StopClipTask();
		void PollClipTask();
		double GetLocalSeconds(double startSeconds, double durationSeconds) const;

		void SaveUndoState(const std::wstring& change);
		void Undo();
		void Redo();
		void RestoreState(std::vector<Scene>& from, std::vector<Scene>& to);
		void OnSceneEdited(bool isStreamChanged);
		void OnTimelineDragChanged(); // While something on the timeline is dragged, before it's released.
		void OnToolbarCommand(TimelineCommand command);
		bool IsToolbarCommandEnabled(TimelineCommand command) const;
		int GetCutTarget() const;
		void SplitAt(int id, double seconds);
		void SplitEverything();
		void TrimToPlayhead(bool isLeft);
		void InsertClip(const EditorTimelineClip& clip, int index);
		void CopySelection();
		void CutSelection();
		void PasteSelection();
		void PasteAttributes();
		void GroupSelection(bool isGrouped);
		void AddAdjustment();
		bool CanDetachSound(bool isEveryTrack) const;
		void DetachSound(bool isEveryTrack = false); // With every sound track of the file on a line of its own.
		void MoveToOtherTrack();
		void MoveLayer(int direction);
		void FreezeFrame();
		void GoToCut(int direction);
		void AddKeyframes();
		void ChangeVolume(float difference);
		void ShowSelectedFile();
		void ShowTimelineMenu(Point point);
		EditorTimelineClip CreateClip(const EditorMediaItem& item);
		EditorMediaItem CreateMediaItem(const std::shared_ptr<MediaAsset>& asset);
		void PrepareAsset(const std::shared_ptr<MediaAsset>& asset);
		void DragMedia(int itemIndex, Point point, bool isDropped);
		void DragLibraryTile(int tileId, Point point, bool isDropped); // Any tile that can be pulled to the timeline.
		void DragTransitionTile(int transitionId, Point point, bool isDropped);
		void DragEffectTile(int tileId, Point point, bool isDropped);
		void DragFilterTile(int tileId, Point point, bool isDropped);
		void DragItemTile(int tileId, Point point, bool isDropped);   // Texts and stickers.
		void DragSoundTile(int tileId, Point point, bool isDropped);

		ProjectData CreateProjectData();
		void KeepVersionBeforeSaving();
		void AskAboutMissingFiles(ProjectData& project);
		void SaveProjectAs();
		void ShowVersions();
		void PackProject();
		void ShowSettings();
		void MarkChanged();
		void PollAutosave();
		bool SaveProject();
		void UpdateSaveLabel();
		void SetProject(const std::wstring& name);
		void PollRecording();
		void StopRecording();

		void AddItem(TimelineItem item);
		void ChangeItem(const TimelineItem& item);
		void OnSelectionChanged();
		void DeleteSelection();
		void DuplicateSelection();
		void SplitSelection();
		void AddText(int styleIndex, const std::wstring& preset = L"");
		void AddSticker(int stickerIndex);
		void AddPictureSticker();
		void AddSound(const std::wstring& name, std::shared_ptr<MediaAsset> asset);
		void AddSubtitle();
		void ImportSubtitles();
		int ImportSubtitleFile(const std::wstring& path);
		void ExportSubtitles();
		void StopAudition();

		Scene GetExportScene(double& durationSeconds) const; // The range, or everything.
		void StartTour();
		MediaExportProject CreateExportProject(bool isWithSubtitles = true) const;
		MediaExportProject CreateExportProject(Scene scene, double durationSeconds) const;
		bool WriteExportSubtitles(const std::wstring& path) const;
		bool RenderTimelineFrame(double seconds, int maxWidth, int maxHeight, MediaDecodedFrame& frame);
		void GetCanvasSize(int maxWidth, int maxHeight, int& width, int& height) const;
		void GetPlayerSize(int& width, int& height) const;
		FrameRequest CreateFrameRequest(const SceneVisual& visual, double seconds, int width, int height, bool isForPlayer = true, bool isReduced = false) const;
		void UpdatePausedPicture();
		void ShowCanvas(const std::vector<BYTE>& canvas, int width, int height, const std::vector<BYTE>* coverage = nullptr);
		void StopStreams();
		void RestartPlayback();
		bool UpdatePreroll();
		void PrepareStreams(double seconds, bool isVisibleNow);
		void GetPlaybackSize(int& width, int& height) const;
		void GetSourceSize(int& width, int& height) const;
		void PollSourceFrame();
		static CacheMode GetCacheMode();
		static int GetCacheSizePreset(); // 0 = full, 1 = lots, 2 = medium, 3 = little.
		void SetCacheSizePreset(int preset);
		std::wstring GetCacheKey(long long second);
		void FollowRevision();
		bool CheckCache();
		void GetCacheSize(int& width, int& height) const;
		void UpdateCacheFormat();
		void UpdateCacheRun(double seconds);
		void UpdateCacheFiller();
		void ResetPreviewCache();
		std::shared_ptr<const PreviewFiller::Job> CreateCacheJob(long long from, long long to);
		bool ShowCachedPicture(double seconds, int nextCount);
		void UpdatePlayback(double seconds);
		int GetProjectFrameRate() const;
		int GetPlayerFrameRate() const;
		void SetPreviewFrameRate(int framesPerSecond);
		void StepFrames(int count);
		std::wstring GetStreamKey() const;
		LevelPoints GetSoundLevels(int id) const;
		std::wstring GetSoundKey(int id) const;
		void PrepareSound(int id, double seconds, bool isReplaced);
		void UpdateSounds(double seconds);
		void UpdateTimecode(float seconds);
		void UpdatePreviewScaling();
		void UpdatePreviewToolbar();
		float GetPreviewAspectRatio() const;
		std::wstring GetPreviewAspectLabel() const;
		std::wstring GetPreviewAspectButtonLabel() const;
		void GetPreviewDecodeSize(int& width, int& height) const;
		void SetPreviewQuality(int quality);
		void SetPreviewAspect(int aspect);
		void ToggleEmptyAreas();
		void SetPreviewZoom(float zoom);
		void SetPreviewZoomAt(float zoom, Point anchor); // Anchor is inside the preview stage.
		void SetPreviewViewCenter(float x, float y);    // The picture point in the middle of the player, from 0 to 1.
		void UpdatePreviewView();
		Rect GetPreviewBaseImageBounds() const;         // Fitted picture at zoom 1, in the stage's coordinates.
		Rect GetPreviewImageBounds() const;             // With zoom and pan.
		void SetShortsPlatform(int platform);
		void SetHardwareDecoder(MediaHardwareDecoder decoder);
		void SetHardwareEncoder(MediaHardwareEncoder encoder);
		void SetExportCodec(MediaVideoExportCodec codec);
		void UpdateAccelerationDetails();
		std::wstring GetAccelerationDetailsText() const;
		bool GetCurrentPreviewFrame(int maxWidth, int maxHeight, MediaDecodedFrame& frame);
		bool GetShownFrame(MediaDecodedFrame& frame) const;
		void StopSourceAnimation();
		void ImportMedia();
		void RecordMedia();
		void TogglePlayback();
		void StartPlayback();
		void StopPlayback(bool refreshFrame);
		void SchedulePreview(float seconds, float otherSeconds = -1.0f);
		void PreviewSourceFrame();
		void ApplyPreviewFrame(const MediaDecodedFrame& frame);
		void LeaveSourcePreview();
		void OnMediaSelectionChanged(int itemIndex);
		void UpdateDetailsFromTimeline();
		void OnAnimationTick();
		void ToggleFullscreen();
		void ToggleMediaPanel();
		void RenameProject(const std::wstring& name);
		void DeleteSelectedMedia();
		void ResetProjectSettings();
		void ExportVideo();
		void ExportCurrentFrame();
		void StartExport(const EditorExportRequest& request);
		void PollExportJob();
		bool HandleHotkey(const KeyEventArgs& e);
		std::vector<MenuItem> BuildMainMenuItems();
		std::vector<MenuItem> BuildDetailsMenuItems();
		std::vector<MenuItem> BuildPreviewMenuItems();
		void ShowMainMenu();
		void ShowDetailsMenu();
		void ShowPreviewMenu();
		void ShowQualityMenu();
		void ShowAspectMenu();
		void ShowPlatformMenu();
		void ShowZoomPopup();
		void ShowAccelerationDialog();
		void ShowCoverDialog();
		void SetCover(const ProjectCover& newCover, std::shared_ptr<Gdiplus::Bitmap> picture);
		void SaveCoverBeside(const std::wstring& videoPath);
		void ShowExportSettingsPopup();
		void ShowHotkeysDialog();


	public:
		std::function<void()> onBackToHome;
		std::function<void()> onOpenGallery;
		std::function<void()> onNewProject;
		std::function<void(const std::wstring&)> onOpenProject; // Empty = the user has to choose one.
		std::function<void()> onFullscreenChanged;

		static constexpr float topBarHeight = 40.0f;        // It's the title bar of the window too, see Shell.
		static constexpr float windowButtonsWidth = 138.0f; // Of the buttons that lie on it at the right.


		explicit EditorPage(Window* window);
		~EditorPage() override;

		void Build();

		/* Projects are files, see ProjectFile. Changes are saved by themselves, closing one writes what's left. */
		bool OpenProject(const std::wstring& path, bool isNew = false);
		void OfferTour(); // Only once, with the first project.
		bool CloseProject(); // False when the user wants to stay.
		bool HasProject() const;
		bool IsExportRunning() const; // True while a video, GIF or sound is being made or shown as finished.

		/* Carries out what an AI agent asks for. The arguments fit to the schema of the tool already. */
		AgentAnswer RunAgentTool(const std::string& tool, const JsonValue& arguments);

		void OnProjectsMoved(const std::wstring& from, const std::wstring& to);
		const std::wstring& GetProjectName() const;
		int GetActiveTab() const;
		bool IsDetailsVisible() const;
		bool IsFullscreen() const;

		/* Imports the files with FFmpeg probing and thumbnail decoding, returns how many were added to the media list. */
		int ImportMediaFiles(const std::vector<std::wstring>& paths, std::wstring* problems = nullptr); // Without a place for the problems a message shows them.
		void DropFiles(const std::vector<std::wstring>& paths, Point point);
		void DragFilesOver(const std::vector<std::wstring>& paths, Point point);
		void DragFilesLeft();
		void AddMediaToTimeline(int itemIndex);
		void SeekTo(float seconds);
		int GetMediaCount() const;

		/* Sets every text again after the language has changed. */
		void ApplyLanguage();
		void ShowTab(int index);

		void OnPaint(Graphics& graphics) override;
		void OnThemeChanged() override;
		void OnBoundsChanged() override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnDoubleClick(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;
		void OnCaptureLost() override;
	};
}
