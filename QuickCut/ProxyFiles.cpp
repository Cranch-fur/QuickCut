#include "ProxyFiles.h"

#include <algorithm>
#include <cmath>

#include <shlobj.h>

#include "Settings.h"






QuickCut::ProxyFiles::~ProxyFiles()
{
	isStopped = true;
	signal.notify_all();
	if (worker.joinable())
		worker.join();
}

QuickCut::ProxyMode QuickCut::ProxyFiles::GetMode()
{
	return (ProxyMode)std::max(0, std::min(2, Settings::GetNumber(L"ProxyMode", 0)));
}

void QuickCut::ProxyFiles::SetMode(ProxyMode mode)
{
	Settings::SetNumber(L"ProxyMode", (int)mode);
}

/* A picture with more points than Full HD, a codec that takes long, or very many pictures a second. */
bool QuickCut::ProxyFiles::IsWanted(const MediaInfo& info)
{
	ProxyMode mode = GetMode();
	if (mode == ProxyMode::Never || info.mediaType != MediaType::Video || info.hasAlpha || info.width <= 0)
		return false;
	if (mode == ProxyMode::Always)
		return info.width > 960 || info.height > 960;

	long long points = (long long)info.width * info.height;
	bool isHard = info.codecName == L"hevc" || info.codecName == L"av1" || info.codecName == L"vp9" || info.codecName == L"prores" || info.bitDepth > 8;
	return points > 1920ll * 1200 || (points > 1280ll * 800 && (isHard || info.frameRate > 61.0));
}

std::wstring QuickCut::ProxyFiles::GetFolder()
{
	wchar_t folder[MAX_PATH] = {};
	if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, folder)))
		return L"";
	return std::wstring(folder) + L"\\QuickCut\\Proxies\\";
}

/* A changed file gets another name, so an old copy is never shown for it. */
std::wstring QuickCut::ProxyFiles::GetPath(const MediaInfo& info)
{
	WIN32_FILE_ATTRIBUTE_DATA data = {};
	GetFileAttributesExW(info.path.c_str(), GetFileExInfoStandard, &data);
	std::wstring text = info.path + L"|" + std::to_wstring(data.nFileSizeHigh) + L"|" + std::to_wstring(data.nFileSizeLow) + L"|" + std::to_wstring(data.ftLastWriteTime.dwHighDateTime) + L"|" + std::to_wstring(data.ftLastWriteTime.dwLowDateTime);
	unsigned long long hash = 1469598103934665603ull;
	for (wchar_t character : text)
		hash = (hash ^ (unsigned long long)character) * 1099511628211ull;
	wchar_t name[32] = {};
	swprintf(name, 32, L"%016llx.mp4", hash);
	return GetFolder() + name;
}

long long QuickCut::ProxyFiles::GetSize(int& count)
{
	count = 0;
	long long size = 0;
	WIN32_FIND_DATAW found = {};
	HANDLE search = FindFirstFileW((GetFolder() + L"*.mp4").c_str(), &found);
	if (search == INVALID_HANDLE_VALUE)
		return 0;

	do
	{
		count++;
		size += ((long long)found.nFileSizeHigh << 32) + found.nFileSizeLow;
	}
	while (FindNextFileW(search, &found));
	FindClose(search);
	return size;
}

void QuickCut::ProxyFiles::DeleteAll()
{
	WIN32_FIND_DATAW found = {};
	std::wstring folder = GetFolder();
	HANDLE search = FindFirstFileW((folder + L"*.mp4").c_str(), &found);
	if (folder.empty() || search == INVALID_HANDLE_VALUE)
		return;

	do
		DeleteFileW((folder + found.cFileName).c_str());
	while (FindNextFileW(search, &found));
	FindClose(search);
}

void QuickCut::ProxyFiles::Prepare(MediaAsset& asset)
{
	if (asset.proxy != nullptr || IsWanted(asset.info) == false)
		return;

	asset.proxy = std::make_shared<MediaProxy>();
	{
		std::lock_guard<std::mutex> lock(mutex);
		tasks.push_back({ asset.info, asset.proxy });
	}
	if (worker.joinable() == false)
		worker = std::thread([this]() { Run(); });
	signal.notify_all();
}

int QuickCut::ProxyFiles::GetWaitingCount()
{
	std::lock_guard<std::mutex> lock(mutex);
	return (int)tasks.size() + (isWorking ? 1 : 0);
}

void QuickCut::ProxyFiles::Run()
{
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	while (isStopped == false)
	{
		Task task;
		{
			std::unique_lock<std::mutex> lock(mutex);
			signal.wait(lock, [this]() { return isStopped || tasks.empty() == false; });
			if (isStopped)
				return;
			task = tasks.front();
			tasks.pop_front();
			isWorking = true;
		}

		/* Nobody waits for the copy of a file that isn't used anymore. */
		std::wstring path = GetPath(task.info);
		if (task.proxy.use_count() > 1 && (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES || Create(task)))
		{
			std::wstring error;
			if (ProbeMediaFile(path, task.proxy->info, &error))
				task.proxy->isReady = true;
		}
		isWorking = false;
	}
}

/* Every tenth picture stands alone, so going to any moment is fast. */
bool QuickCut::ProxyFiles::Create(const Task& task) const
{
	std::wstring folder = GetFolder();
	if (folder.empty())
		return false;
	SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);

	/* A copy needs some room, the disk shouldn't be filled for it. */
	ULARGE_INTEGER room = {};
	if (GetDiskFreeSpaceExW(folder.c_str(), &room, nullptr, nullptr) && room.QuadPart < 2ull * 1024 * 1024 * 1024)
		return false;

	int width = 0;
	int height = 0;
	GetFittedSize(task.info, 1280, 1280, width, height);
	if (std::min(width, height) > 720)
	{
		double scale = 720.0 / std::min(width, height);
		width = (int)(width * scale);
		height = (int)(height * scale);
	}
	std::wstring path = GetPath(task.info);
	std::wstring part = path + L".part";
	std::wstring command = L"\"" + GetFfmpegPath() + L"\" -hide_banner -loglevel error -nostdin -y -progress pipe:1 -i \"" + task.info.path + L"\" -map 0:v:0 -an -sn -dn -vf \"" + BuildPlainVideoFilter(task.info, width & ~1, height & ~1) + L",scale=out_color_matrix=bt709:out_range=tv,format=yuv420p,setsar=1\" -fps_mode passthrough -c:v libx264 -preset veryfast -tune fastdecode -crf 24 -g 10 -bf 0 -colorspace bt709 -color_primaries bt709 -color_trc bt709 -movflags +faststart -f mp4 \"" + part + L"\"";
	double seconds = std::max(0.1, task.info.durationSeconds);
	std::string text;
	bool isDone = RunHiddenProcess(command, isStopped, [&](const std::string& output)
	{
		text += output;
		size_t place = text.rfind("out_time_us=");
		if (place != std::string::npos && text.find('\n', place) != std::string::npos)
			task.proxy->progress = (float)std::max(0.0, std::min(1.0, std::atof(text.c_str() + place + 12) / 1000000.0 / seconds));
		if (text.size() > 8192)
			text.erase(0, text.size() - 1024);
	});
	if (isDone == false || isStopped || MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) == FALSE)
	{
		DeleteFileW(part.c_str());
		return false;
	}
	return true;
}
