#pragma once
#include <atomic>
#include <condition_variable>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "Media.h"






/*
	Small copies of large videos. The player shows them because they're decoded many times faster, every export takes the original.
	They're made one after another in the background and are kept in the local application data until they're deleted in the settings.
*/
namespace QuickCut
{
	enum class ProxyMode
	{
		Automatic, // Only of videos most computers have trouble with.
		Always,
		Never,
	};




	struct MediaProxy
	{
		std::atomic<bool> isReady{ false };
		std::atomic<float> progress{ 0.0f };
		MediaInfo info; // Of the copy. Only to be read when it's ready.
	};




	class ProxyFiles
	{
	private:
		struct Task
		{
			MediaInfo info;
			std::shared_ptr<MediaProxy> proxy;
		};

		std::thread worker;
		std::mutex mutex;
		std::condition_variable signal;
		std::list<Task> tasks;
		std::atomic<bool> isStopped{ false };
		std::atomic<bool> isWorking{ false };

		void Run();
		bool Create(const Task& task) const;


	public:
		~ProxyFiles();

		static ProxyMode GetMode();
		static void SetMode(ProxyMode mode);
		static bool IsWanted(const MediaInfo& info);
		static std::wstring GetFolder();               // With a separator at the end.
		static std::wstring GetPath(const MediaInfo& info);
		static long long GetSize(int& count);          // Of all copies, in bytes.
		static void DeleteAll();                       // Those that are being used stay.

		/* Makes the copy of the file, or finds the one that's already there. */
		void Prepare(MediaAsset& asset);
		int GetWaitingCount();
	};
}
