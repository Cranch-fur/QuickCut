#include "Tests.h"

#include "ProjectFile.h"
#include "EditorParts.h"
#include "Templates.h"

using namespace LightWinUI3;






void QuickCut::Tests::TestProjects()
{
	ProjectData project;
	project.name = L"Test";
	project.timelineName = L"Main = [1]";
	project.timelineId = 5;
	project.scene.clips = { MakeClip(1, GetVideo(), 0.0, 1.0, 3.0), MakeClip(2, GetTalk(), 3.0, 0.0, 2.0) };
	EditorTimelineClip& clip = project.scene.clips[1];
	clip.group = 7;
	clip.look.effects = { LookEffect::Blur, LookEffect::Dream };
	clip.look.effectStrengths[(int)LookEffect::Blur] = 0.25f;
	clip.settings.isDucked = true;
	clip.settings.Set(ClipProperty::Rotation, 0.0, 12.0f);
	clip.settings.keyframes.Set((int)ClipProperty::Opacity, 1.0, 30.0f);

	clip.settings.keyframes.Set((int)ClipProperty::Opacity, 1.5, 90.0f);
	clip.settings.keyframes.SetEasing((int)ClipProperty::Opacity, 1.0, KeyframeEasing::Custom, { 0.2f, -0.3f, 0.6f, 1.4f });
	clip.settings.equalizer[2] = -4.5f;
	clip.settings.mask.shape = MaskShape::Brush;
	std::shared_ptr<std::vector<BrushStroke>> strokes = std::make_shared<std::vector<BrushStroke>>();
	strokes->push_back({ false, 0.2f, { { 0.25f, 0.5f }, { 0.75f, 0.5f } } });
	strokes->push_back({ true, 0.05f, { { -0.1f, 1.2f } } });
	clip.settings.mask.strokes = strokes;
	std::shared_ptr<std::vector<CameraAngle>> cameras = std::make_shared<std::vector<CameraAngle>>();
	cameras->push_back({ GetVideo(), 0.0 });
	cameras->push_back({ GetTalk(), -1.25 });
	clip.cameras = cameras;
	clip.camera = 1;

	TimelineItem layer;
	layer.id = 3;
	layer.kind = TimelineItemKind::Adjustment;
	layer.settings.mask.shape = MaskShape::Circle;
	layer.durationSeconds = 2.0;
	layer.layer = 1;
	TimelineItem subtitle;
	subtitle.id = 4;
	subtitle.kind = TimelineItemKind::Subtitle;
	subtitle.text = L"\u041f\u0440\u0438\u0432\u0435\u0442 = [x]\nsecond line";
	subtitle.wordTimes = { { 0.0f, 0.5f }, { 0.5f, 1.0f } };
	subtitle.layer = 2;
	project.scene.items = { layer, subtitle };
	project.scene.markers.push_back({ 5.25, 3, L"Chapter = [2]" });
	Scene other = project.scene;
	other.lanes[2].isLocked = true;
	project.otherTimelines.push_back({ L"Other", 1.5, other, 9 });

	std::wstring path = GetFolder() + L"test.qcproj";
	ProjectData loaded;
	Check(ProjectFile::Save(path, project) && ProjectFile::Load(path, loaded), "saved and loaded");
	Check(loaded.timelineName == project.timelineName && loaded.timelineId == 5 && loaded.missingFiles.empty(), "names, and no missing files", (double)loaded.missingFiles.size());
	Check(loaded.scene.clips.size() == 2 && loaded.scene.items.size() == 2 && loaded.scene.markers.size() == 1 && loaded.otherTimelines.size() == 1, "everything is there");
	if (loaded.scene.clips.size() != 2 || loaded.scene.items.size() != 2 || loaded.otherTimelines.size() != 1)
		return;

	const EditorTimelineClip& same = loaded.scene.clips[1];
	Check(same.group == 7 && same.look.effects.size() == 2 && IsClose(same.look.effectStrengths[(int)LookEffect::Blur], 0.25), "group and effects");
	Check(same.settings.isDucked && IsClose(same.settings.Get(ClipProperty::Rotation, 0.0), 12.0) && IsClose(same.settings.Get(ClipProperty::Opacity, 1.0), 30.0), "settings and keyframes");
	const Keyframe* keyframe = same.settings.keyframes.FindKeyframe((int)ClipProperty::Opacity, 1.0);
	Check(keyframe != nullptr && keyframe->easing == KeyframeEasing::Custom && IsClose(keyframe->curve.y1, -0.3, 0.001) && IsClose(keyframe->curve.y2, 1.4, 0.001), "an own curve");
	Check(IsClose(same.settings.equalizer[2], -4.5) && same.settings.equalizer[3] == 0.0f && loaded.scene.markers[0].name == L"Chapter = [2]", "equalizer and the name of a marker");
	const BrushStrokes& painted = same.settings.mask.strokes;
	Check(painted != nullptr && painted->size() == 2 && (*painted)[0].points.size() == 2 && (*painted)[1].isErasing && IsClose((*painted)[1].points[0].first, -0.1, 0.001), "a painted mask");
	Check(same.cameras != nullptr && same.camera == 1 && same.cameras->size() == 2 && IsClose((*same.cameras)[1].fileStart, -1.25) && (*same.cameras)[1].asset == same.asset, "cameras");
	Check(loaded.scene.items[0].kind == TimelineItemKind::Adjustment && loaded.scene.items[0].settings.mask.shape == MaskShape::Circle, "adjustment layer");
	Check(loaded.scene.items[1].text == subtitle.text && loaded.scene.items[1].wordTimes.size() == 2, "text with special letters");
	Check(loaded.otherTimelines[0].scene.GetLane(2).isLocked && loaded.scene.GetLane(2).isLocked == false, "locked tracks");
	Check(loaded.otherTimelines[0].scene.clips[0].asset == loaded.scene.clips[0].asset, "a file that's used twice is opened once");
	Check(ProjectFile::GetSceneKey(loaded.scene) == ProjectFile::GetSceneKey(project.scene), "nothing changed on the way");


	/* A short video in the first place pulls the text above the second one along. */
	ProjectData filled;
	filled.scene.clips = { MakeClip(1, GetVideo(), 0.0, 0.0, 9.0), MakeClip(2, GetVideo(), 9.0, 0.0, 4.0) };
	filled.scene.clips[0].settings.isPlaceholder = true;
	filled.scene.clips[1].settings.isPlaceholder = true;
	TimelineItem title;
	title.id = 3;
	title.kind = TimelineItemKind::Text;
	title.text = L"Title";
	title.startSeconds = 10.0;
	title.durationSeconds = 1.0;
	title.layer = 1;
	filled.scene.items = { title };
	Check(FillPlaceholders(filled, { GetTalk() }) == 1 && filled.scene.clips[0].asset == GetTalk() && filled.scene.clips[0].settings.isPlaceholder == false && filled.scene.clips[1].settings.isPlaceholder, "a place in a template is filled");
	double length = GetTalk()->info.durationSeconds;
	Check(IsClose(filled.scene.clips[1].startSeconds, length, 0.01) && IsClose(filled.scene.items[0].startSeconds, length + 1.0, 0.01), "everything behind it follows", filled.scene.items[0].startSeconds);

	/* The key of the preview cache leaves sound out, so changing a volume, a fade or a sound track doesn't redraw a picture. */
	const Scene& visual = project.scene;
	std::wstring visualKey = ProjectFile::GetVisualSceneKey(visual);
	Scene sound = visual;
	sound.clips[0].settings.Set(ClipProperty::Volume, 0.0, -12.0f);
	sound.clips[0].settings.fadeInSeconds = 1.5f;
	sound.clips[0].settings.fadeOutSeconds = 0.5f;
	sound.clips[0].settings.audioTrack = 1;
	sound.clips[0].settings.isDucked = true;
	sound.clips[0].settings.isNoiseReduced = true;
	sound.clips[0].settings.equalizer[3] = 6.0f;
	sound.clips[0].settings.keyframes.Set((int)ClipProperty::Volume, 0.5, -6.0f);
	sound.clips[1].look.isOnMusic = false;
	sound.lanes[1].isMuted = true;
	sound.lanes[2].isLocked = true;
	TimelineItem soundItem;
	soundItem.id = 99;
	soundItem.kind = TimelineItemKind::Sound;
	soundItem.startSeconds = 0.0;
	soundItem.durationSeconds = 5.0;
	soundItem.settings.Set(ClipProperty::Volume, 0.0, -10.0f);
	sound.items.push_back(soundItem);
	Check(ProjectFile::GetVisualSceneKey(sound) == visualKey, "sound doesn't change the picture key");

	Scene effect = visual;
	effect.clips[1].look.effects.push_back(LookEffect::Glow);
	Check(ProjectFile::GetVisualSceneKey(effect) != visualKey, "an effect changes the picture key");
	Scene hiddenUsed = visual;
	hiddenUsed.lanes[1].isHidden = true;
	Check(ProjectFile::GetVisualSceneKey(hiddenUsed) != visualKey, "hiding a used lane changes the picture key");
	Scene hiddenEmpty = visual;
	hiddenEmpty.lanes[9].isHidden = true;
	Check(ProjectFile::GetVisualSceneKey(hiddenEmpty) == visualKey, "hiding an empty lane keeps the picture key");

	/* The player's stage: the picture is fitted at zoom 1, zoomed around the pointer and kept inside its limits. */
	const float wide = 16.0f / 9.0f;
	Rect fitted = EditorParts::GetPreviewCanvasRect(400.0f, 400.0f, wide, 1.0f, 0.0f, 0.0f);
	Check(IsClose(fitted.x, 0.0) && IsClose(fitted.y, 87.5) && IsClose(fitted.width, 400.0) && IsClose(fitted.height, 225.0), "the picture is fitted into the player", fitted.y);
	Rect shrunk = EditorParts::GetPreviewCanvasRect(400.0f, 400.0f, wide, 0.5f, 0.0f, 0.0f);
	Check(IsClose(shrunk.x, 100.0) && IsClose(shrunk.y, 143.75) && IsClose(shrunk.width, 200.0) && IsClose(shrunk.height, 112.5), "zoomed out it stays in the middle", shrunk.x);
	Rect doubled = EditorParts::GetPreviewCanvasRect(400.0f, 400.0f, wide, 2.0f, 0.0f, 0.0f);
	Check(IsClose(doubled.x, -200.0) && IsClose(doubled.y, -25.0) && IsClose(doubled.width, 800.0) && IsClose(doubled.height, 450.0), "zoomed in it covers the player", doubled.x);
	float panX = 1000.0f;
	float panY = 1000.0f;
	EditorParts::ClampPreviewPan(400.0f, 400.0f, wide, 2.0f, panX, panY);
	Check(IsClose(panX, 200.0) && IsClose(panY, 25.0), "the picture can't be moved out of the player", panX);
	panX = 100.0f;
	panY = 100.0f;
	EditorParts::ClampPreviewPan(400.0f, 400.0f, wide, 1.0f, panX, panY);
	Check(IsClose(panX, 0.0) && IsClose(panY, 0.0), "a picture that fits is centered", panY);
	Rect visible = EditorParts::GetPreviewVisiblePart(400.0f, 400.0f, wide, 2.0f, 0.0f, 0.0f);
	Check(IsClose(visible.x, 0.25) && IsClose(visible.width, 0.5) && IsClose(visible.y, 25.0 / 450.0, 0.0001) && IsClose(visible.height, 400.0 / 450.0, 0.0001), "the map shows the visible part", visible.width);
	Rect whole = EditorParts::GetPreviewVisiblePart(400.0f, 400.0f, wide, 1.0f, 0.0f, 0.0f);
	Check(IsClose(whole.x, 0.0) && IsClose(whole.y, 0.0) && IsClose(whole.width, 1.0) && IsClose(whole.height, 1.0), "nothing is cut off at zoom 1", whole.width);
	panX = 0.0f;
	panY = 0.0f;
	EditorParts::ZoomPreviewAround(400.0f, 400.0f, wide, 1.0f, 0.0f, 0.0f, 2.0f, Point(100.0f, 200.0f), panX, panY);
	Check(IsClose(panX, 100.0) && IsClose(panY, 0.0), "the point under the wheel stays in place", panX);
	Rect zoomedVisible = EditorParts::GetPreviewVisiblePart(400.0f, 400.0f, wide, 2.0f, panX, panY);
	Check(IsClose(zoomedVisible.x, 0.125) && IsClose(zoomedVisible.width, 0.5), "the map follows the wheel", zoomedVisible.x);

	/* An export whose file is there already takes the next free number instead of asking or replacing it. */
	auto touch = [](const std::wstring& file)
	{
		HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (handle != INVALID_HANDLE_VALUE)
			CloseHandle(handle);
	};
	EditorExportRequest exportRequest;
	exportRequest.directory = GetFolder();
	exportRequest.name = L"unique-test";
	exportRequest.videoEnabled = true;
	exportRequest.audioEnabled = true;
	exportRequest.formatIndex = 0;
	Check(EditorParts::FindAvailableExportName(exportRequest) == L"unique-test", "a free export name stays as it is");
	touch(GetFolder() + L"unique-test.mp4");
	Check(EditorParts::FindAvailableExportName(exportRequest) == L"unique-test (2)", "an existing video gets (2)");
	touch(GetFolder() + L"unique-test (2).mp4");
	Check(EditorParts::FindAvailableExportName(exportRequest) == L"unique-test (3)", "the next existing one gets (3)");
	exportRequest.name = L"unique-sub";
	exportRequest.subtitlesIndex = 2;
	touch(GetFolder() + L"unique-sub.srt");
	Check(EditorParts::FindAvailableExportName(exportRequest) == L"unique-sub (2)", "a subtitle file with the name counts too");
	exportRequest.name = L"unique-queued";
	Check(EditorParts::FindAvailableExportName(exportRequest, { GetFolder() + L"UNIQUE-QUEUED.mp4" }) == L"unique-queued (2)", "a queued export keeps its name free");
}
