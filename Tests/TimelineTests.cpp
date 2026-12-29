#include "Tests.h"

#include <algorithm>
#include <atomic>
#include <cmath>

#include "Cameras.h"
#include "Chapters.h"
#include "MusicBeats.h"
#include "StutterFinder.h"
#include "Timeline.h"






namespace QuickCut::Tests
{
	static TimelineItem MakeItem(int id, TimelineItemKind kind, double start, double seconds, int layer)
	{
		TimelineItem item;
		item.id = id;
		item.kind = kind;
		item.text = L"one two three";
		item.startSeconds = start;
		item.durationSeconds = seconds;
		item.layer = layer;
		if (kind == TimelineItemKind::Clip || kind == TimelineItemKind::Sound)
			item.asset = GetVideo();
		return item;
	}

	static void TestKeyframes()
	{
		KeyframeTracks tracks;
		tracks.Set(1, 1.0, 10.0f);
		tracks.Set(1, 3.0, 30.0f);
		Check(IsClose(tracks.GetValue(1, 2.0, 0.0f), 20.0), "between two keyframes", tracks.GetValue(1, 2.0, 0.0f));
		Check(tracks.GetValue(1, 0.0, 0.0f) == 10.0f && tracks.GetValue(1, 9.0, 0.0f) == 30.0f, "before the first and behind the last keyframe");
		Check(tracks.GetValue(2, 1.0, 7.0f) == 7.0f, "a property without keyframes");
		tracks.SetEasingAt(1.0, KeyframeEasing::Hold);
		Check(tracks.GetValue(1, 2.9, 0.0f) == 10.0f, "a value that's held");
		tracks.Move(1.0, 2.0);
		Check(tracks.HasKeyframe(1, 2.0) && tracks.HasKeyframe(1, 1.0) == false, "a moved keyframe");

		ClipSettings settings;
		Check(settings.ChangesPicture() == false && settings.ChangesSound() == false && settings.ChangesTime() == false, "new settings change nothing");
		settings.ToggleKeyframe(ClipProperty::Opacity, 1.0);
		settings.Set(ClipProperty::Opacity, 2.0, 40.0f);
		Check(IsClose(settings.Get(ClipProperty::Opacity, 1.5), 70.0, 0.01), "a setting with keyframes", settings.Get(ClipProperty::Opacity, 1.5));
	}

	/* A curve that's cut in two moves the same way as before. */
	static void TestCurves()
	{
		EasingCurve straight{ 0.25f, 0.25f, 0.75f, 0.75f };
		Check(IsClose(straight.GetValue(0.3f), 0.3, 0.001), "a straight curve", straight.GetValue(0.3f));
		EasingCurve curve{ 0.34f, 1.5f, 0.64f, 1.0f };
		EditorTimelineClip first = MakeClip(1, GetVideo(), 0.0, 0.0, 4.0);
		first.settings.keyframes.Set((int)ClipProperty::Rotation, 1.0, 10.0f);
		first.settings.keyframes.Set((int)ClipProperty::Rotation, 3.0, 50.0f);
		first.settings.keyframes.SetEasing((int)ClipProperty::Rotation, 1.0, KeyframeEasing::Custom, curve);
		EditorTimelineClip whole = first;
		EditorTimelineClip second;
		Check(SplitClip(first, second, 1.7), "a clip with a curve cut in two");
		double worst = 0.0;
		float highest = 0.0f;
		for (double second1 = 1.0; second1 <= 3.0; second1 += 0.05)
		{
			float expected = whole.settings.Get(ClipProperty::Rotation, second1);
			float value = second1 < 1.7 ? first.settings.Get(ClipProperty::Rotation, second1) : second.settings.Get(ClipProperty::Rotation, second1 - 1.7);
			worst = std::max(worst, (double)std::fabs(value - expected));
			highest = std::max(highest, expected);
		}
		Check(worst < 0.1, "the same movement after the cut", worst);
		Check(highest > 51.0f, "a curve can go beyond its goal", highest);

		KeyframeTracks opacity;
		opacity.Set(1, 0.0, 0.0f);
		opacity.Set(1, 1.0, 100.0f);
		opacity.SetEasingAt(0.0, KeyframeEasing::Custom, curve);
		Check(opacity.GetLimitedValue(1, 0.6, 0.0f, 0.0f, 100.0f) == 100.0f, "but not beyond what's possible");
	}

	static MouseEventArgs MakeMouse(float x, float y)
	{
		MouseEventArgs e;
		e.button = 1;
		e.location = Point(x, y);
		return e;
	}

	/* Drags the clip in the middle by one second with the tool. */
	static Scene Drag(const Scene& scene, TimelineTool tool, int id, double seconds)
	{
		EditorTimeline timeline;
		timeline.SetBounds(0.0f, 0.0f, 1300.0f, 300.0f);
		timeline.SetScene(scene, false);
		timeline.ToggleSnap();
		auto click = [&](float x, float y)
		{
			timeline.OnMouseDown(MakeMouse(x, y));
			timeline.OnMouseUp(MakeMouse(x, y));
		};
		click(400.0f, 50.0f);
		double first = timeline.GetPlayheadSeconds();
		click(800.0f, 50.0f);
		double pixels = 400.0 / (timeline.GetPlayheadSeconds() - first);
		float x = (float)(400.0 + (4.5 - first) * pixels);
		float y = 70.0f;
		for (; y < 290.0f; y += 4.0f)
		{
			timeline.Select(0);
			click(x, y);
			if (timeline.GetSelectedId() == id)
				break;
		}
		y += 8.0f;
		timeline.SetTool(tool);
		timeline.OnMouseDown(MakeMouse(x, y));
		timeline.OnMouseMove(MakeMouse(x + 10.0f, y));
		timeline.OnMouseMove(MakeMouse(x + (float)(seconds * pixels), y));
		timeline.OnMouseUp(MakeMouse(x + (float)(seconds * pixels), y));
		return timeline.GetScene();
	}

	/* The playhead moves only in the strip with the time sectors, and the cursor tool selects with a frame. */
	static void TestTimelineMouse()
	{
		EditorTimeline timeline;
		timeline.SetBounds(0.0f, 0.0f, 1300.0f, 300.0f);
		Scene scene;
		scene.clips = { MakeClip(1, GetVideo(), 0.0, 0.0, 2.0), MakeClip(2, GetVideo(), 4.0, 0.0, 2.0), MakeClip(3, GetVideo(), 8.0, 0.0, 2.0) };
		timeline.SetScene(scene, false);
		auto click = [&](float x, float y)
		{
			timeline.OnMouseDown(MakeMouse(x, y));
			timeline.OnMouseUp(MakeMouse(x, y));
		};
		click(400.0f, 50.0f);
		double first = timeline.GetPlayheadSeconds();
		click(800.0f, 50.0f);
		double pixels = 400.0 / (timeline.GetPlayheadSeconds() - first);
		auto xOf = [&](double seconds) { return (float)(400.0 + (seconds - first) * pixels); };

		/* Where the main track lies. */
		float clipY = 70.0f;
		for (; clipY < 290.0f; clipY += 2.0f)
		{
			timeline.Select(0);
			click(xOf(1.0), clipY);
			if (timeline.GetSelectedId() == 1)
				break;
		}
		Check(timeline.GetSelectedId() == 1, "the main track was found");

		timeline.Select(0);
		timeline.SetPlayheadSeconds(0.5f);
		click(xOf(1.0), clipY);
		Check(timeline.GetSelectedId() == 1 && IsClose(timeline.GetPlayheadSeconds(), 0.5, 0.001), "a click on a clip selects it without moving the playhead", timeline.GetPlayheadSeconds());

		/* In the gap between the first and the second clip there's nothing to hit. */
		timeline.OnMouseDown(MakeMouse(xOf(3.0), clipY));
		timeline.OnMouseMove(MakeMouse(xOf(3.5), clipY + 10.0f));
		timeline.OnMouseUp(MakeMouse(xOf(3.5), clipY + 10.0f));
		Check(IsClose(timeline.GetPlayheadSeconds(), 0.5, 0.001), "dragging on the tracks doesn't move the playhead", timeline.GetPlayheadSeconds());

		timeline.OnMouseDown(MakeMouse(xOf(3.0), 50.0f));
		timeline.OnMouseMove(MakeMouse(xOf(3.5), 50.0f));
		timeline.OnMouseUp(MakeMouse(xOf(3.5), 50.0f));
		Check(IsClose(timeline.GetPlayheadSeconds(), 3.5, 0.05), "dragging in the ruler moves the playhead", timeline.GetPlayheadSeconds());

		timeline.SetPlayheadSeconds(0.5f);
		timeline.Select(0);
		timeline.OnMouseDown(MakeMouse(xOf(0.5), 270.0f));
		timeline.OnMouseMove(MakeMouse(xOf(5.5), 100.0f));
		Check(timeline.GetSelection() == std::vector<int>{ 1, 2 }, "a frame selects the clips it touches", (double)timeline.GetSelection().size());
		timeline.OnMouseUp(MakeMouse(xOf(5.5), 100.0f));
		Check(timeline.GetSelection() == std::vector<int>{ 1, 2 } && IsClose(timeline.GetPlayheadSeconds(), 0.5, 0.001), "the selection stays after the frame", (double)timeline.GetSelection().size());

		click(xOf(0.5), 270.0f);
		Check(timeline.GetSelection().empty(), "a click on an empty place clears the selection", (double)timeline.GetSelection().size());

		timeline.SelectMany({ 3 });
		timeline.OnMouseDown(MakeMouse(xOf(0.5), 270.0f));
		timeline.OnMouseMove(MakeMouse(xOf(5.5), 100.0f));
		Check(timeline.GetSelection() == std::vector<int>{ 1, 2 }, "the frame changes the selection while it's dragged", (double)timeline.GetSelection().size());
		timeline.OnCaptureLost();
		Check(timeline.GetSelection() == std::vector<int>{ 3 }, "cancelling the frame gives back the old selection", (double)timeline.GetSelection().size());
	}

	static void TestSlipping()
	{
		Scene scene;
		scene.clips = { MakeClip(1, GetVideo(), 0.0, 1.0, 3.0), MakeClip(2, GetVideo(), 3.0, 4.0, 3.0), MakeClip(3, GetVideo(), 6.0, 2.0, 3.0) };
		Scene changed = Drag(scene, TimelineTool::Slip, 2, 1.0);
		Check(IsClose(changed.clips[1].sourceStart, 3.0, 0.02) && IsClose(changed.clips[1].startSeconds, 3.0) && IsClose(changed.clips[1].durationSeconds, 3.0), "slipping shows an earlier part", changed.clips[1].sourceStart);
		changed = Drag(scene, TimelineTool::Slip, 2, -5.0);
		Check(IsClose(changed.clips[1].sourceStart, GetVideo()->info.durationSeconds - 3.0, 0.02), "slipping stops at the end of the file", changed.clips[1].sourceStart);

		changed = Drag(scene, TimelineTool::Slide, 2, 1.0);
		Check(IsClose(changed.clips[1].startSeconds, 4.0, 0.02) && IsClose(changed.clips[1].sourceStart, 4.0) && IsClose(changed.clips[0].durationSeconds, 4.0, 0.02), "sliding makes the clip before it longer", changed.clips[0].durationSeconds);
		Check(IsClose(changed.clips[2].sourceStart, 3.0, 0.02) && IsClose(changed.clips[2].GetEndSeconds(), 9.0, 0.001), "and the one behind it shorter", changed.clips[2].sourceStart);
		changed = Drag(scene, TimelineTool::Slide, 2, -2.9);
		Check(changed.clips[0].durationSeconds >= 0.099 && IsClose(changed.clips[2].sourceStart, 0.0, 0.02) && IsClose(changed.clips[2].GetEndSeconds(), 9.0, 0.001), "sliding stops when a neighbor has no more pictures", changed.clips[2].sourceStart);

		scene.clips.clear();
		scene.items = { MakeItem(10, TimelineItemKind::Text, 1.0, 2.0, 1), MakeItem(11, TimelineItemKind::Text, 3.0, 3.0, 1), MakeItem(12, TimelineItemKind::Text, 6.0, 3.0, 1) };
		changed = Drag(scene, TimelineTool::Slide, 11, 1.0);
		Check(IsClose(changed.FindItem(10)->durationSeconds, 3.0, 0.02) && IsClose(changed.FindItem(12)->startSeconds, 7.0, 0.02) && IsClose(changed.FindItem(12)->GetEndSeconds(), 9.0, 0.001), "texts slide too", changed.FindItem(12)->startSeconds);
	}

	static void TestCameras()
	{
		/* The second camera began two seconds later and stopped earlier. */
		std::shared_ptr<std::vector<CameraAngle>> cameras = std::make_shared<std::vector<CameraAngle>>();
		cameras->push_back({ GetVideo(), 0.0 });
		cameras->push_back({ GetTalk(), -1.0 });
		Scene scene;
		scene.clips = { MakeClip(1, GetVideo(), 0.0, 0.0, 10.0) };
		scene.clips[0].cameras = cameras;
		int nextId = 5;
		Scene whole = scene;
		int id = SwitchCamera(whole, 1, 1, 0.0, 5.0, nextId);
		Check(whole.clips.size() == 3 && id == whole.clips[1].id && IsClose(whole.clips[1].startSeconds, 1.0, 0.001) && IsClose(whole.clips[1].sourceStart, 0.0, 0.001) && IsClose(whole.clips[1].durationSeconds, GetTalk()->info.durationSeconds, 0.05), "a camera only where it has a picture", whole.clips[1].durationSeconds);
		Check(whole.clips[0].camera == 0 && whole.clips[2].camera == 0 && IsClose(whole.clips[2].GetEndSeconds(), 10.0, 0.001), "the other camera stays around it");

		id = SwitchCamera(scene, 1, 1, 4.0, 4.0, nextId);
		Check(scene.clips[1].id == id && IsClose(scene.clips[1].startSeconds, 4.0, 0.001) && IsClose(scene.clips[1].sourceStart, 3.0, 0.001) && scene.clips[1].asset == GetTalk(), "a cut to another camera", scene.clips[1].sourceStart);
		Check(SwitchCamera(scene, 1, 1, 0.5, 0.5, nextId) == 0, "no cut to a camera that isn't running yet");
		id = SwitchCamera(scene, id, 0, 2.0, 2.0, nextId);
		Check(id != 0 && IsClose(scene.clips[2].sourceStart, 6.0, 0.001), "and back again at the same moment", scene.clips[2].sourceStart);

		TimelineItem sound = MakeItem(20, TimelineItemKind::Sound, 0.0, 10.0, 0);
		Check(SwitchCameraSound(sound, *cameras, 1) && sound.asset == GetTalk() && IsClose(sound.startSeconds, 1.0, 0.001) && IsClose(sound.sourceStart, 0.0, 0.001), "the sound of another camera", sound.startSeconds);
	}

	static void TestChapters()
	{
		std::vector<TimelineMarker> markers = { { 12.4, 1, L"" }, { 65.0, 2, L"" } };
		std::wstring text = WriteChapters(markers, 0.0, 100.0);
		Check(text.find(L"0:00 ") == 0 && text.find(L"\n0:12 ") != std::wstring::npos && text.find(L"\n1:05 ") != std::wstring::npos, "markers as chapters");
		Check(CheckChapters(text, 100.0) == ChapterProblem::None, "good chapters");
		Check(CheckChapters(L"0:00 a\n0:05 b\n1:00 c", 100.0) == ChapterProblem::TooShort && CheckChapters(L"0:10 a\n0:25 b\n1:00 c", 100.0) == ChapterProblem::NoStart, "too short, and without a start");
		Check(CheckChapters(L"0:00 a\n0:25 b", 100.0) == ChapterProblem::TooFew && CheckChapters(L"0:00 a\nno time\n1:00 c", 100.0) == ChapterProblem::NotReadable, "too few, and a line that can't be read");
		Check(CheckChapters(L"0:00 a\n0:50 b\n0:30 c", 100.0) == ChapterProblem::NotSorted && CheckChapters(L"0:00 a\n0:50 b\n2:00 c", 100.0) == ChapterProblem::TooLate, "not in order, and behind the end");

		ReadChapters(L"0:00 Start\n0:12 - Second: part\n0:40 New one", 0.0, 100.0, markers);
		Check(markers.size() == 4 && markers[0].name == L"Start" && IsClose(markers[1].seconds, 12.4) && markers[1].name == L"Second: part" && IsClose(markers[2].seconds, 40.0) && markers[3].name.empty(), "names from the lines", (double)markers.size());
		Check(WriteChapters(markers, 0.0, 4000.0).find(L"0:00:12 Second") != std::wstring::npos, "with hours in a long video");
	}

	static void TestSpeed()
	{
		for (int curve = 0; curve < (int)SpeedCurve::Count; curve++)
		{
			ClipSettings settings;
			settings.speedCurve = (SpeedCurve)curve;
			settings.speed = 2.5f;
			ClipTimeMap map(settings, 10.0);
			double worst = 0.0;
			for (double second = 0.0; second <= 10.0; second += 0.37)
				worst = std::max(worst, std::fabs(map.ToSource(map.ToLocal(second)) - second));
			Check(worst < 0.002, "there and back through the speed curve " + std::to_string(curve), worst);
		}

		ClipSettings fast;
		fast.speed = 2.5f;
		Check(IsClose(ClipTimeMap(fast, 10.0).GetDuration(), 4.0), "ten seconds at 2.5 times the speed");
	}

	/* Music with 90 beats a minute, whose first beat isn't at the start, one missing beat and one too many. */
	static void TestMusic()
	{
		const double distance = 60.0 / 90.0;
		std::shared_ptr<std::vector<float>> beats = std::make_shared<std::vector<float>>();
		for (int i = 0; i < 60; i++)
		{
			if (i != 7)
				beats->push_back((float)(0.31 + i * distance));
		}

		Scene scene;
		scene.clips = { MakeClip(1, GetVideo(), 0.0, 0.0, 4.0), MakeClip(2, GetVideo(), 4.0, 4.0, 5.0) };
		for (EditorTimelineClip& clip : scene.clips)
			clip.look.effects = { LookEffect::BeatZoom };
		Check(FollowMusic(scene, false) == false, "without music nothing changes");
		TimelineItem song;
		song.id = 3;
		song.kind = TimelineItemKind::Sound;
		song.asset = GetVideo();
		song.startSeconds = 1.0;
		song.durationSeconds = 9.0;
		song.sourceStart = 2.0;
		song.settings.beats = beats;
		scene.items = { song };
		Check(FollowMusic(scene, false) && FollowMusic(scene, false) == false, "the effects follow the music");
		for (const EditorTimelineClip& clip : scene.clips)
		{
			/* At a beat of the song the effect begins as well. */
			double beat = 1.0 + (*beats)[12] - 2.0;
			double music = std::fmod((beat - clip.startSeconds) * clip.look.musicSpeed + clip.look.musicStart + 4.0, beatSeconds);
			Check(IsClose(clip.look.musicSpeed, 0.75, 0.002) && std::min(music, beatSeconds - music) < 0.01, "the effect is on the beat", music);
		}
		scene.clips[0].look.isOnMusic = false;
		Check(FollowMusic(scene, false) && scene.clips[0].look.musicSpeed == 1.0f, "a clip that doesn't follow");
	}

	/* Cutting a clip doesn't move what lies above it. */
	static void TestLinksOfParts()
	{
		std::shared_ptr<MediaAsset> video = std::make_shared<MediaAsset>();
		video->info.mediaType = MediaType::Video;
		video->info.durationSeconds = 10.0;
		std::shared_ptr<MediaAsset> picture = std::make_shared<MediaAsset>();
		picture->info.mediaType = MediaType::Image;
		for (const std::shared_ptr<MediaAsset>& asset : { video, picture })
		{
			Scene scene;
			scene.clips = { MakeClip(1, asset, 0.0, 0.0, 10.0) };
			for (double start : { 2.0, 6.0 })
			{
				TimelineItem item;
				item.id = (int)start * 10;
				item.startSeconds = start;
				item.durationSeconds = 1.0;
				scene.items.push_back(item);
			}
			Scene before = scene;
			EditorTimelineClip second;
			SplitClip(scene.clips[0], second, 5.0);
			second.id = 2;
			scene.clips.push_back(second);
			MoveLinkedItems(before, scene, LinkSettings());
			Check(IsClose(scene.items[0].startSeconds, 2.0) && IsClose(scene.items[1].startSeconds, 6.0), "texts stay where they are when the clip is cut", scene.items[1].startSeconds);

			/* The first part gets shorter, the text of the second one goes along. */
			before = scene;
			TrimClipEnd(scene.clips[0], 4.0);
			scene.CloseGaps();
			MoveLinkedItems(before, scene, LinkSettings());
			Check(IsClose(scene.items[0].startSeconds, 2.0) && IsClose(scene.items[1].startSeconds, 5.0), "and follow their own part afterwards", scene.items[1].startSeconds);
		}
	}

	/* A recording with 60 pictures a second that gets stuck for 42 of them after two seconds, and for 4 of them after four. */
	static void TestStutters()
	{
		const std::wstring stuck = L"loop=loop=42:size=1:start=120,setpts=N/60/TB,loop=loop=4:size=1:start=282,setpts=N/60/TB";
		std::shared_ptr<MediaAsset> game = MakeMedia(L"game.mp4", L"-f lavfi -i testsrc2=s=640x360:r=60:d=5 -vf " + stuck + L" -c:v libx264 -preset veryfast -crf 23 -pix_fmt yuv420p");
		std::atomic<bool> isCanceled{ false };
		StutterReport report;
		StutterSettings settings;
		Check(FindStutters(game->info, 0.0, game->info.durationSeconds, report, isCanceled, nullptr), "the pictures are read");
		std::vector<std::pair<double, double>> parts = report.Get(settings);
		Check(parts.size() == 1, "one stutter", (double)parts.size());
		if (parts.size() == 1)
			Check(IsClose(parts[0].first, 120.0 / 60.0, 0.006) && IsClose(parts[0].second - parts[0].first, 0.7, 0.012), "0.7 seconds at the right place", parts[0].first);
		settings.shortest = 0.05;
		Check(report.Get(settings).size() == 2, "the short one too", (double)report.Get(settings).size());
		settings.longest = 0.5;
		Check(report.Get(settings).size() == 1, "but not what stands still on purpose", (double)report.Get(settings).size());

		/* Only a part of the file, as when the clip was cut before. */
		settings = StutterSettings();
		FindStutters(game->info, 1.5, 2.0, report, isCanceled, nullptr);
		parts = report.Get(settings);
		Check(parts.size() == 1 && IsClose(parts[0].first, 120.0 / 60.0, 0.03), "the times are those of the file", parts.empty() ? 0.0 : parts[0].first);

		/* What's left has no repeated pictures any more. */
		Scene scene;
		scene.clips = { MakeClip(1, game, 0.0, 0.0, game->info.durationSeconds) };
		int nextId = 2;
		settings.shortest = 0.05;
		FindStutters(game->info, 0.0, game->info.durationSeconds, report, isCanceled, nullptr);
		RemoveParts(scene, report.Get(settings), nextId);
		scene.CloseGaps();
		Check(scene.clips.size() == 3 && IsClose(scene.GetEndSeconds(), 5.0, 0.03), "five seconds are left", scene.GetEndSeconds());
		MediaExportProject project;
		project.scene = std::make_shared<Scene>(scene);
		project.durationSeconds = scene.GetEndSeconds();
		for (const EditorTimelineClip& part : scene.clips)
		{
			MediaExportClip exported;
			exported.info = part.asset->info;
			exported.startSeconds = part.startSeconds;
			exported.durationSeconds = part.durationSeconds;
			exported.sourceStart = part.sourceStart;
			exported.sourceSeconds = part.sourceSeconds;
			project.clips.push_back(exported);
		}
		MediaExportSettings video;
		video.encoder = MediaHardwareEncoder::Software;
		video.width = 640;
		video.height = 360;
		video.frameRate = 60;
		video.outputPath = GetFolder() + L"smooth.mp4";
		MediaExportResult result;
		MediaInfo info;
		Check(ExportTimelineVideo(project, video, result) && ProbeMediaFile(video.outputPath, info), "the video without stutters");
		FindStutters(info, 0.0, info.durationSeconds, report, isCanceled, nullptr);
		settings.shortest = 0.03;
		Check(report.Get(settings).empty(), "nothing is stuck any more", (double)report.Get(settings).size());

		/* A camera in the corner that goes on. */
		std::vector<BYTE> picture((size_t)320 * 176, 90);
		StutterFinder finder(320, 176, 0.0, 30.0);
		for (int i = 0; i < 30; i++)
		{
			for (int y = 120; y < 176; y++)
				std::fill_n(&picture[(size_t)y * 320 + 240], 80, (BYTE)(i * 8));
			finder.Add(picture);
		}
		report = finder.Finish();
		settings = StutterSettings();
		Check(report.Get(settings).empty(), "a camera picture moves");
		settings.area = StutterArea::MostOfIt;
		Check(report.Get(settings).size() == 1, "unless it's left out");
	}

	static void TestEditing()
	{
		EditorTimelineClip first = MakeClip(1, GetVideo(), 0.0, 1.0, 4.0);
		EditorTimelineClip second;
		Check(SplitClip(first, second, 1.5) && IsClose(first.durationSeconds, 1.5) && IsClose(second.sourceStart, 2.5) && IsClose(second.durationSeconds, 2.5), "a clip cut in two");

		Scene scene;
		scene.clips = { MakeClip(1, GetVideo(), 0.0, 0.0, 2.0), MakeClip(2, GetVideo(), 5.0, 0.0, 2.0) };
		scene.CloseGaps();
		Check(IsClose(scene.clips[1].startSeconds, 2.0), "gaps are closed", scene.clips[1].startSeconds);

		/* The parts are taken out of everything that isn't music. */
		scene = Scene();
		scene.clips = { MakeClip(1, GetTalk(), 0.0, 0.0, 8.0) };
		TimelineItem subtitle = MakeItem(2, TimelineItemKind::Subtitle, 1.0, 3.0, 1);
		subtitle.wordTimes = { { 0.0f, 0.5f }, { 1.3f, 1.8f }, { 2.5f, 3.0f } };
		scene.items = { subtitle, MakeItem(3, TimelineItemKind::Sound, 0.0, 8.0, 0) };
		int nextId = 10;
		RemoveParts(scene, { { 0.0, 0.9 }, { 2.1, 3.4 } }, nextId);
		Check(scene.clips.size() == 2 && IsClose(scene.clips[0].startSeconds, 0.0) && IsClose(scene.clips[0].sourceStart, 0.9, 0.001) && IsClose(scene.clips[1].sourceStart, 3.4, 0.001), "parts cut out of a clip");
		const TimelineItem* rest = scene.FindItem(2);
		Check(rest != nullptr && rest->text == L"one three" && rest->wordTimes.size() == 2, "the words in the parts are gone too");
		Check(scene.FindItem(3) != nullptr && scene.FindItem(3)->durationSeconds == 8.0, "music goes on");
	}

	/* Texts stay with the clip they're above. */
	static void TestLinks()
	{
		Scene scene;
		scene.clips = { MakeClip(1, GetVideo(), 0.0, 0.0, 3.0), MakeClip(2, GetVideo(), 3.0, 0.0, 3.0), MakeClip(3, GetVideo(), 6.0, 0.0, 3.0) };
		scene.items = { MakeItem(10, TimelineItemKind::Text, 4.0, 1.0, 1), MakeItem(11, TimelineItemKind::Sound, 4.0, 1.0, -1) };
		EditorTimeline timeline;
		timeline.SetBounds(0.0f, 0.0f, 1300.0f, 300.0f);
		timeline.SetScene(scene, false);
		timeline.ChangeScene([](Scene& changed)
		{
			changed.clips.erase(changed.clips.begin());
			changed.CloseGaps();
		});
		Check(IsClose(timeline.GetScene().FindItem(10)->startSeconds, 1.0), "the text follows its clip", timeline.GetScene().FindItem(10)->startSeconds);
		Check(IsClose(timeline.GetScene().FindItem(11)->startSeconds, 4.0), "the sound stays", timeline.GetScene().FindItem(11)->startSeconds);
		timeline.ChangeScene([](Scene& changed) { changed.clips.erase(changed.clips.begin()); });
		Check(timeline.GetScene().FindItem(10) == nullptr, "the text disappears with its clip");

		timeline.SetScene(scene, false);
		timeline.SelectSide(0);
		Check(timeline.GetSelection().size() == 5, "everything is selected", (double)timeline.GetSelection().size());
		timeline.SetPlayheadSeconds(3.2f);
		timeline.SelectSide(-1);
		Check(timeline.GetSelection() == std::vector<int>{ 1 }, "everything on the left is selected");
	}
}




void QuickCut::Tests::TestTimeline()
{
	TestKeyframes();
	TestCurves();
	TestTimelineMouse();
	TestSlipping();
	TestCameras();
	TestChapters();
	TestSpeed();
	TestLinksOfParts();
	TestStutters();
	TestMusic();
	TestEditing();
	TestLinks();
}
