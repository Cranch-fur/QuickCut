#include "Timeline.h"
#include "CurveEditor.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "Controls/Menus.h"
#include "Core/Window.h"
#include "Editor.h"






QuickCut::TimelineItem QuickCut::ToItem(const EditorTimelineClip& clip)
{
	TimelineItem item;
	item.id = clip.id;
	item.kind = clip.HasPicture() ? TimelineItemKind::Clip : TimelineItemKind::Sound;
	item.text = clip.name;
	item.asset = clip.asset;
	item.look = clip.look;
	item.look.transition = LookTransition::None;
	item.settings = clip.settings;
	item.startSeconds = clip.startSeconds;
	item.durationSeconds = clip.durationSeconds;
	item.sourceStart = clip.sourceStart;
	item.layer = clip.HasPicture() ? 1 : 0;

	/* Items have one speed from start to end, so the length stays and the curve becomes its average. */
	if (item.settings.speedCurve != SpeedCurve::None)
	{
		item.settings.speedCurve = SpeedCurve::None;
		item.settings.speedPoints.clear();
		item.settings.speed = std::max(0.1f, std::min(10.0f, (float)(clip.sourceSeconds / std::max(0.01, clip.durationSeconds))));
	}
	return item;
}

QuickCut::EditorTimelineClip QuickCut::ToClip(const TimelineItem& item)
{
	EditorTimelineClip clip;
	clip.id = item.id;
	clip.name = item.text;
	clip.asset = item.asset;
	clip.look = item.look;
	clip.settings = item.settings;
	clip.startSeconds = item.startSeconds;
	clip.durationSeconds = item.durationSeconds;
	clip.sourceStart = item.sourceStart;
	clip.sourceSeconds = clip.IsStill() ? item.durationSeconds : item.durationSeconds * item.settings.speed;
	return clip;
}




/* The way a screen reader can say it. */
static std::wstring FormatSpokenTime(double seconds)
{
	wchar_t text[32] = {};
	swprintf(text, 32, L"%d:%04.1f", (int)(seconds / 60.0), std::fmod(seconds, 60.0));
	return text;
}

QuickCut::EditorTimeline::EditorTimeline()
{
	showsHover = false;
	focusable = true;
	navigatesParts = true;
	isMirroredByFlow = false; // Time runs from left to right in every language.
	horizontalBar = Add(std::make_unique<ScrollBar>());
	horizontalBar->SetOrientation(Orientation::Horizontal);
	horizontalBar->visible = false;
	horizontalBar->onValueChanged = [this]()
	{
		if (isUpdatingBars == false)
			SetScroll(horizontalBar->GetValue() / pixelsPerSecond);
	};

	verticalBar = Add(std::make_unique<ScrollBar>());
	verticalBar->SetOrientation(Orientation::Vertical);
	verticalBar->visible = false;
	verticalBar->onValueChanged = [this]()
	{
		if (isUpdatingBars)
			return;

		laneScroll = (float)verticalBar->GetValue();
		UpdateLanes();
		Invalidate();
	};
}

const QuickCut::Scene& QuickCut::EditorTimeline::GetScene() const
{
	return scene;
}

void QuickCut::EditorTimeline::SetScene(const Scene& newScene, bool keepsLanes)
{
	std::map<int, LaneState> states = scene.lanes;
	scene = newScene;
	DropDetachedTransitions();
	revision++;
	if (keepsLanes)
		scene.lanes = states;
	double start = 0.0;
	double duration = 0.0;
	int lane = 0;
	if (GetSpanOf(selectedId, start, duration, lane) == false)
		selectedId = 0;
	UpdateView();
}

/* A number that's another one after every change. */
int QuickCut::EditorTimeline::GetRevision() const
{
	return revision;
}

void QuickCut::EditorTimeline::ReportChange(bool isDone)
{
	DropDetachedTransitions();
	revision++;
	if (onSceneChanged)
		onSceneChanged(isDone);
}

void QuickCut::EditorTimeline::ChangeScene(const std::function<void(Scene&)>& change)
{
	Scene before;
	if (links.isOn)
		before = scene;
	change(scene);
	revision++;
	MoveLinkedItems(before, scene, links);
	DropDetachedTransitions();
	otherSelected.erase(std::remove_if(otherSelected.begin(), otherSelected.end(), [this](int id) { return scene.FindClip(id) < 0 && scene.FindItem(id) == nullptr; }), otherSelected.end());
	double start = 0.0;
	double duration = 0.0;
	int lane = 0;
	bool isLost = selectedId != 0 && GetSpanOf(selectedId, start, duration, lane) == false;
	if (isLost)
		selectedId = 0;
	UpdateView();
	if (isLost && onSelectionChanged)
		onSelectionChanged();
}

float QuickCut::EditorTimeline::GetPlayheadSeconds() const
{
	return (float)playheadSeconds;
}

void QuickCut::EditorTimeline::SetPlayheadSeconds(double seconds)
{
	seconds = std::max(0.0, std::min(totalSeconds, seconds));
	if (std::fabs(seconds - playheadSeconds) < 0.0005)
		return;

	/* Only the strips where the playhead was and where it is now, that's what makes a smooth playback possible. */
	InvalidateStrip(playheadSeconds);
	playheadSeconds = seconds;
	InvalidateStrip(playheadSeconds);
	if (onPlayheadChanged)
		onPlayheadChanged((float)playheadSeconds);

	/* Splitting is only possible inside of a clip. */
	unsigned long long usable = 0;
	for (int i = 0; i < (int)TimelineCommand::Count; i++)
		usable |= IsCommandUsable(i) ? 1ull << i : 0ull;
	if (usable != usableCommands)
		InvalidateToolbar();
	usableCommands = usable;
}

/* Around a line at this time. */
void QuickCut::EditorTimeline::InvalidateStrip(double seconds)
{
	const float reach = 9.0f; // Half of the head of the playhead and the diamond of a keyframe.
	if (seconds >= 0.0)
		InvalidateArea(Rect(ToX(seconds) - reach, toolbarHeight, reach * 2.0f, std::max(0.0f, bounds.height - toolbarHeight)));
}

void QuickCut::EditorTimeline::InvalidateToolbar()
{
	InvalidateArea(Rect(0.0f, 0.0f, bounds.width, toolbarHeight));
}

/* Turns the page when the playhead has left the visible part. */
void QuickCut::EditorTimeline::ShowPlayhead()
{
	double visible = GetTrackWidth() / pixelsPerSecond;
	if (dragMode != DragMode::None)
		return;

	if (playheadSeconds < scrollSeconds || playheadSeconds > scrollSeconds + visible)
		SetScroll(playheadSeconds - visible * 0.1);
}

float QuickCut::EditorTimeline::GetTotalSeconds() const
{
	return (float)totalSeconds;
}

bool QuickCut::EditorTimeline::IsMagnetOn() const
{
	return isMagnetOn;
}

bool QuickCut::EditorTimeline::IsDragging() const
{
	return dragMode == DragMode::Move || dragMode == DragMode::Trim || dragMode == DragMode::Mark || dragMode == DragMode::Transition || dragMode == DragMode::TransitionMove || dragMode == DragMode::Sound || transitionDropClip != 0;
}

int QuickCut::EditorTimeline::GetSelectedId() const
{
	return selectedId;
}

void QuickCut::EditorTimeline::Select(int id)
{
	if (selectedId == id && selectedTransition == 0 && otherSelected.empty())
		return;

	otherSelected.clear();
	selectedId = id;
	selectedTransition = 0;
	Invalidate();
	if (onSelectionChanged)
		onSelectionChanged();
}

std::vector<int> QuickCut::EditorTimeline::GetSelection() const
{
	std::vector<int> ids = otherSelected;
	if (selectedId != 0)
		ids.insert(ids.begin(), selectedId);
	return ids;
}

int QuickCut::EditorTimeline::GetGroup(int id) const
{
	int index = scene.FindClip(id);
	const TimelineItem* item = scene.FindItem(id);
	return index >= 0 ? scene.clips[(size_t)index].group : item != nullptr ? item->group : 0;
}

std::vector<int> QuickCut::EditorTimeline::GetGroupOf(int id) const
{
	std::vector<int> ids = { id };
	int group = GetGroup(id);
	if (group == 0)
		return ids;

	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (clip.group == group && clip.id != id)
			ids.push_back(clip.id);
	}
	for (const TimelineItem& item : scene.items)
	{
		if (item.group == group && item.id != id)
			ids.push_back(item.id);
	}
	return ids;
}

bool QuickCut::EditorTimeline::IsSelected(int id) const
{
	return id != 0 && (id == selectedId || std::find(otherSelected.begin(), otherSelected.end(), id) != otherSelected.end());
}

void QuickCut::EditorTimeline::SetMarkedParts(const std::vector<std::pair<double, double>>& parts)
{
	markedParts = parts;
	Invalidate();
}

void QuickCut::EditorTimeline::SetPreparedParts(const std::vector<std::pair<double, double>>& parts)
{
	preparedParts = parts;
	Invalidate();
}

void QuickCut::EditorTimeline::SetReadyParts(const std::vector<std::pair<double, double>>& parts)
{
	if (parts == readyParts)
		return;

	readyParts = parts;
	InvalidateArea(Rect(GetTrackLeft(), toolbarHeight + rulerHeight - 4.0f, bounds.width - GetTrackLeft(), 4.0f));
}

void QuickCut::EditorTimeline::OnDoubleClick(const MouseEventArgs& e)
{
	Hit hit = HitAt(e.location);
	if (hit.id != 0 && hit.part == Part::Body && onOpened)
		onOpened();
}

void QuickCut::EditorTimeline::SelectMany(const std::vector<int>& ids)
{
	selectedTransition = 0;
	selectedId = ids.empty() ? 0 : ids.front();
	otherSelected.assign(ids.begin() + (ids.empty() ? 0 : 1), ids.end());
	Invalidate();
	if (onSelectionChanged)
		onSelectionChanged();
}

/* A clip the playhead is inside of belongs to the side on which more of it is. */
void QuickCut::EditorTimeline::SelectSide(int direction)
{
	std::vector<int> ids;
	auto check = [&](int id, double start, double duration, int lane)
	{
		double middle = start + duration * 0.5;
		if (scene.GetLane(lane).isLocked == false && (direction == 0 || (direction < 0 ? middle < playheadSeconds : middle >= playheadSeconds)))
			ids.push_back(id);
	};
	for (const EditorTimelineClip& clip : scene.clips)
		check(clip.id, clip.startSeconds, clip.durationSeconds, 0);
	for (const TimelineItem& item : scene.items)
		check(item.id, item.startSeconds, item.durationSeconds, Scene::GetLaneOf(item));
	SelectMany(ids);
}

void QuickCut::EditorTimeline::SelectTransition(int clipId)
{
	if (selectedTransition == clipId)
		return;

	otherSelected.clear();
	selectedId = 0;
	selectedTransition = clipId;
	Invalidate();
	if (onSelectionChanged)
		onSelectionChanged();
}

const QuickCut::EditorTimelineClip* QuickCut::EditorTimeline::GetSelectedTransition() const
{
	int index = selectedTransition != 0 ? scene.FindClip(selectedTransition) : -1;
	return index >= 0 && scene.clips[(size_t)index].look.transition != LookTransition::None ? &scene.clips[(size_t)index] : nullptr;
}

const QuickCut::TimelineItem* QuickCut::EditorTimeline::GetSelectedTransitionItem() const
{
	const TimelineItem* item = selectedTransition != 0 ? scene.FindItem(selectedTransition) : nullptr;
	return item != nullptr && item->kind == TimelineItemKind::Clip && item->look.transition != LookTransition::None ? item : nullptr;
}

double QuickCut::EditorTimeline::GetLongestTransition(const EditorTimelineClip& clip)
{
	return std::max(0.1, std::min(5.0, clip.durationSeconds * 0.95));
}

const QuickCut::EditorTimelineClip* QuickCut::EditorTimeline::GetSelectedClip() const
{
	int index = selectedId != 0 ? scene.FindClip(selectedId) : -1;
	return index >= 0 ? &scene.clips[(size_t)index] : nullptr;
}

const QuickCut::TimelineItem* QuickCut::EditorTimeline::GetSelectedItem() const
{
	return selectedId != 0 ? scene.FindItem(selectedId) : nullptr;
}




float QuickCut::EditorTimeline::GetTrackLeft() const
{
	return headerWidth + coverSize + 16.0f; // The cover lies between them.
}

float QuickCut::EditorTimeline::GetTrackWidth() const
{
	return std::max(40.0f, bounds.width - GetTrackLeft() - 18.0f);
}

float QuickCut::EditorTimeline::GetLanesTop() const
{
	return toolbarHeight + rulerHeight + 4.0f;
}

/* The playhead is moved here only: the strip with the time sectors and the cache, above the tracks. */
bool QuickCut::EditorTimeline::IsOnRuler(Point point) const
{
	return point.y >= toolbarHeight && point.y < GetLanesTop() && point.x >= GetTrackLeft() - 7.0f && point.x <= bounds.width;
}

double QuickCut::EditorTimeline::GetFitScale() const
{
	return GetTrackWidth() / std::max(10.0, totalSeconds * 1.12 + 0.5);
}

float QuickCut::EditorTimeline::ToX(double seconds) const
{
	return GetTrackLeft() + (float)((seconds - scrollSeconds) * pixelsPerSecond);
}

double QuickCut::EditorTimeline::ToSeconds(float x) const
{
	return (x - GetTrackLeft()) / pixelsPerSecond + scrollSeconds;
}

/* The layers in front at the top, then the main track and what's behind it, then the sounds. */
void QuickCut::EditorTimeline::UpdateLanes()
{
	std::set<int> layers = { 0 };
	std::set<int> clipLayers = { 0 };
	std::set<int> loudLayers; // Their clips have a strip for the sound below the picture.
	std::map<int, TimelineItemKind> kinds; // Of the first item on every layer.
	int soundCount = 0;
	for (const TimelineItem& item : scene.items)
	{
		if (item.kind == TimelineItemKind::Sound)
			soundCount = std::max(soundCount, item.layer + 1);
		else
		{
			layers.insert(item.layer);
			kinds.emplace(item.layer, item.kind);
		}
		if (item.kind == TimelineItemKind::Clip)
			clipLayers.insert(item.layer);
		if (item.kind == TimelineItemKind::Clip && item.HasSound())
			loudLayers.insert(item.layer);
	}

	lanes.clear();
	auto addLane = [this](int key, const std::wstring& name, EditorGlyph icon, float height)
	{
		LaneHeight chosen = scene.GetLane(key).height;
		height = std::round(height * (chosen == LaneHeight::Short ? 0.62f : chosen == LaneHeight::Tall ? 1.6f : 1.0f));
		Lane lane;
		lane.icon = icon;
		lane.key = key;
		lane.name = name;
		lane.bounds = Rect(GetTrackLeft(), 0.0f, GetTrackWidth(), height);
		lanes.push_back(lane);
	};
	int textCount = 0;
	int clipCount = 0;
	std::map<int, std::wstring> names;
	for (int layer : layers)
		names[layer] = clipLayers.count(layer) > 0 ? L"V" + std::to_wstring(++clipCount) : L"T" + std::to_wstring(++textCount);
	auto getIcon = [&](int layer)
	{
		if (clipLayers.count(layer) > 0)
			return EditorGlyph::VideoTrack;
		switch (kinds[layer])
		{
			case TimelineItemKind::Sticker: return EditorGlyph::Sticker;
			case TimelineItemKind::Subtitle: return EditorGlyph::Subtitles;
			case TimelineItemKind::Adjustment: return EditorGlyph::Adjust;
			default: return EditorGlyph::Text;
		}
	};

	/* The main track is the largest one, also while it's empty. */
	bool isMainLoud = scene.clips.empty() || std::any_of(scene.clips.begin(), scene.clips.end(), [](const EditorTimelineClip& clip) { return clip.HasSound(); });
	for (auto layer = layers.rbegin(); layer != layers.rend(); layer++)
		addLane(*layer, names[*layer], getIcon(*layer), *layer == 0 ? (isMainLoud ? 78.0f : 60.0f) : loudLayers.count(*layer) > 0 ? 66.0f : clipLayers.count(*layer) > 0 ? 44.0f : 28.0f);
	for (int i = 0; i < soundCount; i++)
		addLane(Scene::soundLanes + i, L"A" + std::to_wstring(i + 1), EditorGlyph::Sound, 40.0f);

	lanesHeight = 4.0f;
	for (const Lane& lane : lanes)
		lanesHeight += lane.bounds.height + laneGap;

	/* Few lanes get higher in a tall panel and lie in its middle, many of them scroll. */
	float room = std::max(20.0f, bounds.height - GetLanesTop() - 16.0f);
	float stretch = std::max(1.0f, std::min(1.35f, room / lanesHeight));
	lanesHeight *= stretch;
	laneScroll = std::max(0.0f, std::min(lanesHeight - room, laneScroll));
	float y = GetLanesTop() - laneScroll + std::max(0.0f, std::floor((room - lanesHeight) * 0.5f));
	for (Lane& lane : lanes)
	{
		lane.bounds.y = y;
		lane.bounds.height = std::floor(lane.bounds.height * stretch);
		y += lane.bounds.height + laneGap;
	}
}

/* After the scene, the size or the zoom has changed. */
void QuickCut::EditorTimeline::UpdateView()
{
	totalSeconds = scene.GetEndSeconds();
	if (dragMode != DragMode::Move && dragMode != DragMode::Trim)
	{
		double fit = GetFitScale();
		if (isFitted || pixelsPerSecond < fit * 0.5)
			pixelsPerSecond = isFitted ? fit : fit * 0.5;
	}
	UpdateLanes();
	SetScroll(scrollSeconds);
	if (playheadSeconds > totalSeconds)
		SetPlayheadSeconds(totalSeconds);
	Invalidate();
}

void QuickCut::EditorTimeline::SetScroll(double seconds)
{
	double visible = GetTrackWidth() / pixelsPerSecond;
	double end = std::max(visible, totalSeconds + visible * 0.35);
	scrollSeconds = isFitted ? 0.0 : std::max(0.0, std::min(end - visible, seconds));
	UpdateBars();
	Invalidate();
}

void QuickCut::EditorTimeline::UpdateBars()
{
	isUpdatingBars = true;
	double visible = GetTrackWidth() / pixelsPerSecond;
	double end = std::max(visible, totalSeconds + visible * 0.35);
	horizontalBar->visible = isFitted == false && end > visible + 0.01;
	horizontalBar->SetBounds(GetTrackLeft(), bounds.height - 14.0f, GetTrackWidth(), 12.0f);
	horizontalBar->SetState(0, (int)std::ceil(end * pixelsPerSecond), (int)GetTrackWidth(), (int)std::lround(scrollSeconds * pixelsPerSecond));

	float room = std::max(20.0f, bounds.height - GetLanesTop() - 16.0f);
	verticalBar->visible = lanesHeight > room + 1.0f;
	verticalBar->SetBounds(bounds.width - 14.0f, GetLanesTop(), 12.0f, room);
	verticalBar->SetState(0, (int)std::ceil(lanesHeight), (int)room, (int)std::lround(laneScroll));
	isUpdatingBars = false;
}

/* The time below the pointer stays where it is. */
void QuickCut::EditorTimeline::SetScale(double newScale, float aroundX)
{
	double fit = GetFitScale();
	double around = ToSeconds(aroundX);
	newScale = std::max(fit * 0.5, std::min(std::max((double)maximumScale, fit), newScale));
	isFitted = std::fabs(newScale / fit - 1.0) < 0.02;
	pixelsPerSecond = isFitted ? fit : newScale;
	SetScroll(around - (aroundX - GetTrackLeft()) / pixelsPerSecond);
}

void QuickCut::EditorTimeline::Zoom(float factor)
{
	float x = ToX(playheadSeconds);
	bool isInSight = x >= GetTrackLeft() && x <= GetTrackLeft() + GetTrackWidth();
	SetScale(pixelsPerSecond * factor, isInSight ? x : GetTrackLeft() + GetTrackWidth() * 0.5f);
}

void QuickCut::EditorTimeline::Fit()
{
	isFitted = true;
	UpdateView();
}

void QuickCut::EditorTimeline::ToggleMagnet()
{
	isMagnetOn = isMagnetOn == false;
	Invalidate();
}

void QuickCut::EditorTimeline::ToggleSnap()
{
	isSnapOn = isSnapOn == false;
	Invalidate();
}

void QuickCut::EditorTimeline::ToggleAxis()
{
	isAxisOn = isAxisOn == false;
	hoverSeconds = -1.0;
	Invalidate();
	if (isAxisOn == false && onHovered)
		onHovered(-1.0);
}

bool QuickCut::EditorTimeline::IsAxisOn() const
{
	return isAxisOn;
}

const QuickCut::LinkSettings& QuickCut::EditorTimeline::GetLinks() const
{
	return links;
}

void QuickCut::EditorTimeline::SetLinks(const LinkSettings& newLinks)
{
	links = newLinks;
	Invalidate();
}

QuickCut::TimelineTool QuickCut::EditorTimeline::GetTool() const
{
	return tool;
}

void QuickCut::EditorTimeline::SetTool(TimelineTool newTool)
{
	tool = newTool;
	hoverSeconds = -1.0;
	Invalidate();

	/* The pointer shows the new tool at once, not only when it moves again. */
	if (isPointerInside && dragMode == DragMode::None)
	{
		MouseEventArgs e;
		e.location = pointer;
		OnMouseMove(e);
		if (window != nullptr)
			window->UpdateCursor();
	}
}

/* A marker at the playhead, or away with the one that's there. */
void QuickCut::EditorTimeline::ToggleMarker()
{
	StartChange();
	auto found = std::find_if(scene.markers.begin(), scene.markers.end(), [this](const TimelineMarker& marker) { return std::fabs(marker.seconds - playheadSeconds) < 0.02; });
	if (found != scene.markers.end())
		scene.markers.erase(found);
	else
	{
		scene.markers.push_back({ playheadSeconds, scene.markers.empty() ? 0 : scene.markers.back().color });
		std::sort(scene.markers.begin(), scene.markers.end(), [](const TimelineMarker& a, const TimelineMarker& b) { return a.seconds < b.seconds; });
	}
	Invalidate();
	ReportChange(true);
}

void QuickCut::EditorTimeline::Reset()
{
	isMagnetOn = true;
	isSnapOn = true;
	isFitted = true;
	laneScroll = 0.0f;
	scene.lanes.clear();
	UpdateView();
}

const QuickCut::EditorTimeline::Lane* QuickCut::EditorTimeline::FindLane(int key) const
{
	for (const Lane& lane : lanes)
	{
		if (lane.key == key)
			return &lane;
	}

	return nullptr;
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetSpan(double start, double duration, const Rect& lane) const
{
	return Rect(ToX(start), lane.y + 1.0f, std::max(4.0f, (float)(duration * pixelsPerSecond)), lane.height - 2.0f);
}

bool QuickCut::EditorTimeline::GetSpanOf(int id, double& start, double& duration, int& lane) const
{
	int index = id != 0 ? scene.FindClip(id) : -1;
	const TimelineItem* item = id != 0 && index < 0 ? scene.FindItem(id) : nullptr;
	if (index < 0 && item == nullptr)
		return false;

	start = item != nullptr ? item->startSeconds : scene.clips[(size_t)index].startSeconds;
	duration = item != nullptr ? item->durationSeconds : scene.clips[(size_t)index].durationSeconds;
	lane = item != nullptr ? Scene::GetLaneOf(*item) : 0;
	return true;
}




bool QuickCut::EditorTimeline::HasCommandMenu(int command)
{
	TimelineCommand wanted = (TimelineCommand)command;
	return HasMenuArrow(command) || wanted == TimelineCommand::Edit || wanted == TimelineCommand::AutoAdjust || wanted == TimelineCommand::Enhance || wanted == TimelineCommand::EnhanceSound;
}

bool QuickCut::EditorTimeline::HasMenuArrow(int command)
{
	return command == (int)TimelineCommand::Tool || command == (int)TimelineCommand::Link;
}

/* The commands for clips are only there as far as they have room, all of them are in the menu of the clip too. */
bool QuickCut::EditorTimeline::IsCommandShown(int command) const
{
	if (command < (int)TimelineCommand::Crop || command >= (int)TimelineCommand::Record)
		return true;
	return (isCommandShown == nullptr || isCommandShown((TimelineCommand)command)) && GetCommandBounds(command).width > 0.0f;
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetCommandBounds(int command) const
{
	const float size = 28.0f;
	const float step = 31.0f;
	const float arrow = 13.0f;
	float y = (toolbarHeight - size) * 0.5f;
	if (command >= (int)TimelineCommand::Record)
	{
		Rect zoom = GetZoomBounds();
		float x = zoom.x - 6.0f - size;
		switch ((TimelineCommand)command)
		{
			case TimelineCommand::ZoomIn: return Rect(zoom.Right() + 6.0f, y, size, size);
			case TimelineCommand::ZoomOut: return Rect(x, y, size, size);
			default: break;
		}
		x -= step;
		if (command == (int)TimelineCommand::Fit)
			return Rect(x, y, size, size);
		x -= step + 14.0f;
		if (command == (int)TimelineCommand::Axis)
			return Rect(x, y, size, size);
		x -= step + arrow;
		if (command == (int)TimelineCommand::Link)
			return Rect(x, y, size + arrow, size);
		x -= step;
		if (command == (int)TimelineCommand::Snap)
			return Rect(x, y, size, size);
		x -= step;
		if (command == (int)TimelineCommand::Magnet)
			return Rect(x, y, size, size);
		return Rect(x - step - 14.0f, y, size, size);
	}

	float x = 8.0f;
	float end = command >= (int)TimelineCommand::Crop ? GetCommandBounds((int)TimelineCommand::Record).x - 10.0f : bounds.width;
	for (int i = 0; i <= command; i++)
	{
		if (i == (int)TimelineCommand::Tool || i == (int)TimelineCommand::Undo || i == (int)TimelineCommand::Captions)
			x += 14.0f;
		if (i >= (int)TimelineCommand::Crop && isCommandShown != nullptr && isCommandShown((TimelineCommand)i) == false)
		{
			if (i == command)
				return Rect();
			continue;
		}

		float width = HasMenuArrow(i) ? size + arrow : size;
		if (x + width > end)
			return Rect();
		if (i == command)
			return Rect(x, y, width, size);
		x += width + step - size;
	}
	return Rect();
}

/* Between the buttons on the left and those on the right. */
LightWinUI3::Rect QuickCut::EditorTimeline::GetTaskBounds() const
{
	float left = 0.0f;
	for (int i = 0; i < (int)TimelineCommand::Record; i++)
		left = std::max(left, GetCommandBounds(i).Right() + 16.0f);
	float right = GetCommandBounds((int)TimelineCommand::Record).x - 16.0f;
	float width = std::min(360.0f, right - left);
	return taskTitle.empty() || width < 60.0f ? Rect() : Rect(left + (right - left - width) * 0.5f, (toolbarHeight - 28.0f) * 0.5f, width, 28.0f);
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetTaskCancelBounds() const
{
	Rect task = GetTaskBounds();
	return task.width > 0.0f ? Rect(task.Right() - 28.0f, task.y, 28.0f, task.height) : Rect();
}

void QuickCut::EditorTimeline::SetTask(const std::wstring& title, float progress)
{
	if (taskTitle == title && std::fabs(taskProgress - progress) < 0.001f)
		return;

	taskTitle = title;
	taskProgress = progress;
	InvalidateToolbar();
}

void QuickCut::EditorTimeline::SetRange(double start, double end)
{
	rangeStart = end > start + 0.04 ? std::max(0.0, start) : -1.0;
	rangeEnd = end > start + 0.04 ? end : -1.0;
	Invalidate();
}

bool QuickCut::EditorTimeline::GetRange(double& start, double& end) const
{
	start = rangeStart;
	end = std::min(rangeEnd, scene.GetEndSeconds());
	return rangeEnd > 0.0 && end > start + 0.04;
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetZoomBounds() const
{
	float width = bounds.width > 1100.0f ? 96.0f : 64.0f;
	return Rect(bounds.width - 8.0f - 28.0f - 6.0f - width, 8.0f, width, toolbarHeight - 16.0f);
}

int QuickCut::EditorTimeline::CommandAt(Point point) const
{
	for (int i = 0; i < (int)TimelineCommand::Count; i++)
	{
		if (IsCommandShown(i) && GetCommandBounds(i).Contains(point))
			return i;
	}

	return -1;
}

bool QuickCut::EditorTimeline::IsCommandUsable(int command) const
{
	return isCommandEnabled == nullptr || isCommandEnabled((TimelineCommand)command);
}

void QuickCut::EditorTimeline::ActivateCommand(int command)
{
	if (IsCommandUsable(command) == false)
		return;

	/* Below the button. An arrow of its own has only the menu, the button itself does something. */
	Rect button = GetCommandBounds(command);
	if (HasCommandMenu(command) && (HasMenuArrow(command) == false || dragStart.x > button.x + 28.0f || command == (int)TimelineCommand::Tool))
	{
		if (onCommandMenu)
			onCommandMenu((TimelineCommand)command, LocalToWindow(Point(button.x, button.Bottom() + 4.0f)));
		return;
	}

	switch ((TimelineCommand)command)
	{
		case TimelineCommand::Axis: ToggleAxis(); break;
		case TimelineCommand::Marker: ToggleMarker(); break;

		case TimelineCommand::Link:
			links.isOn = links.isOn == false;
			Invalidate();
			break;

		case TimelineCommand::Magnet:
			ToggleMagnet();
			if (isMagnetOn)
			{
				StartChange();
				scene.CloseGaps();
				UpdateView();
				ReportChange(true);
			}
			break;

		case TimelineCommand::Snap: ToggleSnap(); break;
		case TimelineCommand::ZoomIn: Zoom(1.4f); break;
		case TimelineCommand::ZoomOut: Zoom(1.0f / 1.4f); break;
		case TimelineCommand::Fit: Fit(); break;

		default:
			if (onCommand)
				onCommand((TimelineCommand)command);
			break;
	}
}

/* The slider goes from half of what fits to the largest scale in equal steps. */
void QuickCut::EditorTimeline::ZoomTo(float x)
{
	Rect slider = GetZoomBounds();
	double low = std::log(GetFitScale() * 0.5);
	double high = std::log(std::max((double)maximumScale, GetFitScale()));
	double part = std::max(0.0f, std::min(1.0f, (x - slider.x) / slider.width));
	double wanted = std::exp(low + (high - low) * part);
	SetScale(wanted, std::max(GetTrackLeft(), std::min(GetTrackLeft() + GetTrackWidth(), ToX(playheadSeconds))));
}

/* The eye, the lock and the speaker. */
/* 0 shows and hides, 1 locks, 2 is for the sound and 3 has the menu. The icon of the track comes first. */
LightWinUI3::Rect QuickCut::EditorTimeline::GetLaneButton(const Lane& lane, int button) const
{
	static const int columns[] = { 2, 1, 3, 4 };
	float size = std::min(24.0f, lane.bounds.height);
	return Rect(5.0f + columns[button] * 24.0f, lane.bounds.y + (lane.bounds.height - size) * 0.5f, 24.0f, size);
}

bool QuickCut::EditorTimeline::HasLaneButton(int lane, int button) const
{
	bool isSound = lane >= Scene::soundLanes;
	if (button == 0)
		return isSound == false;
	if (button == 2)
		return isSound || lane == 0 || std::any_of(scene.items.begin(), scene.items.end(), [lane](const TimelineItem& item) { return item.kind == TimelineItemKind::Clip && item.layer == lane; });
	return true;
}

/* Left of the main track, it scrolls with it. */
LightWinUI3::Rect QuickCut::EditorTimeline::GetCoverBounds() const
{
	const Lane* main = FindLane(0);
	float size = main != nullptr ? std::min(coverSize, main->bounds.height) : 0.0f;
	return main != nullptr ? Rect(headerWidth + 7.0f + (coverSize - size) * 0.5f, main->bounds.y + (main->bounds.height - size) * 0.5f, size, size) : Rect();
}

void QuickCut::EditorTimeline::SetCover(std::shared_ptr<Gdiplus::Bitmap> picture)
{
	cover = std::move(picture);
	Invalidate();
}

void QuickCut::EditorTimeline::SetFrameRate(int framesPerSecond)
{
	if (framesPerSecond == frameRate || framesPerSecond <= 0)
		return;

	frameRate = framesPerSecond;
	Invalidate();
}

/* The settings of a track: how it looks, and what's done with everything on it. */
void QuickCut::EditorTimeline::ShowLaneMenu(int lane, Point windowPoint)
{
	LaneState state = scene.GetLane(lane);
	auto change = [this, lane](const std::function<void(LaneState&)>& apply)
	{
		apply(scene.lanes[lane]);
		UpdateView();
		ReportChange(true);
	};
	std::vector<MenuItem> heights;
	static const std::pair<const wchar_t*, LaneHeight> sizes[] = { { L"Short", LaneHeight::Short }, { L"Default", LaneHeight::Default }, { L"Tall", LaneHeight::Tall } };
	for (const std::pair<const wchar_t*, LaneHeight>& size : sizes)
	{
		LaneHeight height = size.second;
		MenuItem entry = MenuItem::Create(Tr(size.first), [change, height]() { change([height](LaneState& changed) { changed.height = height; }); });
		entry.checkable = true;
		entry.checked = state.height == height;
		heights.push_back(entry);
	}
	std::vector<MenuItem> menu = { MenuItem::CreateSubMenu(Tr(L"Track height"), heights) };

	if (lane < Scene::soundLanes && HasLaneButton(lane, 2))
	{
		std::vector<MenuItem> waves;
		for (int percent : { 30, 60, 100 })
		{
			MenuItem entry = MenuItem::Create(std::to_wstring(percent) + L"%", [change, percent]() { change([percent](LaneState& changed) { changed.wavePercent = percent; }); });
			entry.checkable = true;
			entry.checked = state.wavePercent == percent;
			waves.push_back(entry);
		}
		menu.push_back(MenuItem::CreateSubMenu(Tr(L"Sound wave size"), waves));
	}

	std::vector<int> ids;
	for (size_t i = 0; lane == 0 && i < scene.clips.size(); i++)
		ids.push_back(scene.clips[i].id);
	for (const TimelineItem& item : scene.items)
	{
		if (Scene::GetLaneOf(item) == lane)
			ids.push_back(item.id);
	}
	menu.push_back(MenuItem::Separator());
	MenuItem all = MenuItem::Create(Tr(L"Select everything on the track"), [this, ids]() { SelectMany(ids); });
	all.enabled = ids.empty() == false;
	menu.push_back(all);
	if (lane != 0)
	{
		MenuItem remove = MenuItem::Create(Tr(L"Delete the track"), [this, lane]()
		{
			StartChange();
			scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [lane](const TimelineItem& item) { return Scene::GetLaneOf(item) == lane; }), scene.items.end());
			scene.lanes.erase(lane);
			scene.TidyLayers();
			Select(0);
			UpdateView();
			ReportChange(true);
		});
		remove.enabled = state.isLocked == false;
		menu.push_back(remove);
	}
	MenuPopup::Open(this, menu, windowPoint);
}

int QuickCut::EditorTimeline::LaneButtonAt(Point point, int& lane) const
{
	if (point.y < GetLanesTop() - 2.0f)
		return -1;

	for (const Lane& entry : lanes)
	{
		for (int i = 0; i < 4; i++)
		{
			if (HasLaneButton(entry.key, i) && GetLaneButton(entry, i).Contains(point))
			{
				lane = entry.key;
				return i;
			}
		}
	}

	return -1;
}

QuickCut::EditorTimeline::Hit QuickCut::EditorTimeline::HitAt(Point point) const
{
	Hit hit;
	if (point.x < GetTrackLeft() - 6.0f || point.x > GetTrackLeft() + GetTrackWidth() || point.y < GetLanesTop() - 2.0f)
		return hit;

	/* The cut between two clips comes first, a few pixels on both sides of it. Next to them each clip has an edge of its own. */
	const float cutReach = 4.0f;
	const float edgeReach = 14.0f;
	for (const Lane& lane : lanes)
	{
		if (point.y < lane.bounds.y || point.y > lane.bounds.Bottom())
			continue;

		auto checkCut = [&](int id, double start, double end)
		{
			int next = std::fabs(ToX(end) - point.x) < edgeReach ? FindNext(id) : 0;
			double nextStart = 0.0;
			double nextDuration = 0.0;
			int nextLane = 0;
			if (next == 0 || GetSpanOf(next, nextStart, nextDuration, nextLane) == false)
				return;

			float distance = point.x - ToX(end);
			double shorter = std::min(end - start, nextDuration) * pixelsPerSecond;
			if (std::fabs(distance) <= std::min(cutReach, (float)shorter * 0.15f))
				hit = { id, Part::Cut, lane.key };
			else if (distance > 0.0f && distance < std::min(edgeReach, (float)(nextDuration * pixelsPerSecond) * 0.3f))
				hit = { next, Part::Start, lane.key }; // Also below a transition.
		};
		bool isMain = lane.key == 0;
		for (size_t i = 0; isMain && i < scene.clips.size() && hit.id == 0; i++)
		{
			const EditorTimelineClip& clip = scene.clips[i];
			checkCut(clip.id, clip.startSeconds, clip.GetEndSeconds());
		}
		for (size_t i = 0; isMain == false && i < scene.items.size() && hit.id == 0; i++)
		{
			if (Scene::GetLaneOf(scene.items[i]) == lane.key)
				checkCut(scene.items[i].id, scene.items[i].startSeconds, scene.items[i].GetEndSeconds());
		}

		/* The handles of a sound are smaller than what's below them, so they win. */
		const ClipSettings* sound = nullptr;
		int soundId = 0;
		Rect area;
		auto checkSound = [&](int id, const Rect& span)
		{
			if (point.x < span.x || point.x > span.Right() || AreSoundHandlesShown(id, span) == false)
				return;
			sound = FindSound(id);
			soundId = id;
			area = span;
		};
		for (const EditorTimelineClip& clip : scene.clips)
		{
			if (lane.key == 0 && clip.HasSound())
				checkSound(clip.id, GetSoundPart(clip, GetSpan(clip.startSeconds, clip.durationSeconds, lane.bounds)));
		}
		for (const TimelineItem& item : scene.items)
		{
			if (item.HasSound() && Scene::GetLaneOf(item) == lane.key)
				checkSound(item.id, GetSoundPart(item, GetSpan(item.startSeconds, item.durationSeconds, lane.bounds)));
		}
		if (sound != nullptr)
		{
			for (bool isIn : { true, false })
			{
				float x = GetFadeX(area, *sound, isIn);
				if (std::hypot(point.x - x, point.y - GetVolumeY(area, *sound, x)) < 7.0f)
					return { soundId, isIn ? Part::FadeIn : Part::FadeOut, lane.key };
			}
			if (hit.id == 0 && point.x > area.x + edgeReach && point.x < area.Right() - edgeReach && std::fabs(point.y - GetVolumeY(area, *sound, point.x)) < 4.0f && MarkAt(point).id == 0)
				return { soundId, Part::Volume, lane.key };
		}
		if (hit.id != 0)
			return hit;
	}

	/* Transitions lie on top of the clips. */
	const Lane* main = FindLane(0);
	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (main == nullptr || point.y < main->bounds.y || point.y > main->bounds.Bottom() || clip.look.transition == LookTransition::None || clip.HasPicture() == false)
			continue;

		Rect area = GetTransitionBounds(clip);
		if (point.x >= area.x && point.x <= area.Right() + 3.0f)
			return { clip.id, point.x > area.Right() - 7.0f ? Part::TransitionEnd : Part::Transition, 0 };
	}
	for (const TimelineItem& item : scene.items)
	{
		if (item.kind != TimelineItemKind::Clip || item.asset == nullptr || item.look.transition == LookTransition::None)
			continue;
		int key = Scene::GetLaneOf(item);
		const Lane* lane = FindLane(key);
		if (lane == nullptr || point.y < lane->bounds.y || point.y > lane->bounds.Bottom())
			continue;

		Rect area = GetTransitionBounds(*lane, item.startSeconds, item.durationSeconds, item.look.transitionSeconds);
		if (point.x >= area.x && point.x <= area.Right() + 3.0f)
			return { item.id, point.x > area.Right() - 7.0f ? Part::TransitionEnd : Part::Transition, key };
	}

	auto check = [&](int id, double start, double duration, const Lane& lane)
	{
		Rect area = GetSpan(start, duration, lane.bounds);

		/* The edges can be taken a little outside too, so they are easy to find on short clips. */
		if (point.x < area.x - 4.0f || point.x > area.Right() + 4.0f)
			return;

		float edge = std::min(FindNext(id) != 0 ? edgeReach : 9.0f, area.width * 0.3f);
		Part part = point.x < area.x + edge ? Part::Start : point.x > area.Right() - edge ? Part::End : Part::Body;
		bool isInside = point.x >= area.x && point.x <= area.Right();
		if (isInside || hit.id == 0)
			hit = { id, part, lane.key };
	};

	for (const Lane& lane : lanes)
	{
		if (point.y < lane.bounds.y || point.y > lane.bounds.Bottom())
			continue;

		if (lane.key == 0)
		{
			for (const EditorTimelineClip& clip : scene.clips)
				check(clip.id, clip.startSeconds, clip.durationSeconds, lane);
			continue;
		}
		for (const TimelineItem& item : scene.items)
		{
			if (Scene::GetLaneOf(item) == lane.key)
				check(item.id, item.startSeconds, item.durationSeconds, lane);
		}
	}

	return hit;
}




/* The starts and ends of everything and the playhead attract what comes close to them. */
double QuickCut::EditorTimeline::Snap(double seconds, int ignoredId)
{
	snappedAt = -1.0;
	if (isSnapOn == false)
		return seconds;

	double best = seconds;
	double distance = 8.0 / pixelsPerSecond;
	auto check = [&](double time)
	{
		if (std::fabs(time - seconds) >= distance)
			return;

		distance = std::fabs(time - seconds);
		best = time;
		snappedAt = time;
	};
	const Scene& source = dragMode == DragMode::Move || dragMode == DragMode::Trim || dragMode == DragMode::Slide ? dragScene : scene;
	check(0.0);
	check(playheadSeconds);
	for (const EditorTimelineClip& clip : source.clips)
	{
		if (clip.id == ignoredId)
			continue;
		check(clip.startSeconds);
		check(clip.GetEndSeconds());
	}
	for (const TimelineMarker& marker : scene.markers)
		check(marker.seconds);
	for (const TimelineItem& item : source.items)
	{
		if (item.id == ignoredId)
			continue;
		check(item.startSeconds);
		check(item.GetEndSeconds());
	}

	auto checkBeats = [&](const ClipSettings& settings, double start, double duration, double sourceStart, double sourceSeconds)
	{
		if (settings.beats == nullptr || seconds < start || seconds > start + duration)
			return;

		ClipTimeMap map(settings, sourceSeconds);
		float time = (float)(sourceStart + map.ToSource(seconds - start));
		auto next = std::lower_bound(settings.beats->begin(), settings.beats->end(), time);
		if (next != settings.beats->end())
			check(start + map.ToLocal(*next - sourceStart));
		if (next != settings.beats->begin())
			check(start + map.ToLocal(*(next - 1) - sourceStart));
	};
	for (const EditorTimelineClip& clip : source.clips)
	{
		if (clip.id != ignoredId)
			checkBeats(clip.settings, clip.startSeconds, clip.durationSeconds, clip.sourceStart, clip.sourceSeconds);
	}
	for (const TimelineItem& item : source.items)
	{
		if (item.id != ignoredId)
			checkBeats(item.settings, item.startSeconds, item.durationSeconds, item.sourceStart, item.durationSeconds * item.settings.speed);
	}

	return best;
}

/* Which lane and time something at this point would get. The scene is the one before the drag, without what's dragged. */
QuickCut::EditorTimeline::DropTarget QuickCut::EditorTimeline::FindDrop(Point point, double start, double duration, bool canBeMain, int id) const
{
	DropTarget target;
	target.isValid = true;
	target.startSeconds = std::max(0.0, start);
	const TimelineItem* item = id != 0 ? scene.FindItem(id) : nullptr;
	bool isSound = item != nullptr && item->kind == TimelineItemKind::Sound;

	/* The first file of a video starts the main track wherever it's dropped. What's already on the timeline goes where the pointer is. */
	bool isFirst = id == 0 && scene.clips.empty() && std::none_of(scene.items.begin(), scene.items.end(), [](const TimelineItem& other) { return other.kind == TimelineItemKind::Clip; });
	const Lane* main = FindLane(0);
	int lowest = 0;
	int highest = 0;
	int soundCount = 0;
	for (const TimelineItem& other : scene.items)
	{
		if (other.kind == TimelineItemKind::Sound)
			soundCount = std::max(soundCount, other.layer + 1);
		else
		{
			lowest = std::min(lowest, other.layer);
			highest = std::max(highest, other.layer);
		}
	}

	if (isSound)
	{
		target.layer = soundCount;
		target.isNewLayer = true;
		for (const Lane& lane : lanes)
		{
			if (lane.key >= Scene::soundLanes && point.y < lane.bounds.Bottom() + laneGap)
			{
				target.layer = lane.key - Scene::soundLanes;
				target.isNewLayer = false;
				break;
			}
		}
		if (item->layer == target.layer - 1 && item->layer == soundCount - 1)
			target.layer = item->layer; // The last lane isn't left for an even newer one.
		return target;
	}

	float mainTop = main->bounds.y - (canBeMain ? 0.0f : main->bounds.height * 0.5f);
	float mainBottom = main->bounds.Bottom();
	if (canBeMain && ((point.y >= mainTop && point.y <= mainBottom) || isFirst))
	{
		target.isMain = true;
		double center = start + duration * 0.5;
		double position = 0.0;
		for (const EditorTimelineClip& clip : scene.clips)
		{
			if (clip.id == id)
				continue;

			/* With the magnet the other clips are where they'll be without this one. */
			double middle = (isMagnetOn ? position : clip.startSeconds) + clip.durationSeconds * 0.5;
			position += clip.durationSeconds;
			if (ToSeconds(point.x) < middle && isMagnetOn)
				break;
			if (center < middle && isMagnetOn == false)
				break;
			target.index++;
		}
		return target;
	}

	for (const Lane& lane : lanes)
	{
		if (lane.key != 0 && lane.key < Scene::mainSoundLane && point.y >= lane.bounds.y - laneGap && point.y <= lane.bounds.Bottom())
		{
			target.layer = lane.key;
			return target;
		}
	}

	target.isNewLayer = true;
	target.layer = point.y < main->bounds.y + main->bounds.height * 0.5f ? highest + 1 : lowest - 1;
	return target;
}

/* Puts what was dragged to its new place. */
void QuickCut::EditorTimeline::ApplyDrop()
{
	if (drop.isValid == false)
		return;

	int index = scene.FindClip(dragHit.id);
	EditorTimelineClip clip;
	TimelineItem item;
	if (index >= 0)
	{
		clip = scene.clips[(size_t)index];
		item = ToItem(clip);
		scene.clips.erase(scene.clips.begin() + index);
		if (isMagnetOn)
			scene.CloseGaps();
	}
	else
	{
		const TimelineItem* found = scene.FindItem(dragHit.id);
		if (found == nullptr)
			return;

		item = *found;
		clip = ToClip(item);
		scene.items.erase(std::remove_if(scene.items.begin(), scene.items.end(), [this](const TimelineItem& other) { return other.id == dragHit.id; }), scene.items.end());
	}

	if (drop.isMain)
	{
		clip.startSeconds = drop.startSeconds;
		int target = std::max(0, std::min((int)scene.clips.size(), drop.index));
		if (isMagnetOn == false)
		{
			/* The free place closest to where it was dropped, everything behind it moves when there's no room. */
			double earliest = target > 0 ? scene.clips[(size_t)target - 1].GetEndSeconds() : 0.0;
			clip.startSeconds = std::max(earliest, clip.startSeconds);
			if (target < (int)scene.clips.size())
			{
				double latest = scene.clips[(size_t)target].startSeconds - clip.durationSeconds;
				clip.startSeconds = std::max(earliest, std::min(clip.startSeconds, latest));
				double push = clip.GetEndSeconds() - scene.clips[(size_t)target].startSeconds;
				for (size_t i = (size_t)target; i < scene.clips.size() && push > 0.0; i++)
					scene.clips[i].startSeconds += push;
			}
		}
		scene.clips.insert(scene.clips.begin() + target, clip);
		if (isMagnetOn)
			scene.CloseGaps();
	}
	else
	{
		item.startSeconds = drop.startSeconds;
		item.layer = scene.FindFreeLayer(item, drop.layer);
		scene.items.push_back(item);
	}
	scene.TidyLayers();
}

/* Everything that's selected by the same time. Clips of the main track only move while the magnet is off, otherwise they'd come back at once. */
void QuickCut::EditorTimeline::MoveSelection(double seconds)
{
	double earliest = 1.0e9;
	for (int id : GetSelection())
	{
		double start = 0.0;
		double duration = 0.0;
		int lane = 0;
		if (GetSpanOf(id, start, duration, lane))
			earliest = std::min(earliest, start);
	}
	seconds = std::max(-earliest, seconds);
	for (int id : GetSelection())
	{
		int index = scene.FindClip(id);
		TimelineItem* item = scene.FindItem(id);
		if (index >= 0 && isMagnetOn == false)
			scene.clips[(size_t)index].startSeconds += seconds;
		else if (item != nullptr)
			item->startSeconds += seconds;
	}
	std::stable_sort(scene.clips.begin(), scene.clips.end(), [](const EditorTimelineClip& a, const EditorTimelineClip& b) { return a.startSeconds < b.startSeconds; });
	if (isMagnetOn == false)
		scene.PushClips();
	for (int id : GetSelection())
	{
		TimelineItem* item = scene.FindItem(id);
		if (item != nullptr)
			item->layer = scene.FindFreeLayer(*item, item->layer);
	}
	scene.TidyLayers();
}

void QuickCut::EditorTimeline::StartChange()
{
	if (onChangeStarted)
		onChangeStarted();
}

/* Always starts with the scene before the drag, so going back undoes what was cut off. */
int QuickCut::EditorTimeline::FindNext(int id) const
{
	const double gap = 0.02;
	int index = scene.FindClip(id);
	if (index >= 0)
	{
		size_t next = (size_t)index + 1;
		return next < scene.clips.size() && std::fabs(scene.clips[next].startSeconds - scene.clips[(size_t)index].GetEndSeconds()) < gap ? scene.clips[next].id : 0;
	}

	const TimelineItem* item = scene.FindItem(id);
	for (const TimelineItem& other : scene.items)
	{
		if (item != nullptr && other.id != id && Scene::GetLaneOf(other) == Scene::GetLaneOf(*item) && std::fabs(other.startSeconds - item->GetEndSeconds()) < gap)
			return other.id;
	}
	return 0;
}

/* Everything behind the two clips stays where it is, that's what's different from changing the length of one of them. */
void QuickCut::EditorTimeline::MoveCut(double seconds)
{
	int nextId = FindNext(dragHit.id);
	scene.clips = dragScene.clips;
	scene.items = dragScene.items;
	if (nextId == 0)
		nextId = FindNext(dragHit.id);
	const double shortest = 0.1;
	int index = scene.FindClip(dragHit.id);
	if (index >= 0 && index + 1 < (int)scene.clips.size())
	{
		EditorTimelineClip& first = scene.clips[(size_t)index];
		EditorTimelineClip& second = scene.clips[(size_t)index + 1];
		seconds = std::max(first.startSeconds + shortest, std::min(second.GetEndSeconds() - shortest, seconds));

		/* Each of them stops where its file does, and then the other one can't go on either. */
		TrimClipEnd(first, seconds - first.startSeconds);
		TrimClipStart(second, first.GetEndSeconds() - second.startSeconds);
		if (std::fabs(second.startSeconds - first.GetEndSeconds()) > 0.0005)
			TrimClipEnd(first, second.startSeconds - first.startSeconds);
		if (std::fabs(second.startSeconds - first.GetEndSeconds()) < 0.05)
			second.startSeconds = first.GetEndSeconds();
		if (second.look.transition != LookTransition::None)
			second.look.transitionSeconds = std::min(second.look.transitionSeconds, (float)GetLongestTransition(second));
		return;
	}

	TimelineItem* first = scene.FindItem(dragHit.id);
	TimelineItem* second = scene.FindItem(nextId);
	if (first == nullptr || second == nullptr)
		return;

	bool hasFile = second->asset != nullptr && second->asset->info.mediaType != MediaType::Image;
	double end = second->GetEndSeconds();
	double earliest = first->startSeconds + shortest;
	double latest = std::min(end - shortest, first->startSeconds + first->GetLongestDuration());
	if (hasFile)
		earliest = std::max(earliest, second->startSeconds - second->sourceStart / second->settings.speed);
	seconds = std::max(earliest, std::min(latest, seconds));
	double moved = seconds - second->startSeconds;
	first->durationSeconds = seconds - first->startSeconds;
	if (hasFile)
		second->sourceStart = std::max(0.0, second->sourceStart + moved * second->settings.speed);
	second->startSeconds = seconds;
	second->durationSeconds = end - seconds;
	second->ShiftContents(moved);
}

int QuickCut::EditorTimeline::FindPrevious(int id) const
{
	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (FindNext(clip.id) == id)
			return clip.id;
	}
	for (const TimelineItem& item : scene.items)
	{
		if (FindNext(item.id) == id)
			return item.id;
	}
	return 0;
}

bool QuickCut::EditorTimeline::IsSlippery(int id) const
{
	int index = scene.FindClip(id);
	if (index >= 0)
		return scene.clips[(size_t)index].IsStill() == false && scene.clips[(size_t)index].asset != nullptr;

	const TimelineItem* item = scene.FindItem(id);
	return item != nullptr && item->asset != nullptr && item->asset->info.mediaType != MediaType::Image;
}

/* Dragging to the right pulls earlier pictures into the clip. Its place and its length stay the same. */
void QuickCut::EditorTimeline::SlipBy(double seconds)
{
	scene.clips = dragScene.clips;
	scene.items = dragScene.items;
	slipSeconds = 0.0;
	isSlipAtEnd = true;
	if (IsSlippery(dragHit.id) == false)
		return;

	auto slip = [&](double& sourceStart, double sourceSeconds, double fileSeconds, double speed)
	{
		double wanted = -seconds * speed;
		double moved = std::max(-sourceStart, std::min(std::max(0.0, fileSeconds - sourceSeconds - sourceStart), wanted));
		sourceStart += moved;
		slipSeconds = moved;
		isSlipAtEnd = std::fabs(wanted - moved) > 0.02;
	};
	int index = scene.FindClip(dragHit.id);
	if (index >= 0)
	{
		EditorTimelineClip& clip = scene.clips[(size_t)index];
		slip(clip.sourceStart, clip.sourceSeconds, clip.asset->info.durationSeconds, clip.sourceSeconds / std::max(0.01, clip.durationSeconds));
		return;
	}
	TimelineItem* item = scene.FindItem(dragHit.id);
	slip(item->sourceStart, item->durationSeconds * item->settings.speed, item->asset->info.durationSeconds, item->settings.speed);
}

/* What was before the clip goes on until it, what's behind it starts right after it. Everything else stays where it is. */
void QuickCut::EditorTimeline::SlideTo(double seconds)
{
	scene.clips = dragScene.clips;
	scene.items = dragScene.items;
	const double shortest = 0.1;
	int previousId = FindPrevious(dragHit.id);
	int nextId = FindNext(dragHit.id);
	int index = scene.FindClip(dragHit.id);
	if (index >= 0)
	{
		double old = scene.clips[(size_t)index].startSeconds;
		double length = scene.clips[(size_t)index].durationSeconds;
		EditorTimelineClip* previous = index > 0 ? &scene.clips[(size_t)index - 1] : nullptr;
		EditorTimelineClip* next = index + 1 < (int)scene.clips.size() ? &scene.clips[(size_t)index + 1] : nullptr;
		double earliest = previous == nullptr ? (isMagnetOn ? old : 0.0) : previousId != 0 ? previous->startSeconds + shortest : previous->GetEndSeconds();
		double latest = next == nullptr ? (isMagnetOn && previous == nullptr ? old : 1000000.0) : nextId != 0 ? next->GetEndSeconds() - shortest - length : next->startSeconds - length;
		if (isMagnetOn && next != nullptr && previous == nullptr)
			latest = old;
		seconds = std::max(earliest, std::min(std::max(earliest, latest), seconds));

		/* The first time shows how far the files of the neighbors reach, the second time all of them agree. */
		EditorTimelineClip oldPrevious = previous != nullptr ? *previous : EditorTimelineClip();
		EditorTimelineClip oldNext = next != nullptr ? *next : EditorTimelineClip();
		for (int i = 0; i < 3; i++)
		{
			if (previousId != 0)
			{
				*previous = oldPrevious;
				TrimClipEnd(*previous, seconds - previous->startSeconds);
				seconds = previous->GetEndSeconds();
			}
			if (nextId != 0)
			{
				*next = oldNext;
				TrimClipStart(*next, seconds + length - next->startSeconds);
				seconds = next->startSeconds - length;
			}
		}
		scene.clips[(size_t)index].startSeconds = seconds;
		for (EditorTimelineClip* clip : { &scene.clips[(size_t)index], next })
		{
			if (clip != nullptr && clip->look.transition != LookTransition::None)
				clip->look.transitionSeconds = std::min(clip->look.transitionSeconds, (float)GetLongestTransition(*clip));
		}
		return;
	}

	TimelineItem* item = scene.FindItem(dragHit.id);
	TimelineItem* previous = scene.FindItem(previousId);
	TimelineItem* next = scene.FindItem(nextId);
	if (item == nullptr)
		return;

	double earliest = 0.0;
	double latest = 1000000.0;
	for (const TimelineItem& other : scene.items)
	{
		if (other.id == item->id || Scene::GetLaneOf(other) != Scene::GetLaneOf(*item))
			continue;
		if (other.GetEndSeconds() <= item->startSeconds + 0.02)
			earliest = std::max(earliest, other.id == previousId ? other.startSeconds + shortest : other.GetEndSeconds());
		if (other.startSeconds >= item->GetEndSeconds() - 0.02)
			latest = std::min(latest, (other.id == nextId ? other.GetEndSeconds() - shortest : other.startSeconds) - item->durationSeconds);
	}
	bool hasNextFile = next != nullptr && next->asset != nullptr && next->asset->info.mediaType != MediaType::Image;
	if (previous != nullptr)
		latest = std::min(latest, previous->startSeconds + previous->GetLongestDuration());
	if (hasNextFile)
		earliest = std::max(earliest, next->startSeconds - next->sourceStart / next->settings.speed - item->durationSeconds);
	seconds = std::max(earliest, std::min(latest, seconds));
	double moved = seconds - item->startSeconds;
	item->startSeconds = seconds;
	if (previous != nullptr)
		previous->durationSeconds = seconds - previous->startSeconds;
	if (next != nullptr)
	{
		double end = next->GetEndSeconds();
		if (hasNextFile)
			next->sourceStart = std::max(0.0, next->sourceStart + moved * next->settings.speed);
		next->startSeconds = item->GetEndSeconds();
		next->durationSeconds = end - next->startSeconds;
		next->ShiftContents(moved);
	}
}

/* The player shows the first or the last picture of what's being cut. */
void QuickCut::EditorTimeline::ReportTrim()
{
	double start = 0.0;
	double duration = 0.0;
	int lane = 0;
	if (onTrimmed == nullptr || GetSpanOf(dragHit.id, start, duration, lane) == false)
		return;

	if (dragMode == DragMode::Slip)
		onTrimmed(start + 0.001, start + duration - 0.034);
	else if (dragMode == DragMode::Slide)
	{
		/* The pictures on the other sides of the two cuts, those of the clip itself don't change. */
		int previous = FindPrevious(dragHit.id);
		int next = FindNext(dragHit.id);
		double before = previous != 0 ? start - 0.034 : start + 0.001;
		double behind = next != 0 ? start + duration + 0.001 : start + duration - 0.034;
		onTrimmed(before, behind);
	}
	else
		onTrimmed(dragHit.part == Part::Start ? start + 0.001 : start + duration - 0.034, -1.0);
}




const QuickCut::ClipSettings* QuickCut::EditorTimeline::FindSound(int id) const
{
	int index = scene.FindClip(id);
	const TimelineItem* item = index < 0 ? scene.FindItem(id) : nullptr;
	return index >= 0 ? &scene.clips[(size_t)index].settings : item != nullptr ? &item->settings : nullptr;
}

/* Only where the pointer is and on what's selected, otherwise the waves would be hard to see. */
bool QuickCut::EditorTimeline::AreSoundHandlesShown(int id, const Rect& area) const
{
	if (tool != TimelineTool::Select || area.width < 64.0f || area.height < 28.0f)
		return false;
	return IsSelected(id) || hotHit.id == id || (dragMode == DragMode::Sound && dragHit.id == id);
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetSoundArea(const Rect& area)
{
	return Rect(area.x, area.y + 17.0f, area.width, std::max(6.0f, area.height - 20.0f));
}

/* A clip has its sound below the picture, both are one piece. How they share the height is chosen in the menu of the track, the name always has its place. */
LightWinUI3::Rect QuickCut::EditorTimeline::GetPicturePart(int lane, bool hasPicture, bool hasSound, const Rect& span) const
{
	if (hasPicture == false || hasSound == false)
		return span;
	float share = std::max(0.1f, std::min(1.0f, scene.GetLane(lane).wavePercent / 100.0f));
	return Rect(span.x, span.y, span.width, std::max(16.0f, std::floor(span.height * (1.0f - share))));
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetPicturePart(const EditorTimelineClip& clip, const Rect& span) const
{
	return GetPicturePart(0, clip.HasPicture(), clip.HasSound(), span);
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetPicturePart(const TimelineItem& item, const Rect& span) const
{
	return GetPicturePart(Scene::GetLaneOf(item), item.kind == TimelineItemKind::Clip, item.HasSound(), span);
}

/* It's laid out like every other sound. The place of the name is behind the picture, the name is already there. */
LightWinUI3::Rect QuickCut::EditorTimeline::GetSoundPart(const EditorTimelineClip& clip, const Rect& span) const
{
	if (clip.HasPicture() == false)
		return span;
	float top = GetPicturePart(clip, span).Bottom() - 14.0f;
	return Rect(span.x, top, span.width, span.Bottom() - top);
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetSoundPart(const TimelineItem& item, const Rect& span) const
{
	if (item.kind != TimelineItemKind::Clip)
		return span;
	float top = GetPicturePart(item, span).Bottom() - 14.0f;
	return Rect(span.x, top, span.width, span.Bottom() - top);
}

/* Without a fade the handle still has to be beside the edge, so both can be taken. */
float QuickCut::EditorTimeline::GetFadeX(const Rect& area, const ClipSettings& settings, bool isIn) const
{
	float length = std::max(9.0f, (float)((isIn ? settings.fadeInSeconds : settings.fadeOutSeconds) * pixelsPerSecond));
	length = std::min(length, area.width - 9.0f);
	return isIn ? area.x + length : area.Right() - length;
}

/* The original volume is at a third from the top, silence at the bottom. */
float QuickCut::EditorTimeline::ToVolumeY(const Rect& area, float volume)
{
	Rect inside = GetSoundArea(area);
	return inside.y + inside.height * (volume >= 0.0f ? originalPart * (1.0f - volume / 20.0f) : originalPart + (1.0f - originalPart) * std::min(1.0f, -volume / 60.0f));
}

float QuickCut::EditorTimeline::GetVolumeY(const Rect& area, const ClipSettings& settings, float x) const
{
	return ToVolumeY(area, settings.isSoundChanged ? settings.Get(ClipProperty::Volume, (x - area.x) / pixelsPerSecond) : 0.0f);
}

float QuickCut::EditorTimeline::GetFadeAt(const Rect& area, const ClipSettings& settings, float x) const
{
	if (settings.isSoundChanged == false)
		return 1.0f;

	float fade = 1.0f;
	if (settings.fadeInSeconds > 0.01f)
		fade = std::min(1.0f, (float)((x - area.x) / pixelsPerSecond) / settings.fadeInSeconds);
	if (settings.fadeOutSeconds > 0.01f)
		fade = std::min(fade, (float)((area.Right() - x) / pixelsPerSecond) / settings.fadeOutSeconds);
	return std::sin(std::max(0.0f, fade) * 1.5707963f); // The same curve that's heard.
}

float QuickCut::EditorTimeline::ToVolume(const Rect& area, float y)
{
	Rect inside = GetSoundArea(area);
	float part = std::max(0.0f, std::min(1.0f, (y - inside.y) / inside.height));
	float volume = part <= originalPart ? (1.0f - part / originalPart) * 20.0f : -(part - originalPart) / (1.0f - originalPart) * 60.0f;
	volume = std::round(volume * 2.0f) / 2.0f;
	return std::fabs(volume) < 1.6f ? 0.0f : volume; // The original volume is easy to find again.
}

void QuickCut::EditorTimeline::DragSound(Point point)
{
	dragPoint = point;
	if (isDragMoved == false)
	{
		if (std::hypot(point.x - dragStart.x, point.y - dragStart.y) < 3.0f)
			return;

		isDragMoved = true;
		StartChange();
	}

	double start = 0.0;
	double duration = 0.0;
	int key = 0;
	int index = scene.FindClip(dragHit.id);
	TimelineItem* item = scene.FindItem(dragHit.id);
	const Lane* lane = FindLane(dragHit.lane);
	if ((index < 0 && item == nullptr) || lane == nullptr || GetSpanOf(dragHit.id, start, duration, key) == false)
		return;

	ClipSettings& settings = index >= 0 ? scene.clips[(size_t)index].settings : item->settings;
	int oldIndex = dragScene.FindClip(dragHit.id);
	const ClipSettings& old = oldIndex >= 0 ? dragScene.clips[(size_t)oldIndex].settings : dragScene.FindItem(dragHit.id)->settings;
	settings.isSoundChanged = true;
	if (dragHit.part == Part::Volume)
	{
		/* A volume with keyframes is moved as a whole. */
		Rect area = GetSpan(start, duration, lane->bounds);
		area = item != nullptr ? GetSoundPart(*item, area) : GetSoundPart(scene.clips[(size_t)index], area);
		float before = old.Get(ClipProperty::Volume, ToSeconds(dragStart.x) - start);
		float difference = ToVolume(area, point.y - dragStart.y + ToVolumeY(area, before)) - before;
		const ClipPropertyInfo& info = GetClipPropertyInfo(ClipProperty::Volume);
		auto limit = [&info](float value) { return std::max(info.minimum, std::min(info.maximum, value)); };
		const std::vector<Keyframe>* track = old.keyframes.GetTrack((int)ClipProperty::Volume);
		if (track == nullptr)
			settings.values[(size_t)ClipProperty::Volume] = limit(before + difference);
		for (size_t i = 0; track != nullptr && i < track->size(); i++)
			settings.keyframes.Set((int)ClipProperty::Volume, (*track)[i].seconds, limit((*track)[i].value + difference));
	}
	else
	{
		/* Both together can't be longer than the clip. */
		bool isIn = dragHit.part == Part::FadeIn;
		double other = isIn ? settings.fadeOutSeconds : settings.fadeInSeconds;
		double seconds = (isIn ? ToSeconds(point.x) - start : start + duration - ToSeconds(point.x)) - dragOffset;
		seconds = std::max(0.0, std::min(duration - other, seconds));
		(isIn ? settings.fadeInSeconds : settings.fadeOutSeconds) = seconds < 0.05 ? 0.0f : (float)(std::round(seconds * 20.0) / 20.0);
	}
	Invalidate();
	ReportChange(false);
}




void QuickCut::EditorTimeline::TrimTo(double seconds)
{
	scene.clips = dragScene.clips;
	scene.items = dragScene.items;
	int index = scene.FindClip(dragHit.id);
	bool isStart = dragHit.part == Part::Start;
	const double shortest = 0.1;
	if (index >= 0)
	{
		EditorTimelineClip& clip = scene.clips[(size_t)index];
		double end = clip.GetEndSeconds();
		if (isStart)
		{
			double earliest = isMagnetOn == false && index > 0 ? scene.clips[(size_t)index - 1].GetEndSeconds() : isMagnetOn ? -1000000.0 : 0.0;
			seconds = std::max(earliest, std::min(end - shortest, seconds));
			TrimClipStart(clip, seconds - clip.startSeconds);
		}
		else
		{
			seconds = std::max(clip.startSeconds + shortest, seconds);
			if (isMagnetOn == false && index + 1 < (int)scene.clips.size())
				seconds = std::min(seconds, scene.clips[(size_t)index + 1].startSeconds);
			TrimClipEnd(clip, seconds - clip.startSeconds);
			if (isMagnetOn)
				scene.CloseGaps();
		}
		MoveLinkedItems(dragScene, scene, links);
		return;
	}

	TimelineItem* item = scene.FindItem(dragHit.id);
	if (item == nullptr)
		return;

	double end = item->GetEndSeconds();
	double earliest = 0.0;
	double latest = 1000000.0;
	for (const TimelineItem& other : scene.items)
	{
		if (other.id == item->id || Scene::GetLaneOf(other) != Scene::GetLaneOf(*item))
			continue;
		if (other.GetEndSeconds() <= item->startSeconds + 0.001)
			earliest = std::max(earliest, other.GetEndSeconds());
		if (other.startSeconds >= end - 0.001)
			latest = std::min(latest, other.startSeconds);
	}

	if (isStart == false)
	{
		item->durationSeconds = std::max(shortest, std::min(std::min(latest, seconds) - item->startSeconds, item->GetLongestDuration()));
		return;
	}

	bool hasFile = item->asset != nullptr && item->asset->info.mediaType != MediaType::Image;
	if (hasFile)
		earliest = std::max(earliest, item->startSeconds - item->sourceStart / item->settings.speed);
	seconds = std::max(earliest, std::min(end - shortest, seconds));
	double moved = seconds - item->startSeconds;
	if (hasFile)
		item->sourceStart = std::max(0.0, item->sourceStart + moved * item->settings.speed);
	item->startSeconds = seconds;
	item->durationSeconds = end - seconds;
	item->ShiftContents(moved);
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetMarqueeRect() const
{
	float left = std::min(dragStart.x, dragPoint.x);
	float top = std::min(dragStart.y, dragPoint.y);
	return Rect(left, top, std::fabs(dragPoint.x - dragStart.x), std::fabs(dragPoint.y - dragStart.y));
}

/* Everything the frame touches, on the unlocked tracks, from left to right. */
std::vector<int> QuickCut::EditorTimeline::GetMarqueeSelection(const Rect& area) const
{
	std::vector<int> ids;
	if (area.width <= 0.0f || area.height <= 0.0f)
		return ids;

	auto touches = [&](const Rect& span)
	{
		return span.x < area.Right() && span.Right() > area.x && span.y < area.Bottom() && span.Bottom() > area.y;
	};
	const Lane* main = FindLane(0);
	if (main != nullptr && scene.GetLane(0).isLocked == false)
	{
		for (const EditorTimelineClip& clip : scene.clips)
		{
			if (touches(GetSpan(clip.startSeconds, clip.durationSeconds, main->bounds)))
				ids.push_back(clip.id);
		}
	}
	for (const TimelineItem& item : scene.items)
	{
		int key = Scene::GetLaneOf(item);
		const Lane* lane = FindLane(key);
		if (lane != nullptr && scene.GetLane(key).isLocked == false && touches(GetSpan(item.startSeconds, item.durationSeconds, lane->bounds)))
			ids.push_back(item.id);
	}
	return ids;
}

void QuickCut::EditorTimeline::UpdateMarquee(Point point)
{
	dragPoint = point;
	if (isDragMoved == false)
	{
		if (std::hypot(point.x - dragStart.x, point.y - dragStart.y) < 4.0f)
			return;

		isDragMoved = true;
	}

	/* Near the edges the timeline scrolls along, so the frame can reach further. */
	if (isFitted == false && point.x > GetTrackLeft() + GetTrackWidth() - 16.0f)
		SetScroll(scrollSeconds + 12.0 / pixelsPerSecond);
	else if (isFitted == false && point.x < GetTrackLeft() + 8.0f)
		SetScroll(scrollSeconds - 12.0 / pixelsPerSecond);

	std::vector<int> ids = isMarqueeAdditive ? marqueeBaseSelection : std::vector<int>();
	for (int id : GetMarqueeSelection(GetMarqueeRect()))
	{
		if (std::find(ids.begin(), ids.end(), id) == ids.end())
			ids.push_back(id);
	}
	if (ids != GetSelection() || (ids.empty() && selectedTransition != 0))
		SelectMany(ids);
	Invalidate();
}

/* The frame around what's being selected with the tool Select. */
void QuickCut::EditorTimeline::PaintMarquee(Graphics& graphics)
{
	if (dragMode != DragMode::Marquee || isDragMoved == false)
		return;

	Rect area = GetMarqueeRect();
	if (area.width < 1.0f || area.height < 1.0f)
		return;

	const Palette& palette = GetPalette();
	Color border = palette.textPrimary.WithAlpha(180);
	graphics.FillRectangle(palette.textPrimary.WithAlpha(36), area);
	graphics.FillRectangle(border, Rect(area.x, area.y, area.width, 1.0f));
	graphics.FillRectangle(border, Rect(area.x, area.Bottom() - 1.0f, area.width, 1.0f));
	graphics.FillRectangle(border, Rect(area.x, area.y, 1.0f, area.height));
	graphics.FillRectangle(border, Rect(area.Right() - 1.0f, area.y, 1.0f, area.height));
}

void QuickCut::EditorTimeline::DragTo(Point point)
{
	dragPoint = point;
	if (isDragMoved == false)
	{
		if (std::hypot(point.x - dragStart.x, point.y - dragStart.y) < 4.0f)
			return;

		isDragMoved = true;
		if (dragMode == DragMode::Trim || dragMode == DragMode::Slip || dragMode == DragMode::Slide)
			StartChange();
	}

	if (dragMode == DragMode::Slip)
	{
		SlipBy((point.x - dragStart.x) / pixelsPerSecond);
		ReportTrim();
		Invalidate();
		ReportChange(false);
		return;
	}

	/* Near the edges the timeline scrolls along. */
	if (isFitted == false && point.x > GetTrackLeft() + GetTrackWidth() - 16.0f)
		SetScroll(scrollSeconds + 12.0 / pixelsPerSecond);
	else if (isFitted == false && point.x < GetTrackLeft() + 8.0f)
		SetScroll(scrollSeconds - 12.0 / pixelsPerSecond);

	double seconds = ToSeconds(point.x) - dragOffset;
	if (dragMode == DragMode::Trim)
	{
		double snapped = Snap(seconds, dragHit.id);
		wantedSeconds = snapped;
		if (dragHit.part == Part::Cut)
			MoveCut(snapped);
		else
			TrimTo(snapped);
		UpdateLanes();
		ReportTrim();
		Invalidate();
		ReportChange(false);
		return;
	}

	/* Either end can hold on to something, the closer one wins. */
	double snappedStart = Snap(seconds, dragHit.id);
	double lineStart = snappedAt;
	double snappedEnd = Snap(seconds + dropDuration, dragHit.id) - dropDuration;
	double lineEnd = snappedAt;
	bool isStartCloser = lineStart >= 0.0 && (lineEnd < 0.0 || std::fabs(snappedStart - seconds) <= std::fabs(snappedEnd - seconds));
	seconds = isStartCloser ? snappedStart : lineEnd >= 0.0 ? snappedEnd : seconds;
	snappedAt = isStartCloser ? lineStart : lineEnd;
	if (dragMode == DragMode::Slide)
	{
		wantedSeconds = seconds;
		SlideTo(seconds);
		MoveLinkedItems(dragScene, scene, links);
		UpdateLanes();
		ReportTrim();
		Invalidate();
		ReportChange(false);
		return;
	}

	const TimelineItem* item = scene.FindItem(dragHit.id);
	int clipIndex = scene.FindClip(dragHit.id);
	bool canBeMain = item == nullptr ? (clipIndex < 0 || scene.clips[(size_t)clipIndex].HasPicture()) : item->kind == TimelineItemKind::Clip;
	drop = FindDrop(point, seconds, dropDuration, canBeMain, dragHit.id);
	if (clipIndex >= 0 && scene.clips[(size_t)clipIndex].HasPicture() == false && drop.isMain == false)
	{
		/* A sound from the main track goes to a lane for sounds. */
		drop.layer = 0;
		drop.isNewLayer = FindLane(Scene::soundLanes) == nullptr;
	}
	Invalidate();
}




int QuickCut::EditorTimeline::MarkerAt(Point point) const
{
	if (point.y < toolbarHeight || point.y > toolbarHeight + rulerHeight + 2.0f)
		return -1;

	for (int i = (int)scene.markers.size() - 1; i >= 0; i--)
	{
		if (std::fabs(ToX(scene.markers[(size_t)i].seconds) - point.x) < 7.0f)
			return i;
	}
	return -1;
}

void QuickCut::EditorTimeline::ShowMarkerMenu(int index, Point windowPoint)
{
	static const wchar_t* const names[markerColorCount] = { L"Turquoise", L"Red", L"Orange", L"Green", L"Violet", L"Pink" };
	auto change = [this](const std::function<void()>& apply)
	{
		StartChange();
		apply();
		Invalidate();
		ReportChange(true);
	};
	std::vector<MenuItem> menu;
	menu.push_back(MenuItem::Create(Tr(L"Name..."), [this, index, windowPoint]() { if (onMarkerNamed) onMarkerNamed(index, windowPoint); }));
	menu.push_back(MenuItem::Create(Tr(L"Chapters for YouTube..."), [this]() { if (onChapters) onChapters(); }));
	menu.push_back(MenuItem::Separator());
	for (int i = 0; i < markerColorCount; i++)
	{
		MenuItem entry = MenuItem::Create(Tr(names[i]), [this, change, index, i]() { change([this, index, i]() { if (index < (int)scene.markers.size()) scene.markers[(size_t)index].color = i; }); });
		entry.checkable = true;
		entry.checked = scene.markers[(size_t)index].color == i;
		menu.push_back(entry);
	}
	menu.push_back(MenuItem::Separator());
	menu.push_back(MenuItem::Create(Tr(L"Delete the marker"), [this, change, index]() { change([this, index]() { if (index < (int)scene.markers.size()) scene.markers.erase(scene.markers.begin() + index); }); }));
	menu.push_back(MenuItem::Create(Tr(L"Delete all markers"), [this, change]() { change([this]() { scene.markers.clear(); }); }));
	MenuPopup::Open(this, menu, windowPoint);
}

void QuickCut::EditorTimeline::UpdateHover(Point point)
{
	bool isInside = point.x >= GetTrackLeft() && point.x <= GetTrackLeft() + GetTrackWidth() && point.y > toolbarHeight && dragMode == DragMode::None;
	double seconds = -1.0;
	Hit hit = isInside && tool == TimelineTool::Split ? HitAt(point) : Hit();
	if (isInside && isAxisOn && ToSeconds(point.x) <= totalSeconds)
		seconds = ToSeconds(point.x);
	if (hit.id != 0 && hit.part != Part::Transition && hit.part != Part::TransitionEnd)
		seconds = Snap(ToSeconds(point.x), hit.id);
	snappedAt = -1.0;
	hoverLane = hit.lane;
	if (seconds == hoverSeconds)
		return;

	InvalidateStrip(hoverSeconds);
	hoverSeconds = seconds;
	InvalidateStrip(hoverSeconds);
	if (isAxisOn && onHovered)
		onHovered(seconds);
}

/* Around the cut between the two clips, as long as the transition. When that's only a few pixels it's shown around the cut. */
LightWinUI3::Rect QuickCut::EditorTimeline::GetTransitionBounds(const Lane& lane, double start, double duration, double seconds) const
{
	double length = std::min(seconds, duration * 0.95);
	Rect area = GetSpan(start - length * 0.5, length, lane.bounds);
	const float narrowest = 20.0f;
	if (area.width < narrowest)
		area = Rect(ToX(start) - narrowest * 0.5f, area.y, narrowest, area.height);
	return area;
}

LightWinUI3::Rect QuickCut::EditorTimeline::GetTransitionBounds(const EditorTimelineClip& clip) const
{
	const Lane* main = FindLane(0);
	return GetTransitionBounds(*main, clip.startSeconds, clip.durationSeconds, clip.look.transitionSeconds);
}

/* The place and the transition of a clip of the main track or of a picture clip on another one. */
bool QuickCut::EditorTimeline::GetTransitionInfo(int id, double& start, double& duration, float& seconds, LookTransition& transition, int& lane) const
{
	int index = id != 0 ? scene.FindClip(id) : -1;
	if (index >= 0)
	{
		const EditorTimelineClip& clip = scene.clips[(size_t)index];
		start = clip.startSeconds;
		duration = clip.durationSeconds;
		seconds = clip.look.transitionSeconds;
		transition = clip.look.transition;
		lane = 0;
		return true;
	}

	const TimelineItem* item = scene.FindItem(id);
	if (item == nullptr || item->kind != TimelineItemKind::Clip)
		return false;
	start = item->startSeconds;
	duration = item->durationSeconds;
	seconds = item->look.transitionSeconds;
	transition = item->look.transition;
	lane = Scene::GetLaneOf(*item);
	return true;
}

void QuickCut::EditorTimeline::DropDetachedTransitions()
{
	scene.ClearDetachedTransitions();
	if (selectedTransition != 0 && GetSelectedTransition() == nullptr && GetSelectedTransitionItem() == nullptr)
		selectedTransition = 0;
}

bool QuickCut::EditorTimeline::SetTransition(int id, LookTransition transition, float seconds)
{
	int index = id != 0 ? scene.FindClip(id) : -1;
	if (index >= 0)
	{
		EditorTimelineClip& clip = scene.clips[(size_t)index];
		clip.look.transition = transition;
		clip.look.transitionSeconds = std::max(0.1f, std::min((float)GetLongestTransition(clip), seconds));
		return true;
	}

	TimelineItem* item = scene.FindItem(id);
	if (item == nullptr || item->kind != TimelineItemKind::Clip)
		return false;
	item->look.transition = transition;
	item->look.transitionSeconds = std::max(0.1f, std::min((float)std::max(0.1, std::min(5.0, item->durationSeconds * 0.95)), seconds));
	return true;
}

void QuickCut::EditorTimeline::DragTransition(Point point)
{
	double start = 0.0;
	double duration = 0.0;
	float current = 0.0f;
	LookTransition transition = LookTransition::None;
	int lane = 0;
	if (GetTransitionInfo(dragHit.id, start, duration, current, transition, lane) == false || (isDragMoved == false && std::fabs(point.x - dragStart.x) < 3.0f))
		return;

	if (isDragMoved == false)
		StartChange();
	isDragMoved = true;
	/* The box is centered on the cut, so its right edge is half of the transition from the cut. */
	double seconds = 2.0 * ToSeconds(point.x) - dragOffset;
	seconds = std::max(0.1, std::min(std::max(0.1, std::min(5.0, duration * 0.95)), std::round(seconds * 20.0) / 20.0));
	if (std::fabs(seconds - current) < 0.0005)
		return;

	int index = scene.FindClip(dragHit.id);
	if (index >= 0)
		scene.clips[(size_t)index].look.transitionSeconds = (float)seconds;
	else if (TimelineItem* item = scene.FindItem(dragHit.id))
		item->look.transitionSeconds = (float)seconds;
	Invalidate();
	ReportChange(false);
	if (onSelectionChanged)
		onSelectionChanged(); // The settings show the new length.
}

/* The clip after the cut under the pointer takes the transition. Only cuts between two touching pictures can have one. */
int QuickCut::EditorTimeline::FindTransitionTarget(Point point) const
{
	if (point.x < GetTrackLeft() - 24.0f || point.x > GetTrackLeft() + GetTrackWidth() + 24.0f)
		return 0;

	int best = 0;
	float bestDistance = 1.0e9f;
	auto consider = [&](int id, double start, const Lane& lane)
	{
		if (point.y < lane.bounds.y - 12.0f || point.y > lane.bounds.Bottom() + 12.0f)
			return;
		float distance = std::fabs(point.x - ToX(start));
		if (distance < bestDistance)
		{
			bestDistance = distance;
			best = id;
		}
	};

	const Lane* main = FindLane(0);
	if (main != nullptr)
	{
		for (int i = 1; i < (int)scene.clips.size(); i++)
		{
			const EditorTimelineClip& clip = scene.clips[(size_t)i];
			const EditorTimelineClip& previous = scene.clips[(size_t)i - 1];
			if (clip.HasPicture() == false || previous.HasPicture() == false || std::fabs(previous.GetEndSeconds() - clip.startSeconds) >= 0.05)
				continue;
			consider(clip.id, clip.startSeconds, *main);
		}
	}

	std::map<int, std::vector<const TimelineItem*>> byLane;
	for (const TimelineItem& item : scene.items)
	{
		if (item.kind == TimelineItemKind::Clip && item.asset != nullptr)
			byLane[Scene::GetLaneOf(item)].push_back(&item);
	}
	for (const std::pair<const int, std::vector<const TimelineItem*>>& group : byLane)
	{
		const Lane* lane = FindLane(group.first);
		if (lane == nullptr)
			continue;
		std::vector<const TimelineItem*> sorted = group.second;
		std::sort(sorted.begin(), sorted.end(), [](const TimelineItem* a, const TimelineItem* b) { return a->startSeconds < b->startSeconds; });
		for (size_t i = 1; i < sorted.size(); i++)
		{
			if (std::fabs(sorted[i - 1]->GetEndSeconds() - sorted[i]->startSeconds) >= 0.05)
				continue;
			consider(sorted[i]->id, sorted[i]->startSeconds, *lane);
		}
	}
	return best;
}

/* A transition that's already on the timeline is pulled to another cut. The change is made when it's dropped. */
void QuickCut::EditorTimeline::DragTransitionMove(Point point)
{
	if (isDragMoved == false)
	{
		if (std::hypot(point.x - dragStart.x, point.y - dragStart.y) < 4.0f)
			return;
		isDragMoved = true;
	}
	dragPoint = point;
	transitionDropClip = FindTransitionTarget(point);
	transitionDropName = Tr(GetLookTransitionName(transitionDragValue));
	Invalidate();
}




/* The list of media is dragged over the timeline: shows where a file would go. */
bool QuickCut::EditorTimeline::ShowMediaDrop(Point point, const std::wstring& name, double durationSeconds, bool isSound)
{
	if (GetLocalBounds().Contains(point) == false || point.y < toolbarHeight)
	{
		CancelMediaDrop();
		return false;
	}

	dropName = name;
	dropDuration = durationSeconds;
	isSoundDropped = isSound;
	dragPoint = point;
	double seconds = Snap(std::max(0.0, ToSeconds(point.x) - std::min(durationSeconds * 0.5, 20.0 / pixelsPerSecond)), 0);
	drop = FindDrop(point, seconds, durationSeconds, true, 0);
	if (isSound)
	{
		/* The main track only takes pictures, so sounds always go to a lane of their own. */
		int desired = 0;
		for (const Lane& lane : lanes)
		{
			if (lane.key >= Scene::soundLanes && point.y >= lane.bounds.y - laneGap && point.y <= lane.bounds.Bottom() + laneGap)
			{
				desired = lane.key - Scene::soundLanes;
				break;
			}
		}
		TimelineItem item;
		item.kind = TimelineItemKind::Sound;
		item.startSeconds = drop.startSeconds;
		item.durationSeconds = durationSeconds;
		drop.isMain = false;
		drop.layer = scene.FindFreeLayer(item, desired);
		drop.isNewLayer = FindLane(Scene::soundLanes + drop.layer) == nullptr;
	}
	Invalidate();
	return true;
}

bool QuickCut::EditorTimeline::DropMedia(EditorTimelineClip clip, int newId)
{
	if (drop.isValid == false)
		return false;

	clip.id = newId;
	DropTarget target = drop;
	if (target.isMain && clip.HasPicture() == false)
	{
		/* Safety for a sound that came where only pictures may be. */
		target.isMain = false;
		target.layer = 0;
	}
	CancelMediaDrop();
	StartChange();

	/* The new clip is put somewhere first and then moved like any other. */
	if (target.isMain)
	{
		clip.startSeconds = 1000000.0;
		scene.clips.push_back(clip);
	}
	else
	{
		TimelineItem item = ToItem(clip);
		item.layer = 1000;
		item.startSeconds = 1000000.0;
		scene.items.push_back(item);
	}
	dragHit = { newId, Part::Body, 0 };
	drop = target;
	ApplyDrop();
	drop = DropTarget();
	dragHit = Hit();
	UpdateView();
	Select(newId);
	ReportChange(true);
	return true;
}

void QuickCut::EditorTimeline::CancelMediaDrop()
{
	if (drop.isValid == false)
		return;

	drop = DropTarget();
	dropName.clear();
	snappedAt = -1.0;
	Invalidate();
}

/* A transition is pulled from the list to a cut of the main track: shows the cut it would take. */
bool QuickCut::EditorTimeline::ShowTransitionDrop(Point point, LookTransition transition, const std::wstring& name)
{
	int target = 0;
	if (GetLocalBounds().Contains(point) && point.y >= toolbarHeight)
		target = FindTransitionTarget(point);

	bool wasShown = transitionDropClip != 0 || transitionDragFrom != 0;
	transitionDropClip = target;
	transitionDragFrom = 0;
	transitionDragValue = transition;
	transitionDragSeconds = 0.6f;
	transitionDropName = name;
	dragPoint = point;
	if (wasShown || target != 0)
		Invalidate();
	return target != 0;
}

bool QuickCut::EditorTimeline::DropTransition(LookTransition transition)
{
	int target = transitionDropClip;
	transitionDropClip = 0;
	transitionDropName.clear();
	Invalidate();
	double start = 0.0;
	double duration = 0.0;
	float seconds = 0.6f;
	LookTransition old = LookTransition::None;
	int lane = 0;
	if (target == 0 || GetTransitionInfo(target, start, duration, seconds, old, lane) == false || scene.GetLane(lane).isLocked)
		return false;

	StartChange();
	float chosen = std::max(0.1f, std::min((float)std::max(0.1, std::min(5.0, duration * 0.95)), seconds > 0.0f ? seconds : 0.6f));
	SetTransition(target, transition, chosen);
	if (transition != LookTransition::None)
	{
		GetTransitionInfo(target, start, duration, seconds, old, lane);
		SelectTransition(target);
		SetPlayheadSeconds(start);
	}
	else if (selectedTransition == target)
		Select(0);
	ReportChange(true);
	return true;
}

void QuickCut::EditorTimeline::CancelTransitionDrop()
{
	if (transitionDropClip == 0 && transitionDragFrom == 0 && transitionDropName.empty())
		return;

	transitionDropClip = 0;
	transitionDragFrom = 0;
	transitionDropName.clear();
	Invalidate();
}

/* The clip or adjustment layer under the pointer that an effect can be put on. */
int QuickCut::EditorTimeline::FindEffectTarget(Point point) const
{
	if (point.x < GetTrackLeft() - 6.0f || point.x > GetTrackLeft() + GetTrackWidth() || point.y < GetLanesTop() - 2.0f)
		return 0;

	for (const Lane& lane : lanes)
	{
		if (point.y < lane.bounds.y || point.y > lane.bounds.Bottom())
			continue;
		if (lane.key == 0)
		{
			for (const EditorTimelineClip& clip : scene.clips)
			{
				if (clip.HasPicture() == false || clip.asset == nullptr)
					continue;
				if (point.x >= ToX(clip.startSeconds) && point.x <= ToX(clip.GetEndSeconds()))
					return clip.id;
			}
			return 0;
		}
		if (lane.key >= Scene::soundLanes)
			return 0;

		for (const TimelineItem& item : scene.items)
		{
			if (Scene::GetLaneOf(item) != lane.key || (item.kind != TimelineItemKind::Clip && item.kind != TimelineItemKind::Adjustment))
				continue;
			if (item.kind == TimelineItemKind::Clip && item.asset == nullptr)
				continue;
			if (point.x >= ToX(item.startSeconds) && point.x <= ToX(item.GetEndSeconds()))
				return item.id;
		}
		return 0;
	}
	return 0;
}

/* An effect is pulled from the list to a clip: shows the clip it would take. */
bool QuickCut::EditorTimeline::ShowEffectDrop(Point point, const std::wstring& name)
{
	int target = 0;
	if (GetLocalBounds().Contains(point) && point.y >= toolbarHeight)
		target = FindEffectTarget(point);

	bool wasShown = effectDropId != 0 || effectDropName.empty() == false;
	effectDropId = target;
	effectDropName = name;
	dragPoint = point;
	if (wasShown || target != 0)
		Invalidate();
	return target != 0;
}

int QuickCut::EditorTimeline::TakeEffectDropTarget()
{
	int target = effectDropId;
	if (effectDropId == 0 && effectDropName.empty())
		return 0;

	effectDropId = 0;
	effectDropName.clear();
	Invalidate();
	return target;
}

void QuickCut::EditorTimeline::CancelEffectDrop()
{
	if (effectDropId == 0 && effectDropName.empty())
		return;

	effectDropId = 0;
	effectDropName.clear();
	Invalidate();
}

/* Texts and stickers go to a picture lane at a time, sounds to a sound lane, like files from the media list. */
bool QuickCut::EditorTimeline::ShowItemDrop(Point point, TimelineItemKind kind, const std::wstring& name, double durationSeconds)
{
	if (kind == TimelineItemKind::Sound)
		return ShowMediaDrop(point, name, durationSeconds, true);

	if (GetLocalBounds().Contains(point) == false || point.y < toolbarHeight || point.x < GetTrackLeft() - 12.0f)
	{
		CancelMediaDrop();
		return false;
	}

	/* The sound lanes only take sounds. */
	for (const Lane& lane : lanes)
	{
		if (lane.key >= Scene::soundLanes && point.y >= lane.bounds.y - laneGap && point.y <= lane.bounds.Bottom() + laneGap)
		{
			CancelMediaDrop();
			return false;
		}
	}

	dropName = name;
	dropDuration = durationSeconds;
	isSoundDropped = false;
	dragPoint = point;
	double seconds = Snap(std::max(0.0, ToSeconds(point.x) - std::min(durationSeconds * 0.5, 20.0 / pixelsPerSecond)), 0);
	drop = FindDrop(point, seconds, durationSeconds, false, 0);

	/* On the main track or in the free room around it a text or a sticker goes in front of the picture, never behind it. */
	bool isOverLayer = false;
	for (const Lane& lane : lanes)
	{
		if (lane.key != 0 && lane.key < Scene::soundLanes && point.y >= lane.bounds.y - laneGap && point.y <= lane.bounds.Bottom() + laneGap)
		{
			isOverLayer = true;
			break;
		}
	}
	if (isOverLayer == false)
	{
		int highest = 0;
		for (const TimelineItem& other : scene.items)
		{
			if (other.kind != TimelineItemKind::Sound)
				highest = std::max(highest, other.layer);
		}
		drop.layer = highest + 1;
		drop.isNewLayer = FindLane(drop.layer) == nullptr;
	}
	Invalidate();
	return true;
}

/* Puts a text, a sticker or a sound that was dragged from the list at the place the preview showed. */
bool QuickCut::EditorTimeline::DropItem(TimelineItem item, int newId)
{
	if (drop.isValid == false || drop.isMain)
		return false;

	DropTarget target = drop;
	CancelMediaDrop();
	StartChange();
	item.id = newId;
	item.startSeconds = 1000000.0;
	item.layer = 1000;
	scene.items.push_back(item);
	dragHit = { newId, Part::Body, 0 };
	drop = target;
	ApplyDrop();
	drop = DropTarget();
	dragHit = Hit();
	UpdateView();
	Select(newId);
	ReportChange(true);
	return true;
}

void QuickCut::EditorTimeline::CancelTileDrop()
{
	CancelTransitionDrop();
	CancelEffectDrop();
	CancelMediaDrop();
}




QuickCut::KeyframeTracks* QuickCut::EditorTimeline::FindTracks(Scene& target, int id) const
{
	int index = id != 0 ? target.FindClip(id) : -1;
	if (index >= 0)
		return &target.clips[(size_t)index].settings.keyframes;

	TimelineItem* item = id != 0 ? target.FindItem(id) : nullptr;
	return item != nullptr ? &item->GetKeyframes() : nullptr;
}

/* Keyframes at the same time share a mark, whatever they change. */
std::vector<QuickCut::EditorTimeline::KeyframeMark> QuickCut::EditorTimeline::GetKeyframeMarks() const
{
	std::vector<KeyframeMark> marks;
	auto add = [&](int id, const KeyframeTracks& tracks, double start, double duration, int key, bool hasPicture, bool hasSound)
	{
		const Lane* lane = tracks.IsEmpty() ? nullptr : FindLane(key);
		if (lane == nullptr)
			return;

		Rect area = GetPicturePart(key, hasPicture, hasSound, lane->bounds);
		for (double seconds : tracks.GetTimes())
		{
			KeyframeMark mark;
			mark.id = id;
			mark.seconds = seconds;
			mark.center = Point(ToX(start + seconds), area.Bottom() - std::min(9.0f, area.height * 0.5f));
			if (seconds >= -0.01 && seconds <= duration + 0.01 && mark.center.x >= GetTrackLeft() - 4.0f && mark.center.x <= GetTrackLeft() + GetTrackWidth() + 4.0f)
				marks.push_back(mark);
		}
	};

	for (const EditorTimelineClip& clip : scene.clips)
		add(clip.id, clip.settings.keyframes, clip.startSeconds, clip.durationSeconds, 0, clip.HasPicture(), clip.HasSound());
	for (const TimelineItem& item : scene.items)
		add(item.id, item.GetKeyframes(), item.startSeconds, item.durationSeconds, Scene::GetLaneOf(item), item.kind == TimelineItemKind::Clip, item.HasSound());
	return marks;
}

QuickCut::EditorTimeline::KeyframeMark QuickCut::EditorTimeline::MarkAt(Point point) const
{
	KeyframeMark best;
	float distance = 7.0f;
	for (const KeyframeMark& mark : GetKeyframeMarks())
	{
		if (point.y < GetLanesTop() || std::fabs(mark.center.y - point.y) > 7.0f || std::fabs(mark.center.x - point.x) >= distance)
			continue;

		distance = std::fabs(mark.center.x - point.x);
		best = mark;
	}

	return best;
}

void QuickCut::EditorTimeline::DragMark(float x)
{
	if (isDragMoved == false)
	{
		if (std::fabs(x - dragStart.x) < 3.0f)
			return;

		isDragMoved = true;
		StartChange();
	}

	double start = 0.0;
	double duration = 0.0;
	int lane = 0;
	KeyframeTracks* tracks = FindTracks(scene, draggedMark.id);
	KeyframeTracks* original = FindTracks(dragScene, draggedMark.id);
	if (tracks == nullptr || original == nullptr || GetSpanOf(draggedMark.id, start, duration, lane) == false)
		return;

	double seconds = draggedMark.seconds + (x - dragStart.x) / pixelsPerSecond;
	if (isSnapOn && std::fabs(start + seconds - playheadSeconds) * pixelsPerSecond < 7.0)
		seconds = playheadSeconds - start;
	*tracks = *original;
	tracks->Move(draggedMark.seconds, std::max(0.0, std::min(duration, seconds)));
	Invalidate();
	ReportChange(false);
}

/* The window with the curve between this keyframe and the next one. Every value that moves there can have a curve of its own. */
void QuickCut::EditorTimeline::ShowCurve(int id, double seconds, Point windowPoint)
{
	const KeyframeTracks* tracks = FindTracks(scene, id);
	if (tracks == nullptr || window == nullptr)
		return;

	std::vector<int> properties = tracks->GetMovingProperties(seconds);
	if (properties.empty())
		return;

	const TimelineItem* item = scene.FindItem(id);
	bool isText = item != nullptr && item->HasSettings() == false;
	std::vector<CurveChoice> choices;
	if (properties.size() > 1)
		choices.push_back({ -1, Tr(L"All values together"), GetEasingCurve(*tracks->FindKeyframe(properties.front(), seconds)) });
	for (int property : properties)
	{
		std::wstring name = isText ? GetItemPropertyInfo((ItemProperty)property).name : GetClipPropertyInfo((ClipProperty)property).name;
		bool isPlace = name == L"X" || name == L"Y";
		choices.push_back({ property, isPlace ? Tr(L"Position") + L" " + name : Tr(name.c_str()), GetEasingCurve(*tracks->FindKeyframe(property, seconds)) });
	}

	std::unique_ptr<EditorCurvePopup> popup = std::make_unique<EditorCurvePopup>(choices);
	popup->onCurveChanged = [this, id, seconds](int property, const EasingCurve& curve, bool isStarting, bool isDone)
	{
		if (isStarting)
			StartChange();
		KeyframeTracks* changed = FindTracks(scene, id);
		if (changed == nullptr)
			return;

		for (int moving : changed->GetMovingProperties(seconds))
		{
			if (property < 0 || moving == property)
				changed->SetEasing(moving, seconds, KeyframeEasing::Custom, curve);
		}
		Invalidate();
		ReportChange(isDone);
	};
	Point position = popup->GetPositionInside(window, windowPoint);
	window->OpenPopup(std::move(popup), position, this);
}

/* The menu of a keyframe: how the values go on from it to the next one. */
bool QuickCut::EditorTimeline::OnContextMenu(Point windowPoint)
{
	Point point = WindowToLocal(windowPoint);
	int marker = MarkerAt(point);
	if (marker >= 0)
	{
		ShowMarkerMenu(marker, windowPoint);
		return true;
	}
	KeyframeMark mark = MarkAt(point);
	KeyframeTracks* tracks = FindTracks(scene, mark.id);
	if (tracks == nullptr)
	{
		Hit hit = HitAt(point);
		if (hit.part == Part::Transition || hit.part == Part::TransitionEnd)
			SelectTransition(hit.id);
		else if (hit.id != 0 && IsSelected(hit.id) == false)
			Select(hit.id);
		if (point.y > toolbarHeight + rulerHeight && onMenu)
			onMenu(windowPoint);
		return true;
	}

	auto change = [this, mark](const std::function<void(KeyframeTracks&)>& apply)
	{
		StartChange();
		KeyframeTracks* changed = FindTracks(scene, mark.id);
		if (changed != nullptr)
			apply(*changed);
		Invalidate();
		ReportChange(true);
	};

	std::vector<MenuItem> menu;
	KeyframeEasing current = tracks->GetEasingAt(mark.seconds);
	for (int i = 0; i < (int)KeyframeEasing::Custom; i++)
	{
		KeyframeEasing easing = (KeyframeEasing)i;
		MenuItem entry = MenuItem::Create(Tr(GetKeyframeEasingName(easing)), [change, mark, easing]() { change([&](KeyframeTracks& changed) { changed.SetEasingAt(mark.seconds, easing); }); });
		entry.checkable = true;
		entry.checked = easing == current;
		menu.push_back(entry);
	}
	MenuItem own = MenuItem::Create(Tr(L"Own curve..."), [this, mark, windowPoint]() { ShowCurve(mark.id, mark.seconds, windowPoint); });
	own.checkable = true;
	own.checked = current == KeyframeEasing::Custom;
	own.enabled = tracks->GetMovingProperties(mark.seconds).empty() == false;
	menu.push_back(own);
	menu.push_back(MenuItem::Separator());
	menu.push_back(MenuItem::Create(Tr(L"Remove the keyframe"), [change, mark]() { change([&](KeyframeTracks& changed) { changed.RemoveAt(mark.seconds); }); }));
	MenuPopup::Open(this, menu, windowPoint);
	return true;
}




void QuickCut::EditorTimeline::PaintLabel(Graphics& graphics, const Rect& area, const std::wstring& text)
{
	/* The name stays in sight while a long clip is scrolled. */
	float left = std::max(area.x, 0.0f);
	if (area.Right() - left > 24.0f)
		graphics.DrawText(text, Typography::GetFont(TextStyle::Caption), Rect(left + 6.0f, area.y, area.Right() - left - 10.0f, area.height), Color::FromArgb(255, 255, 255, 255));
}

void QuickCut::EditorTimeline::PaintToolbar(Graphics& graphics, Color surface)
{
	static const EditorGlyph glyphs[(int)TimelineCommand::Count] =
	{
		EditorGlyph::Add, EditorGlyph::Cursor, EditorGlyph::Undo, EditorGlyph::Redo, EditorGlyph::Split, EditorGlyph::TrimLeft, EditorGlyph::TrimRight, EditorGlyph::Trash, EditorGlyph::Marker,
		EditorGlyph::Crop, EditorGlyph::Edit, EditorGlyph::Captions, EditorGlyph::Scenes, EditorGlyph::AutoAdjust, EditorGlyph::Enhance, EditorGlyph::ExtractSound, EditorGlyph::EnhanceSound,
		EditorGlyph::Mic, EditorGlyph::Magnet, EditorGlyph::Snap, EditorGlyph::Link, EditorGlyph::PreviewAxis, EditorGlyph::FitWidth, EditorGlyph::ZoomOut, EditorGlyph::ZoomIn,
	};
	const Palette& palette = GetPalette();
	Color line = Rendering::Compose(palette.dividerStroke, surface);
	for (int i = 0; i < (int)TimelineCommand::Count; i++)
	{
		if (IsCommandShown(i) == false)
			continue;

		TimelineCommand command = (TimelineCommand)i;
		Rect button = GetCommandBounds(i);
		bool isUsable = IsCommandUsable(i);
		bool isChecked = (command == TimelineCommand::Magnet && isMagnetOn) || (command == TimelineCommand::Snap && isSnapOn) || (command == TimelineCommand::Link && links.isOn) || (command == TimelineCommand::Axis && isAxisOn);
		Color fill = Color::Empty();
		if (isUsable && i == pressedCommand && i == hotCommand)
			fill = palette.subtleFillTertiary;
		else if ((isUsable && i == hotCommand) || isChecked)
			fill = palette.subtleFillSecondary;
		graphics.FillRoundedRectangle(fill, button, 4.0f);
		Color color = Rendering::Compose(isUsable == false ? palette.textDisabled : isChecked ? palette.accentTextPrimary : palette.textPrimary, surface);
		static const EditorGlyph toolGlyphs[] = { EditorGlyph::Cursor, EditorGlyph::SplitTool, EditorGlyph::SlipTool, EditorGlyph::SlideTool };
		EditorGlyph glyph = command == TimelineCommand::Tool ? toolGlyphs[(int)tool] : glyphs[i];
		PaintEditorGlyph(graphics, glyph, Point(button.x + 14.0f, button.y + 14.0f), 19.0f, color);
		if (HasMenuArrow(i))
			Rendering::DrawChevron(graphics, Point(button.Right() - 8.0f, button.y + 14.5f), 6.0f, Rendering::ChevronDirection::Down, color, 1.3f);
		else if (HasCommandMenu(i))
			graphics.FillPolygon(color, { Point(button.Right() - 2.0f, button.Bottom() - 7.0f), Point(button.Right() - 2.0f, button.Bottom() - 2.0f), Point(button.Right() - 7.0f, button.Bottom() - 2.0f) });
		if (command == TimelineCommand::Tool || command == TimelineCommand::Undo || command == TimelineCommand::Captions)
			graphics.FillRectangle(line, Rect(button.x - 9.0f, 12.0f, 1.0f, toolbarHeight - 24.0f));
		else if (command == TimelineCommand::Record || command == TimelineCommand::Axis)
			graphics.FillRectangle(line, Rect(button.Right() + 8.0f, 12.0f, 1.0f, toolbarHeight - 24.0f));
	}

	Rect task = GetTaskBounds();
	if (task.width > 0.0f)
	{
		Color fill = Rendering::Compose(palette.controlFillDefault, surface);
		Font font = Typography::GetFont(TextStyle::Caption);
		graphics.FillRoundedRectangle(fill, task, 4.0f);
		wchar_t percent[16] = {};
		swprintf(percent, 16, L"%d %%", (int)std::lround(taskProgress * 100.0f));
		TextFormat right;
		right.horizontal = TextHorizontalAlignment::Right;
		graphics.DrawText(taskTitle, font, Rect(task.x + 10.0f, task.y, task.width - 84.0f, 24.0f), Rendering::Compose(palette.textPrimary, fill), fill);
		graphics.DrawText(percent, font, Rect(task.Right() - 74.0f, task.y, 42.0f, 24.0f), Rendering::Compose(palette.textSecondary, fill), fill, right);
		Rect line(task.x + 10.0f, task.Bottom() - 5.0f, task.width - 42.0f, 2.0f);
		graphics.FillRectangle(Rendering::Compose(palette.controlStrongFillDisabled, fill), line);
		graphics.FillRectangle(palette.accentDefault, Rect(line.x, line.y, line.width * std::max(0.0f, std::min(1.0f, taskProgress)), line.height));
		Rect cancel = GetTaskCancelBounds();
		Point center(cancel.x + 14.0f, cancel.y + 14.0f);
		Color cross = Rendering::Compose(isTaskCancelHot ? palette.textPrimary : palette.textSecondary, fill);
		graphics.DrawLine(cross, Point(center.x - 4.0f, center.y - 4.0f), Point(center.x + 4.0f, center.y + 4.0f), 1.4f, true);
		graphics.DrawLine(cross, Point(center.x + 4.0f, center.y - 4.0f), Point(center.x - 4.0f, center.y + 4.0f), 1.4f, true);
	}

	Rect slider = GetZoomBounds();
	double low = std::log(GetFitScale() * 0.5);
	double high = std::log(std::max((double)maximumScale, GetFitScale()));
	float part = high > low ? (float)std::max(0.0, std::min(1.0, (std::log(pixelsPerSecond) - low) / (high - low))) : 0.5f;
	Rect track(slider.x, slider.y + slider.height * 0.5f - 1.5f, slider.width, 3.0f);
	graphics.FillRoundedRectangle(Rendering::Compose(palette.controlStrongFillDefault.WithAlphaFactor(0.55f), surface), track, 1.5f);
	graphics.FillRoundedRectangle(palette.accentDefault, Rect(track.x, track.y, track.width * part, track.height), 1.5f);
	Point knob(track.x + track.width * part, track.y + 1.5f);
	graphics.FillCircle(Rendering::Compose(palette.controlSolidFill, surface), knob, 7.0f);
	graphics.FillCircle(palette.accentDefault, knob, dragMode == DragMode::Zoom ? 5.0f : 4.0f);
}

void QuickCut::EditorTimeline::PaintRuler(Graphics& graphics, Color surface)
{
	static const double steps[] = { 1.0 / 30.0, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0, 1800.0, 3600.0 };
	const Palette& palette = GetPalette();
	double step = steps[15];
	for (double candidate : steps)
	{
		if (candidate * pixelsPerSecond >= 72.0)
		{
			step = candidate;
			break;
		}
	}

	graphics.PushClip(Rect(GetTrackLeft() - 7.0f, toolbarHeight, std::max(0.0f, bounds.width - GetTrackLeft() + 6.0f), rulerHeight));
	Font font = Typography::GetFont(TextStyle::Caption);
	font.size = 8.0f;
	Color text = Rendering::Compose(palette.textTertiary, surface);
	Color line = Rendering::Compose(palette.controlStrongStrokeDisabled, surface);
	double visible = GetTrackWidth() / pixelsPerSecond;
	double from = 0.0;
	double to = 0.0;
	if (GetRange(from, to))
	{
		Rect band(ToX(from), toolbarHeight + 1.0f, ToX(to) - ToX(from), rulerHeight - 1.0f);
		graphics.FillRectangle(palette.accentDefault.WithAlphaFactor(0.28f), band);
		for (float edge : { band.x, band.Right() - 2.0f })
			graphics.FillRectangle(palette.accentDefault, Rect(edge, band.y, 2.0f, band.height));
	}
	for (double index = std::floor(scrollSeconds / step); index * step < scrollSeconds + visible + step; index++)
	{
		double seconds = index * step;
		float x = ToX(seconds);
		graphics.FillRectangle(line, Rect(std::round(x), toolbarHeight + 4.0f, 1.0f, 9.0f));
		for (int i = 1; i < 5; i++)
			graphics.FillRectangle(line, Rect(std::round(ToX(seconds + step * i / 5.0)), toolbarHeight + 4.0f, 1.0f, 4.0f));

		/* Frames are counted below a second, minutes and hours only when there are any. */
		int whole = (int)(seconds + 0.0001);
		wchar_t label[32] = {};
		if (step < 1.0)
			swprintf(label, 32, L"%02d:%02d.%02d", whole / 60, whole % 60, (int)std::lround((seconds - whole) * (step < 0.05 ? 30.0 : 100.0)));
		else if (whole >= 3600)
			swprintf(label, 32, L"%d:%02d:%02d", whole / 3600, whole / 60 % 60, whole % 60);
		else
			swprintf(label, 32, L"%02d:%02d", whole / 60, whole % 60);
		graphics.DrawText(label, font, Rect(x + 4.0f, toolbarHeight + 9.0f, 68.0f, 15.0f), text, surface);
	}
	graphics.PopClip();
}

/* Yellow is what the player has ready in the memory, green what was prepared as a file. They change often, so they aren't a part of the kept picture. */
void QuickCut::EditorTimeline::PaintReadyParts(Graphics& graphics)
{
	graphics.PushClip(Rect(GetTrackLeft() - 1.0f, toolbarHeight, std::max(0.0f, bounds.width - GetTrackLeft() - 1.0f), rulerHeight));
	auto paint = [&](const std::vector<std::pair<double, double>>& parts, Color color)
	{
		for (const std::pair<double, double>& part : parts)
		{
			float left = std::round(ToX(part.first));
			float right = std::max(left + 1.0f, std::round(ToX(std::min(part.second, totalSeconds))));
			if (right > GetTrackLeft() && left < bounds.width)
				graphics.FillRectangle(color, Rect(left, toolbarHeight + rulerHeight - 3.0f, right - left, 2.0f));
		}
	};
	paint(readyParts, Theme::IsDark() ? Color::FromArgb(255, 255, 200, 40) : Color::FromArgb(255, 214, 156, 0));
	paint(preparedParts, Color::FromArgb(255, 80, 200, 120));
	graphics.PopClip();
}

void QuickCut::EditorTimeline::PaintMarkers(Graphics& graphics)
{
	for (const TimelineMarker& marker : scene.markers)
	{
		float x = ToX(marker.seconds);
		if (x < GetTrackLeft() - 6.0f || x > bounds.width)
			continue;

		float top = toolbarHeight + 12.0f;
		graphics.FillPolygon(GetMarkerColor(marker.color), { Point(x - 5.0f, top), Point(x + 5.0f, top), Point(x + 5.0f, top + 7.0f), Point(x, top + 12.5f), Point(x - 5.0f, top + 7.0f) });
	}
}

/* Beside their markers, as far as the next one leaves room. They lie on the numbers of the ruler. */
void QuickCut::EditorTimeline::PaintMarkerNames(Graphics& graphics, Color surface)
{
	Font font = Typography::GetFont(TextStyle::Caption);
	for (size_t i = 0; i < scene.markers.size(); i++)
	{
		const TimelineMarker& marker = scene.markers[i];
		float x = ToX(marker.seconds) + 8.0f;
		float end = i + 1 < scene.markers.size() ? ToX(scene.markers[i + 1].seconds) - 8.0f : bounds.width - 4.0f;
		if (marker.name.empty() || x < GetTrackLeft() || end - x < 18.0f)
			continue;

		float width = std::min(end - x, std::ceil(Graphics::MeasureText(marker.name, font).width) + 8.0f);
		Rect box(x, toolbarHeight + 9.0f, width, 16.0f);
		TextFormat format;
		format.ellipsis = true;
		graphics.FillRoundedRectangle(surface, box, 3.0f);
		graphics.DrawText(marker.name, font, Rect(box.x + 3.0f, box.y, box.width - 4.0f, box.height), Rendering::Compose(GetPalette().textPrimary, surface), surface, format);
	}
}

void QuickCut::EditorTimeline::PaintLaneHeader(Graphics& graphics, int index, Color surface)
{
	const Palette& palette = GetPalette();
	const Lane& lane = lanes[(size_t)index];
	LaneState state = scene.GetLane(lane.key);
	if (lane.key == 0)
		state.isMuted = scene.GetLane(Scene::mainSoundLane).isMuted;
	Color iconColor = Rendering::Compose(lane.key == 0 ? palette.textSecondary : palette.textTertiary, surface);
	PaintEditorGlyph(graphics, lane.icon, Point(17.0f, lane.bounds.y + lane.bounds.height * 0.5f), 16.0f, iconColor);
	for (int i = 0; i < 4; i++)
	{
		if (HasLaneButton(lane.key, i) == false)
			continue;

		Rect button = GetLaneButton(lane, i);
		bool isHot = lane.key == hotLane && i == hotLaneButton;
		bool isOn = i == 0 ? state.isHidden : i == 1 ? state.isLocked : i == 2 && state.isMuted;
		if (isHot)
			graphics.FillRoundedRectangle(Rendering::Compose(palette.subtleFillSecondary, surface), button, 4.0f);
		EditorGlyph glyph = i == 0 ? (isOn ? EditorGlyph::EyeOff : EditorGlyph::Eye) : i == 1 ? (isOn ? EditorGlyph::Lock : EditorGlyph::Unlock) : i == 3 ? EditorGlyph::More : isOn ? EditorGlyph::VolumeMute : EditorGlyph::Volume;
		Color color = i == 1 && isOn ? palette.accentTextPrimary : isOn ? palette.textDisabled : isHot ? palette.textPrimary : palette.textSecondary;
		Point center(button.x + button.width * 0.5f, button.y + button.height * 0.5f);
		PaintEditorGlyph(graphics, glyph, center, 16.0f, Rendering::Compose(color, surface));
	}
}

/* A picture of the filmstrip with this size in pixels. */
std::shared_ptr<Gdiplus::Bitmap> QuickCut::EditorTimeline::GetSmallPicture(const std::shared_ptr<Gdiplus::Bitmap>& source, int width, int height)
{
	auto found = std::find_if(smallPictures.begin(), smallPictures.end(), [&](const SmallPicture& known) { return known.source == source && known.width == width && known.height == height; });
	if (found != smallPictures.end())
		return found->picture;

	std::shared_ptr<Gdiplus::Bitmap> picture = std::make_shared<Gdiplus::Bitmap>(width, height, PixelFormat32bppPARGB);
	{
		Gdiplus::Graphics graphics(picture.get());
		graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
		graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
		Gdiplus::ImageAttributes attributes;
		attributes.SetWrapMode(Gdiplus::WrapModeTileFlipXY); // Solid edges.
		graphics.DrawImage(source.get(), Gdiplus::Rect(0, 0, width, height), 0, 0, (INT)source->GetWidth(), (INT)source->GetHeight(), Gdiplus::UnitPixel, &attributes);
	}
	if (smallPictures.size() >= 400)
		smallPictures.erase(smallPictures.begin(), smallPictures.begin() + 100);
	smallPictures.push_back({ source, picture, width, height });
	return picture;
}

/* The tile left of the main track: the cover of the video, or a pencil as long as there's none. */
void QuickCut::EditorTimeline::PaintCover(Graphics& graphics, Color surface)
{
	const Palette& palette = GetPalette();
	Rect area = GetCoverBounds();
	if (area.width < 12.0f)
		return;

	Color fill = Rendering::Compose(isCoverHot ? palette.controlFillSecondary : palette.controlFillDefault, surface);
	graphics.FillRoundedRectangle(fill, area, 5.0f);
	Point center(area.x + area.width * 0.5f, area.y + area.height * 0.5f);
	if (cover != nullptr && cover->GetWidth() > 0 && cover->GetHeight() > 0)
	{
		/* The middle of it fills the whole tile. */
		float scale = std::max(area.width / cover->GetWidth(), area.height / cover->GetHeight());
		Size size(cover->GetWidth() * scale, cover->GetHeight() * scale);
		Gdiplus::GraphicsPath path;
		Rendering::CreateRoundedRectanglePath(area, 5.0f, path);
		graphics.PushClip(path);
		graphics.DrawImage(cover.get(), Rect(center.x - size.width * 0.5f, center.y - size.height * 0.5f, size.width, size.height));
		if (isCoverHot)
			graphics.FillRectangle(Color::FromArgb(130, 0, 0, 0), area);
		graphics.PopClip();
		if (isCoverHot)
			PaintEditorGlyph(graphics, EditorGlyph::Pencil, center, 18.0f, Color::FromArgb(255, 255, 255, 255));
	}
	else
		PaintEditorGlyph(graphics, EditorGlyph::Pencil, center, 18.0f, Rendering::Compose(isCoverHot ? palette.textPrimary : palette.textSecondary, fill));
	graphics.DrawRoundedRectangle(Rendering::Compose(isCoverHot ? palette.textSecondary : palette.controlStrongStrokeDisabled, surface), area, 5.0f, 1.0f);
}

/* The changed speed on a mark of its own, then the name and the length. What has no room is left out from the right. */
void QuickCut::EditorTimeline::PaintClipLabel(Graphics& graphics, const Rect& area, const std::wstring& name, double duration, const ClipSettings& settings, double sourceSeconds)
{
	Color white = Color::FromArgb(255, 255, 255, 255);
	Font font = Typography::GetFont(TextStyle::Caption);
	float left = area.x + 5.0f;
	float right = area.Right() - 4.0f;
	if (settings.ChangesTime() && right - left > 18.0f)
	{
		wchar_t number[24] = {};
		swprintf(number, 24, L" %.1fx", settings.speedCurve == SpeedCurve::None ? settings.speed : sourceSeconds / std::max(0.01, duration));
		std::wstring text = Tr(L"Speed") + number;
		float textWidth = std::ceil(Graphics::MeasureText(text, font).width) + 2.0f;
		bool hasText = right - left > 40.0f;
		float width = hasText ? std::min(right - left, textWidth + 22.0f) : 16.0f;
		graphics.FillRoundedRectangle(Color::FromArgb(70, 255, 255, 255), Rect(left - 2.0f, area.y + 1.0f, width, area.height - 2.0f), 3.0f);
		PaintEditorGlyph(graphics, EditorGlyph::Speed, Point(left + 6.0f, area.y + area.height * 0.5f), 12.0f, white);
		if (hasText)
			graphics.DrawText(text, font, Rect(left + 15.0f, area.y, width - 17.0f, area.height), white);
		left += width + 4.0f;
	}
	if (right - left < 16.0f)
		return;

	float nameWidth = std::ceil(Graphics::MeasureText(name, font).width) + 2.0f;
	graphics.DrawText(name, font, Rect(left, area.y, std::min(nameWidth, right - left), area.height), white);
	left += nameWidth + 8.0f;
	std::wstring length = FormatTimecode(duration, frameRate);
	float lengthWidth = std::ceil(Graphics::MeasureText(length, font).width) + 2.0f;
	if (left + lengthWidth <= right)
		graphics.DrawText(length, font, Rect(left, area.y, lengthWidth, area.height), Color::FromArgb(205, 255, 255, 255));
}

/* What a fade takes away is dark, from the top down to the curve that's heard. */
void QuickCut::EditorTimeline::PaintFade(Graphics& graphics, const Rect& area, const ClipSettings& settings, bool isMuted)
{
	if (settings.isSoundChanged == false || area.width < 6.0f)
		return;

	float top = GetSoundArea(area).y - 1.0f;
	float bottom = area.Bottom() - 1.0f;
	Color shade = Color::FromArgb(isMuted ? 90 : 165, 0, 0, 0);
	auto paint = [&](float from, float to, bool isIn)
	{
		const int steps = 40;
		std::vector<Point> shape = { Point(isIn ? from : to, top) };
		for (int i = 0; i <= steps; i++)
		{
			float x = isIn ? from + (to - from) * i / steps : to - (to - from) * i / steps;
			shape.push_back(Point(x, bottom - (bottom - top) * GetFadeAt(area, settings, x)));
		}
		graphics.FillPolygon(shade, shape);
	};
	if (settings.fadeInSeconds > 0.01f)
		paint(area.x, std::min(area.Right(), area.x + (float)(settings.fadeInSeconds * pixelsPerSecond)), true);
	if (settings.fadeOutSeconds > 0.01f)
		paint(std::max(area.x, area.Right() - (float)(settings.fadeOutSeconds * pixelsPerSecond)), area.Right(), false);
}

/* The pictures of the filmstrip that belong to the part of the file that's used. */
void QuickCut::EditorTimeline::PaintClip(Graphics& graphics, const Rect& area, const SceneVisual& visual, const std::wstring& name, const LaneState& state, bool isSelected, Color surface)
{
	const Palette& palette = GetPalette();
	Gdiplus::GraphicsPath path;
	Rendering::CreateRoundedRectanglePath(area, 4.0f, path);
	graphics.PushClip(path);
	graphics.FillRectangle(Color::FromArgb(255, 40, 44, 54), area);

	const std::shared_ptr<Gdiplus::Bitmap>& thumbnail = visual.asset->thumbnail;
	if (thumbnail != nullptr && thumbnail->GetWidth() > 0 && thumbnail->GetHeight() > 0)
	{
		float frameWidth = std::max(16.0f, area.height * thumbnail->GetWidth() / thumbnail->GetHeight());
		std::shared_ptr<MediaFilmstrip> strip = visual.asset->filmstrip;
		bool hasStrip = strip != nullptr && strip->isReady && strip->frames.empty() == false;
		ClipTimeMap map(*visual.settings, visual.sourceSeconds);
		int first = std::max(0, (int)std::floor((GetTrackLeft() - area.x) / frameWidth));
		float scale = window != nullptr ? window->GetScale() : 1.0f;
		int pictureWidth = (int)std::ceil(frameWidth * scale) + 1;
		int pictureHeight = (int)std::ceil(area.height * scale);
		for (int i = first; area.x + i * frameWidth < std::min(area.Right(), bounds.width); i++)
		{
			Rect target(area.x + i * frameWidth, area.y, pictureWidth / scale, pictureHeight / scale);
			if (graphics.IsVisible(target) == false)
				continue;

			std::shared_ptr<Gdiplus::Bitmap> picture = thumbnail;
			if (hasStrip)
			{
				double seconds = visual.sourceStart + map.ToSource((i + 0.5) * frameWidth / pixelsPerSecond);
				picture = strip->frames[(size_t)std::max(0, std::min((int)strip->frames.size() - 1, (int)(seconds / strip->step)))];
			}
			if (picture != nullptr)
				graphics.DrawImage(GetSmallPicture(picture, pictureWidth, pictureHeight).get(), target);
		}
	}

	bool isLow = area.height < 34.0f;
	graphics.FillRectangle(Color::FromArgb(isLow ? 90 : 150, 0, 0, 0), Rect(area.x, area.y, area.width, isLow ? area.height : 16.0f));
	Rect labelArea(std::max(area.x, GetTrackLeft()), area.y, 0.0f, 16.0f);
	labelArea.width = area.Right() - labelArea.x;
	PaintClipLabel(graphics, labelArea, name, visual.durationSeconds, *visual.settings, visual.sourceSeconds);
	if (state.isHidden)
		graphics.FillRectangle(surface.WithAlpha(170), area);
	graphics.PopClip();

	/* "fx" for a changed picture. */
	Color white = Color::FromArgb(255, 255, 255, 255);
	if ((visual.look->ChangesPicture() || visual.settings->ChangesPicture()) && area.width > 70.0f)
	{
		/* Above the line of an animation. */
		bool isAnimated = visual.settings->animations[1] > 0;
		Rect mark(area.Right() - 24.0f, area.Bottom() - (isAnimated && area.height > 48.0f ? 28.0f : 20.0f), 20.0f, 16.0f);
		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		graphics.FillRoundedRectangle(Color::FromArgb(190, 0, 0, 0), mark, 3.0f);
		graphics.DrawText(L"fx", Typography::GetFont(TextStyle::Caption), mark, white, format);
	}
	Color border = state.isHidden ? Rendering::Compose(palette.textDisabled, surface) : palette.accentDefault.WithAlphaFactor(0.7f);
	graphics.DrawRoundedRectangle(isSelected ? palette.textPrimary : border, area, 4.0f, isSelected ? 2.0f : 1.0f);
}

void QuickCut::EditorTimeline::PaintSound(Graphics& graphics, const Rect& area, const std::shared_ptr<MediaAsset>& asset, const ClipSettings& settings, double from, double to, const std::wstring& name, Color color, const LaneState& state, bool isSelected, Color surface)
{
	int audioTrack = settings.audioTrack;
	const Palette& palette = GetPalette();
	Gdiplus::GraphicsPath path;
	Rendering::CreateRoundedRectanglePath(area, 4.0f, path);
	graphics.PushClip(path);
	Color base = Rendering::Compose(state.isMuted ? color.WithAlphaFactor(0.3f) : color, surface);
	graphics.FillRectangle(base, area);

	bool isVideo = asset->info.mediaType == MediaType::Video;
	bool hasTracks = isVideo && asset->filmstrip != nullptr && asset->filmstrip->hasWaveform && asset->filmstrip->waveforms.empty() == false;
	/* All tracks together are as loud as the loudest of them at every moment. */
	std::vector<const std::vector<float>*> tracks;
	if (isVideo == false)
		tracks.push_back(&asset->waveform);
	for (size_t i = 0; hasTracks && i < asset->filmstrip->waveforms.size(); i++)
	{
		if (audioTrack < 0 || i == std::min((size_t)audioTrack, asset->filmstrip->waveforms.size() - 1))
			tracks.push_back(&asset->filmstrip->waveforms[i]);
	}
	double length = std::max(0.01, asset->info.durationSeconds);
	float left = std::max(area.x, GetTrackLeft() - 4.0f);
	float right = std::min(area.Right(), bounds.width);
	float bottom = area.Bottom() - 2.0f;
	Color bar = Color::FromArgb(state.isMuted ? 80 : 190, 255, 255, 255);
	std::vector<Rect> bars;
	for (float x = area.x + std::ceil((left - area.x) / 3.0f) * 3.0f; tracks.empty() == false && x < right; x += 3.0f)
	{
		float level = 0.0f;
		for (const std::vector<float>* peaks : tracks)
		{
			double first = (from + (to - from) * (x - area.x) / area.width) / length * peaks->size();
			double last = (from + (to - from) * (x + 3.0f - area.x) / area.width) / length * peaks->size();
			for (int i = std::max(0, (int)first); i <= std::min((int)peaks->size() - 1, (int)last); i++)
				level = std::max(level, (*peaks)[(size_t)i]);
		}

		/* The waves reach up to the line of the volume and get lower where the sound fades. */
		float height = std::max(1.0f, level * GetFadeAt(area, settings, x + 1.0f) * (bottom - GetVolumeY(area, settings, x + 1.0f)));
		bars.push_back(Rect(x, bottom - height, 2.0f, height));
	}
	graphics.FillRectangles(bar, bars);

	/* A dot for every beat, unless they'd be a line. */
	if (settings.beats != nullptr && settings.beats->size() > 1)
	{
		float distance = (float)((settings.beats->back() - settings.beats->front()) / (settings.beats->size() - 1) / std::max(0.01, to - from) * area.width);
		int step = distance >= 6.0f ? 1 : distance >= 1.5f ? 4 : 16;
		ClipTimeMap map(settings, to - from);
		for (size_t i = 0; i < settings.beats->size(); i += (size_t)step)
		{
			double time = (*settings.beats)[i];
			float x = area.x + (float)(map.ToLocal(time - from) * pixelsPerSecond);
			if (time >= from && time <= to && x >= left && x <= right)
				graphics.FillCircle(Color::FromArgb(255, 255, 208, 40), Point(x, bottom - 4.0f), 2.2f);
		}
	}

	Rect labelArea(std::max(area.x, GetTrackLeft()), area.y, 0.0f, 15.0f);
	labelArea.width = area.Right() - labelArea.x;
	if (name.empty() == false)
		PaintClipLabel(graphics, labelArea, name, area.width / pixelsPerSecond, settings, to - from);
	PaintFade(graphics, area, settings, state.isMuted);
	graphics.PopClip();
	graphics.DrawRoundedRectangle(isSelected ? palette.textPrimary : color.WithAlphaFactor(0.9f), area, 4.0f, isSelected ? 2.0f : 1.0f);
}

void QuickCut::EditorTimeline::PaintItem(Graphics& graphics, const Rect& area, const TimelineItem& item, const LaneState& state, bool isSelected, Color surface)
{
	const Palette& palette = GetPalette();
	Color color = item.kind == TimelineItemKind::Text ? Color::FromArgb(255, 186, 96, 40) : item.kind == TimelineItemKind::Sticker ? Color::FromArgb(255, 158, 70, 143) : item.kind == TimelineItemKind::Adjustment ? Color::FromArgb(255, 112, 84, 176) : Color::FromArgb(255, 56, 112, 180);
	if (state.isHidden)
		color = Rendering::Compose(color.WithAlphaFactor(0.35f), surface);
	Gdiplus::GraphicsPath path;
	Rendering::CreateRoundedRectanglePath(area, 4.0f, path);
	graphics.PushClip(path);
	graphics.FillRectangle(color, area);

	float left = std::max(area.x, GetTrackLeft());
	if (item.kind == TimelineItemKind::Sticker && area.width > 26.0f)
	{
		float side = std::min(22.0f, area.height - 4.0f);
		TimelineItem icon = item;
		icon.keyframes.Clear();
		icon.centerX = icon.centerY = 0.5f;
		icon.size = 1.0f;
		icon.rotation = 0.0f;
		icon.opacity = 1.0f;
		PaintTimelineItem(*graphics.Native(), icon, Rect(left + 4.0f, area.y + (area.height - side) * 0.5f, side, side));
		left += side + 2.0f;
	}
	std::wstring text = item.text;
	std::replace(text.begin(), text.end(), L'\n', L' ');
	PaintLabel(graphics, Rect(left, area.y, area.Right() - left, area.height), text);
	graphics.PopClip();
	const TextSettings& look = item.textSettings;
	PaintAnimationMarks(graphics, area, look.animations, look.animationSeconds);
	if (isSelected)
		graphics.DrawRoundedRectangle(palette.textPrimary, area, 4.0f, 2.0f);
}

/* Two triangles in a box as long as the transition. */
void QuickCut::EditorTimeline::PaintTransition(Graphics& graphics, const Lane& lane, double start, double duration, float seconds, LookTransition transition, int id)
{
	Rect area = GetTransitionBounds(lane, start, duration, seconds).Inflate(0.0f, -1.0f);
	bool isSelected = id == selectedTransition;
	bool isHot = id == hotTransition || ((dragMode == DragMode::Transition || dragMode == DragMode::TransitionMove) && dragHit.id == id);
	Color white = Color::FromArgb(255, 255, 255, 255);
	graphics.FillRoundedRectangle(Color::FromArgb(isHot || isSelected ? 170 : 130, 190, 200, 215), area, 4.0f);
	graphics.DrawRoundedRectangle(isSelected ? white : Color::FromArgb(200, 255, 255, 255), area.Inflate(-0.5f, -0.5f), 4.0f, isSelected ? 2.0f : 1.0f);

	Point center(area.x + area.width * 0.5f, area.y + area.height * 0.5f);
	Rect mark(center.x - 9.0f, center.y - 8.0f, 18.0f, 16.0f);
	graphics.FillRoundedRectangle(Color::FromArgb(210, 24, 26, 32), mark, 3.0f);
	graphics.FillPolygon(white, { Point(center.x - 6.0f, center.y - 4.5f), Point(center.x, center.y), Point(center.x - 6.0f, center.y + 4.5f) });
	graphics.FillPolygon(white, { Point(center.x + 6.0f, center.y - 4.5f), Point(center.x, center.y), Point(center.x + 6.0f, center.y + 4.5f) });
	if (isHot || isSelected)
		graphics.FillRoundedRectangle(white, Rect(area.Right() - 4.0f, center.y - 7.0f, 2.0f, 14.0f), 1.0f);

	if (dragMode != DragMode::Transition || dragHit.id != id)
		return;
	wchar_t text[24] = {};
	swprintf(text, 24, Tr(L"%.1f s").c_str(), seconds);
	Font font = Typography::GetFont(TextStyle::Caption);
	Rect label(center.x - 20.0f, area.y - 20.0f, 40.0f, 18.0f);
	TextFormat format;
	format.horizontal = TextHorizontalAlignment::Center;
	graphics.FillRoundedRectangle(Color::FromArgb(235, 24, 26, 32), label, 4.0f);
	graphics.DrawText(text, font, label, white, format);
}

/*
	Where a transition that's dragged from the list or from another cut would land: a white frame around the cut,
	and the transition itself floating at the pointer while it's moved on the timeline.
*/
void QuickCut::EditorTimeline::PaintTransitionDrop(Graphics& graphics)
{
	bool isMoving = dragMode == DragMode::TransitionMove && isDragMoved;
	if (transitionDropClip == 0 && isMoving == false)
		return;

	const Lane* main = FindLane(0);
	Color white = Color::FromArgb(255, 255, 255, 255);
	double start = 0.0;
	double duration = 0.0;
	float current = 0.6f;
	LookTransition old = LookTransition::None;
	int laneKey = 0;
	if (transitionDropClip != 0 && GetTransitionInfo(transitionDropClip, start, duration, current, old, laneKey))
	{
		const Lane* lane = FindLane(laneKey);
		if (lane != nullptr)
		{
			double seconds = transitionDragFrom != 0 ? transitionDragSeconds : old != LookTransition::None ? current : transitionDragSeconds;
			seconds = std::max(0.1, std::min(seconds, duration * 0.95));
			Rect area = GetTransitionBounds(*lane, start, duration, seconds).Inflate(0.0f, -1.0f);
			graphics.FillRoundedRectangle(Color::FromArgb(95, 255, 255, 255), area, 4.0f);
			graphics.DrawRoundedRectangle(white, area, 4.0f, 2.0f);
			Point center(area.x + area.width * 0.5f, area.y + area.height * 0.5f);
			Rect mark(center.x - 9.0f, center.y - 8.0f, 18.0f, 16.0f);
			graphics.FillRoundedRectangle(Color::FromArgb(210, 24, 26, 32), mark, 3.0f);
			graphics.FillPolygon(white, { Point(center.x - 6.0f, center.y - 4.5f), Point(center.x, center.y), Point(center.x - 6.0f, center.y + 4.5f) });
			graphics.FillPolygon(white, { Point(center.x + 6.0f, center.y - 4.5f), Point(center.x, center.y), Point(center.x + 6.0f, center.y + 4.5f) });
		}
	}

	if (isMoving == false || main == nullptr)
		return;
	float boxWidth = 44.0f;
	float boxHeight = std::min(main->bounds.height + 10.0f, 66.0f);
	Rect ghost(dragPoint.x - boxWidth * 0.5f, dragPoint.y - boxHeight * 0.5f, boxWidth, boxHeight);
	graphics.FillRoundedRectangle(Color::FromArgb(175, 118, 126, 138), ghost, 7.0f);
	Point center(ghost.x + ghost.width * 0.5f, ghost.y + ghost.height * 0.5f);
	const float size = 8.0f;
	graphics.FillPolygon(white, { Point(center.x - size - 1.0f, center.y - size * 0.75f), Point(center.x - 1.0f, center.y), Point(center.x - size - 1.0f, center.y + size * 0.75f) });
	graphics.FillPolygon(white, { Point(center.x + size + 1.0f, center.y - size * 0.75f), Point(center.x + 1.0f, center.y), Point(center.x + size + 1.0f, center.y + size * 0.75f) });
	if (transitionDropName.empty() == false)
	{
		Font font = Typography::GetFont(TextStyle::Caption);
		Rect label(dragPoint.x + 28.0f, dragPoint.y + 10.0f, std::min(180.0f, Graphics::MeasureText(transitionDropName, font).width + 18.0f), 22.0f);
		graphics.FillRoundedRectangle(Color::FromArgb(225, 24, 26, 32), label, 4.0f);
		PaintLabel(graphics, label, transitionDropName);
	}
}

/* The clip an effect dragged from the list would be put on: a frame in the accent color around it. */
void QuickCut::EditorTimeline::PaintEffectDrop(Graphics& graphics)
{
	if (effectDropId == 0)
		return;

	Rect area;
	int index = scene.FindClip(effectDropId);
	if (index >= 0)
	{
		const Lane* main = FindLane(0);
		if (main == nullptr)
			return;
		const EditorTimelineClip& clip = scene.clips[(size_t)index];
		area = GetSpan(clip.startSeconds, clip.durationSeconds, main->bounds);
		if (clip.HasPicture())
			area = GetPicturePart(clip, area);
	}
	else
	{
		const TimelineItem* item = scene.FindItem(effectDropId);
		const Lane* lane = item != nullptr ? FindLane(Scene::GetLaneOf(*item)) : nullptr;
		if (lane == nullptr)
			return;
		area = GetSpan(item->startSeconds, item->durationSeconds, lane->bounds);
		if (item->kind == TimelineItemKind::Clip)
			area = GetPicturePart(*item, area);
	}

	const Palette& palette = GetPalette();
	graphics.FillRoundedRectangle(palette.accentDefault.WithAlpha(55), area, 4.0f);
	graphics.DrawRoundedRectangle(palette.accentDefault, area, 4.0f, 2.0f);
	if (effectDropName.empty() == false)
	{
		Font font = Typography::GetFont(TextStyle::Caption);
		Rect label(dragPoint.x + 12.0f, dragPoint.y + 8.0f, std::min(220.0f, Graphics::MeasureText(effectDropName, font).width + 18.0f), 22.0f);
		graphics.FillRoundedRectangle(Color::FromArgb(225, 24, 26, 32), label, 4.0f);
		PaintLabel(graphics, label, effectDropName);
	}
}

/*
	Lines at the bottom: how long something needs to come in and to go out, the tip points to the middle of the clip.
	The shade behind them keeps them visible on bright pictures.
*/
void QuickCut::EditorTimeline::PaintAnimationMarks(Graphics& graphics, const Rect& area, const int (&animations)[3], const float (&seconds)[3])
{
	const float lineHeight = 2.0f;
	const float shadeHeight = 9.0f;
	const float shortest = 14.0f; // A short animation can still be seen when the timeline shows a long video.
	bool isIn = animations[0] > 0;
	bool isOut = animations[1] > 0;
	if ((isIn == false && isOut == false) || area.width < 8.0f)
		return;

	Color white = Color::FromArgb(255, 255, 255, 255);
	Color shade = Color::FromArgb(150, 0, 0, 0);
	float longest = isIn && isOut ? area.width * 0.5f : area.width;
	auto getLength = [&](int part) { return std::min(longest, std::max(shortest, (float)(seconds[part] * pixelsPerSecond))); };
	float inEnd = isIn ? area.x + getLength(0) : area.x;
	float outStart = isOut ? area.Right() - getLength(1) : area.Right();
	float y = area.Bottom() - 5.0f;

	Gdiplus::GraphicsPath path;
	Rendering::CreateRoundedRectanglePath(area, 4.0f, path);
	graphics.PushClip(path);
	auto paint = [&](float from, float to, float tip, float direction)
	{
		graphics.FillRectangle(shade, Rect(from, area.Bottom() - shadeHeight, to - from, shadeHeight));
		graphics.FillRectangle(white, Rect(from, y - lineHeight * 0.5f, to - from, lineHeight));
		graphics.FillPolygon(white, { Point(tip, y), Point(tip - direction * 6.0f, y - 4.0f), Point(tip - direction * 6.0f, y + 4.0f) });
	};
	if (isIn)
		paint(area.x, inEnd - 1.0f, inEnd, 1.0f);
	if (isOut)
		paint(outStart + 1.0f, area.Right(), outStart, -1.0f);
	graphics.PopClip();
}

/* The line of the volume with the handles of the fades on it. */
void QuickCut::EditorTimeline::PaintVolume(Graphics& graphics, const Rect& area, int id, const ClipSettings& settings, bool isMuted)
{
	if (area.width < 12.0f)
		return;

	const Hit& active = dragMode == DragMode::Sound ? dragHit : hotHit;
	bool isLineHot = active.id == id && active.part == Part::Volume;
	Color white = Color::FromArgb(isMuted ? 90 : isLineHot ? 255 : 190, 255, 255, 255);
	float left = std::max(area.x + 1.0f, GetTrackLeft() - 4.0f);
	float right = std::min(area.Right() - 1.0f, bounds.width);
	std::vector<Point> points;
	bool hasKeys = settings.isSoundChanged && settings.keyframes.HasTrack((int)ClipProperty::Volume);
	for (float x = left; x < right; x += hasKeys ? 4.0f : std::max(1.0f, right - left))
		points.push_back(Point(x, GetVolumeY(area, settings, x)));
	points.push_back(Point(right, GetVolumeY(area, settings, right)));

	graphics.DrawLines(white, points, isLineHot ? 2.0f : 1.0f);

	int laneKey = 0;
	double start = 0.0;
	double duration = 0.0;
	GetSpanOf(id, start, duration, laneKey);
	if (AreSoundHandlesShown(id, area) == false || scene.GetLane(laneKey).isLocked)
		return;
	for (bool isIn : { true, false })
	{
		float x = GetFadeX(area, settings, isIn);
		Point center(x, GetVolumeY(area, settings, x));
		bool isHot = active.id == id && active.part == (isIn ? Part::FadeIn : Part::FadeOut);
		graphics.FillCircle(Color::FromArgb(255, 255, 255, 255), center, isHot ? 5.5f : 4.5f);
		graphics.FillCircle(Color::FromArgb(255, 20, 24, 30), center, isHot ? 2.5f : 2.0f);
	}
}

/* What the edge below the pointer does: a bar at the end of one clip, or one on each side of a cut. */
void QuickCut::EditorTimeline::PaintEdge(Graphics& graphics)
{
	const Hit& hit = dragMode == DragMode::Trim ? dragHit : hotHit;
	bool isCut = hit.part == Part::Cut;
	double start = 0.0;
	double duration = 0.0;
	int key = 0;
	const Lane* lane = FindLane(hit.lane);
	if ((isCut == false && hit.part != Part::Start && hit.part != Part::End) || lane == nullptr || GetSpanOf(hit.id, start, duration, key) == false || (dragMode != DragMode::None && dragMode != DragMode::Trim))
		return;

	const Rect& area = lane->bounds;
	float x = ToX(hit.part == Part::Start ? start : start + duration);
	float height = std::max(10.0f, area.height * 0.5f);
	float top = area.y + (area.height - height) * 0.5f;
	Color white = Color::FromArgb(255, 255, 255, 255);
	Color shade = Color::FromArgb(130, 0, 0, 0);
	auto paintBar = [&](float left)
	{
		graphics.FillRoundedRectangle(shade, Rect(left - 1.0f, top - 1.0f, 5.0f, height + 2.0f), 2.5f);
		graphics.FillRoundedRectangle(white, Rect(left, top, 3.0f, height), 1.5f);
	};
	if (hit.part == Part::Start || isCut)
		paintBar(x + 3.0f);
	if (hit.part == Part::End || isCut)
		paintBar(x - 6.0f);
	if (isCut == false)
		return;

	/* Arrows to both sides, so the middle doesn't look like the edges. */
	float middle = area.y + area.height * 0.5f;
	for (float direction : { -1.0f, 1.0f })
	{
		float tip = x + direction * 15.0f;
		graphics.FillPolygon(shade, { Point(tip + direction * 1.5f, middle), Point(tip - direction * 6.0f, middle - 6.0f), Point(tip - direction * 6.0f, middle + 6.0f) });
		graphics.FillPolygon(white, { Point(tip, middle), Point(tip - direction * 5.0f, middle - 4.5f), Point(tip - direction * 5.0f, middle + 4.5f) });
	}
}

/* How much the file has before and behind the part that's shown. */
void QuickCut::EditorTimeline::PaintSlip(Graphics& graphics)
{
	if (dragMode != DragMode::Slip || isDragMoved == false || IsSlippery(dragHit.id) == false)
		return;

	int index = scene.FindClip(dragHit.id);
	const TimelineItem* item = scene.FindItem(dragHit.id);
	double start = index >= 0 ? scene.clips[(size_t)index].startSeconds : item->startSeconds;
	double duration = index >= 0 ? scene.clips[(size_t)index].durationSeconds : item->durationSeconds;
	double speed = index >= 0 ? scene.clips[(size_t)index].sourceSeconds / std::max(0.01, duration) : item->settings.speed;
	double sourceStart = index >= 0 ? scene.clips[(size_t)index].sourceStart : item->sourceStart;
	double fileSeconds = (index >= 0 ? scene.clips[(size_t)index].asset : item->asset)->info.durationSeconds;
	Color white = Color::FromArgb(255, 255, 255, 255);
	for (const Lane& lane : lanes)
	{
		if (index >= 0 ? lane.key != 0 : lane.key != Scene::GetLaneOf(*item))
			continue;

		Rect clip = GetSpan(start, duration, lane.bounds);
		Rect whole = GetSpan(start - sourceStart / speed, fileSeconds / speed, lane.bounds);
		if (clip.x > whole.x)
			graphics.FillRectangle(Color::FromArgb(90, 255, 255, 255), Rect(whole.x, whole.y, clip.x - whole.x, whole.height));
		if (whole.Right() > clip.Right())
			graphics.FillRectangle(Color::FromArgb(90, 255, 255, 255), Rect(clip.Right(), whole.y, whole.Right() - clip.Right(), whole.height));
		graphics.DrawRoundedRectangle(white, whole, 4.0f, 1.5f);
		graphics.DrawRoundedRectangle(GetPalette().accentDefault, clip, 4.0f, 2.0f);
	}
}

/* The number that's being changed, beside the pointer. */
void QuickCut::EditorTimeline::PaintDragText(Graphics& graphics)
{
	bool isSliding = dragMode == DragMode::Slip || dragMode == DragMode::Slide;
	if (isDragMoved == false || (dragMode != DragMode::Trim && dragMode != DragMode::Sound && isSliding == false))
		return;

	double start = 0.0;
	double duration = 0.0;
	int key = 0;
	const ClipSettings* sound = FindSound(dragHit.id);
	if (GetSpanOf(dragHit.id, start, duration, key) == false || sound == nullptr)
		return;

	wchar_t number[64] = {};
	std::wstring text;
	if (dragMode == DragMode::Slip)
	{
		swprintf(number, 64, L"%+.2f", std::fabs(slipSeconds) < 0.005 ? 0.0 : slipSeconds);
		text = Tr(L"Slip: ") + number + Tr(L" s");
		if (IsSlippery(dragHit.id) == false)
			text = Tr(L"A picture has nothing more to show");
		else if (isSlipAtEnd)
			text += L" \u00B7 " + Tr(L"the file has no more");
	}
	else if (dragMode == DragMode::Slide)
	{
		int oldIndex = dragScene.FindClip(dragHit.id);
		const TimelineItem* oldItem = dragScene.FindItem(dragHit.id);
		swprintf(number, 64, L"%+.2f", start - (oldIndex >= 0 ? dragScene.clips[(size_t)oldIndex].startSeconds : oldItem != nullptr ? oldItem->startSeconds : start));
		text = Tr(L"Slide: ") + number + Tr(L" s");
		if (std::fabs(wantedSeconds - start) > 0.05)
			text += L" \u00B7 " + Tr(L"the neighbors have no more");
	}
	else if (dragHit.part == Part::Volume)
	{
		float volume = sound->Get(ClipProperty::Volume, ToSeconds(dragStart.x) - start);
		if (volume <= GetClipPropertyInfo(ClipProperty::Volume).minimum)
			text = L"-\u221E dB";
		else
		{
			swprintf(number, 64, L"%.1f dB", volume);
			text = number;
		}
	}
	else if (dragHit.part == Part::FadeIn || dragHit.part == Part::FadeOut)
	{
		swprintf(number, 64, L"%.2f", dragHit.part == Part::FadeIn ? sound->fadeInSeconds : sound->fadeOutSeconds);
		text = number + Tr(L" s");
	}
	else
	{
		double oldStart = 0.0;
		double oldDuration = 0.0;
		int oldIndex = dragScene.FindClip(dragHit.id);
		const TimelineItem* oldItem = dragScene.FindItem(dragHit.id);
		oldStart = oldIndex >= 0 ? dragScene.clips[(size_t)oldIndex].startSeconds : oldItem != nullptr ? oldItem->startSeconds : start;
		oldDuration = oldIndex >= 0 ? dragScene.clips[(size_t)oldIndex].durationSeconds : oldItem != nullptr ? oldItem->durationSeconds : duration;
		double change = dragHit.part == Part::Cut ? start + duration - oldStart - oldDuration : duration - oldDuration;
		swprintf(number, 64, L"%+.2f", change);
		text = number + Tr(L" s");
		if (dragHit.part != Part::Cut)
		{
			swprintf(number, 64, L"%.2f", duration);
			text = number + Tr(L" s") + L"  (" + text + L")";
		}

		/* It has to be clear why it doesn't go on, another clip or the shortest length are easy to see. */
		double edge = dragHit.part == Part::Start ? start : start + duration;
		bool isLonger = dragHit.part == Part::Cut ? duration > 0.15 : dragHit.part == Part::Start ? wantedSeconds < edge : wantedSeconds > edge;
		int next = dragHit.part == Part::Cut ? FindNext(dragHit.id) : 0;
		double nextStart = 0.0;
		double nextDuration = 1.0;
		int nextLane = 0;
		if (next != 0)
			GetSpanOf(next, nextStart, nextDuration, nextLane);
		if (isLonger && nextDuration > 0.15 && std::fabs(wantedSeconds - edge) > 0.05 && start > -0.5)
			text += L" \u00B7 " + Tr(L"the file has no more");
	}

	Font font = Typography::GetFont(TextStyle::Caption);
	float width = std::ceil(Graphics::MeasureText(text, font).width) + 16.0f;
	Rect box(std::max(4.0f, std::min(bounds.width - width - 4.0f, dragPoint.x + 12.0f)), std::max(toolbarHeight + 2.0f, std::min(bounds.height - 28.0f, dragPoint.y + 14.0f)), width, 24.0f);
	TextFormat format;
	format.horizontal = TextHorizontalAlignment::Center;
	Color back = Color::FromArgb(255, 18, 20, 24);
	graphics.FillRoundedRectangle(back, box, 5.0f);
	graphics.DrawRoundedRectangle(Color::FromArgb(255, 70, 74, 82), box, 5.0f, 1.0f);
	graphics.DrawText(text, font, box, Color::FromArgb(255, 255, 255, 255), back, format);
}

void QuickCut::EditorTimeline::PaintMarks(Graphics& graphics)
{
	for (const KeyframeMark& mark : GetKeyframeMarks())
	{
		double start = 0.0;
		double duration = 0.0;
		int lane = 0;
		GetSpanOf(mark.id, start, duration, lane);
		bool isNow = std::fabs(start + mark.seconds - playheadSeconds) < KeyframeTracks::tolerance;
		bool isHot = mark.id == hotMark.id && std::fabs(mark.seconds - hotMark.seconds) < 0.001;
		float size = isHot ? 6.0f : 5.0f;
		PaintKeyframeMark(graphics, mark.center, size + 1.5f, Color::FromArgb(200, 0, 0, 0), true);
		PaintKeyframeMark(graphics, mark.center, size, isNow ? GetPalette().accentDefault : Color::FromArgb(255, 255, 255, 255), true);
	}
}

/* What's dragged floats at the pointer. A bar or a frame shows where it will be. */
void QuickCut::EditorTimeline::PaintDrop(Graphics& graphics)
{
	if (drop.isValid == false)
		return;

	const Palette& palette = GetPalette();
	float width = std::max(6.0f, (float)(dropDuration * pixelsPerSecond));
	const Lane* main = FindLane(0);
	std::wstring laneName;
	if (drop.isMain && main != nullptr)
		laneName = main->name;
	if (drop.isMain && isMagnetOn)
	{
		double position = 0.0;
		int count = 0;
		int draggedIndex = dragMode == DragMode::Move ? scene.FindClip(dragHit.id) : -1;
		for (int i = 0; i < (int)scene.clips.size() && count < drop.index; i++)
		{
			if (i == draggedIndex)
				continue;
			position = scene.clips[(size_t)i].GetEndSeconds();
			count++;
		}
		if (draggedIndex >= 0 && drop.index == 0)
			position = 0.0;
		float x = ToX(position);

		/* The bar shows where it goes, the box how long it will be. */
		Rect preview(x, main->bounds.y, width, main->bounds.height);
		graphics.FillRoundedRectangle(palette.accentDefault.WithAlpha(45), preview, 4.0f);
		graphics.DrawRoundedRectangle(palette.accentDefault.WithAlpha(210), preview, 4.0f, 1.5f);
		graphics.FillRoundedRectangle(palette.accentDefault, Rect(x - 2.0f, main->bounds.y - 3.0f, 4.0f, main->bounds.height + 6.0f), 2.0f);
	}
	else
	{
		Rect area(ToX(drop.startSeconds), main->bounds.y, width, main->bounds.height);
		if (drop.isMain == false)
		{
			bool isSound = isSoundDropped;
			const TimelineItem* item = scene.FindItem(dragHit.id);
			int index = scene.FindClip(dragHit.id);
			isSound = isSound || (item != nullptr && item->kind == TimelineItemKind::Sound) || (index >= 0 && scene.clips[(size_t)index].HasPicture() == false);
			const Lane* lane = FindLane(isSound ? Scene::soundLanes + drop.layer : drop.layer);
			if (lane != nullptr)
				laneName = lane->name;
			else if (isSound)
				laneName = L"A" + std::to_wstring(drop.layer + 1);
			if (drop.isNewLayer == false && lane != nullptr)
				area = Rect(area.x, lane->bounds.y, width, lane->bounds.height);
			else if (drop.layer > 0 && isSound == false)
				area = Rect(area.x, lanes.front().bounds.y - 24.0f, width, 20.0f);
			else if (isSound)
				area = Rect(area.x, lanes.back().bounds.Bottom() + 3.0f, width, 20.0f);
			else
			{
				/* Behind the lowest picture. */
				const Lane* lowest = main;
				for (const Lane& other : lanes)
				{
					if (other.key < Scene::mainSoundLane)
						lowest = &other;
				}
				area = Rect(area.x, lowest->bounds.Bottom() - 6.0f, width, 12.0f);
			}
		}
		graphics.FillRoundedRectangle(palette.accentDefault.WithAlpha(60), area, 4.0f);
		graphics.DrawRoundedRectangle(palette.accentDefault, area, 4.0f, 2.0f);
	}

	std::wstring caption = dropName;
	if (dropDuration > 0.01)
		caption += L"   " + GetMediaDurationLabel(dropDuration);
	if (laneName.empty() == false)
		caption = laneName + L"   " + caption;
	Font font = Typography::GetFont(TextStyle::Caption);
	float captionWidth = std::min(320.0f, Graphics::MeasureText(caption, font).width + 18.0f);
	Rect ghost(dragPoint.x + 12.0f, dragPoint.y + 8.0f, captionWidth, 22.0f);
	graphics.FillRoundedRectangle(Color::FromArgb(225, 24, 26, 32), ghost, 4.0f);
	PaintLabel(graphics, ghost, caption);
}

void QuickCut::EditorTimeline::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Rect area = GetLocalBounds();
	Color fill = Rendering::Compose(palette.solidBackgroundTertiary, GetParentSurfaceColor());
	surfaceColor = fill;
	graphics.FillRoundedRectangle(fill, area, 6.0f);
	graphics.DrawRoundedRectangle(Rendering::Compose(palette.dividerStroke, fill), area, 6.0f, 1.0f);

	/* While it's playing only the playhead is somewhere else. */
	Rect content(0.0f, toolbarHeight, bounds.width, std::max(0.0f, bounds.height - toolbarHeight));
	if (paintedContent.Show(graphics, content) == false)
	{
		PaintContent(graphics, fill);
		paintedContent.Keep(graphics, content);
	}

	PaintReadyParts(graphics);
	if (hoverSeconds >= 0.0)
	{
		/* The cut the split tool would make, or the moment the player shows. */
		const Lane* lane = tool == TimelineTool::Split ? FindLane(hoverLane) : nullptr;
		Rect line(std::round(ToX(hoverSeconds)), lane != nullptr ? lane->bounds.y - 2.0f : toolbarHeight + 2.0f, 1.0f, lane != nullptr ? lane->bounds.height + 4.0f : std::max(0.0f, bounds.height - toolbarHeight - 6.0f));
		graphics.FillRectangle(lane != nullptr ? Color::FromArgb(255, 255, 255, 255) : palette.accentDefault, line);
	}

	float x = ToX(playheadSeconds);
	if (x >= GetTrackLeft() - 1.0f && x <= bounds.width)
	{
		Color color = Rendering::Compose(palette.textPrimary, fill);
		graphics.FillRectangle(color, Rect(x - 0.75f, toolbarHeight + 2.0f, 1.5f, std::max(0.0f, bounds.height - 6.0f - toolbarHeight)));
		graphics.FillPolygon(color, { Point(x - 5.0f, toolbarHeight + 2.0f), Point(x + 5.0f, toolbarHeight + 2.0f), Point(x + 5.0f, toolbarHeight + 9.0f), Point(x, toolbarHeight + 15.0f), Point(x - 5.0f, toolbarHeight + 9.0f) });
	}
	if (graphics.IsVisible(Rect(0.0f, 0.0f, bounds.width, toolbarHeight - 1.0f)))
		PaintToolbar(graphics, fill);
	PaintDragText(graphics);
}

void QuickCut::EditorTimeline::PaintContent(Graphics& graphics, Color fill)
{
	const Palette& palette = GetPalette();
	Color separator = Rendering::Compose(palette.dividerStroke, fill);
	graphics.FillRectangle(separator, Rect(0.0f, toolbarHeight, bounds.width, 1.0f));
	graphics.FillRectangle(separator, Rect(headerWidth, toolbarHeight, 1.0f, std::max(0.0f, bounds.height - toolbarHeight - 2.0f)));
	PaintRuler(graphics, fill);

	Rect view(0.0f, GetLanesTop() - 3.0f, bounds.width, std::max(0.0f, bounds.height - GetLanesTop() - 12.0f));
	graphics.PushClip(view);
	for (int i = 0; i < (int)lanes.size(); i++)
	{
		const Rect& lane = lanes[(size_t)i].bounds;
		graphics.FillRoundedRectangle(Rendering::Compose(palette.controlFillTertiary, fill), lane, 4.0f);
		PaintLaneHeader(graphics, i, fill);
	}

	PaintCover(graphics, fill);
	graphics.PushClip(Rect(GetTrackLeft() - 7.0f, view.y, std::max(0.0f, bounds.width - GetTrackLeft() + 6.0f), view.height));
	auto isInSight = [this](const Rect& span) { return span.Right() > GetTrackLeft() - 8.0f && span.x < bounds.width; };
	const Color soundColor = Color::FromArgb(255, 36, 122, 104);
	const Lane* main = FindLane(0);
	LaneState mainState = scene.GetLane(0);
	LaneState mainSoundState = scene.GetLane(Scene::mainSoundLane);
	for (const EditorTimelineClip& clip : scene.clips)
	{
		SceneVisual visual;
		Rect span = GetSpan(clip.startSeconds, clip.durationSeconds, main->bounds);
		if (isInSight(span) == false || clip.asset == nullptr)
			continue;

		/* The sound first, the picture covers the place its name would have. */
		bool isSelected = IsSelected(clip.id);
		LaneState soundState = mainSoundState;
		soundState.isMuted = soundState.isMuted || clip.settings.isDisabled || clip.settings.IsSilent();
		if (clip.HasSound())
			PaintSound(graphics, GetSoundPart(clip, span), clip.asset, clip.settings, clip.sourceStart, clip.sourceStart + clip.sourceSeconds, clip.HasPicture() ? L"" : clip.name, soundColor, soundState, isSelected, fill);
		if (scene.GetVisual(clip.id, visual))
		{
			LaneState shownState = mainState;
			shownState.isHidden = shownState.isHidden || clip.settings.isDisabled;
			PaintClip(graphics, GetPicturePart(clip, span), visual, clip.name, shownState, isSelected, fill);
			PaintAnimationMarks(graphics, span, clip.settings.animations, clip.settings.animationSeconds); // At the bottom of the whole piece.
		}
	}

	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (clip.look.transition != LookTransition::None && clip.HasPicture() && main != nullptr && isInSight(GetTransitionBounds(clip)))
			PaintTransition(graphics, *main, clip.startSeconds, clip.durationSeconds, clip.look.transitionSeconds, clip.look.transition, clip.id);
	}

	for (const TimelineItem& item : scene.items)
	{
		int key = Scene::GetLaneOf(item);
		const Lane* lane = FindLane(key);
		SceneVisual visual;
		Rect span = lane != nullptr ? GetSpan(item.startSeconds, item.durationSeconds, lane->bounds) : Rect();
		if (lane == nullptr || isInSight(span) == false)
			continue;

		LaneState state = scene.GetLane(key);
		state.isHidden = state.isHidden || item.settings.isDisabled;
		state.isMuted = state.isMuted || item.settings.isDisabled;
		bool isSelected = IsSelected(item.id);
		if (item.kind == TimelineItemKind::Clip && scene.GetVisual(item.id, visual))
		{
			if (item.HasSound() == false)
			{
				PaintClip(graphics, span, visual, item.text, state, isSelected, fill);
				PaintAnimationMarks(graphics, span, item.settings.animations, item.settings.animationSeconds);
				continue;
			}

			/* The sound first, the picture covers the place its name would have. */
			LaneState soundState = state;
			soundState.isMuted = soundState.isMuted || item.settings.IsSilent();
			PaintSound(graphics, GetSoundPart(item, span), item.asset, item.settings, visual.sourceStart, visual.sourceStart + visual.sourceSeconds, L"", soundColor, soundState, isSelected, fill);
			PaintClip(graphics, GetPicturePart(item, span), visual, item.text, state, isSelected, fill);
			PaintAnimationMarks(graphics, span, item.settings.animations, item.settings.animationSeconds); // At the bottom of the whole piece.
		}
		else if (item.kind == TimelineItemKind::Sound && item.asset != nullptr)
			PaintSound(graphics, span, item.asset, item.settings, item.sourceStart, item.sourceStart + item.durationSeconds * item.settings.speed, item.text, soundColor, state, isSelected, fill);
		else
			PaintItem(graphics, span, item, state, isSelected, fill);
	}

	for (const TimelineItem& item : scene.items)
	{
		if (item.kind != TimelineItemKind::Clip || item.asset == nullptr || item.look.transition == LookTransition::None)
			continue;
		const Lane* lane = FindLane(Scene::GetLaneOf(item));
		if (lane != nullptr && isInSight(GetTransitionBounds(*lane, item.startSeconds, item.durationSeconds, item.look.transitionSeconds)))
			PaintTransition(graphics, *lane, item.startSeconds, item.durationSeconds, item.look.transitionSeconds, item.look.transition, item.id);
	}

	/* The empty main track keeps its place. */
	if (scene.clips.empty())
	{
		const Rect& hint = main->bounds;
		Color color = Rendering::Compose(palette.textTertiary, fill);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrongStrokeDisabled, fill), hint, 4.0f, 1.0f);
		PaintEditorGlyph(graphics, EditorGlyph::Film, Point(hint.x + 30.0f, hint.y + hint.height * 0.5f), 20.0f, color);
		if (scene.items.empty())
			graphics.DrawText(Tr(L"Drag media here or double-click it in the list"), Typography::GetFont(TextStyle::Body), Rect(hint.x + 54.0f, hint.y, std::max(0.0f, hint.width - 64.0f), hint.height), color, fill);
	}
	for (const EditorTimelineClip& clip : scene.clips)
	{
		Rect span = GetSoundPart(clip, GetSpan(clip.startSeconds, clip.durationSeconds, main->bounds));
		if (clip.HasSound() && isInSight(span))
			PaintVolume(graphics, span, clip.id, clip.settings, scene.GetLane(Scene::mainSoundLane).isMuted || clip.settings.isDisabled);
	}
	for (const TimelineItem& item : scene.items)
	{
		const Lane* lane = item.HasSound() ? FindLane(Scene::GetLaneOf(item)) : nullptr;
		Rect span = lane != nullptr ? GetSoundPart(item, GetSpan(item.startSeconds, item.durationSeconds, lane->bounds)) : Rect();
		if (lane != nullptr && isInSight(span))
			PaintVolume(graphics, span, item.id, item.settings, scene.GetLane(lane->key).isMuted || item.settings.isDisabled);
	}
	PaintMarks(graphics);
	for (const std::pair<double, double>& part : markedParts)
	{
		float left = std::max(GetTrackLeft(), ToX(part.first));
		float right = std::min(bounds.width, ToX(part.second));
		if (right > left)
			graphics.FillRectangle(Color::FromArgb(110, 232, 60, 60), Rect(left, main->bounds.y, std::max(1.0f, right - left), main->bounds.height));
	}
	PaintSlip(graphics);
	PaintEdge(graphics);
	PaintDrop(graphics);
	PaintTransitionDrop(graphics);
	PaintEffectDrop(graphics);
	PaintMarquee(graphics);
	graphics.PopClip();
	graphics.PopClip();

	if (snappedAt >= 0.0 && (dragMode == DragMode::Trim || dragMode == DragMode::Slide || drop.isValid) && isDragMoved)
		graphics.FillRectangle(Color::FromArgb(255, 255, 196, 60), Rect(std::round(ToX(snappedAt)), GetLanesTop() - 4.0f, 1.0f, std::max(0.0f, bounds.height - GetLanesTop() - 12.0f)));

	PaintMarkerNames(graphics, fill);
	PaintMarkers(graphics);
}

void QuickCut::EditorTimeline::OnBoundsChanged()
{
	UpdateView();
}




void QuickCut::EditorTimeline::OnMouseMove(const MouseEventArgs& e)
{
	pointer = e.location;
	isPointerInside = true;
	switch (dragMode)
	{
		case DragMode::Playhead: SetPlayheadSeconds(ToSeconds(e.location.x)); return;
		case DragMode::Marquee: UpdateMarquee(e.location); return;
		case DragMode::Zoom: ZoomTo(e.location.x); return;
		case DragMode::Mark: DragMark(e.location.x); return;
		case DragMode::Transition: DragTransition(e.location); return;
		case DragMode::TransitionMove: DragTransitionMove(e.location); return;
		case DragMode::Sound: DragSound(e.location); return;

		case DragMode::Move:
		case DragMode::Trim:
		case DragMode::Slip:
		case DragMode::Slide:
			DragTo(e.location);
			return;

		default: break;
	}

	UpdateHover(e.location);
	KeyframeMark mark = MarkAt(e.location);
	Hit hit = mark.id != 0 ? Hit() : HitAt(e.location);
	bool isLocked = scene.GetLane(hit.lane).isLocked;
	cursor = mark.id != 0 ? CursorType::Hand : hit.id == 0 ? CursorType::Arrow : hit.part == Part::Body || hit.part == Part::Transition || isLocked ? CursorType::Hand : hit.part == Part::Volume ? CursorType::SizeNS : CursorType::SizeWE;
	bool isMoving = tool == TimelineTool::Slip || tool == TimelineTool::Slide;
	if (isMoving && hit.id != 0 && isLocked == false)
		cursor = CursorType::SizeWE;
	Hit newHot = isLocked || tool != TimelineTool::Select ? Hit() : hit;
	if (newHot.id != hotHit.id || newHot.part != hotHit.part || newHot.lane != hotHit.lane)
		Invalidate();
	hotHit = newHot;

	/* The blade is there on all tracks, so it's always clear that a click cuts. */
	bool isOnTracks = e.location.x >= GetTrackLeft() && e.location.y >= GetLanesTop() && horizontalBar->bounds.Contains(e.location) == false;
	if (tool == TimelineTool::Split && isOnTracks && mark.id == 0)
		cursor = hit.id != 0 && isLocked ? CursorType::Arrow : CursorType::Cut;
	int command = CommandAt(e.location);
	int lane = 0;
	int laneButton = LaneButtonAt(e.location, lane);
	toolTipText = command >= 0 ? (getCommandTip ? getCommandTip((TimelineCommand)command) : L"") : MarkerAt(e.location) >= 0 ? (scene.markers[(size_t)MarkerAt(e.location)].name.empty() ? Tr(L"Marker. Right-click for its name and color.") : scene.markers[(size_t)MarkerAt(e.location)].name) : mark.id != 0 ? Tr(L"Keyframe. Right-click for its movement.") : laneButton == 0 ? Tr(L"Show or hide the track") : laneButton == 1 ? Tr(L"Lock the track") : laneButton == 2 ? Tr(L"Turn the sound of the track on or off") : laneButton == 3 ? Tr(L"Track settings") : L"";
	bool isOnCover = e.location.y >= GetLanesTop() - 2.0f && GetCoverBounds().Contains(e.location);
	if (isOnCover)
	{
		cursor = CursorType::Hand;
		toolTipText = Tr(L"Click to change the cover");
	}
	if (isOnCover != isCoverHot)
		Invalidate();
	isCoverHot = isOnCover;
	if (toolTipText.empty() && isLocked == false && command < 0)
	{
		if (hotHit.part == Part::Cut)
			toolTipText = Tr(L"Move the cut: one clip gets longer, the other one shorter");
		else if (hotHit.part == Part::Volume)
			toolTipText = Tr(L"Volume. At the bottom the sound is off.");
		else if (hotHit.part == Part::FadeIn || hotHit.part == Part::FadeOut)
			toolTipText = Tr(hotHit.part == Part::FadeIn ? L"Fade in" : L"Fade out");
	}
	bool isOnCancel = GetTaskCancelBounds().Contains(e.location);
	if (isOnCancel)
	{
		cursor = CursorType::Hand;
		toolTipText = Tr(L"Cancel");
	}
	if (isOnCancel != isTaskCancelHot)
		InvalidateToolbar();
	isTaskCancelHot = isOnCancel;
	if (isMoving && hit.id != 0 && isLocked == false && command < 0)
		toolTipText = tool == TimelineTool::Slip ? Tr(L"Drag to show another part of the file") : Tr(L"Drag to move the clip between its neighbors");
	int transition = isMoving == false && (hit.part == Part::Transition || hit.part == Part::TransitionEnd) ? hit.id : 0;
	if (transition != 0)
	{
		double start = 0.0;
		double duration = 0.0;
		float seconds = 0.6f;
		LookTransition value = LookTransition::None;
		int lane = 0;
		GetTransitionInfo(transition, start, duration, seconds, value, lane);
		toolTipText = Tr(GetLookTransitionName(value)) + L". " + Tr(L"Drag it to another cut, or drag the right edge to change the length.");
	}
	if (command != hotCommand)
		InvalidateToolbar();
	bool isChanged = laneButton != hotLaneButton || (laneButton >= 0 && lane != hotLane) || mark.id != hotMark.id || mark.seconds != hotMark.seconds || transition != hotTransition;
	hotTransition = transition;
	hotCommand = command;
	hotLane = lane;
	hotLaneButton = laneButton;
	hotMark = mark;
	if (isChanged)
		Invalidate();
}

void QuickCut::EditorTimeline::OnMouseLeave()
{
	isPointerInside = false;
	if (isCoverHot)
		Invalidate();
	isCoverHot = false;
	InvalidateStrip(hoverSeconds);
	InvalidateToolbar();
	if (hotLaneButton >= 0 || hotTransition != 0 || hotHit.id != 0 || hotMark.id != 0)
		Invalidate();
	hotCommand = -1;
	hotLaneButton = -1;
	hotTransition = 0;
	hotHit = Hit();
	hotMark = KeyframeMark();
	if (hoverSeconds >= 0.0 && isAxisOn && onHovered)
		onHovered(-1.0);
	hoverSeconds = -1.0;
}

bool QuickCut::EditorTimeline::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1)
		return false;

	/* Keys such as Delete are for the timeline from now on and not for a text box. */
	if (window != nullptr)
		window->SetFocusControl(nullptr, false);
	dragStart = e.location;
	dragPoint = e.location;
	isDragMoved = false;
	snappedAt = -1.0;

	pressedCommand = CommandAt(e.location);
	pressedLaneButton = LaneButtonAt(e.location, pressedLane);
	Invalidate();
	if (pressedCommand >= 0 || pressedLaneButton >= 0)
		return true;

	if (GetTaskCancelBounds().Contains(e.location))
	{
		if (onTaskCanceled)
			onTaskCanceled();
		return true;
	}
	if (GetZoomBounds().Contains(e.location))
	{
		dragMode = DragMode::Zoom;
		ZoomTo(e.location.x);
		return true;
	}
	if (e.location.y < toolbarHeight || e.location.x < headerWidth)
		return true;

	isCoverPressed = e.location.y >= GetLanesTop() - 2.0f && GetCoverBounds().Contains(e.location);
	if (isCoverPressed)
		return true;

	int marker = MarkerAt(e.location);
	if (marker >= 0)
	{
		SetPlayheadSeconds(scene.markers[(size_t)marker].seconds);
		return true;
	}

	/* A keyframe: a click goes there, dragging moves it. */
	KeyframeMark mark = MarkAt(e.location);
	if (mark.id != 0)
	{
		double start = 0.0;
		double duration = 0.0;
		int lane = 0;
		GetSpanOf(mark.id, start, duration, lane);
		Select(mark.id);
		SetPlayheadSeconds(start + mark.seconds);
		draggedMark = mark;
		dragScene = scene;
		dragMode = DragMode::Mark;
		return true;
	}

	Hit hit = HitAt(e.location);
	if (tool == TimelineTool::Split && hit.id != 0)
	{
		if (hoverSeconds >= 0.0 && onSplit && scene.GetLane(hit.lane).isLocked == false)
			onSplit(hit.id, hoverSeconds);
		return true;
	}

	/* With Ctrl one after the other is added to the selection or taken away again. */
	if (hit.id != 0 && hit.part != Part::Transition && hit.part != Part::TransitionEnd && (GetKeyState(VK_CONTROL) & 0x8000) != 0)
	{
		std::vector<int> ids = GetSelection();
		bool isKnown = IsSelected(hit.id);
		for (int id : GetGroupOf(hit.id))
		{
			ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
			if (isKnown == false)
				ids.push_back(id);
		}
		SelectMany(ids);
		return true;
	}
	if (hit.id == 0)
	{
		if (e.location.y < GetLanesTop())
		{
			/* The playhead is dragged only in the strip with the time sectors and the cache. */
			if (IsOnRuler(e.location))
			{
				dragMode = DragMode::Playhead;
				SetPlayheadSeconds(ToSeconds(e.location.x));
			}
			return true;
		}

		bool isOnTracks = e.location.x >= GetTrackLeft() && e.location.x <= GetTrackLeft() + GetTrackWidth() && e.location.y < bounds.height - 14.0f;
		if (tool == TimelineTool::Select)
		{
			/* An empty place of the tracks begins a frame that selects several clips and items. */
			if (isOnTracks)
			{
				dragMode = DragMode::Marquee;
				isMarqueeAdditive = (GetKeyState(VK_CONTROL) & 0x8000) != 0 || (GetKeyState(VK_SHIFT) & 0x8000) != 0;
				marqueeBaseSelection = GetSelection();
				marqueePreviousTransition = selectedTransition;
				hotHit = Hit();
			}
			return true;
		}
		if (isOnTracks)
			Select(0);
		return true;
	}

	/* With the selection tool the key Alt does the same, together with Shift the clip slides. */
	bool isWithAlt = tool == TimelineTool::Select && hit.part == Part::Body && (GetKeyState(VK_MENU) & 0x8000) != 0;
	if (tool == TimelineTool::Slip || tool == TimelineTool::Slide || isWithAlt)
	{
		if (IsSelected(hit.id) == false)
			Select(hit.id);
		if (scene.GetLane(hit.lane).isLocked)
			return true;

		double start = 0.0;
		double duration = 0.0;
		int lane = 0;
		GetSpanOf(hit.id, start, duration, lane);
		dragHit = hit;
		dragHit.part = Part::Body;
		dragScene = scene;
		dragOffset = ToSeconds(e.location.x) - start;
		dropDuration = duration;
		dragMode = tool == TimelineTool::Slide || (isWithAlt && (GetKeyState(VK_SHIFT) & 0x8000) != 0) ? DragMode::Slide : DragMode::Slip;
		return true;
	}

	if (hit.part == Part::Transition || hit.part == Part::TransitionEnd)
	{
		SelectTransition(hit.id);
		double start = 0.0;
		double duration = 0.0;
		float seconds = 0.6f;
		LookTransition value = LookTransition::None;
		int lane = 0;
		GetTransitionInfo(hit.id, start, duration, seconds, value, lane);
		bool isLocked = scene.GetLane(lane).isLocked;
		dragHit = hit;
		dragScene = scene;
		dragOffset = hit.part == Part::TransitionEnd ? 2.0 * ToSeconds(e.location.x) - seconds : ToSeconds(e.location.x) - start - seconds;
		if (hit.part == Part::TransitionEnd && isLocked == false)
			dragMode = DragMode::Transition;
		else if (hit.part == Part::Transition && isLocked == false)
		{
			/* Its middle moves the transition to another cut. */
			dragMode = DragMode::TransitionMove;
			transitionDragFrom = hit.id;
			transitionDragValue = value;
			transitionDragSeconds = seconds;
			transitionDropClip = hit.id;
			transitionDropName = Tr(GetLookTransitionName(value));
		}
		else
			SetPlayheadSeconds(start);
		return true;
	}

	/* A cut belongs to both clips, whichever is selected stays it. */
	std::vector<int> group = GetGroupOf(hit.id);
	if (IsSelected(hit.id) == false && hit.part != Part::Cut)
		group.size() > 1 ? SelectMany(group) : Select(hit.id);
	if (onClicked && hit.part != Part::Cut)
	{
		/* On the strip of the sound, below the picture of a clip. */
		int clicked = scene.FindClip(hit.id);
		const TimelineItem* clickedItem = scene.FindItem(hit.id);
		const Lane* place = FindLane(hit.lane);
		bool isClip = clicked >= 0 || (clickedItem != nullptr && clickedItem->kind == TimelineItemKind::Clip && clickedItem->HasSound());
		Rect picture = isClip && place != nullptr ? (clicked >= 0 ? GetPicturePart(scene.clips[(size_t)clicked], place->bounds) : GetPicturePart(*clickedItem, place->bounds)) : Rect();
		bool isLoud = clicked < 0 || scene.clips[(size_t)clicked].HasSound();
		onClicked(isClip && isLoud && (e.location.y > picture.Bottom() || (clicked >= 0 && scene.clips[(size_t)clicked].HasPicture() == false)));
	}
	if (scene.GetLane(hit.lane).isLocked)
		return true;

	double start = 0.0;
	double duration = 0.0;
	int lane = 0;
	GetSpanOf(hit.id, start, duration, lane);
	const TimelineItem* item = scene.FindItem(hit.id);
	int index = scene.FindClip(hit.id);
	dragHit = hit;
	dragScene = scene;
	dragOffset = ToSeconds(e.location.x) - (hit.part == Part::End || hit.part == Part::Cut ? start + duration : start);
	dropDuration = duration;
	dropName = item != nullptr ? item->text.substr(0, 40) : scene.clips[(size_t)index].name;
	isSoundDropped = false;
	if (hit.part == Part::FadeIn || hit.part == Part::FadeOut || hit.part == Part::Volume)
	{
		/* From the length it really has, the handle of a very short fade is drawn a little beside it. */
		const ClipSettings* sound = FindSound(hit.id);
		double length = hit.part == Part::FadeIn ? sound->fadeInSeconds : sound->fadeOutSeconds;
		dragOffset = hit.part == Part::FadeIn ? ToSeconds(e.location.x) - start - length : start + duration - ToSeconds(e.location.x) - length;
		dragMode = DragMode::Sound;
		return true;
	}
	dragMode = hit.part == Part::Body ? DragMode::Move : DragMode::Trim;
	return true;
}

void QuickCut::EditorTimeline::OnMouseUp(const MouseEventArgs& e)
{
	DragMode mode = dragMode;
	dragMode = DragMode::None;
	snappedAt = -1.0;
	Invalidate();
	switch (mode)
	{
		case DragMode::Move:
			if (isDragMoved == false)
			{
				std::vector<int> group = GetGroupOf(dragHit.id);
				group.size() > 1 ? SelectMany(group) : Select(dragHit.id);
				break;
			}
			StartChange();
			if (otherSelected.empty())
				ApplyDrop();
			else
			{
				double start = 0.0;
				double duration = 0.0;
				int lane = 0;
				GetSpanOf(dragHit.id, start, duration, lane);
				MoveSelection(drop.isMain && isMagnetOn ? ToSeconds(e.location.x) - dragOffset - start : drop.startSeconds - start);
			}
			MoveLinkedItems(dragScene, scene, links);
			drop = DropTarget();
			UpdateView();
			ReportChange(true);
			break;

		case DragMode::Trim:
			if (isDragMoved == false)
				break;
			if (isMagnetOn && dragHit.part != Part::Cut)
			{
				scene.CloseGaps();
				if (scene.FindClip(dragHit.id) >= 0)
				{
					for (TimelineItem& item : scene.items)
					{
						const TimelineItem* old = dragScene.FindItem(item.id);
						if (old != nullptr)
							item = *old; // From where they were, now with the final places of the clips.
					}
					MoveLinkedItems(dragScene, scene, links);
				}
			}
			UpdateView();
			ReportChange(true);
			break;

		case DragMode::Slip:
		case DragMode::Slide:
			UpdateView();
			if (isDragMoved)
				ReportChange(true);
			break;

		case DragMode::Marquee:
			if (isDragMoved)
				UpdateMarquee(e.location);
			else if (isMarqueeAdditive == false)
				Select(0);
			isMarqueeAdditive = false;
			marqueeBaseSelection.clear();
			marqueePreviousTransition = 0;
			Invalidate();
			break;

		case DragMode::Mark:
			draggedMark = KeyframeMark();
			if (isDragMoved)
				ReportChange(true);
			break;

		case DragMode::Sound:
		case DragMode::Transition:
			if (isDragMoved)
				ReportChange(true);
			break;

		case DragMode::TransitionMove:
		{
			int from = transitionDragFrom;
			int target = transitionDropClip;
			LookTransition value = transitionDragValue;
			float seconds = transitionDragSeconds;
			transitionDragFrom = 0;
			transitionDropClip = 0;
			transitionDropName.clear();
			Invalidate();
			if (from == 0)
				break;

			double start = 0.0;
			double duration = 0.0;
			float current = 0.6f;
			LookTransition old = LookTransition::None;
			int lane = 0;
			if (GetTransitionInfo(from, start, duration, current, old, lane) == false)
				break;
			if (isDragMoved == false || target == from)
			{
				/* A click shows the cut where the transition is. */
				SetPlayheadSeconds(start);
				break;
			}
			if (target == 0)
				break;

			double targetStart = 0.0;
			double targetDuration = 0.0;
			float targetSeconds = 0.6f;
			LookTransition targetOld = LookTransition::None;
			int targetLane = 0;
			if (GetTransitionInfo(target, targetStart, targetDuration, targetSeconds, targetOld, targetLane) == false)
				break;

			StartChange();
			SetTransition(from, LookTransition::None, current);
			SetTransition(target, value, seconds);
			GetTransitionInfo(target, targetStart, targetDuration, targetSeconds, targetOld, targetLane);
			SelectTransition(target);
			SetPlayheadSeconds(targetStart);
			ReportChange(true);
			break;
		}

		default:
			break;
	}
	dropName.clear();

	bool isCoverClicked = isCoverPressed && GetCoverBounds().Contains(e.location);
	isCoverPressed = false;
	if (isCoverClicked)
	{
		if (onCover)
			onCover();
		return;
	}

	int command = pressedCommand;
	int button = pressedLaneButton;
	int lane = pressedLane;
	pressedCommand = -1;
	pressedLaneButton = -1;
	if (command >= 0 && command == CommandAt(e.location))
		ActivateCommand(command);

	int releasedLane = 0;
	if (button < 0 || LaneButtonAt(e.location, releasedLane) != button || releasedLane != lane)
		return;

	if (button == 3)
	{
		const Lane* shown = FindLane(lane);
		if (shown != nullptr)
		{
			Rect place = GetLaneButton(*shown, button);
			ShowLaneMenu(lane, LocalToWindow(Point(place.x, place.Bottom() + 2.0f)));
		}
		return;
	}

	LaneState& state = scene.lanes[lane == 0 && button == 2 ? Scene::mainSoundLane : lane];
	bool& value = button == 0 ? state.isHidden : button == 1 ? state.isLocked : state.isMuted;
	value = value == false;
	ReportChange(true);
}

/* Escape or another window: everything goes back to where it was. */
void QuickCut::EditorTimeline::OnCaptureLost()
{
	bool isUndone = (dragMode == DragMode::Trim || dragMode == DragMode::Slip || dragMode == DragMode::Slide || dragMode == DragMode::Transition || dragMode == DragMode::Sound) && isDragMoved;
	bool wasMarquee = dragMode == DragMode::Marquee;
	std::vector<int> marqueeBase = marqueeBaseSelection;
	int previousTransition = marqueePreviousTransition;
	dragMode = DragMode::None;
	transitionDropClip = 0;
	transitionDragFrom = 0;
	transitionDropName.clear();
	drop = DropTarget();
	dropName.clear();
	snappedAt = -1.0;
	draggedMark = KeyframeMark();
	pressedCommand = -1;
	pressedLaneButton = -1;
	isCoverPressed = false;
	isMarqueeAdditive = false;
	marqueeBaseSelection.clear();
	marqueePreviousTransition = 0;
	if (isUndone)
	{
		scene.clips = dragScene.clips;
		scene.items = dragScene.items;
		UpdateView();
		ReportChange(true);
	}
	if (wasMarquee)
	{
		/* Escape takes the frame away and gives back what was selected before it. */
		if (previousTransition != 0)
			SelectTransition(previousTransition);
		else if (marqueeBase != GetSelection() || selectedTransition != 0)
			SelectMany(marqueeBase);
	}
	Invalidate();
	Control::OnCaptureLost();
}

/* Ctrl zooms, Alt or Shift go sideways. Without them the wheel moves the lanes when they don't fit, otherwise it goes sideways too. */
bool QuickCut::EditorTimeline::OnMouseWheel(const MouseEventArgs& e)
{
	float direction = e.wheelDelta > 0 ? -1.0f : 1.0f;
	bool isZooming = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
	bool isSideways = (GetKeyState(VK_SHIFT) & 0x8000) != 0 || (GetKeyState(VK_MENU) & 0x8000) != 0;
	if (isZooming)
	{
		SetScale(pixelsPerSecond * (direction < 0.0f ? 1.2 : 1.0 / 1.2), std::max(GetTrackLeft(), e.location.x));
		return true;
	}

	if (verticalBar->visible && isSideways == false)
	{
		laneScroll += direction * 40.0f;
		UpdateLanes();
		UpdateBars();
		Invalidate();
		return true;
	}
	SetScroll(scrollSeconds + direction * GetTrackWidth() / pixelsPerSecond * 0.12);
	return true;
}

std::vector<int> QuickCut::EditorTimeline::GetAccessibleIds() const
{
	struct Entry
	{
		int id;
		float lane;
		double start;
	};

	std::vector<Entry> entries;
	auto addEntry = [&](int id)
	{
		double start = 0.0;
		double duration = 0.0;
		int key = 0;
		if (GetSpanOf(id, start, duration, key) == false)
			return;
		const Lane* lane = FindLane(key);
		if (lane != nullptr)
			entries.push_back({ id, lane->bounds.y, start });
	};
	for (const EditorTimelineClip& clip : scene.clips)
		addEntry(clip.id);
	for (const TimelineItem& item : scene.items)
		addEntry(item.id);
	std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.lane != b.lane ? a.lane < b.lane : a.start < b.start; });
	std::vector<int> ids;
	for (const Entry& entry : entries)
		ids.push_back(entry.id);
	return ids;
}

void QuickCut::EditorTimeline::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Group;
	element.name = Tr(L"Timeline");
}

/* First what's on the tracks, then the buttons above them. */
int QuickCut::EditorTimeline::GetAccessiblePartCount() const
{
	return (int)(scene.clips.size() + scene.items.size()) + (int)TimelineCommand::Count + 1; // The last one is the cover.
}

void QuickCut::EditorTimeline::DescribePart(int part, AccessibleElement& element) const
{
	std::vector<int> ids = GetAccessibleIds();
	int entries = (int)(scene.clips.size() + scene.items.size());
	if (part >= entries)
	{
		int command = part - entries;
		if (command == (int)TimelineCommand::Count)
		{
			element.role = AccessibleRole::Button;
			element.name = Tr(L"Click to change the cover");
			element.canClick = true;
			element.bounds = GetCoverBounds();
			return;
		}
		if (IsCommandShown(command) == false)
			return;
		element.role = AccessibleRole::Button;
		element.name = getCommandTip ? getCommandTip((TimelineCommand)command) : L"";
		std::replace(element.name.begin(), element.name.end(), L'\n', L' ');
		element.isEnabled = IsCommandUsable(command);
		element.canClick = true;
		element.bounds = GetCommandBounds(command);
		return;
	}
	if (part >= (int)ids.size())
		return;

	double start = 0.0;
	double duration = 0.0;
	int key = 0;
	int id = ids[(size_t)part];
	GetSpanOf(id, start, duration, key);
	const Lane* lane = FindLane(key);
	std::wstring name;
	for (const EditorTimelineClip& clip : scene.clips)
		name = clip.id == id ? clip.name : name;
	for (const TimelineItem& item : scene.items)
		name = item.id == id ? item.text : name;
	std::replace(name.begin(), name.end(), L'\n', L' ');
	element.role = AccessibleRole::ListItem;
	element.name = name + L", " + lane->name + L", " + FormatSpokenTime(start) + L" \u2013 " + FormatSpokenTime(start + duration);
	element.canClick = true;
	element.selectState = IsSelected(id) ? 1 : 0;
	element.bounds = GetSpan(start, duration, lane->bounds);
}

/* Enter goes to the start of a clip, or presses a button. */
void QuickCut::EditorTimeline::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	std::vector<int> ids = GetAccessibleIds();
	int entries = (int)(scene.clips.size() + scene.items.size());
	if (part >= entries && part < GetAccessiblePartCount())
	{
		if (action == AccessibleAction::ScrollTo)
		{
			if (activePart != part)
				SetActivePart(part);
			return;
		}
		activePart = part;
		if (part - entries == (int)TimelineCommand::Count)
		{
			if (onCover)
				onCover();
			return;
		}
		dragStart = Point(); // Not on the arrow of the button.
		ActivateCommand(part - entries);
		return;
	}
	if (part < 0 || part >= (int)ids.size())
		return;

	double start = 0.0;
	double duration = 0.0;
	int key = 0;
	GetSpanOf(ids[(size_t)part], start, duration, key);
	if (action == AccessibleAction::ScrollTo)
	{
		double shown = GetTrackWidth() / pixelsPerSecond;
		if (start < scrollSeconds || start > scrollSeconds + shown * 0.9)
			SetScroll(std::max(0.0, start - shown * 0.1));
		if (activePart != part)
			SetActivePart(part);
		return;
	}
	activePart = part;
	Select(ids[(size_t)part]);
	if (action == AccessibleAction::Click && onPlayheadChanged)
	{
		SetPlayheadSeconds(start);
		onPlayheadChanged((float)start);
	}
}

/* What the arrow keys reach is selected, so every hotkey works on it. */
void QuickCut::EditorTimeline::OnActivePartChanged()
{
	std::vector<int> ids = GetAccessibleIds();
	if (activePart >= 0 && activePart < (int)ids.size())
		Select(ids[(size_t)activePart]);
}
