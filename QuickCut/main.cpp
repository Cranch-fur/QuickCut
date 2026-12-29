#include "CrashReport.h"
#include "MusicBeats.h"
#include "QuickCutApp.h"
#include "Upscaler.h"


int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPWSTR lpCmdLine, _In_ int nCmdShow)
{
	QuickCut::CrashReport::Install();
	Gdiplus::GdiplusStartupInput gdiplusStartupInput;
	ULONG_PTR gdiplusToken = 0;
	Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);

	int argumentCount = 0;
	LPWSTR* rawArguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
	std::vector<std::wstring> arguments;
	for (int i = 1; i < argumentCount; i++)
		arguments.push_back(rawArguments[i]);

	if (rawArguments != nullptr)
		LocalFree(rawArguments);

	int exitCode = QuickCutApp::Run(arguments);

	QuickCut::StopLibraryPreviewCache();
	QuickCut::StopAnimationPreviewCache();
	QuickCut::MusicBeats::Stop();
	QuickCut::UpscaleStatus::Stop();
	Gdiplus::GdiplusShutdown(gdiplusToken);
	return exitCode;
}
