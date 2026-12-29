#pragma once
#include <string>

#include <Windows.h>

#include "Core/Window.h"



/*
	A message box drawn by LightWinUI3 instead of the Windows one.
	It takes the flags of MessageBox (MB_OK, MB_YESNO, MB_ICONWARNING and so on) and gives back IDOK, IDYES and the others.
*/
namespace QuickCut
{
	int ShowMessage(LightWinUI3::Window* owner, const std::wstring& text, const std::wstring& title, unsigned int flags = 0);
}
