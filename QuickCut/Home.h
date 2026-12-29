#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Controls/Buttons.h"
#include "Controls/ColorPicker.h"
#include "Controls/Containers.h"
#include "Controls/Menus.h"
#include "Controls/Ranges.h"
#include "Controls/Text.h"
#include "Controls/TextInputs.h"
#include "Core/Window.h"
#include "Language.h"
#include "ProjectFile.h"


/*
	Start screen of QuickCut: a large Create project banner on top, a Projects heading with search, view and delete
	buttons on the right and a responsive grid (or list) of the saved projects with their pictures below.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class HomeIcon
	{
		Search,
		Grid,
		List,
		Trash,
		Gallery,
		Language,
		Open,
		Settings,
	};



	/* Small borderless icon button used by the Projects toolbar. */
	class HomeIconButton : public Control
	{
	private:
		HomeIcon icon = HomeIcon::Search;
		bool isChecked = false;

		void PaintIcon(Graphics& graphics, Color color);


	public:
		explicit HomeIconButton(HomeIcon icon);

		void SetChecked(bool value);
		bool IsChecked() const;

		void OnPaint(Graphics& graphics) override;
		bool OnKeyDown(const KeyEventArgs& e) override;
		bool OnKeyUp(const KeyEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
	};



	/* The large accent banner at the top of the start screen, the main Create project action. */
	class CreateProjectBanner : public Control
	{
	private:
		void PaintPlus(Graphics& graphics, Point center, float size, Color color);


	public:
		CreateProjectBanner();

		void OnPaint(Graphics& graphics) override;
		bool OnKeyDown(const KeyEventArgs& e) override;
		bool OnKeyUp(const KeyEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
	};



	/* One project tile: a picture from the video, its name, date and duration, in grid or list mode. */
	class ProjectCard : public Control
	{
	private:
		ProjectInfo project;
		bool isSelected = false;
		bool isListMode = false;
		bool isNameVisible = true; // Not while the box for a new name lies there.

		void PaintThumbnail(Graphics& graphics, const Rect& bounds, float radius);
		void PaintGrid(Graphics& graphics);
		void PaintList(Graphics& graphics);


	public:
		static constexpr float tilePadding = 6.0f;    // Between the frame of a tile and its picture.
		static constexpr float captionHeight = 54.0f; // Name, date and duration below the picture.

		int projectIndex = -1;
		std::function<void()> onActivate;
		std::function<void()> onSelected;


		explicit ProjectCard(const ProjectInfo& project);

		void SetSelected(bool value);
		bool IsSelected() const;
		void SetListMode(bool value);
		bool IsListMode() const;
		const ProjectInfo& GetProject() const;
		Rect GetNameBounds() const;
		void SetNameVisible(bool value);

		void OnPaint(Graphics& graphics) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnDoubleClick(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		bool OnKeyDown(const KeyEventArgs& e) override;
		void OnFocusChanged(bool focused) override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};



	class EditorProjectTitle;



	class HomePage : public Control
	{
	private:
		std::vector<ProjectInfo> projects;
		std::vector<ProjectCard*> cards;
		ScrollBar* scrollBar = nullptr;
		Control* projectView = nullptr; // The part below the heading that scrolls, it cuts off the tiles at its edges.
		CreateProjectBanner* banner = nullptr;
		Button* templateButton = nullptr;
		Label* headingLabel = nullptr;
		Label* emptyLabel = nullptr;
		TextBox* searchBox = nullptr;
		HomeIconButton* gridButton = nullptr;
		HomeIconButton* listButton = nullptr;
		HomeIconButton* deleteButton = nullptr;
		HomeIconButton* galleryButton = nullptr;
		HomeIconButton* languageButton = nullptr;
		HomeIconButton* openButton = nullptr;
		HomeIconButton* settingsButton = nullptr;
		EditorProjectTitle* renameBox = nullptr; // Lies on the name that's being changed.
		std::wstring searchText;
		int selectedProject = -1;
		bool isListMode = false;
		bool isBuilt = false;
		bool isSyncingScroll = false;
		float scrollY = 0.0f;
		float contentHeight = 0.0f;

		bool MatchesSearch(const ProjectInfo& project) const;
		std::vector<int> GetVisibleProjects() const;
		void AddProjectCard(const ProjectInfo& project);
		void ApplyFilterAndLayout();
		void UpdateScrollBar();
		void SetScroll(float value);
		void SelectProject(int index);
		void SetListMode(bool value);
		void CreateProject();
		void ChooseTemplate();
		void UseTemplate(const std::wstring& path);
		void DeleteSelected();
		void DuplicateSelected();
		void StartRenaming();
		void ShowProjectMenu(Point point);
		void SelectPath(const std::wstring& path);
		void ShowLanguageMenu();
		void UpdateTexts();


	public:
		std::function<void(const std::wstring& path, bool isNew)> onOpenProject;
		std::function<void()> onOpenGallery;


		HomePage();

		void Build();
		void RefreshLayout();
		void ApplyLanguage();

		/* Reads the projects from the disk again. */
		void Refresh();
		int GetProjectCount() const;
		void CreateNewProject();
		static std::wstring ChooseProject(const Window* window); // Asks for a file from anywhere.

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
		bool OnMouseWheel(const MouseEventArgs& e) override;
		bool OnChildKeyDown(const KeyEventArgs& e) override;
	};
}
