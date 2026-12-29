#include "Tests.h"

#include <iterator>
#include <functional>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <cmath>






namespace QuickCut::Tests
{
	/* Fast videos stay fast: every picture of the source is in the exported file and in what the player gets. */
	static void TestFrameRates()
	{
		std::shared_ptr<MediaAsset> fast = MakeMedia(L"fast.mp4", L"-f lavfi -i testsrc2=s=320x180:r=120:d=2 -c:v libx264 -preset veryfast -pix_fmt yuv420p");
		for (double rate : { 60.0, 120.0, 144.0, 240.0 })
		{
			MediaExportProject project;
			project.durationSeconds = 1.0;
			Scene scene;
			scene.clips = { MakeClip(1, fast, 0.0, 0.0, 1.0) };
			project.scene = std::make_shared<Scene>(scene);
			MediaExportSettings settings;
			settings.encoder = MediaHardwareEncoder::Software;
			settings.width = 320;
			settings.height = 180;
			settings.frameRate = rate;
			settings.outputPath = GetFolder() + L"rate.mp4";
			MediaExportResult result;
			MediaInfo info;
			std::string name = std::to_string((int)rate) + " pictures a second";
			Check(ExportTimelineVideo(project, settings, result) && ProbeMediaFile(settings.outputPath, info), "export with " + name);
			Check(IsClose(info.frameRate, rate, 0.01) && IsClose(info.durationSeconds, 1.0, 0.03), "the file has " + name, info.frameRate);
		}

		/* Taken one after the other they're all different, so none is shown twice. */
		MediaFrameStream stream;
		stream.Start(fast->info.path, fast->info, 0.0, 320, 180, 120);
		MediaDecodedFrame frame;
		std::vector<BYTE> before;
		int count = 0;
		for (int i = 0; i < 100; i++)
		{
			for (int wait = 0; wait < 500 && stream.Take((i + 0.5) / 120.0, frame) == false; wait++)
				Sleep(5);
			count += before.empty() || frame.pixels != before ? 1 : 0;
			before = frame.pixels;
		}
		Check(count == 100, "a hundred different pictures for the player", count);
	}
}




/* An HDR file that's upscaled on its way into an HDR video. */
static void TestDeepExport()
{
	using namespace QuickCut;
	using namespace QuickCut::Tests;

	std::shared_ptr<MediaAsset> bright = MakeMedia(L"hdr.mp4", L"-f lavfi -i gradients=s=320x180:r=25:d=2:c0=black:c1=white:x0=0:y0=0:x1=319:y1=0:speed=0.00001:n=2 -vf format=yuv420p10le,setparams=color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc:range=tv -c:v libx265 -preset veryfast -crf 8 -x265-params log-level=error -colorspace bt2020nc -color_primaries bt2020 -color_trc smpte2084 -tag:v hvc1");
	Check(bright->info.isHdr, "an HDR file");
	EditorTimelineClip clip = MakeClip(1, bright, 0.0, 0.0, 1.0);
	EditorTimelineClip second = MakeClip(2, GetVideo(), 1.0, 0.0, 1.0);
	clip.settings.upscaler = second.settings.upscaler = UpscaleMethod::Lanczos;
	clip.settings.upscaleSharpness = 50.0f;
	Scene scene;
	scene.clips = { clip, second };
	Check(scene.NeedsRenderer() && scene.NeedsRenderer(false) == false, "only the upscaling needs the program");

	MediaExportProject project;
	project.scene = std::make_shared<Scene>(scene);
	project.isOnlyEnhanced = true;
	project.durationSeconds = 2.0;
	for (const EditorTimelineClip& part : scene.clips)
	{
		MediaExportClip exported;
		exported.info = part.asset->info;
		exported.settings = part.settings;
		exported.startSeconds = part.startSeconds;
		exported.durationSeconds = exported.sourceSeconds = 1.0;
		project.clips.push_back(exported);
	}
	MediaExportSettings settings;
	settings.encoder = MediaHardwareEncoder::Software;
	settings.codec = MediaVideoExportCodec::HEVC;
	settings.color = MediaExportColor::Hdr10;
	settings.width = 640;
	settings.height = 360;
	settings.frameRate = 25;
	settings.outputPath = GetFolder() + L"deep.mp4";
	MediaExportResult result;
	MediaInfo info;
	Check(ExportTimelineVideo(project, settings, result), "an upscaled HDR video");
	Check(ProbeMediaFile(settings.outputPath, info) && info.isHdr && info.width == 640 && IsClose(info.durationSeconds, 2.0, 0.05), "it's still HDR", info.durationSeconds);

	/* The same picture as in the file, seen in the same way. */
	MediaDecodedFrame before;
	MediaDecodedFrame after;
	DecodeMediaFrame(bright->info.path, bright->info, 0.5, 640, 360, before);
	DecodeMediaFrame(settings.outputPath, info, 0.5, 640, 360, after);
	std::vector<BYTE> larger;
	Check(before.width > 0 && after.width == 640, "both have a picture");
	if (before.width > 0 && after.width == 640)
	{
		double difference = 0.0;
		for (int x = 20; x < 620; x++)
			difference += std::fabs((double)after.pixels[((size_t)180 * 640 + x) * 4 + 1] - before.pixels[((size_t)(180 * before.height / 360) * before.width + x * before.width / 640) * 4 + 1]) / 600.0;
		Check(difference < 4.0, "with the same light", difference);
	}
	DecodeMediaFrame(settings.outputPath, info, 1.5, 640, 360, after);
	int brightest = 0;
	for (size_t i = 0; i < after.pixels.size(); i++)
		brightest = std::max(brightest, i % 4 == 3 ? 0 : (int)after.pixels[i]);
	Check(brightest > 60, "the second clip follows it", brightest);
}




/* HDR with brighter lights: a lamp shines, gray and a white wall stay as they are. */
static void TestLights()
{
	using namespace QuickCut;
	using namespace QuickCut::Tests;

	Check(IsClose(HdrConverter::ToPq(203.0f), 0.581, 0.002), "white in the PQ curve", HdrConverter::ToPq(203.0f));
	Check(IsClose(HdrConverter::FromPq(HdrConverter::ToPq(600.0f)), 600.0, 1.0), "the curve and back", HdrConverter::FromPq(HdrConverter::ToPq(600.0f)));

	const int width = 640;
	const int height = 360;
	auto measure = [&](const std::function<BYTE(int, int)>& paint, int x, int y)
	{
		std::vector<BYTE> pixels((size_t)width * height * 4, 255);
		for (int row = 0; row < height; row++)
		{
			for (int column = 0; column < width; column++)
				std::fill_n(&pixels[((size_t)row * width + column) * 4], 3, paint(column, row));
		}
		std::wstring reason;
		std::vector<BYTE> result;
		std::unique_ptr<HdrConverter> converter = HdrConverter::Create(HdrLights::Brighter, width, height, reason);
		if (converter == nullptr || converter->Convert(pixels, result) == false)
			return -1.0f;
		UINT32 value = reinterpret_cast<const UINT32*>(result.data())[(size_t)y * width + x];
		return HdrConverter::FromPq((float)((value >> 10) & 1023) / 1023.0f);
	};
	auto lamp = [](int x, int y) { return (BYTE)(std::abs(x - 320) < 12 && std::abs(y - 180) < 12 ? 255 : 40); };
	float shining = measure(lamp, 320, 180);
	Check(shining > 480.0f && shining < 620.0f, "a lamp shines", shining);
	float dark = measure(lamp, 40, 40);
	Check(IsClose(dark, 203.0 * std::pow(40.0 / 255.0, 2.2), 0.4), "the dark around it doesn't", dark);
	float gray = measure([](int, int) { return (BYTE)128; }, 320, 180);
	Check(IsClose(gray, 203.0 * std::pow(128.0 / 255.0, 2.2), 1.5), "gray stays gray", gray);
	float wall = measure([](int, int) { return (BYTE)255; }, 320, 180);
	Check(wall > 200.0f && wall < 300.0f, "a white wall isn't blinding", wall);

	/* The whole way into a file, for both kinds of HDR. */
	std::shared_ptr<MediaAsset> lights = MakeMedia(L"lights.mp4", L"-f lavfi -i color=c=0x282828:s=640x360:r=25:d=1 -vf drawbox=x=300:y=160:w=40:h=40:color=white:t=fill -c:v libx264 -crf 8 -pix_fmt yuv420p");
	EditorTimelineClip clip = MakeClip(1, lights, 0.0, 0.0, 1.0);
	Scene scene;
	scene.clips = { clip };
	MediaExportProject project;
	project.wholeScene = std::make_shared<Scene>(scene);
	project.durationSeconds = 1.0;
	MediaExportClip exported;
	exported.info = lights->info;
	exported.settings = clip.settings;
	exported.durationSeconds = exported.sourceSeconds = 1.0;
	project.clips.push_back(exported);
	for (MediaExportColor color : { MediaExportColor::Hdr10, MediaExportColor::Hlg })
	{
		double brightness[2] = {};
		for (int i = 0; i < 2; i++)
		{
			MediaExportSettings settings;
			settings.encoder = MediaHardwareEncoder::Software;
			settings.codec = MediaVideoExportCodec::HEVC;
			settings.color = color;
			settings.lights = i == 0 ? HdrLights::AsRecorded : HdrLights::Brighter;
			settings.width = width;
			settings.height = height;
			settings.frameRate = 25;
			settings.outputPath = GetFolder() + L"lights" + std::to_wstring((int)color) + std::to_wstring(i) + L".mp4";
			MediaExportResult result;
			MediaInfo info;
			Check(ExportTimelineVideo(project, settings, result), "an HDR video with lights " + std::to_string((int)color) + std::to_string(i));
			Check(ProbeMediaFile(settings.outputPath, info) && info.isHdr && IsClose(info.durationSeconds, 1.0, 0.05), "it's HDR", info.durationSeconds);

			/* The values as they are in the file. */
			std::wstring raw = GetFolder() + L"lights.raw";
			std::wstring command = L"\"" + GetFfmpegPath() + L"\" -v error -y -i \"" + settings.outputPath + L"\" -frames:v 1 -f rawvideo -pix_fmt yuv420p10le \"" + raw + L"\"";
			std::atomic<bool> isCanceled{ false };
			RunHiddenProcess(command, isCanceled, nullptr);
			std::ifstream file(std::filesystem::path(raw), std::ios::binary);
			std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
			if (bytes.size() >= (size_t)width * height * 2)
				brightness[i] = reinterpret_cast<const unsigned short*>(bytes.data())[(size_t)180 * width + 320];
		}
		double white = color == MediaExportColor::Hdr10 ? 0.581 : 0.75;
		Check(IsClose((brightness[0] - 64.0) / 876.0, white, 0.03), "white as recorded", (brightness[0] - 64.0) / 876.0);
		Check(brightness[1] > brightness[0] + 50.0, "the lamp in the file shines", (brightness[1] - 64.0) / 876.0);
	}
}




/* Both ways to the finished video: FFmpeg does everything itself, or the program draws the pictures. */
void QuickCut::Tests::TestExports()
{
	TestDeepExport();
	TestLights();
	TimelineItem text;
	text.id = 5;
	text.text = L"HELLO";
	text.size = 0.3f;
	text.durationSeconds = 2.0;
	text.layer = 1;
	for (int i = 0; i < 2; i++)
	{
		bool isDrawnHere = i == 1;
		std::string name = isDrawnHere ? "drawn by the program" : "made by FFmpeg";
		MediaExportProject project;
		MediaExportClip clip;
		clip.info = GetVideo()->info;
		clip.sourceStart = 2.0;
		clip.sourceSeconds = 2.0;
		clip.durationSeconds = 2.0;
		project.clips = { clip };
		project.durationSeconds = 2.0;
		Scene scene;
		scene.clips = { MakeClip(1, GetVideo(), 0.0, 2.0, 2.0) };
		scene.items = { text };
		project.wholeScene = std::make_shared<Scene>(scene);
		if (isDrawnHere)
			project.scene = project.wholeScene;
		else
			project.overlays = CreateExportOverlays({ text }, 2.0);

		MediaExportSettings settings;
		settings.encoder = MediaHardwareEncoder::Software;
		settings.width = 640;
		settings.height = 360;
		settings.outputPath = GetFolder() + (isDrawnHere ? L"drawn.mp4" : L"plain.mp4");
		MediaExportResult result;
		int previewCount = 0;
		int previewWidth = 0;
		int previewHeight = 0;
		bool isExported = ExportTimelineVideo(project, settings, result, nullptr, nullptr, [&](const std::vector<BYTE>& pixels, int w, int h, double)
		{
			previewCount++;
			previewWidth = w;
			previewHeight = h;
			Check(pixels.size() == (size_t)w * h * 4 && w > 0 && h > 0, "a whole picture for the export window, " + name);
		});
		Check(isExported, "video " + name);
		Check(previewCount > 0 && previewWidth > 0 && previewHeight > 0, "pictures for the export window, " + name, previewCount);

		MediaInfo info;
		bool isRead = ProbeMediaFile(settings.outputPath, info);
		Check(isRead && info.width == 640 && info.height == 360 && info.hasAudio && IsClose(info.durationSeconds, 2.0, 0.1), "size and length, " + name, info.durationSeconds);

		/* The third second of the file with the text on it: nearly everything is as before. */
		MediaDecodedFrame wanted;
		MediaDecodedFrame shown;
		DecodeMediaFrame(clip.info.path, clip.info, 3.0, 640, 360, wanted);
		DecodeMediaFrame(settings.outputPath, info, 1.0, 640, 360, shown);
		double difference = GetDifference(wanted.pixels, shown.pixels);
		Check(difference > 1.0 && difference < 30.0, "the right picture, " + name, difference);
	}

	TestFrameRates();
}
