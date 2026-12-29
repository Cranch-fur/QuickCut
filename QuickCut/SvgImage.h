#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#pragma warning(push)
#pragma warning(disable : 4244 4267 4305 4456 4457 4459 4505 4701 4702 4703 4996)
#include "ThirdParty/nanosvg/nanosvg.h"
#include "ThirdParty/nanosvg/nanosvgrast.h"
#pragma warning(pop)


/*
	Vector image support of QuickCut: SVG documents are parsed with the bundled nanosvg library and rasterized into
	BGRA pixels, so SVG artwork can be imported, previewed and placed on the timeline like any other image.
*/
namespace QuickCut
{
	struct SvgImageInfo
	{
		float width = 0.0f;
		float height = 0.0f;
		bool ok = false;
	};



	/* Reads the SVG header and returns its intrinsic size in pixels; false when the document cannot be parsed. */
	bool ProbeSvgImage(const std::wstring& path, SvgImageInfo& info);

	/* Rasterizes the SVG into BGRA pixels fitted into maxWidth by maxHeight, keeping the aspect ratio. */
	bool RasterizeSvgImage(const std::wstring& path, int maxWidth, int maxHeight, std::vector<uint8_t>& bgra, int& width, int& height);
}
