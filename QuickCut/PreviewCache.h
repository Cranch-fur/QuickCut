#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "FrameLoader.h"
#include "Scene.h"






/*
	The finished pictures of the timeline, kept in memory as JPEG files. What's in here is played and scrubbed without decoding or drawing anything,
	the timeline shows it with a yellow line. The pictures come from the playback, and from PreviewFiller while the player has nothing to do.
	They're kept by the second. The key of a second is everything its pictures depend on, so after a change only the seconds are lost that look different now.
*/
namespace QuickCut
{
	class PreviewCache
	{
	public:
		using Picture = std::shared_ptr<const std::vector<BYTE>>;
		using Frame = std::shared_ptr<const MediaDecodedFrame>;


	private:
		struct Second
		{
			std::wstring key;
			std::vector<Picture> pictures;
			int count = 0;
		};

		struct Task
		{
			long long index = 0;
			std::wstring key;
			std::vector<BYTE> pixels; // Empty = the picture is wanted, it's decoded.
			int width = 0;
			int height = 0;
			int generation = 0;      // Of the cache when the task was made. An emptied cache leaves its pictures out.
		};

		static constexpr int workerCount = 2;
		static constexpr size_t maximumWaiting = 6; // Pictures that come faster than they can be compressed are left out.
		static constexpr size_t maximumDecoded = 6;

		mutable std::mutex mutex;
		std::condition_variable signal;
		std::vector<std::thread> workers;
		std::deque<Task> tasks;
		std::map<long long, Second> seconds;
		std::deque<std::pair<long long, Frame>> decoded; // The newest at the end.
		int width = 0;
		int height = 0;
		int frameRate = 30;
		size_t usedBytes = 0;
		size_t maximumBytes = 0;
		double center = 0.0;               // Pictures far away from here go first when there's no room.
		int version = 0;
		int generation = 0;                // Another one after the cache was emptied.
		bool isStopped = false;

		void Run();
		void Keep(const Task& task, Picture picture);
		void MakeRoom();
		Picture FindPicture(long long index) const;
		void ClearAll();


	public:
		PreviewCache();
		~PreviewCache();
		PreviewCache(const PreviewCache&) = delete;
		PreviewCache& operator=(const PreviewCache&) = delete;

		/* Everything is forgotten when the player has another size or rate now. */
		void SetFormat(int newWidth, int newHeight, int newFrameRate);
		void Clear();

		/* Whether there are any ready pictures in the cache. */
		bool HasPictures() const;

		/* How much memory the cache may use. 0 = full, 1 = lots, 2 = medium, 3 = little. */
		static size_t GetMemoryForPreset(int preset);
		void SetMemoryLimit(size_t bytes);
		bool HasFormat(int otherWidth, int otherHeight) const;
		void GetSize(int& cacheWidth, int& cacheHeight) const;
		int GetFrameRate() const;

		/* Which picture is shown at a time of the timeline. */
		long long GetIndex(double time) const;

		/* Forgets the second when its key is another one now. */
		void Check(long long second, const std::wstring& key);
		std::vector<long long> GetSeconds() const;

		void SetCenter(double time);
		bool Has(long long index) const;
		long long FindMissing(long long index, long long end) const; // The first one that isn't there, or the end.
		long long FindMissingBackward(long long index, long long begin) const; // The last one before the index that isn't there, or begin - 1.
		bool IsFull() const;

		/* Add compresses it in another thread, Store right here. Nothing happens when the size is another one by now. */
		void Add(long long index, const std::wstring& key, std::vector<BYTE> pixels, int pictureWidth, int pictureHeight);
		void Store(long long index, const std::wstring& key, const std::vector<BYTE>& pixels, int pictureWidth, int pictureHeight);

		/* Null when it isn't there. The pictures that come next are decoded beforehand. */
		Frame Get(long long index, int nextCount);

		std::vector<std::pair<double, double>> GetParts() const; // From and to, in seconds.
		int GetVersion() const;                                  // Another one after every change.
	};




	/* Draws a part of the timeline for the cache, slowly in the background and like the player does. */
	class PreviewFiller
	{
	public:
		struct Source
		{
			FrameRequest request;    // The picture with which it begins, and what the stream needs.
			FrameRequest last;       // Its last picture, a transition of the next clip starts with it.
			double startSeconds = 0.0;
			int frameRate = 30;
		};

		struct Job
		{
			Scene scene;
			std::map<int, Source> sources;            // By the ids of the clips and items.
			std::map<long long, std::wstring> keys;   // By the second.
			long long from = 0;
			long long to = 0;
			int width = 0;
			int height = 0;
			int frameRate = 30;
		};


	private:
		PreviewCache& cache;
		std::thread worker;
		std::atomic<bool> isWorking{ false };
		std::atomic<bool> isCanceled{ false };

		void Run(const Job& job);


	public:
		explicit PreviewFiller(PreviewCache& cache);
		~PreviewFiller();
		PreviewFiller(const PreviewFiller&) = delete;
		PreviewFiller& operator=(const PreviewFiller&) = delete;

		void Start(std::shared_ptr<const Job> job);
		void Cancel(); // Doesn't wait.
		void Stop();
		bool IsWorking() const;
		bool WasCanceled() const;
	};
}
