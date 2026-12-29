#pragma once
#include <memory>

#include "AgentServer.h"
#include "Editor.h"
#include "Gallery.h"
#include "Home.h"






/*
	Everything in the window: the start screen, the project editor and the controls gallery, and the title bar above them.
	The title bar belongs to the program: its name is at the left and the buttons of the window at the right. In between the editor puts its own top bar.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class WindowButtonKind
	{
		Minimize,
		Maximize,
		Close,
	};




	/* One of the three buttons in the corner of the window. The close button can also be held down, see onHold. */
	class WindowButton : public Control
	{
	private:
		WindowButtonKind kind;
		bool isHolding = false;       // The button is held down and the hold is being counted.
		bool isHoldFired = false;     // The hold was completed, so letting go doesn't click the button anymore.
		ULONGLONG holdStart = 0;
		float holdProgress = 0.0f;    // From 0 to 1 while the button is held down.

		void CancelHold();
		void OnHoldFrame();


	public:
		static constexpr float holdSeconds = 0.8f; // How long the button has to be held down for onHold.

		std::function<void()> onHold; // Called once the button was held down that long. Empty when the button can't be held.

		explicit WindowButton(WindowButtonKind kind);

		void OnPaint(Graphics& graphics) override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnCaptureLost() override;
		bool TakesFocusOnMouseDown() const override;

		void Describe(AccessibleElement& element) const override;
	};




	class Shell : public Control
	{
	private:
		static constexpr float titleBarHeight = EditorPage::topBarHeight;

		Window* window = nullptr;
		HomePage* home = nullptr;
		EditorPage* editor = nullptr;
		Gallery* gallery = nullptr;
		WindowButton* windowButtons[3] = {};
		std::unique_ptr<AgentServer> agents; // Nobody can connect before the user has allowed it.

		void Layout();
		void ShowPage(const Control* page);
		void ApplyLanguage();
		AgentAnswer RunAgentTool(const std::string& tool, const JsonValue& arguments);


	public:
		explicit Shell(Window* window);

		void Build();
		void ShowHome();

		/* The window is closed: a project leads back to the start screen, from everywhere else the program ends. */
		bool Close();
		bool OpenProject(const std::wstring& path, bool isNew);
		void CreateProject();
		void ShowGallery(int groupIndex);
		EditorPage* GetEditor() const;

		/* Whether the window is moved by dragging here. */
		bool IsTitleBarAt(Point point);

		void OnPaint(Graphics& graphics) override;
		void OnBoundsChanged() override;
	};
}
