#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Controls/Popup.h"
#include "Keyframes.h"

namespace LightWinUI3
{
	class ComboBox;
}






/* The window for the movement between two keyframes: a curve with two handles, ready-made curves below it and a ball that moves the same way. */
namespace QuickCut
{
	using namespace LightWinUI3;

	/* A value the curve can be for. */
	struct CurveChoice
	{
		int property = -1; // -1 = all of them.
		std::wstring name;
		EasingCurve curve;
	};




	class EditorCurvePopup : public Popup
	{
	private:
		static constexpr float contentWidth = 268.0f;
		static constexpr float chartHeight = 210.0f;
		static constexpr float lowest = -0.5f;  // At the lower end of the chart, 1.5 is at its upper one.
		static constexpr float tileSize = 38.0f;

		std::vector<CurveChoice> choices;
		int selected = 0;
		ComboBox* box = nullptr;
		int draggedHandle = -1;
		int hotHandle = -1;
		int hotTile = -1;
		bool isChangeStarted = false;
		ULONGLONG startTime = 0;

		Rect GetChart() const;
		Rect GetTile(int index) const;
		Rect GetBallTrack() const;
		Point ToChart(float x, float y) const;
		Point GetHandle(int index) const;
		int HandleAt(Point point) const;
		int TileAt(Point point) const;
		void SetCurve(const EasingCurve& curve, bool isDone);
		static void PaintDiamond(Graphics& graphics, Point center, Color color);


	public:
		std::function<void(int, const EasingCurve&, bool, bool)> onCurveChanged; // The property, its curve, whether it's the first change and whether nothing is dragged any more.


		explicit EditorCurvePopup(const std::vector<CurveChoice>& choices);
		~EditorCurvePopup() override;

		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnCaptureLost() override;

		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};
}
