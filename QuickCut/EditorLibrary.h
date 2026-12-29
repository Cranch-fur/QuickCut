#pragma once
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Controls/Ranges.h"
#include "Controls/TextInputs.h"
#include "Core/Control.h"
#include "TimelineItems.h"






/*
	The controls behind the tabs of the editor: tiles to choose from, lists of sliders, the subtitles,
	the properties of what's selected on the timeline and the layer above the player where texts and stickers are moved.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	/* A control whose content scrolls vertically when it's higher than the control. */
	class EditorScrollView : public Control
	{
	private:
		ScrollBar* scrollBar = nullptr;


	protected:
		static constexpr float scrollBarRoom = 14.0f;

		float scrollY = 0.0f;
		float contentHeight = 0.0f;

		void SetScroll(float value);
		void UpdateScroll();
		void ShowRange(float top, float bottom);
		virtual void OnScrolled();


	public:
		EditorScrollView();

		bool OnMouseWheel(const MouseEventArgs& e) override;
	};




	/* The numbers of the tiles of one kind in the favorites, for example "effect12" with the kind "effect". */
	std::set<int> GetFavoriteIds(const std::vector<std::wstring>& favorites, const std::wstring& kind);

	struct LibraryTile
	{
		std::wstring name;
		std::wstring searchName;                                // The name in English, also found when the shown one is translated.
		std::wstring badge;                                     // In the corner of the picture.
		std::shared_ptr<Gdiplus::Bitmap> picture;
		std::function<void(Graphics&, const Rect&, Color)> paint; // Instead of the picture, gets its background.
		std::function<void(Graphics&, const Rect&, float)> animate; // While the pointer is above it, with the seconds since then.
		std::function<void(Graphics&, const Rect&)> hoverPaint; // Replaces the picture while the pointer is above it.
		int id = 0;
		bool isChecked = false;
		bool isFavorite = false;                                // With a star, and in front of the others.
	};

	/* Whether every word of the search is in the shown or the English name, in any case. */
	bool IsLibraryNameFound(const std::wstring& name, const std::wstring& originalName, const std::wstring& search);




	/* Tiles with a picture and a name. There are as many columns as fit. */
	class EditorLibraryGrid : public EditorScrollView
	{
	private:
		std::vector<LibraryTile> tiles;
		std::vector<int> shownTiles;
		std::wstring searchText;
		int columnCount = 1;
		float tileWidth = 100.0f;
		float tileHeight = 90.0f;
		int hotTile = -1;
		int pressedTile = -1;
		int focusedTile = 0;
		bool isAddHot = false;
		bool isStarHot = false;
		bool isDragging = false;
		Point pressPoint;
		Point dragPoint;
		ULONGLONG hoverStart = 0;

		void UpdateTiles();
		void UpdateAnimation();
		void UpdateDragPreview();
		Rect GetTileBounds(int position) const;
		Rect GetPictureBounds(const Rect& tile) const;
		Rect GetAddBounds(const Rect& tile) const;
		int TileAt(Point point) const;
		Rect GetStarBounds(const Rect& tile) const;
		void OnScrolled() override;


	public:
		float minimumTileWidth = 104.0f;
		float pictureRatio = 9.0f / 16.0f;    // Height / width.
		bool hasAddButton = false;            // A plus in the corner of a hovered tile.
		bool canDragTiles = false;            // Tiles can be pulled out of the grid, like transitions to a cut of the timeline.
		std::wstring dragHint;                // What the tooltip says about pulling a tile out, in English for Tr().
		int activeId = -1;                    // The tile that's playing.
		std::function<void(int)> onTileClick; // With the tile's id.
		std::function<void(int)> onTileAdd;   // The plus or a double click.
		std::function<void(int, Point, bool)> onTileDragged; // The tile, the pointer in window coordinates, and whether it's dropped.
		std::function<void()> onTileDragCanceled;
		bool hasFavorites = false;            // A star in the right corner.
		std::function<void(int, bool)> onFavoriteChanged;
		std::function<void(int, Point)> onTileMenu; // A right click, in window coordinates.


		EditorLibraryGrid();
		~EditorLibraryGrid() override;

		void SetTiles(std::vector<LibraryTile> newTiles);
		void SetSearch(const std::wstring& text);
		void SetChecked(const std::function<bool(int)>& isChecked);

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnDoubleClick(const MouseEventArgs& e) override;
		void OnCaptureLost() override;
		bool OnContextMenu(Point windowPoint) override;
		bool OnKeyDown(const KeyEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		int GetActivePart() const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};




	struct SliderRow
	{
		std::wstring name;
		float minimum = 0.0f;
		float maximum = 100.0f;
		float value = 0.0f;
		float defaultValue = 0.0f;  // A double click goes back to it.
		std::function<std::wstring(float)> format;

		/* Keyframes: -1 = the value can't be animated, 0 = there are none, 1 = there are some, 2 = there's one now. */
		int keyState = -1;
		bool hasPreviousKey = false;
		bool hasNextKey = false;
	};




	/* Named sliders with their values, for example the color correction. */
	class EditorSliderList : public EditorScrollView
	{
	private:
		std::vector<SliderRow> rows;
		int hotRow = -1;
		int draggedRow = -1;
		int focusedRow = 0;

		Rect GetRowBounds(int row) const;
		Rect GetTrackBounds(int row) const;
		int RowAt(Point point) const;
		void ChangeValue(int row, float value);
		int KeyPartAt(int row, Point point) const;


	public:
		static constexpr float rowHeight = 46.0f;

		std::function<void(int)> onKeyToggled;
		std::function<void(int, int)> onKeyStep; // To the keyframe before (-1) or behind (1).

		std::function<void()> onChangeStarted;        // Before the first change of a drag, a click or a key.
		std::function<void(int, float)> onValueChanged;


		EditorSliderList();

		void SetRows(std::vector<SliderRow> newRows);
		void SetValue(int row, float value);
		int GetRowCount() const;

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




	/* The subtitles with their times. */
	class EditorSubtitleList : public EditorScrollView
	{
	private:
		std::vector<TimelineItem> items;
		int selectedId = -1;
		int hotRow = -1;
		int pressedRow = -1;

		int RowAt(Point point) const;


	public:
		static constexpr float rowHeight = 48.0f;

		std::function<void(int)> onSelected; // With the item's id.


		EditorSubtitleList();

		void SetItems(const std::vector<TimelineItem>& newItems, int newSelectedId);

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};






	/* A frame with handles above the player: a clip, a mask or an object to follow. The numbers are parts of the canvas. */
	struct CanvasFrame
	{
		bool isShown = false;
		bool isRotatable = true;
		bool isClip = true;     // Holds on to the middle of the canvas, and a click beside it chooses something else.
		bool isRound = false;
		float centerX = 0.5f;
		float centerY = 0.5f;
		float width = 1.0f;
		float height = 1.0f;
		float rotation = 0.0f;
	};




	/* The texts and stickers above the picture of the player. They are selected, moved and resized with the mouse. */
	/* A mask that's painted in the player: where its picture lies on the canvas, and what was painted so far. */
	struct CanvasBrush
	{
		bool isShown = false;
		float size = 0.1f;          // Of the canvas' height.
		ClipPlacement placement;
		float offsetX = 0.0f;       // The mask can be moved and turned, both inside of the picture.
		float offsetY = 0.0f;
		float rotation = 0.0f;
		BrushStrokes strokes;
	};




	class EditorItemsLayer : public Control
	{
	private:
		std::vector<TimelineItem> sourceItems;
		std::vector<TimelineItem> items; // With the values their keyframes have now.
		double seconds = 0.0;
		int selectedId = -1;
		int draggedId = -1;
		bool isResizing = false;
		bool isMoved = false;
		Point dragStart;
		TimelineItem dragItem;

		enum class FramePart
		{
			None,
			Body,
			Corner,
			Turn,
		};

		CanvasFrame frame;
		CanvasFrame dragFrame;
		FramePart draggedFramePart = FramePart::None;

		CanvasBrush brush;
		std::shared_ptr<Gdiplus::Bitmap> brushPicture;
		bool isBrushing = false;
		Point brushPoint;
		bool isBrushPointShown = false;

		void PaintBrush(Graphics& graphics);
		Point ToCanvasPart(Point point) const;

		std::vector<Point> GetFrameCorners(const CanvasFrame& shown) const;
		Point GetTurnHandle(const CanvasFrame& shown) const;
		FramePart FramePartAt(Point point) const;
		void DragFrame(Point point);
		void PaintFrameHandles(Graphics& graphics);

		Rect GetCanvas() const;
		Point ToItemSpace(const TimelineItem& item, Point point) const;
		Point GetHandle(const TimelineItem& item) const;
		int ItemAt(Point point) const;
		const TimelineItem* FindItem(int id) const;


	public:
		float zoom = 1.0f; // Of the picture below.
		float aspect = 16.0f / 9.0f; // Of the canvas that's shown.
		Point pan;                   // How far the zoomed canvas is moved from the middle of the player.
		bool isInteractive = true;
		std::wstring countdown;                      // A large number over the picture.
		std::function<void(int)> onItemSelected; // -1 = none.
		std::function<void()> onChangeStarted;
		std::function<void(const TimelineItem&)> onItemChanged;
		bool isPicking = false;                      // The next click takes a color.
		std::function<void(Point)> onPicked;         // A part of the canvas.
		std::function<bool(Point)> onPictureClicked; // Nothing of the layer is there. True when there's a clip, its frame is set then.
		std::function<void(Point, bool)> onBrushed; // A part of the canvas, and whether a new stroke starts there.
		std::function<void()> onFrameStarted;
		std::function<void(const CanvasFrame&)> onFrameChanged;


		EditorItemsLayer();

		void SetFrame(const CanvasFrame& newFrame);
		void SetBrush(const CanvasBrush& newBrush);
		bool IsBrushing() const;

		void SetItems(const std::vector<TimelineItem>& newItems, int newSelectedId);
		void SetTime(double newSeconds);

		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnCaptureLost() override;
		void OnMouseLeave() override;
	};
}
