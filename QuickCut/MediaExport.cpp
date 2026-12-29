#include "Media.h"
#include "MediaParts.h"
#include "GraphicsCard.h"
#include "PictureScaling.h"
#include "Upscaler.h"

#include "Scene.h"

#include <condition_variable>
#include <deque>
#include <mutex>






/* The finished video: from the timeline to the arguments of FFmpeg. */
namespace QuickCut
{
	using namespace MediaParts;

	/* ------------------------------------------------------------------------------------------------------------------ */
	/* Small text, file and process helpers.                                                                              */
	/* ------------------------------------------------------------------------------------------------------------------ */

	static std::string WideToUtf8(const std::wstring& text)
	{
		int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
		std::string result((size_t)std::max(0, length), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), result.data(), length, nullptr, nullptr);
		return result;
	}

	/* 23.976, 29.97 and 59.94 are fractions, written as decimal numbers the sound would drift away from the picture. */
	static double GetExactRate(double rate)
	{
		double whole = std::round(rate);
		return std::fabs(rate - whole) > 0.001 && std::fabs(rate - whole * 1000.0 / 1001.0) < 0.01 ? whole * 1000.0 / 1001.0 : rate;
	}

	/* The encoder's own clock: one tick per frame. Variable rate output needs it, or NVENC's rate control thinks the frame rate is unknown. */
	static std::wstring GetEncoderTimeBase(double frameRate)
	{
		std::wstring rate = GetRateText(GetExactRate(frameRate));
		size_t slash = rate.find(L'/');
		return slash == std::wstring::npos ? L"1/" + rate : rate.substr(slash + 1) + L"/" + rate.substr(0, slash);
	}

	/* Reads the newest out_time_us value from the tail of the FFmpeg -progress file. */
	static bool ReadProgressSeconds(const std::wstring& path, double& outSeconds)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		LARGE_INTEGER size = {};
		if (GetFileSizeEx(file, &size) == FALSE || size.QuadPart <= 0)
		{
			CloseHandle(file);
			return false;
		}

		const long long chunkSize = 8192;
		long long start = std::max<long long>(0, size.QuadPart - chunkSize);
		LARGE_INTEGER position = {};
		position.QuadPart = start;
		SetFilePointerEx(file, position, nullptr, FILE_BEGIN);
		char buffer[8192] = {};
		DWORD read = 0;
		ReadFile(file, buffer, (DWORD)(size.QuadPart - start), &read, nullptr);
		CloseHandle(file);

		std::string text(buffer, read);
		size_t marker = text.rfind("out_time_us=");
		if (marker == std::string::npos)
			return false;
		size_t cursor = marker + 12;
		long long microseconds = 0;
		bool any = false;
		while (cursor < text.size() && text[cursor] >= '0' && text[cursor] <= '9')
		{
			microseconds = microseconds * 10 + (text[cursor] - '0');
			cursor++;
			any = true;
		}

		if (any == false)
			return false;
		outSeconds = (double)microseconds / 1000000.0;
		return true;
	}

	/* Runs FFmpeg with a -progress file, polls it for progress and supports cooperative cancellation. */
	static ProcessOutput RunProcessWithProgress(const std::wstring& commandLine, DWORD timeoutMs, const std::wstring& progressFilePath, double totalSeconds, const std::function<void(float)>& onProgress, std::atomic<bool>* cancel, const std::function<void(HANDLE, const std::atomic<bool>&)>& writeInput = nullptr)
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

		/* The frames of clips with settings are drawn here and written into the input of FFmpeg. */
		HANDLE nullInput = nullptr;
		HANDLE inputWrite = nullptr;
		if (writeInput)
		{
			if (CreatePipe(&nullInput, &inputWrite, &security, 1024 * 1024) != FALSE)
				SetHandleInformation(inputWrite, HANDLE_FLAG_INHERIT, 0);
		}
		else
			nullInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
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
			if (inputWrite != nullptr)
				CloseHandle(inputWrite);
			return result;
		}

		result.started = true;
		std::atomic<bool> isEnded{ false };
		std::thread inputWriter;
		if (inputWrite != nullptr)
		{
			inputWriter = std::thread([&writeInput, &isEnded, inputWrite]()
			{
				writeInput(inputWrite, isEnded);
				CloseHandle(inputWrite);
			});
		}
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

		ULONGLONG startClock = GetTickCount64();
		while (true)
		{
			DWORD wait = WaitForSingleObject(process.hProcess, 100);
			if (wait == WAIT_OBJECT_0)
				break;

			if (cancel != nullptr && cancel->load())
			{
				result.cancelled = true;
				TerminateProcess(process.hProcess, 1);
				WaitForSingleObject(process.hProcess, 5000);
				break;
			}

			if (GetTickCount64() - startClock >= timeoutMs)
			{
				result.timedOut = true;
				TerminateProcess(process.hProcess, 1);
				WaitForSingleObject(process.hProcess, 5000);
				break;
			}

			if (onProgress && totalSeconds > 0.05 && progressFilePath.empty() == false)
			{
				double encodedSeconds = 0.0;
				if (ReadProgressSeconds(progressFilePath, encodedSeconds))
				{
					float fraction = (float)(encodedSeconds / totalSeconds);
					onProgress(std::max(0.0f, std::min(0.99f, fraction)));
				}
			}
		}

		isEnded.store(true);
		if (inputWriter.joinable())
			inputWriter.join();
		outputReader.join();
		errorReader.join();

		DWORD exitCode = 0;
		if (GetExitCodeProcess(process.hProcess, &exitCode) != FALSE)
			result.exitCode = exitCode;
		if (result.cancelled)
			result.exitCode = 1;

		CloseHandle(outputRead);
		CloseHandle(errorRead);
		CloseHandle(process.hThread);
		CloseHandle(process.hProcess);
		return result;
	}

	/* Composites transparent pixels onto black and makes the frame opaque, used for still images in exports. */
	static void FlattenFrameAlphaOnBlack(MediaDecodedFrame& frame)
	{
		for (size_t i = 0; i + 3 < frame.pixels.size(); i += 4)
		{
			BYTE alpha = frame.pixels[i + 3];
			if (alpha == 255)
				continue;
			frame.pixels[i] = (BYTE)((frame.pixels[i] * alpha + 127) / 255);
			frame.pixels[i + 1] = (BYTE)((frame.pixels[i + 1] * alpha + 127) / 255);
			frame.pixels[i + 2] = (BYTE)((frame.pixels[i + 2] * alpha + 127) / 255);
			frame.pixels[i + 3] = 255;
		}
	}

	static std::wstring GetExportEncoderId(MediaHardwareEncoder family, MediaVideoExportCodec codec)
	{
		switch (family)
		{
			case MediaHardwareEncoder::Nvenc: return codec == MediaVideoExportCodec::H264 ? L"h264_nvenc" : (codec == MediaVideoExportCodec::HEVC ? L"hevc_nvenc" : L"av1_nvenc");
			case MediaHardwareEncoder::Qsv: return codec == MediaVideoExportCodec::H264 ? L"h264_qsv" : (codec == MediaVideoExportCodec::HEVC ? L"hevc_qsv" : L"av1_qsv");
			case MediaHardwareEncoder::Amf: return codec == MediaVideoExportCodec::H264 ? L"h264_amf" : (codec == MediaVideoExportCodec::HEVC ? L"hevc_amf" : L"av1_amf");
			case MediaHardwareEncoder::MediaFoundation: return codec == MediaVideoExportCodec::H264 ? L"h264_mf" : (codec == MediaVideoExportCodec::HEVC ? L"hevc_mf" : L"av1_mf");
			default: break;
		}
		switch (codec)
		{
			case MediaVideoExportCodec::H264: return L"libx264";
			case MediaVideoExportCodec::HEVC: return L"libx265";
			case MediaVideoExportCodec::VP9: return L"libvpx-vp9";
			case MediaVideoExportCodec::ProRes: return L"prores_ks";
			default: return L"libaom-av1";
		}
	}

	static std::wstring GetExportEncoderLabel(MediaHardwareEncoder family)
	{
		switch (family)
		{
			case MediaHardwareEncoder::Nvenc: return L"NVENC";
			case MediaHardwareEncoder::Qsv: return L"Quick Sync";
			case MediaHardwareEncoder::Amf: return L"AMF";
			case MediaHardwareEncoder::MediaFoundation: return L"Media Foundation";
			default: return Tr(L"Software");
		}
	}

	static std::wstring GetExportCodecLabel(MediaVideoExportCodec codec)
	{
		switch (codec)
		{
			case MediaVideoExportCodec::HEVC: return L"HEVC (H.265)";
			case MediaVideoExportCodec::AV1: return L"AV1";
			case MediaVideoExportCodec::VP9: return L"VP9";
			case MediaVideoExportCodec::ProRes: return L"ProRes";
			default: return L"H.264";
		}
	}

	static std::wstring GetColorFormat(MediaExportColor color)
	{
		return color == MediaExportColor::Sdr ? L"yuv420p" : L"yuv420p10le";
	}

	static std::wstring GetColorTransfer(MediaExportColor color)
	{
		return color == MediaExportColor::Hdr10 ? L"smpte2084" : color == MediaExportColor::Hlg ? L"arib-std-b67" : L"bt709";
	}

	static std::wstring GetColorTag(MediaExportColor color)
	{
		bool isHdr = color >= MediaExportColor::Hdr10;
		return L"setparams=color_primaries=" + std::wstring(isHdr ? L"bt2020" : L"bt709") + L":color_trc=" + GetColorTransfer(color) + L":colorspace=" + (isHdr ? L"bt2020nc" : L"bt709") + L":range=tv";
	}

	/* Puts a usual picture into an HDR video. White gets the 203 nits that are recommended for it, so it isn't blinding. */
	static std::wstring GetColorLift(MediaExportColor color, bool hasAlpha = false)
	{
		if (color < MediaExportColor::Hdr10)
			return L"";
		return std::wstring(L",zscale=t=linear:npl=100,format=") + (hasAlpha ? L"gbrapf32le" : L"gbrpf32le") + L",zscale=p=bt2020:t=" + GetColorTransfer(color) + L":m=bt2020nc:r=tv:npl=203,format=" + (hasAlpha ? L"yuva420p10le" : L"yuv420p10le") + L"," + GetColorTag(color);
	}

	/* Returns the FFmpeg encoder options for a family and the bitrate/codec settings of the export. */
	static std::wstring BuildExportEncoderArguments(MediaHardwareEncoder family, const MediaExportSettings& settings)
	{
		MediaVideoExportCodec codec = settings.codec;
		std::wstring encoder = GetExportEncoderId(family, codec);
		std::wstring arguments = L" -c:v " + encoder;
		bool isDeep = settings.color != MediaExportColor::Sdr;
		std::wstring pixels = L" -pix_fmt " + GetColorFormat(settings.color);
		std::wstring x265 = L" -x265-params log-level=error";
		if (settings.color >= MediaExportColor::Hdr10)
			x265 += L":repeat-headers=1:colorprim=bt2020:colormatrix=bt2020nc:transfer=" + GetColorTransfer(settings.color) + (settings.color == MediaExportColor::Hdr10 ? L":hdr10=1:max-cll=1000,400" : L"");
		if (isDeep && family != MediaHardwareEncoder::Software)
			arguments += std::wstring(L" -pix_fmt p010le") + (codec == MediaVideoExportCodec::HEVC ? L" -profile:v main10" : L"");
		auto hevcTag = [codec]() { return codec == MediaVideoExportCodec::HEVC ? std::wstring(L" -tag:v hvc1") : std::wstring(L""); };
		int bitrateMode = std::max(0, std::min(3, settings.bitrateMode));

		/* A custom bitrate is either fixed (CBR) or a range from the lower to the upper end; the target is the middle of a range. */
		int customLow = std::max(100, std::min(500000, settings.customBitRateKbps));
		int customHigh = std::max(0, std::min(500000, settings.customBitRateMaxKbps));
		bool customRange = settings.customCbr == false && customHigh > customLow;
		int customTarget = customRange ? (customLow + customHigh) / 2 : customLow;
		int customMaximum = settings.customCbr ? customLow : customRange ? customHigh : std::min(500000, customLow * 3 / 2);
		int customBuffer = customRange ? customHigh * 2 : customLow * 2;
		std::wstring customRateControl = L" -b:v " + std::to_wstring(customTarget) + L"k -maxrate " + std::to_wstring(customMaximum) + L"k -bufsize " + std::to_wstring(customBuffer) + L"k";
		if (settings.customCbr || customRange)
			customRateControl += L" -minrate " + std::to_wstring(customLow) + L"k";

		if (codec == MediaVideoExportCodec::ProRes)
		{
			/* It has fixed bitrates: 422 LT, 422 and 422 HQ. */
			int profile = bitrateMode == 0 ? 1 : bitrateMode == 1 ? 2 : 3;
			return arguments + L" -profile:v " + std::to_wstring(profile) + L" -vendor apl0 -pix_fmt yuv422p10le";
		}
		if (codec == MediaVideoExportCodec::VP9)
		{
			arguments += L" -row-mt 1 -tile-columns 2 -deadline good -cpu-used 3 -pix_fmt yuv420p";
			if (bitrateMode == 3)
				return arguments + customRateControl;
			int targetKbps = GetMediaExportTargetBitrateKbps(codec, settings.width, settings.height, settings.frameRate, bitrateMode);
			return arguments + L" -b:v " + std::to_wstring(targetKbps) + L"k -maxrate " + std::to_wstring(targetKbps * 3 / 2) + L"k -bufsize " + std::to_wstring(targetKbps * 2) + L"k";
		}

		if (bitrateMode == 3)
		{
			bool cbr = settings.customCbr;
			if (family == MediaHardwareEncoder::Nvenc)
			{
				arguments += L" -preset p4 -rc " + (cbr ? std::wstring(L"cbr") : std::wstring(L"vbr")) + customRateControl;
				arguments += hevcTag();
				return arguments;
			}

			if (family == MediaHardwareEncoder::Software)
			{
				if (codec == MediaVideoExportCodec::H264)
				{
					arguments += (settings.isQuick ? L" -preset superfast" : L" -preset medium") + customRateControl;
					if (cbr)
						arguments += L" -x264-params nal-hrd=cbr";
					arguments += pixels;
				}
				else if (codec == MediaVideoExportCodec::HEVC)
				{
					arguments += L" -preset medium" + customRateControl + x265 + pixels;
					arguments += hevcTag();
				}
				else
				{
					arguments += L" -cpu-used 6" + customRateControl + pixels;
				}
				return arguments;
			}

			if (family == MediaHardwareEncoder::Qsv)
				arguments += L" -preset medium";
			else if (family == MediaHardwareEncoder::Amf)
				arguments += codec == MediaVideoExportCodec::AV1 ? L" -quality 80" : L" -quality 2";
			else
				arguments += L" -quality 80";
			arguments += customRateControl;
			arguments += hevcTag();
			return arguments;
		}

		/* Lower = 2 (low quality preset), recommended = 1, higher = 0 (high quality preset). */
		int quality = bitrateMode == 0 ? 2 : (bitrateMode == 2 ? 0 : 1);
		int targetKbps = GetMediaExportTargetBitrateKbps(codec, settings.width, settings.height, settings.frameRate, bitrateMode);
		std::wstring rateControl = L" -b:v " + std::to_wstring(targetKbps) + L"k -maxrate " + std::to_wstring(targetKbps * 3 / 2) + L"k -bufsize " + std::to_wstring(targetKbps * 2) + L"k";
		if (family == MediaHardwareEncoder::Nvenc)
		{
			/* The encoder is much faster than the frames come in, so the slower presets cost nothing and keep the picture cleaner. */
			const wchar_t* preset = quality == 2 ? L"p4" : (quality == 0 ? L"p6" : L"p5");
			arguments += L" -preset " + std::wstring(preset) + L" -rc vbr" + rateControl;
			arguments += hevcTag();
			return arguments;
		}

		if (family == MediaHardwareEncoder::Software)
		{
			/* Software encoders get the same target bitrate as the graphics card, so every codec has the same quality level. */
			if (codec == MediaVideoExportCodec::H264)
			{
				arguments += (settings.isQuick ? L" -preset superfast" : L" -preset medium") + rateControl + pixels;
			}
			else if (codec == MediaVideoExportCodec::HEVC)
			{
				arguments += L" -preset medium" + rateControl + x265 + pixels;
				arguments += hevcTag();
			}
			else
			{
				arguments += L" -cpu-used 6" + rateControl + pixels;
			}
			return arguments;
		}

		if (family == MediaHardwareEncoder::Qsv)
		{
			arguments += L" -preset medium" + rateControl;
		}
		else if (family == MediaHardwareEncoder::Amf)
		{
			arguments += rateControl;
			arguments += codec == MediaVideoExportCodec::AV1 ? L" -quality 80" : L" -quality 2";
		}
		else
		{
			arguments += rateControl + L" -quality 80";
		}
		arguments += hevcTag();
		return arguments;
	}

	/* Builds the scale/look/pad/fps/trim filter chain of one video or still image clip. Everything becomes BT.709, so clips with different colors fit together. */
	static std::wstring BuildExportVideoChain(const MediaInfo& info, const ClipLook& look, int width, int height, double frameRate, double duration, int index, MediaExportColor color)
	{
		/* An HDR file goes into an HDR video without a detour. Looks are made for usual colors, with one the clip is lifted afterwards. */
		std::wstring chain;
		std::wstring format = GetColorFormat(color);
		bool isKept = color >= MediaExportColor::Hdr10 && info.isHdr && look.ChangesPicture() == false;
		if (isKept)
			chain += L"zscale=p=bt2020:t=" + GetColorTransfer(color) + L":m=bt2020nc:r=tv:npl=1000,format=yuv420p10le,";
		else if (info.isHdr)
			chain += L"zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=hable:desat=0,zscale=t=bt709:m=bt709:r=tv,format=" + format + L",";
		else if (NeedsColorManagedConversion(info))
			chain += L"zscale=p=bt709:t=bt709:m=bt709:r=tv,format=" + format + L",";

		int fittedWidth = 0;
		int fittedHeight = 0;
		double scale = std::min((double)width / std::max(1, info.width), (double)height / std::max(1, info.height));
		fittedWidth = std::max(2, std::min(width, (int)std::lround(info.width * scale / 2.0) * 2));
		fittedHeight = std::max(2, std::min(height, (int)std::lround(info.height * scale / 2.0) * 2));
		if (info.width <= 0 || info.height <= 0)
		{
			fittedWidth = width;
			fittedHeight = height;
		}

		std::wstring matrix = isKept ? L":in_color_matrix=bt2020" : info.isHdr || NeedsColorManagedConversion(info) ? L"" : GetInputMatrixOption(info);
		chain += L"scale=" + std::to_wstring(fittedWidth) + L":" + std::to_wstring(fittedHeight) + L":flags=lanczos";
		std::wstring lookFilter = BuildLookFilter(look, fittedWidth, fittedHeight, L"c" + std::to_wstring(index));
		if (lookFilter.empty() == false)
			chain += matrix + L"," + lookFilter + L",scale=iw:ih:out_color_matrix=bt709:out_range=tv,format=" + format;
		else
			chain += matrix + (isKept ? L":out_color_matrix=bt2020" : L":out_color_matrix=bt709") + L":out_range=tv,format=" + format;

		chain += L",pad=" + std::to_wstring(width) + L":" + std::to_wstring(height) + L":(ow-iw)/2:(oh-ih)/2:color=black,setsar=1";
		chain += L"," + GetColorTag(isKept ? color : MediaExportColor::Sdr) + (isKept ? L"" : GetColorLift(color));
		chain += L",fps=" + GetRateText(frameRate) + L",format=" + format;
		chain += L",trim=duration=" + FormatExportSeconds(duration) + L",setpts=PTS-STARTPTS[v" + std::to_wstring(index) + L"]";
		return chain;
	}

	/* Builds the 48 kHz stereo audio chain; silent clips and gaps use an anullsrc source. */
	static std::wstring BuildExportAudioChain(const std::wstring& source, double duration, int index, const std::wstring& filter = L"")
	{
		std::wstring chain = source.empty() == false ? source : L"anullsrc=r=48000:cl=stereo,";
		std::wstring seconds = FormatExportSeconds(duration);
		if (filter.empty() == false)
			chain += filter + L",";
		chain += L"aresample=48000,aformat=sample_fmts=fltp:sample_rates=48000:channel_layouts=stereo,atrim=duration=" + seconds + L",asetpts=PTS-STARTPTS,apad=whole_dur=" + seconds + L"[a" + std::to_wstring(index) + L"]";
		return chain;
	}

	/* Windows takes no more than 32767 letters in a command, so long filters are read from a file. */
	static std::wstring GetFilterOption(const std::wstring& filter, std::vector<std::wstring>& temporaryFiles)
	{
		if (filter.size() < 12000)
			return L" -filter_complex " + QuoteArgument(filter);

		std::wstring path = CreateMediaTempPath(L".filter");
		HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return L" -filter_complex " + QuoteArgument(filter);

		std::string bytes = WideToUtf8(filter);
		DWORD written = 0;
		WriteFile(file, bytes.data(), (DWORD)bytes.size(), &written, nullptr);
		CloseHandle(file);
		temporaryFiles.push_back(path);
		return L" -/filter_complex " + QuoteArgument(path);
	}

	/* Sends a small copy of the picture to the export window. */
	using ExportPreviewCallback = std::function<void(const std::vector<BYTE>&, int, int, double)>;

	static void SendExportPreview(const ExportPreviewCallback& onPreview, const std::vector<BYTE>& pixels, int width, int height, double seconds)
	{
		if (!onPreview || width <= 0 || height <= 0)
			return;

		const int maximumWidth = 480;
		const int maximumHeight = 270;
		double scale = std::min(1.0, std::min((double)maximumWidth / width, (double)maximumHeight / height));
		int smallWidth = std::max(2, (int)std::lround(width * scale) & ~1);
		int smallHeight = std::max(2, (int)std::lround(height * scale) & ~1);
		if (smallWidth >= width && smallHeight >= height)
		{
			onPreview(pixels, width, height, seconds);
			return;
		}

		std::vector<BYTE> reduced;
		ScalePicture(ScalingKernel::Bilinear, pixels, width, height, reduced, smallWidth, smallHeight);
		onPreview(reduced, smallWidth, smallHeight, seconds);
	}

	/* Draws the timeline at a time for the export window, when FFmpeg makes the video by itself. */
	static void RenderExportPreviewFrame(const Scene& scene, double seconds, int width, int height, std::vector<BYTE>& canvas)
	{
		SceneRenderer renderer;
		std::vector<std::shared_ptr<const MediaDecodedFrame>> kept;
		renderer.Render(scene, seconds, width, height, [&](const SceneVisual& visual, double time) -> const MediaDecodedFrame*
		{
			if (visual.asset == nullptr)
				return nullptr;
			double local = std::max(0.0, std::min(visual.durationSeconds, time - visual.startSeconds));
			ClipLook look = visual.look->At(local);
			MediaDecodedFrame frame;
			if (DecodeMediaFrame(visual.asset->info.path, visual.asset->info, visual.ToFile(local), width, height, frame, nullptr, true, &look, visual.settings) == false)
				return nullptr;
			kept.push_back(std::make_shared<MediaDecodedFrame>(std::move(frame)));
			return kept.back().get();
		}, canvas);
	}

	struct ExportPreviewThread
	{
		std::atomic<bool> isStopped{ false };
		std::thread worker;

		~ExportPreviewThread()
		{
			isStopped.store(true);
			if (worker.joinable())
				worker.join();
		}
	};

	/* While FFmpeg draws the video by itself, this thread draws the timeline at the time that's being encoded. */
	static void StartExportPreviewThread(ExportPreviewThread& thread, const Scene* scene, const ExportPreviewCallback& onPreview, const std::atomic<float>& progress, const std::atomic<bool>* cancel, int width, int height, double duration)
	{
		thread.worker = std::thread([&thread, scene, onPreview, &progress, cancel, width, height, duration]()
		{
			SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
			double aspect = (double)width / std::max(1, height);
			int previewWidth = 480;
			int previewHeight = std::max(2, (int)std::lround(previewWidth / std::max(0.2, aspect)) & ~1);
			if (previewHeight > 270)
			{
				previewHeight = 270;
				previewWidth = std::max(2, (int)std::lround(previewHeight * aspect) & ~1);
			}
			std::vector<BYTE> canvas;
			double lastTime = -1000.0;
			while (thread.isStopped.load() == false && (cancel == nullptr || cancel->load() == false))
			{
				double part = std::max(0.0, std::min(1.0, (double)progress.load()));
				double time = std::min(std::max(0.0, duration - 0.001), part * duration);
				if (lastTime < -100.0 || std::fabs(time - lastTime) >= 0.02)
				{
					lastTime = time;
					RenderExportPreviewFrame(*scene, time, previewWidth, previewHeight, canvas);
					if (thread.isStopped.load() == false)
						SendExportPreview(onPreview, canvas, previewWidth, previewHeight, time);
				}
				/* A picture a few times a second is enough; every preview costs a decoder run that the export could use. */
				Sleep(300);
			}
		});
	}

	/* The inputs and the filter graph of an export. Its last labels are [vout] and, with sound, [aout]. */
	struct ExportGraph
	{
		std::vector<std::wstring> inputArguments;
		std::vector<std::wstring> temporaryFiles;
		std::wstring filterComplex;
		double totalDuration = 0.0;
		double progressDuration = 0.0; // What FFmpeg's out_time is measured against; shorter than the total when a long black end is made of a few slow frames.
		bool isVariableRate = false; // A long black end is written as a few slow frames; FFmpeg must keep their times.
		std::wstring error;
		std::function<void(HANDLE, const std::atomic<bool>&)> writeFrames; // Only when ClipRenderer draws the video.
		std::shared_ptr<std::wstring> failure; // Why no more pictures came from writeFrames.

		~ExportGraph()
		{
			for (const std::wstring& file : this->temporaryFiles)
				DeleteFileW(file.c_str());
		}
	};

	struct ExportSegment
	{
		double duration = 0.0;
		LookTransition transition = LookTransition::None;
		double transitionSeconds = 0.0;
	};

	static std::wstring BuildBlackVideo(int width, int height, double frameRate, double duration, MediaExportColor color)
	{
		return L"color=c=black:s=" + std::to_wstring(width) + L"x" + std::to_wstring(height) + L":r=" + GetRateText(frameRate) + L",trim=duration=" + FormatExportSeconds(duration) + L",setpts=PTS-STARTPTS,setsar=1,format=" + GetColorFormat(color) + L"," + GetColorTag(color);
	}

	/*
		Joins the segments one after another. A transition plays half before and half after the cut: the end of the joined part is held
		for the first half, the beginning of the new segment is held for the second one, so no clip gets shorter or moves.
	*/
	static std::wstring BuildExportVideoJoin(const std::vector<ExportSegment>& segments, int width, int height, double frameRate, MediaExportColor color)
	{
		bool hasTransitions = false;
		for (size_t i = 1; i < segments.size(); i++)
			hasTransitions = hasTransitions || (segments[i].transition != LookTransition::None && segments[i].transitionSeconds >= 0.04);
		std::wstring filter;
		if (hasTransitions == false)
		{
			for (size_t i = 0; i < segments.size(); i++)
				filter += L"[v" + std::to_wstring(i) + L"]";
			return filter + L"concat=n=" + std::to_wstring(segments.size()) + L":v=1:a=0[vjoined]";
		}

		std::wstring rate = L"fps=" + GetRateText(frameRate) + L",settb=AVTB";
		std::wstring joined = L"[v0]";
		double end = segments.front().duration;
		for (size_t i = 0; i < segments.size(); i++)
		{
			std::wstring number = std::to_wstring(i);
			const ExportSegment& segment = segments[i];
			std::wstring output = i + 1 < segments.size() ? L"[j" + number + L"]" : L"[vjoined]";
			double longest = i > 0 ? 2.0 * std::min(segment.duration, segments[i - 1].duration) * 0.95 : 0.0;
			double seconds = std::min(segment.transitionSeconds, longest);

			if (i > 0 && (segment.transition == LookTransition::ThroughBlack || segment.transition == LookTransition::ThroughWhite) && seconds >= 0.04)
			{
				/* Through a color: the joined part fades to it up to the cut, the new one fades from it after the cut, so the middle is right at the cut. */
				double half = seconds * 0.5;
				std::wstring middle = segment.transition == LookTransition::ThroughBlack ? L"black" : L"white";
				filter += joined + L"fps=" + GetRateText(frameRate) + L",settb=AVTB,fade=t=out:st=" + FormatExportSeconds(std::max(0.0, end - half)) + L":d=" + FormatExportSeconds(half) + L":color=" + middle + L"[pf" + number + L"];";
				filter += L"[v" + number + L"]fps=" + GetRateText(frameRate) + L",settb=AVTB,fade=t=in:st=0:d=" + FormatExportSeconds(half) + L":color=" + middle + L"[qf" + number + L"];";
				filter += L"[pf" + number + L"][qf" + number + L"]concat=n=2:v=1:a=0" + output + L";";
			}
			else if (i > 0 && segment.transition != LookTransition::None && seconds >= 0.04)
			{
				double half = seconds * 0.5;
				filter += joined + L"tpad=stop_mode=clone:stop_duration=" + FormatExportSeconds(half + 0.5) + L"," + rate + L"[p" + number + L"];";
				filter += L"[v" + number + L"]" + rate + L",tpad=start_mode=clone:start_duration=" + FormatExportSeconds(half) + L"[q" + number + L"];";
				filter += L"[p" + number + L"][q" + number + L"]xfade=transition=" + GetTransitionFilterName(segment.transition) + L":duration=" + FormatExportSeconds(seconds) + L":offset=" + FormatExportSeconds(end - half) + L",format=yuv420p" + output + L";";
			}
			else if (i == 0)
			{
				filter += L"[v0]null" + output + L";";
			}
			else
			{
				filter += joined + L"[v" + number + L"]concat=n=2:v=1:a=0" + output + L";";
			}

			joined = output;
			if (i > 0)
				end += segment.duration;
		}

		filter.pop_back();
		return filter;
	}

	/* Paints the texts and stickers into PNG files. FFmpeg plays them like a slide show, so any number of them is a single input. */
	static bool WriteExportOverlays(const std::vector<MediaExportOverlay>& overlays, int width, int height, ExportGraph& graph, std::wstring& listPath)
	{
		CLSID pngClsid = {};
		if (GetPngEncoderClsid(pngClsid) == false)
			return false;

		std::string list = "ffconcat version 1.0\n";
		std::wstring emptyFile;
		std::wstring lastFile;
		auto addFile = [&list](const std::wstring& file) { list += "file '" + WideToUtf8(file.substr(file.find_last_of(L"\\/") + 1)) + "'\n"; };
		for (const MediaExportOverlay& overlay : overlays)
		{
			std::wstring file = overlay.isEmpty ? emptyFile : L"";
			if (file.empty())
			{
				Gdiplus::Bitmap canvas(width, height, PixelFormat32bppARGB);
				{
					Gdiplus::Graphics graphics(&canvas);
					graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
					if (overlay.isEmpty == false && overlay.paint)
						overlay.paint(graphics, width, height);
				}

				file = CreateMediaTempPath(L".png");
				if (canvas.Save(file.c_str(), &pngClsid, nullptr) != Gdiplus::Ok)
					return false;

				graph.temporaryFiles.push_back(file);
				if (overlay.isEmpty)
					emptyFile = file;
			}

			addFile(file);
			list += "duration " + WideToUtf8(FormatExportSeconds(overlay.durationSeconds)) + "\n";
			lastFile = file;
		}

		/* The duration of the last file only counts when another one follows. */
		addFile(lastFile);

		listPath = CreateMediaTempPath(L".ffconcat");
		HANDLE file = CreateFileW(listPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		graph.temporaryFiles.push_back(listPath);
		DWORD written = 0;
		bool isWritten = WriteFile(file, list.data(), (DWORD)list.size(), &written, nullptr) && written == list.size();
		CloseHandle(file);
		return isWritten;
	}

	/* The clip's size in the video and, when it's enlarged, as many of the file's pixels as there are. */
	static void GetExportDecodeSize(const MediaInfo& info, const ClipSettings& settings, int width, int height, int& decodeWidth, int& decodeHeight)
	{
		decodeWidth = width;
		decodeHeight = height;
		if (info.width <= 0 || info.height <= 0)
			return;

		double fit = std::min((double)width / info.width, (double)height / info.height);
		double scale = std::max(fit, std::min(1.0, fit * GetClipDecodeScale(settings)));
		decodeWidth = std::max(2, (int)std::lround(info.width * scale / 2.0) * 2);
		decodeHeight = std::max(2, (int)std::lround(info.height * scale / 2.0) * 2);
		if (scale <= fit)
		{
			decodeWidth = std::min(width, decodeWidth);
			decodeHeight = std::min(height, decodeHeight);
		}
	}

	/* Whether the card can draw every look of the scene itself, so the decoders don't need FFmpeg's slow effect filters. */
	static bool SceneLooksFitCard(const Scene& scene)
	{
		auto fits = [](const ClipLook& look)
		{
			if (look.ChangesPicture() == false)
				return true;
			ColorMatrix matrix;
			float grain = 0.0f;
			float vignette = 0.0f;
			return GetCardLookParts(look, 0.0, matrix, grain, vignette);
		};
		for (const EditorTimelineClip& clip : scene.clips)
		{
			if (fits(clip.look) == false)
				return false;
		}
		for (const TimelineItem& item : scene.items)
		{
			if (item.kind == TimelineItemKind::Clip && fits(item.look) == false)
				return false;
		}
		return true;
	}

	/* Whether a look has an effect that FFmpeg makes slowly at full size but the card draws in passing. */
	static bool SceneHasSlowCardLook(const Scene& scene)
	{
		auto check = [](const ClipLook& look)
		{
			if (look.ChangesPicture() == false)
				return false;
			ColorMatrix matrix;
			float grain = 0.0f;
			float vignette = 0.0f;
			if (GetCardLookParts(look, 0.0, matrix, grain, vignette) == false)
				return false;
			for (LookEffect effect : look.effects)
			{
				if (IsCardLookEffect(effect))
					return true;
			}
			return false;
		};
		for (const EditorTimelineClip& clip : scene.clips)
		{
			if (clip.HasPicture() && check(clip.look))
				return true;
		}
		for (const TimelineItem& item : scene.items)
		{
			if (item.kind == TimelineItemKind::Clip && check(item.look))
				return true;
		}
		return false;
	}

	/*
		Draws the whole video frame by frame and writes it to FFmpeg, which only encodes it. Used as soon as something needs more than FFmpeg's own filters.
		A file is only open while its clip is shown, so long timelines don't need more memory than short ones.
	*/
	class TimelineFrameWriter
	{
	private:
		struct OpenClip
		{
			MediaPipeReader reader;
			MediaDecodedFrame frame;
			std::vector<BYTE> incoming;
			long long nextFrame = 0;
			bool isEnded = false;
			std::wstring temporaryFile;
			std::unique_ptr<FrameEnhancer> enhancer;
			std::unique_ptr<FrameDoubler> doubler;
			std::vector<BYTE> following; // The picture of the file while the one made before it is shown.
			std::wstring hardwareMethod; // Empty when the file is decoded by the processor.

			/* Reading a frame takes longer than the pipe buffer, so a thread keeps the next ones in memory while the current one is drawn. */
			std::thread prefetchThread;
			std::mutex queueMutex;
			std::condition_variable queueWake;
			std::deque<std::vector<BYTE>> queue;
			std::vector<std::vector<BYTE>> spare;
			size_t frameBytes = 0;
			bool prefetchStop = false;
			bool prefetchDone = false;

			void PrefetchLoop()
			{
				for (;;)
				{
					std::vector<BYTE> buffer;
					{
						std::unique_lock<std::mutex> lock(queueMutex);
						queueWake.wait(lock, [this]() { return prefetchStop || queue.size() < 2; });
						if (prefetchStop)
							return;
						if (spare.empty() == false)
						{
							buffer = std::move(spare.back());
							spare.pop_back();
						}
					}
					if (buffer.size() != frameBytes)
						buffer.resize(frameBytes);
					if (reader.Read(buffer.data(), frameBytes) == false)
					{
						{
							std::lock_guard<std::mutex> lock(queueMutex);
							prefetchDone = true;
							if (buffer.size() == frameBytes && spare.size() < 2)
								spare.push_back(std::move(buffer));
						}
						queueWake.notify_all();
						return;
					}
					{
						std::lock_guard<std::mutex> lock(queueMutex);
						queue.push_back(std::move(buffer));
					}
					queueWake.notify_all();
				}
			}

			void StartPrefetch()
			{
				StopPrefetch();
				frameBytes = incoming.size();
				if (frameBytes == 0)
				{
					prefetchDone = true;
					return;
				}
				prefetchStop = false;
				prefetchDone = false;
				prefetchThread = std::thread([this]() { PrefetchLoop(); });
			}

			void StopPrefetch()
			{
				if (prefetchThread.joinable() == false)
					return;
				{
					std::lock_guard<std::mutex> lock(queueMutex);
					prefetchStop = true;
				}
				queueWake.notify_all();
				reader.Cancel();
				prefetchThread.join();
				std::lock_guard<std::mutex> lock(queueMutex);
				queue.clear();
				spare.clear();
			}

			/* Waits for the next decoded frame; false when the file ended or the reader was stopped. */
			bool TakeFrame(std::vector<BYTE>& target)
			{
				std::unique_lock<std::mutex> lock(queueMutex);
				queueWake.wait(lock, [this]() { return prefetchStop || queue.empty() == false || prefetchDone; });
				if (queue.empty())
					return false;
				if (target.size() == frameBytes && spare.size() < 2)
					spare.push_back(std::move(target));
				target = std::move(queue.front());
				queue.pop_front();
				lock.unlock();
				queueWake.notify_all();
				return true;
			}

			~OpenClip()
			{
				StopPrefetch();
				this->reader.Stop();
				if (this->temporaryFile.empty() == false)
					DeleteFileW(this->temporaryFile.c_str());
			}
		};

		const Scene& scene;
		int width = 0;
		int height = 0;
		double frameRate = 30.0;
		SceneRenderer renderer;
		std::shared_ptr<GraphicsCard> card;
		std::map<int, std::unique_ptr<OpenClip>> openClips;
		ExportPreviewCallback onPreview;

		void Open(const SceneVisual& visual, OpenClip& clip, bool allowHardware = true)
		{
			clip.StopPrefetch();
			clip.reader.Stop();
			clip.frame = MediaDecodedFrame();
			clip.following.clear();
			clip.nextFrame = 0;
			clip.isEnded = false;
			clip.hardwareMethod.clear();
			clip.enhancer.reset();
			clip.doubler.reset();
			const MediaInfo& info = visual.asset->info;
			const ClipSettings& settings = *visual.settings;
			GetExportDecodeSize(info, settings, this->width, this->height, clip.frame.width, clip.frame.height);
			int decodeWidth = clip.frame.width;
			int decodeHeight = clip.frame.height;
			if (FrameEnhancer::GetSourceSize(settings, info.width, info.height, clip.frame.width, clip.frame.height, decodeWidth, decodeHeight))
				clip.enhancer = std::make_unique<FrameEnhancer>(settings, decodeWidth, decodeHeight, clip.frame.width, clip.frame.height, this->frameRate);
			else
			{
				decodeWidth = clip.frame.width;
				decodeHeight = clip.frame.height;
			}
			double decodeRate = this->frameRate;
			if (info.mediaType == MediaType::Video && FrameEnhancer::CanDouble(settings, info.frameRate, settings.speed, this->frameRate))
			{
				decodeRate = this->frameRate / 2.0;
				clip.doubler = std::make_unique<FrameDoubler>(decodeWidth, decodeHeight, decodeRate);
			}
			clip.incoming.resize((size_t)decodeWidth * decodeHeight * 4);
			std::wstring rate = GetRateText(decodeRate);
			std::wstring input = L" -i " + QuoteArgument(info.path);
			std::wstring prefix = BuildRepairPrefix(&settings, true);
			if (info.mediaType == MediaType::Image && info.isAnimated == false)
			{
				MediaDecodedFrame picture;
				if (DecodeMediaFrame(info.path, info, 0.0, 4096, 4096, picture, nullptr, false) == false)
				{
					clip.isEnded = true;
					return;
				}

				clip.temporaryFile = CreateMediaTempPath(L".png");
				SaveMediaFrameToPng(picture, clip.temporaryFile);
				input = L" -loop 1 -framerate " + rate + L" -i " + QuoteArgument(clip.temporaryFile);
			}
			else if (info.mediaType == MediaType::Image)
				input = L" -stream_loop -1" + input;
			else
			{
				double lead = GetSeekLead(info.path, visual.sourceStart);
				if (allowHardware)
					clip.hardwareMethod = ChooseHardwareDecodeMethod(info);
				std::wstring hardwareOption = clip.hardwareMethod.empty() ? L"" : L" -hwaccel " + clip.hardwareMethod;
				input = hardwareOption + GetSeekOption(visual.sourceStart - lead) + input;
				std::wstring time = BuildClipTimeFilter(settings, visual.sourceSeconds, 0.0);
				if (time.empty() == false)
					prefix = time + L"," + prefix;
				prefix = GetLeadFilter(lead) + prefix + BuildSlowMotionFilter(&settings, decodeRate, false);
			}

			std::wstring filter = prefix + BuildVideoFilter(info, decodeWidth, decodeHeight, decodeRate, NeedsColorManagedConversion(info));
			if (this->renderer.applyLooks == false)
				filter += BuildLookSuffix(visual.look, decodeWidth, decodeHeight);
			bool isStarted = clip.reader.StartFFmpeg(input + L" -an -sn -dn -vf " + QuoteArgument(filter) + L" -f rawvideo -pix_fmt bgra pipe:1");
			if (isStarted == false && clip.hardwareMethod.empty() == false)
			{
				Open(visual, clip, false);
				return;
			}
			if (isStarted)
				clip.StartPrefetch();
			clip.isEnded = isStarted == false;
		}

		/* Goes on to the wanted picture. The last one stays when the file is shorter than expected. */
		const MediaDecodedFrame* GetFrame(const SceneVisual& visual, double seconds)
		{
			std::unique_ptr<OpenClip>& clip = this->openClips[visual.id];
			if (clip == nullptr)
			{
				clip = std::make_unique<OpenClip>();
				this->Open(visual, *clip);
			}

			long long wanted = (long long)std::floor((seconds - visual.startSeconds) * this->frameRate + 0.01);
			while (clip->isEnded == false && clip->nextFrame <= wanted)
			{
				size_t size = clip->incoming.size();
				if (clip->following.empty())
				{
					if (clip->TakeFrame(clip->incoming) == false)
					{
						/* The card could not open this file: the same clip starts again with the processor. */
						if (clip->nextFrame == 0 && clip->hardwareMethod.empty() == false)
						{
							this->Open(visual, *clip, false);
							continue;
						}
						clip->isEnded = true;
						break;
					}
					std::vector<BYTE> between;
					if (clip->doubler != nullptr && clip->doubler->Double(clip->incoming, between))
					{
						clip->following = clip->incoming;
						clip->incoming.swap(between);
					}
				}
				else
				{
					clip->incoming.swap(clip->following);
					clip->following.clear();
				}
				clip->frame.pixels.swap(clip->incoming);
				if (clip->enhancer != nullptr)
					clip->enhancer->Enhance(clip->frame.pixels);
				clip->incoming.resize(size);
				clip->nextFrame++;
			}
			return clip->frame.pixels.empty() ? nullptr : &clip->frame;
		}

		/* A clip is still needed while a transition around its cut shows it. */
		void CloseFinished(double seconds)
		{
			std::vector<SceneVisual> visuals = this->scene.GetVisualsAt(seconds);
			std::vector<int> needed;
			for (const SceneVisual& visual : visuals)
			{
				needed.push_back(visual.id);
				SceneVisual other;
				double otherTime = 0.0;
				if (this->scene.GetTransitionOther(visual, seconds, other, otherTime))
					needed.push_back(other.id);
			}
			for (auto entry = this->openClips.begin(); entry != this->openClips.end();)
			{
				SceneVisual visual;
				bool isNeeded = std::find(needed.begin(), needed.end(), entry->first) != needed.end();
				bool isDone = this->scene.GetVisual(entry->first, visual) == false || (isNeeded == false && seconds >= visual.startSeconds + visual.durationSeconds);
				entry = isDone ? this->openClips.erase(entry) : std::next(entry);
			}
		}


	public:
		std::unique_ptr<HdrConverter> converter; // Only for HDR with brighter lights.
		std::shared_ptr<std::wstring> failure;

		TimelineFrameWriter(const Scene& scene, int width, int height, double frameRate, const ExportPreviewCallback& onPreview = nullptr) : scene(scene), width(width), height(height), frameRate(frameRate), card(GraphicsCard::GetForExport()), onPreview(onPreview)
		{
			this->renderer.card = this->card.get();
			this->renderer.applyLooks = this->card != nullptr && SceneLooksFitCard(scene);
		}

		void WriteAll(HANDLE pipe, const std::atomic<bool>& isStopped, long long count)
		{
			std::vector<BYTE> canvas;
			std::vector<BYTE> converted;
			double lastPreviewSeconds = -1000000.0;
			for (long long frame = 0; frame < count && isStopped.load() == false; frame++)
			{
				double seconds = (double)frame / this->frameRate;
				this->renderer.Render(this->scene, seconds, this->width, this->height, [this](const SceneVisual& visual, double time) { return this->GetFrame(visual, time); }, canvas);
				this->CloseFinished(seconds);
				if (this->converter != nullptr && this->converter->Convert(canvas, converted) == false)
				{
					*this->failure = Tr(L"The graphics card stopped working.");
					return;
				}

				const std::vector<BYTE>& picture = this->converter != nullptr ? converted : canvas;
				if (this->onPreview && (seconds - lastPreviewSeconds >= 0.25 || frame + 1 >= count))
				{
					lastPreviewSeconds = seconds;
					SendExportPreview(this->onPreview, canvas, this->width, this->height, seconds);
				}
				size_t written = 0;
				while (written < picture.size())
				{
					DWORD part = 0;
					if (WriteFile(pipe, picture.data() + written, (DWORD)(picture.size() - written), &part, nullptr) == FALSE || part == 0)
						return;
					written += part;
				}
			}
		}
	};

	/* A clip that's upscaled or sharpened on its way into a video with more than 8 bits. */
	struct DeepClip
	{
		MediaExportClip clip;
		long long frames = 0;
		bool isKept = false; // HDR that stays HDR.
	};

	/* The way of the colors into the 16 bits, as in BuildExportVideoChain. */
	static std::wstring BuildDeepColors(const DeepClip& deep, MediaExportColor color, std::wstring& matrix)
	{
		const MediaInfo& info = deep.clip.info;
		matrix = deep.isKept ? L":in_color_matrix=bt2020" : info.isHdr || NeedsColorManagedConversion(info) ? L":in_color_matrix=bt709" : GetInputMatrixOption(info);
		if (deep.isKept)
			return L"zscale=p=bt2020:t=" + GetColorTransfer(color) + L":m=bt2020nc:r=tv:npl=1000,format=yuv420p10le,";
		if (info.isHdr)
			return L"zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=hable:desat=0,zscale=t=bt709:m=bt709:r=tv,format=yuv420p10le,";
		return NeedsColorManagedConversion(info) ? L"zscale=p=bt709:t=bt709:m=bt709:r=tv,format=yuv420p10le," : L"";
	}

	/* Reads the clips one after the other, enlarges their pictures and puts them on black. */
	static void WriteDeepClips(const std::vector<DeepClip>& clips, MediaExportColor color, int width, int height, double frameRate, HANDLE pipe, const std::atomic<bool>& isStopped, const ExportPreviewCallback& onPreview = nullptr)
	{
		std::vector<unsigned short> canvas((size_t)width * height * 4);
		ULONGLONG lastPreviewClock = 0;
		for (const DeepClip& deep : clips)
		{
			const MediaInfo& info = deep.clip.info;
			const ClipSettings& settings = deep.clip.settings;
			double fit = std::min((double)width / std::max(1, info.width), (double)height / std::max(1, info.height));
			int shownWidth = std::max(2, std::min(width, (int)std::lround(info.width * fit / 2.0) * 2));
			int shownHeight = std::max(2, std::min(height, (int)std::lround(info.height * fit / 2.0) * 2));
			int decodeWidth = shownWidth;
			int decodeHeight = shownHeight;
			std::unique_ptr<FrameEnhancer> enhancer;
			if (FrameEnhancer::GetSourceSize(settings, info.width, info.height, shownWidth, shownHeight, decodeWidth, decodeHeight))
				enhancer = std::make_unique<FrameEnhancer>(settings, decodeWidth, decodeHeight, shownWidth, shownHeight, frameRate);
			else
			{
				decodeWidth = shownWidth;
				decodeHeight = shownHeight;
			}

			std::wstring matrix;
			std::wstring filter = BuildDeepColors(deep, color, matrix);
			filter += L"scale=" + std::to_wstring(decodeWidth) + L":" + std::to_wstring(decodeHeight) + L":flags=lanczos" + matrix + BuildLookSuffix(&deep.clip.look, decodeWidth, decodeHeight) + L",format=bgra64le";
			std::wstring input = L" -i " + QuoteArgument(info.path);
			bool isStill = info.mediaType == MediaType::Image && info.isAnimated == false;
			if (info.mediaType == MediaType::Video)
			{
				double lead = GetSeekLead(info.path, deep.clip.sourceStart);
				input = GetSeekOption(deep.clip.sourceStart - lead) + input;
				filter = GetLeadFilter(lead) + L"fps=" + GetRateText(frameRate) + L"," + filter;
			}
			else if (isStill == false)
			{
				input = L" -stream_loop -1" + input;
				filter = L"fps=" + GetRateText(frameRate) + L"," + filter;
			}
			std::wstring temporaryFile;
			MediaDecodedFrame picture;
			if (isStill && DecodeMediaFrame(info.path, info, 0.0, 4096, 4096, picture, nullptr, false))
			{
				temporaryFile = CreateMediaTempPath(L".png");
				SaveMediaFrameToPng(picture, temporaryFile);
				input = L" -i " + QuoteArgument(temporaryFile);
			}

			MediaPipeReader reader;
			bool isEnded = reader.StartFFmpeg(input + L" -an -sn -dn -vf " + QuoteArgument(filter) + L" -f rawvideo -pix_fmt bgra64le pipe:1") == false;
			std::vector<unsigned short> pixels;
			for (size_t i = 0; i < canvas.size(); i++)
				canvas[i] = i % 4 == 3 ? 65535 : 0;
			for (long long frame = 0; frame < deep.frames && isStopped.load() == false; frame++)
			{
				/* The last picture stays when the file is shorter than expected. */
				pixels.resize((size_t)decodeWidth * decodeHeight * 4);
				if (isEnded == false && reader.Read((BYTE*)pixels.data(), pixels.size() * 2))
				{
					if (enhancer != nullptr)
						enhancer->Enhance(pixels);
					for (int y = 0; y < shownHeight; y++)
						std::memcpy(&canvas[((size_t)(y + (height - shownHeight) / 2) * width + (width - shownWidth) / 2) * 4], &pixels[(size_t)y * shownWidth * 4], (size_t)shownWidth * 8);
				}
				else
					isEnded = true;

				if (onPreview && (GetTickCount64() - lastPreviewClock >= 120 || frame + 1 == deep.frames))
				{
					lastPreviewClock = GetTickCount64();
					double scale = std::min(1.0, std::min(480.0 / width, 270.0 / height));
					int previewWidth = std::max(2, (int)std::lround(width * scale) & ~1);
					int previewHeight = std::max(2, (int)std::lround(height * scale) & ~1);
					std::vector<BYTE> previewPixels((size_t)previewWidth * previewHeight * 4);
					for (int y = 0; y < previewHeight; y++)
					{
						int sourceY = std::min(height - 1, (int)((long long)y * height / previewHeight));
						for (int x = 0; x < previewWidth; x++)
						{
							int sourceX = std::min(width - 1, (int)((long long)x * width / previewWidth));
							const unsigned short* from = &canvas[((size_t)sourceY * width + sourceX) * 4];
							BYTE* to = &previewPixels[((size_t)y * previewWidth + x) * 4];
							to[0] = (BYTE)((from[0] + 128) / 257);
							to[1] = (BYTE)((from[1] + 128) / 257);
							to[2] = (BYTE)((from[2] + 128) / 257);
							to[3] = 255;
						}
					}
					onPreview(previewPixels, previewWidth, previewHeight, deep.clip.startSeconds + frame / frameRate);
				}

				const BYTE* bytes = (const BYTE*)canvas.data();
				size_t size = canvas.size() * 2;
				size_t written = 0;
				while (written < size)
				{
					DWORD part = 0;
					if (WriteFile(pipe, bytes + written, (DWORD)std::min<size_t>(size - written, 1u << 24), &part, nullptr) == FALSE || part == 0)
					{
						reader.Stop();
						if (temporaryFile.empty() == false)
							DeleteFileW(temporaryFile.c_str());
						return;
					}
					written += part;
				}
			}
			reader.Stop();
			if (temporaryFile.empty() == false)
				DeleteFileW(temporaryFile.c_str());
		}
	}

	/* Builds the whole timeline: gaps, clips with their looks and transitions, texts and stickers above them and the additional sounds. */
	static bool BuildExportGraph(const MediaExportProject& project, int width, int height, double frameRate, bool includeAudio, ExportGraph& graph, MediaExportColor color = MediaExportColor::Sdr, HdrLights lights = HdrLights::AsRecorded, bool allowHardwareDecode = false, const ExportPreviewCallback& onPreview = nullptr, bool allowVariableTail = false)
	{
		std::vector<ExportSegment> segments;
		std::wstring frameRateText = GetRateText(frameRate);
		double previousEnd = 0.0;
		bool isDrawnHere = project.scene != nullptr;
		auto getHardwareOption = [allowHardwareDecode](const MediaInfo& info)
		{
			if (allowHardwareDecode == false || info.mediaType != MediaType::Video || info.hasAlpha)
				return std::wstring();
			std::wstring method = ChooseHardwareDecodeMethod(info);
			return method.empty() ? std::wstring() : L" -hwaccel " + method;
		};
		std::vector<DeepClip> deepClips;
		long long deepFrames = 0;
		int deepInput = -1;
		if (isDrawnHere)
			graph.inputArguments.push_back(L" -f rawvideo -pix_fmt " + std::wstring(lights == HdrLights::AsRecorded ? L"bgra" : L"x2bgr10le") + L" -video_size " + std::to_wstring(width) + L"x" + std::to_wstring(height) + L" -framerate " + frameRateText + L" -i pipe:0");

		auto addBlack = [&](double duration, bool isSlowTail = false)
		{
			int index = (int)segments.size();
			if (isDrawnHere == false)
				graph.filterComplex += BuildBlackVideo(width, height, isSlowTail ? 1.0 : frameRate, duration, color) + L"[v" + std::to_wstring(index) + L"];";
			if (includeAudio)
				graph.filterComplex += BuildExportAudioChain(L"", duration, index) + L";";
			segments.push_back({ duration, LookTransition::None, 0.0 });
		};
		double slowTailStart = -1.0;

		for (const MediaExportClip& clip : project.clips)
		{
			const MediaInfo& info = clip.info;
			double duration = std::max(0.04, clip.durationSeconds);
			if (info.mediaType == MediaType::Unknown || info.path.empty())
				continue;

			/* A gap before the clip is filled with black video and silence, keeping the timeline timing intact. */
			if (clip.startSeconds > previousEnd + 0.05)
			{
				addBlack(clip.startSeconds - previousEnd);
				previousEnd = clip.startSeconds;
			}

			bool isAudio = info.mediaType == MediaType::Audio;
			bool isAnimatedImage = info.mediaType == MediaType::Image && info.isAnimated;
			bool isStillImage = info.mediaType == MediaType::Image && info.isAnimated == false;
			std::wstring inputPath = info.path;
			std::wstring seconds = FormatExportSeconds(duration);

			/* Still images (including SVG and ICO) are rasterized to an opaque PNG first so FFmpeg can loop them safely. */
			if (isStillImage && clip.isHidden == false && isDrawnHere == false)
			{
				MediaDecodedFrame frame;
				std::wstring decodeError;
				bool isDecoded = DecodeMediaFrame(info.path, info, 0.0, 4096, 4096, frame, &decodeError, false);
				if (isDecoded)
				{
					FlattenFrameAlphaOnBlack(frame);
					inputPath = CreateMediaTempPath(L".png");
					graph.temporaryFiles.push_back(inputPath);
					isDecoded = SaveMediaFrameToPng(frame, inputPath, &decodeError);
				}
				if (isDecoded == false)
				{
					graph.error = Tr(L"Couldn't prepare the picture ") + info.fileName + L": " + decodeError;
					return false;
				}
			}

			bool hasAudio = includeAudio && clip.isMuted == false && (isAudio || (info.mediaType == MediaType::Video && info.hasAudio));
			int inputIndex = (int)graph.inputArguments.size();
			std::wstring inputOptions = (isAnimatedImage || clip.sourceStart <= 0.0005 ? L"" : L" -ss " + FormatExportSeconds(clip.sourceStart)) + L" -t " + (clip.settings.ChangesTime() ? FormatExportSeconds(clip.sourceSeconds) : seconds);
			if (isStillImage)
				inputOptions = L" -loop 1 -framerate " + frameRateText + L" -t " + seconds;
			else if (isAnimatedImage)
				inputOptions = L" -stream_loop -1 -t " + seconds;
			if (isDrawnHere == false || hasAudio)
				graph.inputArguments.push_back(getHardwareOption(info) + inputOptions + L" -i " + QuoteArgument(inputPath));

			int index = (int)segments.size();
			if (isDrawnHere == false && (isAudio || clip.isHidden))
				graph.filterComplex += BuildBlackVideo(width, height, frameRate, duration, color) + L"[v" + std::to_wstring(index) + L"];";
			else if (isDrawnHere == false && project.isOnlyEnhanced && clip.settings.IsEnhanced())
			{
				/* All of them come through the same pipe, one after the other. */
				if (deepInput < 0)
				{
					deepInput = (int)graph.inputArguments.size();
					graph.inputArguments.push_back(L" -f rawvideo -pix_fmt bgra64le -video_size " + std::to_wstring(width) + L"x" + std::to_wstring(height) + L" -framerate " + frameRateText + L" -i pipe:0");
				}
				DeepClip deep;
				deep.clip = clip;
				deep.frames = std::max(1LL, (long long)std::ceil(duration * frameRate - 0.001));
				deep.isKept = color >= MediaExportColor::Hdr10 && info.isHdr && clip.look.ChangesPicture() == false;
				graph.filterComplex += L"[deep" + std::to_wstring(deepClips.size()) + L"]trim=start_frame=" + std::to_wstring(deepFrames) + L":end_frame=" + std::to_wstring(deepFrames + deep.frames) + L",setpts=PTS-STARTPTS,scale=iw:ih:out_color_matrix=" + (deep.isKept ? L"bt2020" : L"bt709") + L":out_range=tv,format=" + GetColorFormat(color) + L",setsar=1," + GetColorTag(deep.isKept ? color : MediaExportColor::Sdr) + (deep.isKept ? L"" : GetColorLift(color)) + L",format=" + GetColorFormat(color) + L",trim=duration=" + seconds + L",setpts=PTS-STARTPTS[v" + std::to_wstring(index) + L"];";
				deepFrames += deep.frames;
				deepClips.push_back(deep);
			}
			else if (isDrawnHere == false)
			{
				/* The picture is read from an earlier moment on, the sound isn't. */
				double lead = info.mediaType == MediaType::Video && clip.sourceStart > 0.0005 ? GetSeekLead(info.path, clip.sourceStart) : 0.0;
				int pictureIndex = inputIndex;
				if (lead > 0.0)
				{
					pictureIndex = (int)graph.inputArguments.size();
					graph.inputArguments.push_back(getHardwareOption(info) + GetSeekOption(clip.sourceStart - lead) + L" -t " + FormatExportSeconds(lead + (clip.settings.ChangesTime() ? clip.sourceSeconds : duration)) + L" -i " + QuoteArgument(inputPath));
				}
				graph.filterComplex += L"[" + std::to_wstring(pictureIndex) + L":v]" + GetLeadFilter(lead) + BuildExportVideoChain(info, clip.look, width, height, frameRate, duration, index, color) + L";";
			}

			if (includeAudio)
			{
				std::wstring soundFilter = hasAudio ? BuildClipSoundFilter(clip.settings, clip.sourceSeconds, duration, 0.0, clip.levels) : L"";
				graph.filterComplex += BuildExportAudioChain(hasAudio ? GetAudioSource(inputIndex, clip.settings.audioTrack, (int)info.audioTracks.size()) : L"", duration, index, soundFilter) + L";";
			}

			segments.push_back({ duration, isAudio ? LookTransition::None : clip.look.transition, clip.look.transitionSeconds });
			previousEnd = std::max(previousEnd, clip.startSeconds + duration);
		}

		if (project.durationSeconds > previousEnd + 0.05)
		{
			double tailDuration = project.durationSeconds - previousEnd;
			/* A long black end made by FFmpeg itself can be a few slow frames too, not only when the program draws the scene. */
			bool useSlowTail = isDrawnHere == false && allowVariableTail && project.overlays.empty() && tailDuration > 2.0;
			if (useSlowTail)
				slowTailStart = previousEnd;
			addBlack(tailDuration, useSlowTail);
			previousEnd = project.durationSeconds;
		}

		if (segments.empty())
		{
			graph.error = Tr(L"There are no clips to export on the timeline");
			return false;
		}

		for (const ExportSegment& segment : segments)
			graph.totalDuration += segment.duration;
		graph.progressDuration = graph.totalDuration;
		if (slowTailStart >= 0.0)
		{
			graph.isVariableRate = true;
			graph.progressDuration = std::max(0.1, slowTailStart);
		}
		if (deepClips.empty() == false)
		{
			std::wstring labels;
			for (size_t i = 0; i < deepClips.size(); i++)
				labels += L"[deep" + std::to_wstring(i) + L"]";
			graph.filterComplex += L"[" + std::to_wstring(deepInput) + L":v]split=" + std::to_wstring(deepClips.size()) + labels + L";";
			graph.writeFrames = [deepClips, color, width, height, frameRate, onPreview](HANDLE pipe, const std::atomic<bool>& isStopped)
			{
				WriteDeepClips(deepClips, color, width, height, frameRate, pipe, isStopped, onPreview);
			};
		}
		if (isDrawnHere)
		{
			/*
				Only the part with something to see is drawn here. A long black end after the last picture is added by FFmpeg itself:
				sending millions of black frames through the pipe would take as long as the whole video.
			*/
			const Scene& drawnScene = *project.scene;
			double lastVisualEnd = 0.0;
			if (drawnScene.GetLane(0).isHidden == false)
			{
				for (const EditorTimelineClip& clip : drawnScene.clips)
				{
					if (clip.HasPicture() && clip.settings.isDisabled == false)
						lastVisualEnd = std::max(lastVisualEnd, clip.startSeconds + clip.durationSeconds);
				}
			}
			for (const TimelineItem& item : drawnScene.items)
			{
				if (item.IsVisual() && item.settings.isDisabled == false && drawnScene.GetLane(Scene::GetLaneOf(item)).isHidden == false)
					lastVisualEnd = std::max(lastVisualEnd, item.startSeconds + item.durationSeconds);
			}
			lastVisualEnd = std::min(lastVisualEnd, graph.totalDuration);
			long long totalFrames = std::max(1LL, (long long)std::ceil(graph.totalDuration * frameRate - 0.001));
			long long renderFrames = std::max(1LL, std::min(totalFrames, (long long)std::ceil(lastVisualEnd * frameRate - 0.001)));
			long long tailFrames = totalFrames - renderFrames;

			/*
				A long black end is a still picture: FFmpeg's color source gives it one frame per second, which is far less to encode
				than thousands of identical frames. The variable frame rate keeps those frames on screen for their whole second.
			*/
			bool useVariableTail = allowVariableTail && tailFrames > (long long)(frameRate * 2.0);
			graph.isVariableRate = useVariableTail;
			if (useVariableTail)
				graph.progressDuration = std::max(0.1, lastVisualEnd); // The black end takes a moment; the progress shouldn't look stuck before it.
			std::wstring blackEnd = tailFrames > 0 && useVariableTail == false ? L",tpad=stop_mode=add:stop=" + std::to_wstring(tailFrames) + L":color=black" : L"";

			if (useVariableTail)
			{
				double tailSeconds = (double)tailFrames / frameRate;
				int tailIndex = (int)graph.inputArguments.size();
				graph.inputArguments.push_back(L" -f lavfi -i color=c=black:s=" + std::to_wstring(width) + L"x" + std::to_wstring(height) + L":r=1:d=" + FormatExportSeconds(tailSeconds));
				if (lights == HdrLights::AsRecorded)
					graph.filterComplex += L"[0:v]scale=iw:ih:out_color_matrix=bt709:out_range=tv,format=" + GetColorFormat(color) + L",setsar=1," + GetColorTag(MediaExportColor::Sdr) + GetColorLift(color) + L"[vrendered];[" + std::to_wstring(tailIndex) + L":v]setsar=1,format=" + GetColorFormat(color) + L"," + GetColorTag(MediaExportColor::Sdr) + GetColorLift(color) + L"[vtail];[vrendered][vtail]concat=n=2:v=1:a=0[vjoined]";
				else
					graph.filterComplex += L"[0:v]format=gbrp10le,setsar=1,setparams=color_primaries=bt2020:color_trc=smpte2084:colorspace=gbr:range=pc,zscale=t=" + GetColorTransfer(color) + L":m=bt2020nc:r=tv:npl=1000,format=yuv420p10le," + GetColorTag(color) + L"[vrendered];[" + std::to_wstring(tailIndex) + L":v]setsar=1,format=" + GetColorFormat(color) + L"," + GetColorTag(color) + L"[vtail];[vrendered][vtail]concat=n=2:v=1:a=0[vjoined]";
			}
			else if (lights == HdrLights::AsRecorded)
				graph.filterComplex += L"[0:v]scale=iw:ih:out_color_matrix=bt709:out_range=tv,format=" + GetColorFormat(color) + L",setsar=1," + GetColorTag(MediaExportColor::Sdr) + GetColorLift(color) + blackEnd + L"[vjoined]";
			else
				graph.filterComplex += L"[0:v]format=gbrp10le,setsar=1,setparams=color_primaries=bt2020:color_trc=smpte2084:colorspace=gbr:range=pc,zscale=t=" + GetColorTransfer(color) + L":m=bt2020nc:r=tv:npl=1000,format=yuv420p10le," + GetColorTag(color) + blackEnd + L"[vjoined]";
			std::shared_ptr<std::wstring> failure = graph.failure = std::make_shared<std::wstring>();
			graph.writeFrames = [scene = project.scene, width, height, frameRate, renderFrames, lights, failure, onPreview](HANDLE pipe, const std::atomic<bool>& isStopped)
			{
				TimelineFrameWriter writer(*scene, width, height, frameRate, onPreview);
				if (lights != HdrLights::AsRecorded)
				{
					writer.converter = HdrConverter::Create(lights, width, height, *failure);
					writer.failure = failure;
					if (writer.converter == nullptr)
						return;
				}
				writer.WriteAll(pipe, isStopped, renderFrames);
			};
		}
		else
			graph.filterComplex += BuildExportVideoJoin(segments, width, height, frameRate, color);


		bool hasOverlays = isDrawnHere == false && std::any_of(project.overlays.begin(), project.overlays.end(), [](const MediaExportOverlay& overlay) { return overlay.isEmpty == false; });
		if (hasOverlays)
		{
			std::wstring listPath;
			if (WriteExportOverlays(project.overlays, width, height, graph, listPath) == false)
			{
				graph.error = Tr(L"Couldn't prepare the texts and stickers");
				return false;
			}

			std::wstring input = std::to_wstring(graph.inputArguments.size());
			graph.inputArguments.push_back(L" -f concat -safe 0 -i " + QuoteArgument(listPath));
			graph.filterComplex += L";[" + input + L":v]fps=" + frameRateText + (color >= MediaExportColor::Hdr10 ? L",format=gbrap,setparams=color_primaries=bt709:color_trc=bt709:colorspace=gbr:range=pc" + GetColorLift(color, true) : L",scale=iw:ih:out_color_matrix=bt709:out_range=tv,format=" + std::wstring(color == MediaExportColor::Sdr ? L"yuva420p" : L"yuva420p10le")) + L",setpts=PTS-STARTPTS[texts];[vjoined][texts]overlay=0:0:eof_action=repeat:shortest=0" + (color == MediaExportColor::Sdr ? L"" : L":format=yuv420p10") + L",format=" + GetColorFormat(color) + L"," + GetColorTag(color) + L",trim=duration=" + FormatExportSeconds(graph.totalDuration) + L"[vout]";
		}
		else
		{
			graph.filterComplex += L";[vjoined]null[vout]";
		}

		if (includeAudio == false)
			return true;


		graph.filterComplex += L";";
		for (size_t i = 0; i < segments.size(); i++)
			graph.filterComplex += L"[a" + std::to_wstring(i) + L"]";
		graph.filterComplex += L"concat=n=" + std::to_wstring(segments.size()) + L":v=0:a=1" + (project.sounds.empty() ? L"[aout]" : L"[clipsound]");
		if (project.sounds.empty())
			return true;

		std::wstring mixed = L"[clipsound]";
		for (size_t i = 0; i < project.sounds.size(); i++)
		{
			const MediaExportSound& sound = project.sounds[i];
			std::wstring label = L"[s" + std::to_wstring(i) + L"]";
			double readSeconds = sound.sourceSeconds > 0.0 ? sound.sourceSeconds : sound.durationSeconds;
			graph.inputArguments.push_back(L" -ss " + FormatExportSeconds(sound.sourceStart) + L" -t " + FormatExportSeconds(readSeconds) + L" -i " + QuoteArgument(sound.path));
			graph.filterComplex += L";" + GetAudioSource((int)graph.inputArguments.size() - 1, sound.audioTrack, sound.audioTrackCount) + (sound.filter.empty() ? L"" : sound.filter + L",") + L"aresample=48000,aformat=sample_fmts=fltp:sample_rates=48000:channel_layouts=stereo,atrim=duration=" + FormatExportSeconds(sound.durationSeconds) + L",adelay=" + std::to_wstring((long long)std::llround(sound.startSeconds * 1000.0)) + L":all=1" + label;
			mixed += label;
		}

		/* The volumes stay as they are, a limiter catches the moments in which the sum is too loud. */
		graph.filterComplex += L";" + mixed + L"amix=inputs=" + std::to_wstring(project.sounds.size() + 1) + L":duration=first:normalize=0,alimiter=limit=0.97:level=0[aout]";
		return true;
	}

	static bool OutputFileHasContent(const std::wstring& path)
	{
		WIN32_FILE_ATTRIBUTE_DATA data = {};
		if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) == FALSE)
			return false;
		return data.nFileSizeHigh != 0 || data.nFileSizeLow != 0;
	}

	static std::wstring BuildExportSoundArguments(const MediaExportSettings& settings)
	{
		std::wstring rate = L" -b:a " + std::to_wstring(std::max(32, std::min(512, settings.audioBitRateKbps))) + L"k";
		switch (settings.audioCodec)
		{
			case MediaExportAudio::Mp3: return L" -c:a libmp3lame" + rate + L" -ar 48000 -ac 2";
			case MediaExportAudio::Opus: return L" -c:a libopus" + rate + L" -ar 48000 -ac 2";
			case MediaExportAudio::Flac: return L" -c:a flac -ar 48000 -ac 2 -strict experimental";
			case MediaExportAudio::Wav: return L" -c:a pcm_s16le -ar 48000 -ac 2";
			default: return L" -c:a aac" + rate + L" -ar 48000 -ac 2";
		}
	}

	/* Brings the whole sound to a loudness like the websites do it. Returns the name of the result. */
	static std::wstring AddLoudness(double loudness, std::wstring& filter)
	{
		if (loudness == 0.0)
			return L"[aout]";

		filter += L";[aout]loudnorm=I=" + FormatNumber(loudness, L"%.1f") + L":TP=-1.5:LRA=11,aresample=48000[aloud]";
		return L"[aloud]";
	}

	/* Only the sound of the timeline. */
	bool ExportTimelineSound(const MediaExportProject& project, const MediaExportSettings& settings, MediaExportResult& result, std::atomic<bool>* cancel, const std::function<void(float)>& onProgress)
	{
		result = MediaExportResult();
		result.outputPath = settings.outputPath;
		static const wchar_t* const labels[] = { L"AAC", L"MP3", L"Opus", L"FLAC", L"WAV" };
		result.codecLabel = result.encoderLabel = labels[(int)settings.audioCodec];

		/* Nobody sees the picture, so it's black and as small as possible. */
		MediaExportProject heard = project;
		heard.scene = nullptr;
		heard.overlays.clear();
		for (MediaExportClip& clip : heard.clips)
		{
			clip.isHidden = true;
			clip.look = ClipLook();
		}
		ExportGraph graph;
		if (BuildExportGraph(heard, 16, 16, 1.0, true, graph) == false)
		{
			result.error = graph.error;
			return false;
		}

		std::wstring filter = graph.filterComplex + L";[vout]nullsink";
		std::wstring soundName = AddLoudness(settings.loudness, filter);
		std::wstring progressPath = CreateMediaTempPath(L".progress");
		std::wstring partPath = settings.outputPath + L".part";
		std::wstring command = QuoteArgument(LocateMediaBackend().ffmpeg) + L" -hide_banner -loglevel error -nostdin -nostats -progress " + QuoteArgument(progressPath);
		for (const std::wstring& input : graph.inputArguments)
			command += L" " + input;
		static const wchar_t* const formats[] = { L"ipod", L"mp3", L"opus", L"flac", L"wav" };
		command += L" -filter_complex " + QuoteArgument(filter) + L" -map " + soundName + L" -vn" + BuildExportSoundArguments(settings) + L" -f " + formats[(int)settings.audioCodec] + L" -y " + QuoteArgument(partPath);
		DWORD timeout = (DWORD)std::min<long long>(48LL * 3600 * 1000, std::max<long long>(120000, (long long)(graph.totalDuration * 30000.0)));
		ProcessOutput output = RunProcessWithProgress(command, timeout, progressPath, graph.totalDuration, onProgress, cancel, nullptr);
		DeleteFileW(progressPath.c_str());
		if (output.cancelled == false && output.started && output.timedOut == false && output.exitCode == 0 && GetSizeOfFile(partPath) > 0)
		{
			result.ok = MoveFileExW(partPath.c_str(), settings.outputPath.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
			if (result.ok)
				return true;
			result.error = Tr(L"The file is open in another program: ") + settings.outputPath;
		}
		else
		{
			std::wstring details = TrimText(Utf8ToWide(output.standardError), 260);
			result.cancelled = output.cancelled;
			result.error = output.cancelled ? Tr(L"Export canceled") : output.timedOut ? Tr(L"FFmpeg didn't finish the export in time") : details.empty() ? Tr(L"FFmpeg stopped with an error") : details;
		}
		DeleteFileW(partPath.c_str());
		return false;
	}

	int GetMediaExportTargetBitrateKbps(MediaVideoExportCodec codec, int width, int height, double frameRate, int bitrateMode)
	{
		(void)codec;
		double pixelsPerSecond = (double)std::max(2, width) * (double)std::max(2, height) * std::max(1.0, frameRate);
		double factor = bitrateMode <= 0 ? 0.5 : (bitrateMode >= 2 ? 1.5 : 1.0);
		/* 65 Mbps at 3840 x 2160 and 60 pictures a second, about 8 Mbps at 1920 x 1080 and 30. */
		double kbps = 65000.0 * pixelsPerSecond / (3840.0 * 2160.0 * 60.0) * factor;
		return (int)std::lround(std::max(300.0, std::min(500000.0, kbps)));
	}

	std::wstring GetMediaExportCodecLabel(MediaVideoExportCodec codec)
	{
		return codec == MediaVideoExportCodec::HEVC ? L"HEVC" : GetExportCodecLabel(codec);
	}

	std::wstring GetMediaExportExtension(MediaExportContainer container)
	{
		static const wchar_t* const extensions[] = { L".mp4", L".mov", L".mkv", L".webm" };
		return extensions[(int)container];
	}

	std::wstring GetMediaExportExtension(MediaExportAudio codec)
	{
		static const wchar_t* const extensions[] = { L".m4a", L".mp3", L".opus", L".flac", L".wav" };
		return extensions[(int)codec];
	}

	bool ExportTimelineVideo(const MediaExportProject& project, const MediaExportSettings& wantedSettings, MediaExportResult& result, std::atomic<bool>* cancel, const std::function<void(float)>& onProgress, const std::function<void(const std::vector<BYTE>&, int, int, double)>& onPreview)
	{
		MediaExportSettings settings = wantedSettings;
		result = MediaExportResult();
		result.outputPath = settings.outputPath;
		result.codecLabel = GetExportCodecLabel(settings.codec);
		if (settings.outputPath.empty())
		{
			result.error = Tr(L"No path for the export");
			return false;
		}

		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
		{
			result.error = Tr(L"The built-in FFmpeg wasn't found");
			return false;
		}

		int width = std::max(2, settings.width) & ~1;
		int height = std::max(2, settings.height) & ~1;
		double frameRate = GetExactRate(std::max(1.0, std::min(240.0, settings.frameRate)));
		bool includeAudio = settings.audioEnabled;
		MediaExportProject deep;

		/* Files that are HDR already have their own lights. Everything else is drawn first, then the lights are looked for in the finished picture. */
		bool isRecordedInHdr = project.scene == nullptr && project.clips.empty() == false && std::all_of(project.clips.begin(), project.clips.end(), [](const MediaExportClip& clip) { return clip.info.isHdr; });
		HdrLights lights = settings.color >= MediaExportColor::Hdr10 && project.wholeScene != nullptr && isRecordedInHdr == false ? settings.lights : HdrLights::AsRecorded;
		if (lights == HdrLights::Rtx && HdrConverter::Create(lights, width, height, result.error) == nullptr)
			return false;

		bool isDeep = settings.color != MediaExportColor::Sdr && project.isOnlyEnhanced && lights == HdrLights::AsRecorded;
		if (isDeep || lights != HdrLights::AsRecorded)
		{
			deep = project;
			deep.scene = isDeep ? nullptr : project.wholeScene;
		}
		MediaExportProject accelerated;
		const MediaExportProject* chosen = isDeep || lights != HdrLights::AsRecorded ? &deep : &project;

		/*
			Old film, grain and vignettes are slow in FFmpeg's filters at full size. When the card can draw every look of the scene,
			the scene is drawn by the program, where the card adds them to the picture in the same pass as everything else.
		*/
		if (isDeep == false && lights == HdrLights::AsRecorded && project.scene == nullptr && project.wholeScene != nullptr && SceneHasSlowCardLook(*project.wholeScene) && SceneLooksFitCard(*project.wholeScene) && GraphicsCard::IsReadyForExport())
		{
			accelerated = project;
			accelerated.scene = project.wholeScene;
			chosen = &accelerated;
		}
		const MediaExportProject& source = *chosen;

		/* Auto tries every usable hardware family in order, then software; an explicit choice still falls back to software. */
		std::vector<MediaHardwareEncoder> families;
		if (settings.color != MediaExportColor::Sdr && (settings.codec == MediaVideoExportCodec::H264 || settings.codec == MediaVideoExportCodec::VP9))
			settings.codec = MediaVideoExportCodec::HEVC;
		if (IsSoftwareOnly(settings.codec))
			families.push_back(MediaHardwareEncoder::Software);
		else if (settings.encoder == MediaHardwareEncoder::Auto)
		{
			MediaHardwareCapabilities capabilities = ProbeMediaHardwareCapabilities();
			const MediaHardwareEncoder order[] = { MediaHardwareEncoder::Nvenc, MediaHardwareEncoder::Qsv, MediaHardwareEncoder::Amf, MediaHardwareEncoder::MediaFoundation, MediaHardwareEncoder::Software };
			for (MediaHardwareEncoder family : order)
			{
				if (IsMediaHardwareEncoderAvailable(capabilities, family, settings.codec))
					families.push_back(family);
			}
			if (std::find(families.begin(), families.end(), MediaHardwareEncoder::Software) == families.end())
				families.push_back(MediaHardwareEncoder::Software);
		}
		else
		{
			families.push_back(settings.encoder);
			if (settings.encoder != MediaHardwareEncoder::Software)
				families.push_back(MediaHardwareEncoder::Software);
		}

		std::wstring partPath = settings.outputPath + L".part"; // The old file stays until the new one is finished.
		std::wstring progressPath = CreateMediaTempPath(L".progress");
		std::wstring lastError;
		std::atomic<float> previewProgress{ 0.0f };
		auto reportProgress = [&previewProgress, &onProgress](float value)
		{
			previewProgress.store(value);
			if (onProgress)
				onProgress(value);
		};
		ExportPreviewThread previewThread;
		bool isPreviewStarted = false;

		/* The card decodes the files when it can. If that doesn't work, the same export runs again with the processor. */
		for (int decodeAttempt = 0; decodeAttempt < 2; decodeAttempt++)
		{
			bool allowHardwareDecode = decodeAttempt == 0;
			ExportGraph graph;
			if (BuildExportGraph(source, width, height, frameRate, includeAudio, graph, settings.color, lights, allowHardwareDecode, onPreview, true) == false)
			{
				result.error = graph.error;
				DeleteFileW(progressPath.c_str());
				return false;
			}
			std::wstring filterComplex = graph.filterComplex;
			double totalDuration = graph.totalDuration;

			/* FFmpeg draws the pictures by itself: the window gets the timeline at the time that's being encoded. */
			if (isPreviewStarted == false && onPreview && graph.writeFrames == nullptr && project.wholeScene != nullptr)
			{
				isPreviewStarted = true;
				StartExportPreviewThread(previewThread, project.wholeScene.get(), onPreview, previewProgress, cancel, width, height, totalDuration);
			}
			std::wstring soundName = AddLoudness(includeAudio ? settings.loudness : 0.0, filterComplex);
			DWORD timeoutMs = (DWORD)std::min<long long>(48LL * 3600 * 1000, std::max<long long>(120000, (long long)(totalDuration * (graph.writeFrames ? 240000.0 : 30000.0))));
			bool hadHardwareDecode = allowHardwareDecode && std::any_of(graph.inputArguments.begin(), graph.inputArguments.end(), [](const std::wstring& input) { return input.find(L" -hwaccel ") != std::wstring::npos; });

			int retries = 0;
			for (int index = 0; index < (int)families.size(); index++)
			{
				MediaHardwareEncoder family = families[(size_t)index];
				if (cancel != nullptr && cancel->load())
				{
					result.cancelled = true;
					result.error = Tr(L"Export canceled");
					DeleteFileW(progressPath.c_str());
					return false;
				}

				DeleteFileW(progressPath.c_str());
				DeleteFileW(partPath.c_str());
				std::wstring encoderArguments = BuildExportEncoderArguments(family, settings);
				std::wstring commandLine = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin -nostats -progress " + QuoteArgument(progressPath);
				for (const std::wstring& input : graph.inputArguments)
					commandLine += L" " + input;
				commandLine += GetFilterOption(filterComplex, graph.temporaryFiles) + L" -map [vout]";
				if (includeAudio)
					commandLine += L" -map " + soundName;
				commandLine += encoderArguments;
				commandLine += includeAudio ? BuildExportSoundArguments(settings) : L" -an";
				if (graph.isVariableRate)
				{
					/* B-frames make the stream length of NVENC wrong when frames have very different durations. */
					if (family == MediaHardwareEncoder::Nvenc)
						commandLine += L" -bf 0";
					commandLine += L" -fps_mode vfr -enc_time_base:v " + GetEncoderTimeBase(frameRate);
					commandLine += includeAudio ? L" -shortest" : L" -t " + FormatExportSeconds(totalDuration);
				}
				static const wchar_t* const containers[] = { L" -movflags +faststart -f mp4 -y ", L" -movflags +faststart -f mov -y ", L" -f matroska -y ", L" -f webm -y " };
				commandLine += containers[(int)settings.container] + QuoteArgument(partPath);

				reportProgress(0.0f);
				double progressTotal = graph.progressDuration > 0.05 ? graph.progressDuration : totalDuration;
				ProcessOutput output = RunProcessWithProgress(commandLine, timeoutMs, progressPath, progressTotal, reportProgress, cancel, graph.writeFrames);
				if (output.cancelled)
				{
					DeleteFileW(partPath.c_str());
					DeleteFileW(progressPath.c_str());
					result.cancelled = true;
					result.error = Tr(L"Export canceled");
					return false;
				}

				if (graph.failure != nullptr && graph.failure->empty() == false)
				{
					DeleteFileW(partPath.c_str());
					DeleteFileW(progressPath.c_str());
					result.error = *graph.failure;
					return false;
				}
				if (output.started && output.timedOut == false && output.exitCode == 0 && OutputFileHasContent(partPath))
				{
					/* A limit for the size: the encoder can miss the bitrate a little, then it's told to use less. */
					long long bytes = GetSizeOfFile(partPath);
					if (settings.maximumBytes > 0 && bytes > settings.maximumBytes && retries < 3)
					{
						retries++;
						settings.customBitRateKbps = std::max(100, (int)(settings.customBitRateKbps * (double)settings.maximumBytes / bytes * 0.95));
						index--;
						continue;
					}

					DeleteFileW(progressPath.c_str());
					if (MoveFileExW(partPath.c_str(), settings.outputPath.c_str(), MOVEFILE_REPLACE_EXISTING) == FALSE)
					{
						DeleteFileW(partPath.c_str());
						result.error = Tr(L"The file is open in another program: ") + settings.outputPath;
						return false;
					}
					result.ok = true;
					result.encoderLabel = GetExportEncoderLabel(family);
					result.encoderId = GetExportEncoderId(family, settings.codec);
					result.codecLabel = GetExportCodecLabel(settings.codec);
					reportProgress(1.0f);
					return true;
				}

				DeleteFileW(partPath.c_str());
				if (output.timedOut)
				{
					lastError = Tr(L"FFmpeg didn't finish the export in time");
					break;
				}
				std::wstring details = TrimText(Utf8ToWide(output.standardError), 260);
				if (details.empty())
					details = output.started ? Tr(L"FFmpeg stopped with an error") : Tr(L"Couldn't start FFmpeg");
				lastError = GetExportEncoderLabel(family) + L": " + details;
			}

			if (hadHardwareDecode == false)
				break;
		}

		DeleteFileW(progressPath.c_str());
		result.error = lastError.empty() ? Tr(L"Couldn't export the video") : lastError;
		return false;
	}

	bool ExportTimelineAnimation(const MediaExportProject& project, const MediaAnimationExportSettings& settings, MediaExportResult& result, std::atomic<bool>* cancel, const std::function<void(float)>& onProgress, const std::function<void(const std::vector<BYTE>&, int, int, double)>& onPreview)
	{
		result = MediaExportResult();
		result.outputPath = settings.outputPath;
		std::wstring partPath = settings.outputPath + L".part";
		bool isGif = settings.format == MediaAnimationFormat::Gif;
		result.codecLabel = isGif ? L"GIF" : L"APNG";
		result.encoderLabel = isGif ? L"GIF" : L"APNG";
		result.encoderId = isGif ? L"gif" : L"apng";
		if (settings.outputPath.empty())
		{
			result.error = Tr(L"No path for the export");
			return false;
		}

		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
		{
			result.error = Tr(L"The built-in FFmpeg wasn't found");
			return false;
		}

		int width = std::max(2, settings.width) & ~1;
		int height = std::max(2, settings.height) & ~1;
		int frameRate = std::max(1, std::min(60, settings.frameRate));
		ExportGraph graph;
		if (BuildExportGraph(project, width, height, frameRate, false, graph, MediaExportColor::Sdr, HdrLights::AsRecorded, false, onPreview) == false)
		{
			result.error = graph.error;
			return false;
		}
		std::wstring filterComplex = graph.filterComplex;
		double totalDuration = graph.totalDuration;
		std::atomic<float> previewProgress{ 0.0f };
		auto reportProgress = [&previewProgress, &onProgress](float value)
		{
			previewProgress.store(value);
			if (onProgress)
				onProgress(value);
		};
		ExportPreviewThread previewThread;
		if (onPreview && graph.writeFrames == nullptr && project.wholeScene != nullptr)
			StartExportPreviewThread(previewThread, project.wholeScene.get(), onPreview, previewProgress, cancel, width, height, totalDuration);
		std::wstring outputArguments;
		if (isGif)
		{
			int colors = std::max(2, std::min(256, settings.maxColors));
			std::wstring dither = L"sierra2_4a";
			if (settings.dither == 1)
				dither = L"bayer:bayer_scale=3";
			else if (settings.dither == 2)
				dither = L"none";
			filterComplex += L";[vout]split[gif_a][gif_b];[gif_a]palettegen=max_colors=" + std::to_wstring(colors) + L":stats_mode=full:reserve_transparent=0[gif_pal];[gif_b][gif_pal]paletteuse=dither=" + dither + L":diff_mode=rectangle[animout]";

			int loop = 0;
			if (settings.loopCount == 1)
				loop = -1;
			else if (settings.loopCount == 3)
				loop = 2;
			else if (settings.loopCount == 5)
				loop = 4;
			outputArguments = L" -map [animout] -an -c:v gif -loop " + std::to_wstring(loop) + L" -f gif -y " + QuoteArgument(partPath);
		}
		else
		{
			filterComplex += L";[vout]format=rgba[animout]";
			static const wchar_t* const predictions[6] = { L"mixed", L"paeth", L"sub", L"up", L"avg", L"none" };
			int prediction = std::max(0, std::min(5, settings.prediction));
			int plays = 0;
			if (settings.loopCount == 1)
				plays = 1;
			else if (settings.loopCount == 3)
				plays = 3;
			else if (settings.loopCount == 5)
				plays = 5;
			outputArguments = L" -map [animout] -an -c:v apng -pred " + std::wstring(predictions[prediction]) + L" -plays " + std::to_wstring(plays) + L" -f apng -y " + QuoteArgument(partPath);
		}

		std::wstring progressPath = CreateMediaTempPath(L".progress");
		DeleteFileW(progressPath.c_str());
		DeleteFileW(partPath.c_str());
		std::wstring commandLine = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin -nostats -progress " + QuoteArgument(progressPath);
		for (const std::wstring& input : graph.inputArguments)
			commandLine += L" " + input;
		commandLine += GetFilterOption(filterComplex, graph.temporaryFiles) + outputArguments;

		if (cancel != nullptr && cancel->load())
		{
			DeleteFileW(progressPath.c_str());
			result.cancelled = true;
			result.error = Tr(L"Export canceled");
			return false;
		}

		reportProgress(0.0f);
		DWORD timeoutMs = (DWORD)std::min<long long>(48LL * 3600 * 1000, std::max<long long>(120000, (long long)(totalDuration * (graph.writeFrames ? 240000.0 : 30000.0))));
		ProcessOutput output = RunProcessWithProgress(commandLine, timeoutMs, progressPath, totalDuration, reportProgress, cancel, graph.writeFrames);
		DeleteFileW(progressPath.c_str());
		if (output.cancelled)
		{
			DeleteFileW(partPath.c_str());
			result.cancelled = true;
			result.error = Tr(L"Export canceled");
			return false;
		}

		if (output.started && output.timedOut == false && output.exitCode == 0 && OutputFileHasContent(partPath) && MoveFileExW(partPath.c_str(), settings.outputPath.c_str(), MOVEFILE_REPLACE_EXISTING))
		{
			result.ok = true;
			reportProgress(1.0f);
			return true;
		}

		DeleteFileW(partPath.c_str());
		if (output.timedOut)
		{
			result.error = Tr(L"FFmpeg didn't finish the export in time");
			return false;
		}
		std::wstring details = TrimText(Utf8ToWide(output.standardError), 260);
		if (details.empty())
			details = output.started ? Tr(L"FFmpeg stopped with an error") : Tr(L"Couldn't start FFmpeg");
		result.error = details;
		return false;
	}
}
