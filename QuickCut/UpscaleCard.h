#pragma once
#include <memory>
#include <string>
#include <vector>

#include "FrameMotion.h"
#include "HdrLights.h"






/*
	The upscalers of games, used on video: FSR (AMD), XeSS (Intel), DLSS (NVIDIA) and the video upscalers inside of the drivers.
	The first three want a Direct3D 12 card, the picture, its motion and its depth. A video has no depth, so everything is said to be equally far away.
	Their libraries aren't a part of the program, see UpscaleLibraries.
*/
namespace QuickCut
{
	enum class CardUpscaler
	{
		Fsr2,
		Fsr3,
		Fsr4,
		Xess,
		Dlss,
		NvidiaVideo,
		IntelVideo,
		Count,
	};




	/* One picture after the other of one clip. A session belongs to one thread at a time. */
	class CardSession
	{
	public:
		virtual ~CardSession() = default;

		/* The pixels are BGRA. False when the card failed, the session can't be used any longer then. */
		virtual bool Run(const std::vector<BYTE>& pixels, const MotionField& motion, bool isReset, float milliseconds, std::vector<BYTE>& result) = 0;
	};




	namespace UpscaleCard
	{
		/* Whether the card and its driver can do it. Opens the device when it's asked for the first time, so it isn't for the thread of the window. The reason is translated. */
		bool IsSupported(CardUpscaler upscaler, std::wstring& reason);

		/* The name of the card and the version of the upscaler, for the settings. */
		std::wstring GetCardName();
		std::wstring GetVersion(CardUpscaler upscaler);

		/* The model is a letter of NVIDIA's presets, 0 = the one the library chooses. */
		std::unique_ptr<CardSession> Open(CardUpscaler upscaler, int sourceWidth, int sourceHeight, int width, int height, int model, float sharpness);

		/* Makes the picture between the last one and this one (FSR Frame Generation). */
		bool CanGenerate(std::wstring& reason);
		std::unique_ptr<CardSession> OpenGenerator(int width, int height);

		/* RTX HDR, a part of NVIDIA's driver. Nothing when the card or the driver can't do it, the reason is translated. */
		std::unique_ptr<HdrConverter> OpenHdr(int width, int height, std::wstring& reason);

		/* After a library was downloaded: everything is looked for again. */
		void Forget();
	}
}
