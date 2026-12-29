#pragma once
#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "ClipSettings.h"
#include "Media.h"






/*
	Plays all sounds of the timeline together through one output. FFmpeg only decodes them and applies their effects,
	the volumes are added here at the last moment, so they can be changed while everything plays.
*/
namespace QuickCut
{
	struct MixedSound
	{
		MediaInfo info;
		int audioTrack = 0;
		std::wstring filter;          // Without the volume.
		double fileSeconds = 0.0;     // Where the decoding begins.
		double startSeconds = 0.0;    // The time of the timeline that belongs to it.
		double durationSeconds = 0.0;
		LevelPoints levels;           // In the time of the timeline.
	};




	class SoundMixer
	{
	private:
		static constexpr int sampleRate = 48000;
		static constexpr int bufferCount = 6;
		static constexpr int bufferFrames = 960; // 20 ms.
		static constexpr size_t aheadFrames = (size_t)sampleRate * 3;

		struct Source
		{
			MixedSound sound;
			MediaPipeReader reader;
			std::thread worker;
			std::mutex mutex;
			std::condition_variable signal;
			std::vector<int16_t> samples; // Two for every frame, the oldest first.
			size_t takenFrames = 0;       // Of the samples, they're thrown away from time to time.
			long long firstFrame = 0;     // Which frame of the source the oldest one is.
			bool isEnded = false;
			bool isStopped = false;
			float level = 1.0f;

			~Source();
			void Run();
			bool IsReady(double seconds);
		};

		mutable std::mutex mutex;
		std::map<int, std::shared_ptr<Source>> sources;
		std::map<int, std::shared_ptr<Source>> coming; // Take the place of the others as soon as they have something to play.
		std::thread worker;
		std::atomic<bool> isRunning{ false };
		double nextSeconds = 0.0;
		double speed = 1.0;
		float limit = 1.0f;
		float peaks[2] = {};
		std::atomic<float> volume{ 1.0f };

		static std::shared_ptr<Source> Open(const MixedSound& sound);
		void Run();


	public:
		SoundMixer();
		~SoundMixer();
		SoundMixer(const SoundMixer&) = delete;
		SoundMixer& operator=(const SoundMixer&) = delete;

		bool Has(int id) const;
		void Add(int id, const MixedSound& sound);
		void Replace(int id, const MixedSound& sound); // The old one is heard until the new one is ready.
		void Remove(int id);
		std::vector<int> GetIds() const;
		void SetLevels(int id, const LevelPoints& levels);
		void SetVolume(float newVolume);               // Of everything.

		bool IsReady() const;
		void Start(double seconds, double newSpeed = 1.0);
		void Stop();                                   // Forgets the sounds too.

		/* The loudest moment of the left and the right side since the last call, above 1 is too loud. */
		void TakePeaks(float& left, float& right);

		/* The next frames, two samples each. Only public for the tests, the output calls it. */
		void Mix(int16_t* output, int frames);
	};
}
