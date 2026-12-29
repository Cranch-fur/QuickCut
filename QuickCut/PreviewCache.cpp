#include "PreviewCache.h"

#include <algorithm>
#include <cmath>

#include <ocidl.h>
#include <shlwapi.h>
#include <wincodec.h>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")






/* The codecs of Windows, for one thread. */
namespace
{
	class JpegCodec
	{
	private:
		IWICImagingFactory* factory = nullptr;
		bool isStarted = false;
		std::vector<BYTE> line;


	public:
		JpegCodec()
		{
			isStarted = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
			CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&factory);
		}

		~JpegCodec()
		{
			if (factory != nullptr)
				factory->Release();
			if (isStarted)
				CoUninitialize();
		}

		static void Release(std::initializer_list<IUnknown*> objects)
		{
			for (IUnknown* object : objects)
			{
				if (object != nullptr)
					object->Release();
			}
		}

		/* The colors keep their full resolution, otherwise colored text would be blurred. */
		QuickCut::PreviewCache::Picture Compress(const std::vector<BYTE>& pixels, int width, int height)
		{
			if (factory == nullptr || pixels.size() < (size_t)width * height * 4)
				return nullptr;

			IStream* stream = SHCreateMemStream(nullptr, 0);
			IWICBitmapEncoder* encoder = nullptr;
			IWICBitmapFrameEncode* frame = nullptr;
			IPropertyBag2* options = nullptr;
			WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
			std::shared_ptr<std::vector<BYTE>> result;
			bool isReady = stream != nullptr && SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, &options));
			if (isReady)
			{
				wchar_t qualityName[] = L"ImageQuality";
				wchar_t samplingName[] = L"JpegYCrCbSubsampling";
				PROPBAG2 names[2] = {};
				VARIANT values[2] = {};
				names[0].pstrName = qualityName;
				values[0].vt = VT_R4;
				values[0].fltVal = 0.93f;
				names[1].pstrName = samplingName;
				values[1].vt = VT_UI1;
				values[1].bVal = (BYTE)WICJpegYCrCbSubsampling444;
				for (int i = 0; i < 2 && options != nullptr; i++)
					options->Write(1, &names[i], &values[i]);
			}
			if (isReady && SUCCEEDED(frame->Initialize(options)) && SUCCEEDED(frame->SetSize((UINT)width, (UINT)height)) && SUCCEEDED(frame->SetPixelFormat(&format)) && IsEqualGUID(format, GUID_WICPixelFormat24bppBGR))
			{
				UINT stride = (UINT)(width * 3 + 3) & ~3u;
				line.resize((size_t)stride * height);
				for (int y = 0; y < height; y++)
				{
					const BYTE* source = &pixels[(size_t)y * width * 4];
					BYTE* target = &line[(size_t)y * stride];
					for (int x = 0; x < width; x++)
					{
						target[x * 3] = source[x * 4];
						target[x * 3 + 1] = source[x * 4 + 1];
						target[x * 3 + 2] = source[x * 4 + 2];
					}
				}

				STATSTG information = {};
				LARGE_INTEGER start = {};
				ULONG read = 0;
				if (SUCCEEDED(frame->WritePixels((UINT)height, stride, (UINT)line.size(), line.data())) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()) && SUCCEEDED(stream->Stat(&information, STATFLAG_NONAME)) && SUCCEEDED(stream->Seek(start, STREAM_SEEK_SET, nullptr)))
				{
					result = std::make_shared<std::vector<BYTE>>((size_t)information.cbSize.QuadPart);
					if (FAILED(stream->Read(result->data(), (ULONG)result->size(), &read)) || read != result->size())
						result = nullptr;
				}
			}
			Release({ options, frame, encoder, stream });
			return result;
		}

		QuickCut::PreviewCache::Frame Decompress(const std::vector<BYTE>& data)
		{
			if (factory == nullptr || data.empty())
				return nullptr;

			IStream* stream = SHCreateMemStream(data.data(), (UINT)data.size());
			IWICBitmapDecoder* decoder = nullptr;
			IWICBitmapFrameDecode* frame = nullptr;
			IWICFormatConverter* converter = nullptr;
			UINT width = 0;
			UINT height = 0;
			std::shared_ptr<QuickCut::MediaDecodedFrame> result;
			if (stream != nullptr && SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) && SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
				SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) && SUCCEEDED(converter->GetSize(&width, &height)))
			{
				result = std::make_shared<QuickCut::MediaDecodedFrame>();
				result->width = (int)width;
				result->height = (int)height;
				result->pixels.resize((size_t)width * height * 4);
				if (FAILED(converter->CopyPixels(nullptr, width * 4, (UINT)result->pixels.size(), result->pixels.data())))
					result = nullptr;
			}
			Release({ converter, frame, decoder, stream });
			return result;
		}
	};
}




/* How much memory a preset gives the cache: a half, a quarter, an eighth or a thirty-second of the computer's memory. */
size_t QuickCut::PreviewCache::GetMemoryForPreset(int preset)
{
	static const unsigned long long divisors[4] = { 2, 4, 8, 32 };
	preset = std::max(0, std::min(3, preset));
	MEMORYSTATUSEX memory = {};
	memory.dwLength = sizeof(memory);
	GlobalMemoryStatusEx(&memory);
	return (size_t)(memory.ullTotalPhys / divisors[preset]);
}

QuickCut::PreviewCache::PreviewCache()
{
	maximumBytes = GetMemoryForPreset(2);
}

void QuickCut::PreviewCache::SetMemoryLimit(size_t bytes)
{
	std::lock_guard<std::mutex> lock(mutex);
	maximumBytes = bytes;
	MakeRoom();
}

bool QuickCut::PreviewCache::HasPictures() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return usedBytes > 0;
}

QuickCut::PreviewCache::~PreviewCache()
{
	{
		std::lock_guard<std::mutex> lock(mutex);
		isStopped = true;
	}
	signal.notify_all();
	for (std::thread& worker : workers)
		worker.join();
}

/* Compresses new pictures, and decodes those that are shown soon. */
void QuickCut::PreviewCache::Run()
{
	JpegCodec codec;
	while (true)
	{
		Task task;
		Picture wanted;
		{
			std::unique_lock<std::mutex> lock(mutex);
			signal.wait(lock, [this]() { return isStopped || tasks.empty() == false; });
			if (isStopped)
				return;

			task = std::move(tasks.front());
			tasks.pop_front();
			if (task.pixels.empty())
			{
				bool isThere = std::any_of(decoded.begin(), decoded.end(), [&task](const std::pair<long long, Frame>& entry) { return entry.first == task.index; });
				wanted = isThere ? nullptr : FindPicture(task.index);
				if (wanted == nullptr)
					continue;
			}
		}

		if (task.pixels.empty() == false)
		{
			Keep(task, codec.Compress(task.pixels, task.width, task.height));
			continue;
		}

		Frame frame = codec.Decompress(*wanted);
		std::lock_guard<std::mutex> lock(mutex);
		if (frame == nullptr || FindPicture(task.index) != wanted)
			continue;
		decoded.push_back({ task.index, frame });
		while (decoded.size() > maximumDecoded)
			decoded.pop_front();
	}
}

QuickCut::PreviewCache::Picture QuickCut::PreviewCache::FindPicture(long long index) const
{
	if (index < 0)
		return nullptr;
	auto second = seconds.find(index / frameRate);
	if (second == seconds.end() || second->second.pictures.size() <= (size_t)(index % frameRate))
		return nullptr;
	return second->second.pictures[(size_t)(index % frameRate)];
}

void QuickCut::PreviewCache::Keep(const Task& task, Picture picture)
{
	std::lock_guard<std::mutex> lock(mutex);
	if (picture == nullptr || task.width != width || task.height != height || task.generation != generation)
		return;

	Second& second = seconds[task.index / frameRate];
	if (second.key.empty())
		second.key = task.key;
	else if (second.key != task.key)
		return; // The second has another key by now, so this picture is old.
	second.pictures.resize((size_t)frameRate);
	Picture& place = second.pictures[(size_t)(task.index % frameRate)];
	if (place != nullptr)
		return;

	place = picture;
	second.count++;
	usedBytes += picture->size();
	version++;
	MakeRoom();
}

/* What's farthest from the playhead goes first. What's behind it counts as farther away than what comes next. */
void QuickCut::PreviewCache::MakeRoom()
{
	bool isErased = false;
	while (usedBytes > maximumBytes && seconds.size() > 1)
	{
		auto getDistance = [this](long long second) { return second < center - 1.0 ? (center - second) * 3.0 : (double)second - center; };
		auto first = seconds.begin();
		auto last = std::prev(seconds.end());
		auto farthest = getDistance(first->first) > getDistance(last->first) ? first : last;
		for (const Picture& picture : farthest->second.pictures)
			usedBytes -= picture != nullptr ? picture->size() : 0;
		seconds.erase(farthest);
		isErased = true;
	}
	if (isErased)
		version++;
}

void QuickCut::PreviewCache::ClearAll()
{
	generation++;
	if (seconds.empty() == false)
		version++;
	seconds.clear();
	decoded.clear();
	tasks.clear();
	usedBytes = 0;
}

void QuickCut::PreviewCache::Clear()
{
	std::lock_guard<std::mutex> lock(mutex);
	ClearAll();
}

void QuickCut::PreviewCache::SetFormat(int newWidth, int newHeight, int newFrameRate)
{
	std::lock_guard<std::mutex> lock(mutex);
	if (width == newWidth && height == newHeight && frameRate == newFrameRate)
		return;

	ClearAll();
	width = newWidth;
	height = newHeight;
	frameRate = std::max(1, newFrameRate);
}

bool QuickCut::PreviewCache::HasFormat(int otherWidth, int otherHeight) const
{
	std::lock_guard<std::mutex> lock(mutex);
	return width == otherWidth && height == otherHeight;
}

void QuickCut::PreviewCache::GetSize(int& cacheWidth, int& cacheHeight) const
{
	std::lock_guard<std::mutex> lock(mutex);
	cacheWidth = width;
	cacheHeight = height;
}

int QuickCut::PreviewCache::GetFrameRate() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return frameRate;
}

long long QuickCut::PreviewCache::GetIndex(double time) const
{
	return (long long)std::floor(std::max(0.0, time) * GetFrameRate() + 0.01);
}

void QuickCut::PreviewCache::Check(long long second, const std::wstring& key)
{
	std::lock_guard<std::mutex> lock(mutex);
	tasks.erase(std::remove_if(tasks.begin(), tasks.end(), [&](const Task& task) { return task.pixels.empty() == false && task.index / frameRate == second && task.key != key; }), tasks.end());
	auto found = seconds.find(second);
	if (found == seconds.end())
	{
		/* The key is kept even before a picture is here, so a picture made for an old key is left out. */
		Second wanted;
		wanted.key = key;
		wanted.pictures.resize((size_t)frameRate);
		seconds.emplace(second, std::move(wanted));
		return;
	}
	if (found->second.key == key)
		return;

	for (const Picture& picture : found->second.pictures)
		usedBytes -= picture != nullptr ? picture->size() : 0;
	decoded.erase(std::remove_if(decoded.begin(), decoded.end(), [this, second](const std::pair<long long, Frame>& entry) { return entry.first / frameRate == second; }), decoded.end());
	found->second = Second();
	found->second.key = key;
	found->second.pictures.resize((size_t)frameRate);
	version++;
}

std::vector<long long> QuickCut::PreviewCache::GetSeconds() const
{
	std::lock_guard<std::mutex> lock(mutex);
	std::vector<long long> list;
	for (const auto& second : seconds)
		list.push_back(second.first);
	return list;
}

void QuickCut::PreviewCache::SetCenter(double time)
{
	std::lock_guard<std::mutex> lock(mutex);
	center = time;
}

bool QuickCut::PreviewCache::Has(long long index) const
{
	std::lock_guard<std::mutex> lock(mutex);
	return FindPicture(index) != nullptr;
}

long long QuickCut::PreviewCache::FindMissing(long long index, long long end) const
{
	std::lock_guard<std::mutex> lock(mutex);
	while (index < end)
	{
		auto second = seconds.find(index / frameRate);
		if (second == seconds.end())
			return index;
		if (second->second.count == frameRate)
		{
			index = (index / frameRate + 1) * frameRate;
			continue;
		}
		if (second->second.pictures[(size_t)(index % frameRate)] == nullptr)
			return index;
		index++;
	}
	return end;
}

long long QuickCut::PreviewCache::FindMissingBackward(long long index, long long begin) const
{
	std::lock_guard<std::mutex> lock(mutex);
	while (index > begin)
	{
		index--;
		auto second = seconds.find(index / frameRate);
		if (second == seconds.end())
			return index;
		if (second->second.count == frameRate)
		{
			index = (index / frameRate) * frameRate;
			continue;
		}
		if (second->second.pictures[(size_t)(index % frameRate)] == nullptr)
			return index;
	}
	return begin - 1;
}

bool QuickCut::PreviewCache::IsFull() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return usedBytes > maximumBytes / 10 * 9;
}

void QuickCut::PreviewCache::Add(long long index, const std::wstring& key, std::vector<BYTE> pixels, int pictureWidth, int pictureHeight)
{
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (tasks.size() >= maximumWaiting || pictureWidth != width || pictureHeight != height || pixels.empty())
			return;

		while (workers.size() < workerCount)
			workers.emplace_back([this]() { Run(); });
		Task task;
		task.index = index;
		task.key = key;
		task.pixels = std::move(pixels);
		task.width = pictureWidth;
		task.height = pictureHeight;
		task.generation = generation;
		tasks.push_back(std::move(task));
	}
	signal.notify_one();
}

void QuickCut::PreviewCache::Store(long long index, const std::wstring& key, const std::vector<BYTE>& pixels, int pictureWidth, int pictureHeight)
{
	thread_local JpegCodec codec;
	Task task;
	task.index = index;
	task.key = key;
	task.width = pictureWidth;
	task.height = pictureHeight;
	{
		std::lock_guard<std::mutex> lock(mutex);
		task.generation = generation;
	}
	Keep(task, codec.Compress(pixels, pictureWidth, pictureHeight));
}

QuickCut::PreviewCache::Frame QuickCut::PreviewCache::Get(long long index, int nextCount)
{
	Frame frame;
	Picture picture;
	{
		std::lock_guard<std::mutex> lock(mutex);
		for (int i = 1; i <= nextCount; i++)
		{
			long long next = index + i;
			bool isKnown = std::any_of(decoded.begin(), decoded.end(), [next](const std::pair<long long, Frame>& entry) { return entry.first == next; }) || std::any_of(tasks.begin(), tasks.end(), [next](const Task& task) { return task.pixels.empty() && task.index == next; });
			if (isKnown || FindPicture(next) == nullptr)
				continue;

			while (workers.size() < workerCount)
				workers.emplace_back([this]() { Run(); });
			Task task;
			task.index = next;
			tasks.push_back(std::move(task));
		}
		for (const std::pair<long long, Frame>& entry : decoded)
		{
			if (entry.first == index)
				frame = entry.second;
		}
		picture = frame == nullptr ? FindPicture(index) : nullptr;
	}
	signal.notify_all();
	if (frame != nullptr || picture == nullptr)
		return frame;

	/* Nobody knew that this one would be next, so it's decoded right now. The codec belongs to the thread of the window and is never deleted, COM is gone by then. */
	static JpegCodec* codec = new JpegCodec();
	return codec->Decompress(*picture);
}

/* A picture that's missing here and there because the computer was busy isn't worth a gap in the line, a tenth of a second is. */
std::vector<std::pair<double, double>> QuickCut::PreviewCache::GetParts() const
{
	std::lock_guard<std::mutex> lock(mutex);
	std::vector<std::pair<double, double>> parts;
	for (const auto& second : seconds)
	{
		for (int i = 0; i < frameRate && second.second.count > 0; i++)
		{
			if (second.second.pictures[(size_t)i] == nullptr)
				continue;

			double time = second.first + (double)i / frameRate;
			double end = time + 1.0 / frameRate;
			if (parts.empty() == false && time - parts.back().second < std::max(0.1, 1.5 / frameRate))
				parts.back().second = end;
			else
				parts.push_back({ time, end });
		}
	}
	return parts;
}

int QuickCut::PreviewCache::GetVersion() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return version;
}




QuickCut::PreviewFiller::PreviewFiller(PreviewCache& cache) : cache(cache)
{
}

QuickCut::PreviewFiller::~PreviewFiller()
{
	Stop();
}

void QuickCut::PreviewFiller::Start(std::shared_ptr<const Job> job)
{
	if (isWorking)
		return;

	Stop();
	isCanceled = false;
	isWorking = true;
	worker = std::thread([this, job]()
	{
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
		Run(*job);
		isWorking = false;
	});
}

void QuickCut::PreviewFiller::Cancel()
{
	isCanceled = true;
}

void QuickCut::PreviewFiller::Stop()
{
	isCanceled = true;
	if (worker.joinable())
		worker.join();
}

bool QuickCut::PreviewFiller::IsWorking() const
{
	return isWorking;
}

bool QuickCut::PreviewFiller::WasCanceled() const
{
	return isCanceled;
}

/* The same as the playback, only that it waits for every picture. */
void QuickCut::PreviewFiller::Run(const Job& job)
{
	struct Running
	{
		std::unique_ptr<MediaFrameStream> stream;
		MediaDecodedFrame frame;
		double startSeconds = 0.0;
	};
	std::map<int, Running> running;
	std::map<int, MediaDecodedFrame> lastFrames;
	SceneRenderer renderer;
	int lastClip = 0;
	MediaDecodedFrame lastFrame;
	std::vector<BYTE> canvas;
	for (long long index = job.from; index < job.to && isCanceled == false; index++)
	{
		double time = (index + 0.02) / job.frameRate;
		std::vector<SceneVisual> visuals = job.scene.GetVisualsAt(time);
		for (auto entry = running.begin(); entry != running.end();)
		{
			int id = entry->first;
			if (std::any_of(visuals.begin(), visuals.end(), [id](const SceneVisual& visual) { return visual.id == id; }))
			{
				entry++;
				continue;
			}
			if (job.scene.FindClip(id) >= 0)
			{
				lastClip = id;
				lastFrame = std::move(entry->second.frame);
			}
			else
				lastFrames[id] = std::move(entry->second.frame);
			entry = running.erase(entry);
		}

		/* The other picture of a transition: the first frame before the cut, the last one after it. It's decoded when the work didn't pass it. */
		for (const SceneVisual& visual : visuals)
		{
			SceneVisual other;
			double otherTime = 0.0;
			if (job.scene.GetTransitionOther(visual, time, other, otherTime) == false)
				continue;
			if (running.find(other.id) != running.end() || lastFrames.find(other.id) != lastFrames.end() || (lastClip == other.id && lastFrame.width > 0))
				continue;
			auto source = job.sources.find(other.id);
			if (source == job.sources.end())
				continue;
			const FrameRequest& request = other.startSeconds > visual.startSeconds ? source->second.request : source->second.last;
			MediaDecodedFrame frame;
			DecodeMediaFrame(request.info.path, request.info, request.seconds, request.maxWidth, request.maxHeight, frame, nullptr, true, &request.look, &request.settings);
			lastFrames[other.id] = std::move(frame);
		}

		for (const SceneVisual& visual : visuals)
		{
			auto source = job.sources.find(visual.id);
			if (source == job.sources.end())
				return;

			const FrameRequest& request = source->second.request;
			auto entry = running.find(visual.id);
			if (entry == running.end())
			{
				entry = running.emplace(visual.id, Running()).first;
				entry->second.startSeconds = source->second.startSeconds;
				if (IsStreamableMedia(request.info))
				{
					double start = request.info.mediaType == MediaType::Image ? request.seconds : source->second.startSeconds - visual.startSeconds;
					entry->second.stream = std::make_unique<MediaFrameStream>();
					entry->second.stream->isInBackground = true;
					entry->second.stream->Start(request.info.path, request.info, start, request.maxWidth, request.maxHeight, source->second.frameRate, visual.look, visual.settings, visual.sourceStart, visual.sourceSeconds);
				}
				else
					DecodeMediaFrame(request.info.path, request.info, request.seconds, request.maxWidth, request.maxHeight, entry->second.frame, nullptr, true, &request.look, &request.settings);
			}

			MediaFrameStream* stream = entry->second.stream.get();
			double elapsed = std::max(0.0, time - entry->second.startSeconds);
			while (stream != nullptr && isCanceled == false)
			{
				stream->Take(elapsed, entry->second.frame);
				if (stream->IsBehind(elapsed) == false)
					break;
				Sleep(2);
			}
			if (isCanceled)
				return;
		}

		renderer.Render(job.scene, time, job.width, job.height, [&](const SceneVisual& visual, double) -> const MediaDecodedFrame*
		{
			auto entry = running.find(visual.id);
			if (entry != running.end() && entry->second.frame.width > 0)
				return &entry->second.frame;
			if (visual.id == lastClip && lastFrame.width > 0)
				return &lastFrame;
			auto last = lastFrames.find(visual.id);
			return last != lastFrames.end() ? &last->second : nullptr;
		}, canvas);
		auto key = job.keys.find(index / job.frameRate);
		if (key == job.keys.end())
			return;
		if (isCanceled)
			return;
		if (cache.Has(index) == false && isCanceled == false)
			cache.Store(index, key->second, canvas, job.width, job.height);
	}
}
