#include "Shell.h"

#include "MessageBox.h"
#include "Core/Typography.h"
#include "LoadingOverlay.h"
#include "MediaParts.h"
#include "Settings.h"
#include "SettingsDialog.h"






QuickCut::WindowButton::WindowButton(WindowButtonKind kind) : kind(kind)
{
}

void QuickCut::WindowButton::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	VisualState state = GetCurrentState();
	bool isClose = kind == WindowButtonKind::Close;
	Color surface = GetParentSurfaceColor();
	Color fill = Color::Transparent();
	Color color = palette.textPrimary;
	if (state == VisualState::PointerOver)
		fill = isClose ? Color::FromArgb(255, 196, 43, 28) : palette.subtleFillSecondary;
	else if (state == VisualState::Pressed)
		fill = isClose ? Color::FromArgb(230, 196, 43, 28) : palette.subtleFillTertiary;
	if (isClose && fill != Color::Transparent())
		color = Color::FromArgb(255, 255, 255, 255);

	graphics.FillRectangle(fill, GetLocalBounds());
	color = Rendering::Compose(color, Rendering::Compose(fill, surface));
	Point center(std::floor(bounds.width * 0.5f), std::floor(bounds.height * 0.5f));
	const float half = 5.0f;
	switch (kind)
	{
		case WindowButtonKind::Minimize:
			graphics.DrawLine(color, Point(center.x - half, center.y), Point(center.x + half, center.y), 1.0f);
			break;

		case WindowButtonKind::Maximize:
			if (window != nullptr && window->IsMaximized())
			{
				/* Two windows, one behind the other. */
				graphics.DrawRoundedRectangle(color, Rect(center.x - half, center.y - half + 2.0f, 8.0f, 8.0f), 1.5f, 1.0f);
				graphics.DrawLines(color, { Point(center.x - half + 2.5f, center.y - half), Point(center.x + half - 1.0f, center.y - half), Point(center.x + half, center.y - half + 1.0f), Point(center.x + half, center.y + half - 2.5f) }, 1.0f);
			}
			else
				graphics.DrawRoundedRectangle(color, Rect(center.x - half, center.y - half, half * 2.0f, half * 2.0f), 1.5f, 1.0f);
			break;

		default:
			graphics.DrawLine(color, Point(center.x - half, center.y - half), Point(center.x + half, center.y + half), 1.0f, true);
			graphics.DrawLine(color, Point(center.x - half, center.y + half), Point(center.x + half, center.y - half), 1.0f, true);
			break;
	}

	/* While the close button is held down, a ring around the cross fills up. When it's full the program ends. */
	if (isClose && (isHolding || isHoldFired) && holdProgress > 0.0f)
	{
		const float radius = 11.0f;
		Rect ring(center.x - radius, center.y - radius, radius * 2.0f, radius * 2.0f);
		graphics.DrawArc(Color::FromArgb(90, 255, 255, 255), ring, 0.0f, 360.0f, 1.5f, false);
		graphics.DrawArc(Color::FromArgb(255, 255, 255, 255), ring, -90.0f, 360.0f * std::min(1.0f, holdProgress), 2.0f, true);
	}
}

bool QuickCut::WindowButton::OnMouseDown(const MouseEventArgs& e)
{
	bool isTaken = Control::OnMouseDown(e);
	if (isTaken && e.button == 1 && onHold)
	{
		isHolding = true;
		isHoldFired = false;
		holdStart = Animator::Clock();
		holdProgress = 0.0f;
		Animator::SetWantedRate(this, 60);
		Animator::Subscribe(this, [this]() { OnHoldFrame(); });
	}
	return isTaken;
}

/* Moving the pointer off the button while it's held down cancels the hold, as it cancels a click. */
void QuickCut::WindowButton::OnMouseMove(const MouseEventArgs& e)
{
	if (isHolding && GetLocalBounds().Contains(e.location) == false)
		CancelHold();
}

void QuickCut::WindowButton::OnMouseUp(const MouseEventArgs& e)
{
	bool wasPressed = isPressed;
	bool wasHoldFired = isHoldFired;
	CancelHold();
	isHoldFired = false;
	SetPressed(false);
	if (wasPressed && wasHoldFired == false && e.button == 1 && GetLocalBounds().Contains(e.location))
		OnClick(e);
}

void QuickCut::WindowButton::OnCaptureLost()
{
	Control::OnCaptureLost();
	CancelHold();
	isHoldFired = false;
}

void QuickCut::WindowButton::CancelHold()
{
	bool wasActive = isHolding || holdProgress > 0.0f;
	isHolding = false;
	holdProgress = 0.0f;
	if (Animator::IsSubscribed(this))
		Animator::Unsubscribe(this);
	if (wasActive)
		Invalidate();
}

void QuickCut::WindowButton::OnHoldFrame()
{
	if (isHolding == false || isPressed == false)
	{
		CancelHold();
		return;
	}

	holdProgress = std::min(1.0f, (float)((double)(Animator::Clock() - holdStart) / (1000.0 * holdSeconds)));
	if (holdProgress < 1.0f)
	{
		Invalidate();
		return;
	}

	/* The ring is full. The button stays pressed until it's let go, but that won't click it anymore. */
	isHolding = false;
	isHoldFired = true;
	Animator::Unsubscribe(this);
	std::function<void()> handler = onHold;
	if (handler)
		handler();
}

bool QuickCut::WindowButton::TakesFocusOnMouseDown() const
{
	return false;
}




QuickCut::Shell::Shell(Window* window) : window(window)
{
	showsHover = false;
}

void QuickCut::Shell::Build()
{
	home = Add(std::make_unique<HomePage>());
	editor = Add(std::make_unique<EditorPage>(window));
	gallery = Add(std::make_unique<Gallery>(window));
	for (int i = 0; i < 3; i++)
		windowButtons[i] = Add(std::make_unique<WindowButton>((WindowButtonKind)i));

	windowButtons[0]->onClick = [this]() { window->Minimize(); };
	windowButtons[1]->onClick = [this]() { window->ToggleMaximized(); };
	windowButtons[2]->onClick = [this]() { window->Close(); };

	home->onOpenProject = [this](const std::wstring& path, bool isNew) { OpenProject(path, isNew); };
	home->onOpenGallery = [this]() { ShowGallery(0); };
	editor->onBackToHome = [this]() { ShowHome(); };
	editor->onOpenGallery = [this]() { ShowGallery(0); };
	editor->onNewProject = [this]() { CreateProject(); };
	editor->onFullscreenChanged = [this]() { Layout(); };
	gallery->onBackToHome = [this]() { ShowHome(); };
	editor->onOpenProject = [this](const std::wstring& path)
	{
		std::wstring chosen = path.empty() ? HomePage::ChooseProject(window) : path;
		if (chosen.empty() == false)
			OpenProject(chosen, false);
	};
	Settings::onProjectsMoved = [this](const std::wstring& from, const std::wstring& to)
	{
		editor->OnProjectsMoved(from, to);
		home->Refresh();
	};
	Language::onChanged = [this]() { ApplyLanguage(); };

	Layout();
	home->Build();
	editor->Build();
	gallery->Build();
	ApplyLanguage();
	ShowHome();
	agents = std::make_unique<AgentServer>();
	agents->onCall = [this](const std::string& tool, const JsonValue& arguments) { return RunAgentTool(tool, arguments); };
}

void QuickCut::Shell::ApplyLanguage()
{
	Typography::SetFontFamily(Settings::GetFont());
	Typography::SetFontSmoothing(Settings::GetFontSmoothing());
	flowDirection = Language::IsRightToLeft() ? FlowDirection::RightToLeft : FlowDirection::LeftToRight;
	TextBox::menuTexts = { Tr(L"Undo"), Tr(L"Cut"), Tr(L"Copy"), Tr(L"Paste"), Tr(L"Delete"), Tr(L"Select all") };
	windowButtons[0]->toolTipText = Tr(L"Minimize");
	windowButtons[1]->toolTipText = Tr(L"Maximize");
	windowButtons[2]->toolTipText = Tr(L"Close");
	window->ClosePopup();
	home->ApplyLanguage();
	editor->ApplyLanguage();
	window->Invalidate();
}

/* The editor also gets the title bar, it has its own things there. */
void QuickCut::Shell::Layout()
{
	if (windowButtons[2] == nullptr)
		return;

	Rect page(0.0f, titleBarHeight, bounds.width, std::max(1.0f, bounds.height - titleBarHeight));
	home->SetBounds(page);
	gallery->SetBounds(page);
	editor->SetBounds(GetLocalBounds());

	float buttonWidth = EditorPage::windowButtonsWidth / 3.0f;
	for (int i = 0; i < 3; i++)
	{
		windowButtons[i]->visible = editor->visible == false || editor->IsFullscreen() == false;
		windowButtons[i]->SetBounds(bounds.width - buttonWidth * (3 - i), 0.0f, buttonWidth, titleBarHeight);
	}
}

void QuickCut::Shell::ShowPage(const Control* page)
{
	for (Control* other : { (Control*)home, (Control*)editor, (Control*)gallery })
		other->visible = other == page;

	/* In a project a quick click on the close button leads back to the projects, holding it down ends the program. */
	if (page == editor)
		windowButtons[2]->onHold = [this]()
		{
			SettingsDialog::isQuitting = true;
			window->Close();
		};
	else
		windowButtons[2]->onHold = nullptr;

	Layout();
	window->SetFocusControl(nullptr, false);
	window->SetTitle(page == editor ? editor->GetProjectName() + L" - QuickCut" : L"QuickCut");
	window->Invalidate();
}

void QuickCut::Shell::ShowHome()
{
	if (editor->CloseProject() == false)
		return;
	ShowPage(home);
	home->Refresh();
}

bool QuickCut::Shell::Close()
{
	/* While an export is running the window stays, only its Cancel button ends it. */
	if (editor->IsExportRunning())
	{
		SettingsDialog::isQuitting = false;
		return false;
	}
	if (SettingsDialog::isQuitting)
	{
		SettingsDialog::isQuitting = false;
		return editor->CloseProject();
	}
	if (editor->visible == false)
		return true;

	ShowHome();
	return false;
}

bool QuickCut::Shell::OpenProject(const std::wstring& path, bool isNew)
{
	if (editor->CloseProject() == false)
		return true;
	std::wstring place = path.substr(0, path.find_last_of(L"\\/") + 1);
	if (_wcsicmp(place.c_str(), ProjectFile::GetFolder().c_str()) != 0)
		Settings::AddOtherProject(path);
	HCURSOR previous = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
	bool isOpen = false;
	{
		/* A project with many files can take a while to read: the small sign keeps turning above the window meanwhile. */
		LoadingOverlay loading(window->GetHandle(), Tr(L"Opening the project..."));
		isOpen = editor->OpenProject(path, isNew);
	}
	SetCursor(previous);
	if (isOpen == false)
	{
		ShowHome();
		ShowMessage(window, Tr(L"This project couldn't be opened:") + L"\n" + path, L"QuickCut", MB_OK | MB_ICONWARNING);
		return false;
	}

	ShowPage(editor);
	editor->OfferTour();
	return true;
}

void QuickCut::Shell::CreateProject()
{
	if (editor->CloseProject() == false)
		return;
	home->CreateNewProject();
}

void QuickCut::Shell::ShowGallery(int groupIndex)
{
	if (editor->CloseProject() == false)
		return;
	ShowPage(gallery);
	gallery->SelectGroup(groupIndex);
}

/* The tools for projects as a whole are here, the others belong to the editor. */
QuickCut::AgentAnswer QuickCut::Shell::RunAgentTool(const std::string& tool, const JsonValue& arguments)
{
	if (IsWindowEnabled(window->GetHandle()) == FALSE)
		return AgentAnswer::Problem("QuickCut is showing a message to the user. Ask them to answer it, then try again.");

	if (tool == "list_projects")
	{
		JsonValue list = JsonArray();
		for (const ProjectInfo& project : ProjectFile::GetProjects())
		{
			JsonValue entry;
			entry.Set("name", JsonText(project.name)).Set("path", JsonText(project.path)).Set("changed", JsonText(project.date)).Set("duration", JsonNumber(project.durationSeconds));
			list.Add(entry);
		}
		AgentAnswer answer;
		answer.AddText(WriteJson(list));
		return answer;
	}

	if (tool == "create_project")
	{
		ProjectData project;
		project.name = MediaParts::Utf8ToWide(JsonString(&arguments, "name"));
		if (project.name.empty())
			project.name = ProjectFile::CreateName();
		std::wstring path = ProjectFile::CreatePath(project.name);
		if (ProjectFile::Save(path, project) == false)
			return AgentAnswer::Problem("The project couldn't be written to the folder of the projects.");
		if (OpenProject(path, true) == false || editor->HasProject() == false)
			return AgentAnswer::Problem("The new project couldn't be opened.");
		if (arguments.Find("aspect") == nullptr)
			return editor->RunAgentTool("get_project", JsonObject());

		JsonValue shape;
		shape.Set("aspect", *arguments.Find("aspect"));
		return editor->RunAgentTool("set_project", shape);
	}

	if (tool == "open_project")
	{
		std::wstring wanted = MediaParts::Utf8ToWide(JsonString(&arguments, "project"));
		std::vector<std::wstring> paths;
		for (const ProjectInfo& project : ProjectFile::GetProjects())
		{
			if (_wcsicmp(project.name.c_str(), wanted.c_str()) == 0 || _wcsicmp(project.path.c_str(), wanted.c_str()) == 0)
				paths.push_back(project.path);
		}
		if (paths.empty() && ProjectFile::IsProject(wanted) && GetFileAttributesW(wanted.c_str()) != INVALID_FILE_ATTRIBUTES)
			paths.push_back(wanted);
		if (paths.size() != 1)
			return AgentAnswer::Problem(paths.empty() ? "There's no project with this name. See list_projects." : "Several projects have this name. Give the path of one of them, see list_projects.");
		if (OpenProject(paths.front(), false) == false)
			return AgentAnswer::Problem("The project couldn't be opened.");
		return editor->RunAgentTool("get_project", JsonObject());
	}

	if (editor->visible == false || editor->HasProject() == false)
		return AgentAnswer::Problem("No project is open. Use create_project, or open_project with one of list_projects.");
	return editor->RunAgentTool(tool, arguments);
}

QuickCut::EditorPage* QuickCut::Shell::GetEditor() const
{
	return editor;
}

bool QuickCut::Shell::IsTitleBarAt(Point point)
{
	if (point.y >= titleBarHeight || (editor->visible && editor->IsFullscreen()))
		return false;

	const Control* control = HitTestLocal(point);
	return control == this || control == editor || dynamic_cast<const Label*>(control) != nullptr;
}

void QuickCut::Shell::OnPaint(Graphics& graphics)
{
	surfaceColor = GetPalette().solidBackgroundBase;
	graphics.FillRectangle(surfaceColor, GetLocalBounds());
	PaintProgramName(graphics, Rect(0.0f, 0.0f, 200.0f, titleBarHeight), surfaceColor);
}

void QuickCut::Shell::OnBoundsChanged()
{
	Layout();
}

void QuickCut::WindowButton::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::Button;
	element.canClick = true;
}
