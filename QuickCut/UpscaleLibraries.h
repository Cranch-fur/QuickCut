#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>






/*
	The libraries of AMD, Intel and NVIDIA. They come with the program in its folder "libraries". When they aren't there, they're downloaded from their makers' places on GitHub as soon as the user wants them.
	Only files with the expected checksum are ever loaded.
*/
namespace QuickCut
{
	enum class UpscaleLibrary
	{
		Fsr,
		FsrFrames,
		Xess,
		Dlss,
		Count,
	};

	namespace UpscaleLibraries
	{
		std::wstring GetName(UpscaleLibrary library);
		int GetMegabytes(UpscaleLibrary library);
		std::wstring GetLicenseAddress(UpscaleLibrary library);
		std::wstring GetFolder(UpscaleLibrary library);
		bool IsThere(UpscaleLibrary library);

		/* Checks the files once more and loads the one with the functions. Null when it isn't possible. */
		HMODULE Load(UpscaleLibrary library);

		/* False with an empty error when it was canceled. */
		bool Download(UpscaleLibrary library, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress, std::wstring& error);
	}
}
