#include "FrameLoader.h"






QuickCut::FrameLoader::FrameLoader()
{
	worker = std::thread([this]() { Run(); });
	filmstripWorker = std::thread([this]() { RunFilmstrips(); });
}

QuickCut::FrameLoader::~FrameLoader()
{
	isStopped = true;
	signal.notify_all();
	filmstripSignal.notify_all();
	if (worker.joinable())
		worker.join();
	if (filmstripWorker.joinable())
		filmstripWorker.join();
}

void QuickCut::FrameLoader::Run()
{
	while (isStopped == false)
	{
		FrameRequest request;
		{
			std::unique_lock<std::mutex> lock(mutex);
			signal.wait(lock, [this]() { return isStopped || wanted.empty() == false; });
			if (isStopped)
				return;

			request = wanted.front();
			wanted.erase(wanted.begin());
		}

		if (Find(request.key) == nullptr)
		{
			std::shared_ptr<MediaDecodedFrame> frame = std::make_shared<MediaDecodedFrame>();
			DecodeMediaFrame(request.info.path, request.info, request.seconds, request.maxWidth, request.maxHeight, *frame, nullptr, true, &request.look, &request.settings);
			Keep(request.key, frame);
		}
	}
}

/* Filmstrips have a thread of their own, so a long waveform or a large file never holds up a frame the player waits for. */
void QuickCut::FrameLoader::RunFilmstrips()
{
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	while (isStopped == false)
	{
		FilmstripTask task;
		{
			std::unique_lock<std::mutex> lock(filmstripMutex);
			filmstripSignal.wait(lock, [this]() { return isStopped || (filmstrips.empty() == false && filmstripsPaused == false); });
			if (isStopped)
				return;

			task = filmstrips.front();
			filmstrips.pop_front();
		}

		if (task.filmstrip != nullptr)
		{
			LoadMediaFilmstrip(task.info, *task.filmstrip, isStopped, &filmstripsPaused, [this](MediaPipeReader* reader)
			{
				std::lock_guard<std::mutex> lock(filmstripReaderMutex);
				filmstripReader = reader;
				if (reader != nullptr && filmstripsPaused.load())
					reader->Cancel();
			});
			if (filmstripsPaused.load() && isStopped.load() == false)
			{
				/* Nothing was lost: the same filmstrip starts again when the export is over. */
				std::lock_guard<std::mutex> lock(filmstripMutex);
				filmstrips.push_front(task);
				continue;
			}
			if (isStopped.load() == false)
				readyCount++;
		}
	}
}

void QuickCut::FrameLoader::SetFilmstripsPaused(bool paused)
{
	filmstripsPaused = paused;
	if (paused)
	{
		std::lock_guard<std::mutex> lock(filmstripReaderMutex);
		if (filmstripReader != nullptr)
			filmstripReader->Cancel();
	}
	filmstripSignal.notify_all();
}

void QuickCut::FrameLoader::Keep(const std::wstring& key, std::shared_ptr<MediaDecodedFrame> frame)
{
	std::lock_guard<std::mutex> lock(mutex);
	frames.push_front({ key, frame });
	size_t bytes = 0;
	size_t count = 0;
	for (auto entry = frames.begin(); entry != frames.end(); entry++)
	{
		bytes += entry->frame->pixels.size();
		count++;
		if (bytes > maximumBytes && count > 4)
		{
			frames.erase(entry, frames.end());
			return;
		}
	}
}

void QuickCut::FrameLoader::Request(std::vector<FrameRequest> requests)
{
	{
		std::lock_guard<std::mutex> lock(mutex);
		wanted = std::move(requests);
	}
	signal.notify_all();
}

std::shared_ptr<const QuickCut::MediaDecodedFrame> QuickCut::FrameLoader::Find(const std::wstring& key)
{
	std::lock_guard<std::mutex> lock(mutex);
	for (auto entry = frames.begin(); entry != frames.end(); entry++)
	{
		if (entry->key != key)
			continue;

		frames.splice(frames.begin(), frames, entry);
		return frames.front().frame;
	}

	return nullptr;
}

/* For the export of a single picture, which has to be complete. */
std::shared_ptr<const QuickCut::MediaDecodedFrame> QuickCut::FrameLoader::LoadNow(const FrameRequest& request)
{
	std::shared_ptr<const MediaDecodedFrame> found = Find(request.key);
	if (found != nullptr)
		return found;

	std::shared_ptr<MediaDecodedFrame> frame = std::make_shared<MediaDecodedFrame>();
	DecodeMediaFrame(request.info.path, request.info, request.seconds, request.maxWidth, request.maxHeight, *frame, nullptr, true, &request.look, &request.settings);
	Keep(request.key, frame);
	return frame;
}

void QuickCut::FrameLoader::Forget()
{
	std::lock_guard<std::mutex> lock(mutex);
	frames.clear();
}

void QuickCut::FrameLoader::AddFilmstrip(const MediaAsset& asset)
{
	if (asset.filmstrip == nullptr || asset.filmstrip->isReady)
		return;

	{
		std::lock_guard<std::mutex> lock(filmstripMutex);
		filmstrips.push_back({ asset.info, asset.filmstrip });
	}
	filmstripSignal.notify_all();
}

int QuickCut::FrameLoader::GetReadyFilmstripCount() const
{
	return readyCount;
}
