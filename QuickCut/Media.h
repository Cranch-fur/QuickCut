#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "HdrLights.h"
#include "Core/Graphics.h"
#include "ClipSettings.h"
#include "Language.h"
#include "Looks.h"
#include "SvgImage.h"

#include <mmsystem.h>

#pragma comment(lib, "winmm.lib")


/*
	Media import pipeline of QuickCut: video, audio and image files are probed (ffprobe / nanosvg), thumbnails and
	preview frames are decoded, audio waveforms are extracted and video frames are streamed for playback.
	FFmpeg (ffmpeg.exe / ffprobe.exe) is shipped with the application in the ffmpeg folder next to QuickCut.exe,
	so the editor is self-contained and needs no separate FFmpeg installation.
*/
namespace QuickCut
{
	struct Scene;

	enum class MediaType
	{
		Unknown,
		Video,
		Audio,
		Image,
	};



	enum class MediaContainer
	{
		Unknown,
		Mp4,
		Mov,
		M4v,
		Mkv,
		WebM,
		Avi,
		Wmv,
		Flv,
		Ts,
		Mpg,
		ThreeGp,
		Ogv,
		Mp3,
		Wav,
		Flac,
		Ogg,
		Opus,
		M4a,
		Aac,
		Wma,
		Aiff,
		Ape,
		WavPack,
		Mka,
		Ac3,
		Amr,
		Png,
		Apng,
		Jpeg,
		WebP,
		Gif,
		Ico,
		Svg,
		Bmp,
		Tiff,
		Avif,
		Jxl,
		Tga,
		Pcx,
		Qoi,
	};



	enum class MediaVideoCodec
	{
		Unknown,
		H264,
		HEVC,
		HEVCAlpha,
		AV1,
		ProRes,
		ProResAlpha,
		VP9,
		VP8,
		MPEG4,
		MPEG2,
		MJPEG,
		VC1,
		Theora,
		H263,
		FLV1,
		Other,
	};



	enum class MediaImageCodec
	{
		Unknown,
		Png,
		Apng,
		Jpeg,
		WebP,
		AnimatedWebP,
		Gif,
		Ico,
		Svg,
		Bmp,
		Tiff,
		Avif,
		Jxl,
		Tga,
		Pcx,
		Qoi,
		Other, // FFmpeg can read it, it only has no name of its own here.
	};



	enum class MediaColorSpace
	{
		Unknown,
		Rec709SDR,
		Rec2020PQ,
		Rec2020HLG,
		Rec2020SDR,
		DisplayP3,
		Rec601SDR,
		SRGB,
	};



	/* Hardware video decoding method used for the preview (Auto picks the best available GPU API). */
	enum class MediaHardwareDecoder
	{
		Auto,
		Off,
		Cuda,
		D3D11VA,
		DXVA2,
		D3D12VA,
		Qsv,
		Amf,
	};




	/* Hardware video encoding family used for export (Auto tries NVENC, QSV, AMF, Media Foundation, then software). */
	enum class MediaHardwareEncoder
	{
		Auto,
		Nvenc,
		Qsv,
		Amf,
		MediaFoundation,
		Software,
	};




	/* Output video codec of the export pipeline. */
	enum class MediaVideoExportCodec
	{
		H264,
		HEVC,
		AV1,
		VP9,
		ProRes,
	};




	/* Result of probing the GPU, FFmpeg hardware decoders and encoders on the current machine. */
	struct MediaHardwareCapabilities
	{
		std::wstring gpuName;
		std::wstring gpuVendor;
		std::wstring ffmpegVersion;
		bool nvidiaGpu = false;
		bool intelGpu = false;
		bool amdGpu = false;
		bool cuda = false;
		bool d3d11va = false;
		bool dxva2 = false;
		bool d3d12va = false;
		bool qsv = false;
		bool amf = false;
		bool nvencH264 = false;
		bool nvencHevc = false;
		bool nvencAv1 = false;
		bool qsvH264 = false;
		bool qsvHevc = false;
		bool qsvAv1 = false;
		bool amfH264 = false;
		bool amfHevc = false;
		bool amfAv1 = false;
		bool mfH264 = false;
		bool mfHevc = false;
		bool mfAv1 = false;
		bool softwareH264 = false;
		bool softwareHevc = false;
		bool softwareAv1 = false;
	};




	/* One of the sound streams of a file: another language, a commentary or the microphone of a screen recording. */
	struct MediaAudioTrack
	{
		std::wstring codec;
		std::wstring language; // Three letters, as the file says.
		std::wstring title;
		int channels = 0;
		int sampleRate = 0;
	};




	/* Everything the editor needs to know about an imported video, audio or image file. */
	struct MediaInfo
	{
		std::wstring path;
		std::wstring fileName;
		MediaType mediaType = MediaType::Unknown;
		MediaContainer container = MediaContainer::Unknown;
		MediaVideoCodec videoCodec = MediaVideoCodec::Unknown;
		MediaImageCodec imageCodec = MediaImageCodec::Unknown;
		MediaColorSpace colorSpace = MediaColorSpace::Unknown;
		std::wstring formatName;
		std::wstring codecName;
		std::wstring profile;
		std::wstring codecTag;
		std::wstring pixelFormat;
		std::wstring colorPrimaries;
		std::wstring colorTransfer;
		std::wstring colorMatrix;
		std::wstring colorRange;
		std::wstring audioCodec;
		std::vector<MediaAudioTrack> audioTracks; // All of the file, the values above are those of the first one.
		int width = 0;
		int height = 0;
		int codedWidth = 0;
		int codedHeight = 0;
		int rotation = 0;
		int bitDepth = 8;
		int audioChannels = 0;
		int audioSampleRate = 0;
		int audioBitRate = 0;
		double frameRate = 0.0;
		double durationSeconds = 0.0;
		double bitRate = 0.0;
		long long fileSizeBytes = 0;
		bool hasAlpha = false;
		bool hasAudio = false;
		bool hasVideo = false;
		bool isHdr = false;
		bool isAnimated = false;
		bool isSupported = false;
		std::wstring unsupportedReason;
	};



	/* A decoded frame in BGRA byte order (the memory layout of GDI+ PixelFormat32bppARGB). */
	struct MediaDecodedFrame
	{
		int width = 0;
		int height = 0;
		std::vector<BYTE> pixels;
	};



	/* Small pictures of the whole video and the peaks of its sound for the timeline, made in the background after the import. */
	struct MediaFilmstrip
	{
		std::vector<std::shared_ptr<Gdiplus::Bitmap>> frames;
		double step = 1.0; // Seconds between two of them.
		std::atomic<bool> isReady{ false };
		std::vector<std::vector<float>> waveforms; // One for every sound track.
		std::atomic<bool> hasWaveform{ false };
	};



	struct MediaProxy;




	/* Imported media asset: probed metadata, the filmstrip thumbnail and the audio waveform peaks. */
	struct MediaAsset
	{
		MediaInfo info;
		std::shared_ptr<Gdiplus::Bitmap> thumbnail;
		std::vector<float> waveform; // Of a sound: normalized 0..1 peaks at equal distances.
		std::shared_ptr<MediaFilmstrip> filmstrip;
		int nestedTimeline = 0;            // A compound clip: the timeline of the project this file was made of, 0 = an ordinary file.
		std::wstring nestedKey;            // What was on that timeline then.
		std::shared_ptr<MediaProxy> proxy; // A small copy for the player, null when the file doesn't need one.
	};




	/* One sequential timeline clip handed to the exporter: media metadata plus the time range on the timeline. */
	struct MediaExportClip
	{
		MediaInfo info;
		double startSeconds = 0.0;
		double durationSeconds = 0.0;
		ClipLook look;
		ClipSettings settings;
		LevelPoints levels;         // How much it's turned down for others.
		double sourceStart = 0.0;   // The part of the file that's used.
		double sourceSeconds = 0.0;
		bool isHidden = false; // Black instead of the picture.
		bool isMuted = false;
	};




	/* Texts and stickers over the video for a piece of time. The pieces follow each other from the start of the video without gaps. */
	struct MediaExportOverlay
	{
		double durationSeconds = 0.0;
		bool isEmpty = true;
		std::function<void(Gdiplus::Graphics&, int, int)> paint; // Gets the size of the video.
	};




	/* A sound that's mixed with the sound of the clips. */
	struct MediaExportSound
	{
		std::wstring path;
		double startSeconds = 0.0;
		double durationSeconds = 0.0;
		std::wstring filter; // Of BuildClipSoundFilter.
		double sourceStart = 0.0;
		double sourceSeconds = 0.0;
		int audioTrack = 0;
		int audioTrackCount = 1;
	};




	/* Everything on the timeline. */
	struct MediaExportProject
	{
		std::vector<MediaExportClip> clips;
		std::vector<MediaExportOverlay> overlays;
		std::shared_ptr<const Scene> scene; // Set when SceneRenderer has to draw the video, then clips and sounds are only heard.
		std::shared_ptr<const Scene> wholeScene; // Always there, for what can only be done with the finished picture.
		bool isOnlyEnhanced = false;    // The scene is only there for upscaled and sharpened clips. In HDR they go to FFmpeg one by one, so nothing is lost.
		std::vector<MediaExportSound> sounds;
		double durationSeconds = 0.0; // The video is at least this long, black after the last clip.
	};




	enum class MediaExportContainer
	{
		Mp4,
		Mov,
		Mkv,
		WebM,
	};

	enum class MediaExportAudio
	{
		Aac,
		Mp3,
		Opus,
		Flac,
		Wav, // Uncompressed.
	};




	/* The colors of an exported video. HDR keeps the bright lights of HDR files, everything else has the brightness it has on a usual screen in it. */
	enum class MediaExportColor
	{
		Sdr,
		SdrDeep, // 10 bit, for smooth skies.
		Hdr10,
		Hlg,
		Count,
	};




	/* Settings of one timeline video export: encoder, codec, size, frame rate, bitrate, audio and container. */
	struct MediaExportSettings
	{
		std::wstring outputPath;
		MediaVideoExportCodec codec = MediaVideoExportCodec::H264;
		MediaExportColor color = MediaExportColor::Sdr;
		HdrLights lights = HdrLights::AsRecorded; // Only for HDR.
		MediaHardwareEncoder encoder = MediaHardwareEncoder::Auto;
		int width = 1920;
		int height = 1080;
		double frameRate = 30.0; // 29.97 and the like become the exact fraction.
		int bitrateMode = 1; // 0 lower, 1 recommended, 2 higher, 3 custom.
		int customBitRateKbps = 12000;
		int customBitRateMaxKbps = 0; // The upper end of a custom range; 0 = target bitrate with 1.5 times as the limit.
		bool customCbr = false;
		bool isQuick = false;        // For files only QuickCut itself uses: larger, but done much sooner.
		bool audioEnabled = true;
		MediaExportAudio audioCodec = MediaExportAudio::Aac;
		int audioBitRateKbps = 192;
		MediaExportContainer container = MediaExportContainer::Mp4;
		double loudness = 0.0;       // In LUFS, 0 = as it was edited.
		long long maximumBytes = 0;  // The video is made again with a lower bitrate when it got larger.
	};




	enum class MediaAnimationFormat
	{
		Gif,
		Apng,
	};




	/* Settings of an animated GIF or APNG export: size, frame rate, palette, dithering, loop and APNG prediction. */
	struct MediaAnimationExportSettings
	{
		std::wstring outputPath;
		MediaAnimationFormat format = MediaAnimationFormat::Gif;
		int width = 480;
		int height = 270;
		int frameRate = 15;
		int maxColors = 256;
		int dither = 0; // 0 sierra2_4a, 1 bayer, 2 none.
		int loopCount = 0; // 0 infinite, 1 once, 3 or 5 plays.
		int prediction = 0; // APNG: 0 mixed, 1 paeth, 2 sub, 3 up, 4 avg, 5 none.
	};




	/* Outcome of an export attempt: the encoder actually used, or the reason why every candidate failed. */
	struct MediaExportResult
	{
		bool ok = false;
		bool cancelled = false;
		std::wstring error;
		std::wstring encoderLabel;
		std::wstring encoderId;
		std::wstring codecLabel;
		std::wstring outputPath;
	};




	/* Everything the import dialog offers, as patterns for a file dialog. */
	std::wstring GetMediaFilePatterns(MediaType type);

	std::wstring GetMediaExportCodecLabel(MediaVideoExportCodec codec);
	std::wstring GetMediaExportExtension(MediaExportContainer container);
	std::wstring GetMediaExportExtension(MediaExportAudio codec); // For a file with only the sound.

	/* Target bitrate of the hardware encoders for Lower, Recommended and Higher: 65 Mbps at 4K 60 fps, scaled by the number of pixels per second. */
	int GetMediaExportTargetBitrateKbps(MediaVideoExportCodec codec, int width, int height, double frameRate, int bitrateMode);

	/* Pictures that neither FFmpeg nor GDI+ read reliably (HEIC, JPEG XL, camera raw files) are turned into a PNG once. Returns its path, or the old one for every other file. */
	std::wstring ConvertPictureFile(const std::wstring& path, std::wstring& error);

	std::wstring ConvertSubtitleFile(const std::wstring& path); // Any kind of subtitles as a temporary SRT file, nothing when it didn't work.
	bool IsSubtitleFile(const std::wstring& path);

	std::wstring GetMediaTypeLabel(MediaType type);
	std::wstring GetMediaContainerLabel(MediaContainer container);
	std::wstring GetMediaCodecLabel(const MediaInfo& info);
	std::wstring GetMediaAudioCodecLabel(const std::wstring& codecName);
	std::wstring GetMediaColorSpaceLabel(MediaColorSpace colorSpace);
	std::wstring GetMediaDurationLabel(double seconds);
	std::wstring GetMediaResolutionLabel(const MediaInfo& info);
	std::wstring GetMediaFrameRateLabel(const MediaInfo& info);
	std::wstring GetMediaAspectRatioLabel(const MediaInfo& info);
	std::wstring GetMediaSummaryLine(const MediaInfo& info);
	std::wstring GetMediaDetailsText(const MediaInfo& info);
	std::wstring GetMediaProbeReport(const MediaInfo& info, bool ok, const std::wstring& error);

	/* True for every supported video, audio and image extension offered by the import dialog. */
	bool IsSupportedMediaExtension(const std::wstring& path);
	MediaType GetMediaTypeForPath(const std::wstring& path);

	/* True for video and animated image files that can be streamed frame by frame for playback. */
	bool IsStreamableMedia(const MediaInfo& info);

	/* Clip length on the timeline: media duration, or five seconds for a still image. */
	double GetMediaTimelineDuration(const MediaInfo& info);

	/* Locates the bundled ffmpeg.exe / ffprobe.exe in the ffmpeg folder next to the executable, then fallbacks. */
	bool IsMediaBackendAvailable();
	std::wstring GetFfmpegPath();
	std::wstring GetMediaBackendDirectory();

	/* GPU name and the best hardware API detected without running test encodes, used for status labels. */
	std::wstring GetMediaGpuName();
	std::wstring GetMediaGpuVendor();

	/* Probes FFmpeg hardware decoders and encoders with real device/encode tests; the result is cached. */
	MediaHardwareCapabilities ProbeMediaHardwareCapabilities();

	/* Global hardware preferences: decoding of preview frames and encoding of exported video. */
	MediaHardwareDecoder GetMediaHardwareDecoder();
	void SetMediaHardwareDecoder(MediaHardwareDecoder decoder);
	MediaHardwareEncoder GetMediaHardwareEncoder();
	void SetMediaHardwareEncoder(MediaHardwareEncoder encoder);

	/* Short names and active choices, e.g. CUDA, D3D11VA, NVENC, Media Foundation, Программное. */
	std::wstring GetMediaHardwareDecoderLabel(MediaHardwareDecoder decoder);
	std::wstring GetMediaHardwareEncoderLabel(MediaHardwareEncoder encoder);
	std::wstring GetMediaHardwareDecoderActiveLabel(MediaHardwareDecoder requested);
	std::wstring GetMediaHardwareEncoderActiveLabel(MediaHardwareEncoder requested, MediaVideoExportCodec codec = MediaVideoExportCodec::H264);
	bool IsMediaHardwareDecoderAvailable(const MediaHardwareCapabilities& capabilities, MediaHardwareDecoder decoder);
	bool IsMediaHardwareEncoderAvailable(const MediaHardwareCapabilities& capabilities, MediaHardwareEncoder encoder, MediaVideoExportCodec codec = MediaVideoExportCodec::H264);

	/* Runs ffprobe (or the SVG parser) and classifies type, container, codec, alpha channel, colour space and audio. */
	bool ProbeMediaFile(const std::wstring& path, MediaInfo& info, std::wstring* error = nullptr);

	/* Decodes one frame of a video or an image at the given time (seconds) into BGRA pixels, fitting the maximum size. */
	bool DecodeMediaFrame(const std::wstring& path, const MediaInfo& info, double seconds, int maxWidth, int maxHeight, MediaDecodedFrame& frame, std::wstring* error = nullptr, bool allowHardware = true, const ClipLook* look = nullptr, const ClipSettings* settings = nullptr);

	/* Saves a BGRA frame as a PNG file through GDI+. */
	bool SaveMediaFrameToJpeg(const MediaDecodedFrame& frame, const std::wstring& path);
	bool SaveMediaFrameToPng(const MediaDecodedFrame& frame, const std::wstring& path, std::wstring* error = nullptr);

	/*
		Exports sequential timeline clips into an MP4 file through FFmpeg. Hardware encoders are tried according to
		the settings and fall back to software; progress is reported as 0..1 and cancel terminates the FFmpeg process.
	*/
	/* onPreview gets small pictures of what is being exported right now (BGRA, top to bottom). */
	bool ExportTimelineVideo(const MediaExportProject& project, const MediaExportSettings& settings, MediaExportResult& result, std::atomic<bool>* cancel = nullptr, const std::function<void(float)>& onProgress = nullptr, const std::function<void(const std::vector<BYTE>&, int, int, double)>& onPreview = nullptr);
	bool ExportTimelineSound(const MediaExportProject& project, const MediaExportSettings& settings, MediaExportResult& result, std::atomic<bool>* cancel = nullptr, const std::function<void(float)>& onProgress = nullptr);

	/* Exports the same sequential clips as an animated GIF or APNG with palette, dithering, loop and prediction settings. */
	bool ExportTimelineAnimation(const MediaExportProject& project, const MediaAnimationExportSettings& settings, MediaExportResult& result, std::atomic<bool>* cancel = nullptr, const std::function<void(float)>& onProgress = nullptr, const std::function<void(const std::vector<BYTE>&, int, int, double)>& onPreview = nullptr);

	/* Decodes a mono 8 kHz PCM preview of an audio file and reduces it to the given number of normalized peaks. */
	bool DecodeAudioWaveform(const std::wstring& path, const MediaInfo& info, std::vector<float>& peaks, int peakCount = 256, int audioTrack = 0);

	/* The start of a filter chain that reads the sound of an input: one track, or with -1 all of them mixed. */
	std::wstring GetAudioSource(int input, int audioTrack, int trackCount);

	/* "2. English, Commentary (stereo)", for lists. */
	std::wstring GetAudioTrackName(const MediaInfo& info, int audioTrack);

	/* Writes a part of a video backwards into a new file. */
	bool CreateReversedFile(const MediaInfo& info, double start, double seconds, int audioTrack, const std::wstring& output, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress);

	/* The times of the file at which another scene starts. */
	std::vector<double> FindSceneChanges(const MediaInfo& info, double start, double seconds, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress);

	/* All sounds together as a WAV file with one channel and 16 kHz, that's what the speech recognition wants. */
	bool RenderSpeechSound(const std::vector<MediaExportSound>& sounds, double seconds, const std::wstring& output);

	/* The parts in which something can be heard: starts and ends in seconds. */
	std::vector<std::pair<double, double>> FindHeardParts(const std::wstring& path, double seconds, const std::atomic<bool>& isCanceled);

	/* Runs a console program without a window. */
	bool RunHiddenProcess(const std::wstring& commandLine, const std::atomic<bool>& isCanceled, const std::function<void(const std::string&)>& onOutput, const std::wstring& folder = L"");

	/* Paints an audio waveform card (progress, playhead, file name and format) as a BGRA frame for the player. */
	bool BuildAudioPreviewFrame(const MediaInfo& info, const std::vector<float>& peaks, double seconds, int width, int height, MediaDecodedFrame& frame);

	/* Probes the file and decodes its thumbnail (or waveform); returns false when the file can't be imported. */
	bool ImportMediaAsset(const std::wstring& path, MediaAsset& asset, std::wstring* error = nullptr);

	class MediaPipeReader;

	/* Fills the filmstrip of a video, for threads. It can be paused by an export; the reader is cancelled to stop a blocking decode. */
	void LoadMediaFilmstrip(const MediaInfo& info, MediaFilmstrip& filmstrip, const std::atomic<bool>& isCanceled, const std::atomic<bool>* isPaused = nullptr, const std::function<void(MediaPipeReader*)>& setReader = nullptr);

	/* Creates a detached GDI+ bitmap from BGRA pixels, keeps alpha, returns null when pixels are malformed. */
	std::shared_ptr<Gdiplus::Bitmap> CreateMediaBitmap(int width, int height, const std::vector<BYTE>& bgra);



	/* Reads what a program writes, for example the frames FFmpeg decodes. */
	class MediaPipeReader
	{
	private:
		HANDLE processHandle = nullptr;
		HANDLE readHandle = nullptr;


	public:
		MediaPipeReader();
		~MediaPipeReader();
		MediaPipeReader(const MediaPipeReader&) = delete;
		MediaPipeReader& operator=(const MediaPipeReader&) = delete;

		bool StartFFmpeg(const std::wstring& arguments);

		/* Waits until all bytes are there, returns false at the end. */
		bool Read(BYTE* data, size_t size);
		size_t ReadSome(BYTE* data, size_t size); // What's there, 0 at the end.
		void Cancel();                            // Ends the program, so another thread that's reading comes back.
		void Stop();
	};




	/* The largest size with the shape of the file that fits, always even. */
	void GetFittedSize(const MediaInfo& info, int maxWidth, int maxHeight, int& width, int& height);

	/* The filter that makes a picture of this size with the colors the player shows. */
	std::wstring BuildPlainVideoFilter(const MediaInfo& info, int width, int height);

	/* What FFmpeg needs to write the sound of a file as 48 kHz stereo to its output. */
	std::wstring BuildSoundArguments(const MediaInfo& info, double seconds, double maximumSeconds, const std::wstring& filter, int audioTrack);




	/* How much larger than the player or the video a clip has to be decoded, so it stays sharp when it's enlarged. */
	float GetClipDecodeScale(const ClipSettings& settings);



	/*
		Frames of a file for the player. A thread decodes a few of them ahead, so the first one is there when playback starts
		and every one can be shown at its own time. The UI thread never waits for it.
	*/
	class FrameEnhancer;
	class FrameDoubler;

	class MediaFrameStream
	{
	private:
		HANDLE processHandle = nullptr;
		HANDLE readHandle = nullptr;
		std::thread readerThread;
		std::mutex frameMutex;
		std::mutex handleMutex;
		std::condition_variable frameTaken;
		std::deque<std::vector<BYTE>> frames; // Decoded ahead, the first one belongs to firstFrame.
		long long firstFrame = 0;
		size_t frameLimit = 4;
		int frameWidth = 0;
		int frameHeight = 0;
		int decodeWidth = 0;                  // Smaller than the frame when it's enlarged afterwards.
		int decodeHeight = 0;
		int decodeFramesPerSecond = 15;       // Half of them when new ones are made between them.
		std::unique_ptr<FrameEnhancer> enhancer;
		std::unique_ptr<FrameDoubler> doubler;
		std::wstring streamPath;
		MediaInfo streamInfo;
		double streamSeconds = 0.0;
		int streamFramesPerSecond = 15;
		ClipLook streamLook;
		std::wstring streamTimeFilter;
		std::wstring streamRepairFilter;
		float streamSpeed = 1.0f;
		bool isStreamReduced = false;
		std::wstring streamHardwareMethod;
		std::atomic<bool> running{ false };
		std::atomic<bool> stopRequested{ false };

		bool LaunchStreamProcess(bool useHardware);
		void ReadLoop();
		void AddFrame(std::vector<BYTE> pixels);
		void CloseHandles();


	public:
		bool isInBackground = false; // Set before Start: FFmpeg leaves the processor to the others.

		MediaFrameStream();
		~MediaFrameStream();
		MediaFrameStream(const MediaFrameStream&) = delete;
		MediaFrameStream& operator=(const MediaFrameStream&) = delete;

		bool Start(const std::wstring& path, const MediaInfo& info, double seconds, int maxWidth, int maxHeight, int framesPerSecond = 15, const ClipLook* look = nullptr, const ClipSettings* settings = nullptr, double sourceStart = 0.0, double sourceSeconds = 0.0, bool isReduced = false);
		void Stop();
		bool IsRunning() const;
		int GetWidth() const;
		int GetHeight() const;

		/* Whether playback can begin: something was decoded, or there's nothing left to wait for. */
		bool IsReady();

		/* The frame for this many seconds after the start, returns false when it's the same as before. */
		bool Take(double seconds, MediaDecodedFrame& frame);

		bool IsBehind(double seconds); // Whether the frame for this moment is still being decoded.

		/* The seconds the decoding is behind. */
		double GetDelay(double seconds);
	};




	/*
		FFmpeg -> waveOut audio stream for the player: decodes the audio track of a video or audio file into 48 kHz stereo
		16-bit PCM and plays it through the default Windows output device starting at the given time.
	*/
	class MediaAudioStream
	{
	private:
		static constexpr int bufferCount = 4;

		HANDLE processHandle = nullptr;
		HANDLE readHandle = nullptr;
		std::thread workerThread;
		HWAVEOUT waveOutHandle = nullptr;
		WAVEHDR waveHeaders[bufferCount] = {};
		std::vector<BYTE> waveBuffers[bufferCount];
		std::atomic<bool> running{ false };
		std::atomic<bool> stopRequested{ false };
		std::atomic<bool> isFilled{ false };

		void PlayLoop();
		void CloseHandles();


	public:
		MediaAudioStream();
		~MediaAudioStream();
		MediaAudioStream(const MediaAudioStream&) = delete;
		MediaAudioStream& operator=(const MediaAudioStream&) = delete;

		bool Start(const std::wstring& path, const MediaInfo& info, double seconds, double maximumSeconds = 0.0, const std::wstring& filter = L"", bool isPaused = false, int audioTrack = 0);
		void Stop();
		bool IsRunning() const;

		/* A paused stream reads ahead, so it can be heard at once when it's resumed. */
		bool IsReady() const;
		void Resume();
	};
}
