#include "ComputerSound.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <audioclient.h>
#include <mmdeviceapi.h>






namespace QuickCut
{
	/* The numbers are the ones of the Windows SDK, written down here because not every compiler has a library for them. */
	static const GUID deviceEnumeratorId = { 0xBCDE0395, 0xE52F, 0x467C, { 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E } };
	static const GUID deviceEnumeratorInterface = { 0xA95664D2, 0x9614, 0x4F35, { 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6 } };
	static const GUID audioClientInterface = { 0x1CB9AD4C, 0xDBFA, 0x4C32, { 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2 } };
	static const GUID captureClientInterface = { 0xC8ADBD64, 0xE71E, 0x48A0, { 0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17 } };
	static const GUID floatFormat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };

	template<typename T>
	static void Release(T*& object)
	{
		if (object != nullptr)
			object->Release();
		object = nullptr;
	}

	static float GetSample(const BYTE* data, const WAVEFORMATEX& format, bool isFloat)
	{
		if (isFloat)
			return *(const float*)data;
		if (format.wBitsPerSample == 16)
			return *(const int16_t*)data / 32768.0f;
		if (format.wBitsPerSample == 32)
			return (float)(*(const int32_t*)data / 2147483648.0);
		return (float)(((int)data[2] << 24 | (int)data[1] << 16 | (int)data[0] << 8) / 2147483648.0);
	}

	static int16_t ToSample(float value)
	{
		return (int16_t)std::lround(std::max(-1.0f, std::min(1.0f, value)) * 32767.0f);
	}
}




QuickCut::ComputerSound::~ComputerSound()
{
	Stop();
}

const std::wstring& QuickCut::ComputerSound::GetPipeName() const
{
	return pipeName;
}

int QuickCut::ComputerSound::GetSampleRate() const
{
	return sampleRate;
}

bool QuickCut::ComputerSound::Start()
{
	Stop();
	static std::atomic<int> counter{ 0 };
	pipeName = L"\\\\.\\pipe\\QuickCutSound" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(++counter);
	pipe = CreateNamedPipeW(pipeName.c_str(), PIPE_ACCESS_OUTBOUND | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 1 << 18, 0, 0, nullptr);
	if (pipe == INVALID_HANDLE_VALUE)
		return false;

	isStopped = false;
	readyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	worker = std::thread([this]() { Run(); });
	WaitForSingleObject(readyEvent, 3000); // Until the format is known.
	return true;
}

void QuickCut::ComputerSound::Stop()
{
	isStopped = true;
	if (worker.joinable())
		worker.join();
	if (pipe != INVALID_HANDLE_VALUE)
		CloseHandle(pipe);
	pipe = INVALID_HANDLE_VALUE;
	if (readyEvent != nullptr)
		CloseHandle(readyEvent);
	readyEvent = nullptr;
}

void QuickCut::ComputerSound::Run()
{
	HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	IMMDeviceEnumerator* devices = nullptr;
	IMMDevice* device = nullptr;
	IAudioClient* client = nullptr;
	IAudioCaptureClient* capture = nullptr;
	WAVEFORMATEX* format = nullptr;
	bool isFloat = false;
	bool isOpen = SUCCEEDED(CoCreateInstance(deviceEnumeratorId, nullptr, CLSCTX_ALL, deviceEnumeratorInterface, (void**)&devices)) && devices != nullptr;
	isOpen = isOpen && SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)) && device != nullptr;
	isOpen = isOpen && SUCCEEDED(device->Activate(audioClientInterface, CLSCTX_ALL, nullptr, (void**)&client)) && client != nullptr;
	isOpen = isOpen && SUCCEEDED(client->GetMixFormat(&format)) && format != nullptr;
	if (isOpen)
	{
		isFloat = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT || (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && IsEqualGUID(((WAVEFORMATEXTENSIBLE*)format)->SubFormat, floatFormat));
		isOpen = SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 5000000, 0, format, nullptr)) && SUCCEEDED(client->GetService(captureClientInterface, (void**)&capture)) && capture != nullptr;
		if (isOpen)
			sampleRate = (int)format->nSamplesPerSec;
	}
	SetEvent(readyEvent);

	/* The time begins when FFmpeg opens the pipe, that's right after it has begun with the screen. */
	OVERLAPPED overlapped = {};
	overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	bool isConnected = ConnectNamedPipe(pipe, &overlapped) != FALSE || GetLastError() == ERROR_PIPE_CONNECTED;
	while (isConnected == false && isStopped == false)
		isConnected = WaitForSingleObject(overlapped.hEvent, 50) == WAIT_OBJECT_0;
	if (isOpen && isConnected)
		client->Start();

	auto write = [&](const std::vector<int16_t>& samples)
	{
		size_t done = 0;
		size_t bytes = samples.size() * sizeof(int16_t);
		while (done < bytes && isStopped == false)
		{
			DWORD written = 0;
			ResetEvent(overlapped.hEvent);
			if (WriteFile(pipe, (const BYTE*)samples.data() + done, (DWORD)(bytes - done), nullptr, &overlapped) == FALSE && GetLastError() != ERROR_IO_PENDING)
				return false;
			while (WaitForSingleObject(overlapped.hEvent, 50) == WAIT_TIMEOUT)
			{
				if (isStopped == false)
					continue;
				CancelIo(pipe);
				GetOverlappedResult(pipe, &overlapped, &written, TRUE);
				return false;
			}
			if (GetOverlappedResult(pipe, &overlapped, &written, FALSE) == FALSE)
				return false;
			done += written;
		}
		return isStopped == false;
	};

	ULONGLONG start = GetTickCount64();
	long long frames = 0;
	std::vector<int16_t> samples;
	while (isConnected && isStopped == false)
	{
		samples.clear();
		UINT32 waiting = 0;
		while (isOpen && SUCCEEDED(capture->GetNextPacketSize(&waiting)) && waiting > 0)
		{
			BYTE* data = nullptr;
			UINT32 count = 0;
			DWORD flags = 0;
			if (FAILED(capture->GetBuffer(&data, &count, &flags, nullptr, nullptr)))
				break;

			int channels = format->nChannels;
			int bytes = format->wBitsPerSample / 8;
			for (UINT32 i = 0; i < count; i++)
			{
				float sides[2] = {};
				if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) == 0)
				{
					const BYTE* frame = data + (size_t)i * format->nBlockAlign;
					sides[0] = GetSample(frame, *format, isFloat);
					sides[1] = channels > 1 ? GetSample(frame + bytes, *format, isFloat) : sides[0];
					float middle = channels > 2 && channels != 4 ? GetSample(frame + bytes * 2, *format, isFloat) * 0.7f : 0.0f;
					sides[0] += middle;
					sides[1] += middle;
				}
				samples.push_back(ToSample(sides[0]));
				samples.push_back(ToSample(sides[1]));
			}
			capture->ReleaseBuffer(count);
		}
		frames += (long long)samples.size() / 2;

		/* Windows sends nothing at all while nothing plays. */
		long long wanted = (long long)(GetTickCount64() - start) * sampleRate / 1000;
		if (wanted - frames > sampleRate / 12)
		{
			samples.insert(samples.end(), (size_t)(wanted - frames) * 2, (int16_t)0);
			frames = wanted;
		}
		if (samples.empty() == false && write(samples) == false)
			break;
		Sleep(10);
	}

	if (isOpen)
		client->Stop();
	CancelIo(pipe);
	DisconnectNamedPipe(pipe);
	CloseHandle(overlapped.hEvent);
	if (format != nullptr)
		CoTaskMemFree(format);
	Release(capture);
	Release(client);
	Release(device);
	Release(devices);
	if (SUCCEEDED(initialized))
		CoUninitialize();
}
