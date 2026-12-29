#include "Templates.h"
#include "MessageBox.h"

#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <map>

#include "Controls/Buttons.h"
#include "Controls/Ranges.h"
#include "Controls/Selection.h"
#include "Controls/Text.h"
#include "Controls/TextInputs.h"
#include "Core/Window.h"
#include "Home.h"
#include "Language.h"






std::wstring QuickCut::GetTemplatesFolder()
{
	return ProjectFile::GetFolder() + L"Templates\\";
}

std::vector<QuickCut::ProjectInfo> QuickCut::GetTemplates()
{
	std::vector<ProjectInfo> templates;
	WIN32_FIND_DATAW found = {};
	HANDLE search = FindFirstFileW((GetTemplatesFolder() + L"*").c_str(), &found);
	if (search == INVALID_HANDLE_VALUE)
		return templates;

	do
	{
		std::wstring name = found.cFileName;
		if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || name == L"." || name == L"..")
			continue;
		for (const std::wstring& path : ProjectFile::GetProjectPaths(GetTemplatesFolder() + name + L"\\"))
		{
			ProjectInfo info;
			if (ProjectFile::ReadInfo(path, info))
				templates.push_back(info);
		}
	}
	while (FindNextFileW(search, &found));
	FindClose(search);
	std::sort(templates.begin(), templates.end(), [](const ProjectInfo& a, const ProjectInfo& b) { return a.changed > b.changed; });
	return templates;
}

std::vector<QuickCut::TemplateClip> QuickCut::GetTemplateClips(const Scene& scene)
{
	std::vector<TemplateClip> clips;
	for (const EditorTimelineClip& clip : scene.clips)
	{
		if (clip.HasPicture() && clip.asset != nullptr && clip.asset->nestedTimeline == 0)
			clips.push_back({ clip.id, clip.name, clip.startSeconds, clip.durationSeconds });
	}
	for (const TimelineItem& item : scene.items)
	{
		if (item.kind == TimelineItemKind::Clip && item.asset != nullptr && item.asset->nestedTimeline == 0)
			clips.push_back({ item.id, item.text, item.startSeconds, item.durationSeconds });
	}
	std::stable_sort(clips.begin(), clips.end(), [](const TemplateClip& a, const TemplateClip& b) { return a.startSeconds < b.startSeconds - 0.001; });
	return clips;
}

std::vector<QuickCut::TemplateClip> QuickCut::GetPlaceholders(const Scene& scene)
{
	std::vector<TemplateClip> clips = GetTemplateClips(scene);
	clips.erase(std::remove_if(clips.begin(), clips.end(), [&scene](const TemplateClip& clip)
	{
		int index = scene.FindClip(clip.id);
		return (index >= 0 ? scene.clips[(size_t)index].settings : scene.FindItem(clip.id)->settings).isPlaceholder == false;
	}), clips.end());
	return clips;
}

bool QuickCut::SaveTemplate(ProjectData project, const std::wstring& name, const std::vector<int>& places, const MediaDecodedFrame& picture, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress)
{
	wchar_t folder[MAX_PATH] = {};
	GetTempPathW(MAX_PATH, folder);
	std::wstring base = std::wstring(folder) + L"QuickCut template " + std::to_wstring(GetTickCount64()) + L"\\";
	CreateDirectoryW(base.c_str(), nullptr);
	std::vector<std::wstring> pictures;
	bool isDone = true;
	auto makePlace = [&](std::shared_ptr<MediaAsset>& asset, ClipSettings& settings, double seconds)
	{
		MediaDecodedFrame frame;
		std::wstring path = base + L"Place " + std::to_wstring(pictures.size() + 1) + L".jpg";
		std::shared_ptr<MediaAsset> still = std::make_shared<MediaAsset>();
		if (DecodeMediaFrame(asset->info.path, asset->info, asset->info.mediaType == MediaType::Image ? 0.0 : seconds, 1920, 1080, frame) == false || SaveMediaFrameToJpeg(frame, path) == false)
		{
			isDone = false;
			return;
		}
		pictures.push_back(path);
		if (ImportMediaAsset(path, *still) == false)
		{
			isDone = false;
			return;
		}
		asset = still;
		settings.isPlaceholder = true;
		settings.isStabilized = false;
		settings.isTracked = false;
		settings.motion = nullptr;
		settings.smoothMotion = nullptr;
		settings.track = nullptr;
		settings.beats = nullptr;
	};
	int number = 0;
	for (const TemplateClip& place : GetTemplateClips(project.scene))
	{
		if (isCanceled || isDone == false)
			break;
		if (std::find(places.begin(), places.end(), place.id) == places.end())
			continue;

		std::wstring shown = Tr(L"Place") + L" " + std::to_wstring(++number);
		int index = project.scene.FindClip(place.id);
		if (index >= 0)
		{
			EditorTimelineClip& clip = project.scene.clips[(size_t)index];
			makePlace(clip.asset, clip.settings, clip.sourceStart + clip.sourceSeconds * 0.5);
			clip.name = shown;
			clip.sourceStart = 0.0;
			clip.sourceSeconds = clip.durationSeconds;
			clip.cameras = nullptr;
			clip.camera = 0;
			continue;
		}
		TimelineItem& item = *project.scene.FindItem(place.id);
		makePlace(item.asset, item.settings, item.sourceStart + item.durationSeconds * item.settings.speed * 0.5);
		item.text = shown;
		item.sourceStart = 0.0;
	}

	/* Only what's still needed comes along. */
	std::vector<std::shared_ptr<MediaAsset>> kept;
	for (const std::shared_ptr<MediaAsset>& asset : project.media)
	{
		bool isUsed = std::any_of(project.scene.clips.begin(), project.scene.clips.end(), [&asset](const EditorTimelineClip& clip) { return clip.asset == asset; });
		isUsed = isUsed || std::any_of(project.scene.items.begin(), project.scene.items.end(), [&asset](const TimelineItem& item) { return item.asset == asset; });
		if (isUsed)
			kept.push_back(asset);
	}
	project.media = kept;
	project.name = name;
	project.playheadSeconds = 0.0;
	project.cover = ProjectCover();
	std::wstring target = GetTemplatesFolder();
	SHCreateDirectoryExW(nullptr, target.c_str(), nullptr);
	std::wstring path = isDone && isCanceled == false ? ProjectFile::Pack(project, target, isCanceled, onProgress) : L"";
	if (path.empty() == false && picture.width > 0)
		ProjectFile::SavePicture(path, picture);
	for (const std::wstring& still : pictures)
		DeleteFileW(still.c_str());
	RemoveDirectoryW(base.c_str());
	return path.empty() == false;
}

bool QuickCut::DeleteTemplate(const std::wstring& path)
{
	/* The whole folder of the template, and nothing that isn't one. */
	std::wstring folder = path.substr(0, path.find_last_of(L"\\/"));
	std::wstring parent = GetTemplatesFolder();
	if (folder.size() <= parent.size() || _wcsnicmp(folder.c_str(), parent.c_str(), parent.size()) != 0)
		return false;

	std::vector<wchar_t> list(folder.begin(), folder.end());
	list.insert(list.end(), 2, L'\0');
	SHFILEOPSTRUCTW operation = {};
	operation.wFunc = FO_DELETE;
	operation.pFrom = list.data();
	operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
	return SHFileOperationW(&operation) == 0;
}

int QuickCut::FillPlaceholders(ProjectData& project, const std::vector<std::shared_ptr<MediaAsset>>& assets)
{
	std::vector<TemplateClip> places = GetPlaceholders(project.scene);
	Scene before = project.scene;
	size_t used = 0;
	for (const std::shared_ptr<MediaAsset>& asset : assets)
	{
		project.media.push_back(asset);
		if (asset->info.mediaType == MediaType::Audio || used >= places.size())
			continue;

		int id = places[used++].id;
		int index = project.scene.FindClip(id);
		if (index >= 0)
			PutAsset(project.scene.clips[(size_t)index], asset);
		else
			PutAsset(*project.scene.FindItem(id), asset);
	}

	/* A shorter video pulls everything behind it along, texts and stickers stay at their clips. */
	project.scene.CloseGaps();
	LinkSettings links;
	links.hasOverlays = true;
	MoveLinkedItems(before, project.scene, links);
	return (int)(places.size() - used);
}

std::wstring QuickCut::CreateFromTemplate(const std::wstring& path, const std::vector<std::wstring>& files)
{
	ProjectData project;
	if (ProjectFile::Load(path, project) == false)
		return L"";

	project.name = ProjectFile::CreateName();
	std::vector<std::shared_ptr<MediaAsset>> assets;
	for (const std::wstring& file : files)
	{
		std::shared_ptr<MediaAsset> asset = std::make_shared<MediaAsset>();
		if (ImportMediaAsset(file, *asset))
			assets.push_back(asset);
	}
	FillPlaceholders(project, assets);

	/* The template can be deleted later without harming the project, so it gets files of its own. */
	std::wstring from = path.substr(0, path.find_last_of(L"\\/") + 1);
	std::wstring target = ProjectFile::CreatePath(project.name);
	std::wstring name = target.substr(target.find_last_of(L"\\/") + 1);
	std::wstring to = ProjectFile::GetFolder() + L"Media\\" + name.substr(0, name.find_last_of(L'.')) + L"\\";
	std::map<std::wstring, std::shared_ptr<MediaAsset>> copies;
	bool isDone = true;
	auto copy = [&](std::shared_ptr<MediaAsset>& asset)
	{
		if (asset == nullptr || _wcsnicmp(asset->info.path.c_str(), from.c_str(), from.size()) != 0)
			return;

		std::shared_ptr<MediaAsset>& copied = copies[asset->info.path];
		if (copied == nullptr)
		{
			SHCreateDirectoryExW(nullptr, to.c_str(), nullptr);
			std::wstring place = to + asset->info.path.substr(asset->info.path.find_last_of(L"\\/") + 1);
			isDone = CopyFileW(asset->info.path.c_str(), place.c_str(), FALSE) != FALSE && isDone;
			copied = std::make_shared<MediaAsset>(*asset);
			copied->info.path = place;
		}
		asset = copied;
	};
	auto copyScene = [&](Scene& scene)
	{
		for (EditorTimelineClip& clip : scene.clips)
			copy(clip.asset);
		for (TimelineItem& item : scene.items)
			copy(item.asset);
	};
	copyScene(project.scene);
	for (ProjectTimeline& timeline : project.otherTimelines)
		copyScene(timeline.scene);
	for (std::shared_ptr<MediaAsset>& asset : project.media)
		copy(asset);
	return isDone && ProjectFile::Save(target, project) ? target : L"";
}




QuickCut::SaveTemplateDialog::SaveTemplateDialog(const std::wstring& name, const std::vector<TemplateClip>& clips) : clips(clips)
{
	cornerRadius = 8.0f;
	padding = 24.0f;
	float left = ContentLeft();
	float y = ContentTop();
	Label* title = Add(std::make_unique<Label>(Tr(L"Save as a template"), TextStyle::Subtitle, TextLevel::Primary));
	title->SetBounds(left, y, contentWidth, 32.0f);
	y += 46.0f;
	nameBox = Add(std::make_unique<TextBox>(name));
	nameBox->placeholder = Tr(L"Name of the template");
	nameBox->maxLength = 80;
	nameBox->SetBounds(left, y, contentWidth, 32.0f);
	y += 44.0f;
	Label* hint = Add(std::make_unique<Label>(Tr(L"Tick the clips that get other videos every time. Everything else is saved with the template: the intro, texts, music and effects."), TextStyle::Caption, TextLevel::Secondary));
	hint->wrap = true;
	hint->verticalAlignment = VerticalAlignment::Top;
	hint->SetBounds(left, y, contentWidth, 34.0f);
	y += 40.0f;

	list = Add(std::make_unique<ListBox>());
	list->checkBoxes = true;
	std::vector<std::wstring> rows;
	for (const TemplateClip& clip : clips)
	{
		wchar_t seconds[32] = {};
		swprintf(seconds, 32, L"%.1f", clip.durationSeconds);
		rows.push_back(clip.name + L"   " + seconds + Tr(L" s"));
	}
	list->SetItems(rows);
	for (int i = 0; i < (int)rows.size(); i++)
		list->SetItemChecked(i, true);
	list->SetBounds(left, y, contentWidth, 200.0f);
	y += 216.0f;

	saveButton = Add(std::make_unique<Button>(Tr(L"Save")));
	saveButton->style = ButtonStyle::Accent;
	saveButton->SetBounds(left + contentWidth - 268.0f, y, 130.0f, 32.0f);
	saveButton->SetEnabled(name.empty() == false);
	saveButton->onClick = [this]()
	{
		std::vector<int> places;
		for (int i = 0; i < (int)this->clips.size(); i++)
		{
			if (list->IsItemChecked(i))
				places.push_back(this->clips[(size_t)i].id);
		}
		std::function<void(const std::wstring&, const std::vector<int>&)> accepted = onAccepted;
		std::wstring chosen = nameBox->GetText();
		if (window != nullptr)
			window->ClosePopup(this);
		if (accepted)
			accepted(chosen, places);
	};
	nameBox->onTextChanged = [this]() { saveButton->SetEnabled(nameBox->GetText().find_first_not_of(L" ") != std::wstring::npos); };
	Button* cancel = Add(std::make_unique<Button>(Tr(L"Cancel")));
	cancel->SetBounds(left + contentWidth - 130.0f, y, 130.0f, 32.0f);
	cancel->onClick = [this]()
	{
		if (window != nullptr)
			window->ClosePopup(this);
	};
	SetBounds(0.0f, 0.0f, left * 2.0f + contentWidth, y + 32.0f + ContentTop());
}




QuickCut::ChooseTemplateDialog::ChooseTemplateDialog()
{
	cornerRadius = 8.0f;
	padding = 24.0f;
	float left = ContentLeft();
	float y = ContentTop();
	Label* title = Add(std::make_unique<Label>(Tr(L"New project from a template"), TextStyle::Subtitle, TextLevel::Primary));
	title->SetBounds(left, y, contentWidth, 32.0f);
	y += 42.0f;
	view = Add(std::make_unique<Control>());
	view->SetBounds(left, y, contentWidth, viewHeight);
	scrollBar = Add(std::make_unique<ScrollBar>());
	scrollBar->SetOrientation(Orientation::Vertical);
	scrollBar->SetAlwaysWide(true);
	scrollBar->SetBounds(left + contentWidth + 2.0f, y, 16.0f, viewHeight);
	scrollBar->onValueChanged = [this]() { SetScroll((float)scrollBar->GetValue()); };
	y += viewHeight + 16.0f;

	deleteButton = Add(std::make_unique<Button>(Tr(L"Delete")));
	deleteButton->SetBounds(left, y, 110.0f, 32.0f);
	deleteButton->onClick = [this]()
	{
		if (selected < 0)
			return;

		const ProjectInfo chosen = templates[(size_t)selected];
		std::wstring text = Tr(L"Move this template to the recycle bin?") + L"\n\n" + chosen.name;
		if (ShowMessage(window, text, Tr(L"Delete the template"), MB_YESNO | MB_ICONQUESTION) != IDYES)
			return;
		DeleteTemplate(chosen.path);
		Refresh();
	};
	useButton = Add(std::make_unique<Button>(Tr(L"Choose videos...")));
	useButton->style = ButtonStyle::Accent;
	useButton->SetBounds(left + contentWidth - 298.0f, y, 170.0f, 32.0f);
	useButton->onClick = [this]() { Use(); };
	Button* cancel = Add(std::make_unique<Button>(Tr(L"Cancel")));
	cancel->SetBounds(left + contentWidth - 120.0f, y, 120.0f, 32.0f);
	cancel->onClick = [this]()
	{
		if (window != nullptr)
			window->ClosePopup(this);
	};
	SetBounds(0.0f, 0.0f, left * 2.0f + contentWidth, y + 32.0f + ContentTop());
	Refresh();
}

void QuickCut::ChooseTemplateDialog::Refresh()
{
	view->children.clear();
	cards.clear();
	templates = GetTemplates();
	scroll = 0.0f;
	for (int i = 0; i < (int)templates.size(); i++)
	{
		ProjectCard* card = view->Add(std::make_unique<ProjectCard>(templates[(size_t)i]));
		card->onClick = [this, i]() { Select(i); };
		card->onActivate = [this, i]()
		{
			Select(i);
			Use();
		};
		cards.push_back(card);
	}
	if (templates.empty())
	{
		Label* empty = view->Add(std::make_unique<Label>(Tr(L"There are no templates yet. Open a project and choose File, then Save as a template."), TextStyle::Body, TextLevel::Secondary));
		empty->horizontalAlignment = HorizontalAlignment::Center;
		empty->SetBounds(0.0f, viewHeight * 0.5f - 20.0f, contentWidth, 40.0f);
		empty->wrap = true;
	}
	Select(templates.empty() ? -1 : 0);
	Arrange();
}

void QuickCut::ChooseTemplateDialog::Arrange()
{
	const int columns = 3;
	const float gap = 4.0f;
	float width = (contentWidth - gap * (columns - 1)) / columns;
	float height = std::round((width - ProjectCard::tilePadding * 2.0f) * 9.0f / 16.0f) + ProjectCard::tilePadding + ProjectCard::captionHeight;
	for (int i = 0; i < (int)cards.size(); i++)
		cards[(size_t)i]->SetBounds((i % columns) * (width + gap), (i / columns) * (height + 8.0f) - scroll, width, height);
	contentHeight = ((int)cards.size() + columns - 1) / columns * (height + 8.0f);
	scrollBar->visible = contentHeight > viewHeight + 1.0f;
	scrollBar->SetState(0, (int)std::ceil(contentHeight), (int)viewHeight, (int)std::lround(scroll));
	Invalidate();
}

void QuickCut::ChooseTemplateDialog::SetScroll(float value)
{
	value = std::max(0.0f, std::min(std::max(0.0f, contentHeight - viewHeight), value));
	if (std::fabs(value - scroll) < 0.5f)
		return;

	scroll = value;
	Arrange();
}

bool QuickCut::ChooseTemplateDialog::OnMouseWheel(const MouseEventArgs& e)
{
	SetScroll(scroll - (e.wheelDelta > 0 ? 80.0f : -80.0f));
	return true;
}

void QuickCut::ChooseTemplateDialog::Select(int index)
{
	selected = index;
	for (int i = 0; i < (int)cards.size(); i++)
		cards[(size_t)i]->SetSelected(i == index);
	useButton->SetEnabled(index >= 0);
	deleteButton->SetEnabled(index >= 0);
}

void QuickCut::ChooseTemplateDialog::Use()
{
	if (selected < 0)
		return;

	std::function<void(const std::wstring&)> chosen = onChosen;
	std::wstring path = templates[(size_t)selected].path;
	if (window != nullptr)
		window->ClosePopup(this);
	if (chosen)
		chosen(path);
}




void QuickCut::OpenInMiddle(Window* window, std::unique_ptr<Popup> dialog)
{
	if (window == nullptr)
		return;

	Size client = window->GetLogicalSize();
	Point place(std::max(0.0f, std::round((client.width - dialog->Width()) * 0.5f)), std::max(0.0f, std::round((client.height - dialog->Height()) * 0.5f)));
	window->OpenPopup(std::move(dialog), place);
}
