#pragma once
#include <memory>
#include <string>
#include <vector>

#include "Media.h"






/*
	The sounds that come with the program. All of them are calculated here, so there are no sound files to ship and nobody's rights to respect.
	A sound is written as a WAV file into the user's folder when it's needed for the first time.
*/
namespace QuickCut
{
	struct LibrarySound
	{
		const wchar_t* id;    // The name of its file.
		const wchar_t* name;  // English, for Tr.
		bool isMusic;
		double seconds;
		bool isTrending = false;
	};

	const std::vector<LibrarySound>& GetLibrarySounds();

	/* The sound as a media file for the timeline and the player, nullptr when it couldn't be written. */
	std::shared_ptr<MediaAsset> GetLibrarySoundAsset(int index);
}
