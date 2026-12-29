#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "Controls/Popup.h"
#include "ProjectFile.h"

namespace LightWinUI3
{
	class Button;
	class ListBox;
	class ScrollBar;
	class TextBox;
}






/*
	Projects to begin others with: the intro, titles, music and all settings stay, chosen clips are only places for new videos.
	A template is a folder with a project and its files in "Templates" beside the projects. A clip that will be exchanged is saved as a single picture.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	class ProjectCard;

	/* A clip that can become a place for another video. */
	struct TemplateClip
	{
		int id = 0;
		std::wstring name;
		double startSeconds = 0.0;
		double durationSeconds = 0.0;
	};

	std::wstring GetTemplatesFolder();
	std::vector<ProjectInfo> GetTemplates();

	/* Videos and pictures in the order they're seen. */
	std::vector<TemplateClip> GetTemplateClips(const Scene& scene);
	std::vector<TemplateClip> GetPlaceholders(const Scene& scene);

	bool SaveTemplate(ProjectData project, const std::wstring& name, const std::vector<int>& places, const MediaDecodedFrame& picture, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress);
	bool DeleteTemplate(const std::wstring& path); // Into the recycle bin.

	/* One file after the other into the places that are left. What's too much only comes into the media list. Returns how many places are still free. */
	int FillPlaceholders(ProjectData& project, const std::vector<std::shared_ptr<MediaAsset>>& assets);

	/* A new project of a template, with copies of the template's files. Returns its path, or nothing when it didn't work. */
	std::wstring CreateFromTemplate(const std::wstring& path, const std::vector<std::wstring>& files);




	class SaveTemplateDialog : public Popup
	{
	private:
		static constexpr float contentWidth = 440.0f;

		std::vector<TemplateClip> clips;
		TextBox* nameBox = nullptr;
		ListBox* list = nullptr;
		Button* saveButton = nullptr;


	public:
		std::function<void(const std::wstring&, const std::vector<int>&)> onAccepted;


		SaveTemplateDialog(const std::wstring& name, const std::vector<TemplateClip>& clips);
	};




	class ChooseTemplateDialog : public Popup
	{
	private:
		static constexpr float contentWidth = 640.0f;
		static constexpr float viewHeight = 330.0f;

		std::vector<ProjectInfo> templates;
		std::vector<ProjectCard*> cards;
		Control* view = nullptr;
		ScrollBar* scrollBar = nullptr;
		Button* useButton = nullptr;
		Button* deleteButton = nullptr;
		int selected = -1;
		float scroll = 0.0f;
		float contentHeight = 0.0f;

		void Refresh();
		void Arrange();
		void SetScroll(float value);
		void Select(int index);
		void Use();


	public:
		std::function<void(const std::wstring&)> onChosen; // The path of the template.


		ChooseTemplateDialog();

		bool OnMouseWheel(const MouseEventArgs& e) override;
	};




	/* In the middle of the window. */
	void OpenInMiddle(Window* window, std::unique_ptr<Popup> dialog);
}
