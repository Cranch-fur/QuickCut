#include "CrashReport.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <mutex>

#include <dbghelp.h>
#include <shlobj.h>

#include "Media.h"
#include "Settings.h"
#include "Updates.h"






namespace QuickCut
{
	using WriteDumpFunction = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);

	/* Everything is prepared before something goes wrong, afterwards there may be no memory left to ask for. */
	static const int actionCount = 24;
	static wchar_t actions[actionCount][96] = {};
	static int nextAction = 0;
	static std::mutex actionMutex;
	static wchar_t reportFolder[MAX_PATH] = {};
	static wchar_t systemText[160] = {};
	static WriteDumpFunction writeDump = nullptr;
	static volatile LONG isWritten = 0;

	static void WriteLine(HANDLE file, const wchar_t* text)
	{
		static char bytes[2048];
		int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, bytes, (int)sizeof(bytes) - 2, nullptr, nullptr);
		if (length <= 0)
			return;

		bytes[length - 1] = '\r';
		bytes[length] = '\n';
		DWORD written = 0;
		WriteFile(file, bytes, (DWORD)length + 1, &written, nullptr);
	}

	/* The file and the place in it, that's enough to find the line of the code. */
	static void DescribeAddress(const void* address, wchar_t* text, int size)
	{
		HMODULE module = nullptr;
		wchar_t path[MAX_PATH] = L"?";
		if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)address, &module))
			GetModuleFileNameW(module, path, MAX_PATH);
		const wchar_t* name = wcsrchr(path, L'\\');
		swprintf(text, (size_t)size, L"  %ls + 0x%llX", name != nullptr ? name + 1 : path, (unsigned long long)((const BYTE*)address - (const BYTE*)module));
	}
}




std::wstring QuickCut::CrashReport::GetFolder()
{
	wchar_t folder[MAX_PATH] = {};
	if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, folder)))
		return L"";
	return std::wstring(folder) + L"\\QuickCut\\Crashes\\";
}

void QuickCut::CrashReport::Install()
{
	std::wstring folder = GetFolder();
	if (folder.empty() || folder.size() >= MAX_PATH - 40)
		return;

	SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
	wcscpy_s(reportFolder, folder.c_str());

	/* The version of Windows as it is, not as the manifest wants it to be. */
	OSVERSIONINFOW version = {};
	version.dwOSVersionInfoSize = sizeof(version);
	HMODULE system = GetModuleHandleW(L"ntdll.dll");
	auto getVersion = system != nullptr ? (LONG(WINAPI*)(OSVERSIONINFOW*))(void*)GetProcAddress(system, "RtlGetVersion") : nullptr;
	if (getVersion != nullptr)
		getVersion(&version);
	MEMORYSTATUSEX memory = {};
	memory.dwLength = sizeof(memory);
	GlobalMemoryStatusEx(&memory);
	swprintf(systemText, 160, L"QuickCut %ls, Windows %lu.%lu.%lu, %d bit, %llu MB of memory", programVersion, version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber, (int)sizeof(void*) * 8, (unsigned long long)(memory.ullTotalPhys / 1024 / 1024));

	HMODULE helper = LoadLibraryW(L"dbghelp.dll");
	if (helper != nullptr)
		writeDump = (WriteDumpFunction)(void*)GetProcAddress(helper, "MiniDumpWriteDump");
	SetUnhandledExceptionFilter(&CrashReport::OnException);
	std::set_terminate(&CrashReport::OnTerminate);
}

void QuickCut::CrashReport::NoteAction(const std::wstring& action)
{
	SYSTEMTIME now = {};
	GetLocalTime(&now);
	std::lock_guard<std::mutex> lock(actionMutex);
	swprintf(actions[nextAction], 96, L"  %02d:%02d:%02d %.70ls", now.wHour, now.wMinute, now.wSecond, action.c_str());
	nextAction = (nextAction + 1) % actionCount;
}

LONG WINAPI QuickCut::CrashReport::OnException(EXCEPTION_POINTERS* exception)
{
	Write(exception, L"");
	return EXCEPTION_EXECUTE_HANDLER;
}

void QuickCut::CrashReport::OnTerminate()
{
	static wchar_t reason[300] = L"The program ended itself";
	try
	{
		std::exception_ptr current = std::current_exception();
		if (current != nullptr)
			std::rethrow_exception(current);
	}
	catch (const std::exception& error)
	{
		swprintf(reason, 300, L"An error nobody took care of: %.200hs", error.what());
	}
	catch (...)
	{
	}
	Write(nullptr, reason);
	TerminateProcess(GetCurrentProcess(), 3);
}

void QuickCut::CrashReport::Write(EXCEPTION_POINTERS* exception, const wchar_t* reason)
{
	if (InterlockedExchange(&isWritten, 1) != 0)
		return;

	SYSTEMTIME now = {};
	GetLocalTime(&now);
	static wchar_t name[MAX_PATH];
	static wchar_t line[400];
	swprintf(name, MAX_PATH, L"%ls%04d-%02d-%02d %02d-%02d-%02d", reportFolder, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
	size_t length = wcslen(name);
	wcscpy_s(name + length, MAX_PATH - length, L".txt");
	HANDLE file = CreateFileW(name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file != INVALID_HANDLE_VALUE)
	{
		WriteLine(file, systemText);
		if (exception != nullptr)
		{
			const EXCEPTION_RECORD& record = *exception->ExceptionRecord;
			swprintf(line, 400, L"Error 0x%08lX", record.ExceptionCode);
			WriteLine(file, line);
			if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2)
			{
				swprintf(line, 400, L"%ls at 0x%llX", record.ExceptionInformation[0] == 0 ? L"Reading" : L"Writing", (unsigned long long)record.ExceptionInformation[1]);
				WriteLine(file, line);
			}
			WriteLine(file, L"");
			WriteLine(file, L"Where:");
			DescribeAddress(record.ExceptionAddress, line, 400);
			WriteLine(file, line);
		}
		else
			WriteLine(file, reason);

		void* frames[48] = {};
		USHORT count = CaptureStackBackTrace(0, 48, frames, nullptr);
		WriteLine(file, L"");
		WriteLine(file, L"Calls:");
		for (USHORT i = 0; i < count; i++)
		{
			DescribeAddress(frames[i], line, 400);
			WriteLine(file, line);
		}

		/* The lock isn't taken, its owner may be the thread that broke down. */
		WriteLine(file, L"");
		WriteLine(file, L"Before that:");
		for (int i = 0; i < actionCount; i++)
		{
			const wchar_t* action = actions[(nextAction + i) % actionCount];
			if (action[0] != 0)
				WriteLine(file, action);
		}
		CloseHandle(file);
	}

	/* For the debugger of Visual Studio. */
	wcscpy_s(name + length, MAX_PATH - length, L".dmp");
	HANDLE dump = writeDump != nullptr ? CreateFileW(name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) : INVALID_HANDLE_VALUE;
	if (dump == INVALID_HANDLE_VALUE)
		return;

	MINIDUMP_EXCEPTION_INFORMATION information = {};
	information.ThreadId = GetCurrentThreadId();
	information.ExceptionPointers = exception;
	writeDump(GetCurrentProcess(), GetCurrentProcessId(), dump, (MINIDUMP_TYPE)(MiniDumpNormal | MiniDumpWithThreadInfo), exception != nullptr ? &information : nullptr, nullptr, nullptr);
	CloseHandle(dump);
}

/* Reports are kept for a while, the oldest of many are deleted. */
std::vector<std::wstring> QuickCut::CrashReport::TakeNewReports()
{
	std::vector<std::wstring> names;
	std::wstring folder = GetFolder();
	WIN32_FIND_DATAW found = {};
	HANDLE search = FindFirstFileW((folder + L"*.txt").c_str(), &found);
	if (search != INVALID_HANDLE_VALUE)
	{
		do
			names.push_back(found.cFileName);
		while (FindNextFileW(search, &found));
		FindClose(search);
	}
	std::sort(names.begin(), names.end());
	for (; names.size() > 10; names.erase(names.begin()))
	{
		DeleteFileW((folder + names.front()).c_str());
		DeleteFileW((folder + names.front().substr(0, names.front().size() - 4) + L".dmp").c_str());
	}

	std::wstring seen = Settings::GetText(L"seenCrash");
	std::vector<std::wstring> reports;
	for (const std::wstring& name : names)
	{
		if (name > seen)
			reports.push_back(folder + name);
	}
	if (reports.empty() == false)
		Settings::SetText(L"seenCrash", names.back());
	return reports;
}
