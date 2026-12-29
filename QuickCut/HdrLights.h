#pragma once
#include <memory>
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>






/*
	Makes an HDR picture out of a usual one: lights, sparks and reflections become brighter than white, everything else stays as bright as it was.
	There are two ways: a calculation of our own that works on every computer, and RTX HDR, the network inside of NVIDIA's driver.
*/
namespace QuickCut
{
	enum class HdrLights
	{
		AsRecorded, // White stays white.
		Brighter,   // Our own.
		Rtx,        // GeForce RTX.
		Count,
	};




	/* One picture after the other. */
	class HdrConverter
	{
	public:
		static constexpr float whiteNits = 203.0f; // What's recommended for white paper and texts.
		static constexpr float peakNits = 600.0f;  // The brightest light of our own way. RTX HDR goes up to about 1000.

		virtual ~HdrConverter() = default;

		/* From BGRA with 8 bits to 10 bits per color with the BT.2020 colors and the PQ curve ("x2bgr10le" in FFmpeg). False when the graphics card failed. */
		virtual bool Convert(const std::vector<BYTE>& pixels, std::vector<BYTE>& result) = 0;

		/* Nothing when it isn't possible on this computer, the reason is translated then. */
		static std::unique_ptr<HdrConverter> Create(HdrLights lights, int width, int height, std::wstring& reason);

		/* Between a brightness in nits and the PQ curve (0 to 1). */
		static float ToPq(float nits);
		static float FromPq(float value);
	};
}
