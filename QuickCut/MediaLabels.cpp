#include "Media.h"
#include "MediaParts.h"






/* Everything about a file in words. */
namespace QuickCut
{
	using namespace MediaParts;

	static std::wstring ToUpper(std::wstring text)
	{
		for (wchar_t& character : text)
			character = (wchar_t)std::towupper(character);
		return text;
	}

	static std::wstring FormatBitRate(double bitsPerSecond)
	{
		if (bitsPerSecond <= 0.0)
			return L"";
		if (bitsPerSecond >= 1000000.0)
			return FormatNumber(bitsPerSecond / 1000000.0, L"%.1f") + Tr(L" Mbps");
		return std::to_wstring((int)std::lround(bitsPerSecond / 1000.0)) + Tr(L" kbps");
	}




	std::wstring GetMediaTypeLabel(MediaType type)
	{
		switch (type)
		{
			case MediaType::Video: return Tr(L"Video");
			case MediaType::Audio: return Tr(L"Audio");
			case MediaType::Image: return Tr(L"Picture");
			default: return Tr(L"Unknown");
		}
	}

	std::wstring GetMediaContainerLabel(MediaContainer container)
	{
		switch (container)
		{
			case MediaContainer::Mp4: return L"MP4";
			case MediaContainer::Mov: return L"MOV";
			case MediaContainer::M4v: return L"M4V";
			case MediaContainer::Mkv: return L"MKV";
			case MediaContainer::WebM: return L"WebM";
			case MediaContainer::Avi: return L"AVI";
			case MediaContainer::Wmv: return L"WMV";
			case MediaContainer::Flv: return L"FLV";
			case MediaContainer::Ts: return L"TS";
			case MediaContainer::Mpg: return L"MPEG";
			case MediaContainer::ThreeGp: return L"3GP";
			case MediaContainer::Ogv: return L"OGV";
			case MediaContainer::Mp3: return L"MP3";
			case MediaContainer::Wav: return L"WAV";
			case MediaContainer::Flac: return L"FLAC";
			case MediaContainer::Ogg: return L"OGG";
			case MediaContainer::Opus: return L"Opus";
			case MediaContainer::M4a: return L"M4A";
			case MediaContainer::Aac: return L"AAC";
			case MediaContainer::Wma: return L"WMA";
			case MediaContainer::Aiff: return L"AIFF";
			case MediaContainer::Ape: return L"APE";
			case MediaContainer::WavPack: return L"WV";
			case MediaContainer::Mka: return L"MKA";
			case MediaContainer::Ac3: return L"AC-3";
			case MediaContainer::Amr: return L"AMR";
			case MediaContainer::Png: return L"PNG";
			case MediaContainer::Apng: return L"APNG";
			case MediaContainer::Jpeg: return L"JPG";
			case MediaContainer::WebP: return L"WebP";
			case MediaContainer::Gif: return L"GIF";
			case MediaContainer::Ico: return L"ICO";
			case MediaContainer::Svg: return L"SVG";
			case MediaContainer::Bmp: return L"BMP";
			case MediaContainer::Tiff: return L"TIFF";
			case MediaContainer::Avif: return L"AVIF";
			case MediaContainer::Jxl: return L"JXL";
			case MediaContainer::Tga: return L"TGA";
			case MediaContainer::Pcx: return L"PCX";
			case MediaContainer::Qoi: return L"QOI";
			default: return Tr(L"Unknown");
		}
	}

	std::wstring GetMediaAudioCodecLabel(const std::wstring& codecName)
	{
		std::wstring name = ToLower(codecName);
		if (name.rfind(L"pcm_", 0) == 0 || name == L"pcm")
			return L"PCM";
		if (name == L"mp3" || name == L"mp3float")
			return L"MP3";
		if (name == L"aac" || name == L"aac_fixed" || name == L"aac_latm")
			return L"AAC";
		if (name == L"alac")
			return L"ALAC";
		if (name == L"flac")
			return L"FLAC";
		if (name == L"vorbis")
			return L"Vorbis";
		if (name == L"opus")
			return L"Opus";
		if (name == L"wmav1" || name == L"wmav2")
			return L"WMA";
		if (name == L"wmapro")
			return L"WMA Pro";
		if (name == L"ape")
			return L"APE";
		if (name == L"wavpack")
			return L"WavPack";
		if (name == L"ac3")
			return L"AC-3";
		if (name == L"eac3")
			return L"E-AC-3";
		if (name == L"dca" || name == L"dts")
			return L"DTS";
		if (name == L"mp2" || name == L"mp2float")
			return L"MP2";
		if (name == L"amr_nb" || name == L"amr_wb")
			return L"AMR";
		if (name == L"musepack" || name == L"mpc8" || name == L"mpc7")
			return L"MPC";
		if (name.empty())
			return Tr(L"Audio");

		std::wstring upper = codecName;
		for (wchar_t& character : upper)
			character = (wchar_t)std::towupper(character);
		return upper;
	}

	std::wstring GetMediaCodecLabel(const MediaInfo& info)
	{
		if (info.mediaType == MediaType::Audio)
			return GetMediaAudioCodecLabel(info.audioCodec.empty() ? info.codecName : info.audioCodec);

		if (info.mediaType == MediaType::Image)
		{
			switch (info.imageCodec)
			{
				case MediaImageCodec::Png: return L"PNG";
				case MediaImageCodec::Apng: return L"APNG";
				case MediaImageCodec::Jpeg: return L"JPEG";
				case MediaImageCodec::WebP: return L"WebP";
				case MediaImageCodec::AnimatedWebP: return Tr(L"WebP (animated)");
				case MediaImageCodec::Gif: return L"GIF";
				case MediaImageCodec::Ico: return L"ICO";
				case MediaImageCodec::Svg: return L"SVG";
				case MediaImageCodec::Bmp: return L"BMP";
				case MediaImageCodec::Tiff: return L"TIFF";
				case MediaImageCodec::Avif: return L"AVIF";
				case MediaImageCodec::Jxl: return L"JPEG XL";
				case MediaImageCodec::Tga: return L"TGA";
				case MediaImageCodec::Pcx: return L"PCX";
				case MediaImageCodec::Qoi: return L"QOI";
				case MediaImageCodec::Other: return ToUpper(info.codecName);
				default: return Tr(L"Picture");
			}
		}

		switch (info.videoCodec)
		{
			case MediaVideoCodec::H264: return L"H.264";
			case MediaVideoCodec::HEVC: return L"HEVC";
			case MediaVideoCodec::HEVCAlpha: return L"HEVC (Alpha)";
			case MediaVideoCodec::AV1: return L"AV1";
			case MediaVideoCodec::ProRes: return L"ProRes";
			case MediaVideoCodec::ProResAlpha: return L"ProRes 4444 (Alpha)";
			case MediaVideoCodec::VP9: return L"VP9";
			case MediaVideoCodec::VP8: return L"VP8";
			case MediaVideoCodec::MPEG4: return L"MPEG-4";
			case MediaVideoCodec::MPEG2: return L"MPEG-2";
			case MediaVideoCodec::MJPEG: return L"MJPEG";
			case MediaVideoCodec::VC1: return L"VC-1 / WMV";
			case MediaVideoCodec::Theora: return L"Theora";
			case MediaVideoCodec::H263: return L"H.263";
			case MediaVideoCodec::FLV1: return L"FLV1";
			case MediaVideoCodec::Other:
			{
				static const std::pair<const wchar_t*, const wchar_t*> codecNames[] = { { L"dnxhd", L"DNxHD" }, { L"cfhd", L"CineForm" }, { L"dvvideo", L"DV" }, { L"ffv1", L"FFV1" }, { L"utvideo", L"Ut Video" }, { L"huffyuv", L"HuffYUV" }, { L"rawvideo", L"RAW" }, { L"rv40", L"RealVideo" }, { L"vvc", L"H.266" }, { L"qtrle", L"QuickTime RLE" } };
				for (const auto& name : codecNames)
				{
					if (info.codecName == name.first)
						return name.second;
				}
				return ToUpper(info.codecName);
			}
			default: return Tr(L"Unknown");
		}
	}

	std::wstring GetMediaColorSpaceLabel(MediaColorSpace colorSpace)
	{
		switch (colorSpace)
		{
			case MediaColorSpace::Rec709SDR: return L"Rec. 709 SDR";
			case MediaColorSpace::Rec2020PQ: return L"Rec. 2020 PQ (HDR10)";
			case MediaColorSpace::Rec2020HLG: return L"Rec. 2020 HLG";
			case MediaColorSpace::Rec2020SDR: return L"Rec. 2020 SDR";
			case MediaColorSpace::DisplayP3: return L"Display P3";
			case MediaColorSpace::Rec601SDR: return L"Rec. 601 SDR";
			case MediaColorSpace::SRGB: return L"sRGB";
			default: return Tr(L"Not specified");
		}
	}

	std::wstring GetMediaDurationLabel(double seconds)
	{
		long long total = (long long)std::llround(std::max(0.0, seconds));
		int sec = (int)(total % 60);
		long long minutes = total / 60;
		wchar_t buffer[32] = {};
		if (minutes >= 60)
			swprintf_s(buffer, L"%lld:%02d:%02d", minutes / 60, (int)(minutes % 60), sec);
		else
			swprintf_s(buffer, L"%02d:%02d", (int)minutes, sec);
		return buffer;
	}

	std::wstring GetMediaResolutionLabel(const MediaInfo& info)
	{
		if (info.width <= 0 || info.height <= 0)
			return Tr(L"Adapted");
		return std::to_wstring(info.width) + L"×" + std::to_wstring(info.height);
	}

	std::wstring GetMediaFrameRateLabel(const MediaInfo& info)
	{
		if (info.frameRate <= 0.0)
			return Tr(L"Not specified");
		return FormatNumber(info.frameRate, L"%.2f") + Tr(L" fps");
	}

	std::wstring GetMediaAspectRatioLabel(const MediaInfo& info)
	{
		if (info.width <= 0 || info.height <= 0)
			return Tr(L"Original");

		int a = info.width;
		int b = info.height;
		while (b != 0)
		{
			int remainder = a % b;
			a = b;
			b = remainder;
		}

		int width = info.width / std::max(1, a);
		int height = info.height / std::max(1, a);
		if (width == 16 && height == 9)
			return L"16:9";
		if (width == 9 && height == 16)
			return L"9:16";
		if (width == 4 && height == 3)
			return L"4:3";
		if (width == 3 && height == 4)
			return L"3:4";
		if (width == 1 && height == 1)
			return L"1:1";
		if (width == 21 && height == 9)
			return L"21:9";
		return std::to_wstring(width) + L":" + std::to_wstring(height);
	}

	/* A rare kind of file is called like its ending. */
	static std::wstring GetContainerText(const MediaInfo& info)
	{
		std::wstring extension = ExtensionOf(info.path);
		return info.container == MediaContainer::Unknown && extension.size() > 1 ? ToUpper(extension.substr(1)) : GetMediaContainerLabel(info.container);
	}

	std::wstring GetMediaSummaryLine(const MediaInfo& info)
	{
		if (info.mediaType == MediaType::Audio)
		{
			std::wstring line = GetMediaCodecLabel(info);
			std::wstring rate = FormatSampleRate(info.audioSampleRate);
			if (rate.empty() == false)
				line += L" · " + rate;
			std::wstring channels = FormatChannels(info.audioChannels);
			if (channels.empty() == false)
				line += L" · " + channels;
			return line;
		}

		if (info.mediaType == MediaType::Image)
		{
			std::wstring line = GetMediaCodecLabel(info);
			if (info.width > 0 && info.height > 0)
				line += L" · " + GetMediaResolutionLabel(info);
			if (info.isAnimated)
				line += Tr(L" · Animated");
			else if (info.hasAlpha)
				line += Tr(L" · Alpha");
			return line;
		}

		return GetMediaCodecLabel(info) + L" · " + GetContainerText(info) + L" · " + GetMediaColorSpaceLabel(info.colorSpace);
	}

	std::wstring GetMediaDetailsText(const MediaInfo& info)
	{
		std::wstring text = info.fileName + L"\n";
		text += GetMediaSummaryLine(info) + L"\n";
		if (info.mediaType == MediaType::Audio)
		{
			text += GetMediaDurationLabel(info.durationSeconds);
			std::wstring bitRate = FormatBitRate(info.bitRate);
			if (bitRate.empty() == false)
				text += L" · " + bitRate;
			text += L"\n";
			if (info.audioSampleRate > 0)
				text += Tr(L"Sample rate: ") + FormatSampleRate(info.audioSampleRate) + Tr(L", channels: ") + std::to_wstring(info.audioChannels) + L"\n";
			text += Tr(L"Double-click to add it to the timeline");
			return text;
		}

		if (info.mediaType == MediaType::Image)
		{
			text += GetMediaResolutionLabel(info);
			if (info.isAnimated && info.durationSeconds > 0.0)
				text += L" · " + GetMediaDurationLabel(info.durationSeconds) + L" · " + GetMediaFrameRateLabel(info);
			text += L"\n";
			text += Tr(L"Format: ") + GetContainerText(info);
			if (info.hasAlpha)
				text += Tr(L", alpha channel");
			if (info.isAnimated)
				text += Tr(L", animated");
			text += L"\n";
			text += Tr(L"Double-click to add it to the timeline (5 s)");
			return text;
		}

		text += GetMediaResolutionLabel(info) + L" · " + GetMediaFrameRateLabel(info) + L" · " + GetMediaDurationLabel(info.durationSeconds) + L"\n";
		text += Tr(L"Stream: ") + (info.pixelFormat.empty() ? Tr(L"unknown") : info.pixelFormat) + L", " + std::to_wstring(info.bitDepth) + Tr(L" bit");
		if (info.hasAlpha)
			text += Tr(L", alpha channel");
		text += L"\n";
		if (info.hasAudio)
			text += Tr(L"Audio: ") + (info.audioCodec.empty() ? Tr(L"yes") : GetMediaAudioCodecLabel(info.audioCodec)) + L", " + std::to_wstring(info.audioChannels) + Tr(L" ch, ") + std::to_wstring(info.audioSampleRate) + Tr(L" Hz\n");
		text += Tr(L"Double-click to add it to the timeline");
		return text;
	}

	std::wstring GetMediaProbeReport(const MediaInfo& info, bool ok, const std::wstring& error)
	{
		std::wstring report;
		report += L"ok=" + std::wstring(ok ? L"1" : L"0") + L"\n";
		report += L"file=" + info.fileName + L"\n";
		report += L"type=" + GetMediaTypeLabel(info.mediaType) + L"\n";
		report += L"container=" + GetContainerText(info) + L"\n";
		report += L"codec=" + GetMediaCodecLabel(info) + L"\n";
		report += L"codec_name=" + info.codecName + L"\n";
		report += L"profile=" + info.profile + L"\n";
		report += L"pix_fmt=" + info.pixelFormat + L"\n";
		report += L"width=" + std::to_wstring(info.width) + L"\n";
		report += L"height=" + std::to_wstring(info.height) + L"\n";
		report += L"fps=" + FormatNumber(info.frameRate, L"%.3f") + L"\n";
		report += L"duration=" + FormatNumber(info.durationSeconds, L"%.3f") + L"\n";
		report += L"color_space=" + GetMediaColorSpaceLabel(info.colorSpace) + L"\n";
		report += L"color_primaries=" + info.colorPrimaries + L"\n";
		report += L"color_transfer=" + info.colorTransfer + L"\n";
		report += L"color_matrix=" + info.colorMatrix + L"\n";
		report += L"color_range=" + info.colorRange + L"\n";
		report += L"bit_depth=" + std::to_wstring(info.bitDepth) + L"\n";
		report += L"alpha=" + std::wstring(info.hasAlpha ? L"1" : L"0") + L"\n";
		report += L"hdr=" + std::wstring(info.isHdr ? L"1" : L"0") + L"\n";
		report += L"animated=" + std::wstring(info.isAnimated ? L"1" : L"0") + L"\n";
		report += L"has_audio=" + std::wstring(info.hasAudio ? L"1" : L"0") + L"\n";
		report += L"has_video=" + std::wstring(info.hasVideo ? L"1" : L"0") + L"\n";
		report += L"audio=" + info.audioCodec + L"/" + std::to_wstring(info.audioChannels) + L"/" + std::to_wstring(info.audioSampleRate) + L"\n";
		report += L"audio_codec=" + (info.audioCodec.empty() ? std::wstring(L"") : GetMediaAudioCodecLabel(info.audioCodec)) + L"\n";
		report += L"audio_bitrate=" + std::to_wstring(info.audioBitRate) + L"\n";
		report += L"format=" + info.formatName + L"\n";
		if (error.empty() == false)
			report += L"error=" + error + L"\n";
		return report;
	}

	std::wstring GetAudioTrackName(const MediaInfo& info, int audioTrack)
	{
		if (audioTrack < 0)
			return Tr(L"All tracks together");
		if (audioTrack >= (int)info.audioTracks.size())
			return Tr(L"Sound track") + L" " + std::to_wstring(audioTrack + 1);

		const MediaAudioTrack& track = info.audioTracks[(size_t)audioTrack];
		std::wstring name = Tr(L"Sound track") + L" " + std::to_wstring(audioTrack + 1);
		std::wstring language;
		if (track.language.empty() == false && track.language != L"und")
		{
			/* Windows knows the names of the languages, "rus" becomes "Russian". */
			struct Search
			{
				std::wstring code;
				std::wstring name;
			};
			static const wchar_t* const olderCodes[][2] = { { L"ger", L"deu" }, { L"fre", L"fra" }, { L"chi", L"zho" }, { L"cze", L"ces" }, { L"dut", L"nld" }, { L"gre", L"ell" }, { L"rum", L"ron" }, { L"per", L"fas" }, { L"slo", L"slk" } };
			Search search = { track.language, L"" };
			for (const auto& pair : olderCodes)
			{
				if (search.code == pair[0])
					search.code = pair[1];
			}
			EnumSystemLocalesEx([](LPWSTR locale, DWORD, LPARAM parameter) -> BOOL
			{
				Search& wanted = *(Search*)parameter;
				wchar_t code[16] = {};
				wchar_t found[96] = {};
				if (GetLocaleInfoEx(locale, LOCALE_SISO639LANGNAME2, code, 16) == 0 || wanted.code != code || GetLocaleInfoEx(locale, LOCALE_SLOCALIZEDLANGUAGENAME, found, 96) == 0)
					return TRUE;
				wanted.name = found;
				return FALSE;
			}, LOCALE_ALL, (LPARAM)&search, nullptr);
			language = search.name.empty() ? track.language : search.name;
		}
		for (const std::wstring& part : { language, track.title })
		{
			if (part.empty() == false)
				name += L" · " + part;
		}
		return name + L" · " + FormatChannels(track.channels);
	}
}
