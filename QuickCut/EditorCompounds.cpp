#include "Editor.h"

#include <set>

#include <shlobj.h>






/*
	Compound clips and prepared parts. Both are videos QuickCut makes for itself: a compound clip shows another timeline of the project,
	so it can be cut and changed like any video, and a prepared part is what the player shows instead of drawing everything again.
*/
namespace QuickCut
{
	static std::wstring CreateCachePath(const wchar_t* folderName, const wchar_t* extension)
	{
		wchar_t folder[MAX_PATH] = {};
		if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, folder)))
			return L"";

		static int counter = 0;
		std::wstring path = std::wstring(folder) + L"\\QuickCut\\" + folderName + L"\\";
		SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
		SYSTEMTIME now = {};
		GetLocalTime(&now);
		wchar_t name[64] = {};
		swprintf(name, 64, L"%04d%02d%02d-%02d%02d%02d-%lu-%d", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, GetCurrentProcessId(), ++counter);
		return path + name + extension;
	}
}




/* What a compound clip is made of, null when its timeline was deleted. */
QuickCut::Scene* QuickCut::EditorPage::FindNestedScene(int id)
{
	if (id == 0)
		return nullptr;

	for (TimelineState& state : timelines)
	{
		if (state.id == id)
			return &state.scene;
	}
	return nullptr;
}

/* The settings of a video that's only made for QuickCut itself. */
QuickCut::MediaExportSettings QuickCut::EditorPage::GetCacheSettings(const Scene& scene, bool isForPlayer) const
{
	MediaExportSettings settings;
	int size = isForPlayer ? 1280 : 1920;
	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (isForPlayer == false && clip.asset != nullptr)
			size = std::max(size, std::min(3840, std::max(clip.asset->info.width, clip.asset->info.height)));
	}
	GetCanvasSize(size, size * 9 / 16, settings.width, settings.height);
	settings.frameRate = isForPlayer ? std::min(GetPlayerFrameRate(), std::max(30, GetProjectFrameRate())) : GetProjectFrameRate();
	settings.encoder = isForPlayer ? MediaHardwareEncoder::Software : hardwareEncoder;
	settings.isQuick = true;
	settings.bitrateMode = 3;
	settings.customBitRateKbps = isForPlayer ? 14000 : (int)(60000.0 * settings.width * settings.height / (1920.0 * 1080.0));
	settings.audioEnabled = isForPlayer == false;
	settings.audioCodec = MediaExportAudio::Flac;
	settings.container = MediaExportContainer::Mkv;
	return settings;
}

/* The selected clips of the main track, and everything else that's selected with them, become one clip. */
void QuickCut::EditorPage::MakeCompound()
{
	if (fileTask != nullptr)
		return;

	std::vector<int> selection = timeline->GetSelection();
	const Scene& scene = timeline->GetScene();
	double from = 1.0e9;
	double to = 0.0;
	int first = -1;
	int last = -1;
	for (int i = 0; i < (int)scene.clips.size(); i++)
	{
		if (std::find(selection.begin(), selection.end(), scene.clips[(size_t)i].id) == selection.end())
			continue;
		first = first < 0 ? i : first;
		last = i;
		from = std::min(from, scene.clips[(size_t)i].startSeconds);
		to = std::max(to, scene.clips[(size_t)i].GetEndSeconds());
	}
	if (first < 0)
	{
		ShowError(Tr(L"Select at least one clip of the main track, and with Ctrl everything that belongs to it."), Tr(L"Make a compound clip"));
		return;
	}

	/* The clips between the first and the last one belong to it too. */
	std::set<int> taken(selection.begin(), selection.end());
	for (int i = first; i <= last; i++)
		taken.insert(scene.clips[(size_t)i].id);
	Scene inner;
	for (EditorTimelineClip clip : scene.clips)
	{
		if (taken.count(clip.id) == 0)
			continue;
		clip.startSeconds -= from;
		if (inner.clips.empty())
			clip.look.transition = LookTransition::None;
		inner.clips.push_back(clip);
	}
	for (TimelineItem item : scene.items)
	{
		if (taken.count(item.id) == 0)
			continue;
		item.startSeconds -= from;
		if (item.startSeconds < 0.0)
		{
			double moved = -item.startSeconds;
			item.startSeconds = 0.0;
			item.durationSeconds -= moved;
			item.sourceStart += moved * item.settings.speed;
			item.ShiftContents(moved);
		}
		if (item.durationSeconds > 0.05)
			inner.items.push_back(item);
	}
	inner.lanes = scene.lanes;

	TimelineState state;
	state.id = nextId++;
	for (int number = 1; state.name.empty(); number++)
	{
		std::wstring name = Tr(L"Compound") + L" " + std::to_wstring(number);
		if (std::none_of(timelines.begin(), timelines.end(), [&name](const TimelineState& other) { return other.name == name; }))
			state.name = name;
	}
	state.scene = inner;

	std::shared_ptr<MediaAsset> asset = std::make_shared<MediaAsset>();
	LookTransition transition = scene.clips[(size_t)first].look.transition;
	float transitionSeconds = scene.clips[(size_t)first].look.transitionSeconds;
	StartNestedRender(inner, state.id, state.name, asset, [=, this](bool isDone)
	{
		if (isDone == false)
			return;

		SaveUndoState(L"");
		EditorTimelineClip clip;
		clip.id = nextId++;
		clip.name = state.name;
		clip.asset = asset;
		clip.startSeconds = from;
		clip.durationSeconds = clip.sourceSeconds = std::max(0.1, std::min(asset->info.durationSeconds, to - from));
		clip.look.transition = transition;
		clip.look.transitionSeconds = transitionSeconds;
		timelines.push_back(state);
		timeline->ChangeScene([&](Scene& changed)
		{
			changed.clips.erase(std::remove_if(changed.clips.begin(), changed.clips.end(), [&taken](const EditorTimelineClip& other) { return taken.count(other.id) > 0; }), changed.clips.end());
			changed.items.erase(std::remove_if(changed.items.begin(), changed.items.end(), [&taken](const TimelineItem& other) { return taken.count(other.id) > 0; }), changed.items.end());
			auto place = std::upper_bound(changed.clips.begin(), changed.clips.end(), from + 0.001, [](double time, const EditorTimelineClip& other) { return time < other.startSeconds; });
			changed.clips.insert(place, clip);
			changed.TidyLayers();
		});
		timeline->Select(clip.id);
		UpdateTimelineTabs();
		OnSceneEdited(true);
	});
}

/* Makes the video of a scene. The asset gets it at the end, all clips that use it change with it. */
void QuickCut::EditorPage::StartNestedRender(const Scene& scene, int id, const std::wstring& name, const std::shared_ptr<MediaAsset>& asset, const std::function<void(bool)>& finish)
{
	std::wstring path = CreateCachePath(L"Compounds", L".mkv");
	std::wstring key = ProjectFile::GetSceneKey(scene);
	MediaExportSettings settings = GetCacheSettings(scene, false);
	settings.outputPath = path;
	std::shared_ptr<MediaExportProject> project = std::make_shared<MediaExportProject>(CreateExportProject(scene, scene.GetEndSeconds()));
	std::shared_ptr<MediaAsset> made = std::make_shared<MediaAsset>();
	std::shared_ptr<std::wstring> error = std::make_shared<std::wstring>();
	StartFileTask(Tr(L"Making the compound clip"), [=](FileTask& task)
	{
		MediaExportResult result;
		bool isDone = ExportTimelineVideo(*project, settings, result, &task.isCanceled, [&task](float progress) { task.progress = progress; });
		*error = result.cancelled ? L"" : result.error;
		return isDone && ImportMediaAsset(path, *made, error.get());
	}, [=, this](bool isDone)
	{
		if (isDone)
		{
			std::wstring old = asset->info.path;
			std::shared_ptr<MediaFilmstrip> none;
			asset->info = made->info;
			asset->info.fileName = name;
			asset->thumbnail = made->thumbnail;
			asset->waveform = made->waveform;
			asset->filmstrip = none;
			asset->proxy = nullptr;
			asset->nestedTimeline = id;
			asset->nestedKey = key;
			PrepareAsset(asset);
			if (old.empty() == false && old != path && old.find(L"\\QuickCut\\Compounds\\") != std::wstring::npos)
				DeleteFileW(old.c_str());
		}
		else
		{
			DeleteFileW(path.c_str());
			if (error->empty() == false)
				ShowError(*error, Tr(L"Make a compound clip"));
		}
		finish(isDone);
	});
}

/* After another timeline was opened: compound clips whose timeline has changed are made again, those inside of others first. */
void QuickCut::EditorPage::UpdateCompounds()
{
	if (fileTask != nullptr || isBuilt == false)
		return;

	std::map<int, std::shared_ptr<MediaAsset>> compounds;
	auto look = [&compounds](const Scene& scene)
	{
		for (const EditorTimelineClip& clip : scene.clips)
		{
			if (clip.asset != nullptr && clip.asset->nestedTimeline != 0)
				compounds[clip.asset->nestedTimeline] = clip.asset;
		}
		for (const TimelineItem& item : scene.items)
		{
			if (item.asset != nullptr && item.asset->nestedTimeline != 0)
				compounds[item.asset->nestedTimeline] = item.asset;
		}
	};
	for (int i = 0; i < (int)timelines.size(); i++)
		look(i == activeTimeline ? timeline->GetScene() : timelines[(size_t)i].scene);

	int open = timelines.empty() ? 0 : timelines[(size_t)activeTimeline].id;
	for (const std::pair<const int, std::shared_ptr<MediaAsset>>& compound : compounds)
	{
		const Scene* scene = FindNestedScene(compound.first);
		if (scene == nullptr || compound.first == open || scene->GetEndSeconds() < 0.05 || ProjectFile::GetSceneKey(*scene) == compound.second->nestedKey)
			continue;

		/* One that's made of others waits for them. */
		bool isWaiting = false;
		for (const EditorTimelineClip& clip : scene->clips)
		{
			const Scene* inner = clip.asset != nullptr ? FindNestedScene(clip.asset->nestedTimeline) : nullptr;
			isWaiting = isWaiting || (inner != nullptr && ProjectFile::GetSceneKey(*inner) != clip.asset->nestedKey && clip.asset->nestedTimeline != open);
		}
		if (isWaiting)
			continue;

		std::shared_ptr<MediaAsset> asset = compound.second;
		double before = asset->info.durationSeconds;
		std::wstring name;
		for (const TimelineState& state : timelines)
			name = state.id == compound.first ? state.name : name;
		StartNestedRender(*scene, compound.first, name, asset, [this, asset, before](bool isDone)
		{
			if (isDone == false)
				return;

			/* A clip that showed all of it goes on doing that, others can't be longer than the file. */
			auto fit = [&](Scene& changed)
			{
				double length = asset->info.durationSeconds;
				for (EditorTimelineClip& clip : changed.clips)
				{
					if (clip.asset != asset)
						continue;
					bool isWhole = clip.sourceStart < 0.05 && std::fabs(clip.sourceSeconds - before) < 0.1;
					clip.sourceStart = std::min(clip.sourceStart, std::max(0.0, length - 0.1));
					clip.sourceSeconds = isWhole ? length : std::min(clip.sourceSeconds, length - clip.sourceStart);
					clip.durationSeconds = ClipTimeMap(clip.settings, clip.sourceSeconds).GetDuration();
				}
				if (timeline->IsMagnetOn())
					changed.CloseGaps();
				else
					changed.PushClips();
			};
			for (int i = 0; i < (int)timelines.size(); i++)
			{
				if (i != activeTimeline)
					fit(timelines[(size_t)i].scene);
			}
			timeline->ChangeScene(fit);
			frameLoader.Forget();
			OnSceneEdited(true);
			UpdateCompounds();
		});
		return;
	}
}

/* Whether everything a video needs is up to date. */
bool QuickCut::EditorPage::AreCompoundsReady()
{
	for (const EditorTimelineClip& clip : timeline->GetScene().clips)
	{
		const Scene* scene = clip.asset != nullptr ? FindNestedScene(clip.asset->nestedTimeline) : nullptr;
		if (scene != nullptr && ProjectFile::GetSceneKey(*scene) != clip.asset->nestedKey)
			return false;
	}
	return true;
}

void QuickCut::EditorPage::OpenCompound()
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	std::shared_ptr<MediaAsset> asset = clip != nullptr ? clip->asset : item != nullptr ? item->asset : nullptr;
	if (asset == nullptr || asset->nestedTimeline == 0)
		return;

	for (int i = 0; i < (int)timelines.size(); i++)
	{
		if (timelines[(size_t)i].id != asset->nestedTimeline || i == activeTimeline)
			continue;
		StoreTimeline();
		OpenTimeline(i);
		return;
	}
	ShowError(Tr(L"The timeline of this compound clip was deleted. It can still be used like a video."), Tr(L"Open the compound clip"));
}

/* Puts back what it's made of, as far as the clip shows it. */
void QuickCut::EditorPage::BreakCompound()
{
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const Scene* nested = clip != nullptr && clip->asset != nullptr ? FindNestedScene(clip->asset->nestedTimeline) : nullptr;
	if (nested == nullptr)
		return;
	if (clip->settings.ChangesTime())
	{
		ShowError(Tr(L"First set the speed of the compound clip back to 1x."), Tr(L"Take the compound clip apart"));
		return;
	}

	Scene inner = CutScene(*nested, clip->sourceStart, clip->sourceStart + clip->sourceSeconds);
	int id = clip->id;
	double start = clip->startSeconds;
	ClipLook look = clip->look;
	SaveUndoState(L"");
	std::vector<int> added;
	std::map<int, int> groups;
	timeline->ChangeScene([&](Scene& scene)
	{
		int index = scene.FindClip(id);
		scene.clips.erase(scene.clips.begin() + index);
		for (EditorTimelineClip other : inner.clips)
		{
			other.id = nextId++;
			other.startSeconds += start;
			if (added.empty())
			{
				other.look.transition = look.transition;
				other.look.transitionSeconds = look.transitionSeconds;
			}
			added.push_back(other.id);
			scene.clips.insert(scene.clips.begin() + index++, other);
		}
		for (TimelineItem other : inner.items)
		{
			other.id = nextId++;
			other.startSeconds += start;
			other.layer = scene.FindFreeLayer(other, other.layer);
			added.push_back(other.id);
			scene.items.push_back(other);
		}
		scene.TidyLayers();
	});
	timeline->SelectMany(added);
	OnSceneEdited(true);
}




/* Draws the range, or everything, once and keeps it, so the player only has to show it. */
void QuickCut::EditorPage::PreparePreview()
{
	if (fileTask != nullptr)
		return;

	double from = 0.0;
	double to = 0.0;
	if (timeline->GetRange(from, to) == false)
	{
		from = 0.0;
		to = timeline->GetScene().GetEndSeconds();
	}
	if (to - from < 0.2)
		return;

	if (isPlaying)
		StopPlayback(true);
	Scene scene = CutScene(timeline->GetScene(), from, to);
	std::shared_ptr<PreparedPart> part = std::make_shared<PreparedPart>();
	part->from = from;
	part->to = to;
	part->key = ProjectFile::GetSceneKey(scene);
	part->path = CreateCachePath(L"Preview", L".mkv");
	MediaExportSettings settings = GetCacheSettings(scene, true);
	settings.outputPath = part->path;
	std::shared_ptr<MediaExportProject> project = std::make_shared<MediaExportProject>(CreateExportProject(scene, to - from));
	StartFileTask(Tr(L"Preparing the preview"), [=](FileTask& task)
	{
		MediaExportResult result;
		return ExportTimelineVideo(*project, settings, result, &task.isCanceled, [&task](float progress) { task.progress = progress; }) && ProbeMediaFile(part->path, part->info);
	}, [=, this](bool isDone)
	{
		if (isDone == false)
		{
			DeleteFileW(part->path.c_str());
			return;
		}

		/* It takes the place of what lies below it. */
		for (const std::shared_ptr<PreparedPart>& other : preparedParts)
		{
			if (other->from >= part->to || other->to <= part->from)
				continue;
			if (preparedPlaying == other.get())
			{
				preparedStream.Stop();
				preparedPlaying = nullptr;
			}
			DeleteFileW(other->path.c_str());
		}
		preparedParts.erase(std::remove_if(preparedParts.begin(), preparedParts.end(), [&part](const std::shared_ptr<PreparedPart>& other) { return other->from < part->to && other->to > part->from; }), preparedParts.end());
		preparedParts.push_back(part);
		UpdatePreparedParts();
	});
}

/* A part can be used as long as nothing in it has changed, also after a change was undone. */
void QuickCut::EditorPage::UpdatePreparedParts()
{
	std::vector<std::pair<double, double>> shown;
	for (const std::shared_ptr<PreparedPart>& part : preparedParts)
	{
		part->isValid = ProjectFile::GetSceneKey(CutScene(timeline->GetScene(), part->from, part->to)) == part->key;
		if (part->isValid)
			shown.push_back({ part->from, part->to });
	}
	timeline->SetPreparedParts(shown);
}

const QuickCut::EditorPage::PreparedPart* QuickCut::EditorPage::FindPreparedPart(double seconds) const
{
	for (const std::shared_ptr<PreparedPart>& part : preparedParts)
	{
		if (part->isValid && seconds >= part->from && seconds < part->to - 0.02)
			return part.get();
	}
	return nullptr;
}

void QuickCut::EditorPage::ForgetPreparedParts()
{
	preparedStream.Stop();
	preparedPlaying = nullptr;
	for (const std::shared_ptr<PreparedPart>& part : preparedParts)
		DeleteFileW(part->path.c_str());
	preparedParts.clear();
	if (timeline != nullptr)
		timeline->SetPreparedParts({});
}
