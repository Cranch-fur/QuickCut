#include "Media.h"
#include "MediaParts.h"
#include "Upscaler.h"






/* What's decoded while it's shown: the frames of the player, the sound beside them and everything else a program writes into a pipe. */
namespace QuickCut
{
	using namespace MediaParts;

	MediaPipeReader::MediaPipeReader()
	{
	}

	MediaPipeReader::~MediaPipeReader()
	{
		this->Stop();
	}

	bool MediaPipeReader::StartFFmpeg(const std::wstring& arguments)
	{
		this->Stop();
		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
			return false;

		SECURITY_ATTRIBUTES security = {};
		security.nLength = sizeof(security);
		security.bInheritHandle = TRUE;
		HANDLE outputWrite = nullptr;
		if (CreatePipe(&this->readHandle, &outputWrite, &security, 1024 * 1024) == FALSE)
			return false;

		SetHandleInformation(this->readHandle, HANDLE_FLAG_INHERIT, 0);
		HANDLE nullInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		HANDLE nullError = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		STARTUPINFOW startup = {};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = nullInput;
		startup.hStdOutput = outputWrite;
		startup.hStdError = nullError;

		std::wstring commandLine = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin" + arguments;
		std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
		mutableCommand.push_back(L'\0');
		PROCESS_INFORMATION process = {};
		BOOL created = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
		CloseHandle(outputWrite);
		if (nullInput != nullptr && nullInput != INVALID_HANDLE_VALUE)
			CloseHandle(nullInput);
		if (nullError != nullptr && nullError != INVALID_HANDLE_VALUE)
			CloseHandle(nullError);
		if (created == FALSE)
		{
			this->Stop();
			return false;
		}

		CloseHandle(process.hThread);
		this->processHandle = process.hProcess;
		return true;
	}

	bool MediaPipeReader::Read(BYTE* data, size_t size)
	{
		size_t filled = 0;
		while (this->readHandle != nullptr && filled < size)
		{
			DWORD read = 0;
			if (ReadFile(this->readHandle, data + filled, (DWORD)std::min<size_t>(size - filled, 1u << 30), &read, nullptr) == FALSE || read == 0)
				return false;
			filled += read;
		}

		return filled == size;
	}

	size_t MediaPipeReader::ReadSome(BYTE* data, size_t size)
	{
		DWORD read = 0;
		size_t filled = 0;
		while (this->readHandle != nullptr && filled < 4)
		{
			if (ReadFile(this->readHandle, data + filled, (DWORD)(size - filled), &read, nullptr) == FALSE || read == 0)
				break;
			filled += read;
			if (filled % 4 != 0 && this->Read(data + filled, 4 - filled % 4))
				filled += 4 - filled % 4;
		}
		return filled;
	}

	void MediaPipeReader::Cancel()
	{
		if (this->processHandle != nullptr)
			TerminateProcess(this->processHandle, 0);
	}

	void MediaPipeReader::Stop()
	{
		if (this->processHandle != nullptr)
		{
			TerminateProcess(this->processHandle, 0);
			WaitForSingleObject(this->processHandle, 2000);
			CloseHandle(this->processHandle);
			this->processHandle = nullptr;
		}

		if (this->readHandle != nullptr)
		{
			CloseHandle(this->readHandle);
			this->readHandle = nullptr;
		}
	}




	MediaFrameStream::MediaFrameStream()
	{
	}

	MediaFrameStream::~MediaFrameStream()
	{
		this->Stop();
	}

	void MediaFrameStream::CloseHandles()
	{
		if (this->readHandle != nullptr)
		{
			CloseHandle(this->readHandle);
			this->readHandle = nullptr;
		}

		if (this->processHandle != nullptr)
		{
			CloseHandle(this->processHandle);
			this->processHandle = nullptr;
		}
	}

	bool MediaFrameStream::LaunchStreamProcess(bool useHardware)
	{
		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
			return false;

		wchar_t seekText[32] = {};
		swprintf_s(seekText, L"%.3f", this->streamSeconds);
		double lead = this->streamInfo.mediaType == MediaType::Video ? GetSeekLead(this->streamPath, this->streamSeconds) : 0.0;
		std::wstring filter = GetLeadFilter(lead) + this->streamTimeFilter + this->streamRepairFilter + BuildVideoFilter(this->streamInfo, this->decodeWidth, this->decodeHeight, this->decodeFramesPerSecond, NeedsColorManagedConversion(this->streamInfo)) + BuildLookSuffix(&this->streamLook, this->decodeWidth, this->decodeHeight);

		/* FFmpeg works as fast as it can, the reader only stops taking frames when enough of them are waiting. */
		std::wstring pace = this->streamSpeed >= 3.0f || this->isStreamReduced ? L" -skip_frame noref" : L"";
		bool hardware = useHardware && this->streamHardwareMethod.empty() == false && this->streamInfo.mediaType == MediaType::Video;
		std::wstring hardwareOption = hardware ? L" -hwaccel " + this->streamHardwareMethod : L"";
		std::wstring commandLine;
		if (this->streamInfo.mediaType == MediaType::Image)
		{
			/* Animated GIF/APNG/WebP loop forever and are seeked after the input, like single-frame image decoding. */
			std::wstring seekOption = this->streamSeconds > 0.0 ? L" -ss " + std::wstring(seekText) : L"";
			commandLine = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin -stream_loop -1 -i " + QuoteArgument(this->streamPath) + seekOption + L" -an -sn -dn -vf " + QuoteArgument(filter) + L" -f rawvideo -pix_fmt bgra pipe:1";
		}
		else
		{
			commandLine = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin" + hardwareOption + pace + GetSeekOption(this->streamSeconds - lead) + L" -i " + QuoteArgument(this->streamPath) + L" -an -sn -dn -vf " + QuoteArgument(filter) + L" -f rawvideo -pix_fmt bgra pipe:1";
		}

		SECURITY_ATTRIBUTES security = {};
		security.nLength = sizeof(security);
		security.bInheritHandle = TRUE;

		HANDLE outputRead = nullptr;
		HANDLE outputWrite = nullptr;
		if (CreatePipe(&outputRead, &outputWrite, &security, 1 << 20) == FALSE)
			return false;

		SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);
		HANDLE nullInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		HANDLE nullError = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

		STARTUPINFOW startup = {};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = nullInput;
		startup.hStdOutput = outputWrite;
		startup.hStdError = nullError;

		std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
		mutableCommand.push_back(L'\0');

		PROCESS_INFORMATION process = {};
		BOOL created = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | (this->isInBackground ? BELOW_NORMAL_PRIORITY_CLASS : 0), nullptr, nullptr, &startup, &process);
		CloseHandle(outputWrite);
		if (nullInput != nullptr && nullInput != INVALID_HANDLE_VALUE)
			CloseHandle(nullInput);
		if (nullError != nullptr && nullError != INVALID_HANDLE_VALUE)
			CloseHandle(nullError);

		if (created == FALSE)
		{
			CloseHandle(outputRead);
			return false;
		}
		CloseHandle(process.hThread);

		{
			std::lock_guard<std::mutex> lock(this->handleMutex);
			if (this->stopRequested.load())
			{
				TerminateProcess(process.hProcess, 0);
				WaitForSingleObject(process.hProcess, 2000);
				CloseHandle(process.hProcess);
				CloseHandle(outputRead);
				return false;
			}
			this->processHandle = process.hProcess;
			this->readHandle = outputRead;
		}
		return true;
	}

	bool MediaFrameStream::Start(const std::wstring& path, const MediaInfo& info, double seconds, int maxWidth, int maxHeight, int framesPerSecond, const ClipLook* look, const ClipSettings* settings, double sourceStart, double sourceSeconds, bool isReduced)
	{
		this->Stop();

		if (IsStreamableMedia(info) == false)
			return false;

		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
			return false;

		int width = 0;
		int height = 0;
		FitMediaFrameSize(info, maxWidth, maxHeight, width, height);
		this->streamPath = path;
		this->streamLook = look != nullptr ? *look : ClipLook();
		this->streamLook.effectKeys.Shift(-seconds);
		this->streamLook.shownSeconds = seconds;
		this->streamInfo = info;
		this->streamFramesPerSecond = std::max(1, std::min(240, framesPerSecond));
		this->streamTimeFilter.clear();
		this->decodeFramesPerSecond = this->streamFramesPerSecond;
		this->doubler.reset();
		this->enhancer.reset();
		bool isEnhanced = settings != nullptr && FrameEnhancer::GetPreviewSourceSize(*settings, info.width, info.height, width, height, this->decodeWidth, this->decodeHeight);
		if (isEnhanced)
			this->enhancer = std::make_unique<FrameEnhancer>(*settings, this->decodeWidth, this->decodeHeight, width, height, this->streamFramesPerSecond);
		else
		{
			this->decodeWidth = width;
			this->decodeHeight = height;
		}
		if (settings != nullptr && info.mediaType == MediaType::Video && this->streamFramesPerSecond % 2 == 0 && FrameEnhancer::CanDouble(*settings, info.frameRate, settings->speed, this->streamFramesPerSecond))
		{
			this->decodeFramesPerSecond = this->streamFramesPerSecond / 2;
			this->doubler = std::make_unique<FrameDoubler>(this->decodeWidth, this->decodeHeight, this->decodeFramesPerSecond);
		}
		this->streamRepairFilter = BuildRepairPrefix(settings, true) + BuildSlowMotionFilter(settings, this->decodeFramesPerSecond, true);
		this->streamSpeed = 1.0f;
		this->isStreamReduced = isReduced;
		if (settings != nullptr && settings->ChangesTime() && info.mediaType == MediaType::Video)
		{
			/* The seconds are those of the clip here, the file may be somewhere else. */
			ClipTimeMap map(*settings, sourceSeconds);
			this->streamTimeFilter = BuildClipTimeFilter(*settings, sourceSeconds, seconds) + L",";
			this->streamSpeed = map.HasCurve() ? 1.0f : map.GetSpeed();
			seconds = map.ToSource(seconds);
		}
		if (info.mediaType == MediaType::Video)
			seconds += sourceStart;
		this->streamSeconds = ClampSeekTime(info, seconds);
		this->streamHardwareMethod = ChooseHardwareDecodeMethod(info);
		this->frameWidth = width;
		this->frameHeight = height;
		{
			std::lock_guard<std::mutex> lock(this->frameMutex);
			this->frames.clear();
			this->firstFrame = 0;
			/* About a quarter of a second, and as much memory as it takes for that. */
			size_t memory = (size_t)48000000 * std::max(1, this->streamFramesPerSecond / 60);
			this->frameLimit = std::max((size_t)3, std::min((size_t)std::max(15, this->streamFramesPerSecond / 4), memory / ((size_t)width * height * 4 + 1)));
		}

		this->stopRequested = false;
		bool launched = this->LaunchStreamProcess(this->streamHardwareMethod.empty() == false);
		if (launched == false && this->streamHardwareMethod.empty() == false)
		{
			/* The GPU decoder could not be opened: start the stream in software right away. */
			this->streamHardwareMethod.clear();
			launched = this->LaunchStreamProcess(false);
		}
		if (launched == false)
		{
			this->stopRequested = true;
			return false;
		}

		this->running = true;
		this->readerThread = std::thread([this]() { this->ReadLoop(); });
		return true;
	}

	void MediaFrameStream::Stop()
	{
		{
			std::lock_guard<std::mutex> lock(this->frameMutex);
			this->stopRequested = true;
		}
		this->frameTaken.notify_all();
		{
			std::lock_guard<std::mutex> lock(this->handleMutex);
			if (this->processHandle != nullptr)
				TerminateProcess(this->processHandle, 0);
		}

		if (this->readerThread.joinable())
		{
			CancelSynchronousIo(this->readerThread.native_handle());
			this->readerThread.join();
		}

		{
			std::lock_guard<std::mutex> lock(this->handleMutex);
			if (this->processHandle != nullptr)
				WaitForSingleObject(this->processHandle, 2000);
			this->CloseHandles();
		}
		this->running = false;
	}

	bool MediaFrameStream::IsRunning() const
	{
		return this->running.load();
	}

	int MediaFrameStream::GetWidth() const
	{
		return this->frameWidth;
	}

	int MediaFrameStream::GetHeight() const
	{
		return this->frameHeight;
	}

	/* Waits until there's room for another one. */
	void MediaFrameStream::AddFrame(std::vector<BYTE> pixels)
	{
		/* Every picture of the player and of the cache stands for itself, so old ones can't smear into it. */
		if (this->enhancer != nullptr)
			this->enhancer->Enhance(pixels, true);
		std::unique_lock<std::mutex> lock(this->frameMutex);
		this->frameTaken.wait(lock, [this]() { return this->stopRequested.load() || this->frames.size() < this->frameLimit; });
		this->frames.push_back(std::move(pixels));
	}

	void MediaFrameStream::ReadLoop()
	{
		size_t frameBytes = (size_t)this->decodeWidth * (size_t)this->decodeHeight * 4;
		if (frameBytes == 0)
		{
			this->running = false;
			return;
		}

		std::vector<BYTE> assembled(frameBytes);
		size_t filled = 0;
		int framesRead = 0;
		bool hardwareAttempt = this->streamHardwareMethod.empty() == false && this->streamInfo.mediaType == MediaType::Video;
		for (int attempt = 0; attempt < 2; attempt++)
		{
			HANDLE readHandle = nullptr;
			{
				std::lock_guard<std::mutex> lock(this->handleMutex);
				readHandle = this->readHandle;
			}
			if (readHandle == nullptr)
				break;

			while (this->stopRequested.load() == false)
			{
				DWORD read = 0;
				DWORD remaining = (DWORD)(frameBytes - filled);
				if (ReadFile(readHandle, assembled.data() + filled, remaining, &read, nullptr) == FALSE || read == 0)
					break;

				filled += read;
				if (filled == frameBytes)
				{
					std::vector<BYTE> between;
					if (this->doubler != nullptr && this->doubler->Double(assembled, between))
						this->AddFrame(std::move(between));
					this->AddFrame(std::move(assembled));
					assembled.assign(frameBytes, 0);

					filled = 0;
					framesRead++;
				}
			}

			if (this->stopRequested.load())
				break;

			/*
				When the hardware decoder exits before producing a single frame (an unsupported profile on this GPU, for
				example), the same clip is restarted in software so playback continues without an interruption.
			*/
			if (hardwareAttempt && framesRead == 0 && attempt == 0)
			{
				{
					std::lock_guard<std::mutex> lock(this->handleMutex);
					this->CloseHandles();
				}
				if (this->stopRequested.load())
					break;
				this->streamHardwareMethod.clear();
				if (this->LaunchStreamProcess(false) == false)
					break;
				hardwareAttempt = false;
				filled = 0;
				continue;
			}
			break;
		}

		this->running = false;
	}

	bool MediaFrameStream::IsReady()
	{
		std::lock_guard<std::mutex> lock(this->frameMutex);
		return this->running == false || this->firstFrame > 0 || this->frames.empty() == false;
	}

	bool MediaFrameStream::Take(double seconds, MediaDecodedFrame& frame)
	{
		{
			std::lock_guard<std::mutex> lock(this->frameMutex);
			long long wanted = (long long)std::floor(seconds * this->streamFramesPerSecond + 0.01);
			bool isNew = false;
			while (this->frames.empty() == false && this->firstFrame <= wanted)
			{
				frame.pixels = std::move(this->frames.front());
				this->frames.pop_front();
				this->firstFrame++;
				isNew = true;
			}
			if (isNew == false)
				return false;

			frame.width = this->frameWidth;
			frame.height = this->frameHeight;
		}
		this->frameTaken.notify_all();
		return true;
	}

	bool MediaFrameStream::IsBehind(double seconds)
	{
		std::lock_guard<std::mutex> lock(this->frameMutex);
		return this->running && this->firstFrame <= (long long)std::floor(seconds * this->streamFramesPerSecond + 0.01);
	}

	double MediaFrameStream::GetDelay(double seconds)
	{
		std::lock_guard<std::mutex> lock(this->frameMutex);
		if (this->running == false || this->frames.empty() == false)
			return 0.0;
		return std::max(0.0, seconds - (double)this->firstFrame / this->streamFramesPerSecond);
	}

	std::wstring BuildSoundArguments(const MediaInfo& info, double seconds, double maximumSeconds, const std::wstring& filter, int audioTrack)
	{
		double seek = std::max(0.0, seconds);
		if (info.durationSeconds > 0.2 && seek > info.durationSeconds - 0.05)
			seek = std::max(0.0, info.durationSeconds - 0.1);
		wchar_t seekText[32] = {};
		swprintf_s(seekText, L"%.3f", seek);
		std::wstring durationOption;
		if (maximumSeconds > 0.0)
		{
			wchar_t durationText[32] = {};
			swprintf_s(durationText, L"%.3f", maximumSeconds);
			durationOption = L" -t " + std::wstring(durationText);
		}

		std::wstring filterOption = filter.empty() ? L" -vn -sn -dn" : L" -vn -sn -dn -af " + QuoteArgument(filter);
		if (info.audioTracks.size() > 1)
			filterOption = L" -filter_complex " + QuoteArgument(GetAudioSource(0, audioTrack, (int)info.audioTracks.size()) + (filter.empty() ? L"anull" : filter) + L"[sound]") + L" -map [sound]";
		return L" -ss " + std::wstring(seekText) + L" -i " + QuoteArgument(info.path) + filterOption + L" -ac 2 -ar 48000" + durationOption + L" -f s16le -acodec pcm_s16le pipe:1";
	}




	MediaAudioStream::MediaAudioStream()
	{
	}

	MediaAudioStream::~MediaAudioStream()
	{
		this->Stop();
	}

	void MediaAudioStream::CloseHandles()
	{
		if (this->readHandle != nullptr)
		{
			CloseHandle(this->readHandle);
			this->readHandle = nullptr;
		}

		if (this->processHandle != nullptr)
		{
			CloseHandle(this->processHandle);
			this->processHandle = nullptr;
		}
	}

	bool MediaAudioStream::Start(const std::wstring& path, const MediaInfo& info, double seconds, double maximumSeconds, const std::wstring& filter, bool isPaused, int audioTrack)
	{
		this->Stop();

		if (info.hasAudio == false && info.mediaType != MediaType::Audio)
			return false;

		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
			return false;

		MediaInfo opened = info;
		opened.path = path;
		std::wstring commandLine = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin" + BuildSoundArguments(opened, seconds, maximumSeconds, filter, audioTrack);

		SECURITY_ATTRIBUTES security = {};
		security.nLength = sizeof(security);
		security.bInheritHandle = TRUE;

		HANDLE outputRead = nullptr;
		HANDLE outputWrite = nullptr;
		if (CreatePipe(&outputRead, &outputWrite, &security, 1 << 20) == FALSE)
			return false;

		SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);
		HANDLE nullInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		HANDLE nullError = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

		STARTUPINFOW startup = {};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = nullInput;
		startup.hStdOutput = outputWrite;
		startup.hStdError = nullError;

		std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
		mutableCommand.push_back(L'\0');

		PROCESS_INFORMATION process = {};
		BOOL created = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
		CloseHandle(outputWrite);
		if (nullInput != nullptr && nullInput != INVALID_HANDLE_VALUE)
			CloseHandle(nullInput);
		if (nullError != nullptr && nullError != INVALID_HANDLE_VALUE)
			CloseHandle(nullError);

		if (created == FALSE)
		{
			CloseHandle(outputRead);
			return false;
		}
		CloseHandle(process.hThread);

		WAVEFORMATEX format = {};
		format.wFormatTag = WAVE_FORMAT_PCM;
		format.nChannels = 2;
		format.nSamplesPerSec = 48000;
		format.wBitsPerSample = 16;
		format.nBlockAlign = 4;
		format.nAvgBytesPerSec = 48000 * 4;

		HWAVEOUT waveOut = nullptr;
		if (waveOutOpen(&waveOut, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
		{
			TerminateProcess(process.hProcess, 0);
			WaitForSingleObject(process.hProcess, 2000);
			CloseHandle(process.hProcess);
			CloseHandle(outputRead);
			return false;
		}

		if (isPaused)
			waveOutPause(waveOut);
		this->isFilled = false;
		this->processHandle = process.hProcess;
		this->readHandle = outputRead;
		this->waveOutHandle = waveOut;
		for (int i = 0; i < bufferCount; i++)
		{
			/* 16 KB per buffer is about 85 ms of 48 kHz stereo 16-bit PCM. */
			this->waveBuffers[i].assign(16384, 0);
			this->waveHeaders[i] = {};
			this->waveHeaders[i].lpData = (LPSTR)this->waveBuffers[i].data();
			this->waveHeaders[i].dwBufferLength = (DWORD)this->waveBuffers[i].size();
		}

		this->stopRequested = false;
		this->running = true;
		this->workerThread = std::thread([this]() { this->PlayLoop(); });
		return true;
	}

	void MediaAudioStream::PlayLoop()
	{
		bool endOfInput = false;
		while (this->stopRequested.load() == false)
		{
			/* Return finished waveOut buffers to the pool. */
			for (int i = 0; i < bufferCount; i++)
			{
				WAVEHDR& header = this->waveHeaders[i];
				if ((header.dwFlags & WHDR_PREPARED) != 0 && (header.dwFlags & WHDR_DONE) != 0)
				{
					waveOutUnprepareHeader(this->waveOutHandle, &header, sizeof(WAVEHDR));
					header.dwFlags = 0;
					header.dwBufferLength = (DWORD)this->waveBuffers[i].size();
				}
			}

			if (endOfInput)
			{
				bool anyPending = false;
				for (int i = 0; i < bufferCount; i++)
				{
					if ((this->waveHeaders[i].dwFlags & WHDR_PREPARED) != 0)
					{
						anyPending = true;
						break;
					}
				}

				if (anyPending == false)
					break;
				Sleep(5);
				continue;
			}

			int slot = -1;
			for (int i = 0; i < bufferCount; i++)
			{
				if ((this->waveHeaders[i].dwFlags & WHDR_PREPARED) == 0)
				{
					slot = i;
					break;
				}
			}

			if (slot < 0)
			{
				Sleep(5);
				continue;
			}

			BYTE* data = this->waveBuffers[slot].data();
			size_t capacity = this->waveBuffers[slot].size();
			size_t filled = 0;
			while (filled < capacity && this->stopRequested.load() == false)
			{
				DWORD read = 0;
				if (ReadFile(this->readHandle, data + filled, (DWORD)(capacity - filled), &read, nullptr) == FALSE || read == 0)
				{
					endOfInput = true;
					break;
				}
				filled += read;
			}

			filled &= ~(size_t)3;
			if (filled == 0)
			{
				endOfInput = true;
				continue;
			}

			WAVEHDR& header = this->waveHeaders[slot];
			header.dwBufferLength = (DWORD)filled;
			if (waveOutPrepareHeader(this->waveOutHandle, &header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
				break;
			if (waveOutWrite(this->waveOutHandle, &header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
			{
				waveOutUnprepareHeader(this->waveOutHandle, &header, sizeof(WAVEHDR));
				header.dwFlags = 0;
				break;
			}
			this->isFilled = true;
		}

		this->running = false;
	}

	bool MediaAudioStream::IsReady() const
	{
		return this->isFilled || this->running == false;
	}

	void MediaAudioStream::Resume()
	{
		if (this->waveOutHandle != nullptr)
			waveOutRestart(this->waveOutHandle);
	}

	void MediaAudioStream::Stop()
	{
		this->stopRequested = true;
		if (this->processHandle != nullptr)
			TerminateProcess(this->processHandle, 0);
		if (this->waveOutHandle != nullptr)
			waveOutReset(this->waveOutHandle);

		if (this->workerThread.joinable())
		{
			CancelSynchronousIo(this->workerThread.native_handle());
			this->workerThread.join();
		}

		if (this->waveOutHandle != nullptr)
		{
			for (int i = 0; i < bufferCount; i++)
			{
				WAVEHDR& header = this->waveHeaders[i];
				if ((header.dwFlags & WHDR_PREPARED) != 0)
					waveOutUnprepareHeader(this->waveOutHandle, &header, sizeof(WAVEHDR));
				header = {};
			}

			waveOutClose(this->waveOutHandle);
			this->waveOutHandle = nullptr;
		}

		if (this->processHandle != nullptr)
			WaitForSingleObject(this->processHandle, 2000);

		this->CloseHandles();
		this->running = false;
	}

	bool MediaAudioStream::IsRunning() const
	{
		return this->running.load();
	}
}
