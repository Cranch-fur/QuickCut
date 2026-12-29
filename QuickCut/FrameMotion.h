#pragma once
#include <vector>

#include "Core/Graphics.h"






/*
	Finds out where everything in a picture was in the one before. Games know that and tell it the upscalers, from a video it has to be guessed:
	the picture is cut into small blocks, and each of them is searched in the last picture, first in a small copy and then finer and finer.
*/
namespace QuickCut
{
	struct MotionField
	{
		static constexpr int blockSize = 8;

		int columns = 0;
		int rows = 0;
		std::vector<float> x;           // In pixels, from the place in this picture to the one in the last picture.
		std::vector<float> y;
		std::vector<float> uncertainty; // From 0 (surely found) to 1 (it wasn't there before).
		bool isCut = false;             // Nothing fits, so it's another scene.
	};

	class MotionFinder
	{
	private:
		struct Level
		{
			int width = 0;
			int height = 0;
			std::vector<BYTE> light;
		};

		static constexpr int levelCount = 4;

		Level current[levelCount];
		Level last[levelCount];
		bool hasLast = false;

		static float Compare(const Level& first, const Level& second, int x, int y, float moveX, float moveY, float limit);


	public:
		void Reset();

		/* The pixels are BGRA. The first picture and one with another size has no motion. */
		void Find(const std::vector<BYTE>& pixels, int width, int height, MotionField& field);
	};
}
