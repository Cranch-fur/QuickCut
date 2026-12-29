#include "QuickCutApp.h"
#include "MessageBox.h"
#include "Settings.h"

#include "AgentServer.h"
#include "CrashReport.h"
#include "GraphicsCard.h"
#include "Language.h"
#include "LaunchOptions.h"
#include "Media.h"
#include "SettingsDialog.h"
#include "Updates.h"


using namespace LightWinUI3;

/* Writes text to a file or stream as UTF-8, used by the --probe diagnostic mode. */
static std::string WideTextToUtf8(const std::wstring& text)
{
	if (text.empty())
		return "";

	int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
	if (size <= 0)
		return "";

	std::string result((size_t)size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), result.data(), size, nullptr, nullptr);
	return result;
}

static bool WriteAllBytes(HANDLE handle, const std::string& data)
{
	size_t offset = 0;
	while (offset < data.size())
	{
		DWORD written = 0;
		DWORD chunk = (DWORD)std::min<size_t>(data.size() - offset, 1u << 20);
		if (WriteFile(handle, data.data() + offset, chunk, &written, nullptr) == FALSE || written == 0)
			return false;
		offset += written;
	}

	return true;
}

static std::wstring ToLowerText(std::wstring text)
{
	for (wchar_t& character : text)
		character = (wchar_t)std::towlower(character);
	return text;
}

static std::wstring BitText(bool value)
{
	return value ? L"1" : L"0";
}

/* Writes a UTF-8 key=value report either to a file or to stdout / the debugger, matching the --probe modes. */
bool QuickCutApp::WriteTextReport(const std::wstring& report, const std::wstring& reportPath)
{
	if (reportPath.empty() == false)
	{
		HANDLE file = CreateFileW(reportPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;
		bool written = WriteAllBytes(file, WideTextToUtf8(report));
		CloseHandle(file);
		return written;
	}

	HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
	if (output != nullptr && output != INVALID_HANDLE_VALUE)
	{
		DWORD consoleMode = 0;
		if (GetConsoleMode(output, &consoleMode) != FALSE)
		{
			DWORD written = 0;
			WriteConsoleW(output, report.c_str(), (DWORD)report.size(), &written, nullptr);
		}
		else
		{
			WriteAllBytes(output, WideTextToUtf8(report));
		}
	}
	else
	{
		OutputDebugStringW(report.c_str());
	}
	return true;
}

/* Writes an error of the command line to stderr, or to the debugger when there is no console. */
static void WriteErrorText(const std::wstring& report)
{
	HANDLE output = GetStdHandle(STD_ERROR_HANDLE);
	if (output != nullptr && output != INVALID_HANDLE_VALUE)
	{
		DWORD consoleMode = 0;
		if (GetConsoleMode(output, &consoleMode) != FALSE)
		{
			DWORD written = 0;
			WriteConsoleW(output, report.c_str(), (DWORD)report.size(), &written, nullptr);
			return;
		}
		if (WriteAllBytes(output, WideTextToUtf8(report)))
			return;
	}
	OutputDebugStringW(report.c_str());
}

/* All switches of the program, shown by --help. */
static std::wstring GetCommandLineHelp()
{
	return std::wstring(L"QuickCut ") + QuickCut::programVersion + LR"(

Usage:
  QuickCut.exe [options] [project.qcproj]
  QuickCut.exe [options] --editor [media files...]
  QuickCut.exe --mcp
  QuickCut.exe --export-video <out.mp4> [options] <files...>

Options (before the project or command):
  --language <code>       Use this language until the program is closed, without changing the saved one.
                          For example en, ru, de, or auto for the language of Windows.
  --list-languages        Show the language codes that QuickCut can use.
  --theme <name>          Use light, dark, black or system until the program is closed.
  --no-gpu                Use only the processor for this run: no hardware video decoding,
                          encoding or drawing. Also --no-hwaccel and --software.
  --maximized             Start the main window maximized.
  --help, -h              Show this help.
  --version               Show the version.

Commands:
  <project.qcproj>        Open a project.
  --editor [files...]     Open the editor with a new project and import the files.
  --gallery               Open the controls gallery.
  --mcp                   Run the MCP server for AI agents (see README_AI.md).
  --language-template <file>
                          Write all texts of the program for a new language.
  --export-video <out.mp4> [--encoder auto|nvenc|qsv|amf|mf|software] [--codec h264|hevc|av1]
                 [--quality high|medium|low] [--report file] <files...>
                          Export the files to one video without opening a window.
  --probe <file> [report] Probe a video, audio or image file and write its format report.
  --hwcaps [report]       Test the graphics card and FFmpeg hardware acceleration.
  --export <folder> [groups...]
                          Render the controls gallery in all themes to PNG files.
  --shot <theme> <group> <file>
                          Render one group of the controls gallery to a PNG file.
  --shot-home <theme> <file>
                          Render the start screen to a PNG file.
  --shot-editor <theme> <file> [files...]
                          Render the editor to a PNG file.
  --list-groups           List the groups of the controls gallery.
)";
}

LightWinUI3::ThemeMode QuickCutApp::ParseTheme(const std::wstring& name)
{
	std::wstring lower = QuickCut::LowerLaunchText(name);
	if (lower == L"dark")
		return ThemeMode::Dark;
	if (lower == L"black")
		return ThemeMode::Black;
	if (lower == L"system")
		return ThemeMode::System;

	return ThemeMode::Light;
}

int QuickCutApp::FindGroup(const std::wstring& name)
{
	std::vector<std::wstring> names = QuickCut::Gallery::GetGroupNames();
	for (int i = 0; i < (int)names.size(); i++)
	{
		if (names[i] == name)
			return i;
	}

	return -1;
}

/* Opens the interactive window: the start screen by default, the editor with --editor or the gallery with --gallery. */
int QuickCutApp::RunInteractive(bool startInGallery, bool startInEditor, const std::vector<std::wstring>& mediaPaths, const std::wstring& projectPath, bool startMaximized)
{
	Theme::SetMode(isThemeChosen ? chosenTheme : QuickCut::Settings::GetTheme());
	Typography::SetFontSmoothing(QuickCut::Settings::GetFontSmoothing());
	if (isLanguageChosen == false)
		QuickCut::Language::LoadSaved();

	Window window;
	QuickCut::Shell* shell = nullptr;
	window.hasOwnTitleBar = true;
	window.isTitleBarAt = [&shell](Point point) { return shell != nullptr && shell->IsTitleBarAt(point); };
	window.onFilesDropped = [&shell](const std::vector<std::wstring>& paths, Point point)
	{
		if (paths.size() == 1 && QuickCut::ProjectFile::IsProject(paths.front()))
			shell->OpenProject(paths.front(), false);
		else if (shell->GetEditor()->visible)
			shell->GetEditor()->DropFiles(paths, point);
	};
	window.onFilesDragOver = [&shell](const std::vector<std::wstring>& paths, Point point)
	{
		if (shell->GetEditor()->visible)
			shell->GetEditor()->DragFilesOver(paths, point);
	};
	window.onFilesDragLeft = [&shell]()
	{
		if (shell->GetEditor()->visible)
			shell->GetEditor()->DragFilesLeft();
	};
	window.onClosing = [&shell]()
	{
		return shell->Close();
	};
	if (window.Create(L"QuickCut", 1460, 966) == false)
		return 1;

	/* The smallest size at which every panel of the editor still shows its content. */
	window.SetMinimumSize(720.0f, 600.0f); // 720 is what an upright monitor with 1080 pixels and a scale of 150 % has.

	shell = window.SetRoot(std::make_unique<QuickCut::Shell>(&window));
	shell->Build();
	if (startInEditor)
		shell->CreateProject();
	else if (startInGallery)
		shell->ShowGallery(0);
	else if (projectPath.empty() == false)
	{
		window.Show(); // It may ask something, that shouldn't stand alone on the screen.
		shell->OpenProject(projectPath, false);
	}

	if (startInEditor && mediaPaths.empty() == false)
		shell->GetEditor()->ImportMediaFiles(mediaPaths);

	window.Show();
	if (startMaximized)
		window.ToggleMaximized();
	std::vector<std::wstring> reports = QuickCut::CrashReport::TakeNewReports();
	if (reports.empty() == false && QuickCut::ShowMessage(&window, QuickCut::Tr(L"QuickCut broke down the last time. A report about it is in a folder on this computer, it wasn't sent to anyone.\n\nOpen the folder?"), L"QuickCut", MB_YESNO | MB_ICONINFORMATION) == IDYES)
		ShellExecuteW(window.GetHandle(), L"open", QuickCut::CrashReport::GetFolder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);

	std::wstring newVersion = QuickCut::UpdateCheck::GetKnown().version;
	if (newVersion.empty() == false && QuickCut::ShowMessage(&window, QuickCut::Tr(L"There's a new version of QuickCut: ") + newVersion + L"\n\n" + QuickCut::Tr(L"Open the settings to install it?"), L"QuickCut", MB_YESNO | MB_ICONINFORMATION) == IDYES)
		QuickCut::SettingsDialog::Open(&window);
	QuickCut::UpdateCheck::LookInBackground();
	return window.Run();
}

/* Renders preview sheets (every group in light, dark and black themes) to the folder. */
int QuickCutApp::ExportSheets(const std::wstring& folder, const std::vector<std::wstring>& groups)
{
	std::error_code error;
	std::filesystem::create_directories(folder, error);

	std::vector<std::wstring> selectedGroups = groups;
	if (selectedGroups.empty())
		selectedGroups = QuickCut::Gallery::GetGroupNames();

	return QuickCut::Gallery::ExportAll(folder, selectedGroups) ? 0 : 1;
}

/* Renders the gallery window itself (header, navigation and one group page) into a PNG. */
int QuickCutApp::RenderShot(const std::wstring& themeName, const std::wstring& groupName, const std::wstring& path)
{
	Theme::SetMode(ParseTheme(themeName));

	int group = FindGroup(groupName);
	if (group < 0)
		return 2;

	QuickCut::Gallery gallery(nullptr);
	gallery.SetBounds(0.0f, 0.0f, 1460.0f, 966.0f);
	gallery.Build();
	gallery.SelectGroup(group);

	return Window::RenderToBitmap(&gallery, 1460, 966, 1.0f, path) ? 0 : 1;
}

/* Renders the start screen at the default window size into a PNG, used for automated checks. */
int QuickCutApp::RenderHomeShot(const std::wstring& themeName, const std::wstring& path)
{
	Theme::SetMode(ParseTheme(themeName));

	QuickCut::HomePage home;
	home.SetBounds(0.0f, 0.0f, 1460.0f, 966.0f);
	home.Build();

	return Window::RenderToBitmap(&home, 1460, 966, 1.0f, path) ? 0 : 1;
}

/* Renders the project editor page at the default window size into a PNG, used for automated checks. */
int QuickCutApp::RenderEditorShot(const std::wstring& themeName, const std::wstring& path, const std::vector<std::wstring>& mediaPaths)
{
	Theme::SetMode(ParseTheme(themeName));

	QuickCut::EditorPage editor(nullptr);
	editor.SetBounds(0.0f, 0.0f, 1460.0f, 966.0f);
	editor.Build();

	if (mediaPaths.empty() == false)
	{
		int before = editor.GetMediaCount();
		editor.ImportMediaFiles(mediaPaths);
		int after = editor.GetMediaCount();
		for (int i = before; i < after; i++)
			editor.AddMediaToTimeline(i);
		editor.SeekTo(0.0f);
	}

	return Window::RenderToBitmap(&editor, 1460, 966, 1.0f, path) ? 0 : 1;
}

/* Probes one media file and writes the key=value report as UTF-8, returns 0 for a supported file and 2 otherwise. */
int QuickCutApp::ProbeFile(const std::wstring& path, const std::wstring& reportPath)
{
	QuickCut::MediaInfo info;
	std::wstring error;
	bool ok = QuickCut::ProbeMediaFile(path, info, &error);
	std::wstring report = QuickCut::GetMediaProbeReport(info, ok, error);
	if (WriteTextReport(report, reportPath) == false)
		return 3;
	return ok ? 0 : 2;
}

/* Probes the GPU and FFmpeg hardware acceleration with real tests and writes the key=value report as UTF-8. */
int QuickCutApp::ProbeHardware(const std::wstring& reportPath)
{
	QuickCut::MediaHardwareCapabilities caps = QuickCut::ProbeMediaHardwareCapabilities();
	std::wstring autoDecoder = caps.cuda ? L"CUDA" : caps.qsv ? L"QSV" : caps.amf ? L"AMF" : caps.d3d11va ? L"D3D11VA" : caps.dxva2 ? L"DXVA2" : caps.d3d12va ? L"D3D12VA" : QuickCut::Tr(L"Software");
	std::wstring autoEncoder = caps.nvencH264 ? L"NVENC" : caps.qsvH264 ? L"QSV" : caps.amfH264 ? L"AMF" : caps.mfH264 ? L"Media Foundation" : QuickCut::Tr(L"Software");

	std::wstring report;
	report += L"gpu=" + caps.gpuName + L"\n";
	report += L"gpu_vendor=" + caps.gpuVendor + L"\n";
	report += L"ffmpeg=" + caps.ffmpegVersion + L"\n";
	report += L"decoder.auto=" + autoDecoder + L"\n";
	report += L"decoder.cuda=" + BitText(caps.cuda) + L"\n";
	report += L"decoder.d3d11va=" + BitText(caps.d3d11va) + L"\n";
	report += L"decoder.dxva2=" + BitText(caps.dxva2) + L"\n";
	report += L"decoder.d3d12va=" + BitText(caps.d3d12va) + L"\n";
	report += L"decoder.qsv=" + BitText(caps.qsv) + L"\n";
	report += L"decoder.amf=" + BitText(caps.amf) + L"\n";
	report += L"decoder.off=1\n";
	report += L"encoder.auto=" + autoEncoder + L"\n";
	report += L"encoder.nvenc.h264=" + BitText(caps.nvencH264) + L"\n";
	report += L"encoder.nvenc.hevc=" + BitText(caps.nvencHevc) + L"\n";
	report += L"encoder.nvenc.av1=" + BitText(caps.nvencAv1) + L"\n";
	report += L"encoder.qsv.h264=" + BitText(caps.qsvH264) + L"\n";
	report += L"encoder.qsv.hevc=" + BitText(caps.qsvHevc) + L"\n";
	report += L"encoder.qsv.av1=" + BitText(caps.qsvAv1) + L"\n";
	report += L"encoder.amf.h264=" + BitText(caps.amfH264) + L"\n";
	report += L"encoder.amf.hevc=" + BitText(caps.amfHevc) + L"\n";
	report += L"encoder.amf.av1=" + BitText(caps.amfAv1) + L"\n";
	report += L"encoder.mediafoundation.h264=" + BitText(caps.mfH264) + L"\n";
	report += L"encoder.mediafoundation.hevc=" + BitText(caps.mfHevc) + L"\n";
	report += L"encoder.mediafoundation.av1=" + BitText(caps.mfAv1) + L"\n";
	report += L"encoder.software.h264=" + BitText(caps.softwareH264) + L"\n";
	report += L"encoder.software.hevc=" + BitText(caps.softwareHevc) + L"\n";
	report += L"encoder.software.av1=" + BitText(caps.softwareAv1) + L"\n";

	if (WriteTextReport(report, reportPath) == false)
		return 3;
	return caps.ffmpegVersion.empty() ? 2 : 0;
}

/*
	Headless export: --export-video <out.mp4> [--encoder auto|nvenc|qsv|amf|mf|software]
	[--codec h264|hevc|av1] [--quality high|medium|low] [--report file] <inputs...>
*/
int QuickCutApp::ExportVideoCli(const std::vector<std::wstring>& arguments)
{
	if (arguments.empty())
		return 2;

	std::wstring outputPath = arguments[0];
	QuickCut::MediaHardwareEncoder encoder = QuickCut::GetMediaHardwareEncoder();
	QuickCut::MediaVideoExportCodec codec = QuickCut::MediaVideoExportCodec::H264;
	int quality = 0;
	std::wstring formatName;
	std::wstring reportPath;
	std::vector<std::wstring> inputPaths;

	for (size_t i = 1; i < arguments.size(); i++)
	{
		const std::wstring& argument = arguments[i];
		std::wstring value = i + 1 < arguments.size() ? ToLowerText(arguments[i + 1]) : L"";
		if (argument == L"--encoder" && i + 1 < arguments.size())
		{
			if (value == L"nvenc") encoder = QuickCut::MediaHardwareEncoder::Nvenc;
			else if (value == L"qsv") encoder = QuickCut::MediaHardwareEncoder::Qsv;
			else if (value == L"amf") encoder = QuickCut::MediaHardwareEncoder::Amf;
			else if (value == L"mf" || value == L"mediafoundation") encoder = QuickCut::MediaHardwareEncoder::MediaFoundation;
			else if (value == L"software") encoder = QuickCut::MediaHardwareEncoder::Software;
			else encoder = QuickCut::MediaHardwareEncoder::Auto;
			i++;
		}
		else if (argument == L"--codec" && i + 1 < arguments.size())
		{
			if (value == L"hevc" || value == L"h265") codec = QuickCut::MediaVideoExportCodec::HEVC;
			else if (value == L"av1") codec = QuickCut::MediaVideoExportCodec::AV1;
			else codec = QuickCut::MediaVideoExportCodec::H264;
			i++;
		}
		else if (argument == L"--quality" && i + 1 < arguments.size())
		{
			if (value == L"medium" || value == L"1") quality = 1;
			else if (value == L"low" || value == L"2") quality = 2;
			else quality = 0;
			i++;
		}
		else if (argument == L"--format" && i + 1 < arguments.size())
		{
			formatName = value;
			i++;
		}
		else if (argument == L"--report" && i + 1 < arguments.size())
		{
			reportPath = arguments[i + 1];
			i++;
		}
		else
		{
			inputPaths.push_back(argument);
		}
	}

	if (formatName.empty())
	{
		std::wstring lowerOutput = ToLowerText(outputPath);
		if (lowerOutput.size() >= 4 && lowerOutput.compare(lowerOutput.size() - 4, 4, L".gif") == 0)
			formatName = L"gif";
		else if (lowerOutput.size() >= 5 && lowerOutput.compare(lowerOutput.size() - 5, 5, L".apng") == 0)
			formatName = L"apng";
		else if (lowerOutput.size() >= 4 && lowerOutput.compare(lowerOutput.size() - 4, 4, L".mov") == 0)
			formatName = L"mov";
		else
			formatName = L"mp4";
	}

	QuickCut::MediaExportProject project;
	std::vector<QuickCut::MediaExportClip>& clips = project.clips;
	double startSeconds = 0.0;
	for (const std::wstring& path : inputPaths)
	{
		QuickCut::MediaInfo info;
		std::wstring error;
		if (QuickCut::ProbeMediaFile(path, info, &error) == false)
		{
			std::wstring report = L"ok=0\nencoder=\nencoder_id=\ncodec=\nerror=" + (error.empty() ? std::wstring(QuickCut::Tr(L"import error")) : error) + L"\n";
			WriteTextReport(report, reportPath);
			return 2;
		}
		QuickCut::MediaExportClip clip;
		clip.info = info;
		clip.startSeconds = startSeconds;
		clip.durationSeconds = QuickCut::GetMediaTimelineDuration(info);
		clips.push_back(clip);
		startSeconds += clip.durationSeconds;
	}

	QuickCut::MediaExportResult result;
	if (formatName == L"gif" || formatName == L"apng")
	{
		int longSide = quality == 0 ? 720 : (quality == 1 ? 480 : 360);
		QuickCut::MediaAnimationExportSettings animation;
		animation.outputPath = outputPath;
		animation.format = formatName == L"gif" ? QuickCut::MediaAnimationFormat::Gif : QuickCut::MediaAnimationFormat::Apng;
		animation.width = longSide;
		animation.height = std::max(2, ((int)std::lround(longSide * 9.0 / 16.0)) & ~1);
		animation.frameRate = 15;
		animation.maxColors = 256;
		animation.dither = 0;
		animation.loopCount = 0;
		animation.prediction = 0;
		QuickCut::ExportTimelineAnimation(project, animation, result, nullptr, nullptr);
	}
	else
	{
		QuickCut::MediaExportSettings settings;
		settings.outputPath = outputPath;
		settings.encoder = encoder;
		settings.codec = codec;
		settings.bitrateMode = quality == 0 ? 2 : (quality == 1 ? 1 : 0);
		settings.frameRate = 30;
		settings.width = quality == 0 ? 1920 : (quality == 1 ? 1280 : 854);
		settings.height = quality == 0 ? 1080 : (quality == 1 ? 720 : 480);
		settings.audioEnabled = true;
		settings.audioCodec = QuickCut::MediaExportAudio::Aac;
		settings.audioBitRateKbps = 192;
		settings.container = formatName == L"mov" ? QuickCut::MediaExportContainer::Mov : QuickCut::MediaExportContainer::Mp4;
		QuickCut::ExportTimelineVideo(project, settings, result, nullptr, nullptr);
	}
	std::wstring report;
	report += L"ok=" + BitText(result.ok) + L"\n";
	report += L"encoder=" + result.encoderLabel + L"\n";
	report += L"encoder_id=" + result.encoderId + L"\n";
	report += L"codec=" + result.codecLabel + L"\n";
	report += L"output=" + result.outputPath + L"\n";
	report += L"error=" + result.error + L"\n";
	WriteTextReport(report, reportPath);
	return result.ok ? 0 : 2;
}

/*
	The switches before the project or command (--language, --theme, --no-gpu, --maximized and --list-languages) are read by
	QuickCut::ParseLaunchOptions. The rest are:
	QuickCut.exe                                  - opens the interactive start screen.
	QuickCut.exe <project.qcproj>                 - opens a project.
	QuickCut.exe --editor [files...]              - opens the editor with a new project directly and imports the listed video, audio and image files.
	QuickCut.exe --mcp                            - lets an AI agent use the editor, see AgentServer. The agent starts it.
	QuickCut.exe --gallery                        - opens the interactive controls gallery directly.
	QuickCut.exe --export <folder> [groups...]    - renders every group (or the listed ones) in all themes to PNG files.
	QuickCut.exe --shot <theme> <group> <file>    - renders the gallery window with the given group to one PNG file.
	QuickCut.exe --language-template <file>       - writes all texts of the program for a new language.
	QuickCut.exe --shot-home <theme> <file>       - renders the start screen window to one PNG file.
	QuickCut.exe --shot-editor <theme> <file> [files...] - renders the editor, importing and placing the listed media files on the timeline.
	QuickCut.exe --probe <file> [report]          - probes a video, audio or image file with FFmpeg / SVG parser and writes its format report.
	QuickCut.exe --hwcaps [report]                - probes the GPU and FFmpeg hardware decoders/encoders and writes the capability report.
	QuickCut.exe --export-video <out.mp4> [--encoder auto|nvenc|qsv|amf|mf|software] [--codec h264|hevc|av1] [--quality high|medium|low] [--report file] <files...>
	                                             - exports the listed clips to MP4 through FFmpeg with hardware encoding when available.
	QuickCut.exe --help                           - writes all switches.
	QuickCut.exe --version                        - writes the version.
*/
int QuickCutApp::Run(const std::vector<std::wstring>& allArguments)
{
	QuickCut::LaunchOptions options;
	if (QuickCut::ParseLaunchOptions(allArguments, options) == false)
	{
		WriteErrorText(options.error + L"\n");
		return 2;
	}

	if (options.help)
	{
		WriteTextReport(GetCommandLineHelp(), L"");
		return 0;
	}

	if (options.version)
	{
		WriteTextReport(L"QuickCut " + std::wstring(QuickCut::programVersion) + L"\n", L"");
		return 0;
	}

	if (options.listLanguages)
	{
		std::wstring report;
		for (const QuickCut::LanguageInfo& language : QuickCut::Language::GetLanguages())
			report += language.code + L"\t" + language.name + L"\n";
		WriteTextReport(report, L"");
		return 0;
	}

	if (options.language.empty() == false)
	{
		if (QuickCut::Language::Set(options.language, false) == false)
		{
			WriteErrorText(L"Unknown language code: " + options.language + L". Use --list-languages to see the available codes.\n");
			return 2;
		}
		isLanguageChosen = true;
	}

	if (options.theme != QuickCut::LaunchOptions::ThemeChoice::Default)
	{
		isThemeChosen = true;
		switch (options.theme)
		{
			case QuickCut::LaunchOptions::ThemeChoice::System: chosenTheme = ThemeMode::System; break;
			case QuickCut::LaunchOptions::ThemeChoice::Light: chosenTheme = ThemeMode::Light; break;
			case QuickCut::LaunchOptions::ThemeChoice::Dark: chosenTheme = ThemeMode::Dark; break;
			case QuickCut::LaunchOptions::ThemeChoice::Black: chosenTheme = ThemeMode::Black; break;
			default: break;
		}
	}

	if (options.noGpu)
	{
		/* Only for this run: the saved settings for the graphics card and the hardware acceleration stay untouched. */
		QuickCut::GraphicsCard::SetDisabledForRun(true);
		QuickCut::SetMediaHardwareDecoder(QuickCut::MediaHardwareDecoder::Off);
		QuickCut::SetMediaHardwareEncoder(QuickCut::MediaHardwareEncoder::Software);
	}

	std::vector<std::wstring> arguments = options.arguments;
	if (arguments.size() >= 2 && arguments[0] == L"--language-template")
		return QuickCut::Language::WriteTemplate(arguments[1]) ? 0 : 1;

	if (arguments.empty())
		return RunInteractive(false, false, {}, L"", options.maximized);

	if (arguments[0] == L"--mcp")
		return QuickCut::RunAgentBridge();

	if (arguments[0] == L"--editor")
	{
		std::vector<std::wstring> mediaPaths(arguments.begin() + 1, arguments.end());
		return RunInteractive(false, true, mediaPaths, L"", options.maximized);
	}

	if (arguments[0] == L"--gallery")
		return RunInteractive(true, false, {}, L"", options.maximized);

	if (arguments[0] == L"--export" && arguments.size() >= 2)
	{
		std::vector<std::wstring> groups(arguments.begin() + 2, arguments.end());
		return ExportSheets(arguments[1], groups);
	}

	if (arguments[0] == L"--shot" && arguments.size() >= 4)
		return RenderShot(arguments[1], arguments[2], arguments[3]);

	if (arguments[0] == L"--shot-home" && arguments.size() >= 3)
		return RenderHomeShot(arguments[1], arguments[2]);

	if (arguments[0] == L"--shot-editor" && arguments.size() >= 3)
	{
		std::vector<std::wstring> mediaPaths(arguments.begin() + 3, arguments.end());
		return RenderEditorShot(arguments[1], arguments[2], mediaPaths);
	}

	if (arguments[0] == L"--probe" && arguments.size() >= 2)
		return ProbeFile(arguments[1], arguments.size() >= 3 ? arguments[2] : L"");

	if (arguments[0] == L"--hwcaps")
		return ProbeHardware(arguments.size() >= 2 ? arguments[1] : L"");

	if (arguments[0] == L"--export-video" && arguments.size() >= 2)
	{
		std::vector<std::wstring> exportArguments(arguments.begin() + 1, arguments.end());
		return ExportVideoCli(exportArguments);
	}

	if (arguments[0] == L"--list-groups")
	{
		for (const std::wstring& name : QuickCut::Gallery::GetGroupNames())
		{
			std::wstring line = name + L"\n";
			OutputDebugStringW(line.c_str());
		}

		return 0;
	}

	if (ToLowerText(arguments[0]).find(L".qcproj") != std::wstring::npos)
		return RunInteractive(false, false, {}, arguments[0], options.maximized);

	return RunInteractive(false, false, {}, L"", options.maximized);
}
