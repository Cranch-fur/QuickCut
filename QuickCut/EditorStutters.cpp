#include "Editor.h"

#include "Settings.h"






/*
	Takes the frozen moments out of a recording. First the pictures of the clips are read, then a window shows what was found:
	the parts are red on the timeline, and the settings can be tried out before anything is cut.
*/
void QuickCut::EditorPage::FindClipStutters(Point point)
{
	struct Search
	{
		int id = 0;
		MediaInfo info;
		double start = 0.0;
		double seconds = 0.0;
		StutterReport report;
	};
	std::shared_ptr<std::vector<Search>> searches = std::make_shared<std::vector<Search>>();
	double total = 0.0;
	for (const EditorTimelineClip& clip : timeline->GetScene().clips)
	{
		if (timeline->IsSelected(clip.id) == false || clip.asset == nullptr || clip.asset->info.mediaType != MediaType::Video || clip.settings.isDisabled)
			continue;

		searches->push_back({ clip.id, clip.asset->info, clip.sourceStart, clip.sourceSeconds, {} });
		total += clip.sourceSeconds;
	}
	if (searches->empty())
		return;

	if (isPlaying)
		StopPlayback(true);
	StartFileTask(Tr(L"Looking for stutters"), [searches, total](FileTask& task)
	{
		double done = 0.0;
		for (Search& search : *searches)
		{
			if (FindStutters(search.info, search.start, search.seconds, search.report, task.isCanceled, [&](float part) { task.progress = (float)((done + part * search.seconds) / std::max(0.1, total)); }) == false)
				return false;
			done += search.seconds;
		}
		return true;
	}, [this, searches, point](bool isDone)
	{
		if (isDone == false)
			return;

		std::map<int, StutterReport> reports;
		for (const Search& search : *searches)
			reports[search.id] = search.report;
		ShowStutterPopup(point, reports);
	});
}

void QuickCut::EditorPage::ShowStutterPopup(Point point, const std::map<int, StutterReport>& reports)
{
	stutterSettings.shortest = Settings::GetNumber(L"stutterMilliseconds", 150) / 1000.0;
	stutterSettings.longest = Settings::GetNumber(L"stutterLongest", 5000) / 1000.0;
	stutterSettings.area = (StutterArea)std::max(0, std::min((int)StutterArea::Count - 1, Settings::GetNumber(L"stutterArea", (int)StutterArea::NearlyEverything)));
	OpenToolPopup(point, [this, reports](EditorToolPopup& popup)
	{
		std::vector<std::pair<double, double>> parts;
		double sum = 0.0;
		for (const EditorTimelineClip& clip : timeline->GetScene().clips)
		{
			auto report = reports.find(clip.id);
			if (report == reports.end())
				continue;

			ClipTimeMap map(clip.settings, clip.sourceSeconds);
			for (const std::pair<double, double>& stutter : report->second.Get(stutterSettings))
			{
				double from = clip.startSeconds + std::max(0.0, map.ToLocal(stutter.first - clip.sourceStart));
				double to = clip.startSeconds + std::min(clip.durationSeconds, map.ToLocal(stutter.second - clip.sourceStart));
				if (to - from < 0.03)
					continue;

				parts.push_back({ from, to });
				sum += to - from;
			}
		}
		timeline->SetMarkedParts(parts);

		std::vector<PropertyRow> rows;
		auto addSlider = [&](const std::wstring& name, double& value, const wchar_t* key, float minimum, float maximum, float fallback, float step)
		{
			PropertyRow row;
			row.name = name;
			PropertyNumber number;
			number.value = (float)value;
			number.minimum = minimum;
			number.maximum = maximum;
			number.defaultValue = fallback;
			number.step = step;
			number.decimalPlaces = 2;
			number.unit = Tr(L" s");
			number.onChanged = [&popup, &value, key](float changed)
			{
				value = changed;
				Settings::SetNumber(key, (int)std::lround(changed * 1000.0f));
				popup.Refresh();
			};
			row.numbers.push_back(number);
			rows.push_back(row);
		};
		PropertyRow area;
		area.kind = PropertyRowKind::Choice;
		area.name = Tr(L"What stands still");
		area.options = { Tr(L"The whole picture"), Tr(L"Nearly everything"), Tr(L"All but a camera or a chat") };
		area.selectedIndex = (int)stutterSettings.area;
		area.onChosen = [this, &popup](int index)
		{
			stutterSettings.area = (StutterArea)index;
			Settings::SetNumber(L"stutterArea", index);
			popup.Refresh();
		};
		rows.push_back(area);
		addSlider(Tr(L"Shortest stutter"), stutterSettings.shortest, L"stutterMilliseconds", 0.05f, 2.0f, 0.15f, 0.05f);
		addSlider(Tr(L"Longest stutter"), stutterSettings.longest, L"stutterLongest", 0.5f, 30.0f, 5.0f, 0.5f);

		PropertyRow note;
		note.kind = PropertyRowKind::Note;
		wchar_t text[256] = {};
		swprintf(text, 256, Tr(L"Stutters: %d, together %.1f s. They're red on the timeline. Their sound is cut out too, music on other tracks isn't.").c_str(), (int)parts.size(), sum);
		note.hint = text;
		rows.push_back(note);

		PropertyRow start;
		start.kind = PropertyRowKind::Command;
		start.name = Tr(L"Cut the stutters out");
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
