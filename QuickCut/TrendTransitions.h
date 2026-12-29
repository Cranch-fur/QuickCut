#pragma once
#include "Looks.h"






/*
	The transitions known from short videos: whips, punches, flashes and shapes.
	They're calculated pixel by pixel like the other drawn ones in Looks, but move and blur both pictures.
*/
namespace QuickCut
{
	/* The first transition of LookTransition that's drawn here. */
	static constexpr LookTransition firstTrendTransition = LookTransition::WhipLeft;

	/* The progress runs from 0 to 1. At both ends only one of the pictures is seen. The pixels are BGRA. */
	void MixTrendTransition(LookTransition transition, float progress, int width, int height, const unsigned int* first, const unsigned int* second, unsigned int* target);
}
