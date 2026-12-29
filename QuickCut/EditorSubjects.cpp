#include "Editor.h"
#include "MessageBox.h"

#include <algorithm>
#include <cmath>

#include "Language.h"






/* What the editor does with the subject of a picture: cutting it out, and keeping it visible in another format. */
bool QuickCut::EditorPage::AskForSubjectFinder(SubjectKind kind, const std::wstring& title) const
{
	int missing = GetMissingSubjectMegabytes(kind);
	if (missing == 0)
		return true;

	std::wstring question = Tr(L"The subject recognition is needed for this. It's free and is downloaded once from github.com, then it works without the internet. Your videos stay on this computer.") + L"\n\n" + Tr(L"Size: ") + std::to_wstring(missing) + Tr(L" MB") + L"\n\n" + Tr(L"Download it now?");
	return ShowMessage(window, question, title, MB_YESNO | MB_ICONQUESTION) == IDYES;
}

/* The used part of the clip becomes a new file without its background, what's below it shines through then. */
void QuickCut::EditorPage::RemoveClipBackground(SubjectKind kind)
{
	SceneVisual visual;
	int id = timeline->GetSelectedId();
	std::wstring title = Tr(L"Remove the background");
	if (timeline->GetScene().GetVisual(id, visual) == false || visual.asset == nullptr || AskForSubjectFinder(kind, title) == false)
		return;

	MediaInfo info = visual.asset->info;
	bool isVideo = info.mediaType == MediaType::Video;
	double start = visual.sourceStart;
	double seconds = visual.sourceSeconds;
	int audioTrack = visual.settings->audioTrack;
	std::wstring output = CreateMadeFile(info.path, L" (cut out)", isVideo ? L".mov" : L".png");
	std::shared_ptr<MediaAsset> before = visual.asset;
	std::shared_ptr<MediaAsset> made = std::make_shared<MediaAsset>();
	std::shared_ptr<std::wstring> error = std::make_shared<std::wstring>();
	StartFileTask(title, [=](FileTask& task)
	{
		return RemoveBackground(info, start, seconds, audioTrack, kind, output, *error, task.isCanceled, [&task](const std::wstring& text, float progress)
		{
			task.SetTitle(text);
			task.progress = progress;
		}) && ImportMediaAsset(output, *made);
	}, [=, this](bool isDone)
	{
		if (isDone)
			ReplaceAsset(id, before, made, start, seconds, true);
		else
			ShowError(error->empty() ? Tr(L"The background couldn't be cut out.") : *error, title);
	});
}

/* The clips fill the whole picture and move so their subject stays in it. It's done with the tracking, so it can be changed there. */
void QuickCut::EditorPage::ReframeClips(bool isForAll)
{
	struct Target
	{
		int id = 0;
		std::shared_ptr<MediaAsset> asset;
		double start = 0.0;
		double seconds = 0.0;
		float zoom = 1.0f;
		bool isSideways = false;
		MotionTrack track;
	};

	const Scene& scene = timeline->GetScene();
	std::shared_ptr<std::vector<Target>> targets = std::make_shared<std::vector<Target>>();
	float canvas = GetPreviewAspectRatio();
	std::vector<int> ids = timeline->GetSelection();
	if (isForAll)
	{
		ids.clear();
		for (const EditorTimelineClip& clip : scene.clips)
			ids.push_back(clip.id);
	}
	for (int id : ids)
	{
		SceneVisual visual;
		if (scene.GetVisual(id, visual) == false || visual.asset == nullptr || visual.asset->info.width <= 0)
			continue;

		float picture = (float)visual.asset->info.width / std::max(1, visual.asset->info.height);
		float zoom = std::max(picture / canvas, canvas / picture);
		if (zoom > 1.02f)
			targets->push_back({ id, visual.asset, visual.sourceStart, visual.sourceSeconds, std::min(6.0f, zoom), picture > canvas, MotionTrack() });
	}

	std::wstring title = Tr(L"Keep the subject visible");
	if (targets->empty())
	{
		ShowMessage(window, Tr(L"The clips have the shape of the video already. Choose another aspect ratio below the player first."), title, MB_OK | MB_ICONINFORMATION);
		return;
	}
	if (AskForSubjectFinder(SubjectKind::Anything, title) == false)
		return;

	std::shared_ptr<std::wstring> error = std::make_shared<std::wstring>();
	StartFileTask(title, [=](FileTask& task)
	{
		for (size_t i = 0; i < targets->size(); i++)
		{
			Target& target = (*targets)[i];
			bool isDone = FollowSubject(target.asset->info, target.start, target.seconds, target.track, *error, task.isCanceled, [&](const std::wstring& text, float progress)
			{
				task.SetTitle(text);
				task.progress = (i + progress) / targets->size();
			});
			if (isDone == false)
				return false;
		}
		return true;
	}, [=, this](bool isDone)
	{
		if (isDone == false)
		{
			ShowError(error->empty() ? Tr(L"The video couldn't be read.") : *error, title);
			return;
		}

		SaveUndoState(L"");
		timeline->ChangeScene([&targets](Scene& changed)
		{
			for (Target& target : *targets)
			{
				SceneVisual visual;
				if (changed.GetVisual(target.id, visual) == false || visual.asset != target.asset)
					continue;

				/* The picture only moves along its longer side, the other one fits exactly. */
				for (MotionSample& sample : target.track.samples)
					(target.isSideways ? sample.y : sample.x) = 0.5f;
				int index = changed.FindClip(target.id);
				ClipSettings& settings = index >= 0 ? changed.clips[(size_t)index].settings : changed.FindItem(target.id)->settings;
				if (target.asset->info.mediaType != MediaType::Video)
				{
					/* A picture stands still, so its size and place are enough. */
					float limit = (1.0f - 1.0f / target.zoom) * 0.5f;
					MotionSample subject = target.track.GetSample(target.start);
					settings.Reset(ClipProperty::ScaleX);
					settings.Reset(ClipProperty::ScaleY);
					settings.Reset(ClipProperty::PositionX);
					settings.Reset(ClipProperty::PositionY);
					settings.Set(ClipProperty::ScaleX, 0.0, target.zoom * 100.0f);
					settings.Set(ClipProperty::ScaleY, 0.0, target.zoom * 100.0f);
					settings.Set(ClipProperty::PositionX, 0.0, std::max(-limit, std::min(limit, 0.5f - subject.x)) * target.zoom * 100.0f);
					settings.Set(ClipProperty::PositionY, 0.0, std::max(-limit, std::min(limit, 0.5f - subject.y)) * target.zoom * 100.0f);
					continue;
				}
				settings.track = std::make_shared<MotionTrack>(target.track);
				settings.trackZoom = target.zoom;
				settings.isTracked = true;
			}
		});
		OnSceneEdited(true);
	});
}
