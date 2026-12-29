#include "SoundMixer.h"

#include <algorithm>
#include <cmath>






QuickCut::SoundMixer::Source::~Source()
{
	{
		std::lock_guard<std::mutex> lock(mutex);
		isStopped = true;
	}
	signal.notify_all();
	reader.Cancel();
	if (worker.joinable())
		worker.join();
}

/* Decodes a few seconds ahead. */
void QuickCut::SoundMixer::Source::Run()
{
	std::vector<int16_t> block(4096 * 2);
	while (true)
	{
		size_t bytes = reader.ReadSome((BYTE*)block.data(), block.size() * sizeof(int16_t)) & ~(size_t)3;
		std::unique_lock<std::mutex> lock(mutex);
		if (bytes == 0)
		{
			isEnded = true;
			return;
		}

		samples.insert(samples.end(), block.begin(), block.begin() + (std::ptrdiff_t)(bytes / sizeof(int16_t)));
		signal.wait(lock, [this]() { return isStopped || samples.size() / 2 - takenFrames < aheadFrames; });
		if (isStopped)
			return;
	}
}

/* Whether it can be heard from this moment on without a gap. */
bool QuickCut::SoundMixer::Source::IsReady(double seconds)
{
	std::lock_guard<std::mutex> lock(mutex);
	double wanted = std::max(0.0, seconds - sound.startSeconds) + 0.15;
	return isEnded || (double)(firstFrame + (long long)(samples.size() / 2)) >= wanted * sampleRate;
}




QuickCut::SoundMixer::SoundMixer()
{
}

QuickCut::SoundMixer::~SoundMixer()
{
	Stop();
}

std::shared_ptr<QuickCut::SoundMixer::Source> QuickCut::SoundMixer::Open(const MixedSound& sound)
{
	std::shared_ptr<Source> source = std::make_shared<Source>();
	source->sound = sound;
	source->samples.reserve((aheadFrames + 8192) * 2);
	if (sound.durationSeconds < 0.02 || source->reader.StartFFmpeg(BuildSoundArguments(sound.info, sound.fileSeconds, sound.durationSeconds, sound.filter, sound.audioTrack)) == false)
		source->isEnded = true;
	else
	{
		Source* started = source.get();
		source->worker = std::thread([started]() { started->Run(); });
	}
	return source;
}

bool QuickCut::SoundMixer::Has(int id) const
{
	std::lock_guard<std::mutex> lock(mutex);
	return sources.count(id) > 0;
}

void QuickCut::SoundMixer::Add(int id, const MixedSound& sound)
{
	std::shared_ptr<Source> source = Open(sound);
	std::lock_guard<std::mutex> lock(mutex);
	std::swap(sources[id], source);
}

void QuickCut::SoundMixer::Replace(int id, const MixedSound& sound)
{
	std::shared_ptr<Source> source = Open(sound);
	std::lock_guard<std::mutex> lock(mutex);
	std::swap(coming[id], source);
}

void QuickCut::SoundMixer::Remove(int id)
{
	/* The sources are closed after the lock is gone, that can take a moment. */
	std::shared_ptr<Source> removed[2];
	std::lock_guard<std::mutex> lock(mutex);
	if (sources.count(id) > 0)
		removed[0] = std::move(sources[id]);
	if (coming.count(id) > 0)
		removed[1] = std::move(coming[id]);
	sources.erase(id);
	coming.erase(id);
}

std::vector<int> QuickCut::SoundMixer::GetIds() const
{
	std::lock_guard<std::mutex> lock(mutex);
	std::vector<int> ids;
	for (const auto& entry : sources)
		ids.push_back(entry.first);
	return ids;
}

void QuickCut::SoundMixer::SetLevels(int id, const LevelPoints& levels)
{
	std::lock_guard<std::mutex> lock(mutex);
	if (sources.count(id) > 0)
		sources[id]->sound.levels = levels;
	if (coming.count(id) > 0)
		coming[id]->sound.levels = levels;
}

void QuickCut::SoundMixer::SetVolume(float newVolume)
{
	volume = newVolume;
}

bool QuickCut::SoundMixer::IsReady() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return std::all_of(sources.begin(), sources.end(), [](const std::pair<const int, std::shared_ptr<Source>>& entry) { return entry.second->IsReady(entry.second->sound.startSeconds); });
}

void QuickCut::SoundMixer::Start(double seconds, double newSpeed)
{
	if (worker.joinable())
	{
		isRunning = false;
		worker.join();
	}

	nextSeconds = seconds;
	speed = newSpeed;
	limit = 1.0f;
	isRunning = true;
	worker = std::thread([this]() { Run(); });
}

void QuickCut::SoundMixer::Stop()
{
	isRunning = false;
	if (worker.joinable())
		worker.join();

	std::map<int, std::shared_ptr<Source>> old[2];
	std::lock_guard<std::mutex> lock(mutex);
	std::swap(sources, old[0]);
	std::swap(coming, old[1]);
	peaks[0] = peaks[1] = 0.0f;
}

void QuickCut::SoundMixer::TakePeaks(float& left, float& right)
{
	std::lock_guard<std::mutex> lock(mutex);
	left = peaks[0];
	right = peaks[1];
	peaks[0] = peaks[1] = 0.0f;
}




/* Everything that's heard at the moment. A source that's late leaves samples out, so it's always at the right place. */
void QuickCut::SoundMixer::Mix(int16_t* output, int frames)
{
	std::vector<float> sum((size_t)frames * 2, 0.0f);
	std::vector<std::shared_ptr<Source>> replaced;
	std::lock_guard<std::mutex> lock(mutex);
	double step = speed / sampleRate;

	for (auto entry = coming.begin(); entry != coming.end();)
	{
		if (nextSeconds < entry->second->sound.startSeconds || entry->second->IsReady(nextSeconds) == false)
		{
			entry++;
			continue;
		}
		replaced.push_back(sources[entry->first]);
		sources[entry->first] = entry->second;
		entry = coming.erase(entry);
	}

	for (auto& entry : sources)
	{
		Source& source = *entry.second;
		std::lock_guard<std::mutex> samplesLock(source.mutex);
		double position = (nextSeconds - source.sound.startSeconds) * sampleRate;
		if (position + frames * speed < 0.0)
			continue;

		long long available = (long long)(source.samples.size() / 2);
		bool isFirst = true;
		for (int i = 0; i < frames; i++, position += speed)
		{
			double seconds = nextSeconds + i * step;
			if (position < 0.0 || seconds >= source.sound.startSeconds + source.sound.durationSeconds)
				continue;

			long long whole = (long long)position;
			long long index = whole - source.firstFrame;
			if (index < 0 || index + 1 >= available)
				continue;

			/* The volume changes slowly enough to look it up only now and then. */
			if ((i & 31) == 0 || isFirst)
				source.level = GetLevelAt(source.sound.levels, seconds);
			isFirst = false;
			float part = (float)(position - (double)whole);
			const int16_t* sample = &source.samples[(size_t)index * 2];
			for (int channel = 0; channel < 2; channel++)
				sum[(size_t)i * 2 + channel] += (sample[channel] + (sample[channel + 2] - sample[channel]) * part) * source.level / 32768.0f;
		}

		/* What's behind is thrown away in large pieces. */
		long long passed = std::max(0ll, std::min(available, (long long)std::max(0.0, position) - source.firstFrame - 2));
		source.takenFrames = (size_t)passed;
		if (source.takenFrames > (size_t)sampleRate)
		{
			source.samples.erase(source.samples.begin(), source.samples.begin() + (std::ptrdiff_t)(source.takenFrames * 2));
			source.firstFrame += (long long)source.takenFrames;
			source.takenFrames = 0;
		}
		source.signal.notify_all();
	}
	nextSeconds += frames * step;

	/* Too loud moments are turned down, like the export does it. */
	float total = volume;
	for (int i = 0; i < frames; i++)
	{
		float left = sum[(size_t)i * 2] * total;
		float right = sum[(size_t)i * 2 + 1] * total;
		peaks[0] = std::max(peaks[0], std::fabs(left));
		peaks[1] = std::max(peaks[1], std::fabs(right));
		float peak = std::max(std::fabs(left), std::fabs(right));
		limit += (1.0f - limit) * 0.0004f;
		if (peak * limit > 0.97f)
			limit = 0.97f / peak;
		output[i * 2] = (int16_t)std::lround(left * limit * 32767.0f);
		output[i * 2 + 1] = (int16_t)std::lround(right * limit * 32767.0f);
	}
}

/* Fills the buffers of the output. Without one the time goes on silently, so the level meters work too. */
void QuickCut::SoundMixer::Run()
{
	WAVEFORMATEX format = {};
	format.wFormatTag = WAVE_FORMAT_PCM;
	format.nChannels = 2;
	format.nSamplesPerSec = sampleRate;
	format.wBitsPerSample = 16;
	format.nBlockAlign = 4;
	format.nAvgBytesPerSec = sampleRate * 4;
	HWAVEOUT device = nullptr;
	if (waveOutOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
		device = nullptr;

	std::vector<int16_t> buffers[bufferCount];
	WAVEHDR headers[bufferCount] = {};
	for (int i = 0; i < bufferCount; i++)
	{
		buffers[i].resize((size_t)bufferFrames * 2);
		headers[i].lpData = (LPSTR)buffers[i].data();
		headers[i].dwBufferLength = (DWORD)(buffers[i].size() * sizeof(int16_t));
		if (device != nullptr)
			waveOutPrepareHeader(device, &headers[i], sizeof(WAVEHDR));
	}

	ULONGLONG start = GetTickCount64();
	ULONGLONG played = 0;
	while (isRunning)
	{
		bool isBusy = false;
		if (device == nullptr)
		{
			if (played * bufferFrames * 1000 / sampleRate <= GetTickCount64() - start)
			{
				Mix(buffers[0].data(), bufferFrames);
				played++;
				isBusy = true;
			}
		}
		for (int i = 0; device != nullptr && i < bufferCount; i++)
		{
			if ((headers[i].dwFlags & WHDR_INQUEUE) != 0)
				continue;

			Mix(buffers[i].data(), bufferFrames);
			waveOutWrite(device, &headers[i], sizeof(WAVEHDR));
			isBusy = true;
		}
		if (isBusy == false)
			Sleep(4);
	}

	if (device != nullptr)
	{
		waveOutReset(device);
		for (WAVEHDR& header : headers)
			waveOutUnprepareHeader(device, &header, sizeof(WAVEHDR));
		waveOutClose(device);
	}
}
