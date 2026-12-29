#pragma once
#include <atomic>
#include <condition_variable>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Media.h"






/*
	Decodes the pictures the paused player needs in a thread of its own, so moving the playhead never makes the window wait.
	The last pictures are kept: changing a setting or going back shows them right away. Filmstrips are made when there's nothing else to do.
*/
namespace QuickCut
{
	struct FrameRequest
	{
		std::wstring key; // Everything that makes the picture what it is.
		MediaInfo info;
		double seconds = 0.0;
		int maxWidth = 1280;
		int maxHeight = 720;
		ClipLook look;
		ClipSettings settings;
	};




	class FrameLoader
	{
	private:
		static constexpr size_t maximumBytes = 160u * 1024 * 1024;

		struct LoadedFrame
		{
			std::wstring key;
			std::shared_ptr<MediaDecodedFrame> frame;
		};

		struct FilmstripTask
		{
			MediaInfo info;
			std::shared_ptr<MediaFilmstrip> filmstrip;
		};

		std::thread worker;
		std::thread filmstripWorker;
		std::mutex mutex;
		std::condition_variable signal;
		std::mutex filmstripMutex;
		std::condition_variable filmstripSignal;
		std::vector<FrameRequest> wanted;
		std::list<FilmstripTask> filmstrips;
		std::list<LoadedFrame> frames; // The newest first.
		std::atomic<bool> isStopped{ false };
		std::atomic<bool> filmstripsPaused{ false };
		std::atomic<int> readyCount{ 0 };
		std::mutex filmstripReaderMutex;
		MediaPipeReader* filmstripReader = nullptr;

		void Run();
		void RunFilmstrips();
		void Keep(const std::wstring& key, std::shared_ptr<MediaDecodedFrame> frame);


	public:
		FrameLoader();
		~FrameLoader();
		FrameLoader(const FrameLoader&) = delete;
		FrameLoader& operator=(const FrameLoader&) = delete;

		/* Takes the place of what was wanted before, frames nobody waits for anymore are skipped. */
		void Request(std::vector<FrameRequest> requests);

		/* Null while it isn't there. A frame that can't be decoded is there without pixels. */
		std::shared_ptr<const MediaDecodedFrame> Find(const std::wstring& key);
		std::shared_ptr<const MediaDecodedFrame> LoadNow(const FrameRequest& request);

		void Forget(); // All pictures, when a file has got other contents.
		void AddFilmstrip(const MediaAsset& asset);
		int GetReadyFilmstripCount() const; // Changes whenever another one is ready.

		/* Filmstrips use every core of the processor while they decode long videos; an export pauses them until it's done. */
		void SetFilmstripsPaused(bool paused);
	};
}
