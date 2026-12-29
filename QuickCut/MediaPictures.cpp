#include "Media.h"
#include "MediaParts.h"
#include "Upscaler.h"






/* Single pictures of a file, decoded by FFmpeg or Windows, and the pictures of its sound. */
namespace QuickCut
{
	using namespace MediaParts;

	/* Copies a GDI+ bitmap into BGRA frame pixels (row by row, honouring the bitmap stride). */
	static bool CopyGdiBitmapToFrame(Gdiplus::Bitmap& bitmap, MediaDecodedFrame& frame)
	{
		int width = (int)bitmap.GetWidth();
		int height = (int)bitmap.GetHeight();
		if (width <= 0 || height <= 0)
			return false;

		Gdiplus::Rect lockRect(0, 0, width, height);
		Gdiplus::BitmapData data = {};
		if (bitmap.LockBits(&lockRect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) != Gdiplus::Ok)
			return false;

		frame.width = width;
		frame.height = height;
		frame.pixels.resize((size_t)width * (size_t)height * 4);
		for (int row = 0; row < height; row++)
			std::memcpy(frame.pixels.data() + (size_t)row * (size_t)width * 4, (const BYTE*)data.Scan0 + (ptrdiff_t)row * data.Stride, (size_t)width * 4);
		bitmap.UnlockBits(&data);
		return true;
	}

	/*
		Decodes raster images through GDI+: used for ICO files (FFmpeg has no ICO decoder) and as a fallback when
		FFmpeg cannot open an image. PNG, JPEG, GIF, BMP and TIFF with alpha are supported by GDI+ natively.
	*/
	static bool DecodeImageWithGdiPlus(const std::wstring& path, int maxWidth, int maxHeight, MediaDecodedFrame& frame, std::wstring* error)
	{
		frame = MediaDecodedFrame();
		std::unique_ptr<Gdiplus::Bitmap> source(Gdiplus::Bitmap::FromFile(path.c_str(), FALSE));
		if (source == nullptr || source->GetLastStatus() != Gdiplus::Ok || source->GetWidth() == 0 || source->GetHeight() == 0)
		{
			if (error != nullptr)
				*error = Tr(L"Couldn't open the picture");
			return false;
		}

		int sourceWidth = (int)source->GetWidth();
		int sourceHeight = (int)source->GetHeight();
		maxWidth = std::max(2, maxWidth);
		maxHeight = std::max(2, maxHeight);
		double scale = std::min((double)maxWidth / sourceWidth, (double)maxHeight / sourceHeight);
		scale = std::min(scale, 1.0);
		int width = std::max(2, std::min(maxWidth, (int)std::lround(sourceWidth * scale)));
		int height = std::max(2, std::min(maxHeight, (int)std::lround(sourceHeight * scale)));

		Gdiplus::Bitmap target(width, height, PixelFormat32bppARGB);
		if (target.GetLastStatus() != Gdiplus::Ok)
		{
			if (error != nullptr)
				*error = Tr(L"Couldn't prepare the picture");
			return false;
		}

		{
			Gdiplus::Graphics graphics(&target);
			graphics.SetInterpolationMode(scale >= 0.999 ? Gdiplus::InterpolationModeNearestNeighbor : Gdiplus::InterpolationModeHighQualityBicubic);
			graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
			graphics.Clear(Gdiplus::Color(0, 0, 0, 0));

			/* Tile-flip wrapping avoids sampling transparent pixels outside the image at the borders. */
			Gdiplus::ImageAttributes attributes;
			attributes.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
			graphics.DrawImage(source.get(), Gdiplus::Rect(0, 0, width, height), 0, 0, sourceWidth, sourceHeight, Gdiplus::UnitPixel, &attributes);
			graphics.Flush();
		}

		return CopyGdiBitmapToFrame(target, frame);
	}

	std::shared_ptr<Gdiplus::Bitmap> CreateMediaBitmap(int width, int height, const std::vector<BYTE>& bgra)
	{
		if (width <= 0 || height <= 0)
			return nullptr;
		if (bgra.size() < (size_t)width * (size_t)height * 4)
			return nullptr;

		/* Copies the pixels into a GDI+ owned bitmap: cloning a bitmap wrapped around caller memory crashes GDI+ when drawn. */
		Gdiplus::Bitmap* bitmap = new Gdiplus::Bitmap(width, height, PixelFormat32bppARGB);
		if (bitmap == nullptr || bitmap->GetLastStatus() != Gdiplus::Ok)
		{
			delete bitmap;
			return nullptr;
		}

		Gdiplus::Rect lockRect(0, 0, width, height);
		Gdiplus::BitmapData bitmapData = {};
		if (bitmap->LockBits(&lockRect, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &bitmapData) != Gdiplus::Ok)
		{
			delete bitmap;
			return nullptr;
		}

		const BYTE* source = bgra.data();
		BYTE* destination = (BYTE*)bitmapData.Scan0;
		size_t rowBytes = (size_t)width * 4;
		for (int row = 0; row < height; row++)
			std::memcpy(destination + (ptrdiff_t)row * bitmapData.Stride, source + (size_t)row * rowBytes, rowBytes);
		bitmap->UnlockBits(&bitmapData);
		return std::shared_ptr<Gdiplus::Bitmap>(bitmap);
	}

	/* Pictures that FFmpeg doesn't decode itself (SVG, ICO) get their look afterwards. */
	static bool ApplyLookToFrame(MediaDecodedFrame& frame, const ClipLook* look)
	{
		if (look == nullptr || look->ChangesPicture() == false)
			return true;

		std::wstring file = CreateMediaTempPath(L".png");
		if (SaveMediaFrameToPng(frame, file) == false)
			return true;

		std::wstring commandLine = QuoteArgument(LocateMediaBackend().ffmpeg) + L" -hide_banner -loglevel error -nostdin -i " + QuoteArgument(file) + L" -frames:v 1 -vf " + QuoteArgument(L"format=bgra" + BuildLookSuffix(look, frame.width, frame.height)) + L" -f rawvideo -pix_fmt bgra pipe:1";
		ProcessOutput output = RunProcess(commandLine, 60000);
		DeleteFileW(file.c_str());
		if (output.started && output.exitCode == 0 && output.standardOutput.size() >= frame.pixels.size())
			frame.pixels.assign(output.standardOutput.begin(), output.standardOutput.begin() + (std::ptrdiff_t)frame.pixels.size());
		return true;
	}

	bool DecodeMediaFrame(const std::wstring& path, const MediaInfo& info, double seconds, int maxWidth, int maxHeight, MediaDecodedFrame& frame, std::wstring* error, bool allowHardware, const ClipLook* look, const ClipSettings* settings)
	{
		frame = MediaDecodedFrame();
		if (info.mediaType == MediaType::Audio)
		{
			if (error != nullptr)
				*error = Tr(L"An audio file has no picture");
			return false;
		}

		if (info.mediaType == MediaType::Image && info.imageCodec == MediaImageCodec::Svg)
		{
			std::vector<uint8_t> pixels;
			int width = 0;
			int height = 0;
			if (RasterizeSvgImage(path, maxWidth, maxHeight, pixels, width, height) == false)
			{
				if (error != nullptr)
					*error = Tr(L"Couldn't draw the SVG");
				return false;
			}

			frame.width = width;
			frame.height = height;
			frame.pixels.assign(pixels.begin(), pixels.end());
			return ApplyLookToFrame(frame, look);
		}

		if (info.mediaType == MediaType::Image && info.imageCodec == MediaImageCodec::Ico)
			return DecodeImageWithGdiPlus(path, maxWidth, maxHeight, frame, error) && ApplyLookToFrame(frame, look);

		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
		{
			if (error != nullptr)
				*error = Tr(L"ffmpeg.exe wasn't found");
			return false;
		}

		int width = 0;
		int height = 0;
		FitMediaFrameSize(info, maxWidth, maxHeight, width, height);
		int shownWidth = width;
		int shownHeight = height;
		bool isEnhanced = settings != nullptr && FrameEnhancer::GetPreviewSourceSize(*settings, info.width, info.height, shownWidth, shownHeight, width, height);
		double seek = ClampSeekTime(info, seconds);
		wchar_t seekText[32] = {};
		swprintf_s(seekText, L"%.3f", seek);
		size_t expectedSize = (size_t)width * (size_t)height * 4;

		/* With motion blur the pictures around it flow into it. */
		std::wstring shutter;
		int mixed = settings != nullptr && info.mediaType == MediaType::Video ? std::min(32, (int)std::lround(settings->shownBlur * std::max(1.0, info.frameRate))) : 0;
		if (mixed >= 2)
		{
			seek = ClampSeekTime(info, std::max(0.0, seconds - mixed * 0.5 / info.frameRate));
			swprintf_s(seekText, L"%.3f", seek);
			std::wstring count = std::to_wstring(mixed);
			shutter = L"tmix=frames=" + count + L",trim=start_frame=" + std::to_wstring(mixed - 1) + L",";
		}

		auto tryDecode = [&](bool toneMap, const std::wstring& hardwareMethod, ProcessOutput& output)
		{
			double lead = info.mediaType == MediaType::Video ? GetSeekLead(path, seek) : 0.0;
			std::wstring filter = GetLeadFilter(lead) + shutter + BuildRepairPrefix(settings, false) + BuildVideoFilter(info, width, height, 0, toneMap) + BuildLookSuffix(look, width, height);

			/*
				Static and animated images are seeked after the input: input seeking (-ss before -i) makes single-frame
				demuxers such as image2/JPEG/TGA and animated WebP return no frame at all.
				Hardware decoding is requested before the input for videos and falls back to software on failure.
			*/
			std::wstring beforeInput;
			std::wstring afterInput;
			if (info.mediaType == MediaType::Image)
			{
				if (info.isAnimated && seek > 0.0)
					afterInput = L" -ss " + std::wstring(seekText);
			}
			else
			{
				if (hardwareMethod.empty() == false)
					beforeInput += L" -hwaccel " + hardwareMethod;
				beforeInput += GetSeekOption(seek - lead);
			}

			std::wstring commandLine = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin" + beforeInput + L" -i " + QuoteArgument(path) + afterInput + L" -an -sn -dn -frames:v 1 -vf " + QuoteArgument(filter) + L" -f rawvideo -pix_fmt bgra pipe:1";
			output = RunProcess(commandLine, 60000);
			return output.started && output.timedOut == false && output.exitCode == 0 && output.standardOutput.size() >= expectedSize;
		};

		ProcessOutput output;
		bool decoded = false;
		std::wstring hardwareMethod = allowHardware ? ChooseHardwareDecodeMethod(info) : L"";
		if (hardwareMethod.empty() == false)
		{
			decoded = tryDecode(NeedsColorManagedConversion(info), hardwareMethod, output);
			if (decoded == false && NeedsColorManagedConversion(info))
				decoded = tryDecode(false, hardwareMethod, output);
		}

		if (decoded == false)
		{
			decoded = tryDecode(NeedsColorManagedConversion(info), L"", output);
			if (decoded == false && NeedsColorManagedConversion(info))
				decoded = tryDecode(false, L"", output);
		}

		if (decoded == false)
		{
			/* GDI+ opens a few still images FFmpeg has no decoder for; it is also a safety net for PNG/JPEG/GIF/BMP/TIFF. */
			if (info.mediaType == MediaType::Image)
				return DecodeImageWithGdiPlus(path, maxWidth, maxHeight, frame, error) && ApplyLookToFrame(frame, look);

			if (error != nullptr)
			{
				std::wstring details = TrimText(Utf8ToWide(output.standardError), 180);
				*error = details.empty() ? Tr(L"Couldn't decode the frame") : Tr(L"Couldn't decode the frame: ") + details;
			}
			return false;
		}

		frame.width = shownWidth;
		frame.height = shownHeight;
		frame.pixels.assign(output.standardOutput.begin(), output.standardOutput.begin() + (std::ptrdiff_t)expectedSize);
		if (isEnhanced)
			FrameEnhancer::EnhanceAlone(*settings, frame.pixels, width, height, shownWidth, shownHeight);
		return true;
	}

	bool SaveMediaFrameToPng(const MediaDecodedFrame& frame, const std::wstring& path, std::wstring* error)
	{
		if (frame.width <= 0 || frame.height <= 0 || frame.pixels.size() < (size_t)frame.width * (size_t)frame.height * 4)
		{
			if (error != nullptr)
				*error = Tr(L"There's no frame to save");
			return false;
		}

		CLSID pngClsid = {};
		if (GetPngEncoderClsid(pngClsid) == false)
		{
			if (error != nullptr)
				*error = Tr(L"The PNG encoder of GDI+ wasn't found");
			return false;
		}

		std::shared_ptr<Gdiplus::Bitmap> bitmap = CreateMediaBitmap(frame.width, frame.height, frame.pixels);
		if (bitmap == nullptr)
		{
			if (error != nullptr)
				*error = Tr(L"Couldn't prepare the picture");
			return false;
		}

		Gdiplus::Status status = bitmap->Save(path.c_str(), &pngClsid, nullptr);
		if (status != Gdiplus::Ok)
		{
			if (error != nullptr)
				*error = Tr(L"Couldn't save the PNG file");
			return false;
		}
		return true;
	}

	bool SaveMediaFrameToJpeg(const MediaDecodedFrame& frame, const std::wstring& path)
	{
		std::shared_ptr<Gdiplus::Bitmap> bitmap = CreateMediaBitmap(frame.width, frame.height, frame.pixels);
		if (bitmap == nullptr)
			return false;

		static const CLSID jpegEncoder = { 0x557CF401, 0x1A04, 0x11D3, { 0x9A, 0x73, 0x00, 0x00, 0xF8, 0x1E, 0xF3, 0x2E } };
		ULONG quality = 95;
		Gdiplus::EncoderParameters parameters;
		parameters.Count = 1;
		parameters.Parameter[0].Guid = Gdiplus::EncoderQuality;
		parameters.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
		parameters.Parameter[0].NumberOfValues = 1;
		parameters.Parameter[0].Value = &quality;
		return bitmap->Save(path.c_str(), &jpegEncoder, &parameters) == Gdiplus::Ok;
	}

	/* A peak for every twentieth of a second, but not endlessly many. */
	std::wstring GetAudioSource(int input, int audioTrack, int trackCount)
	{
		std::wstring start = L"[" + std::to_wstring(input) + L":a";
		if (trackCount <= 1)
			return start + L"]";
		if (audioTrack >= 0)
			return start + L":" + std::to_wstring(std::min(audioTrack, trackCount - 1)) + L"]";

		std::wstring source;
		for (int i = 0; i < trackCount; i++)
			source += start + L":" + std::to_wstring(i) + L"]";
		return source + L"amix=inputs=" + std::to_wstring(trackCount) + L":duration=longest:normalize=0,alimiter=limit=0.97:level=0,";
	}

	bool DecodeAudioWaveform(const std::wstring& path, const MediaInfo& info, std::vector<float>& peaks, int peakCount, int audioTrack)
	{
		peaks.clear();
		peakCount = std::max(8, peakCount);
		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
			return false;

		/* Decodes a compact mono preview, a coarser one of long files. */
		double limit = info.durationSeconds > 0.0 ? info.durationSeconds : 600.0;
		std::wstring rate = limit > 600.0 ? L"2000" : L"8000";
		wchar_t limitText[32] = {};
		swprintf_s(limitText, L"%.2f", std::max(0.05, limit));
		std::wstring commandLine = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin -i " + QuoteArgument(path) + (info.audioTracks.size() > 1 ? L" -filter_complex " + QuoteArgument(GetAudioSource(0, audioTrack, (int)info.audioTracks.size()) + L"anull[sound]") + L" -map [sound]" : std::wstring(L" -vn -sn -dn")) + L" -ac 1 -ar " + rate + L" -t " + limitText + L" -f s16le -acodec pcm_s16le pipe:1";
		ProcessOutput output = RunProcess(commandLine, 120000);
		if (output.started == false || output.timedOut || output.exitCode != 0)
			return false;

		size_t sampleCount = output.standardOutput.size() / 2;
		if (sampleCount == 0)
			return false;

		const int16_t* samples = (const int16_t*)output.standardOutput.data();
		peaks.assign((size_t)peakCount, 0.0f);
		float maximum = 0.0f;
		for (int bucket = 0; bucket < peakCount; bucket++)
		{
			size_t begin = (size_t)((double)bucket * (double)sampleCount / (double)peakCount);
			size_t end = (size_t)((double)(bucket + 1) * (double)sampleCount / (double)peakCount);
			if (end <= begin)
				end = std::min(sampleCount, begin + 1);
			int peak = 0;
			for (size_t i = begin; i < end && i < sampleCount; i++)
			{
				int value = samples[i];
				if (value < 0)
					value = -value;
				if (value > peak)
					peak = value;
			}

			float normalized = (float)peak / 32768.0f;
			peaks[(size_t)bucket] = normalized;
			maximum = std::max(maximum, normalized);
		}

		float scale = maximum > 0.0001f ? 1.0f / maximum : 0.0f;
		for (float& value : peaks)
			value = std::min(1.0f, value * scale);
		return true;
	}

	/* Paints a dark waveform card into BGRA pixels through GDI+ so the player can show audio files like a video frame. */
	bool BuildAudioPreviewFrame(const MediaInfo& info, const std::vector<float>& peaks, double seconds, int width, int height, MediaDecodedFrame& frame)
	{
		frame = MediaDecodedFrame();
		width = std::max(160, width);
		height = std::max(90, height);

		Gdiplus::Bitmap canvas(width, height, PixelFormat32bppARGB);
		if (canvas.GetLastStatus() != Gdiplus::Ok)
			return false;

		{
			Gdiplus::Graphics graphics(&canvas);
			graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
			graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

			Gdiplus::Rect full(0, 0, width, height);
			Gdiplus::LinearGradientBrush background(Gdiplus::Point(0, 0), Gdiplus::Point(0, height), Gdiplus::Color(255, 28, 33, 42), Gdiplus::Color(255, 14, 17, 22));
			graphics.FillRectangle(&background, full);

			/* Soft accent glow behind the waveform. */
			Gdiplus::GraphicsPath glowPath;
			float glowRadius = (float)height * 0.32f;
			glowPath.AddEllipse((float)width * 0.5f - glowRadius * 1.9f, (float)height * 0.5f - glowRadius, glowRadius * 3.8f, glowRadius * 2.0f);
			Gdiplus::PathGradientBrush glow(&glowPath);
			glow.SetCenterColor(Gdiplus::Color(52, 52, 190, 196));
			Gdiplus::Color surround[] = { Gdiplus::Color(0, 52, 190, 196) };
			int surroundCount = 1;
			glow.SetSurroundColors(surround, &surroundCount);
			graphics.FillPath(&glow, &glowPath);

			double duration = info.durationSeconds > 0.0 ? info.durationSeconds : 0.0;
			double progress = duration > 0.0 ? std::max(0.0, std::min(1.0, seconds / duration)) : 0.0;

			/* Waveform bars: the played part is bright teal, the rest is muted blue grey. */
			int barCount = std::max(24, std::min(160, width / 7));
			float left = (float)width * 0.06f;
			float right = (float)width * 0.94f;
			float centerY = (float)height * 0.54f;
			float maxBarHeight = (float)height * 0.36f;
			float step = (right - left) / (float)barCount;
			float barWidth = std::max(2.0f, step * 0.55f);
			float playheadX = left + (right - left) * (float)progress;

			for (int i = 0; i < barCount; i++)
			{
				float amplitude = 0.22f;
				if (peaks.empty() == false)
				{
					size_t index = (size_t)((double)i / (double)barCount * (double)peaks.size());
					index = std::min(index, peaks.size() - 1);
					amplitude = std::max(0.06f, std::min(1.0f, peaks[index]));
				}
				else
				{
					amplitude = 0.16f + 0.84f * std::fabs(std::sin(i * 0.37f) * std::sin(i * 0.13f + 0.7f));
				}

				float barHeight = std::max(3.0f, amplitude * maxBarHeight);
				float x = left + step * (float)i;
				bool played = x + barWidth * 0.5f <= playheadX;
				Gdiplus::SolidBrush brush(played ? Gdiplus::Color(255, 64, 208, 208) : Gdiplus::Color(255, 92, 104, 122));
				graphics.FillRectangle(&brush, x, centerY - barHeight * 0.5f, barWidth, barHeight);
			}

			/* Playhead line and knob. */
			Gdiplus::Pen playheadPen(Gdiplus::Color(255, 245, 247, 250), 2.0f);
			graphics.DrawLine(&playheadPen, playheadX, centerY - maxBarHeight * 0.72f, playheadX, centerY + maxBarHeight * 0.72f);
			Gdiplus::SolidBrush knobBrush(Gdiplus::Color(255, 245, 247, 250));
			graphics.FillEllipse(&knobBrush, playheadX - 5.0f, centerY - maxBarHeight * 0.72f - 5.0f, 10.0f, 10.0f);

			/* Texts: file name, format line and timestamps. */
			Gdiplus::FontFamily segoeFamily(L"Segoe UI");
			Gdiplus::FontFamily arialFamily(L"Arial");
			Gdiplus::FontFamily* family = segoeFamily.GetLastStatus() == Gdiplus::Ok ? &segoeFamily : &arialFamily;

			float baseSize = std::max(11.0f, (float)height * 0.034f);
			Gdiplus::Font titleFont(family, baseSize * 1.25f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
			Gdiplus::Font detailFont(family, baseSize, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
			Gdiplus::SolidBrush titleBrush(Gdiplus::Color(255, 240, 244, 248));
			Gdiplus::SolidBrush detailBrush(Gdiplus::Color(255, 168, 180, 194));

			std::unique_ptr<Gdiplus::StringFormat> leftFormat(Gdiplus::StringFormat::GenericTypographic()->Clone());
			leftFormat->SetAlignment(Gdiplus::StringAlignmentNear);
			leftFormat->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
			leftFormat->SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
			std::unique_ptr<Gdiplus::StringFormat> rightFormat(leftFormat->Clone());
			rightFormat->SetAlignment(Gdiplus::StringAlignmentFar);

			float margin = (float)width * 0.045f;
			graphics.DrawString(info.fileName.c_str(), -1, &titleFont, Gdiplus::PointF(margin, (float)height * 0.075f), leftFormat.get(), &titleBrush);
			std::wstring meta = GetMediaSummaryLine(info);
			graphics.DrawString(meta.c_str(), -1, &detailFont, Gdiplus::RectF(margin, (float)height * 0.075f, (float)width - margin * 2.0f, baseSize * 1.6f), rightFormat.get(), &detailBrush);

			std::wstring current = GetMediaDurationLabel(seconds);
			std::wstring total = L"/ " + GetMediaDurationLabel(duration);
			graphics.DrawString(current.c_str(), -1, &detailFont, Gdiplus::PointF(margin, (float)height - baseSize * 2.4f), leftFormat.get(), &titleBrush);
			graphics.DrawString(total.c_str(), -1, &detailFont, Gdiplus::PointF((float)width * 0.5f - 24.0f, (float)height - baseSize * 2.4f), leftFormat.get(), &detailBrush);

			std::wstring formatLine = GetMediaCodecLabel(info) + L" · " + FormatSampleRate(info.audioSampleRate) + L" · " + FormatChannels(info.audioChannels);
			graphics.DrawString(formatLine.c_str(), -1, &detailFont, Gdiplus::RectF(margin, (float)height - baseSize * 2.6f, (float)width - margin * 2.0f, baseSize * 1.8f), rightFormat.get(), &detailBrush);
			graphics.Flush();
		}

		return CopyGdiBitmapToFrame(canvas, frame);
	}

	void LoadMediaFilmstrip(const MediaInfo& info, MediaFilmstrip& filmstrip, const std::atomic<bool>& isCanceled, const std::atomic<bool>* isPaused, const std::function<void(MediaPipeReader*)>& setReader)
	{
		if (info.mediaType != MediaType::Video || info.durationSeconds < 0.2)
			return;

		/* A filmstrip that was interrupted by an export starts from the beginning. */
		if (filmstrip.isReady.load() == false)
		{
			filmstrip.frames.clear();
			filmstrip.waveforms.clear();
			filmstrip.hasWaveform.store(false);
		}

		auto stopped = [&isCanceled, isPaused]() { return isCanceled.load() || (isPaused != nullptr && isPaused->load()); };
		int width = 0;
		int height = 0;
		FitMediaFrameSize(info, 160, 72, width, height);
		int count = (int)std::max(6.0, std::min(150.0, info.durationSeconds * 2.0));
		filmstrip.step = info.durationSeconds / count;

		/* In long videos only the key frames are read, going through all of them would take too long. */
		std::wstring speedOption = info.durationSeconds > 30.0 ? L" -skip_frame nokey" : L"";
		std::wstring filter = L"fps=" + FormatNumber(1.0 / filmstrip.step, L"%.6f") + L"," + BuildVideoFilter(info, width, height, 0, false);
		MediaPipeReader reader;
		if (reader.StartFFmpeg(speedOption + L" -i " + QuoteArgument(info.path) + L" -an -sn -dn -vf " + QuoteArgument(filter) + L" -f rawvideo -pix_fmt bgra pipe:1") == false)
			return;

		if (setReader)
			setReader(&reader);
		std::vector<BYTE> pixels((size_t)width * height * 4);
		while (stopped() == false && (int)filmstrip.frames.size() < count + 2 && reader.Read(pixels.data(), pixels.size()))
			filmstrip.frames.push_back(CreateMediaBitmap(width, height, pixels));
		if (setReader)
			setReader(nullptr);
		reader.Stop();
		if (stopped() == false && filmstrip.frames.empty() == false)
			filmstrip.isReady = true;
		if (stopped() == false && info.hasAudio)
		{
			filmstrip.waveforms.resize(std::max((size_t)1, info.audioTracks.size()));
			for (size_t i = 0; i < filmstrip.waveforms.size() && stopped() == false; i++)
				DecodeAudioWaveform(info.path, info, filmstrip.waveforms[i], GetWaveformSize(info), (int)i);
			filmstrip.hasWaveform = stopped() == false;
		}
	}

	float GetClipDecodeScale(const ClipSettings& settings)
	{
		float scale = std::max(settings.values[(size_t)ClipProperty::ScaleX], settings.isScaleUniform ? 0.0f : settings.values[(size_t)ClipProperty::ScaleY]) / 100.0f;
		for (ClipProperty property : { ClipProperty::ScaleX, ClipProperty::ScaleY })
		{
			const std::vector<Keyframe>* track = settings.keyframes.GetTrack((int)property);
			for (size_t i = 0; track != nullptr && i < track->size(); i++)
				scale = std::max(scale, (*track)[i].value / 100.0f);
		}
		if (settings.isTracked && settings.track != nullptr)
			scale *= settings.trackZoom;
		if (settings.isStabilized && settings.motion != nullptr)
			scale *= 1.15f;
		return std::max(1.0f, std::min(2.5f, scale));
	}




	void GetFittedSize(const MediaInfo& info, int maxWidth, int maxHeight, int& width, int& height)
	{
		FitMediaFrameSize(info, maxWidth, maxHeight, width, height);
	}

	std::wstring BuildPlainVideoFilter(const MediaInfo& info, int width, int height)
	{
		return BuildVideoFilter(info, width, height, 0, true);
	}
}
