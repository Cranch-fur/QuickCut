#pragma once
#include "Controls/Popup.h"
#include "Core/Window.h"






/* Here the user allows AI agents to use the program, and gets what the AI program needs to know for it. */
namespace QuickCut
{
	using namespace LightWinUI3;

	class AgentDialog : public Popup
	{
	private:
		static constexpr float contentWidth = 520.0f;

		float AddText(const std::wstring& text, float top); // Returns where it ends.


	public:
		AgentDialog();

		static void Open(Window* window);
	};
}
