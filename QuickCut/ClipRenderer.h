#pragma once
#include <functional>
#include <string>
#include <vector>

#include "ClipSettings.h"






/*
	Draws the picture of a clip with its settings: colors, color key, mask, place, animation, background and blend mode.
	The player and the export use it both, so the video looks the way it was edited. All pictures are BGRA.
	One renderer belongs to one thread, it keeps the tables and masks that didn't change since the last picture.
*/
namespace QuickCut
{
	/* Splits the rows between the cores and waits until all of them are done. */
	void ForEachRow(int rowCount, const std::function<void(int, int)>& process);

	/* Two passes of a box blur with running sums, so the radius doesn't matter for the time. */
	void BlurChannels(std::vector<BYTE>& pixels, int width, int height, int channels, int radius);

	/* The colors of a picture, for the automatic correction and for matching clips. */
	ColorBalance FindAutoBalance(int width, int height, const std::vector<BYTE>& pixels);
	ColorBalance FindMatchBalance(const std::vector<BYTE>& pixels, const std::vector<BYTE>& reference);




	class GraphicsCard;

	class ClipRenderer
	{
	private:
		static constexpr int gridSize = 33;

		/* All changes of single colors together, as a grid between whose points the colors are interpolated. */
		std::vector<float> colorGrid;
		std::vector<float> colorKey;
		const ColorLut* colorLut = nullptr;

		struct MaskPlane
		{
			std::vector<BYTE> pixels;
			std::vector<float> key;
			std::wstring text;
			BrushStrokes strokes;
		};

		MaskPlane pictureMask;
		MaskPlane colorMask;

		std::vector<BYTE> picture;
		std::vector<BYTE> changed;
		std::vector<BYTE> plane;
		std::vector<BYTE> blurred;
		std::vector<unsigned short> exposure; // The sum of the pictures while the shutter is open.
		std::vector<BYTE> sharp;
		std::vector<BYTE> moment;

		void UpdateColorGrid(const ClipSettings& settings, double seconds, const ColorMatrix* lookMatrix = nullptr);
		void ApplyColorGrid(BYTE* pixels, int width, int height) const;
		void ApplyDetails(const ClipSettings& settings, double seconds, int width, int height, unsigned int seed);
		void ApplyColors(const ClipSettings& settings, double seconds, int width, int height, unsigned int seed);
		void ApplyRetouch(const ClipSettings& settings, double seconds, int width, int height);
		bool ApplyKey(const ClipSettings& settings, double seconds, int width, int height);
		static const std::vector<BYTE>& UpdateMask(MaskPlane& mask, const MaskSettings& settings, const ClipSettings& values, ClipProperty first, double seconds, int width, int height);
		void PaintBackground(const ClipSettings& settings, const std::vector<BYTE>& source, int sourceWidth, int sourceHeight, int width, int height, std::vector<BYTE>& canvas);
		void PaintPicture(const ClipPlacement& placement, const AnimationState& animation, float opacity, BlendMode mode, bool hasAlpha, int sourceWidth, int sourceHeight, int width, int height, std::vector<BYTE>& canvas, std::vector<BYTE>* covered = nullptr);


		/* How many pictures it takes to show the movement of the clip as blur, 1 when it hardly moves. */
		static int CountMoments(const ClipSettings& settings, double localSeconds, double sourceSeconds, double durationSeconds, float pictureAspect, int width, int height);
		void PaintMoments(int count, const ClipSettings& settings, bool hasAlpha, double localSeconds, double sourceSeconds, double durationSeconds, int sourceWidth, int sourceHeight, int width, int height, std::vector<BYTE>& canvas, std::vector<BYTE>* covered = nullptr);

		bool PaintOnCard(const ClipSettings& settings, const AnimationState& animation, const ClipPlacement& placement, float opacity, double localSeconds, double sourceSeconds, int sourceWidth, int sourceHeight, const std::vector<BYTE>& source, int width, int height, std::vector<BYTE>& canvas, const ClipLook* look, bool sourceIsOpaque);


	public:
		int longestExposure = 32;     // The most pictures motion blur is made of. The player takes fewer, it has no time for more.
		GraphicsCard* card = nullptr; // Draws what it can. It's forgotten after an error.

		/*
			The seconds of the clip and those of its file. Paints onto what's already on the canvas, which has to have this size.
			A look that was left out of the decoder's filter is applied here, on the card when it can and otherwise in pixels.
			covered, when given, marks the canvas pixels this clip really paints (255), for the empty areas in the player.
		*/
		void Render(const ClipSettings& settings, double localSeconds, double sourceSeconds, double durationSeconds, int sourceWidth, int sourceHeight, const std::vector<BYTE>& source, int width, int height, std::vector<BYTE>& canvas, bool sourceIsOpaque = false, const ClipLook* look = nullptr, std::vector<BYTE>* covered = nullptr);
	};




	/* The outline of a mask, filling a rectangle. */
	void AddMaskPath(MaskShape shape, const std::wstring& text, float rounding, const Gdiplus::RectF& bounds, Gdiplus::GraphicsPath& path);
}
