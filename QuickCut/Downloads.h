#pragma once
#include <atomic>
#include <functional>
#include <string>






/*
	Programs and models that aren't a part of the program because of their size, such as the speech recognition.
	They're downloaded once after the user has agreed, always from the same places, and are checked before they're used.
*/
namespace QuickCut
{
	/* A folder in the local application data with a separator at the end. It's made when it isn't there. */
	std::wstring GetToolFolder(const std::wstring& name);

	/* The files that came with the program lie in "libraries\name\" beside it. The folder doesn't have to exist. */
	std::wstring GetBundledFolder(const std::wstring& name);

	/* The file that came with the program, otherwise the place it's downloaded to. */
	std::wstring FindToolFile(const std::wstring& name, const std::wstring& file);

	bool FileExists(const std::wstring& path);
	std::string GetFileChecksum(const std::wstring& path); // SHA-256 in lowercase letters, nothing when the file can't be read.

	/* Only from https addresses. */
	bool DownloadFile(const std::wstring& address, const std::wstring& path, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress);

	/* A ZIP file, or a single file of it when the computer can do that. */
	bool UnpackArchive(const std::wstring& archive, const std::wstring& folder, const std::wstring& entry, const std::atomic<bool>& isCanceled);

	/* The first answer of an address as text, at most as many bytes. */
	bool DownloadText(const std::wstring& address, std::string& text, size_t longest = 65536);
}
