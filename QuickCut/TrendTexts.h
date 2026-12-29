#pragma once
#include <vector>

#include "TimelineItems.h"






/* Ready texts for short videos: words, look and movement together. */
namespace QuickCut
{
	struct TrendTextInfo
	{
		const wchar_t* name;   // English, for Tr. It's the text itself.
		const wchar_t* nameRu; // Russian text for the generated templates, nullptr for the hand made ones.
		void (*apply)(TimelineItem& item); // nullptr = use the numbered look recipe.
		int category;          // 1..20, an index of GetTrendTextCategories.
		int style;             // The numbered look recipe.
	};

	const std::vector<TrendTextInfo>& GetTrendTexts();
	const std::vector<const wchar_t*>& GetTrendTextCategories();
	int GetTrendTextCategory(int index);

	/* Gives the item the look, the movement and the translated words. */
	void ApplyTrendText(TimelineItem& item, int index);
}
