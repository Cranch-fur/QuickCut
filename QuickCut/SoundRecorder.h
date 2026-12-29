#pragma once
#include <memory>
#include <string>
#include <vector>

#include "Core/Graphics.h"

#include <mmsystem.h>






/* Records the microphone into a WAV file, for a voice-over. */
namespace QuickCut
{
	class SoundRecorder
	{
	private:
		static constexpr int bufferCount = 6;

		HWAVEIN device = nullptr;
		HANDLE file = INVALID_HANDLE_VALUE;
		WAVEHDR headers[bufferCount] = {};
		std::vector<BYTE> buffers[bufferCount];
		std::wstring path;
		DWORD dataBytes = 0;
		float level = 0.0f;
		float gain = 1.0f;

		void WriteHeader();
		void TakeBuffer(int index);


	public:
		~SoundRecorder();

		static std::vector<std::wstring> GetDevices();

		bool Start(const std::wstring& newPath, int deviceIndex = -1, float newGain = 1.0f); // -1 = the one Windows prefers.
		void Update();                 // Has to be called several times a second.
		std::wstring Stop();           // Returns the path of the file, or nothing when it's empty.
		bool IsRecording() const;
		double GetSeconds() const;
		float GetLevel() const;        // Of the last moment, from 0 to 1.
	};
}
