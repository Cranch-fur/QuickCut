#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Controls/Ranges.h"
#include "Core/Control.h"
#include "Icons.h"
#include "Scene.h"






/*
	The timeline: a tool bar, the time ruler and a lane for every layer. The upper lanes lie in front of the lower ones in the video,
	the sounds are below them. Clips and items are moved between the lanes, trimmed at their ends and hold on to each other and the playhead.
	With the magnet the clips of the main track always follow each other without gaps.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class TimelineCommand
	{
		Add,
		Tool,
		Undo,
		Redo,
		Split,
		TrimLeft,
		TrimRight,
		Delete,
		Marker,

		/* Only while there's a clip they're for. */
		Crop,
		Edit,
		Captions,
		Scenes,
		AutoAdjust,
		Enhance,
		ExtractSound,
		EnhanceSound,

		Record,
		Magnet,
		Snap,
		Link,
		Axis,
		Fit,
		ZoomOut,
		ZoomIn,
		Count,
	};




	/* What a click on a clip does. */
	enum class TimelineTool
	{
		Select,
		Split,
		Slip,  // Another part of the file is shown, the clip stays where it is.
		Slide, // The clip moves between its neighbors, they get longer and shorter.
	};




	class EditorTimeline : public Control
	{
	private:
		static constexpr float toolbarHeight = 40.0f;
		static constexpr float rulerHeight = 26.0f;
		static constexpr float headerWidth = 130.0f;
		static constexpr float coverSize = 38.0f;
		static constexpr float laneGap = 4.0f;
		static constexpr float maximumScale = 600.0f; // Pixels per second.
		static constexpr float originalPart = 0.3f;     // Where the original volume is, from the top.

		enum class Part
		{
			None,
			Body,
			Start,
			End,
			Transition,
			TransitionEnd,
			Cut,       // Between two clips that touch: one gets longer and the other one shorter.
			FadeIn,
			FadeOut,
			Volume,
		};

		enum class DragMode
		{
			None,
			Playhead,
			Marquee, // A frame around several clips and items in the tool Select.
			Zoom,
			Move,
			Trim,
			Slip,
			Slide,
			Mark,
			Transition,
			TransitionMove, // A transition is pulled to another cut.
			Sound, // Its fades and its volume.
		};

		struct Lane
		{
			int key = 0;
			std::wstring name;
			EditorGlyph icon = EditorGlyph::None;
			Rect bounds; // Of the part behind the header.
		};

		/* A clip or an item below the pointer. */
		struct Hit
		{
			int id = 0;
			Part part = Part::None;
			int lane = 0;
		};

		/* A mark of the keyframes at one time. */
		struct KeyframeMark
		{
			int id = 0;
			double seconds = -1.0;
			Point center;
		};

		/* Where something that's dragged will be when it's dropped. */
		struct DropTarget
		{
			bool isValid = false;
			bool isMain = false;
			int index = 0;          // Between the clips of the main track.
			int layer = 0;
			bool isNewLayer = false;
			double startSeconds = 0.0;
		};

		Scene scene;
		std::vector<Lane> lanes;
		float lanesHeight = 0.0f;
		float laneScroll = 0.0f;
		ScrollBar* horizontalBar = nullptr;
		ScrollBar* verticalBar = nullptr;
		bool isUpdatingBars = false;

		double playheadSeconds = 0.0;
		PaintedLayer paintedContent; // Everything below the playhead.

		/* The pictures of the filmstrips in the size they're shown, making them small takes longer than everything else on the timeline. */
		struct SmallPicture
		{
			std::shared_ptr<Gdiplus::Bitmap> source; // Kept, so its address can't become the one of another picture.
			std::shared_ptr<Gdiplus::Bitmap> picture;
			int width = 0;
			int height = 0;
		};
		std::vector<SmallPicture> smallPictures;
		std::shared_ptr<Gdiplus::Bitmap> GetSmallPicture(const std::shared_ptr<Gdiplus::Bitmap>& source, int width, int height);
		double totalSeconds = 0.0;
		double scrollSeconds = 0.0;
		double pixelsPerSecond = 40.0;
		bool isFitted = true; // The whole timeline is in sight until the user zooms.
		bool isMagnetOn = true;
		bool isSnapOn = true;
		int selectedId = 0;
		std::vector<int> otherSelected; // Together with the first one.
		LinkSettings links;
		TimelineTool tool = TimelineTool::Select;
		bool isAxisOn = false;
		double hoverSeconds = -1.0;     // For the preview axis and the cut of the split tool.
		int hoverLane = 0;
		int selectedTransition = 0; // The clip behind it. Never together with a selected clip.
		int hotTransition = 0;
		int transitionDropClip = 0;       // The clip after the cut a dragged transition would be put on.
		int transitionDragFrom = 0;       // The clip whose transition is being moved, 0 = one from the list.
		LookTransition transitionDragValue = LookTransition::None;
		float transitionDragSeconds = 0.6f;
		std::wstring transitionDropName;
		int effectDropId = 0;             // The clip an effect dragged from the list would be put on.
		std::wstring effectDropName;
		double rangeStart = -1.0;
		std::vector<std::pair<double, double>> markedParts;
		std::vector<std::pair<double, double>> preparedParts;
		std::vector<std::pair<double, double>> readyParts; // Of the preview cache.
		void PaintReadyParts(Graphics& graphics);
		int revision = 0;
		unsigned long long usableCommands = 0; // A bit for each.
		void ReportChange(bool isDone);
		double rangeEnd = -1.0;
		std::wstring taskTitle;
		float taskProgress = 0.0f;
		bool isTaskCancelHot = false;

		DragMode dragMode = DragMode::None;
		bool isDragMoved = false;
		Point pointer;
		bool isCoverHot = false;
		bool isCoverPressed = false;
		std::shared_ptr<Gdiplus::Bitmap> cover;
		int frameRate = 30;
		bool isPointerInside = false;
		Point dragStart;
		Point dragPoint;
		Hit dragHit;
		Hit hotHit;
		double slipSeconds = 0.0;   // How far the shown part of the file was moved.
		bool isSlipAtEnd = false;
		double wantedSeconds = 0.0; // Where the edge would be if the file went on long enough.
		double dragOffset = 0.0; // Between the pointer and the start of what's dragged.
		Scene dragScene;
		DropTarget drop;
		double dropDuration = 0.0;
		std::wstring dropName;
		bool isSoundDropped = false;
		double snappedAt = -1.0; // Where a line shows what something holds on to.
		KeyframeMark hotMark;
		KeyframeMark draggedMark;
		bool isMarqueeAdditive = false;       // Ctrl or Shift keeps what was selected before.
		std::vector<int> marqueeBaseSelection; // What was selected before the frame began.
		int marqueePreviousTransition = 0;

		int hotCommand = -1;
		int pressedCommand = -1;
		int hotLane = -1;
		int hotLaneButton = -1;
		int pressedLane = -1;
		int pressedLaneButton = -1;

		void UpdateLanes();
		void UpdateView();
		void UpdateBars();
		void SetScroll(double seconds);
		void SetScale(double newScale, float aroundX);
		float GetTrackLeft() const;
		float GetTrackWidth() const;
		float GetLanesTop() const;
		double GetFitScale() const;
		float ToX(double seconds) const;
		double ToSeconds(float x) const;
		const Lane* FindLane(int key) const;
		Rect GetSpan(double start, double duration, const Rect& lane) const;
		Rect GetCommandBounds(int command) const;
		int CommandAt(Point point) const;
		bool IsCommandShown(int command) const;
		static bool HasCommandMenu(int command);
		static bool HasMenuArrow(int command);     // The arrow is a button of its own.
		int MarkerAt(Point point) const;
		void ShowMarkerMenu(int index, Point windowPoint);
		void MoveSelection(double seconds);
		std::vector<int> GetGroupOf(int id) const; // It comes first.
		void UpdateHover(Point point);
		bool IsCommandUsable(int command) const;
		Rect GetZoomBounds() const;
		Rect GetTaskBounds() const;
		Rect GetTaskCancelBounds() const;
		Rect GetLaneButton(const Lane& lane, int button) const;
		bool HasLaneButton(int lane, int button) const;
		int LaneButtonAt(Point point, int& lane) const;
		Hit HitAt(Point point) const;
		Rect GetTransitionBounds(const EditorTimelineClip& clip) const;
		Rect GetTransitionBounds(const Lane& lane, double start, double duration, double seconds) const;
		bool GetTransitionInfo(int id, double& start, double& duration, float& seconds, LookTransition& transition, int& lane) const;
		bool SetTransition(int id, LookTransition transition, float seconds);
		void DropDetachedTransitions(); // Forgets transitions whose cut was pulled apart, and lets go of the selected one.
		void DragTransition(Point point);
		void DragTransitionMove(Point point);
		int FindTransitionTarget(Point point) const; // The clip after the cut under the pointer, 0 = none.
		int FindEffectTarget(Point point) const;    // The clip under the pointer an effect can be put on, 0 = none.
		bool GetSpanOf(int id, double& start, double& duration, int& lane) const;

		double Snap(double seconds, int ignoredId);
		DropTarget FindDrop(Point point, double start, double duration, bool canBeMain, int id) const;
		void ApplyDrop();
		void DragTo(Point point);
		bool IsOnRuler(Point point) const; // Where the time sectors and the cache are shown.
		Rect GetMarqueeRect() const;
		std::vector<int> GetMarqueeSelection(const Rect& area) const;
		void UpdateMarquee(Point point);
		void TrimTo(double seconds);
		int FindNext(int id) const; // What starts where this one ends, 0 = nothing.
		void MoveCut(double seconds);
		bool IsSlippery(int id) const; // Whether its file has more than what's shown.
		void SlipBy(double seconds);
		void SlideTo(double seconds);
		int FindPrevious(int id) const; // What ends where this one starts, 0 = nothing.
		void PaintSlip(Graphics& graphics);
		const ClipSettings* FindSound(int id) const;
		bool AreSoundHandlesShown(int id, const Rect& area) const;
		static Rect GetSoundArea(const Rect& area);  // Below the name.
		Rect GetPicturePart(int lane, bool hasPicture, bool hasSound, const Rect& span) const; // Without the strip of its sound.
		Rect GetPicturePart(const EditorTimelineClip& clip, const Rect& span) const;
		Rect GetPicturePart(const TimelineItem& item, const Rect& span) const;
		Rect GetSoundPart(const EditorTimelineClip& clip, const Rect& span) const;
		Rect GetSoundPart(const TimelineItem& item, const Rect& span) const;
		Rect GetCoverBounds() const;
		void ShowLaneMenu(int lane, Point windowPoint);
		void PaintCover(Graphics& graphics, Color surface);
		void PaintClipLabel(Graphics& graphics, const Rect& area, const std::wstring& name, double duration, const ClipSettings& settings, double sourceSeconds);
		void PaintFade(Graphics& graphics, const Rect& area, const ClipSettings& settings, bool isMuted);
		float GetFadeX(const Rect& area, const ClipSettings& settings, bool isIn) const;
		static float ToVolumeY(const Rect& area, float volume);
		float GetVolumeY(const Rect& area, const ClipSettings& settings, float x) const;
		float GetFadeAt(const Rect& area, const ClipSettings& settings, float x) const; // From 0 to 1.
		static float ToVolume(const Rect& area, float y);
		void DragSound(Point point);
		void ReportTrim();
		void StartChange();
		void ActivateCommand(int command);
		std::vector<int> GetAccessibleIds() const; // Clips and items, from the left to the right on every track.
		void ZoomTo(float x);

		KeyframeTracks* FindTracks(Scene& target, int id) const;
		std::vector<KeyframeMark> GetKeyframeMarks() const;
		KeyframeMark MarkAt(Point point) const;
		void DragMark(float x);
		void ShowCurve(int id, double seconds, Point windowPoint);

		void InvalidateStrip(double seconds);
		void InvalidateToolbar();
		void PaintToolbar(Graphics& graphics, Color surface);
		void PaintMarkers(Graphics& graphics);
		void PaintMarkerNames(Graphics& graphics, Color surface);
		void PaintContent(Graphics& graphics, Color fill);
		void PaintRuler(Graphics& graphics, Color surface);
		void PaintLaneHeader(Graphics& graphics, int index, Color surface);
		void PaintClip(Graphics& graphics, const Rect& area, const SceneVisual& visual, const std::wstring& name, const LaneState& state, bool isSelected, Color surface);
		void PaintSound(Graphics& graphics, const Rect& area, const std::shared_ptr<MediaAsset>& asset, const ClipSettings& settings, double from, double to, const std::wstring& name, Color color, const LaneState& state, bool isSelected, Color surface);
		void PaintItem(Graphics& graphics, const Rect& area, const TimelineItem& item, const LaneState& state, bool isSelected, Color surface);
		void PaintTransition(Graphics& graphics, const Lane& lane, double start, double duration, float seconds, LookTransition transition, int id);
		void PaintTransitionDrop(Graphics& graphics);
		void PaintEffectDrop(Graphics& graphics);
		void PaintMarquee(Graphics& graphics);
		void PaintAnimationMarks(Graphics& graphics, const Rect& area, const int (&animations)[3], const float (&seconds)[3]);
		void PaintMarks(Graphics& graphics);
		void PaintVolume(Graphics& graphics, const Rect& area, int id, const ClipSettings& settings, bool isMuted);
		void PaintEdge(Graphics& graphics);
		void PaintDragText(Graphics& graphics);
		void PaintDrop(Graphics& graphics);
		static void PaintLabel(Graphics& graphics, const Rect& area, const std::wstring& text);


	public:
		std::function<void(float)> onPlayheadChanged;
		std::function<void()> onSelectionChanged;
		std::function<void()> onChangeStarted;         // Before something changes by dragging.
		std::function<void(bool)> onSceneChanged;      // True when it's done, false while it's still dragged.
		std::function<void(bool)> onClicked;           // A clip or item was clicked: whether its sound was.
		std::function<void(Point)> onMenu;             // A right click on the selected clip or item, in window coordinates.
		std::function<void(TimelineCommand)> onCommand;
		std::function<bool(TimelineCommand)> isCommandEnabled;
		std::function<bool(TimelineCommand)> isCommandShown;
		std::function<std::wstring(TimelineCommand)> getCommandTip; // Its name and its keys.
		std::function<void(TimelineCommand, Point)> onCommandMenu;   // Below its button, in window coordinates.
		std::function<void()> onOpened;                 // A double click on a clip.
		std::function<void(int, double)> onSplit;                    // The split tool: a clip and a time.
		std::function<void(double, double)> onTrimmed;               // The picture at the edge that's being dragged. There are two of them for slipping and sliding, otherwise the second is -1.
		std::function<void(double)> onHovered;                       // The preview axis, -1 when the pointer has left.
		std::function<void(int, Point)> onMarkerNamed;              // The name of a marker is wanted, below this point of the window.
		std::function<void()> onChapters;
		std::function<void()> onCover;                 // The tile left of the main track.
		std::function<void()> onTaskCanceled;          // The cross behind the progress of a longer work.


		EditorTimeline();

		const Scene& GetScene() const;
		void SetScene(const Scene& newScene, bool keepsLanes);
		void ChangeScene(const std::function<void(Scene&)>& change);
		void SetCover(std::shared_ptr<Gdiplus::Bitmap> picture); // Null = none was chosen.
		void SetFrameRate(int framesPerSecond); // For the lengths on the clips.

		float GetPlayheadSeconds() const;
		void SetPlayheadSeconds(double seconds);
		void ShowPlayhead();
		float GetTotalSeconds() const;
		bool IsMagnetOn() const;
		bool IsDragging() const;

		int GetSelectedId() const;
		void Select(int id);
		void SelectTransition(int clipId);
		const EditorTimelineClip* GetSelectedTransition() const; // The clip it belongs to.
		const TimelineItem* GetSelectedTransitionItem() const;   // The picture clip on another track it belongs to.
		static double GetLongestTransition(const EditorTimelineClip& clip);
		std::vector<int> GetSelection() const;     // All of them, the first one is the one the settings are for.
		bool IsSelected(int id) const;
		int GetGroup(int id) const;
		void SelectMany(const std::vector<int>& ids);

		/* Pieces of time that are about to be cut out, they're shown in red. */
		void SetMarkedParts(const std::vector<std::pair<double, double>>& parts);

		/* What was drawn beforehand has a green line in the ruler. */
		void SetPreparedParts(const std::vector<std::pair<double, double>>& parts);
		int GetRevision() const;
		void SetReadyParts(const std::vector<std::pair<double, double>>& parts);
		void SelectSide(int direction);            // Everything left (-1) or right (1) of the playhead, or all of it (0).
		const EditorTimelineClip* GetSelectedClip() const;
		const TimelineItem* GetSelectedItem() const;

		/* The part that's exported, both are -1 for the whole video. */
		void SetRange(double start, double end);
		bool GetRange(double& start, double& end) const;

		/* A longer work in the background is shown in the toolbar. An empty title takes it away. */
		void SetTask(const std::wstring& title, float progress);

		void Zoom(float factor);
		void Fit();
		void ToggleMagnet();
		void ToggleSnap();
		void ToggleAxis();
		bool IsAxisOn() const;
		const LinkSettings& GetLinks() const;
		void SetLinks(const LinkSettings& newLinks);
		TimelineTool GetTool() const;
		void SetTool(TimelineTool newTool);
		void ToggleMarker();
		void Reset();

		/* Something is dragged here from the media list. */
		bool ShowMediaDrop(Point point, const std::wstring& name, double durationSeconds, bool isSound);
		bool DropMedia(EditorTimelineClip clip, int newId);
		void CancelMediaDrop();

		/* A transition is dragged here from the list, to a cut of the main track. */
		bool ShowTransitionDrop(Point point, LookTransition transition, const std::wstring& name);
		bool DropTransition(LookTransition transition);
		void CancelTransitionDrop();

		/* An effect or a ready look is dragged from the list, to a clip. */
		bool ShowEffectDrop(Point point, const std::wstring& name);
		int TakeEffectDropTarget(); // The clip it was dropped on, 0 = none. Takes the preview away.
		void CancelEffectDrop();

		/* A text, a sticker or a sound is dragged from the list, to a lane at a time. */
		bool ShowItemDrop(Point point, TimelineItemKind kind, const std::wstring& name, double durationSeconds);
		bool DropItem(TimelineItem item, int newId);
		void CancelTileDrop(); // Takes away whatever a tile dragged from the list shows.

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnDoubleClick(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnCaptureLost() override;
		bool OnMouseWheel(const MouseEventArgs& e) override;
		bool OnContextMenu(Point windowPoint) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
		void OnActivePartChanged() override;
	};




	/* The item a clip becomes on another layer, and the clip an item becomes on the main track. */
	TimelineItem ToItem(const EditorTimelineClip& clip);
	EditorTimelineClip ToClip(const TimelineItem& item);
}
