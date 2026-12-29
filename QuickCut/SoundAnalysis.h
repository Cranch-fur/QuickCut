#pragma once
#include <atomic>
#include <memory>
#include <vector>

#include "Media.h"
#include "Scene.h"






/* Finds out what's in a sound: where it's quiet, where the beats are, and how far two recordings of the same moment are apart. */
namespace QuickCut
{
	/* The peaks of a file, a hundred for every second of it. They're there soon after the import, afterwards nothing has to be decoded for them. */
	std::shared_ptr<const std::vector<float>> GetSoundPeaks(const MediaAsset& asset, int audioTrack, bool isWaiting);




	struct QuietSettings
	{
		float threshold = -34.0f;     // Decibels below the loudest moment.
		double shortestQuiet = 0.5;   // Seconds, everything shorter belongs to the speech.
		double margin = 0.12;         // What stays before and behind the speech.
	};

	/* The quiet parts between two times of the file. */
	std::vector<std::pair<double, double>> FindQuietParts(const std::vector<float>& peaks, double fileSeconds, double from, double to, const QuietSettings& settings);




	/* The times of the beats in the file, empty when it has no clear rhythm. Takes a moment, so it runs in a thread of its own. */
	std::vector<float> FindBeats(const MediaInfo& info, const std::atomic<bool>& isCanceled);




	/*
		How much later the same moment is in the second recording. The confidence goes from 0 to 1, below 0.3 they have nothing in common.
	*/
	double FindSoundOffset(const std::vector<float>& first, double firstSeconds, const std::vector<float>& second, double secondSeconds, float& confidence);




	/* The sound of a file that's compared with others. */
	struct SoundRecording
	{
		std::shared_ptr<MediaAsset> asset;
		int audioTrack = 0;
		double offset = 0.0; // See FindSoundOffset.
		float confidence = 0.0f;
	};

	/* Below this the recordings have nothing in common. */
	static constexpr float soundConfidence = 0.25f;
	void CompareRecording(const SoundRecording& first, SoundRecording& other);




	/* How far a sound is turned down while someone speaks, in its own time. Empty when nobody does. */
	LevelPoints GetDuckLevels(const Scene& scene, int id);


	/* The integrated loudness of a clip as it's heard with its settings, in LUFS. False when it's silent or couldn't be measured. */
	bool MeasureClipLoudness(const MediaAsset& asset, const ClipSettings& settings, double sourceStart, double sourceSeconds, double durationSeconds, const std::atomic<bool>& isCanceled, double& loudness);
}
