#pragma once
#include <functional>

#include "Core/Graphics.h"
#include "TimelineItems.h"






/*
	Paints the texts and subtitles of the timeline: every letter has a place of its own, so it can be spaced, bent around a circle, written downwards and animated.
	The shapes of the letters are kept per thread, a text that stands still costs little more than one filled path.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	/* What the text covers around its middle, before its rotation. The size is the one of the canvas. */
	Rect GetTextBounds(const TimelineItem& item, float canvasWidth, float canvasHeight);

	/* The middle of the text is at the origin of the graphics. A negative time shows the text without its animations. */
	void PaintText(Gdiplus::Graphics& graphics, const TimelineItem& item, float canvasWidth, float canvasHeight, double localSeconds);

	/* The state of an item without letters, a sticker, at this time. Its animations are the same ones. */
	bool IsTextAnimatedInParts(const TextSettings& settings, double localSeconds, double durationSeconds); // Its letters, words or lines move, not all of it.
	TextUnitState GetWholeItemState(const TextSettings& settings, double localSeconds, double durationSeconds);

	/* What's painted is put onto the graphics as a whole: overlapping parts don't shine through each other. The radius of the blur is in units of the graphics. */
	void PaintAsLayer(Gdiplus::Graphics& graphics, float opacity, float blurRadius, const std::function<void(Gdiplus::Graphics&)>& paint);
}
