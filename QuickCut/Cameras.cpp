#include "Cameras.h"

#include <algorithm>
#include <cmath>

#include "Editor.h"






bool QuickCut::GetCameraPart(const EditorTimelineClip& clip, int camera, double& from, double& to)
{
	if (clip.cameras == nullptr || camera < 0 || camera >= (int)clip.cameras->size() || clip.durationSeconds <= 0.0)
		return false;

	const CameraAngle& angle = (*clip.cameras)[(size_t)camera];
	double start = clip.sourceStart - (*clip.cameras)[(size_t)clip.camera].fileStart + angle.fileStart;
	double speed = clip.sourceSeconds / clip.durationSeconds;
	from = std::max(0.0, -start / speed);
	to = std::min(clip.durationSeconds, (angle.asset->info.durationSeconds - start) / speed);
	return to - from > 0.05;
}

int QuickCut::SwitchCamera(Scene& scene, int id, int camera, double localSeconds, double needed, int& nextId)
{
	const double shortest = 0.1;
	int index = scene.FindClip(id);
	double from = 0.0;
	double to = 0.0;
	if (index < 0 || GetCameraPart(scene.clips[(size_t)index], camera, from, to) == false || scene.clips[(size_t)index].camera == camera || needed < from - 0.001 || needed > to + 0.001)
		return 0;

	/* The part with the new camera is cut out first, then it gets the other file. */
	double duration = scene.clips[(size_t)index].durationSeconds;
	from = std::max(from, localSeconds);
	if (from > shortest && from < duration - shortest)
	{
		EditorTimelineClip rest;
		if (SplitClip(scene.clips[(size_t)index], rest, from) == false)
			return 0;
		rest.id = nextId++;
		scene.clips.insert(scene.clips.begin() + index + 1, rest);
		index++;
		to -= from;
		duration -= from;
	}
	if (to > shortest && to < duration - shortest)
	{
		EditorTimelineClip rest;
		if (SplitClip(scene.clips[(size_t)index], rest, to))
		{
			rest.id = nextId++;
			scene.clips.insert(scene.clips.begin() + index + 1, rest);
		}
	}

	EditorTimelineClip& clip = scene.clips[(size_t)index];
	const std::vector<CameraAngle>& angles = *clip.cameras;
	double longest = angles[(size_t)camera].asset->info.durationSeconds - clip.sourceSeconds;
	clip.sourceStart = std::max(0.0, std::min(std::max(0.0, longest), clip.sourceStart - angles[(size_t)clip.camera].fileStart + angles[(size_t)camera].fileStart));
	clip.asset = angles[(size_t)camera].asset;
	clip.name = clip.asset->info.fileName;
	clip.camera = camera;
	clip.settings.audioTrack = 0;
	clip.settings.isStabilized = false;
	clip.settings.isTracked = false;
	clip.settings.motion = nullptr;
	clip.settings.smoothMotion = nullptr;
	clip.settings.track = nullptr;
	clip.settings.beats = nullptr;

	/* Every camera keeps its own colors in all of its pieces. */
	for (const EditorTimelineClip& other : scene.clips)
	{
		if (other.id == clip.id || other.cameras != clip.cameras || other.camera != camera)
			continue;
		clip.settings.CopyColors(other.settings);
		break;
	}
	return clip.id;
}

bool QuickCut::SwitchCameraSound(TimelineItem& sound, const std::vector<CameraAngle>& cameras, int camera)
{
	auto old = std::find_if(cameras.begin(), cameras.end(), [&sound](const CameraAngle& angle) { return sound.asset != nullptr && angle.asset->info.path == sound.asset->info.path; });
	if (old == cameras.end() || camera < 0 || camera >= (int)cameras.size() || cameras[(size_t)camera].asset->info.hasAudio == false)
		return false;

	/* What the other camera didn't record stays silent. */
	const CameraAngle& angle = cameras[(size_t)camera];
	double speed = std::max(0.05f, sound.settings.speed);
	double start = sound.sourceStart - old->fileStart + angle.fileStart;
	double missing = std::max(0.0, -start / speed);
	double end = std::min(sound.durationSeconds, (angle.asset->info.durationSeconds - start) / speed);
	if (end - missing < 0.1)
		return false;

	sound.asset = angle.asset;
	sound.text = angle.asset->info.fileName;
	sound.settings.audioTrack = 0;
	sound.settings.beats = nullptr;
	sound.sourceStart = std::max(0.0, start);
	sound.startSeconds += missing;
	sound.durationSeconds = end - missing;
	if (missing > 0.0)
		sound.ShiftContents(missing);
	return true;
}




QuickCut::EditorCameraPanel::EditorCameraPanel()
{
	showsHover = false;
	navigatesParts = true;
	visible = false;
	closeButton = Add(std::make_unique<EditorIconButton>(EditorGlyph::Close, 16.0f));
	closeButton->onClick = [this]()
	{
		if (onClosed)
			onClosed();
	};
	soundButton = Add(std::make_unique<EditorCommandButton>(L"", EditorGlyph::Volume, EditorButtonStyle::Standard));
	soundButton->onClick = [this]()
	{
		if (onSoundMenu)
			onSoundMenu(soundButton->LocalToWindow(Point(0.0f, soundButton->bounds.height + 4.0f)));
	};
}

std::wstring QuickCut::EditorCameraPanel::GetName(const std::vector<CameraAngle>& cameras, int index)
{
	return std::to_wstring(index + 1) + L"  " + cameras[(size_t)index].asset->info.fileName;
}

void QuickCut::EditorCameraPanel::SetCameras(const CameraGroup& newCameras, int newActive, int newSoundCamera)
{
	if (cameras != newCameras)
	{
		Stop();
		cameras = newCameras;
		tiles.clear();
		for (size_t i = 0; cameras != nullptr && i < std::min((size_t)maximumCount, cameras->size()); i++)
			tiles.push_back(std::make_unique<Tile>());
		OnBoundsChanged();
		Invalidate();
	}
	if (active != newActive || soundCamera != newSoundCamera)
		Invalidate();
	active = newActive;
	soundCamera = newSoundCamera;
	closeButton->toolTipText = Tr(L"Close the cameras");
	soundButton->toolTipText = Tr(L"The camera whose sound is heard");
	soundButton->visible = soundCamera >= 0 && cameras != nullptr;
	std::wstring name = soundButton->visible ? Tr(L"Sound: ") + GetName(*cameras, soundCamera) : L"";
	if (soundButton->GetText() != name)
	{
		soundButton->SetText(name);
		OnBoundsChanged();
	}
}

/* The small copy is good enough here. */
QuickCut::MediaInfo QuickCut::EditorCameraPanel::GetInfo(int index) const
{
	const std::shared_ptr<MediaAsset>& asset = (*cameras)[(size_t)index].asset;
	return asset->proxy != nullptr && asset->proxy->isReady ? asset->proxy->info : asset->info;
}

void QuickCut::EditorCameraPanel::ShowFrame(Tile& tile)
{
	tile.picture = tile.frame.width > 0 ? CreateMediaBitmap(tile.frame.width, tile.frame.height, tile.frame.pixels) : nullptr;
	Invalidate();
}

void QuickCut::EditorCameraPanel::Update(double seconds, bool isPlaying)
{
	if (visible == false || cameras == nullptr)
		return;

	/* A jump, or the clock of the streams and the one of the player went apart. */
	bool isJump = isPlaying && (wasPlaying == false || seconds < lastSeconds - 0.05 || seconds > lastSeconds + 1.0);
	wasPlaying = isPlaying;
	lastSeconds = seconds;
	std::vector<FrameRequest> requests;
	bool isAsked = false;
	for (int i = 0; i < (int)tiles.size(); i++)
	{
		Tile& tile = *tiles[(size_t)i];
		const CameraAngle& angle = (*cameras)[(size_t)i];
		double time = seconds + angle.fileStart;
		bool isCovered = time >= -0.001 && time < angle.asset->info.durationSeconds;
		if (isCovered != tile.isCovered)
			Invalidate();
		tile.isCovered = isCovered;
		if (isCovered == false)
		{
			tile.stream = nullptr;
			tile.key.clear();
			continue;
		}

		if (isPlaying)
		{
			if (tile.stream == nullptr || isJump)
			{
				MediaInfo info = GetInfo(i);
				tile.stream = std::make_unique<MediaFrameStream>();
				tile.streamStart = seconds;
				tile.stream->Start(info.path, info, std::max(0.0, time), decodeWidth, decodeHeight, streamRate);
				tile.key.clear();
			}
			if (tile.stream->Take(seconds - tile.streamStart, tile.frame))
				ShowFrame(tile);
			continue;
		}

		tile.stream = nullptr;
		FrameRequest request;
		request.info = GetInfo(i);
		request.seconds = std::max(0.0, time);
		request.maxWidth = decodeWidth;
		request.maxHeight = decodeHeight;
		request.key = std::to_wstring(i) + L"|" + std::to_wstring((long long)std::llround(time * 1000.0)) + L"|" + request.info.path;
		if (tile.key == request.key)
			continue;

		if (loader == nullptr)
			loader = std::make_unique<FrameLoader>();
		std::shared_ptr<const MediaDecodedFrame> frame = loader->Find(request.key);
		if (frame != nullptr)
		{
			tile.key = request.key;
			tile.frame = *frame;
			ShowFrame(tile);
			continue;
		}
		requests.push_back(request);
		isAsked = true;
	}
	if (isAsked)
		loader->Request(requests);
}

void QuickCut::EditorCameraPanel::Stop()
{
	for (std::unique_ptr<Tile>& tile : tiles)
	{
		tile->stream = nullptr;
		tile->key.clear();
	}
	wasPlaying = false;
}

const QuickCut::MediaDecodedFrame* QuickCut::EditorCameraPanel::GetFrame(int camera) const
{
	return camera >= 0 && camera < (int)tiles.size() && tiles[(size_t)camera]->frame.width > 0 ? &tiles[(size_t)camera]->frame : nullptr;
}




/* As many columns as make the pictures the largest. */
LightWinUI3::Rect QuickCut::EditorCameraPanel::GetTile(int index) const
{
	const float gap = 8.0f;
	int count = std::max(1, (int)tiles.size());
	Rect area(10.0f, 40.0f, std::max(1.0f, bounds.width - 20.0f), std::max(1.0f, bounds.height - 40.0f - (soundButton->visible ? 68.0f : 32.0f)));
	float best = 0.0f;
	int columns = 1;
	for (int i = 1; i <= count; i++)
	{
		int rows = (count + i - 1) / i;
		float width = std::min((area.width - gap * (i - 1)) / i, (area.height - gap * (rows - 1)) / rows * 16.0f / 9.0f);
		if (width <= best + 0.5f)
			continue;
		best = width;
		columns = i;
	}
	float height = best * 9.0f / 16.0f;
	float left = area.x + (area.width - best * columns - gap * (columns - 1)) * 0.5f;
	return Rect(std::round(left + (index % columns) * (best + gap)), std::round(area.y + (index / columns) * (height + gap)), std::round(best), std::round(height));
}

int QuickCut::EditorCameraPanel::TileAt(Point point) const
{
	for (int i = 0; i < (int)tiles.size(); i++)
	{
		if (GetTile(i).Contains(point))
			return i;
	}
	return -1;
}

void QuickCut::EditorCameraPanel::OnBoundsChanged()
{
	closeButton->SetBounds(bounds.width - 36.0f, 6.0f, 28.0f, 28.0f);
	if (soundButton->visible)
		soundButton->SetBounds(10.0f, bounds.height - 38.0f, std::min(bounds.width - 20.0f, soundButton->GetPreferredWidth()), 28.0f);
}

void QuickCut::EditorCameraPanel::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color fill = Rendering::Compose(palette.solidBackgroundTertiary, GetParentSurfaceColor());
	surfaceColor = fill;
	graphics.FillRoundedRectangle(fill, GetLocalBounds(), 6.0f);
	graphics.DrawText(Tr(L"Cameras"), Typography::GetFont(TextStyle::BodyStrong), Rect(12.0f, 8.0f, bounds.width - 60.0f, 24.0f), Rendering::Compose(palette.textPrimary, fill), fill);
	Font font = Typography::GetFont(TextStyle::Caption);
	TextFormat centered;
	centered.horizontal = TextHorizontalAlignment::Center;
	if (tiles.empty())
	{
		graphics.DrawText(Tr(L"There are no cameras at the playhead."), font, Rect(10.0f, bounds.height * 0.5f - 10.0f, bounds.width - 20.0f, 20.0f), Rendering::Compose(palette.textSecondary, fill), fill, centered);
		return;
	}

	Color white = Color::FromArgb(255, 255, 255, 255);
	for (int i = 0; i < (int)tiles.size(); i++)
	{
		const Tile& tile = *tiles[(size_t)i];
		Rect area = GetTile(i);
		graphics.FillRectangle(Color::FromArgb(255, 0, 0, 0), area);
		if (tile.isCovered && tile.picture != nullptr)
		{
			float scale = std::min(area.width / tile.picture->GetWidth(), area.height / tile.picture->GetHeight());
			float width = tile.picture->GetWidth() * scale;
			float height = tile.picture->GetHeight() * scale;
			graphics.DrawImage(tile.picture.get(), Rect(area.x + (area.width - width) * 0.5f, area.y + (area.height - height) * 0.5f, width, height));
		}
		else if (tile.isCovered == false)
			graphics.DrawText(Tr(L"No picture here"), font, area, Color::FromArgb(255, 170, 174, 182), Color::FromArgb(255, 0, 0, 0), centered);

		std::wstring name = GetName(*cameras, i);
		float width = std::min(area.width - 8.0f, std::ceil(Graphics::MeasureText(name, font).width) + 14.0f);
		Rect badge(area.x + 4.0f, area.Bottom() - 24.0f, width, 20.0f);
		TextFormat format;
		format.ellipsis = true;
		graphics.FillRoundedRectangle(Color::FromArgb(190, 0, 0, 0), badge, 4.0f);
		graphics.DrawText(name, font, Rect(badge.x + 6.0f, badge.y, badge.width - 8.0f, badge.height), white, format);
		if (i == active)
			graphics.DrawRoundedRectangle(Color::FromArgb(255, 236, 60, 68), area.Inflate(1.0f, 1.0f), 3.0f, 3.0f);
		else if (i == hot && tile.isCovered)
			graphics.DrawRoundedRectangle(white, area.Inflate(0.5f, 0.5f), 3.0f, 1.5f);
	}
	std::wstring hint = wasPlaying ? Tr(L"Click or press 1 to 9 to cut here.") : Tr(L"A click changes the clip. Play to cut.");
	graphics.DrawText(hint, font, Rect(10.0f, bounds.height - (soundButton->visible ? 64.0f : 28.0f), bounds.width - 20.0f, 20.0f), Rendering::Compose(palette.textSecondary, fill), fill, centered);
}

void QuickCut::EditorCameraPanel::OnMouseMove(const MouseEventArgs& e)
{
	int index = TileAt(e.location);
	cursor = index >= 0 && tiles[(size_t)index]->isCovered ? CursorType::Hand : CursorType::Arrow;
	if (index != hot)
		Invalidate();
	hot = index;
}

void QuickCut::EditorCameraPanel::OnMouseLeave()
{
	hot = -1;
	Invalidate();
}

/* When the button goes down and not when it's released, the cut has to be at the right moment. */
bool QuickCut::EditorCameraPanel::OnMouseDown(const MouseEventArgs& e)
{
	int index = TileAt(e.location);
	if (e.button == 1 && index >= 0 && tiles[(size_t)index]->isCovered && onChosen)
		onChosen(index);
	return true;
}

void QuickCut::EditorCameraPanel::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::List;
}

int QuickCut::EditorCameraPanel::GetAccessiblePartCount() const
{
	return (int)tiles.size();
}

void QuickCut::EditorCameraPanel::DescribePart(int part, AccessibleElement& element) const
{
	element.role = AccessibleRole::ListItem;
	element.canClick = true;
	element.isEnabled = tiles[(size_t)part]->isCovered;
	element.name = Tr(L"Camera") + L" " + std::to_wstring(part + 1);
	element.selectState = part == active ? 1 : 0;
	element.bounds = GetTile(part);
}
