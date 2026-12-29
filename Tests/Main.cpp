#include "Tests.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>

#include "Core/Graphics.h"





namespace QuickCut::Tests
{
	static int checkCount = 0;
	static int failedCount = 0;

	static void Run(const char* name, void (*test)())
	{
		int before = failedCount;
		ULONGLONG start = GetTickCount64();
		std::printf("%s\n", name);
		test();
		std::printf("    %s, %.1f s\n", failedCount == before ? "good" : "NOT GOOD", (GetTickCount64() - start) / 1000.0);
	}

	static void CleanUp()
	{
		WIN32_FIND_DATAW found = {};
		std::wstring folder = GetFolder();
		HANDLE search = FindFirstFileW((folder + L"*").c_str(), &found);
		if (search == INVALID_HANDLE_VALUE)
			return;

		do
		{
			if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
				DeleteFileW((folder + found.cFileName).c_str());
		}
		while (FindNextFileW(search, &found));
		FindClose(search);
		RemoveDirectoryW(folder.substr(0, folder.size() - 1).c_str());
	}
}




void QuickCut::Tests::Check(bool isGood, const std::string& name, double value)
{
	checkCount++;
	if (isGood)
		return;

	failedCount++;
	std::printf("    FAILED: %s (%g)\n", name.c_str(), value);
}

bool QuickCut::Tests::IsClose(double value, double expected, double tolerance)
{
	return std::fabs(value - expected) <= tolerance;
}

std::wstring QuickCut::Tests::GetFolder()
{
	static const std::wstring folder = []()
	{
		wchar_t temporary[MAX_PATH] = {};
		GetTempPathW(MAX_PATH, temporary);
		std::wstring path = std::wstring(temporary) + L"QuickCut tests " + std::to_wstring(GetCurrentProcessId());
		CreateDirectoryW(path.c_str(), nullptr);
		return path + L"\\";
	}();
	return folder;
}

std::shared_ptr<QuickCut::MediaAsset> QuickCut::Tests::MakeMedia(const std::wstring& name, const std::wstring& arguments)
{
	std::atomic<bool> isCanceled{ false };
	std::wstring path = GetFolder() + name;
	std::shared_ptr<MediaAsset> asset = std::make_shared<MediaAsset>();
	bool isMade = RunHiddenProcess(L"\"" + GetFfmpegPath() + L"\" -hide_banner -loglevel error -nostdin -y " + arguments + L" \"" + path + L"\"", isCanceled, nullptr);
	Check(isMade && ImportMediaAsset(path, *asset), "a file for the tests was made");
	return asset;
}

std::shared_ptr<QuickCut::MediaAsset> QuickCut::Tests::GetVideo()
{
	static const std::shared_ptr<MediaAsset> video = MakeMedia(L"video.mp4", L"-f lavfi -i testsrc2=s=640x360:r=25:d=10 -f lavfi -i sine=f=440:d=10 -c:v libx264 -preset veryfast -pix_fmt yuv420p -c:a aac");
	return video;
}

std::shared_ptr<QuickCut::MediaAsset> QuickCut::Tests::GetTalk()
{
	static const std::shared_ptr<MediaAsset> talk = MakeMedia(L"talk.mp4", L"-f lavfi -i testsrc=s=320x180:r=25:d=8 -f lavfi -i \"aevalsrc=0.4*sin(2*PI*300*t)*(between(t\\,1\\,2)+between(t\\,3.5\\,5)+between(t\\,5.2\\,6)):d=8\" -c:v libx264 -preset veryfast -pix_fmt yuv420p -c:a aac");
	return talk;
}

QuickCut::EditorTimelineClip QuickCut::Tests::MakeClip(int id, const std::shared_ptr<MediaAsset>& asset, double start, double sourceStart, double seconds)
{
	EditorTimelineClip clip;
	clip.id = id;
	clip.asset = asset;
	clip.startSeconds = start;
	clip.sourceStart = sourceStart;
	clip.durationSeconds = seconds;
	clip.sourceSeconds = seconds;
	return clip;
}

double QuickCut::Tests::GetDifference(const std::vector<BYTE>& first, const std::vector<BYTE>& second)
{
	if (first.size() != second.size() || first.empty())
		return 255.0;

	double sum = 0.0;
	for (size_t i = 0; i < first.size(); i++)
		sum += i % 4 == 3 ? 0.0 : std::abs(first[i] - second[i]);
	return sum / (first.size() * 0.75);
}




int wmain()
{
	using namespace QuickCut::Tests;

	std::setvbuf(stdout, nullptr, _IONBF, 0);
	Gdiplus::GdiplusStartupInput input;
	ULONG_PTR token = 0;
	Gdiplus::GdiplusStartup(&token, &input, nullptr);
	if (QuickCut::IsMediaBackendAvailable() == false)
	{
		std::printf("FFmpeg wasn't found. Copy the ffmpeg folder of QuickCut beside this program.\n");
		return 1;
	}

	Run("Timeline", TestTimeline);
	Run("Pictures", TestPictures);
	Run("Sounds", TestSounds);
	Run("Projects", TestProjects);
	Run("Exports", TestExports);
	Run("Tools", TestTools);
	CleanUp();
	std::printf("\n%d checks, %d failed\n", checkCount, failedCount);
	std::fflush(stdout);

	/* Threads of the libraries may still be waiting for something, nobody is interested in that. */
	TerminateProcess(GetCurrentProcess(), (UINT)failedCount);
	return failedCount;
}
