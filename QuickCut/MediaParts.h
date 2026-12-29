#pragma once
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Media.h"






/* Only for the files about media, everyone else takes Media.h. */
namespace QuickCut::MediaParts
{
	std::wstring Utf8ToWide(const std::string& text);

	std::wstring ToLower(std::wstring text);

	std::wstring TrimText(const std::wstring& text, size_t maximumLength = 260);

	std::wstring GetRateText(double rate);

	bool FileExists(const std::wstring& path);

	std::wstring FileNameOf(const std::wstring& path);

	std::wstring ExtensionOf(const std::wstring& path);

	std::wstring QuoteArgument(const std::wstring& argument);

	struct ProcessOutput
	{
		bool started = false;
		bool timedOut = false;
		bool cancelled = false;
		DWORD exitCode = 0;
		std::string standardOutput;
		std::string standardError;
	};

	/* Runs a console process without showing a window, captures stdout and stderr and waits up to timeoutMs. */
	ProcessOutput RunProcess(const std::wstring& commandLine, DWORD timeoutMs);

	struct MediaBackend
	{
		std::wstring ffmpeg;
		std::wstring ffprobe;
	};

	MediaBackend LocateMediaBackend();

	/* Returns the FFmpeg -hwaccel token for a video that benefits from hardware decoding, or an empty string. */
	std::wstring ChooseHardwareDecodeMethod(const MediaInfo& info);

	std::wstring FormatNumber(double value, const wchar_t* format);

	template<size_t N>
	bool ExtensionMatches(const std::wstring& extension, const wchar_t* const (&extensions)[N])
	{
		for (const wchar_t* candidate : extensions)
		{
			if (extension == candidate)
				return true;
		}

		return false;
	}

	std::wstring FormatSampleRate(int sampleRate);

	std::wstring FormatChannels(int channels);

	void FitMediaFrameSize(const MediaInfo& info, int maxWidth, int maxHeight, int& outWidth, int& outHeight);

	bool NeedsColorManagedConversion(const MediaInfo& info);

	/*
		Builds the FFmpeg video filter. colorManaged selects the zscale colour pipeline: HDR10/HLG are tone mapped to
		Rec. 709 SDR, Rec. 2020 SDR / Display P3 / sRGB are converted to Rec. 709 primaries; Rec. 709 and Rec. 601 use
		the regular swscale path. If zscale is missing or fails, the caller retries with colorManaged = false.
	*/
	/* FFmpeg takes the colors of videos that don't name their matrix for those of old television, large ones are nearly always BT.709. */
	std::wstring GetInputMatrixOption(const MediaInfo& info);

	std::wstring BuildVideoFilter(const MediaInfo& info, int width, int height, double framesPerSecond, bool colorManaged);

	double ClampSeekTime(const MediaInfo& info, double seconds);

	/* Resolves the GDI+ PNG encoder CLSID once for frame export. */
	bool GetPngEncoderClsid(CLSID& clsid);

	long long GetSizeOfFile(const std::wstring& path);

	/*
		Transport streams of cameras and raw streams have no list of their key frames. FFmpeg would start at the next one behind the wanted moment and the pictures
		before it would be missing. So reading starts earlier, and a filter that has to come first takes away what's too much.
	*/
	double GetSeekLead(const std::wstring& path, double seconds);

	/* At the start nothing is said about it, raw streams can't even be asked for that. */
	std::wstring GetSeekOption(double seconds);

	std::wstring GetLeadFilter(double lead);

	/* No graphics card QuickCut knows writes these. */
	bool IsSoftwareOnly(MediaVideoExportCodec codec);

	std::wstring CreateMediaTempPath(const wchar_t* extension);

	/* The filter of a clip's look, to be written behind other filters. */
	std::wstring BuildLookSuffix(const ClipLook* look, int width, int height);

	/* What repairs a picture before anything else happens to it. */
	std::wstring BuildRepairPrefix(const ClipSettings* settings, bool isStream);

	/* In a slowed down video new frames are made between the others. Going through every pixel for the optical flow is too much for the player, it blends them instead. */
	std::wstring BuildSlowMotionFilter(const ClipSettings* settings, double frameRate, bool isPlayer);

	/* A hundred peaks for every second, so every syllable can be seen. Only after two hours they get coarser. */
	int GetWaveformSize(const MediaInfo& info);
	std::wstring FormatExportSeconds(double seconds);
}
