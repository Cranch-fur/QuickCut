#include "Editor.h"
#include "MessageBox.h"

#include "Settings.h"
#include "SoundAnalysis.h"






/*
	What QuickCut finds out by listening: the pauses that can be cut out and the beats of the music.
*/
std::vector<std::pair<double, double>> QuickCut::EditorPage::FindPauses(bool isWaiting) const
{
	const Scene& scene = timeline->GetScene();
	std::vector<std::pair<double, double>> parts;
	bool isSelected = timeline->GetSelectedClip() != nullptr;
	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (clip.HasSound() == false || clip.settings.isDisabled || (isSelected && timeline->IsSelected(clip.id) == false))
			continue;

		std::shared_ptr<const std::vector<float>> peaks = GetSoundPeaks(*clip.asset, clip.settings.audioTrack, isWaiting);
		if (peaks == nullptr)
			continue;

		ClipTimeMap map(clip.settings, clip.sourceSeconds);
		for (const std::pair<double, double>& quiet : FindQuietParts(*peaks, clip.asset->info.durationSeconds, clip.sourceStart, clip.sourceStart + clip.sourceSeconds, quietSettings))
		{
			double from = clip.startSeconds + map.ToLocal(quiet.first - clip.sourceStart);
			double to = clip.startSeconds + map.ToLocal(quiet.second - clip.sourceStart);
			if (parts.empty() == false && from - parts.back().second < 0.06)
				parts.back().second = to;
			else
				parts.push_back({ from, to });
		}
	}
	return parts;
}

/* The pauses are red on the timeline while the window is open, so everybody sees what's going to happen. */
void QuickCut::EditorPage::ShowPausePopup(Point point)
{
	if (fileTask != nullptr || timeline->GetScene().clips.empty())
		return;

	if (isPlaying)
		StopPlayback(true);
	quietSettings.threshold = (float)Settings::GetNumber(L"pauseThreshold", (int)quietSettings.threshold);
	quietSettings.shortestQuiet = Settings::GetNumber(L"pauseMilliseconds", 500) / 1000.0;
	quietSettings.margin = Settings::GetNumber(L"pauseMargin", 120) / 1000.0;
	OpenToolPopup(point, [this](EditorToolPopup& popup)
	{
		std::vector<std::pair<double, double>> parts = FindPauses(true);
		timeline->SetMarkedParts(parts);
		double sum = 0.0;
		for (const std::pair<double, double>& part : parts)
			sum += part.second - part.first;

		std::vector<PropertyRow> rows;
		auto addSlider = [&](const std::wstring& name, float value, float minimum, float maximum, float fallback, int places, const std::wstring& unit, const std::function<void(float)>& apply)
		{
			PropertyRow row;
			row.name = name;
			PropertyNumber number;
			number.value = value;
			number.minimum = minimum;
			number.maximum = maximum;
			number.defaultValue = fallback;
			number.step = places > 0 ? 0.05f : 1.0f;
			number.decimalPlaces = places;
			number.unit = unit;
			number.onChanged = [&popup, apply](float changed)
			{
				apply(changed);
				popup.Refresh();
			};
			row.numbers.push_back(number);
			rows.push_back(row);
		};
		addSlider(Tr(L"Quiet is below"), quietSettings.threshold, -60.0f, -10.0f, -34.0f, 0, L" dB", [this](float value)
		{
			quietSettings.threshold = value;
			Settings::SetNumber(L"pauseThreshold", (int)value);
		});
		addSlider(Tr(L"Shortest pause"), (float)quietSettings.shortestQuiet, 0.2f, 3.0f, 0.5f, 2, Tr(L" s"), [this](float value)
		{
			quietSettings.shortestQuiet = value;
			Settings::SetNumber(L"pauseMilliseconds", (int)std::lround(value * 1000.0f));
		});
		addSlider(Tr(L"Leave at each side"), (float)quietSettings.margin, 0.0f, 0.5f, 0.12f, 2, Tr(L" s"), [this](float value)
		{
			quietSettings.margin = value;
			Settings::SetNumber(L"pauseMargin", (int)std::lround(value * 1000.0f));
		});

		PropertyRow note;
		note.kind = PropertyRowKind::Note;
		wchar_t text[160] = {};
		swprintf(text, 160, Tr(L"Pauses: %d, together %.1f s. Music on other tracks isn't cut.").c_str(), (int)parts.size(), sum);
		note.hint = text;
		rows.push_back(note);

		PropertyRow start;
		start.kind = PropertyRowKind::Command;
		start.name = Tr(L"Cut the pauses out");
		start.isEnabled = parts.empty() == false;
		start.onChosen = [this, &popup, parts](int)
		{
			RemoveTimeParts(parts);
			if (window != nullptr)
				window->ClosePopup(&popup);
		};
		rows.push_back(start);
		return rows;
	}, [this, page = std::weak_ptr<int>(lifetime)]()
	{
		if (page.expired() == false)
			timeline->SetMarkedParts({});
	}, true);
}

/* Everything behind a part that's taken out moves to the left. */
void QuickCut::EditorPage::RemoveTimeParts(const std::vector<std::pair<double, double>>& parts)
{
	if (parts.empty())
		return;

	double playhead = timeline->GetPlayheadSeconds();
	double removed = 0.0;
	for (const std::pair<double, double>& part : parts)
		removed += std::max(0.0, std::min(part.second, playhead) - part.first);
	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		RemoveParts(scene, parts, nextId);
		if (timeline->IsMagnetOn())
			scene.CloseGaps();
	});
	timeline->Select(0);
	timeline->SetPlayheadSeconds(std::max(0.0, playhead - removed));
	OnSceneEdited(true);
}




/* The beats of the selected sound, for the snapping. A second time takes them away. */
void QuickCut::EditorPage::ToggleBeats()
{
	ClipSettings settings;
	ClipContext context;
	if (GetSelectedSettings(settings, context) == false || context.hasSound == false)
		return;

	auto apply = [this](const std::wstring& path, const std::shared_ptr<const std::vector<float>>& beats)
	{
		timeline->ChangeScene([&](Scene& scene)
		{
			for (EditorTimelineClip& clip : scene.clips)
			{
				if (clip.asset != nullptr && clip.asset->info.path == path)
					clip.settings.beats = beats;
			}
			for (TimelineItem& item : scene.items)
			{
				if (item.asset != nullptr && item.asset->info.path == path)
					item.settings.beats = beats;
			}
		});
		OnSceneEdited(false);
	};
	const EditorTimelineClip* clip = timeline->GetSelectedClip();
	const TimelineItem* item = timeline->GetSelectedItem();
	MediaInfo info = clip != nullptr ? clip->asset->info : item->asset->info;
	if (settings.beats != nullptr)
	{
		SaveUndoState(L"");
		apply(info.path, nullptr);
		return;
	}

	std::shared_ptr<std::vector<float>> beats = std::make_shared<std::vector<float>>();
	StartFileTask(Tr(L"Looking for the beats"), [=](FileTask& task)
	{
		*beats = QuickCut::FindBeats(info, task.isCanceled);
		return true;
	}, [=, this](bool)
	{
		if (beats->size() < 4)
		{
			ShowError(Tr(L"This sound has no clear rhythm."), Tr(L"Find the beats"));
			return;
		}
		SaveUndoState(L"");
		apply(info.path, beats);
	});
}




/* Recordings of the same moment by several cameras or microphones: the others are moved until they sound the same at the same time. */
void QuickCut::EditorPage::SynchronizeSelection()
{
	struct Recording : SoundRecording
	{
		int id = 0;
		double start = 0.0;
		double sourceStart = 0.0;
	};
	std::shared_ptr<std::vector<Recording>> recordings = std::make_shared<std::vector<Recording>>();
	const Scene& scene = timeline->GetScene();
	bool isSpeedChanged = false;
	for (int id : timeline->GetSelection())
	{
		int index = scene.FindClip(id);
		const TimelineItem* item = scene.FindItem(id);
		const EditorTimelineClip* clip = index >= 0 ? &scene.clips[(size_t)index] : nullptr;
		if ((clip != nullptr && clip->HasSound() == false) || (clip == nullptr && (item == nullptr || item->HasSound() == false)))
			continue;

		const ClipSettings& settings = clip != nullptr ? clip->settings : item->settings;
		isSpeedChanged = isSpeedChanged || settings.ChangesTime();
		Recording recording;
		recording.id = id;
		recording.start = clip != nullptr ? clip->startSeconds : item->startSeconds;
		recording.sourceStart = clip != nullptr ? clip->sourceStart : item->sourceStart;
		recording.asset = clip != nullptr ? clip->asset : item->asset;
		recording.audioTrack = settings.audioTrack;
		recordings->push_back(recording);
	}
	if (recordings->size() < 2 || isSpeedChanged)
	{
		ShowError(isSpeedChanged ? Tr(L"Clips with another speed can't be synchronized.") : Tr(L"Select at least two clips with sound, with Ctrl."), Tr(L"Synchronize by sound"));
		return;
	}

	/* The one of the main track stays where it is, the others follow it. */
	std::stable_sort(recordings->begin(), recordings->end(), [&scene](const Recording& a, const Recording& b) { return scene.FindClip(a.id) >= 0 && scene.FindClip(b.id) < 0; });
	StartFileTask(Tr(L"Comparing the sounds"), [recordings](FileTask& task)
	{
		for (size_t i = 1; i < recordings->size() && task.isCanceled == false; i++)
		{
			CompareRecording(recordings->front(), (*recordings)[i]);
			task.progress = (float)(i + 1) / recordings->size();
		}
		return true;
	}, [this, recordings](bool isDone)
	{
		if (isDone == false)
			return;

		const Recording& first = recordings->front();
		int failed = 0;
		SaveUndoState(L"");
		timeline->ChangeScene([&](Scene& changed)
		{
			for (size_t i = 1; i < recordings->size(); i++)
			{
				const Recording& other = (*recordings)[i];
				if (other.confidence < soundConfidence)
				{
					failed++;
					continue;
				}

				/* A second clip of the main track goes onto a layer of its own above it. */
				int index = changed.FindClip(other.id);
				if (index >= 0)
				{
					TimelineItem item = ToItem(changed.clips[(size_t)index]);
					changed.clips.erase(changed.clips.begin() + index);
					item.layer = 1;
					item.layer = changed.FindFreeLayer(item, item.layer);
					changed.items.push_back(item);
				}
				TimelineItem* item = changed.FindItem(other.id);
				if (item == nullptr)
					continue;

				double start = first.start - first.sourceStart + item->sourceStart - other.offset;
				if (start < 0.0)
				{
					double cut = std::min(-start, item->durationSeconds - 0.1);
					item->sourceStart += cut;
					item->durationSeconds -= cut;
					item->ShiftContents(cut);
					start = 0.0;
				}
				item->startSeconds = start;
				item->layer = changed.FindFreeLayer(*item, item->layer);
			}
			changed.TidyLayers();
		});
		OnSceneEdited(true);
		if (failed > 0)
			ShowError(Tr(L"Some of the recordings don't sound alike, they stay where they are."), Tr(L"Synchronize by sound"));
	});
}

/*
	Makes all sound clips of the timeline equally loud by changing their volume.
	Every clip is measured as it sounds now, then all get the same loudness as the middle one.
	Unlike Normalize loudness, what's inside a clip stays as it is: quiet and loud passages of one recording keep their difference.
*/
void QuickCut::EditorPage::LevelSoundVolume(float offsetDb)
{
	if (timeline == nullptr)
		return;

	struct LevelClip
	{
		int id = 0;
		std::shared_ptr<MediaAsset> asset;
		ClipSettings settings;
		double sourceStart = 0.0;
		double sourceSeconds = 0.0;
		double durationSeconds = 0.0;
		double loudness = 0.0;
		bool isMeasured = false;
	};

	std::shared_ptr<std::vector<LevelClip>> clips = std::make_shared<std::vector<LevelClip>>();
	const Scene& scene = timeline->GetScene();
	if (scene.GetLane(Scene::mainSoundLane).isMuted == false)
	{
		for (const EditorTimelineClip& clip : scene.clips)
		{
			if (clip.HasSound() == false || clip.asset == nullptr || clip.settings.isDisabled || clip.settings.IsSilent())
				continue;
			if (clip.sourceSeconds <= 0.05 || clip.durationSeconds <= 0.05)
				continue;

			LevelClip entry;
			entry.id = clip.id;
			entry.asset = clip.asset;
			entry.settings = clip.settings;
			entry.settings.fadeInSeconds = 0.0f; // The level of what's heard in the middle, not of the fade.
			entry.settings.fadeOutSeconds = 0.0f;
			entry.sourceStart = clip.sourceStart;
			entry.sourceSeconds = clip.sourceSeconds;
			entry.durationSeconds = clip.durationSeconds;
			clips->push_back(std::move(entry));
		}
	}
	for (const TimelineItem& item : scene.items)
	{
		if (item.HasSound() == false || item.asset == nullptr || item.settings.isDisabled || item.settings.IsSilent())
			continue;
		if (item.durationSeconds <= 0.05 || scene.GetLane(Scene::GetLaneOf(item)).isMuted)
			continue;

		LevelClip entry;
		entry.id = item.id;
		entry.asset = item.asset;
		entry.settings = item.settings;
		entry.settings.fadeInSeconds = 0.0f;
		entry.settings.fadeOutSeconds = 0.0f;
		entry.sourceStart = item.sourceStart;
		entry.sourceSeconds = item.durationSeconds * item.settings.speed;
		entry.durationSeconds = item.durationSeconds;
		clips->push_back(std::move(entry));
	}
	if (clips->size() < 2)
	{
		ShowMessage(window, Tr(L"At least two sound clips are needed to level the volume."), Tr(L"Level the volume"), MB_OK | MB_ICONINFORMATION);
		return;
	}

	StartFileTask(Tr(L"Leveling the volume"), [clips](FileTask& task)
	{
		for (size_t i = 0; i < clips->size() && task.isCanceled == false; i++)
		{
			LevelClip& clip = (*clips)[i];
			clip.isMeasured = MeasureClipLoudness(*clip.asset, clip.settings, clip.sourceStart, clip.sourceSeconds, clip.durationSeconds, task.isCanceled, clip.loudness);
			task.progress = (float)(i + 1) / clips->size();
		}
		return task.isCanceled == false;
	}, [this, clips, offsetDb](bool isDone)
	{
		if (isDone == false)
			return;

		std::vector<size_t> measured;
		for (size_t i = 0; i < clips->size(); i++)
		{
			if ((*clips)[i].isMeasured)
				measured.push_back(i);
		}
		if (measured.size() < 2)
		{
			ShowMessage(window, measured.empty() ? Tr(L"The sound of the clips couldn't be measured.") : Tr(L"At least two sound clips are needed to level the volume."), Tr(L"Level the volume"), MB_OK | MB_ICONINFORMATION);
			return;
		}

		/* The middle loudness is the goal, so one very loud or very quiet clip doesn't pull all the others with it. */
		std::vector<double> loudness;
		for (size_t index : measured)
			loudness.push_back((*clips)[index].loudness);
		std::sort(loudness.begin(), loudness.end());
		double target = loudness.size() % 2 == 0 ? (loudness[loudness.size() / 2 - 1] + loudness[loudness.size() / 2]) * 0.5 : loudness[loudness.size() / 2];
		target += (double)offsetDb;

		/* Keep every clip's volume inside the range the slider has. */
		double lowest = -10000.0;
		double highest = 10000.0;
		for (size_t index : measured)
		{
			const LevelClip& clip = (*clips)[index];
			float minimum = 0.0f;
			float maximum = 0.0f;
			if (clip.settings.isSoundChanged)
			{
				minimum = maximum = clip.settings.values[(size_t)ClipProperty::Volume];
				if (const std::vector<Keyframe>* track = clip.settings.keyframes.GetTrack((int)ClipProperty::Volume))
				{
					minimum = maximum = track->front().value;
					for (const Keyframe& keyframe : *track)
					{
						minimum = std::min(minimum, keyframe.value);
						maximum = std::max(maximum, keyframe.value);
					}
				}
			}
			lowest = std::max(lowest, clip.loudness - 60.0 - minimum);
			highest = std::min(highest, clip.loudness + 20.0 - maximum);
		}
		if (lowest <= highest)
			target = std::max(lowest, std::min(highest, target));

		bool isChanged = false;
		for (size_t index : measured)
		{
			if (std::fabs(target - (*clips)[index].loudness) > 0.05)
				isChanged = true;
		}
		if (isChanged == false)
		{
			ShowMessage(window, Tr(L"The volume is already even."), Tr(L"Level the volume"), MB_OK | MB_ICONINFORMATION);
			return;
		}

		const ClipPropertyInfo& info = GetClipPropertyInfo(ClipProperty::Volume);
		auto apply = [&](ClipSettings& settings, float delta)
		{
			if (settings.isSoundChanged == false)
			{
				settings.keyframes.RemoveTrack((int)ClipProperty::Volume);
				settings.values[(size_t)ClipProperty::Volume] = std::max(info.minimum, std::min(info.maximum, delta));
			}
			else
			{
				float value = settings.values[(size_t)ClipProperty::Volume] + delta;
				settings.values[(size_t)ClipProperty::Volume] = std::max(info.minimum, std::min(info.maximum, value));
				settings.keyframes.ChangeValues((int)ClipProperty::Volume, [&](float oldValue) { return std::max(info.minimum, std::min(info.maximum, oldValue + delta)); });
			}
			settings.isSoundChanged = true;
		};

		SaveUndoState(L"");
		timeline->ChangeScene([&](Scene& changed)
		{
			for (size_t index : measured)
			{
				const LevelClip& clip = (*clips)[index];
				float delta = (float)(target - clip.loudness);
				int clipIndex = changed.FindClip(clip.id);
				if (clipIndex >= 0)
				{
					EditorTimelineClip& targetClip = changed.clips[(size_t)clipIndex];
					if (targetClip.asset == clip.asset)
						apply(targetClip.settings, delta);
					continue;
				}
				TimelineItem* item = changed.FindItem(clip.id);
				if (item != nullptr && item->asset == clip.asset)
					apply(item->settings, delta);
			}
		});
		OnSceneEdited(true);
	});
}
