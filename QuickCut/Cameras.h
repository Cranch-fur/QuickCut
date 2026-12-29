#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Core/Control.h"
#include "FrameLoader.h"
#include "Scene.h"






/*
	Several recordings of the same thing as one clip of the main track. The clip shows one of the cameras, a cut to another one splits it.
	The panel shows all of them beside each other at the moment of the playhead, also while the video plays.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	class EditorCommandButton;
	class EditorIconButton;

	/* The part of a clip that a camera has pictures for, false when it has none at all. */
	bool GetCameraPart(const EditorTimelineClip& clip, int camera, double& from, double& to);

	/*
		Another camera from a time of the clip on, or for the whole clip when that's 0. The camera also has to have the picture at "needed".
		Where it has none the old one stays. Returns the clip with the new camera, 0 = nothing was changed.
	*/
	int SwitchCamera(Scene& scene, int id, int camera, double localSeconds, double needed, int& nextId);

	/* The sound that runs through below the cameras comes from another one of them. */
	bool SwitchCameraSound(TimelineItem& sound, const std::vector<CameraAngle>& cameras, int camera);




	class EditorCameraPanel : public Control
	{
	private:
		static constexpr int decodeWidth = 480;
		static constexpr int decodeHeight = 270;
		static constexpr int streamRate = 15;

		struct Tile
		{
			std::unique_ptr<MediaFrameStream> stream;
			double streamStart = 0.0;           // In the time of the first camera.
			std::wstring key;                   // Of the still picture that's wanted.
			MediaDecodedFrame frame;
			std::shared_ptr<Gdiplus::Bitmap> picture;
			bool isCovered = false;             // The camera was running at this moment.
		};

		CameraGroup cameras;
		int active = -1;
		int hot = -1;
		int soundCamera = -1;
		bool wasPlaying = false;
		double lastSeconds = 0.0;
		std::vector<std::unique_ptr<Tile>> tiles;
		std::unique_ptr<FrameLoader> loader;
		EditorIconButton* closeButton = nullptr;
		EditorCommandButton* soundButton = nullptr;

		Rect GetTile(int index) const;
		int TileAt(Point point) const;
		MediaInfo GetInfo(int index) const;
		void ShowFrame(Tile& tile);


	public:
		static constexpr int maximumCount = 9; // One for every digit.

		std::function<void(int)> onChosen;
		std::function<void(Point)> onSoundMenu; // Below its button, in window coordinates.
		std::function<void()> onClosed;


		EditorCameraPanel();

		void SetCameras(const CameraGroup& newCameras, int newActive, int newSoundCamera);

		/* The time counts from the beginning of the first camera's file. */
		void Update(double seconds, bool isPlaying);
		void Stop();
		const MediaDecodedFrame* GetFrame(int camera) const;
		static std::wstring GetName(const std::vector<CameraAngle>& cameras, int index);

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};
}
