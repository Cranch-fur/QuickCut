#include "Downloads.h"

#include <algorithm>
#include <vector>

#include "Core/Graphics.h"

#include <shlobj.h>
#include <wincrypt.h>
#include <winhttp.h>

#include "Media.h"

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "advapi32.lib")






std::wstring QuickCut::GetToolFolder(const std::wstring& name)
{
	wchar_t folder[MAX_PATH] = {};
	if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, folder)))
		return L"";

	std::wstring path = std::wstring(folder) + L"\\QuickCut\\" + name;
	SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
	return path + L"\\";
}

std::wstring QuickCut::GetBundledFolder(const std::wstring& name)
{
	wchar_t path[1024] = {};
	DWORD length = GetModuleFileNameW(nullptr, path, 1024);
	std::wstring folder(path, length < 1024 ? length : 0);
	size_t separator = folder.find_last_of(L"\\/");
	return separator == std::wstring::npos ? L"" : folder.substr(0, separator + 1) + L"libraries\\" + name + L"\\";
}

std::wstring QuickCut::FindToolFile(const std::wstring& name, const std::wstring& file)
{
	std::wstring bundled = GetBundledFolder(name) + file;
	return FileExists(bundled) ? bundled : GetToolFolder(name) + file;
}

bool QuickCut::FileExists(const std::wstring& path)
{
	return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::string QuickCut::GetFileChecksum(const std::wstring& path)
{
	HCRYPTPROV provider = 0;
	HCRYPTHASH hash = 0;
	std::string text;
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return text;

	if (CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) && CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash))
	{
		std::vector<BYTE> buffer(1 << 16);
		DWORD count = 0;
		while (ReadFile(file, buffer.data(), (DWORD)buffer.size(), &count, nullptr) && count > 0)
			CryptHashData(hash, buffer.data(), count, 0);
		BYTE bytes[32] = {};
		DWORD size = sizeof(bytes);
		if (CryptGetHashParam(hash, HP_HASHVAL, bytes, &size, 0))
		{
			for (BYTE byte : bytes)
			{
				char digits[4] = {};
				snprintf(digits, sizeof(digits), "%02x", byte);
				text += digits;
			}
		}
	}
	if (hash != 0)
		CryptDestroyHash(hash);
	if (provider != 0)
		CryptReleaseContext(provider, 0);
	CloseHandle(file);
	return text;
}

/* Into another name first, so half a file is never taken for a whole one. */
bool QuickCut::DownloadFile(const std::wstring& address, const std::wstring& path, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress)
{
	URL_COMPONENTS parts = {};
	wchar_t host[256] = {};
	wchar_t place[2048] = {};
	parts.dwStructSize = sizeof(parts);
	parts.lpszHostName = host;
	parts.dwHostNameLength = 256;
	parts.lpszUrlPath = place;
	parts.dwUrlPathLength = 2048;
	if (WinHttpCrackUrl(address.c_str(), 0, 0, &parts) == FALSE || parts.nScheme != INTERNET_SCHEME_HTTPS)
		return false;

	std::wstring temporary = path + L".download";
	HINTERNET session = WinHttpOpen(L"QuickCut", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	HINTERNET connection = session != nullptr ? WinHttpConnect(session, host, parts.nPort, 0) : nullptr;
	HINTERNET request = connection != nullptr ? WinHttpOpenRequest(connection, L"GET", place, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
	HANDLE file = INVALID_HANDLE_VALUE;
	bool isDone = false;
	if (request != nullptr && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr))
	{
		DWORD status = 0;
		DWORD size = sizeof(status);
		WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
		DWORD length = 0;
		size = sizeof(length);
		WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &length, &size, WINHTTP_NO_HEADER_INDEX);
		if (status == 200)
			file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

		std::vector<BYTE> buffer(1 << 17);
		unsigned long long sum = 0;
		while (file != INVALID_HANDLE_VALUE && isCanceled.load() == false)
		{
			DWORD count = 0;
			DWORD written = 0;
			if (WinHttpReadData(request, buffer.data(), (DWORD)buffer.size(), &count) == FALSE)
				break;
			if (count == 0)
			{
				isDone = length == 0 || sum == length;
				break;
			}
			if (WriteFile(file, buffer.data(), count, &written, nullptr) == FALSE || written != count)
				break;
			sum += count;
			if (length > 0 && onProgress)
				onProgress((float)((double)sum / length));
		}
	}
	if (file != INVALID_HANDLE_VALUE)
		CloseHandle(file);
	for (HINTERNET handle : { request, connection, session })
	{
		if (handle != nullptr)
			WinHttpCloseHandle(handle);
	}
	if (isDone && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
		return true;

	DeleteFileW(temporary.c_str());
	return false;
}

/* Windows 10 can unpack ZIP files with tar, older versions with PowerShell. */
bool QuickCut::UnpackArchive(const std::wstring& archive, const std::wstring& folder, const std::wstring& entry, const std::atomic<bool>& isCanceled)
{
	wchar_t system[MAX_PATH] = {};
	GetSystemDirectoryW(system, MAX_PATH);
	std::wstring place = folder.substr(0, folder.size() - 1);
	std::wstring tar = std::wstring(system) + L"\\tar.exe";
	if (FileExists(tar) && RunHiddenProcess(L"\"" + tar + L"\" -xf \"" + archive + L"\" -C \"" + place + L"\"" + (entry.empty() ? L"" : L" \"" + entry + L"\""), isCanceled, nullptr))
		return true;

	std::wstring shell = std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
	return RunHiddenProcess(L"\"" + shell + L"\" -NoProfile -Command \"Expand-Archive -LiteralPath '" + archive + L"' -DestinationPath '" + place + L"' -Force\"", isCanceled, nullptr);
}

bool QuickCut::DownloadText(const std::wstring& address, std::string& text, size_t longest)
{
	static std::atomic<int> count{ 0 };
	static const std::atomic<bool> isCanceled{ false };
	std::wstring path = GetToolFolder(L"Temporary") + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(count++) + L".txt";
	text.clear();
	if (DownloadFile(address, path, isCanceled, nullptr) == false)
		return false;

	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file != INVALID_HANDLE_VALUE)
	{
		DWORD read = 0;
		text.resize(longest);
		ReadFile(file, text.data(), (DWORD)longest, &read, nullptr);
		text.resize(read);
		CloseHandle(file);
	}
	DeleteFileW(path.c_str());
	return text.empty() == false;
}
