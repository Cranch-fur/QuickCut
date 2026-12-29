#pragma once
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "ClipSettings.h"
#include "Controls/ColorPicker.h"
#include "Controls/TextInputs.h"
#include "EditorLibrary.h"






/*
	The rows of the clip settings: headings with a check box, sliders with a number box, choices, tiles, curves.
	Every row that can be animated has a button for keyframes with an arrow to the one before and the one behind it.
	The list only shows what it's given and reports what the user does, ClipPanel decides what the rows mean.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class PropertyRowKind
	{
		Header,
		Slider,
		Numbers,  // One or two number boxes without a slider.
		Toggle,
		Choice,
		Color,
		Tiles,
		Buttons,  // Glyphs side by side.
		Swatches,
		Curve,
		Equalizer, // A slider that stands upright for every number.
		Text,
		Command,
		Note,
		Divider,
	};




	enum class PropertyKeyState
	{
		None,    // There are no keyframes.
		Between, // There are some, but not at this time.
		On,
	};




	struct PropertyNumber
	{
		std::wstring label;
		float value = 0.0f;
		float minimum = 0.0f;
		float maximum = 100.0f;
		float defaultValue = 0.0f;
		float step = 1.0f;
		int decimalPlaces = 0;
		std::wstring unit;
		std::function<void(float)> onChanged;
	};




	struct PropertyTile
	{
		std::wstring name;
		std::function<void(Graphics&, const Rect&, Color, float)> paint; // The area, the color below it and the time while the pointer is above the tile, otherwise -1.
		bool isFavorite = false; // A filled star in the right corner.
	};




	struct PropertyRow
	{
		PropertyRowKind kind = PropertyRowKind::Slider;
		std::wstring name;
		std::wstring accessibleName;              // For a screen reader when the visible row has no label of its own.
		std::wstring hint;                        // A gray text below the name.
		bool isEnabled = true;

		/* Keyframes. */
		bool isAnimatable = false;
		PropertyKeyState keyState = PropertyKeyState::None;
		bool hasPreviousKey = false;
		bool hasNextKey = false;
		std::function<void()> onKeyToggled;
		std::function<void(int)> onKeyStep;       // -1 or 1.

		/* A heading, or a switch. */
		bool isCheckable = false;
		bool isChecked = false;
		bool isExpandable = false;
		bool isExpanded = true;
		std::function<void(bool)> onChecked;
		std::function<void()> onExpanded;
		std::function<void()> onReset;

		std::vector<PropertyNumber> numbers;
		std::vector<Color> gradient;              // Of the slider's line.
		std::vector<float> ticks;                 // Values at equal distances, the slider goes from one to the next.
		bool isDialShown = false;

		std::vector<std::wstring> options;
		int selectedIndex = -1;
		std::function<void(int)> onChosen;        // Of a choice, tile, button or swatch.
		std::vector<PropertyTile> tiles;
		bool hasFavorites = false;                // A star in the right corner of every tile.
		std::function<void(int, bool)> onFavoriteChanged; // Of a tile and its new state.
		bool isCompact = false;                   // Small tiles without names.
		std::vector<int> glyphs;                  // Of the buttons, see PaintButtonGlyph. -1 = a gap.
		std::vector<bool> toggled;                // The buttons that are pressed.
		std::function<void(const Rect&)> onOpened; // Of a choice that opens a list of its own instead of a menu, gets the area of the box.
		std::vector<Color> swatches;
		bool hasPicker = false;                   // A pipette in front of the swatches or the color. It's reported as -1.
		bool isPicking = false;
		Color color;
		std::function<void(Color)> onColorChanged;

		CurvePoints points;
		bool isSpeedCurve = false;
		Color curveColor;
		float marker = -1.0f;                     // Where the playhead is.
		std::function<void(const CurvePoints&)> onCurveChanged;

		std::wstring text;
		std::function<void(const std::wstring&)> onTextChanged;
		std::wstring placeholder;
		bool isMultiline = false;
		float progress = -1.0f;                   // Below a command.
	};




	/* The box that opens above a number to type another one. */
	class PropertyValueBox : public TextBox
	{
	private:
		bool isClosing = false;

		void Close(bool isAccepted);


	public:
		std::function<void(bool)> onClosed;


		PropertyValueBox();

		void Open(const Rect& area, const std::wstring& value);
		bool OnKeyDown(const KeyEventArgs& e) override;
		void OnFocusChanged(bool focused) override;
	};




	/* The buttons above can show: six ways to line up a picture, then bold, italic, underlined, three ways to write letters and six alignments of a text. */
	enum class ButtonGlyph
	{
		AlignPicture = 0,
		Bold = 6,
		Italic,
		Underlined,
		UpperCase,
		LowerCase,
		TitleCase,
		AlignText,
		Count = AlignText + 6,
	};




	class EditorPropertyList : public EditorScrollView
	{
	private:
		enum class Part
		{
			None,
			Check,
			Expand,
			Reset,
			KeyBefore,
			Key,
			KeyBehind,
			Slider,
			Number,
			StepUp,
			StepDown,
			Dial,
			Option,
			Favorite,
			Picker,
			CurvePoint,
			CurveArea,
			Band,
			Command,
		};

		/* The parts that react to the mouse are collected while they're painted, so what's seen and what's hit is always the same. */
		struct Area
		{
			Rect bounds;
			int row = -1;
			Part part = Part::None;
			int index = 0;
		};

		std::vector<PropertyRow> rows;
		std::vector<Area> areas;
		Area hot;
		Area pressed;
		bool isDragging = false;
		Rect dragBounds;
		int focusedRow = -1;
		int focusedIndex = 0; // The tile, button or number of it.
		ULONGLONG hoverStart = 0;
		PropertyValueBox* valueBox = nullptr;
		int editedRow = -1;
		int editedNumber = 0;
		TextBox* textBox = nullptr;
		bool isUpdating = false;
		std::vector<ColorPickerButton*> colorButtons; // One for every row with a color, from the top to the bottom.
		std::vector<int> colorRows;

		float GetRowHeight(const PropertyRow& row) const;
		float GetRowWidth() const;
		int GetTileColumns(const PropertyRow& row) const;
		float GetTileSize(const PropertyRow& row) const;
		float GetTileStep(const PropertyRow& row) const;
		Rect GetRowBounds(int row) const;
		void Layout();
		void OnScrolled() override;

		void AddArea(const Rect& bounds, int row, Part part, int index = 0);
		Area AreaAt(Point point) const;
		bool IsHot(int row, Part part, int index = 0) const;
		static float ToPart(const PropertyRow& row, float value);
		static float FromPart(const PropertyRow& row, float part);
		static std::wstring FormatNumber(const PropertyNumber& number);
		void ChangeNumber(int row, int index, float value);
		void DragTo(Point point);
		void OpenValueBox(int row, int index, const Rect& area);
		void UseArea(const Area& area);
		bool IsUsable(int row) const;
		int GetChoiceCount(const PropertyRow& row) const;
		std::wstring GetChoiceName(const PropertyRow& row, int index) const;
		void FocusRow(int row);
		void UseRow(bool isSpace);
		void MoveCurvePoint(int row, int index, float changeX, float changeY);
		bool AddCurvePoint(int row);
		bool RemoveCurvePoint(int row);
		bool ToggleFavorite(int row);
		static std::wstring FormatWithUnit(const PropertyNumber& number);
		void UpdateAnimation();

		void PaintKeys(Graphics& graphics, int row, float right, float centerY, Color surface);
		void PaintNumber(Graphics& graphics, int row, int index, const Rect& bounds, Color surface);
		void PaintHeader(Graphics& graphics, int row, const Rect& bounds, Color surface);
		void PaintSlider(Graphics& graphics, int row, const Rect& bounds, Color surface);
		void PaintNumbers(Graphics& graphics, int row, const Rect& bounds, Color surface);
		void PaintChoice(Graphics& graphics, int row, const Rect& bounds, Color surface);
		void PaintTiles(Graphics& graphics, int row, const Rect& bounds, Color surface);
		void PaintButtons(Graphics& graphics, int row, const Rect& bounds, Color surface);
		void PaintSwatches(Graphics& graphics, int row, const Rect& bounds, Color surface);
		float GetChartSide(float part) const;
		void PaintCurve(Graphics& graphics, int row, const Rect& bounds, Color surface);
		void PaintEqualizer(Graphics& graphics, int row, const Rect& bounds, Color surface);
		void PaintCommand(Graphics& graphics, int row, const Rect& bounds, Color surface);


	public:
		std::function<void()> onChangeStarted; // The mouse was pressed, everything until the next time belongs together.


		EditorPropertyList();
		~EditorPropertyList() override;

		void SetRows(std::vector<PropertyRow> newRows, bool isOtherPage);
		bool IsBusy() const;
		float GetPreferredHeight() const;
		void FocusText();
		void ShowHeader(const std::wstring& name); // At the top.

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnDoubleClick(const MouseEventArgs& e) override;
		void OnCaptureLost() override;
		bool OnKeyDown(const KeyEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		int GetActivePart() const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};




	/* The glyph of a keyframe: a diamond, filled when there's one at this time. */
	void PaintKeyframeMark(Graphics& graphics, Point center, float size, Color color, bool isFilled);
}
