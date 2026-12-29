#include "Editor.h"
#include "EditorParts.h"

#include <algorithm>






/* What several files of the editor use. */
namespace QuickCut
{
	using namespace LightWinUI3;
	using namespace EditorParts;

	static std::wstring GetEditorExecutableDirectory()
	{
		wchar_t path[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, path, MAX_PATH);
		std::wstring directory = path;
		size_t separator = directory.find_last_of(L"\\/");
		return separator == std::wstring::npos ? L"" : directory.substr(0, separator + 1);
	}

	/* Converts "MM:SS" or "HH:MM:SS" into seconds; an empty or malformed value gives zero. */
	static float ParseDurationSeconds(const std::wstring& text)
	{
		int parts[3] = { 0, 0, 0 };
		int count = 0;
		int current = 0;
		for (wchar_t ch : text)
		{
			if (ch >= L'0' && ch <= L'9')
				current = current * 10 + (ch - L'0');
			else if (ch == L':' && count < 2)
			{
				parts[count++] = current;
				current = 0;
			}
		}

		if (count < 1)
			return 0.0f;

		parts[count] = current;
		float seconds = 0.0f;
		for (int i = 0; i <= count; i++)
			seconds = seconds * 60.0f + (float)parts[i];

		return seconds;
	}

	static const wchar_t* const kExportCodecTitles[3] = { L"H.264 (AVC)", L"HEVC (H.265)", L"AV1" };
	static const wchar_t* const kExportQualityTitles[3] = { L"High · 1080p", L"Medium · 720p", L"Low · 480p" };

	/* What a file with the sound of the request would need. */
	static double GetExportAudioKbps(const EditorExportRequest& request)
	{
		if (request.audioEnabled == false)
			return 0.0;
		if (request.audioFormatIndex == (int)MediaExportAudio::Wav)
			return 1536.0;
		if (request.audioFormatIndex == (int)MediaExportAudio::Flac)
			return 850.0;
		return kExportAudioBitrateValues[std::max(0, std::min(3, request.audioBitrateIndex))];
	}
}




namespace QuickCut::EditorParts
{
	using namespace LightWinUI3;

	std::wstring SanitizeExportBaseName(const std::wstring& name)
	{
		std::wstring result = name;
		for (wchar_t& character : result)
		{
			if (character == L'<' || character == L'>' || character == L':' || character == L'"' || character == L'/' || character == L'\\' || character == L'|' || character == L'?' || character == L'*' || character < 32)
				character = L'_';
		}
		size_t first = result.find_first_not_of(L" \t\r\n.");
		if (first == std::wstring::npos)
			return L"QuickCut";
		return result;
	}

	void ComputeExportDimensions(double aspect, int shortSide, int& width, int& height)
	{
		aspect = std::max(0.2, std::min(5.0, aspect));
		if (aspect >= 1.0)
		{
			height = shortSide;
			width = (int)std::lround((double)shortSide * aspect);
		}
		else
		{
			width = shortSide;
			height = (int)std::lround((double)shortSide / aspect);
		}
		width = std::max(2, width) & ~1;
		height = std::max(2, height) & ~1;
	}

	std::wstring GetDefaultExportDirectory()
	{
		wchar_t path[MAX_PATH] = {};
		if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_MYVIDEO, nullptr, 0, path)) && path[0] != L'\0')
			return std::wstring(path) + L"\\QuickCut";
		if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, path)) && path[0] != L'\0')
			return std::wstring(path) + L"\\QuickCut";
		if (GetTempPathW(MAX_PATH, path) > 0)
			return std::wstring(path) + L"QuickCut";
		return L".";
	}

	std::wstring EnsureTrailingSeparator(const std::wstring& path)
	{
		if (path.empty())
			return L"";
		if (path.back() == L'\\' || path.back() == L'/')
			return path;
		return path + L"\\";
	}

	int GetExportVideoBitrateKbps(const EditorExportRequest& request, int width, int height)
	{
		if (request.videoEnabled == false)
			return 0;
		if (request.codec == MediaVideoExportCodec::ProRes)
		{
			/* Of ProRes 422 HQ for a video with 30 pictures a second, the lower ones need less. */
			static const double parts[3] = { 0.46, 0.67, 1.0 };
			return (int)std::lround(220000.0 * width * height / (1920.0 * 1080.0) * kExportFrameRateValues[request.frameRateIndex] / 30.0 * parts[std::max(0, std::min(2, request.bitrateMode))]);
		}
		if (request.bitrateMode == 3)
		{
			int low = std::max(100, std::min(500000, request.customBitrateKbps));
			int high = std::max(0, std::min(500000, request.customBitrateMaxKbps));
			return request.customRateControl == 1 && high > low ? (low + high) / 2 : low;
		}
		if (request.bitrateMode == 4)
		{
			/* A few percent stay free for what isn't picture or sound. */
			double kbps = request.wantedMegabytes * 8.0 * 1024.0 * 1024.0 / 1000.0 / std::max(0.1, request.durationSeconds) * 0.96 - GetExportAudioKbps(request);
			return (int)std::max(100.0, std::min(100000.0, kbps));
		}
		return GetMediaExportTargetBitrateKbps(request.codec, width, height, kExportFrameRateValues[std::max(0, std::min(kExportFrameRateCount - 1, request.frameRateIndex))], request.bitrateMode);
	}

	double EstimateExportSizeMB(const EditorExportRequest& request, double aspect, double durationSeconds)
	{
		if (durationSeconds <= 0.0)
			return 0.0;
		double totalMegabytes = 0.0;
		int width = 0;
		int height = 0;
		if (request.videoEnabled)
		{
			int index = std::max(0, std::min(5, request.resolutionIndex));
			ComputeExportDimensions(aspect, kExportResolutionSides[index], width, height);
			int videoKbps = GetExportVideoBitrateKbps(request, width, height);
			totalMegabytes += (videoKbps + GetExportAudioKbps(request)) * 1000.0 * durationSeconds / 8.0 / (1024.0 * 1024.0);
		}
		if (request.IsOnlySound())
			totalMegabytes += GetExportAudioKbps(request) * 1000.0 * durationSeconds / 8.0 / (1024.0 * 1024.0);
		if (request.gifEnabled)
		{
			int index = std::max(0, std::min(3, request.gifResolutionIndex));
			ComputeExportDimensions(aspect, kExportGifResolutionSides[index], width, height);
			double fps = (double)kExportGifFpsValues[std::max(0, std::min(5, request.gifFrameRateIndex))];
			totalMegabytes += (double)width * (double)height * fps * durationSeconds * 0.02 / (1024.0 * 1024.0);
		}
		if (request.apngEnabled)
		{
			int index = std::max(0, std::min(4, request.apngResolutionIndex));
			ComputeExportDimensions(aspect, kExportApngResolutionSides[index], width, height);
			double fps = (double)kExportGifFpsValues[std::max(0, std::min(5, request.apngFrameRateIndex))];
			totalMegabytes += (double)width * (double)height * fps * durationSeconds * 0.10 / (1024.0 * 1024.0);
		}
		return totalMegabytes;
	}

	std::vector<std::wstring> GetExportFiles(const EditorExportRequest& request)
	{
		std::wstring base = EnsureTrailingSeparator(request.directory) + SanitizeExportBaseName(request.name);
		std::vector<std::wstring> files;
		if (request.videoEnabled)
			files.push_back(base + GetMediaExportExtension((MediaExportContainer)request.formatIndex));
		if (request.IsOnlySound())
			files.push_back(base + GetMediaExportExtension((MediaExportAudio)request.audioFormatIndex));
		if (request.gifEnabled)
			files.push_back(base + L".gif");
		if (request.apngEnabled)
			files.push_back(base + L".apng");
		if (request.videoEnabled && request.subtitlesIndex > 0)
			files.push_back(base + L".srt");
		return files;
	}

	std::wstring FindAvailableExportName(const EditorExportRequest& request, const std::vector<std::wstring>& reservedFiles)
	{
		std::wstring base = SanitizeExportBaseName(request.name);
		auto isReserved = [&reservedFiles](const std::wstring& file)
		{
			for (const std::wstring& reserved : reservedFiles)
			{
				if (_wcsicmp(file.c_str(), reserved.c_str()) == 0)
					return true;
			}
			return false;
		};
		for (int number = 1; ; number++)
		{
			std::wstring candidate = number == 1 ? base : base + L" (" + std::to_wstring(number) + L")";
			EditorExportRequest probe = request;
			probe.name = candidate;
			bool isTaken = false;
			for (const std::wstring& file : GetExportFiles(probe))
			{
				if (GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES || isReserved(file))
				{
					isTaken = true;
					break;
				}
			}
			if (isTaken == false)
				return candidate;
		}
	}

	static void GetPreviewBaseSize(float viewportWidth, float viewportHeight, float aspect, float& width, float& height)
	{
		viewportWidth = std::max(1.0f, viewportWidth);
		viewportHeight = std::max(1.0f, viewportHeight);
		aspect = std::max(0.05f, aspect);
		if (viewportWidth / viewportHeight > aspect)
		{
			height = viewportHeight;
			width = viewportHeight * aspect;
		}
		else
		{
			width = viewportWidth;
			height = viewportWidth / aspect;
		}
	}

	Rect GetPreviewCanvasRect(float viewportWidth, float viewportHeight, float aspect, float zoom, float panX, float panY)
	{
		float baseWidth = 0.0f;
		float baseHeight = 0.0f;
		GetPreviewBaseSize(viewportWidth, viewportHeight, aspect, baseWidth, baseHeight);
		zoom = std::max(0.01f, zoom);
		float width = baseWidth * zoom;
		float height = baseHeight * zoom;
		return Rect((viewportWidth - width) * 0.5f + panX, (viewportHeight - height) * 0.5f + panY, width, height);
	}

	void ClampPreviewPan(float viewportWidth, float viewportHeight, float aspect, float zoom, float& panX, float& panY)
	{
		float baseWidth = 0.0f;
		float baseHeight = 0.0f;
		GetPreviewBaseSize(viewportWidth, viewportHeight, aspect, baseWidth, baseHeight);
		zoom = std::max(0.01f, zoom);
		float width = baseWidth * zoom;
		float height = baseHeight * zoom;
		panX = width <= viewportWidth + 0.001f ? 0.0f : std::max((viewportWidth - width) * 0.5f, std::min((width - viewportWidth) * 0.5f, panX));
		panY = height <= viewportHeight + 0.001f ? 0.0f : std::max((viewportHeight - height) * 0.5f, std::min((height - viewportHeight) * 0.5f, panY));
	}

	Rect GetPreviewVisiblePart(float viewportWidth, float viewportHeight, float aspect, float zoom, float panX, float panY)
	{
		Rect canvas = GetPreviewCanvasRect(viewportWidth, viewportHeight, aspect, zoom, panX, panY);
		if (canvas.width <= 0.0f || canvas.height <= 0.0f)
			return Rect(0.0f, 0.0f, 1.0f, 1.0f);
		float left = std::max(0.0f, std::min(1.0f, (0.0f - canvas.x) / canvas.width));
		float right = std::max(0.0f, std::min(1.0f, (viewportWidth - canvas.x) / canvas.width));
		float top = std::max(0.0f, std::min(1.0f, (0.0f - canvas.y) / canvas.height));
		float bottom = std::max(0.0f, std::min(1.0f, (viewportHeight - canvas.y) / canvas.height));
		return Rect(left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top));
	}

	void ZoomPreviewAround(float viewportWidth, float viewportHeight, float aspect, float oldZoom, float oldPanX, float oldPanY, float newZoom, Point anchor, float& panX, float& panY)
	{
		float baseWidth = 0.0f;
		float baseHeight = 0.0f;
		GetPreviewBaseSize(viewportWidth, viewportHeight, aspect, baseWidth, baseHeight);
		oldZoom = std::max(0.01f, oldZoom);
		newZoom = std::max(0.01f, newZoom);
		float oldWidth = baseWidth * oldZoom;
		float oldHeight = baseHeight * oldZoom;
		float oldX = (viewportWidth - oldWidth) * 0.5f + oldPanX;
		float oldY = (viewportHeight - oldHeight) * 0.5f + oldPanY;
		float u = 0.5f;
		float v = 0.5f;
		if (anchor.x >= oldX && anchor.x <= oldX + oldWidth)
			u = std::max(0.0f, std::min(1.0f, (anchor.x - oldX) / oldWidth));
		if (anchor.y >= oldY && anchor.y <= oldY + oldHeight)
			v = std::max(0.0f, std::min(1.0f, (anchor.y - oldY) / oldHeight));
		float newWidth = baseWidth * newZoom;
		float newHeight = baseHeight * newZoom;
		panX = anchor.x - u * newWidth - (viewportWidth - newWidth) * 0.5f;
		panY = anchor.y - v * newHeight - (viewportHeight - newHeight) * 0.5f;
		ClampPreviewPan(viewportWidth, viewportHeight, aspect, newZoom, panX, panY);
	}
}
