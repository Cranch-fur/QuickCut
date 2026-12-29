#pragma once
#include <atomic>
#include <functional>

#include "Media.h"






/*
	Finds out how the picture of a video moves: all of it for the stabilization, or a single object the picture shall follow.
	Both read the whole file in a small gray version, so they run in a thread of their own.
*/
namespace QuickCut
{
	bool FindCameraMotion(const MediaInfo& info, MotionTrack& motion, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress);

	/* Follows what's in a square around the point, from its moment to both ends of the file. The size is a part of the height. */
	bool FollowObject(const MediaInfo& info, double seconds, float x, float y, float size, MotionTrack& motion, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress);
}
