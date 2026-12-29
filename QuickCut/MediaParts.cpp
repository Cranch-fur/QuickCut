#include "Media.h"
#include "MediaParts.h"






/* What the files about media have in common: starting FFmpeg, finding it, and small things about texts and paths. */
namespace QuickCut::MediaParts
{
	std::wstring Utf8ToWide(const std::string& text)
	{
		if (text.empty())
			return L"";

		int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0);
		if (size <= 0)
			return L"";

		std::wstring result((size_t)size, L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), result.data(), size);
		return result;
	}

	std::wstring ToLower(std::wstring text)
	{
		for (wchar_t& character : text)
			character = (wchar_t)std::towlower(character);
		return text;
	}

	std::wstring TrimText(const std::wstring& text, size_t maximumLength)
	{
		size_t first = text.find_first_not_of(L" \t\r\n");
		if (first == std::wstring::npos)
			return L"";

		size_t last = text.find_last_not_of(L" \t\r\n");
		std::wstring result = text.substr(first, last - first + 1);
		for (wchar_t& character : result)
		{
			if (character == L'\r' || character == L'\n' || character == L'\t')
				character = L' ';
		}

		if (result.size() > maximumLength)
			result = result.substr(0, maximumLength) + L"...";
		return result;
	}

	std::wstring GetRateText(double rate)
	{
		double whole = std::round(rate);
		if (std::fabs(rate - whole) < 0.001)
			return std::to_wstring((long long)whole);
		if (std::fabs(rate - whole * 1000.0 / 1001.0) < 0.01)
			return std::to_wstring((long long)whole * 1000) + L"/1001";

		wchar_t text[32] = {};
		swprintf_s(text, L"%.4f", rate);
		return text;
	}

	bool FileExists(const std::wstring& path)
	{
		DWORD attributes = GetFileAttributesW(path.c_str());
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
	}

	std::wstring FileNameOf(const std::wstring& path)
	{
		size_t separator = path.find_last_of(L"\\/");
		return separator == std::wstring::npos ? path : path.substr(separator + 1);
	}

	std::wstring ExtensionOf(const std::wstring& path)
	{
		std::wstring name = FileNameOf(path);
		size_t dot = name.find_last_of(L'.');
		return dot == std::wstring::npos ? L"" : ToLower(name.substr(dot));
	}

	std::wstring QuoteArgument(const std::wstring& argument)
	{
		if (argument.empty())
			return L"\"\"";

		if (argument.find_first_of(L" \t\n\v\"") == std::wstring::npos)
			return argument;

		std::wstring quoted = L"\"";
		size_t backslashes = 0;
		for (wchar_t character : argument)
		{
			if (character == L'\\')
			{
				backslashes++;
				continue;
			}

			if (character == L'"')
			{
				quoted.append(backslashes * 2 + 1, L'\\');
				quoted.push_back(L'"');
				backslashes = 0;
				continue;
			}

			quoted.append(backslashes, L'\\');
			backslashes = 0;
			quoted.push_back(character);
		}

		quoted.append(backslashes * 2, L'\\');
		quoted.push_back(L'"');
		return quoted;
	}

	ProcessOutput RunProcess(const std::wstring& commandLine, DWORD timeoutMs)
	{
		ProcessOutput result;
		SECURITY_ATTRIBUTES security = {};
		security.nLength = sizeof(security);
		security.bInheritHandle = TRUE;

		HANDLE outputRead = nullptr;
		HANDLE outputWrite = nullptr;
		HANDLE errorRead = nullptr;
		HANDLE errorWrite = nullptr;
		if (CreatePipe(&outputRead, &outputWrite, &security, 0) == FALSE)
			return result;

		if (CreatePipe(&errorRead, &errorWrite, &security, 0) == FALSE)
		{
			CloseHandle(outputRead);
			CloseHandle(outputWrite);
			return result;
		}

		SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);
		SetHandleInformation(errorRead, HANDLE_FLAG_INHERIT, 0);

		HANDLE nullInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		STARTUPINFOW startup = {};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = nullInput;
		startup.hStdOutput = outputWrite;
		startup.hStdError = errorWrite;

		std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
		mutableCommand.push_back(L'\0');

		PROCESS_INFORMATION process = {};
		BOOL created = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);

		CloseHandle(outputWrite);
		CloseHandle(errorWrite);
		if (nullInput != nullptr && nullInput != INVALID_HANDLE_VALUE)
			CloseHandle(nullInput);

		if (created == FALSE)
		{
			CloseHandle(outputRead);
			CloseHandle(errorRead);
			return result;
		}

		result.started = true;
		std::thread outputReader([&result, outputRead]()
		{
			char buffer[4096];
			DWORD read = 0;
			while (ReadFile(outputRead, buffer, sizeof(buffer), &read, nullptr) != FALSE && read > 0)
				result.standardOutput.append(buffer, read);
		});
		std::thread errorReader([&result, errorRead]()
		{
			char buffer[4096];
			DWORD read = 0;
			while (ReadFile(errorRead, buffer, sizeof(buffer), &read, nullptr) != FALSE && read > 0)
				result.standardError.append(buffer, read);
		});

		DWORD wait = WaitForSingleObject(process.hProcess, timeoutMs);
		if (wait == WAIT_TIMEOUT)
		{
			result.timedOut = true;
			TerminateProcess(process.hProcess, 1);
			WaitForSingleObject(process.hProcess, 5000);
		}

		outputReader.join();
		errorReader.join();

		DWORD exitCode = 0;
		if (GetExitCodeProcess(process.hProcess, &exitCode) != FALSE)
			result.exitCode = exitCode;

		CloseHandle(outputRead);
		CloseHandle(errorRead);
		CloseHandle(process.hThread);
		CloseHandle(process.hProcess);
		return result;
	}
}




namespace QuickCut
{
	using namespace MediaParts;

	static std::wstring GetExecutableDirectory()
	{
		wchar_t buffer[1024] = {};
		DWORD length = GetModuleFileNameW(nullptr, buffer, 1024);
		if (length == 0 || length >= 1024)
			return L"";

		std::wstring path(buffer, length);
		size_t separator = path.find_last_of(L"\\/");
		return separator == std::wstring::npos ? L"" : path.substr(0, separator + 1);
	}

	static std::wstring FindOnSearchPath(const wchar_t* name)
	{
		wchar_t buffer[1024] = {};
		DWORD length = SearchPathW(nullptr, name, nullptr, 1024, buffer, nullptr);
		if (length == 0 || length >= 1024)
			return L"";

		std::wstring path(buffer, length);
		return FileExists(path) ? path : L"";
	}

	static std::wstring FindInDirectory(const std::wstring& directory, const wchar_t* name)
	{
		if (directory.empty())
			return L"";

		std::wstring path = directory;
		if (path.back() != L'\\' && path.back() != L'/')
			path.push_back(L'\\');
		path += name;
		return FileExists(path) ? path : L"";
	}

	static std::wstring FindWingetTool(const wchar_t* name)
	{
		wchar_t localAppData[1024] = {};
		if (GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, 1024) == 0)
			return L"";

		std::wstring packages = std::wstring(localAppData) + L"\\Microsoft\\WinGet\\Packages";
		WIN32_FIND_DATAW packageData = {};
		HANDLE packageFind = FindFirstFileW((packages + L"\\Gyan.FFmpeg*").c_str(), &packageData);
		if (packageFind == INVALID_HANDLE_VALUE)
			return L"";

		std::wstring found;
		do
		{
			if ((packageData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
				continue;

			std::wstring packageDirectory = packages + L"\\" + packageData.cFileName;
			WIN32_FIND_DATAW buildData = {};
			HANDLE buildFind = FindFirstFileW((packageDirectory + L"\\ffmpeg-*").c_str(), &buildData);
			if (buildFind == INVALID_HANDLE_VALUE)
				continue;

			do
			{
				if ((buildData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
					continue;

				found = FindInDirectory(packageDirectory + L"\\" + buildData.cFileName + L"\\bin", name);
				if (found.empty() == false)
					break;
			}
			while (FindNextFileW(buildFind, &buildData) != FALSE);

			FindClose(buildFind);
			if (found.empty() == false)
				break;
		}
		while (FindNextFileW(packageFind, &packageData) != FALSE);

		FindClose(packageFind);
		return found;
	}
}




namespace QuickCut::MediaParts
{
	MediaBackend LocateMediaBackend()
	{
		static MediaBackend backend = []()
		{
			MediaBackend result;
			std::wstring executableDirectory = GetExecutableDirectory();

			/* The self-contained build ships FFmpeg in the ffmpeg folder next to QuickCut.exe. */
			std::wstring bundledDirectory = executableDirectory + L"ffmpeg";
			result.ffmpeg = FindInDirectory(bundledDirectory, L"ffmpeg.exe");
			if (result.ffmpeg.empty())
				result.ffmpeg = FindInDirectory(executableDirectory, L"ffmpeg.exe");
			if (result.ffmpeg.empty())
				result.ffmpeg = FindOnSearchPath(L"ffmpeg.exe");
			if (result.ffmpeg.empty())
				result.ffmpeg = FindWingetTool(L"ffmpeg.exe");
			if (result.ffmpeg.empty())
			{
				wchar_t programFiles[1024] = {};
				if (GetEnvironmentVariableW(L"ProgramFiles", programFiles, 1024) > 0)
					result.ffmpeg = FindInDirectory(std::wstring(programFiles) + L"\\ffmpeg\\bin", L"ffmpeg.exe");
				if (result.ffmpeg.empty())
					result.ffmpeg = FindInDirectory(L"C:\\ffmpeg\\bin", L"ffmpeg.exe");
			}

			result.ffprobe = FindInDirectory(bundledDirectory, L"ffprobe.exe");
			if (result.ffprobe.empty() && result.ffmpeg.empty() == false)
			{
				size_t separator = result.ffmpeg.find_last_of(L"\\/");
				std::wstring directory = separator == std::wstring::npos ? L"" : result.ffmpeg.substr(0, separator);
				result.ffprobe = FindInDirectory(directory, L"ffprobe.exe");
			}
			if (result.ffprobe.empty())
				result.ffprobe = FindOnSearchPath(L"ffprobe.exe");
			if (result.ffprobe.empty())
				result.ffprobe = FindWingetTool(L"ffprobe.exe");

			return result;
		}();

		return backend;
	}

	std::wstring FormatNumber(double value, const wchar_t* format)
	{
		wchar_t buffer[64] = {};
		swprintf_s(buffer, format, value);
		return buffer;
	}

	std::wstring FormatSampleRate(int sampleRate)
	{
		if (sampleRate <= 0)
			return L"";
		double kilohertz = sampleRate / 1000.0;
		std::wstring text = FormatNumber(kilohertz, L"%.1f");
		if (text.size() > 2 && text.compare(text.size() - 2, 2, L".0") == 0)
			text.resize(text.size() - 2);
		return text + Tr(L" kHz");
	}

	std::wstring FormatChannels(int channels)
	{
		if (channels == 1)
			return Tr(L"Mono");
		if (channels == 2)
			return Tr(L"Stereo");
		if (channels > 2)
			return std::to_wstring(channels) + Tr(L" ch");
		return L"";
	}


	void FitMediaFrameSize(const MediaInfo& info, int maxWidth, int maxHeight, int& outWidth, int& outHeight)
	{
		int sourceWidth = info.width > 0 ? info.width : 16;
		int sourceHeight = info.height > 0 ? info.height : 9;
		maxWidth = std::max(2, maxWidth);
		maxHeight = std::max(2, maxHeight);

		double scale = std::min((double)maxWidth / sourceWidth, (double)maxHeight / sourceHeight);
		scale = std::min(scale, 1.0);
		int width = (int)std::lround(sourceWidth * scale);
		int height = (int)std::lround(sourceHeight * scale);
		width = std::max(2, std::min(maxWidth, width));
		height = std::max(2, std::min(maxHeight, height));
		width &= ~1;
		height &= ~1;
		outWidth = std::max(2, width);
		outHeight = std::max(2, height);
	}

	bool NeedsColorManagedConversion(const MediaInfo& info)
	{
		if (info.mediaType != MediaType::Video)
			return false;

		return info.isHdr || info.colorSpace == MediaColorSpace::Rec2020SDR || info.colorSpace == MediaColorSpace::DisplayP3 || info.colorSpace == MediaColorSpace::SRGB;
	}

	std::wstring GetInputMatrixOption(const MediaInfo& info)
	{
		bool isUnnamed = info.colorMatrix.empty() || info.colorMatrix == L"unknown" || info.colorMatrix == L"unspecified";
		return info.mediaType == MediaType::Video && isUnnamed && info.height >= 720 ? L":in_color_matrix=bt709" : L"";
	}

	std::wstring BuildVideoFilter(const MediaInfo& info, int width, int height, double framesPerSecond, bool colorManaged)
	{
		std::wstring filter;
		if (framesPerSecond > 0)
			filter += L"fps=" + GetRateText(framesPerSecond) + L",";

		bool toneMapHdr = colorManaged && info.isHdr;
		bool convertGamut = colorManaged && info.isHdr == false && NeedsColorManagedConversion(info);
		if (toneMapHdr)
		{
			/* HDR10 (PQ) and HLG are tone mapped to SDR Rec. 709 before GDI+ displays the frame. */
			filter += L"zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=hable:desat=0,zscale=t=bt709:m=bt709:r=tv,format=bgra,scale=";
		}
		else if (convertGamut)
		{
			filter += L"zscale=p=bt709:t=bt709:m=bt709:r=tv,format=bgra,scale=";
		}
		else
		{
			filter += L"scale=";
		}

		filter += std::to_wstring(width) + L":" + std::to_wstring(height) + L":flags=lanczos" + (toneMapHdr || convertGamut ? L"" : GetInputMatrixOption(info));
		if (toneMapHdr == false && convertGamut == false)
			filter += L",format=bgra";
		return filter;
	}

	double ClampSeekTime(const MediaInfo& info, double seconds)
	{
		double seek = std::max(0.0, seconds);
		if (info.durationSeconds > 0.2 && seek > info.durationSeconds - 0.05)
			seek = std::max(0.0, info.durationSeconds - 0.1);
		return seek;
	}

	bool GetPngEncoderClsid(CLSID& clsid)
	{
		UINT count = 0;
		UINT bytes = 0;
		if (Gdiplus::GetImageEncodersSize(&count, &bytes) != Gdiplus::Ok || count == 0 || bytes == 0)
			return false;

		std::vector<BYTE> storage(bytes);
		Gdiplus::ImageCodecInfo* codecs = (Gdiplus::ImageCodecInfo*)storage.data();
		if (Gdiplus::GetImageEncoders(count, bytes, codecs) != Gdiplus::Ok)
			return false;

		for (UINT i = 0; i < count; i++)
		{
			if (codecs[i].MimeType != nullptr && std::wcscmp(codecs[i].MimeType, L"image/png") == 0)
			{
				clsid = codecs[i].Clsid;
				return true;
			}
		}
		return false;
	}
}




namespace QuickCut
{
	using namespace MediaParts;

	/* Removes characters Windows does not allow in file names. */
	static std::wstring SanitizeFileName(const std::wstring& name)
	{
		std::wstring result;
		for (wchar_t character : name)
		{
			if (character == L'<' || character == L'>' || character == L':' || character == L'"' || character == L'/' || character == L'\\' || character == L'|' || character == L'?' || character == L'*' || character < 32)
				result.push_back(L'_');
			else
				result.push_back(character);
		}
		if (result.empty())
			result = L"QuickCut";
		return result;
	}
}




namespace QuickCut::MediaParts
{
	long long GetSizeOfFile(const std::wstring& path)
	{
		WIN32_FILE_ATTRIBUTE_DATA data = {};
		if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) == FALSE)
			return 0;
		return ((long long)data.nFileSizeHigh << 32) | data.nFileSizeLow;
	}

	double GetSeekLead(const std::wstring& path, double seconds)
	{
		static const wchar_t* const streams[] = { L".ts", L".mts", L".m2ts", L".m2t", L".tp", L".trp", L".mpg", L".mpeg", L".mpe", L".vob", L".mod", L".tod", L".m2p", L".evo" };
		static const wchar_t* const raw[] = { L".h264", L".264", L".avc", L".h265", L".265", L".hevc", L".vvc", L".266", L".mjpg", L".mjpeg", L".m1v", L".m2v", L".mpv", L".obu" };
		std::wstring extension = ExtensionOf(path);
		return ExtensionMatches(extension, raw) ? seconds : ExtensionMatches(extension, streams) ? std::min(seconds, 10.0) : 0.0;
	}

	std::wstring GetSeekOption(double seconds)
	{
		return seconds > 0.0005 ? L" -ss " + FormatNumber(seconds, L"%.4f") : L"";
	}

	std::wstring GetLeadFilter(double lead)
	{
		return lead > 0.0005 ? L"trim=start=" + FormatNumber(lead, L"%.4f") + L",setpts=PTS-STARTPTS," : L"";
	}

	bool IsSoftwareOnly(MediaVideoExportCodec codec)
	{
		return codec == MediaVideoExportCodec::VP9 || codec == MediaVideoExportCodec::ProRes;
	}



	std::wstring CreateMediaTempPath(const wchar_t* extension)
	{
		static std::atomic<unsigned long long> counter{ 0 };
		wchar_t tempDirectory[MAX_PATH] = {};
		DWORD length = GetTempPathW(MAX_PATH, tempDirectory);
		std::wstring directory = length > 0 ? std::wstring(tempDirectory, length) : L".";
		if (directory.empty() == false && directory.back() != L'\\' && directory.back() != L'/')
			directory.push_back(L'\\');
		unsigned long long id = ++counter;
		return directory + L"QuickCut_export_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64()) + L"_" + std::to_wstring(id) + extension;
	}

	std::wstring BuildLookSuffix(const ClipLook* look, int width, int height)
	{
		std::wstring filter = look != nullptr ? BuildLookFilter(*look, width, height, L"look") : L"";
		return filter.empty() ? L"" : L"," + filter;
	}

	std::wstring BuildRepairPrefix(const ClipSettings* settings, bool isStream)
	{
		std::wstring filter;
		if (settings != nullptr && settings->isDenoised)
			filter += L"hqdn3d=5:4:7:6,";
		if (settings != nullptr && settings->isDeflickered && isStream)
			filter += L"deflicker=size=7:mode=pm,";
		return filter;
	}

	std::wstring BuildSlowMotionFilter(const ClipSettings* settings, double frameRate, bool isPlayer)
	{
		if (settings == nullptr || settings->slowMotion == SlowMotion::Repeat || settings->ChangesTime() == false || (settings->speedCurve == SpeedCurve::None && settings->speed > 0.95f))
			return L"";

		bool isFlow = settings->slowMotion == SlowMotion::Flow && isPlayer == false;
		return L"format=yuv420p,minterpolate=fps=" + GetRateText(frameRate) + (isFlow ? L":mi_mode=mci:mc_mode=aobmc:vsbmc=1," : L":mi_mode=blend,");
	}

	int GetWaveformSize(const MediaInfo& info)
	{
		return (int)std::max(256.0, std::min(720000.0, info.durationSeconds * 100.0));
	}
	std::wstring FormatExportSeconds(double seconds)
	{
		wchar_t buffer[32] = {};
		swprintf_s(buffer, L"%.3f", std::max(0.0, seconds));
		return buffer;
	}
}




namespace QuickCut
{
	using namespace MediaParts;

	bool RunHiddenProcess(const std::wstring& commandLine, const std::atomic<bool>& isCanceled, const std::function<void(const std::string&)>& onOutput, const std::wstring& folder)
	{
		SECURITY_ATTRIBUTES security = {};
		security.nLength = sizeof(security);
		security.bInheritHandle = TRUE;
		HANDLE outputRead = nullptr;
		HANDLE outputWrite = nullptr;
		if (CreatePipe(&outputRead, &outputWrite, &security, 0) == FALSE)
			return false;

		SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);
		HANDLE nullInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		STARTUPINFOW startup = {};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = nullInput;
		startup.hStdOutput = outputWrite;
		startup.hStdError = outputWrite;
		std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
		mutableCommand.push_back(L'\0');
		PROCESS_INFORMATION process = {};
		BOOL isCreated = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, folder.empty() ? nullptr : folder.c_str(), &startup, &process);
		CloseHandle(outputWrite);
		if (nullInput != INVALID_HANDLE_VALUE)
			CloseHandle(nullInput);
		if (isCreated == FALSE)
		{
			CloseHandle(outputRead);
			return false;
		}

		/* The pipe is only looked at while there's something in it, so a cancel is noticed right away. */
		char buffer[8192];
		bool isRunning = true;
		while (isCanceled.load() == false)
		{
			DWORD available = 0;
			DWORD count = 0;
			bool isOpen = PeekNamedPipe(outputRead, nullptr, 0, nullptr, &available, nullptr) != FALSE;
			if (isOpen && available > 0 && ReadFile(outputRead, buffer, std::min((DWORD)sizeof(buffer), available), &count, nullptr))
			{
				if (onOutput)
					onOutput(std::string(buffer, count));
				continue;
			}
			if (isRunning == false)
				break;
			isRunning = WaitForSingleObject(process.hProcess, 30) == WAIT_TIMEOUT;
		}
		DWORD exitCode = 1;
		if (isCanceled.load())
		{
			TerminateProcess(process.hProcess, 1);
			WaitForSingleObject(process.hProcess, 3000);
		}
		else
			GetExitCodeProcess(process.hProcess, &exitCode);
		CloseHandle(process.hThread);
		CloseHandle(process.hProcess);
		CloseHandle(outputRead);
		return isCanceled.load() == false && exitCode == 0;
	}
}
