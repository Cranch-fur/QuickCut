#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Editor.h"






/* Only for the files of the editor, everyone else takes Editor.h. */
namespace QuickCut::EditorParts
{
	using namespace LightWinUI3;

	/* Aspect ratio presets of the preview toolbar, matching the CapCut-like drop-down. */
	static const wchar_t* const kAspectNames[11] = { L"Original", L"Custom", L"16:9", L"4:3", L"2.35:1", L"2:1", L"1.85:1", L"9:16", L"3:4", L"5.8\"", L"1:1" };
	static const float kAspectRatios[11] = { 0.0f, 1.6f, 16.0f / 9.0f, 4.0f / 3.0f, 2.35f, 2.0f, 1.85f, 9.0f / 16.0f, 3.0f / 4.0f, 9.0f / 19.5f, 1.0f };
	static const int kExportResolutionSides[6] = { 480, 720, 1080, 1440, 2160, 4320 };
	static constexpr int kExportFrameRateCount = 15;
	static const double kExportFrameRateValues[kExportFrameRateCount] = { 24000.0 / 1001.0, 24.0, 25.0, 30000.0 / 1001.0, 30.0, 48.0, 50.0, 60000.0 / 1001.0, 60.0, 90.0, 100.0, 120.0, 144.0, 165.0, 240.0 };
	static const wchar_t* const kExportCodecNames[5] = { L"H.264", L"HEVC", L"AV1", L"VP9", L"ProRes 422" };
	static const int kExportAudioBitrateValues[4] = { 128, 192, 256, 320 };
	static const int kExportGifResolutionSides[4] = { 240, 360, 480, 720 };
	static const int kExportGifFpsValues[6] = { 10, 12, 15, 20, 24, 30 };
	static const int kExportApngResolutionSides[5] = { 240, 360, 480, 720, 1080 };

	/* Removes characters Windows does not allow in file names; empty names become "QuickCut". */
	std::wstring SanitizeExportBaseName(const std::wstring& name);

	/* 1080P means 1920 x 1080 for a wide video and 1080 x 1920 for an upright one: the number is the short side. Both sides are rounded down to even numbers. */
	void ComputeExportDimensions(double aspect, int shortSide, int& width, int& height);

	std::wstring GetDefaultExportDirectory();

	std::wstring EnsureTrailingSeparator(const std::wstring& path);

	int GetExportVideoBitrateKbps(const EditorExportRequest& request, int width, int height);

	double EstimateExportSizeMB(const EditorExportRequest& request, double aspect, double durationSeconds);

	std::vector<std::wstring> GetExportFiles(const EditorExportRequest& request);

	/* The name itself if its files are free, otherwise "name (2)", "name (3)" and so on. Reserved files belong to exports that haven't written anything yet. */
	std::wstring FindAvailableExportName(const EditorExportRequest& request, const std::vector<std::wstring>& reservedFiles = {});

	/* The picture of the player inside its stage: fitted at zoom 1, then scaled around the center and moved by the pan. */
	Rect GetPreviewCanvasRect(float viewportWidth, float viewportHeight, float aspect, float zoom, float panX, float panY);

	/* Keeps the picture centered where it's smaller than the stage and stops it from leaving gaps where it's larger. */
	void ClampPreviewPan(float viewportWidth, float viewportHeight, float aspect, float zoom, float& panX, float& panY);

	/* The part of the picture that the stage shows, in picture coordinates from 0 to 1. */
	Rect GetPreviewVisiblePart(float viewportWidth, float viewportHeight, float aspect, float zoom, float panX, float panY);

	/* Changes the zoom while the point under the anchor stays where it is, as far as the pan limits allow. */
	void ZoomPreviewAround(float viewportWidth, float viewportHeight, float aspect, float oldZoom, float oldPanX, float oldPanY, float newZoom, Point anchor, float& panX, float& panY);
}
