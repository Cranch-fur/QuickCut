#include "Media.h"
#include "MediaParts.h"






/* Which graphics card there is and what it can decode and encode. */
namespace QuickCut
{
	using namespace MediaParts;

	/* ------------------------------------------------------------------------------------------------------------------ */
	/* GPU and FFmpeg hardware acceleration detection.                                                                    */
	/* ------------------------------------------------------------------------------------------------------------------ */

	static std::atomic<int> hardwareDecoderMode{ (int)MediaHardwareDecoder::Auto };
	static std::atomic<int> hardwareEncoderMode{ (int)MediaHardwareEncoder::Auto };

	struct GpuDetection
	{
		std::wstring name;
		std::wstring vendor;
		bool nvidia = false;
		bool intel = false;
		bool amd = false;
	};

	/* Enumerates display adapters and classifies them by PCI vendor, falling back to the adapter name. */
	static GpuDetection DetectGpu()
	{
		GpuDetection result;
		std::vector<std::wstring> names;
		for (DWORD index = 0; index < 32; index++)
		{
			DISPLAY_DEVICEW device = {};
			device.cb = sizeof(device);
			if (EnumDisplayDevicesW(nullptr, index, &device, 0) == FALSE)
				break;
			if ((device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER) != 0)
				continue;

			std::wstring name = device.DeviceString;
			if (name.empty())
				continue;
			std::wstring lowerName = ToLower(name);
			if (lowerName.find(L"microsoft basic") != std::wstring::npos || lowerName.find(L"remote display") != std::wstring::npos || lowerName.find(L"virtual") != std::wstring::npos)
				continue;

			std::wstring id = ToLower(device.DeviceID);
			bool nvidia = id.find(L"ven_10de") != std::wstring::npos || lowerName.find(L"nvidia") != std::wstring::npos || lowerName.find(L"geforce") != std::wstring::npos || lowerName.find(L"quadro") != std::wstring::npos;
			bool intel = id.find(L"ven_8086") != std::wstring::npos || lowerName.find(L"intel") != std::wstring::npos;
			bool amd = id.find(L"ven_1002") != std::wstring::npos || id.find(L"ven_1022") != std::wstring::npos || lowerName.find(L"amd") != std::wstring::npos || lowerName.find(L"radeon") != std::wstring::npos;
			if (nvidia == false && intel == false && amd == false)
				continue;

			result.nvidia = result.nvidia || nvidia;
			result.intel = result.intel || intel;
			result.amd = result.amd || amd;
			if (std::find(names.begin(), names.end(), name) == names.end())
				names.push_back(name);
		}

		for (size_t i = 0; i < names.size(); i++)
		{
			if (i > 0)
				result.name += L" / ";
			result.name += names[i];
		}
		if (result.name.empty())
			result.name = Tr(L"No graphics card found");

		std::vector<std::wstring> vendors;
		if (result.nvidia)
			vendors.push_back(L"NVIDIA");
		if (result.intel)
			vendors.push_back(L"Intel");
		if (result.amd)
			vendors.push_back(L"AMD");
		for (size_t i = 0; i < vendors.size(); i++)
		{
			if (i > 0)
				result.vendor += L" / ";
			result.vendor += vendors[i];
		}
		if (result.vendor.empty())
			result.vendor = Tr(L"Unknown");
		return result;
	}

	static const GpuDetection& GetGpuDetection()
	{
		static GpuDetection gpu = DetectGpu();
		return gpu;
	}

	struct FfmpegToolInfo
	{
		std::wstring version;
		std::vector<std::wstring> hwaccels;
		std::vector<std::wstring> encoders;
	};

	static bool HasListToken(const std::vector<std::wstring>& tokens, const std::wstring& token)
	{
		return std::find(tokens.begin(), tokens.end(), token) != tokens.end();
	}

	/* Parses ffmpeg -version, -hwaccels and -encoders once; the lists are the basis of all hardware checks. */
	static const FfmpegToolInfo& GetFfmpegToolInfo()
	{
		static FfmpegToolInfo info = []()
		{
			FfmpegToolInfo result;
			MediaBackend backend = LocateMediaBackend();
			if (backend.ffmpeg.empty())
				return result;

			ProcessOutput version = RunProcess(QuoteArgument(backend.ffmpeg) + L" -hide_banner -version", 10000);
			if (version.started && version.timedOut == false && version.standardOutput.empty() == false)
			{
				size_t end = version.standardOutput.find_first_of("\r\n");
				result.version = Utf8ToWide(version.standardOutput.substr(0, end));
			}

			ProcessOutput hwaccels = RunProcess(QuoteArgument(backend.ffmpeg) + L" -hide_banner -hwaccels", 10000);
			if (hwaccels.started && hwaccels.timedOut == false)
			{
				std::wstring text = Utf8ToWide(hwaccels.standardOutput);
				size_t start = 0;
				while (start <= text.size())
				{
					size_t end = text.find(L'\n', start);
					std::wstring line = ToLower(TrimText(text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start), 64));
					if (line.empty() == false && line.find(L' ') == std::wstring::npos && line.back() != L':')
						result.hwaccels.push_back(line);
					if (end == std::wstring::npos)
						break;
					start = end + 1;
				}
			}

			ProcessOutput encoders = RunProcess(QuoteArgument(backend.ffmpeg) + L" -hide_banner -encoders", 10000);
			if (encoders.started && encoders.timedOut == false)
			{
				std::wstring text = Utf8ToWide(encoders.standardOutput);
				size_t start = 0;
				while (start <= text.size())
				{
					size_t end = text.find(L'\n', start);
					std::wstring line = text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
					size_t cursor = 0;
					auto skipSpaces = [&line, &cursor]()
					{
						while (cursor < line.size() && (line[cursor] == L' ' || line[cursor] == L'\t' || line[cursor] == L'\r'))
							cursor++;
					};
					auto readToken = [&line, &cursor]()
					{
						size_t begin = cursor;
						while (cursor < line.size() && line[cursor] != L' ' && line[cursor] != L'\t' && line[cursor] != L'\r')
							cursor++;
						return line.substr(begin, cursor - begin);
					};

					skipSpaces();
					std::wstring flags = readToken();
					bool isEncoderLine = flags.empty() == false && flags.size() <= 8;
					for (wchar_t character : flags)
					{
						if (character != L'V' && character != L'A' && character != L'S' && character != L'F' && character != L'X' && character != L'D' && character != L'B' && character != L'.')
							isEncoderLine = false;
					}
					if (isEncoderLine)
					{
						skipSpaces();
						std::wstring name = readToken();
						if (name.empty() == false && name[0] != L'=' && std::find(result.encoders.begin(), result.encoders.end(), name) == result.encoders.end())
							result.encoders.push_back(name);
					}
					if (end == std::wstring::npos)
						break;
					start = end + 1;
				}
			}
			return result;
		}();
		return info;
	}

	/* Creates a real hardware device through FFmpeg to check that the driver exposes the decoding API. */
	static bool TestHardwareDecoderDevice(const std::wstring& ffmpeg, const std::wstring& method)
	{
		std::wstring commandLine = QuoteArgument(ffmpeg) + L" -hide_banner -loglevel error -nostdin -init_hw_device " + method + L"=hw -f lavfi -i color=c=black:s=64x64:r=25:d=0.1 -frames:v 1 -f null -";
		ProcessOutput output = RunProcess(commandLine, 15000);
		return output.started && output.timedOut == false && output.exitCode == 0;
	}

	/* Encodes a few frames with the given encoder; this rejects encoders that exist in the build but not on the GPU. */
	static bool TestHardwareEncoder(const std::wstring& ffmpeg, const std::wstring& encoder)
	{
		std::wstring commandLine = QuoteArgument(ffmpeg) + L" -hide_banner -loglevel error -nostdin -f lavfi -i testsrc2=s=640x360:r=25:d=0.4 -frames:v 5 -c:v " + encoder + L" -f null -";
		ProcessOutput output = RunProcess(commandLine, 20000);
		return output.started && output.timedOut == false && output.exitCode == 0;
	}

	/*
		Builds the capability table. Without validate only FFmpeg's lists and the GPU vendor are used (cheap, for labels);
		with validate every decoding API and encoder family is exercised with a real FFmpeg process.
	*/
	static MediaHardwareCapabilities BuildHardwareCapabilities(bool validate)
	{
		MediaHardwareCapabilities caps;
		const GpuDetection& gpu = GetGpuDetection();
		const FfmpegToolInfo& tools = GetFfmpegToolInfo();
		MediaBackend backend = LocateMediaBackend();
		caps.gpuName = gpu.name;
		caps.gpuVendor = gpu.vendor;
		caps.ffmpegVersion = tools.version;
		caps.nvidiaGpu = gpu.nvidia;
		caps.intelGpu = gpu.intel;
		caps.amdGpu = gpu.amd;

		auto hasHwaccel = [&tools](const wchar_t* name) { return HasListToken(tools.hwaccels, name); };
		auto hasEncoder = [&tools](const wchar_t* name) { return HasListToken(tools.encoders, name); };

		bool canCuda = hasHwaccel(L"cuda") && gpu.nvidia;
		bool canD3d11va = hasHwaccel(L"d3d11va");
		bool canDxva2 = hasHwaccel(L"dxva2");
		bool canD3d12va = hasHwaccel(L"d3d12va");
		bool canQsv = hasHwaccel(L"qsv") && gpu.intel;
		bool canAmf = hasHwaccel(L"amf") && gpu.amd;
		if (validate && backend.ffmpeg.empty() == false)
		{
			if (canCuda)
				canCuda = TestHardwareDecoderDevice(backend.ffmpeg, L"cuda");
			if (canD3d11va)
				canD3d11va = TestHardwareDecoderDevice(backend.ffmpeg, L"d3d11va");
			if (canDxva2)
				canDxva2 = TestHardwareDecoderDevice(backend.ffmpeg, L"dxva2");
			if (canD3d12va)
				canD3d12va = TestHardwareDecoderDevice(backend.ffmpeg, L"d3d12va");
			if (canQsv)
				canQsv = TestHardwareDecoderDevice(backend.ffmpeg, L"qsv");
			if (canAmf)
				canAmf = TestHardwareDecoderDevice(backend.ffmpeg, L"amf");
		}
		caps.cuda = canCuda;
		caps.d3d11va = canD3d11va;
		caps.dxva2 = canDxva2;
		caps.d3d12va = canD3d12va;
		caps.qsv = canQsv;
		caps.amf = canAmf;

		bool nvencReady = false;
		bool qsvReady = false;
		bool amfReady = false;
		bool mfReady = false;
		if (validate && backend.ffmpeg.empty() == false)
		{
			if (hasEncoder(L"h264_nvenc") && gpu.nvidia)
				nvencReady = TestHardwareEncoder(backend.ffmpeg, L"h264_nvenc");
			if (hasEncoder(L"h264_qsv") && gpu.intel)
				qsvReady = TestHardwareEncoder(backend.ffmpeg, L"h264_qsv");
			if (hasEncoder(L"h264_amf") && gpu.amd)
				amfReady = TestHardwareEncoder(backend.ffmpeg, L"h264_amf");
			if (hasEncoder(L"h264_mf"))
				mfReady = TestHardwareEncoder(backend.ffmpeg, L"h264_mf");
		}
		else
		{
			nvencReady = hasEncoder(L"h264_nvenc") && gpu.nvidia;
			qsvReady = hasEncoder(L"h264_qsv") && gpu.intel;
			amfReady = hasEncoder(L"h264_amf") && gpu.amd;
			mfReady = hasEncoder(L"h264_mf");
		}

		caps.nvencH264 = nvencReady && hasEncoder(L"h264_nvenc");
		caps.nvencHevc = nvencReady && hasEncoder(L"hevc_nvenc");
		caps.nvencAv1 = nvencReady && hasEncoder(L"av1_nvenc");
		caps.qsvH264 = qsvReady && hasEncoder(L"h264_qsv");
		caps.qsvHevc = qsvReady && hasEncoder(L"hevc_qsv");
		caps.qsvAv1 = qsvReady && hasEncoder(L"av1_qsv");
		caps.amfH264 = amfReady && hasEncoder(L"h264_amf");
		caps.amfHevc = amfReady && hasEncoder(L"hevc_amf");
		caps.amfAv1 = amfReady && hasEncoder(L"av1_amf");
		caps.mfH264 = mfReady && hasEncoder(L"h264_mf");
		caps.mfHevc = mfReady && hasEncoder(L"hevc_mf");
		caps.mfAv1 = mfReady && hasEncoder(L"av1_mf");
		caps.softwareH264 = hasEncoder(L"libx264");
		caps.softwareHevc = hasEncoder(L"libx265");
		caps.softwareAv1 = hasEncoder(L"libaom-av1");
		return caps;
	}

	static MediaHardwareCapabilities ProbeHardwareCached()
	{
		static std::mutex mutex;
		static MediaHardwareCapabilities cached;
		static bool ready = false;
		std::lock_guard<std::mutex> lock(mutex);
		if (ready == false)
		{
			cached = BuildHardwareCapabilities(true);
			ready = true;
		}
		return cached;
	}

	static std::wstring DecoderMethodToken(MediaHardwareDecoder decoder)
	{
		switch (decoder)
		{
			case MediaHardwareDecoder::Cuda: return L"cuda";
			case MediaHardwareDecoder::D3D11VA: return L"d3d11va";
			case MediaHardwareDecoder::DXVA2: return L"dxva2";
			case MediaHardwareDecoder::D3D12VA: return L"d3d12va";
			case MediaHardwareDecoder::Qsv: return L"qsv";
			case MediaHardwareDecoder::Amf: return L"amf";
			default: return L"";
		}
	}

	static MediaHardwareDecoder ResolveQuickDecoder(MediaHardwareDecoder requested)
	{
		if (requested != MediaHardwareDecoder::Auto)
			return requested;

		MediaHardwareCapabilities caps = BuildHardwareCapabilities(false);
		if (caps.cuda)
			return MediaHardwareDecoder::Cuda;
		if (caps.qsv)
			return MediaHardwareDecoder::Qsv;
		if (caps.amf)
			return MediaHardwareDecoder::Amf;
		if (caps.d3d11va)
			return MediaHardwareDecoder::D3D11VA;
		if (caps.dxva2)
			return MediaHardwareDecoder::DXVA2;
		if (caps.d3d12va)
			return MediaHardwareDecoder::D3D12VA;
		return MediaHardwareDecoder::Off;
	}

	static MediaHardwareEncoder ResolveQuickEncoder(MediaHardwareEncoder requested, MediaVideoExportCodec codec)
	{
		if (requested != MediaHardwareEncoder::Auto)
			return requested;

		MediaHardwareCapabilities caps = BuildHardwareCapabilities(false);
		auto supports = [&caps, codec](MediaHardwareEncoder family)
		{
			switch (family)
			{
				case MediaHardwareEncoder::Nvenc: return codec == MediaVideoExportCodec::H264 ? caps.nvencH264 : (codec == MediaVideoExportCodec::HEVC ? caps.nvencHevc : caps.nvencAv1);
				case MediaHardwareEncoder::Qsv: return codec == MediaVideoExportCodec::H264 ? caps.qsvH264 : (codec == MediaVideoExportCodec::HEVC ? caps.qsvHevc : caps.qsvAv1);
				case MediaHardwareEncoder::Amf: return codec == MediaVideoExportCodec::H264 ? caps.amfH264 : (codec == MediaVideoExportCodec::HEVC ? caps.amfHevc : caps.amfAv1);
				case MediaHardwareEncoder::MediaFoundation: return codec == MediaVideoExportCodec::H264 ? caps.mfH264 : (codec == MediaVideoExportCodec::HEVC ? caps.mfHevc : caps.mfAv1);
				default: return true;
			}
		};

		if (caps.nvidiaGpu && supports(MediaHardwareEncoder::Nvenc))
			return MediaHardwareEncoder::Nvenc;
		if (caps.intelGpu && supports(MediaHardwareEncoder::Qsv))
			return MediaHardwareEncoder::Qsv;
		if (caps.amdGpu && supports(MediaHardwareEncoder::Amf))
			return MediaHardwareEncoder::Amf;
		if (supports(MediaHardwareEncoder::MediaFoundation))
			return MediaHardwareEncoder::MediaFoundation;
		return MediaHardwareEncoder::Software;
	}
}




namespace QuickCut::MediaParts
{
	std::wstring ChooseHardwareDecodeMethod(const MediaInfo& info)
	{
		MediaHardwareDecoder mode = (MediaHardwareDecoder)hardwareDecoderMode.load();
		if (mode == MediaHardwareDecoder::Off || info.mediaType != MediaType::Video || info.hasAlpha)
			return L"";
		if (mode == MediaHardwareDecoder::Auto)
			mode = ResolveQuickDecoder(MediaHardwareDecoder::Auto);
		return DecoderMethodToken(mode);
	}
}




namespace QuickCut
{
	using namespace MediaParts;

	std::wstring GetFfmpegPath()
	{
		return LocateMediaBackend().ffmpeg;
	}

	bool IsMediaBackendAvailable()
	{
		MediaBackend backend = LocateMediaBackend();
		return backend.ffmpeg.empty() == false && backend.ffprobe.empty() == false;
	}

	std::wstring GetMediaBackendDirectory()
	{
		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
			return L"";
		size_t separator = backend.ffmpeg.find_last_of(L"\\/");
		return separator == std::wstring::npos ? L"" : backend.ffmpeg.substr(0, separator);
	}

	std::wstring GetMediaGpuName()
	{
		return GetGpuDetection().name;
	}

	std::wstring GetMediaGpuVendor()
	{
		return GetGpuDetection().vendor;
	}

	MediaHardwareCapabilities ProbeMediaHardwareCapabilities()
	{
		return ProbeHardwareCached();
	}

	MediaHardwareDecoder GetMediaHardwareDecoder()
	{
		return (MediaHardwareDecoder)hardwareDecoderMode.load();
	}

	void SetMediaHardwareDecoder(MediaHardwareDecoder decoder)
	{
		int value = (int)decoder;
		if (value < (int)MediaHardwareDecoder::Auto || value > (int)MediaHardwareDecoder::Amf)
			value = (int)MediaHardwareDecoder::Auto;
		hardwareDecoderMode.store(value);
	}

	MediaHardwareEncoder GetMediaHardwareEncoder()
	{
		return (MediaHardwareEncoder)hardwareEncoderMode.load();
	}

	void SetMediaHardwareEncoder(MediaHardwareEncoder encoder)
	{
		int value = (int)encoder;
		if (value < (int)MediaHardwareEncoder::Auto || value > (int)MediaHardwareEncoder::Software)
			value = (int)MediaHardwareEncoder::Auto;
		hardwareEncoderMode.store(value);
	}

	std::wstring GetMediaHardwareDecoderLabel(MediaHardwareDecoder decoder)
	{
		switch (decoder)
		{
			case MediaHardwareDecoder::Cuda: return L"CUDA";
			case MediaHardwareDecoder::D3D11VA: return L"D3D11VA";
			case MediaHardwareDecoder::DXVA2: return L"DXVA2";
			case MediaHardwareDecoder::D3D12VA: return L"D3D12VA";
			case MediaHardwareDecoder::Qsv: return L"QSV";
			case MediaHardwareDecoder::Amf: return L"AMF";
			case MediaHardwareDecoder::Off: return Tr(L"Software");
			default: return Tr(L"Auto");
		}
	}

	std::wstring GetMediaHardwareEncoderLabel(MediaHardwareEncoder encoder)
	{
		switch (encoder)
		{
			case MediaHardwareEncoder::Nvenc: return L"NVENC";
			case MediaHardwareEncoder::Qsv: return L"QSV";
			case MediaHardwareEncoder::Amf: return L"AMF";
			case MediaHardwareEncoder::MediaFoundation: return L"Media Foundation";
			case MediaHardwareEncoder::Software: return Tr(L"Software");
			default: return Tr(L"Auto");
		}
	}

	std::wstring GetMediaHardwareDecoderActiveLabel(MediaHardwareDecoder requested)
	{
		if (requested == MediaHardwareDecoder::Off)
			return GetMediaHardwareDecoderLabel(MediaHardwareDecoder::Off);
		if (requested == MediaHardwareDecoder::Auto)
			requested = ResolveQuickDecoder(MediaHardwareDecoder::Auto);
		return GetMediaHardwareDecoderLabel(requested);
	}

	std::wstring GetMediaHardwareEncoderActiveLabel(MediaHardwareEncoder requested, MediaVideoExportCodec codec)
	{
		if (IsSoftwareOnly(codec))
			return GetMediaHardwareEncoderLabel(MediaHardwareEncoder::Software);
		if (requested == MediaHardwareEncoder::Auto)
			requested = ResolveQuickEncoder(MediaHardwareEncoder::Auto, codec);
		return GetMediaHardwareEncoderLabel(requested);
	}

	bool IsMediaHardwareDecoderAvailable(const MediaHardwareCapabilities& capabilities, MediaHardwareDecoder decoder)
	{
		switch (decoder)
		{
			case MediaHardwareDecoder::Auto: return capabilities.cuda || capabilities.d3d11va || capabilities.dxva2 || capabilities.d3d12va || capabilities.qsv || capabilities.amf;
			case MediaHardwareDecoder::Off: return true;
			case MediaHardwareDecoder::Cuda: return capabilities.cuda;
			case MediaHardwareDecoder::D3D11VA: return capabilities.d3d11va;
			case MediaHardwareDecoder::DXVA2: return capabilities.dxva2;
			case MediaHardwareDecoder::D3D12VA: return capabilities.d3d12va;
			case MediaHardwareDecoder::Qsv: return capabilities.qsv;
			case MediaHardwareDecoder::Amf: return capabilities.amf;
			default: return false;
		}
	}

	bool IsMediaHardwareEncoderAvailable(const MediaHardwareCapabilities& capabilities, MediaHardwareEncoder encoder, MediaVideoExportCodec codec)
	{
		auto h264 = [&capabilities](MediaHardwareEncoder family)
		{
			switch (family)
			{
				case MediaHardwareEncoder::Nvenc: return capabilities.nvencH264;
				case MediaHardwareEncoder::Qsv: return capabilities.qsvH264;
				case MediaHardwareEncoder::Amf: return capabilities.amfH264;
				case MediaHardwareEncoder::MediaFoundation: return capabilities.mfH264;
				case MediaHardwareEncoder::Software: return capabilities.softwareH264;
				default: return capabilities.nvencH264 || capabilities.qsvH264 || capabilities.amfH264 || capabilities.mfH264 || capabilities.softwareH264;
			}
		};
		if (encoder == MediaHardwareEncoder::Auto)
			return h264(encoder);

		bool first = false;
		bool second = false;
		bool third = false;
		switch (encoder)
		{
			case MediaHardwareEncoder::Nvenc:
				first = capabilities.nvencH264;
				second = capabilities.nvencHevc;
				third = capabilities.nvencAv1;
				break;
			case MediaHardwareEncoder::Qsv:
				first = capabilities.qsvH264;
				second = capabilities.qsvHevc;
				third = capabilities.qsvAv1;
				break;
			case MediaHardwareEncoder::Amf:
				first = capabilities.amfH264;
				second = capabilities.amfHevc;
				third = capabilities.amfAv1;
				break;
			case MediaHardwareEncoder::MediaFoundation:
				first = capabilities.mfH264;
				second = capabilities.mfHevc;
				third = capabilities.mfAv1;
				break;
			default:
				first = capabilities.softwareH264;
				second = capabilities.softwareHevc;
				third = capabilities.softwareAv1;
				break;
		}
		return codec == MediaVideoExportCodec::H264 ? first : (codec == MediaVideoExportCodec::HEVC ? second : third);
	}
}
