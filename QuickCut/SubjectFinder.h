#pragma once
#include <atomic>
#include <functional>
#include <string>

#include "Media.h"






/*
	Finds what stands in front of a picture: people, animals, things. It's used for cutting out the background and for keeping the subject visible in another format.
	The work is done by a neural network (U2-Net) which runs on the processor of this computer, nothing is sent anywhere.
	The network and the library that runs it are downloaded once after the user has agreed.
*/
namespace QuickCut
{
	enum class SubjectKind
	{
		Anything,
		People, // A larger network that doesn't care for anything else.
	};




	/* What still has to be downloaded, in megabytes. 0 = everything is here. */
	int GetMissingSubjectMegabytes(SubjectKind kind);

	/* The functions below take long, so they run in a thread of their own. They download what's missing. The errors are in the language of the program. */
	using SubjectProgress = std::function<void(const std::wstring&, float)>;

	/* Writes a part of a video, or a picture, into a new file with a transparent background. */
	bool RemoveBackground(const MediaInfo& info, double start, double seconds, int audioTrack, SubjectKind kind, const std::wstring& output, std::wstring& error, const std::atomic<bool>& isCanceled, const SubjectProgress& onProgress);

	/* Where the subject is in a part of the file, moving calmly like a camera would. Another shot begins with a jump. */
	bool FollowSubject(const MediaInfo& info, double start, double seconds, MotionTrack& track, std::wstring& error, const std::atomic<bool>& isCanceled, const SubjectProgress& onProgress);
}
