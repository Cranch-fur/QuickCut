#include "UpscaleLibraries.h"

#include <map>
#include <mutex>

#include "Downloads.h"
#include "Language.h"






namespace QuickCut
{
	struct LibraryFile
	{
		UpscaleLibrary library;
		const wchar_t* name;
		const wchar_t* address;
		const char* checksum;
		bool isLoaded; // The one with the functions, it finds the others in its folder.
	};

	/* The places are those of a fixed version, so the checksums never change. */
	static const std::vector<LibraryFile>& GetFiles()
	{
		static const std::vector<LibraryFile> files =
		{
			{ UpscaleLibrary::Fsr, L"amd_fidelityfx_loader_dx12.dll", L"https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll", "e2191d3c0828be45eb8affd4e3ec0378f2293adc345b772a7170edcf3b021ecb", true },
			{ UpscaleLibrary::Fsr, L"amd_fidelityfx_upscaler_dx12.dll", L"https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll", "aad4fccccb29084a655f9a4f9f613bd22c8c03fb4a0f8840148cc6543b4ccace", false },
			{ UpscaleLibrary::FsrFrames, L"amd_fidelityfx_loader_dx12.dll", L"https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll", "e2191d3c0828be45eb8affd4e3ec0378f2293adc345b772a7170edcf3b021ecb", true },
			{ UpscaleLibrary::FsrFrames, L"amd_fidelityfx_framegeneration_dx12.dll", L"https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_framegeneration_dx12.dll", "e6843252f58b0341a0d80f6a20bc0d840643ee95bc48c22cac08745344577bb6", false },
			{ UpscaleLibrary::Xess, L"libxess.dll", L"https://raw.githubusercontent.com/intel/xess/v3.0.2/bin/libxess.dll", "251659dd84a3e84de67c886a4186e01f3eca49b00641906fe38bb6b807e5d5b7", true },
			{ UpscaleLibrary::Dlss, L"nvngx_dlss.dll", L"https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlss.dll", "d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e", true },
		};

		return files;
	}

	static std::mutex loadMutex;
	static std::map<std::wstring, HMODULE> loadedFiles;
}




std::wstring QuickCut::UpscaleLibraries::GetName(UpscaleLibrary library)
{
	static const wchar_t* const names[(int)UpscaleLibrary::Count] = { L"AMD FSR", L"AMD FSR Frame Generation", L"Intel XeSS", L"NVIDIA DLSS" };
	return names[(int)library];
}

int QuickCut::UpscaleLibraries::GetMegabytes(UpscaleLibrary library)
{
	static const int sizes[(int)UpscaleLibrary::Count] = { 58, 30, 78, 59 };
	return sizes[(int)library];
}

std::wstring QuickCut::UpscaleLibraries::GetLicenseAddress(UpscaleLibrary library)
{
	switch (library)
	{
		case UpscaleLibrary::Xess: return L"https://github.com/intel/xess/blob/v3.0.2/LICENSE.txt";
		case UpscaleLibrary::Dlss: return L"https://github.com/NVIDIA/DLSS/blob/v310.9.16/LICENSE.txt";
		default: return L"https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/license.md";
	}
}

/* The one that came with the program when all files of the library are there. */
std::wstring QuickCut::UpscaleLibraries::GetFolder(UpscaleLibrary library)
{
	std::wstring bundled = GetBundledFolder(L"Upscalers");
	for (const LibraryFile& file : GetFiles())
	{
		if (file.library == library && FileExists(bundled + file.name) == false)
			return GetToolFolder(L"Upscalers");
	}
	return bundled;
}

bool QuickCut::UpscaleLibraries::IsThere(UpscaleLibrary library)
{
	std::wstring folder = GetFolder(library);
	for (const LibraryFile& file : GetFiles())
	{
		if (file.library == library && FileExists(folder + file.name) == false)
			return false;
	}
	return true;
}

HMODULE QuickCut::UpscaleLibraries::Load(UpscaleLibrary library)
{
	std::lock_guard<std::mutex> lock(loadMutex);
	HMODULE module = nullptr;
	std::wstring folder = GetFolder(library);
	for (const LibraryFile& file : GetFiles())
	{
		if (file.library != library)
			continue;

		std::wstring path = folder + file.name;
		auto known = loadedFiles.find(path);
		if (known == loadedFiles.end())
		{
			/* Somebody could have put another file there. */
			if (GetFileChecksum(path) != file.checksum)
				return nullptr;

			/* Those that aren't asked for functions are loaded too, so the loader surely takes these ones. */
			HMODULE loaded = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
			if (loaded == nullptr)
				return nullptr;
			known = loadedFiles.emplace(path, loaded).first;
		}
		if (file.isLoaded)
			module = known->second;
	}
	return module;
}

bool QuickCut::UpscaleLibraries::Download(UpscaleLibrary library, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress, std::wstring& error)
{
	error.clear();
	int count = 0;
	for (const LibraryFile& file : GetFiles())
		count += file.library == library ? 1 : 0;

	int number = 0;
	for (const LibraryFile& file : GetFiles())
	{
		if (file.library != library)
			continue;

		std::wstring path = GetToolFolder(L"Upscalers") + file.name;
		bool isGood = FileExists(path) && GetFileChecksum(path) == file.checksum;
		if (isGood == false)
		{
			std::wstring part = path + L".part";
			bool isDownloaded = DownloadFile(file.address, part, isCanceled, [&](float progress)
			{
				if (onProgress)
					onProgress((number + progress) / count);
			});
			if (isDownloaded && GetFileChecksum(part) == file.checksum)
				isGood = MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
			if (isGood == false)
			{
				DeleteFileW(part.c_str());
				if (isCanceled.load() == false)
					error = isDownloaded ? Tr(L"The downloaded file is damaged. Please try again.") : Tr(L"The download failed. Is the computer online?");
				return false;
			}
		}
		number++;
	}
	return true;
}
