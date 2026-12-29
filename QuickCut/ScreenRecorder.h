#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Core/Graphics.h"






/*
	Records a part of the screen into a video. First the user puts a frame around the part, on top of everything that's on the screen.
	A bar below it has the microphone, the camera and the button to start. Then FFmpeg records until the button to stop is pressed.
*/
namespace QuickCut
{
	class ScreenRecorderWindow;




	struct ScreenRecording
	{
		RECT area = {};
		int frameRate = 30;
		int output = -1;              // The number of the monitor for the fast way through the graphics card, -1 = the slow way that always works.
		POINT outputPlace = {};       // Where that monitor begins.
		std::wstring soundPipe;       // Of ComputerSound, empty = without it.
		int soundRate = 48000;
		std::wstring microphone;
		std::wstring camera;
		std::wstring screenFile;
		std::wstring cameraFile;
	};




	class ScreenRecorder
	{
	private:
		std::unique_ptr<ScreenRecorderWindow> frame;


	public:
		std::function<void(const std::vector<std::wstring>&)> onFinished; // The screen and the camera, nothing when it was canceled.
		std::function<void(const std::wstring&)> onFailed;


		ScreenRecorder();
		~ScreenRecorder();

		bool Open(HWND owner, float scale, const std::wstring& folder); // The owner is out of sight as long as it takes.
		void Update();                                                    // Has to be called several times a second.
		bool IsOpen() const;
		static std::wstring BuildCommand(const ScreenRecording& recording);

		/* Whether the whole area is on one monitor the graphics card can record. */
		static bool FindOutput(const RECT& area, int& output, POINT& place);
	};
}
