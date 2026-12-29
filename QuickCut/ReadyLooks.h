#pragma once
#include <string>
#include <vector>

#include "ClipSettings.h"
#include "Looks.h"






/* Whole looks for one click: a filter, effects and animations that belong together. */
namespace QuickCut
{
	struct ReadyLook
	{
		const wchar_t* name;        // English, for Tr.
		const wchar_t* filter;      // A name of GetLookFilterName.
		float filterStrength;
		std::vector<std::pair<LookEffect, float>> effects;
		const wchar_t* animationIn; // Names of GetClipAnimations, "None" leaves the clip's own one.
		float inSeconds;
	};

	const std::vector<ReadyLook>& GetReadyLooks();

	/* The filter and the effects without the animations, for a picture of it. */
	ClipLook GetReadyClipLook(int index);

	/* The one the clip has now, -1 when it was changed or never had one. */
	int FindReadyLook(const ClipLook& look);

	/* Replaces the filter and all effects. The animations of the look before go with it, those that were chosen by hand stay. */
	void ApplyReadyLook(int index, ClipLook& look, ClipSettings& settings);
	void RemoveReadyLook(ClipLook& look, ClipSettings& settings);
}
