#include "Media.h"
#include "MediaParts.h"

#include "Json.h"

#include <shlobj.h>
#include <wincodec.h>
#include <sstream>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")






/* What a file is: its kind, its streams, its size and its length. */
namespace QuickCut
{
	using namespace MediaParts;

	static std::string ToLowerAscii(std::string text)
	{
		for (char& character : text)
		{
			if (character >= 'A' && character <= 'Z')
				character = (char)(character - 'A' + 'a');
		}
		return text;
	}

	static double ParseRational(const std::string& text)
	{
		size_t slash = text.find('/');
		if (slash == std::string::npos)
			return std::strtod(text.c_str(), nullptr);

		double numerator = std::strtod(text.substr(0, slash).c_str(), nullptr);
		double denominator = std::strtod(text.substr(slash + 1).c_str(), nullptr);
		return std::fabs(denominator) > 0.000001 ? numerator / denominator : 0.0;
	}

	/* ------------------------------------------------------------------------------------------------------------------ */
	/* Codec, alpha, rotation and colour space classification.                                                           */
	/* ------------------------------------------------------------------------------------------------------------------ */

	static bool PixelFormatHasAlpha(const std::wstring& pixelFormat)
	{
		std::wstring format = ToLower(pixelFormat);
		if (format.empty())
			return false;

		if (format.rfind(L"yuva", 0) == 0 || format.rfind(L"ya", 0) == 0)
			return true;
		if (format == L"pal8")
			return true;

		static const wchar_t* const markers[] = { L"rgba", L"bgra", L"argb", L"abgr", L"gbrap", L"gray8a", L"gray16a", L"ga8", L"ga16" };
		for (const wchar_t* marker : markers)
		{
			if (format.find(marker) != std::wstring::npos)
				return true;
		}

		return false;
	}

	/* Looks for an alpha_mode marker anywhere in the video stream description (tags, side data, Apple alpha layer). */
	static bool HasAlphaTag(const JsonValue& value)
	{
		if (value.type == JsonValue::Type::Object)
		{
			for (const auto& entry : value.object)
			{
				if (entry.first == "alpha_mode")
				{
					if (entry.second.type == JsonValue::Type::Number && entry.second.number != 0.0)
						return true;
					if (entry.second.type == JsonValue::Type::Bool && entry.second.boolean)
						return true;
					if (entry.second.type == JsonValue::Type::String)
					{
						std::string mode = ToLowerAscii(entry.second.string);
						if (mode.empty() == false && mode != "0" && mode != "none" && mode != "unspecified" && mode != "false")
							return true;
					}
				}

				if (HasAlphaTag(entry.second))
					return true;
			}
		}
		else if (value.type == JsonValue::Type::Array)
		{
			for (const JsonValue& element : value.array)
			{
				if (HasAlphaTag(element))
					return true;
			}
		}

		return false;
	}

	/* Reads a big-endian 32-bit integer from a byte buffer. */
	static unsigned int ReadBigEndian32(const BYTE* data)
	{
		return ((unsigned int)data[0] << 24) | ((unsigned int)data[1] << 16) | ((unsigned int)data[2] << 8) | (unsigned int)data[3];
	}

	static bool IsMovContainerType(const BYTE* type)
	{
		static const char* const containers[] = { "moov", "trak", "mdia", "minf", "stbl", "edts", "dinf", "udta" };
		for (const char* container : containers)
		{
			if (std::memcmp(type, container, 4) == 0)
				return true;
		}

		return false;
	}

	/* Walks QuickTime atoms and looks for a vmhd graphics mode that declares straight or premultiplied alpha. */
	static void ScanMovAlphaBoxes(const BYTE* data, size_t start, size_t end, bool& alpha)
	{
		size_t position = start;
		while (position + 8 <= end)
		{
			uint64_t boxSize = ReadBigEndian32(data + position);
			size_t headerSize = 8;
			if (boxSize == 1)
			{
				if (position + 16 > end)
					break;
				boxSize = ((uint64_t)ReadBigEndian32(data + position + 8) << 32) | (uint64_t)ReadBigEndian32(data + position + 12);
				headerSize = 16;
			}
			else if (boxSize == 0)
			{
				boxSize = end - position;
			}

			if (boxSize < headerSize || boxSize > end - position)
				break;

			const BYTE* type = data + position + 4;
			if (std::memcmp(type, "vmhd", 4) == 0)
			{
				if (boxSize >= headerSize + 6)
				{
					unsigned int graphicsMode = ((unsigned int)data[position + headerSize + 4] << 8) | (unsigned int)data[position + headerSize + 5];
					if (graphicsMode != 0 && graphicsMode != 0x40)
						alpha = true;
				}
			}
			else if (IsMovContainerType(type))
			{
				ScanMovAlphaBoxes(data, position + headerSize, position + (size_t)boxSize, alpha);
			}

			position += (size_t)boxSize;
		}
	}

	/* True when the MOV/MP4 moov atom marks a video track with an alpha graphics mode (Apple HEVC with alpha). */
	static bool HasMovAlphaGraphicsMode(const std::wstring& path)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		LARGE_INTEGER fileSize = {};
		if (GetFileSizeEx(file, &fileSize) == FALSE)
		{
			CloseHandle(file);
			return false;
		}

		bool alpha = false;
		long long position = 0;
		while (position + 8 <= fileSize.QuadPart)
		{
			BYTE header[16] = {};
			DWORD read = 0;
			if (ReadFile(file, header, 8, &read, nullptr) == FALSE || read != 8)
				break;

			uint64_t boxSize = ReadBigEndian32(header);
			size_t headerSize = 8;
			if (boxSize == 1)
			{
				if (ReadFile(file, header + 8, 8, &read, nullptr) == FALSE || read != 8)
					break;
				boxSize = ((uint64_t)ReadBigEndian32(header + 8) << 32) | (uint64_t)ReadBigEndian32(header + 12);
				headerSize = 16;
			}
			else if (boxSize == 0)
			{
				boxSize = (uint64_t)(fileSize.QuadPart - position);
			}

			if (boxSize < headerSize || boxSize > (uint64_t)(fileSize.QuadPart - position))
				break;

			if (std::memcmp(header + 4, "moov", 4) == 0)
			{
				uint64_t contentSize = boxSize - headerSize;
				if (contentSize > 0 && contentSize <= 64ull * 1024ull * 1024ull)
				{
					std::vector<BYTE> moov((size_t)contentSize);
					if (ReadFile(file, moov.data(), (DWORD)contentSize, &read, nullptr) != FALSE && read == (DWORD)contentSize)
						ScanMovAlphaBoxes(moov.data(), 0, moov.size(), alpha);
				}
				break;
			}

			position += (long long)boxSize;
			LARGE_INTEGER next = {};
			next.QuadPart = position;
			if (SetFilePointerEx(file, next, nullptr, FILE_BEGIN) == FALSE)
				break;
		}

		CloseHandle(file);
		return alpha;
	}

	static bool ReadWholeFileBytes(const std::wstring& path, std::vector<BYTE>& data, size_t maximumBytes)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		LARGE_INTEGER size = {};
		if (GetFileSizeEx(file, &size) == FALSE || size.QuadPart <= 0 || (uint64_t)size.QuadPart > maximumBytes)
		{
			CloseHandle(file);
			return false;
		}

		data.resize((size_t)size.QuadPart);
		DWORD read = 0;
		bool ok = ReadFile(file, data.data(), (DWORD)data.size(), &read, nullptr) != FALSE && read == (DWORD)data.size();
		CloseHandle(file);
		if (ok == false)
			data.clear();
		return ok;
	}

	/* Parses the acTL and fcTL chunks of an APNG: the frame count and the total play time. */
	static bool ReadApngAnimationInfo(const std::wstring& path, int& frameCount, double& durationSeconds)
	{
		frameCount = 0;
		durationSeconds = 0.0;
		std::vector<BYTE> data;
		if (ReadWholeFileBytes(path, data, 64u * 1024u * 1024u) == false || data.size() < 8)
			return false;
		static const BYTE signature[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
		if (std::memcmp(data.data(), signature, 8) != 0)
			return false;

		bool hasAnimationControl = false;
		size_t position = 8;
		while (position + 12 <= data.size())
		{
			unsigned int length = ReadBigEndian32(data.data() + position);
			const BYTE* type = data.data() + position + 4;
			size_t payload = position + 8;
			if (payload + (size_t)length + 4 > data.size())
				break;

			if (std::memcmp(type, "acTL", 4) == 0 && length >= 8)
			{
				frameCount = (int)ReadBigEndian32(data.data() + payload);
				hasAnimationControl = true;
			}
			else if (std::memcmp(type, "fcTL", 4) == 0 && length >= 26)
			{
				unsigned int numerator = ((unsigned int)data[payload + 20] << 8) | (unsigned int)data[payload + 21];
				unsigned int denominator = ((unsigned int)data[payload + 22] << 8) | (unsigned int)data[payload + 23];
				if (denominator == 0)
					denominator = 100;
				durationSeconds += (double)numerator / (double)denominator;
			}
			else if (std::memcmp(type, "IEND", 4) == 0)
			{
				break;
			}

			position = payload + (size_t)length + 4;
		}

		return hasAnimationControl && frameCount > 1;
	}

	/* Parses the ANIM and ANMF chunks of an animated WebP: the frame count and the total play time. */
	static bool ReadWebpAnimationInfo(const std::wstring& path, int& frameCount, double& durationSeconds)
	{
		frameCount = 0;
		durationSeconds = 0.0;
		std::vector<BYTE> data;
		if (ReadWholeFileBytes(path, data, 128u * 1024u * 1024u) == false || data.size() < 12)
			return false;
		if (std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "WEBP", 4) != 0)
			return false;

		bool hasAnimation = false;
		size_t position = 12;
		while (position + 8 <= data.size())
		{
			const BYTE* type = data.data() + position;
			uint32_t size = (uint32_t)data[position + 4] | ((uint32_t)data[position + 5] << 8) | ((uint32_t)data[position + 6] << 16) | ((uint32_t)data[position + 7] << 24);
			size_t payload = position + 8;
			if (payload + size > data.size())
				size = (uint32_t)(data.size() - payload);

			if (std::memcmp(type, "ANIM", 4) == 0)
			{
				hasAnimation = true;
			}
			else if (std::memcmp(type, "ANMF", 4) == 0 && size >= 16)
			{
				frameCount++;
				unsigned int milliseconds = (unsigned int)data[payload + 12] | ((unsigned int)data[payload + 13] << 8) | ((unsigned int)data[payload + 14] << 16);
				durationSeconds += (double)milliseconds / 1000.0;
			}

			position = payload + (size_t)size + (size & 1);
		}

		return hasAnimation && frameCount > 1;
	}

	static int DetectRotation(const JsonValue& stream)
	{
		double rotation = 0.0;
		const JsonValue* sideDataList = stream.Find("side_data_list");
		if (sideDataList != nullptr && sideDataList->type == JsonValue::Type::Array)
		{
			for (const JsonValue& sideData : sideDataList->array)
			{
				const JsonValue* rotationValue = sideData.Find("rotation");
				if (rotationValue != nullptr)
				{
					rotation = JsonNumber(&sideData, "rotation", 0.0);
					break;
				}
			}
		}

		if (rotation == 0.0)
		{
			const JsonValue* tags = stream.Find("tags");
			if (tags != nullptr)
				rotation = JsonNumber(tags, "rotate", 0.0);
		}

		int normalized = (int)std::llround(rotation) % 360;
		if (normalized < 0)
			normalized += 360;
		return normalized;
	}

	static int InferBitDepth(const JsonValue& stream, const std::wstring& pixelFormat)
	{
		double raw = JsonNumber(&stream, "bits_per_raw_sample", 0.0);
		if (raw < 8.0)
			raw = JsonNumber(&stream, "bits_per_sample", 0.0);
		if (raw >= 8.0 && raw <= 16.0)
			return (int)std::llround(raw);

		std::wstring format = ToLower(pixelFormat);
		if (format.find(L"p010") != std::wstring::npos || format.find(L"p210") != std::wstring::npos)
			return 10;
		if (format.find(L"p016") != std::wstring::npos || format.find(L"p216") != std::wstring::npos)
			return 16;

		static const wchar_t* const markers[] = { L"16le", L"16be", L"14le", L"14be", L"12le", L"12be", L"10le", L"10be", L"9le", L"9be" };
		for (const wchar_t* marker : markers)
		{
			if (format.find(marker) != std::wstring::npos)
				return _wtoi(marker);
		}

		return 8;
	}

	static MediaColorSpace ClassifyColorSpace(const std::wstring& primaries, const std::wstring& transfer, const std::wstring& matrix, int width, int height)
	{
		std::wstring p = ToLower(primaries);
		std::wstring t = ToLower(transfer);
		std::wstring m = ToLower(matrix);
		auto isUnknown = [](const std::wstring& value)
		{
			return value.empty() || value == L"unknown" || value == L"unspecified" || value == L"reserved";
		};

		if (t == L"smpte2084" || t == L"smpte-st-2084" || t == L"pq")
			return MediaColorSpace::Rec2020PQ;
		if (t == L"arib-std-b67" || t == L"hlg")
			return MediaColorSpace::Rec2020HLG;

		if (p == L"smpte432" || p == L"smpte431" || p == L"p3" || p == L"dci-p3")
			return MediaColorSpace::DisplayP3;
		if (p == L"bt2020")
			return MediaColorSpace::Rec2020SDR;
		if (p == L"bt709")
			return (t == L"iec61966-2-1" || t == L"srgb") ? MediaColorSpace::SRGB : MediaColorSpace::Rec709SDR;
		if (p == L"smpte170m" || p == L"bt470bg" || p == L"bt470m" || p == L"smpte240m")
			return MediaColorSpace::Rec601SDR;

		if (t == L"iec61966-2-1" || t == L"srgb")
			return MediaColorSpace::SRGB;
		if (m == L"smpte170m" || m == L"bt470bg")
			return MediaColorSpace::Rec601SDR;
		if (m == L"bt2020nc" || m == L"bt2020c")
			return MediaColorSpace::Rec2020SDR;
		if (m == L"bt709")
			return MediaColorSpace::Rec709SDR;

		/* Untagged SDR video: HD and larger is treated as Rec. 709, SD as Rec. 601, as players commonly do. */
		if (isUnknown(p) && isUnknown(t))
		{
			if (width >= 1280 || height > 576)
				return MediaColorSpace::Rec709SDR;
			if (width > 0 && height > 0)
				return MediaColorSpace::Rec601SDR;
		}

		return MediaColorSpace::Unknown;
	}

	static const wchar_t* const videoExtensions[] =
	{
		L".mp4", L".mov", L".m4v", L".mkv", L".webm", L".avi", L".wmv", L".flv", L".ts", L".mts", L".m2ts", L".mpg", L".mpeg", L".3gp", L".3g2", L".ogv", L".vob", L".asf",
		L".f4v", L".mxf", L".dv", L".qt", L".mpe", L".mpv", L".m1v", L".m2v", L".mp4v", L".m2t", L".m2p", L".tp", L".trp", L".mod", L".tod", L".rm", L".rmvb", L".divx", L".xvid", L".ogm", L".wtv", L".dvr-ms",
		L".nut", L".ivf", L".y4m", L".amv", L".gxf", L".insv", L".lrv", L".mjpg", L".mjpeg", L".h264", L".264", L".avc", L".h265", L".265", L".hevc", L".vvc", L".266", L".obu", L".bik", L".smk",
	};
	static const wchar_t* const audioExtensions[] =
	{
		L".mp3", L".wav", L".flac", L".ogg", L".oga", L".opus", L".m4a", L".m4b", L".m4r", L".aac", L".wma", L".aiff", L".aif", L".aifc", L".ape", L".wv", L".mka", L".ac3", L".eac3", L".amr", L".mp2", L".mpc",
		L".ec3", L".dts", L".dtshd", L".thd", L".mlp", L".tta", L".tak", L".caf", L".au", L".snd", L".w64", L".rf64", L".bwf", L".voc", L".spx", L".gsm", L".ra", L".dsf", L".dff", L".shn", L".mp1", L".mpa", L".m2a", L".adts", L".awb", L".weba",
	};
	static const wchar_t* const imageExtensions[] =
	{
		L".png", L".apng", L".jpg", L".jpeg", L".jpe", L".jfif", L".webp", L".gif", L".ico", L".svg", L".bmp", L".dib", L".tif", L".tiff", L".avif", L".tga", L".pcx", L".qoi",
		L".heic", L".heif", L".hif", L".jxl", L".psd", L".exr", L".hdr", L".dds", L".jp2", L".j2k", L".jpx", L".ppm", L".pgm", L".pbm", L".pnm", L".pam", L".sgi", L".ras", L".xbm", L".xpm",
		L".dng", L".cr2", L".cr3", L".nef", L".arw", L".orf", L".rw2", L".raf", L".pef", L".srw",
	};

	/* Windows itself reads these, some of them only with an extension from its store. */
	static const wchar_t* const convertedExtensions[] = { L".heic", L".heif", L".hif", L".jxl", L".exr", L".hdr", L".dng", L".cr2", L".cr3", L".nef", L".arw", L".orf", L".rw2", L".raf", L".pef", L".srw" };

	static bool IsVideoExtension(const std::wstring& extension)
	{
		return ExtensionMatches(extension, videoExtensions);
	}

	static bool IsAudioExtension(const std::wstring& extension)
	{
		return ExtensionMatches(extension, audioExtensions);
	}

	static bool IsImageExtension(const std::wstring& extension)
	{
		return ExtensionMatches(extension, imageExtensions);
	}

	static MediaContainer ClassifyContainer(const std::wstring& extension, const std::wstring& formatName)
	{
		if (extension == L".mp4") return MediaContainer::Mp4;
		if (extension == L".mov" || extension == L".qt") return MediaContainer::Mov;
		if (extension == L".m4v") return MediaContainer::M4v;
		if (extension == L".mkv") return MediaContainer::Mkv;
		if (extension == L".webm") return MediaContainer::WebM;
		if (extension == L".avi") return MediaContainer::Avi;
		if (extension == L".wmv" || extension == L".asf") return MediaContainer::Wmv;
		if (extension == L".flv") return MediaContainer::Flv;
		if (extension == L".ts" || extension == L".mts" || extension == L".m2ts" || extension == L".m2t" || extension == L".tp" || extension == L".trp") return MediaContainer::Ts;
		if (extension == L".mpg" || extension == L".mpeg" || extension == L".mpe" || extension == L".vob" || extension == L".mod" || extension == L".tod" || extension == L".m2p") return MediaContainer::Mpg;
		if (extension == L".3gp" || extension == L".3g2") return MediaContainer::ThreeGp;
		if (extension == L".ogv") return MediaContainer::Ogv;
		if (extension == L".mp3") return MediaContainer::Mp3;
		if (extension == L".wav") return MediaContainer::Wav;
		if (extension == L".flac") return MediaContainer::Flac;
		if (extension == L".ogg" || extension == L".oga") return MediaContainer::Ogg;
		if (extension == L".opus") return MediaContainer::Opus;
		if (extension == L".m4a" || extension == L".m4b" || extension == L".m4r") return MediaContainer::M4a;
		if (extension == L".aac") return MediaContainer::Aac;
		if (extension == L".wma") return MediaContainer::Wma;
		if (extension == L".aiff" || extension == L".aif" || extension == L".aifc") return MediaContainer::Aiff;
		if (extension == L".ape" || extension == L".mpc") return MediaContainer::Ape;
		if (extension == L".wv") return MediaContainer::WavPack;
		if (extension == L".mka") return MediaContainer::Mka;
		if (extension == L".ac3" || extension == L".eac3") return MediaContainer::Ac3;
		if (extension == L".amr") return MediaContainer::Amr;
		if (extension == L".mp2") return MediaContainer::Mp3;
		if (extension == L".png") return MediaContainer::Png;
		if (extension == L".apng") return MediaContainer::Apng;
		if (extension == L".jpg" || extension == L".jpeg" || extension == L".jpe" || extension == L".jfif") return MediaContainer::Jpeg;
		if (extension == L".webp") return MediaContainer::WebP;
		if (extension == L".gif") return MediaContainer::Gif;
		if (extension == L".ico") return MediaContainer::Ico;
		if (extension == L".svg") return MediaContainer::Svg;
		if (extension == L".bmp" || extension == L".dib") return MediaContainer::Bmp;
		if (extension == L".tif" || extension == L".tiff") return MediaContainer::Tiff;
		if (extension == L".avif") return MediaContainer::Avif;
		if (extension == L".tga") return MediaContainer::Tga;
		if (extension == L".pcx") return MediaContainer::Pcx;
		if (extension == L".qoi") return MediaContainer::Qoi;

		std::wstring format = ToLower(formatName);
		if (format.find(L"matroska") != std::wstring::npos || format.find(L"webm") != std::wstring::npos)
			return extension == L".webm" ? MediaContainer::WebM : MediaContainer::Mkv;
		if (format.find(L"avi") != std::wstring::npos)
			return MediaContainer::Avi;
		if (format.find(L"mp3") != std::wstring::npos)
			return MediaContainer::Mp3;
		if (format.find(L"wav") != std::wstring::npos)
			return MediaContainer::Wav;
		if (format.find(L"flac") != std::wstring::npos)
			return MediaContainer::Flac;
		if (format.find(L"ogg") != std::wstring::npos)
			return MediaContainer::Ogg;
		if (format.find(L"mov") != std::wstring::npos || format.find(L"mp4") != std::wstring::npos)
			return MediaContainer::Mp4;
		return MediaContainer::Unknown;
	}

	static MediaImageCodec ClassifyImageCodec(const std::wstring& extension, const std::wstring& codecName, const std::wstring& formatName)
	{
		if (extension == L".ico")
			return MediaImageCodec::Ico;

		std::wstring format = ToLower(formatName);
		if (codecName == L"apng")
			return MediaImageCodec::Apng;
		if (codecName == L"gif")
			return MediaImageCodec::Gif;
		if (codecName == L"webp_anim" || format.find(L"webp_anim") != std::wstring::npos)
			return MediaImageCodec::AnimatedWebP;
		if (codecName == L"webp")
			return MediaImageCodec::WebP;
		if (codecName == L"png")
			return format.find(L"apng") != std::wstring::npos ? MediaImageCodec::Apng : MediaImageCodec::Png;
		if (codecName == L"mjpeg" || codecName == L"jpeg" || codecName == L"jpegls")
			return MediaImageCodec::Jpeg;
		if (codecName == L"bmp")
			return MediaImageCodec::Bmp;
		if (codecName == L"tiff")
			return MediaImageCodec::Tiff;
		if (codecName == L"targa")
			return MediaImageCodec::Tga;
		if (codecName == L"pcx")
			return MediaImageCodec::Pcx;
		if (codecName == L"qoi")
			return MediaImageCodec::Qoi;
		if ((codecName == L"av1" || codecName == L"libaom-av1") && (extension == L".avif" || format.find(L"avif") != std::wstring::npos))
			return MediaImageCodec::Avif;

		if (extension == L".apng") return MediaImageCodec::Apng;
		if (extension == L".png") return MediaImageCodec::Png;
		if (extension == L".jpg" || extension == L".jpeg" || extension == L".jpe" || extension == L".jfif") return MediaImageCodec::Jpeg;
		if (extension == L".webp") return MediaImageCodec::WebP;
		if (extension == L".gif") return MediaImageCodec::Gif;
		if (extension == L".ico") return MediaImageCodec::Ico;
		if (extension == L".svg") return MediaImageCodec::Svg;
		if (extension == L".bmp" || extension == L".dib") return MediaImageCodec::Bmp;
		if (extension == L".tif" || extension == L".tiff") return MediaImageCodec::Tiff;
		if (extension == L".avif") return MediaImageCodec::Avif;
		if (extension == L".tga") return MediaImageCodec::Tga;
		if (extension == L".pcx") return MediaImageCodec::Pcx;
		if (extension == L".qoi") return MediaImageCodec::Qoi;
		return codecName.empty() ? MediaImageCodec::Unknown : MediaImageCodec::Other;
	}

	static MediaVideoCodec ClassifyVideoCodec(const std::wstring& codecName, const std::wstring& profile, bool hasAlpha)
	{
		if (codecName == L"h264")
			return MediaVideoCodec::H264;
		if (codecName == L"hevc")
			return hasAlpha ? MediaVideoCodec::HEVCAlpha : MediaVideoCodec::HEVC;
		if (codecName == L"av1")
			return MediaVideoCodec::AV1;
		if (codecName == L"prores")
			return (hasAlpha || profile.rfind(L"4444", 0) == 0) ? MediaVideoCodec::ProResAlpha : MediaVideoCodec::ProRes;
		if (codecName == L"vp9")
			return MediaVideoCodec::VP9;
		if (codecName == L"vp8")
			return MediaVideoCodec::VP8;
		if (codecName == L"mpeg4" || codecName == L"msmpeg4v3" || codecName == L"msmpeg4v2" || codecName == L"msmpeg4v1")
			return MediaVideoCodec::MPEG4;
		if (codecName == L"mpeg2video" || codecName == L"mpeg1video")
			return MediaVideoCodec::MPEG2;
		if (codecName == L"mjpeg" || codecName == L"mjpegb")
			return MediaVideoCodec::MJPEG;
		if (codecName == L"vc1" || codecName == L"wmv3" || codecName == L"wmv3image")
			return MediaVideoCodec::VC1;
		if (codecName == L"theora")
			return MediaVideoCodec::Theora;
		if (codecName == L"h263" || codecName == L"h263p" || codecName == L"h263i")
			return MediaVideoCodec::H263;
		if (codecName == L"flv1")
			return MediaVideoCodec::FLV1;
		return codecName.empty() ? MediaVideoCodec::Unknown : MediaVideoCodec::Other;
	}

	static bool ImageCodecIsAnimated(MediaImageCodec codec)
	{
		return codec == MediaImageCodec::Apng || codec == MediaImageCodec::Gif || codec == MediaImageCodec::AnimatedWebP;
	}

	/* Raw streams and files whose end is missing don't say how long they are, so all of their packets are read once. */
	static double MeasureDuration(const std::wstring& path, bool isVideo, double frameRate)
	{
		std::wstring command = QuoteArgument(LocateMediaBackend().ffprobe) + L" -v error -select_streams " + (isVideo ? L"v:0" : L"a:0") + L" -count_packets -show_entries stream=nb_read_packets:packet=pts_time,duration_time -of csv=p=0 " + QuoteArgument(path);
		ProcessOutput output = RunProcess(command, 300000);
		if (output.started == false || output.timedOut)
			return 0.0;

		double end = 0.0;
		double packets = 0.0;
		double sum = 0.0; // Without times the lengths of the packets are added.
		std::istringstream lines(output.standardOutput);
		std::string line;
		while (std::getline(lines, line))
		{
			size_t comma = line.find(',');
			if (comma == std::string::npos)
				packets = std::max(packets, std::atof(line.c_str()));
			else if (line.compare(0, 3, "N/A") == 0)
				sum += std::atof(line.c_str() + comma + 1);
			else
				end = std::max(end, std::atof(line.c_str()) + std::atof(line.c_str() + comma + 1));
		}
		end = std::max(end, sum);
		return end > 0.0 ? end : isVideo && frameRate > 0.0 ? packets / frameRate : 0.0;
	}

	std::wstring GetMediaFilePatterns(MediaType type)
	{
		std::wstring patterns;
		auto add = [&patterns](const auto& extensions)
		{
			for (const wchar_t* extension : extensions)
				patterns += (patterns.empty() ? L"*" : L";*") + std::wstring(extension);
		};
		if (type == MediaType::Video || type == MediaType::Unknown)
			add(videoExtensions);
		if (type == MediaType::Audio || type == MediaType::Unknown)
			add(audioExtensions);
		if (type == MediaType::Image || type == MediaType::Unknown)
			add(imageExtensions);
		return patterns;
	}

	/* With the codecs of Windows. */
	static bool ConvertWithWindows(const std::wstring& path, const std::wstring& target)
	{
		HRESULT started = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		bool isDone = false;
		IWICImagingFactory* factory = nullptr;
		IWICBitmapDecoder* decoder = nullptr;
		IWICBitmapFrameDecode* frame = nullptr;
		IWICFormatConverter* converter = nullptr;
		UINT width = 0;
		UINT height = 0;
		if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&factory)) &&
			SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) &&
			SUCCEEDED(decoder->GetFrame(0, &frame)) &&
			SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
			SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) &&
			SUCCEEDED(converter->GetSize(&width, &height)) && width > 0 && height > 0 && (unsigned long long)width * height < 400000000ull)
		{
			MediaDecodedFrame picture;
			picture.width = (int)width;
			picture.height = (int)height;
			picture.pixels.resize((size_t)width * height * 4);
			isDone = SUCCEEDED(converter->CopyPixels(nullptr, width * 4, (UINT)picture.pixels.size(), picture.pixels.data())) && SaveMediaFrameToPng(picture, target, nullptr);
		}
		for (IUnknown* object : { (IUnknown*)converter, (IUnknown*)frame, (IUnknown*)decoder, (IUnknown*)factory })
		{
			if (object != nullptr)
				object->Release();
		}
		if (SUCCEEDED(started))
			CoUninitialize();
		return isDone;
	}

	std::wstring ConvertPictureFile(const std::wstring& path, std::wstring& error)
	{
		std::wstring extension = ExtensionOf(path);
		WIN32_FILE_ATTRIBUTE_DATA data = {};
		if (ExtensionMatches(extension, convertedExtensions) == false || GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) == FALSE)
			return path;

		/* The name has the time and the size in it, so a picture that's changed later is read again. */
		wchar_t folder[MAX_PATH] = {};
		if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, folder)))
			return path;
		std::wstring target = std::wstring(folder) + L"\\QuickCut\\Made";
		SHCreateDirectoryExW(nullptr, target.c_str(), nullptr);
		size_t hash = std::hash<std::wstring>()(ToLower(path) + std::to_wstring(data.ftLastWriteTime.dwLowDateTime) + L"|" + std::to_wstring(data.nFileSizeLow));
		std::wstring name = path.substr(path.find_last_of(L"\\/") + 1);
		wchar_t number[24] = {};
		swprintf_s(number, L" %08x.png", (unsigned int)(hash & 0xFFFFFFFF));
		target += L"\\" + name.substr(0, std::min((size_t)80, name.size() - extension.size())) + number;
		if (GetSizeOfFile(target) > 0)
			return target;

		if (extension != L".exr" && extension != L".hdr" && ConvertWithWindows(path, target))
			return target;

		/* Pictures with light instead of colors get a curve that fits a screen. FFmpeg joins the parts of a HEIC file by itself. */
		std::wstring filter = extension == L".hdr" || extension == L".exr" ? L" -vf format=gbrpf32le,zscale=tin=linear:t=iec61966-2-1:pin=bt709:p=bt709:min=gbr:m=gbr,format=rgb24" : L"";
		ProcessOutput output = RunProcess(QuoteArgument(LocateMediaBackend().ffmpeg) + L" -hide_banner -loglevel error -nostdin -y -i " + QuoteArgument(path) + filter + L" -frames:v 1 " + QuoteArgument(target), 120000);
		if (output.started && output.exitCode == 0 && GetSizeOfFile(target) > 0)
			return target;

		DeleteFileW(target.c_str());
		error = extension == L".heic" || extension == L".heif" || extension == L".hif" ? Tr(L"Windows needs the \"HEIF Image Extensions\" from the Microsoft Store for this picture.") :
			extension == L".jxl" ? Tr(L"Windows needs the \"JPEG XL Image Extension\" from the Microsoft Store for this picture.") :
			extension == L".exr" || extension == L".hdr" ? Tr(L"Couldn't decode the picture ") + name : Tr(L"Windows needs the \"Raw Image Extension\" from the Microsoft Store for this picture.");
		return L"";
	}

	MediaType GetMediaTypeForPath(const std::wstring& path)
	{
		std::wstring extension = ExtensionOf(path);
		if (IsImageExtension(extension))
			return MediaType::Image;
		if (IsAudioExtension(extension))
			return MediaType::Audio;
		if (IsVideoExtension(extension))
			return MediaType::Video;
		return MediaType::Unknown;
	}

	bool IsSupportedMediaExtension(const std::wstring& path)
	{
		return GetMediaTypeForPath(path) != MediaType::Unknown;
	}

	bool IsStreamableMedia(const MediaInfo& info)
	{
		if (info.mediaType == MediaType::Video)
			return true;
		return info.mediaType == MediaType::Image && info.isAnimated;
	}

	double GetMediaTimelineDuration(const MediaInfo& info)
	{
		if (info.mediaType == MediaType::Image && info.isAnimated == false)
			return 5.0;
		if (info.durationSeconds > 0.05)
			return info.durationSeconds;
		if (info.mediaType == MediaType::Image)
			return 5.0;
		return 5.0;
	}

		bool ProbeMediaFile(const std::wstring& path, MediaInfo& info, std::wstring* error)
	{
		info = MediaInfo();
		info.path = path;
		info.fileName = FileNameOf(path);

		auto fail = [&info, error](const std::wstring& message)
		{
			info.unsupportedReason = message;
			if (error != nullptr)
				*error = message;
			return false;
		};

		if (path.empty() || FileExists(path) == false)
			return fail(Tr(L"File not found"));

		std::wstring extension = ExtensionOf(path);
		MediaType type = GetMediaTypeForPath(path);
		if (type == MediaType::Unknown)
			return fail(Tr(L"This file format isn't supported. Video (MP4, MOV, MKV, WebM, AVI...), audio (MP3, WAV, FLAC, OGG, M4A...) and pictures (PNG, JPG, WebP, APNG, GIF, ICO, SVG...) can be imported"));

		info.mediaType = type;
		info.container = ClassifyContainer(extension, L"");
		WIN32_FILE_ATTRIBUTE_DATA fileData = {};
		if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fileData) != FALSE)
			info.fileSizeBytes = ((long long)fileData.nFileSizeHigh << 32) | (long long)fileData.nFileSizeLow;

		/* SVG documents are vector images: nanosvg reads their size and rasterizes them without FFmpeg. */
		if (type == MediaType::Image && extension == L".svg")
		{
			SvgImageInfo svg;
			if (ProbeSvgImage(path, svg) == false)
				return fail(Tr(L"Couldn't read the SVG file"));

			info.container = MediaContainer::Svg;
			info.imageCodec = MediaImageCodec::Svg;
			info.codecName = L"svg";
			info.width = std::max(1, (int)std::lround(svg.width));
			info.height = std::max(1, (int)std::lround(svg.height));
			info.codedWidth = info.width;
			info.codedHeight = info.height;
			info.bitDepth = 8;
			info.colorSpace = MediaColorSpace::SRGB;
			info.hasAlpha = true;
			info.isSupported = true;
			return true;
		}

		MediaBackend backend = LocateMediaBackend();
		if (backend.ffprobe.empty() || backend.ffmpeg.empty())
			return fail(Tr(L"The built-in FFmpeg wasn't found (the ffmpeg folder with ffmpeg.exe and ffprobe.exe next to QuickCut.exe)"));

		std::wstring commandLine = QuoteArgument(backend.ffprobe) + L" -v error -print_format json -show_format -show_streams " + QuoteArgument(path);
		ProcessOutput output = RunProcess(commandLine, 60000);
		if (output.started == false)
			return fail(Tr(L"Couldn't start ffprobe"));
		if (output.timedOut)
			return fail(Tr(L"ffprobe didn't answer in time"));
		if (output.exitCode != 0)
		{
			std::wstring details = TrimText(Utf8ToWide(output.standardError));
			return fail(details.empty() ? Tr(L"ffprobe couldn't read the file") : Tr(L"ffprobe couldn't read the file: ") + details);
		}

		JsonValue root;
		JsonReader reader(output.standardOutput);
		if (reader.Parse(root) == false)
			return fail(Tr(L"Couldn't read the answer of ffprobe"));

		const JsonValue* streams = root.Find("streams");
		const JsonValue* format = root.Find("format");
		const JsonValue* video = nullptr;
		const JsonValue* audio = nullptr;
		if (streams != nullptr && streams->type == JsonValue::Type::Array)
		{
			for (const JsonValue& stream : streams->array)
			{
				std::string streamType = JsonString(&stream, "codec_type");
				if (streamType == "video" && video == nullptr)
				{
					const JsonValue* disposition = stream.Find("disposition");
					bool attachedPicture = JsonNumber(disposition, "attached_pic", 0.0) != 0.0;
					if (attachedPicture == false)
						video = &stream;
				}
				else if (streamType == "audio" && audio == nullptr)
				{
					audio = &stream;
				}
			}
		}

		info.formatName = Utf8ToWide(JsonString(format, "format_name"));
		auto readTracks = [&]()
		{
			for (const JsonValue& stream : streams->array)
			{
				if (JsonString(&stream, "codec_type") != "audio")
					continue;

				const JsonValue* tags = stream.Find("tags");
				MediaAudioTrack track;
				track.codec = ToLower(Utf8ToWide(JsonString(&stream, "codec_name")));
				track.channels = (int)std::lround(JsonNumber(&stream, "channels", 0.0));
				track.sampleRate = (int)std::lround(JsonNumber(&stream, "sample_rate", 0.0));
				track.language = Utf8ToWide(JsonString(tags, "language"));
				track.title = Utf8ToWide(JsonString(tags, "title"));

				/* MP4 files have no title but a name for the handler, most of them only say what it is. */
				std::wstring handler = Utf8ToWide(JsonString(tags, "handler_name"));
				if (track.title.empty() && handler.find(L"Handler") == std::wstring::npos && handler.find(L"handler") == std::wstring::npos && handler != L"Stereo" && handler != L"Mono")
					track.title = handler;
				info.audioTracks.push_back(track);
			}
		};

		if (type == MediaType::Image)
		{
			if (video == nullptr)
				return fail(Tr(L"Couldn't recognize the picture"));

			info.container = ClassifyContainer(extension, info.formatName);
			info.codecName = ToLower(Utf8ToWide(JsonString(video, "codec_name")));
			info.imageCodec = ClassifyImageCodec(extension, info.codecName, info.formatName);
			if (info.imageCodec == MediaImageCodec::Unknown && extension == L".ico")
				info.imageCodec = MediaImageCodec::Ico;
			if (info.imageCodec == MediaImageCodec::Unknown)
				return fail(Tr(L"The picture format ") + (info.codecName.empty() ? std::wstring(Tr(L"unknown")) : info.codecName) + Tr(L" isn't supported"));

			info.profile = Utf8ToWide(JsonString(video, "profile"));
			info.pixelFormat = ToLower(Utf8ToWide(JsonString(video, "pix_fmt")));
			info.width = (int)std::lround(JsonNumber(video, "width", 0.0));
			info.height = (int)std::lround(JsonNumber(video, "height", 0.0));
			info.codedWidth = (int)std::lround(JsonNumber(video, "coded_width", (double)info.width));
			info.codedHeight = (int)std::lround(JsonNumber(video, "coded_height", (double)info.height));
			info.rotation = DetectRotation(*video);
			if (info.rotation == 90 || info.rotation == 270)
				std::swap(info.width, info.height);
			if (info.width <= 0 || info.height <= 0)
				return fail(Tr(L"Couldn't find out the size of the picture"));

			info.bitDepth = InferBitDepth(*video, info.pixelFormat);
			info.colorSpace = MediaColorSpace::SRGB;
			double frameRate = ParseRational(JsonString(video, "avg_frame_rate"));
			if (frameRate <= 0.0)
				frameRate = ParseRational(JsonString(video, "r_frame_rate"));
			double frameCount = JsonNumber(video, "nb_frames", 0.0);
			info.durationSeconds = JsonNumber(format, "duration", 0.0);
			if (info.durationSeconds <= 0.0)
				info.durationSeconds = JsonNumber(video, "duration", 0.0);
			if (info.durationSeconds <= 0.0 && frameCount > 1.0 && frameRate > 0.0)
				info.durationSeconds = frameCount / frameRate;
			info.isAnimated = ImageCodecIsAnimated(info.imageCodec) && (frameCount > 1.0 || info.durationSeconds > 0.05);
			if (info.imageCodec == MediaImageCodec::Apng)
			{
				int apngFrames = 0;
				double apngDuration = 0.0;
				if (ReadApngAnimationInfo(path, apngFrames, apngDuration))
				{
					info.isAnimated = true;
					if (info.durationSeconds <= 0.0)
						info.durationSeconds = apngDuration;
				}
			}
			else if (info.imageCodec == MediaImageCodec::AnimatedWebP)
			{
				int webpFrames = 0;
				double webpDuration = 0.0;
				if (ReadWebpAnimationInfo(path, webpFrames, webpDuration))
				{
					info.isAnimated = true;
					if (info.durationSeconds <= 0.0)
						info.durationSeconds = webpDuration;
				}
				else
				{
					info.isAnimated = true;
				}
			}

			if (info.isAnimated)
				info.frameRate = frameRate > 0.0 && frameRate <= 240.0 ? frameRate : 15.0;
			else
				info.durationSeconds = 0.0;

			/*
				Decode a tiny copy of the image: this proves that FFmpeg (or the GDI+ fallback for ICO) can read it
				and detects the alpha channel reliably, including paletted PNG and GIF transparency.
			*/
			MediaDecodedFrame probeFrame;
			if (DecodeMediaFrame(path, info, 0.0, 256, 256, probeFrame, nullptr) == false)
				return fail(Tr(L"Couldn't decode the picture ") + info.fileName);

			info.hasAlpha = false;
			for (size_t i = 3; i < probeFrame.pixels.size(); i += 4)
			{
				if (probeFrame.pixels[i] != 255)
				{
					info.hasAlpha = true;
					break;
				}
			}

			info.isSupported = true;
			return true;
		}

		if (type == MediaType::Audio)
		{
			if (audio == nullptr)
				return fail(Tr(L"No audio stream found"));

			readTracks();
			info.container = ClassifyContainer(extension, info.formatName);
			info.codecName = ToLower(Utf8ToWide(JsonString(audio, "codec_name")));
			info.audioCodec = info.codecName;
			info.profile = Utf8ToWide(JsonString(audio, "profile"));
			info.audioChannels = (int)std::lround(JsonNumber(audio, "channels", 0.0));
			info.audioSampleRate = (int)std::lround(JsonNumber(audio, "sample_rate", 0.0));
			info.durationSeconds = JsonNumber(format, "duration", 0.0);
			if (info.durationSeconds <= 0.0)
				info.durationSeconds = JsonNumber(audio, "duration", 0.0);
			if (info.durationSeconds <= 0.0)
				info.durationSeconds = MeasureDuration(path, false, 0.0);
			info.bitRate = JsonNumber(format, "bit_rate", 0.0);
			if (info.bitRate <= 0.0)
				info.bitRate = JsonNumber(audio, "bit_rate", 0.0);
			info.audioBitRate = (int)std::lround(info.bitRate);
			info.hasAudio = true;
			info.colorSpace = MediaColorSpace::Unknown;
			info.isSupported = true;
			return true;
		}

		if (video == nullptr)
			return fail(Tr(L"No video stream found"));

		info.container = ClassifyContainer(extension, info.formatName);
		info.codecName = ToLower(Utf8ToWide(JsonString(video, "codec_name")));
		info.profile = Utf8ToWide(JsonString(video, "profile"));
		info.codecTag = Utf8ToWide(JsonString(video, "codec_tag_string"));
		info.pixelFormat = ToLower(Utf8ToWide(JsonString(video, "pix_fmt")));
		info.hasAlpha = PixelFormatHasAlpha(info.pixelFormat) || HasAlphaTag(*video) || (info.codecName != L"hevc" && HasMovAlphaGraphicsMode(path));
		info.videoCodec = ClassifyVideoCodec(info.codecName, info.profile, info.hasAlpha);

		if (info.videoCodec == MediaVideoCodec::Unknown)
			return fail(Tr(L"The video codec ") + (info.codecName.empty() ? std::wstring(Tr(L"unknown")) : info.codecName) + Tr(L" isn't supported."));

		info.width = (int)std::lround(JsonNumber(video, "width", 0.0));
		info.height = (int)std::lround(JsonNumber(video, "height", 0.0));
		info.codedWidth = (int)std::lround(JsonNumber(video, "coded_width", (double)info.width));
		info.codedHeight = (int)std::lround(JsonNumber(video, "coded_height", (double)info.height));
		info.rotation = DetectRotation(*video);
		if (info.rotation == 90 || info.rotation == 270)
			std::swap(info.width, info.height);
		if (info.width <= 0 || info.height <= 0)
			return fail(Tr(L"Couldn't find out the size of the video"));

		info.frameRate = ParseRational(JsonString(video, "avg_frame_rate"));
		if (info.frameRate <= 0.0)
			info.frameRate = ParseRational(JsonString(video, "r_frame_rate"));
		if (info.frameRate <= 0.0)
			info.frameRate = 30.0;

		info.durationSeconds = JsonNumber(format, "duration", 0.0);
		if (info.durationSeconds <= 0.0)
			info.durationSeconds = JsonNumber(video, "duration", 0.0);
		if (info.durationSeconds <= 0.0)
			info.durationSeconds = MeasureDuration(path, true, info.frameRate);
		if (info.durationSeconds <= 0.0)
			return fail(Tr(L"Couldn't find out how long the video is"));
		info.bitRate = JsonNumber(format, "bit_rate", 0.0);
		if (info.bitRate <= 0.0)
			info.bitRate = JsonNumber(video, "bit_rate", 0.0);

		info.colorPrimaries = ToLower(Utf8ToWide(JsonString(video, "color_primaries")));
		info.colorTransfer = ToLower(Utf8ToWide(JsonString(video, "color_transfer")));
		info.colorMatrix = ToLower(Utf8ToWide(JsonString(video, "color_space")));
		info.colorRange = ToLower(Utf8ToWide(JsonString(video, "color_range")));
		info.bitDepth = InferBitDepth(*video, info.pixelFormat);
		info.colorSpace = ClassifyColorSpace(info.colorPrimaries, info.colorTransfer, info.colorMatrix, info.width, info.height);
		info.isHdr = info.colorSpace == MediaColorSpace::Rec2020PQ || info.colorSpace == MediaColorSpace::Rec2020HLG;

		readTracks();
		if (audio != nullptr)
		{
			info.hasAudio = true;
			info.audioCodec = ToLower(Utf8ToWide(JsonString(audio, "codec_name")));
			info.audioChannels = (int)std::lround(JsonNumber(audio, "channels", 0.0));
			info.audioSampleRate = (int)std::lround(JsonNumber(audio, "sample_rate", 0.0));
			info.audioBitRate = (int)std::lround(JsonNumber(audio, "bit_rate", 0.0));
		}

		info.hasVideo = true;

		/*
			Apple HEVC with alpha keeps the alpha plane in an additional HEVC layer inside the same hvc1 stream and
			ffprobe reports only the base layer as yuv420p. Decoding one small frame and looking for non-opaque pixels
			is therefore the reliable way to recognise HEVC (Alpha) and to prove that FFmpeg can decode its alpha channel.
		*/
		if (info.videoCodec == MediaVideoCodec::HEVC && info.hasAlpha == false)
		{
			MediaDecodedFrame alphaFrame;
			double alphaTime = info.durationSeconds > 0.0 ? std::min(0.5, info.durationSeconds * 0.25) : 0.0;
			if (DecodeMediaFrame(path, info, alphaTime, 64, 64, alphaFrame, nullptr, false))
			{
				for (size_t i = 3; i < alphaFrame.pixels.size(); i += 4)
				{
					if (alphaFrame.pixels[i] != 255)
					{
						info.hasAlpha = true;
						info.videoCodec = MediaVideoCodec::HEVCAlpha;
						break;
					}
				}
			}
		}

		info.isSupported = true;
		return true;
	}

	bool ImportMediaAsset(const std::wstring& path, MediaAsset& asset, std::wstring* error)
	{
		asset = MediaAsset();
		MediaInfo info;
		if (ProbeMediaFile(path, info, error) == false)
			return false;

		if (info.mediaType == MediaType::Audio)
		{
			/* Audio assets carry waveform peaks instead of a picture; the UI paints the waveform with theme colors. */
			std::vector<float> peaks;
			DecodeAudioWaveform(path, info, peaks, GetWaveformSize(info));
			asset.info = info;
			asset.waveform = std::move(peaks);
			return true;
		}

		double thumbnailTime = info.mediaType == MediaType::Image ? 0.0 : (info.durationSeconds > 0.0 ? std::min(0.5, info.durationSeconds * 0.25) : 0.0);
		MediaDecodedFrame frame;
		std::wstring decodeError;
		if (DecodeMediaFrame(path, info, thumbnailTime, 320, 180, frame, &decodeError) == false)
		{
			if (thumbnailTime > 0.0 && DecodeMediaFrame(path, info, 0.0, 320, 180, frame, &decodeError))
			{
				/* First frame is used when the chosen thumbnail time could not be decoded. */
			}
			else
			{
				if (error != nullptr)
					*error = decodeError;
				return false;
			}
		}

		std::shared_ptr<Gdiplus::Bitmap> thumbnail = CreateMediaBitmap(frame.width, frame.height, frame.pixels);
		if (thumbnail == nullptr)
		{
			if (error != nullptr)
				*error = Tr(L"Couldn't prepare the thumbnail");
			return false;
		}

		asset.info = info;
		asset.thumbnail = thumbnail;
		return true;
	}
}
