#pragma once
#include <atomic>
#include <string>
#include <thread>

#include "Core/Graphics.h"






/*
	What the computer plays, for the recording of the screen. FFmpeg can't listen to it, so it gets the sound through a pipe:
	16 bit, two channels, and silence while nothing plays, because the recording needs a sound for every moment.
*/
namespace QuickCut
{
	class ComputerSound
	{
	private:
		std::thread worker;
		std::atomic<bool> isStopped{ false };
		std::wstring pipeName;
		HANDLE pipe = INVALID_HANDLE_VALUE;
		HANDLE readyEvent = nullptr;
		std::atomic<int> sampleRate{ 48000 };

		void Run();


	public:
		~ComputerSound();

		bool Start();                       // Afterwards FFmpeg can open the pipe.
		void Stop();
		const std::wstring& GetPipeName() const;
		int GetSampleRate() const;
	};
}
