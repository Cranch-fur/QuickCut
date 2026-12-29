#pragma once
#include <vector>

#include "Looks.h"






/*
	The looks of clips drawn on a whole picture without FFmpeg, for adjustment layers: what's below them is only known after it was drawn.
	The numbers are the same as in BuildLookFilter, so a filter looks alike on a clip and on a layer.
*/
namespace QuickCut
{
	/* The seconds are those of the layer. Light trails and ghosts need the pictures before, a layer leaves them out. */
	void ApplyLookToFrame(const ClipLook& look, double seconds, int width, int height, std::vector<BYTE>& pixels);
}
