#pragma once
#include "Controls/Popup.h"
#include "Controls/Text.h"
#include "Core/Window.h"
#include "Updates.h"






/* The settings of the program on three tabs: how it looks, the folder of the projects and how they're saved, and what makes it fast. */
namespace LightWinUI3
{
	class Button;
	class ComboBox;
	class TabControl;
}

namespace QuickCut
{
	using namespace LightWinUI3;

	/* A piece of the program in a font that isn't used yet. */
	class FontPreview : public Control
	{
	private:
		std::wstring family; // Empty = the default font.


	public:
		void SetFamily(const std::wstring& newFamily);

		void OnPaint(Graphics& graphics) override;

		void Describe(AccessibleElement& element) const override;
	};




	class SettingsDialog : public Popup
	{
	private:
		float contentWidth = 800.0f; // The explanations fit into one line in most languages. Less in a narrow window.

		Label* folderLabel = nullptr;
		Label* versionLabel = nullptr;
		Button* updateButton = nullptr;
		UpdateCheck updates;
		TabControl* tabs = nullptr;
		Control* page = nullptr; // The one that's being filled.
		float nextY = 0.0f;
		static inline int openPage = 0; // It comes back with the same one.

		static constexpr float pageLeft = 12.0f;
		static constexpr float boxWidth = 240.0f;

		void StartPage(int index);
		void AddLabels(const std::wstring& name, const std::wstring& hint, float& height);
		void BuildGeneral();
		void BuildProjects();
		void BuildSpeed();
		void ShowFonts(Button* button, FontPreview* preview);
		void ExportSettings();
		void ImportSettings();
		ComboBox* AddChoice(const std::wstring& name, const std::wstring& hint, const std::vector<std::wstring>& options, int selected);
		void ChangeFolder();
		void ShowUpdateState();
		void OnUpdateClicked();


	public:
		explicit SettingsDialog(float windowWidth);
		~SettingsDialog() override;

		static inline bool isQuitting = false; // The program is meant to end, so closing the editor doesn't lead back to the start screen.

		static void Open(Window* window);
	};
}
