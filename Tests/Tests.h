#pragma once
#include <memory>
#include <string>
#include <vector>

#include "Media.h"
#include "Scene.h"






/*
	Checks what the user doesn't see but would miss: the calculations of the timeline, the pictures, the sounds, the project files and the exports.
	The program needs the ffmpeg folder of QuickCut beside it. It makes its videos and sounds itself and returns how many checks failed.
*/
namespace QuickCut::Tests
{
	/* The value is written beside a failed check, so it's clear how far away it was. */
	void Check(bool isGood, const std::string& name, double value = 0.0);
	bool IsClose(double value, double expected, double tolerance = 0.000001);

	std::wstring GetFolder(); // For files of the tests, it's emptied at the end. With a separator.

	/* A file made by FFmpeg from the arguments before the output. */
	std::shared_ptr<MediaAsset> MakeMedia(const std::wstring& name, const std::wstring& arguments);
	std::shared_ptr<MediaAsset> GetVideo();   // Ten seconds, 640 x 360, 25 pictures a second, with sound.
	std::shared_ptr<MediaAsset> GetTalk();    // Eight seconds. Sound from 1 to 2, from 3.5 to 5 and from 5.2 to 6.

	EditorTimelineClip MakeClip(int id, const std::shared_ptr<MediaAsset>& asset, double start, double sourceStart, double seconds);
	double GetDifference(const std::vector<BYTE>& first, const std::vector<BYTE>& second); // The average of all colors, from 0 to 255.


	void TestTimeline();
	void TestPictures();
	void TestSounds();
	void TestProjects();
	void TestExports();
	void TestTools();
}
