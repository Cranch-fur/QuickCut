#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ClipRenderer.h"
#include "ClipSettings.h"
#include "Media.h"
#include "TimelineItems.h"






/*
	Everything on the timeline: the clips of the main track one after another, and items on layers above and below them.
	What's higher on the timeline lies in front. The player, the export and the project file all work with the same scene.
*/
namespace QuickCut
{
	/* One of several recordings of the same thing. */
	struct CameraAngle
	{
		std::shared_ptr<MediaAsset> asset;
		double fileStart = 0.0; // Its second when the file of the first camera begins, negative when it was turned on later.
	};

	/* Never changed after it was made, all pieces of a clip share it. */
	using CameraGroup = std::shared_ptr<const std::vector<CameraAngle>>;




	/* A clip of the main track. */
	struct EditorTimelineClip
	{
		int id = 0;
		std::wstring name;
		double startSeconds = 0.0;
		double durationSeconds = 0.0;
		double sourceStart = 0.0;    // The part of the file that's used. A picture has as many seconds as it's shown.
		double sourceSeconds = 0.0;
		std::shared_ptr<MediaAsset> asset;
		ClipLook look;
		ClipSettings settings;
		int group = 0;               // See TimelineItem.
		CameraGroup cameras;         // Only when the picture can be switched between several, see Cameras.
		int camera = 0;


		double GetEndSeconds() const;
		bool HasPicture() const;
		bool HasSound() const;
		bool IsStill() const;

		/* The moment of the file at a time of the clip. */
		double ToFile(double localSeconds) const;
	};




	enum class LaneHeight
	{
		Default,
		Short,
		Tall,
	};




	struct LaneState
	{
		bool isHidden = false;
		bool isLocked = false;
		bool isMuted = false;
		LaneHeight height = LaneHeight::Default;
		int wavePercent = 30; // How much of a clip with a picture its sound takes.
	};




	/* A clip or an item with a video or a picture, whichever track it's on. */
	struct SceneVisual
	{
		int id = 0;
		std::shared_ptr<MediaAsset> asset;
		const ClipLook* look = nullptr;
		const ClipSettings* settings = nullptr;
		double startSeconds = 0.0;
		double durationSeconds = 0.0;
		double sourceStart = 0.0;
		double sourceSeconds = 0.0;

		double ToFile(double localSeconds) const;
	};




	/* A place on the timeline the user wants to find again. */
	struct TimelineMarker
	{
		double seconds = 0.0;
		int color = 0;          // Of GetMarkerColor.
		std::wstring name = L"";  // Of a chapter, see Chapters.
	};

	static constexpr int markerColorCount = 6;
	Color GetMarkerColor(int index);




	/* What moves together with the clip of the main track below it, and is deleted with it. */
	struct LinkSettings
	{
		bool isOn = true;
		bool hasTexts = true;
		bool hasSubtitles = true;
		bool hasStickers = true;
		bool hasOverlays = false;
		bool hasSounds = false;

		bool Includes(const TimelineItem& item) const;
	};




	struct Scene
	{
		static constexpr int mainSoundLane = 999; // Only for the state of the sound of the main track, it's shown together with the pictures.
		static constexpr int soundLanes = 1000; // The lane of an added sound is this and its layer.

		std::vector<EditorTimelineClip> clips;  // Sorted by time.
		std::vector<TimelineItem> items;
		std::vector<TimelineMarker> markers;    // Sorted by time.
		std::map<int, LaneState> lanes;         // The layer of the pictures, 0 is the main track.

		LaneState GetLane(int lane) const;
		double GetEndSeconds() const;
		double GetClipsEnd() const;
		int FindClipAt(double seconds) const;
		int FindClip(int id) const;
		TimelineItem* FindItem(int id);
		const TimelineItem* FindItem(int id) const;
		static int GetLaneOf(const TimelineItem& item);

		/* Clips follow each other without gaps. */
		void CloseGaps();

		/* The clips only move as far to the right as they have to, so none lies on another. */
		void PushClips();

		/* A transition belongs to the cut right before its clip. Clears the ones whose clip before is gone or no longer touches it. */
		void ClearDetachedTransitions();

		/* Whether nothing else is on this layer at that time. */
		bool IsLayerFree(bool isSound, int layer, double start, double end, int ignoredId) const;
		int FindFreeLayer(const TimelineItem& item, int layer) const;
		void PutInFront(TimelineItem& item) const; // Chooses its layer, it isn't added.

		/* Numbers the layers again without empty ones. */
		void TidyLayers();

		bool GetVisual(int id, SceneVisual& visual) const;
		std::vector<SceneVisual> GetVisualsAt(double seconds) const;

		/* The transition at the start of a clip: how far it is, -1 when there isn't one at this time. */
		double GetTransitionPart(int clipIndex, double seconds) const;

		/* The same for a clip on another track, and the picture clip before it that it mixes with. */
		double GetItemTransitionPart(const TimelineItem& item, double seconds) const;
		const TimelineItem* GetTransitionPrevious(const TimelineItem& item) const;

		/* A transition that plays at a moment: the pictures before and after the cut, when they are taken, and how far the mix is. */
		struct ActiveTransition
		{
			SceneVisual from;
			SceneVisual to;
			double fromTime = 0.0;
			double toTime = 0.0;
			double part = 0.0;
			LookTransition transition = LookTransition::None;
		};

		/* The transition around a cut of the main track (0) or of the picture clips of another track, half before and half after the cut. */
		bool GetActiveTransition(int lane, double seconds, ActiveTransition& active) const;

		/* The other picture of the transition that plays at this time, and the time its frame is taken at. */
		bool GetTransitionOther(const SceneVisual& visual, double seconds, SceneVisual& other, double& otherTime) const;

		/* Whether FFmpeg's own filters can't put the video together. */
		bool NeedsRenderer(bool isWithEnhancing = true) const; // Enhancing: upscaled and sharpened clips.
	};




	/* Cuts a clip or an item in two, the keyframes, fades and animations are shared out. */
	bool SplitClip(EditorTimelineClip& first, EditorTimelineClip& second, double localSeconds);
	bool SplitItem(TimelineItem& first, TimelineItem& second, double localSeconds);

	/* Takes a part away at the start (positive) or gives it back. The end stays where it is. */
	void TrimClipStart(EditorTimelineClip& clip, double localSeconds);
	void TrimClipEnd(EditorTimelineClip& clip, double newDuration);

	/*
		Takes pieces of time out of everything and closes the gaps, for example the pauses of a speaker. The parts are sorted and don't touch each other.
		Music goes on as it was, and locked tracks aren't changed.
	*/
	void RemoveParts(Scene& scene, const std::vector<std::pair<double, double>>& parts, int& nextId);

	/* After the clips of the main track have changed: the linked items stay at the same pictures. */
	void MoveLinkedItems(const Scene& before, Scene& scene, const LinkSettings& links);

	/* Another file takes the place of what's in the clip. It keeps its length as far as the file is long enough. */
	void PutAsset(EditorTimelineClip& clip, const std::shared_ptr<MediaAsset>& asset);
	void PutAsset(TimelineItem& item, const std::shared_ptr<MediaAsset>& asset);

	/* Only what's between two times, it starts at 0. */
	Scene CutScene(const Scene& scene, double from, double to);




	class SceneRenderer
	{
	private:
		std::map<int, ClipRenderer> renderers;
		std::vector<BYTE> below;
		std::vector<BYTE> mixed;

		void PaintItem(const TimelineItem& item, double seconds, const std::function<const MediaDecodedFrame*(const SceneVisual&, double)>& getFrame, int width, int height, std::vector<BYTE>& canvas, std::vector<BYTE>* covered = nullptr);
		void PaintVisual(const SceneVisual& visual, double seconds, const MediaDecodedFrame* frame, int width, int height, std::vector<BYTE>& canvas, std::vector<BYTE>* covered = nullptr);


	public:
		bool isOnCard = false;        // For the player: the graphics card helps when there's a good one.
		GraphicsCard* card = nullptr; // For the export: a card of its own, because the player may be drawing at the same time.
		bool applyLooks = false;      // The looks weren't applied by the decoder's filter; ClipRenderer draws them (on the card when it can).

		/* Asked for the picture of a clip at a time of the timeline, without its settings. A null means that there's none (yet). */
		using FrameSource = std::function<const MediaDecodedFrame*(const SceneVisual&, double)>;

		/* When covered is given, it marks every canvas pixel a clip or an item really paints, 255, so the player can show the rest as empty. */
		void Render(const Scene& scene, double seconds, int width, int height, const FrameSource& getFrame, std::vector<BYTE>& canvas, std::vector<BYTE>* covered = nullptr);
		void Forget(); // After another project was opened.
	};
}
