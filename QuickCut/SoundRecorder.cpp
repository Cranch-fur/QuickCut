#include "SoundRecorder.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>






QuickCut::SoundRecorder::~SoundRecorder()
{
	Stop();
}

/* 48 kHz with 16 bits, mono. The sizes are written again at the end. */
void QuickCut::SoundRecorder::WriteHeader()
{
	BYTE header[44] = {};
	auto put = [&header](int offset, DWORD value, int count) { std::memcpy(header + offset, &value, (size_t)count); };
	std::memcpy(header, "RIFF", 4);
	put(4, 36 + dataBytes, 4);
	std::memcpy(header + 8, "WAVEfmt ", 8);
	put(16, 16, 4);
	put(20, 1, 2);
	put(22, 1, 2);
	put(24, 48000, 4);
	put(28, 96000, 4);
	put(32, 2, 2);
	put(34, 16, 2);
	std::memcpy(header + 36, "data", 4);
	put(40, dataBytes, 4);

	DWORD written = 0;
	SetFilePointer(file, 0, nullptr, FILE_BEGIN);
	WriteFile(file, header, sizeof(header), &written, nullptr);
	SetFilePointer(file, 0, nullptr, FILE_END);
}

std::vector<std::wstring> QuickCut::SoundRecorder::GetDevices()
{
	std::vector<std::wstring> names;
	for (UINT i = 0; i < waveInGetNumDevs(); i++)
	{
		WAVEINCAPSW found = {};
		if (waveInGetDevCapsW(i, &found, sizeof(found)) == MMSYSERR_NOERROR)
			names.push_back(found.szPname);
	}
	return names;
}

bool QuickCut::SoundRecorder::Start(const std::wstring& newPath, int deviceIndex, float newGain)
{
	Stop();
	gain = newGain;
	WAVEFORMATEX format = {};
	format.wFormatTag = WAVE_FORMAT_PCM;
	format.nChannels = 1;
	format.nSamplesPerSec = 48000;
	format.wBitsPerSample = 16;
	format.nBlockAlign = 2;
	format.nAvgBytesPerSec = 96000;
	if (waveInOpen(&device, deviceIndex >= 0 ? (UINT)deviceIndex : WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
	{
		device = nullptr;
		return false;
	}

	file = CreateFileW(newPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
	{
		waveInClose(device);
		device = nullptr;
		return false;
	}

	path = newPath;
	dataBytes = 0;
	level = 0.0f;
	WriteHeader();
	for (int i = 0; i < bufferCount; i++)
	{
		buffers[i].assign(9600, 0);
		headers[i] = {};
		headers[i].lpData = (LPSTR)buffers[i].data();
		headers[i].dwBufferLength = (DWORD)buffers[i].size();
		waveInPrepareHeader(device, &headers[i], sizeof(WAVEHDR));
		waveInAddBuffer(device, &headers[i], sizeof(WAVEHDR));
	}
	waveInStart(device);
	return true;
}

void QuickCut::SoundRecorder::TakeBuffer(int index)
{
	WAVEHDR& header = headers[index];
	DWORD written = 0;
	short* values = (short*)header.lpData;
	for (DWORD i = 0; i < header.dwBytesRecorded / 2 && gain != 1.0f; i++)
		values[i] = (short)std::max(-32768.0f, std::min(32767.0f, values[i] * gain));
	WriteFile(file, header.lpData, header.dwBytesRecorded, &written, nullptr);
	dataBytes += written;
	int highest = 0;
	const short* samples = (const short*)header.lpData;
	for (DWORD i = 0; i < header.dwBytesRecorded / 2; i++)
		highest = std::max(highest, std::abs((int)samples[i]));
	level = highest / 32768.0f;
}

void QuickCut::SoundRecorder::Update()
{
	for (int i = 0; device != nullptr && i < bufferCount; i++)
	{
		if ((headers[i].dwFlags & WHDR_DONE) == 0)
			continue;

		TakeBuffer(i);
		headers[i].dwFlags &= ~(DWORD)WHDR_DONE;
		headers[i].dwBytesRecorded = 0;
		waveInAddBuffer(device, &headers[i], sizeof(WAVEHDR));
	}
}

std::wstring QuickCut::SoundRecorder::Stop()
{
	if (device == nullptr)
		return L"";

	Update();
	waveInReset(device); // Gives back the buffer that's only partly full.
	for (int i = 0; i < bufferCount; i++)
	{
		if (headers[i].dwBytesRecorded > 0)
			TakeBuffer(i);
		waveInUnprepareHeader(device, &headers[i], sizeof(WAVEHDR));
	}
	waveInClose(device);
	device = nullptr;
	WriteHeader();
	CloseHandle(file);
	file = INVALID_HANDLE_VALUE;
	if (dataBytes > 0)
		return path;

	DeleteFileW(path.c_str());
	return L"";
}

bool QuickCut::SoundRecorder::IsRecording() const
{
	return device != nullptr;
}

double QuickCut::SoundRecorder::GetSeconds() const
{
	return dataBytes / 96000.0;
}

float QuickCut::SoundRecorder::GetLevel() const
{
	return level;
}
