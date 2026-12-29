#pragma once
#include <functional>
#include <vector>

#include "Core/Control.h"






/* What professionals look at while they edit: how loud it is, and how bright and colorful the picture is. */
namespace QuickCut
{
	using namespace LightWinUI3;




	/* Two bars for the left and the right side, from -48 dB to 0 dB. A line stays at the loudest moment for a while, and a red end means that it was too loud. */
	class EditorLevelMeter : public Control
	{
	private:
		float shown[2] = {};
		float highest[2] = {};
		ULONGLONG highestTime[2] = {};
		ULONGLONG tooLoudTime = 0;
		double lastTime = 0.0; // The bars fall equally fast, however often they're asked.


	public:
		EditorLevelMeter();

		void SetPeaks(float left, float right); // 1 = as loud as possible.
		void OnPaint(Graphics& graphics) override;
	};




	enum class ScopeKind
	{
		Off,
		Brightness, // How bright every column of the picture is.
		Parade,     // The same for red, green and blue beside each other.
		Vectors,    // The colors as places on a circle.
		Histogram,
		Count,
	};

	const wchar_t* GetScopeName(ScopeKind kind); // English, for Tr.




	/* A small window in the corner of the player. A click shows the next kind. */
	class EditorScopes : public Control
	{
	private:
		static constexpr int plotWidth = 256;
		static constexpr int plotHeight = 128;

		ScopeKind kind = ScopeKind::Off;
		std::vector<BYTE> plot; // BGRA.
		ULONGLONG lastTime = 0;


	public:
		std::function<void(ScopeKind)> onKindChanged;


		EditorScopes();

		ScopeKind GetKind() const;
		void SetKind(ScopeKind newKind);
		void SetPicture(const std::vector<BYTE>& pixels, int width, int height, bool isMoving);

		void OnPaint(Graphics& graphics) override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
	};




	/*
		The little map in the corner of the player that shows which part of a zoomed picture is on the screen.
		Holding the left button anywhere on it moves the blue part, and the picture follows.
	*/
	class EditorPreviewMinimap : public Control
	{
	private:
		std::vector<BYTE> thumbnail; // BGRA.
		int thumbnailWidth = 0;
		int thumbnailHeight = 0;
		float imageAspect = 16.0f / 9.0f;
		Rect viewport = Rect(0.0f, 0.0f, 1.0f, 1.0f); // The shown part of the picture, from 0 to 1.
		bool isDragging = false;

		Rect GetImageBounds() const;
		void MoveViewportTo(Point point);


	public:
		std::function<void(float, float)> onViewportMoved; // The middle of the shown part in the picture, from 0 to 1.


		EditorPreviewMinimap();

		void SetImageAspect(float aspect);
		void SetViewport(const Rect& normalized);
		void SetPicture(int width, int height, const std::vector<BYTE>& pixels);

		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnCaptureLost() override;
	};
}
