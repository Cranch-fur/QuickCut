#include "AgentDialog.h"

#include "AgentServer.h"
#include "Controls/Buttons.h"
#include "Controls/Selection.h"
#include "Controls/Text.h"
#include "Core/Typography.h"
#include "Language.h"
#include "Settings.h"
#include "Templates.h"






QuickCut::AgentDialog::AgentDialog()
{
	cornerRadius = 8.0f;
	padding = 20.0f;
	float left = ContentLeft();
	float top = ContentTop();
	Label* title = Add(std::make_unique<Label>(Tr(L"AI agents"), TextStyle::Subtitle, TextLevel::Primary));
	title->SetBounds(left, top, contentWidth, 32.0f);
	top = AddText(Tr(L"Programs like Claude or Cursor can edit the open project, look at your media files and export videos. You see every change and can undo it."), top + 44.0f);
	top = AddText(Tr(L"What an agent looks at goes to the maker of the AI program, for example pictures of your videos and file names. QuickCut itself sends nothing."), top + 8.0f);

	Label* name = Add(std::make_unique<Label>(Tr(L"Access to QuickCut"), TextStyle::Body, TextLevel::Primary));
	name->SetBounds(left, top + 22.0f, contentWidth - 224.0f, 20.0f);
	ComboBox* access = Add(std::make_unique<ComboBox>());
	access->SetItems({ Tr(L"Not allowed"), Tr(L"Allowed") });
	access->SetSelectedIndex(AgentServer::IsAllowed() ? 1 : 0, false);
	access->SetBounds(left + contentWidth - 208.0f, top + 16.0f, 208.0f, 32.0f);
	top = AddText(Tr(L"Copy the setup, paste it into the MCP settings of the AI program and start that program again."), top + 64.0f);

	/* The setup is only of use once they're allowed. */
	Button* setup = Add(std::make_unique<Button>(Tr(L"Copy the setup")));
	setup->SetBounds(left, top + 20.0f, 208.0f, 32.0f);
	setup->SetEnabled(AgentServer::IsAllowed());
	setup->onClick = [this, setup]()
	{
		setup->text = CopyToClipboard(window != nullptr ? window->GetHandle() : nullptr, AgentServer::GetSetup()) ? Tr(L"Copied") : Tr(L"That didn't work");
		setup->Invalidate();
	};
	access->onSelectedIndexChanged = [access, setup]()
	{
		bool isAllowed = access->GetSelectedIndex() == 1;
		AgentServer::Allow(isAllowed);
		setup->SetEnabled(isAllowed);
	};
	Button* done = Add(std::make_unique<Button>(Tr(L"Done")));
	done->SetBounds(left + contentWidth - 120.0f, top + 20.0f, 120.0f, 32.0f);
	done->style = ButtonStyle::Accent;
	done->onClick = [this]()
	{
		if (window != nullptr)
			window->ClosePopup(this);
	};
	SetBounds(0.0f, 0.0f, left * 2.0f + contentWidth, top + 52.0f + ContentTop());
}

float QuickCut::AgentDialog::AddText(const std::wstring& text, float top)
{
	float height = std::ceil(Graphics::MeasureWrappedText(text, Typography::GetFont(TextStyle::Body), contentWidth).height) + 2.0f;
	Label* label = Add(std::make_unique<Label>(text, TextStyle::Body, TextLevel::Secondary));
	label->wrap = true;
	label->verticalAlignment = VerticalAlignment::Top;
	label->SetBounds(ContentLeft(), top, contentWidth, height);
	return top + height;
}

void QuickCut::AgentDialog::Open(Window* window)
{
	if (window != nullptr)
		OpenInMiddle(window, std::make_unique<AgentDialog>());
}
