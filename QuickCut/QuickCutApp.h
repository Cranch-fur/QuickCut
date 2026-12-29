#pragma once
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <string>
#include <vector>

#include "Home.h"
#include "Shell.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>


/*
	Entry point of the QuickCut application.
	Without arguments it opens the interactive start screen, command line switches render the start screen or the controls gallery to PNG files.
*/
class QuickCutApp
{
private:
	static inline bool isLanguageChosen = false; // By the command line, so the saved one doesn't count.
	static inline bool isThemeChosen = false;    // The same for the theme of this run.
	static inline LightWinUI3::ThemeMode chosenTheme = LightWinUI3::ThemeMode::Dark;

	static int RunInteractive(bool startInGallery, bool startInEditor = false, const std::vector<std::wstring>& mediaPaths = {}, const std::wstring& projectPath = L"", bool startMaximized = false);
	static int ExportSheets(const std::wstring& folder, const std::vector<std::wstring>& groups);
	static int RenderShot(const std::wstring& themeName, const std::wstring& groupName, const std::wstring& path);
	static int RenderHomeShot(const std::wstring& themeName, const std::wstring& path);
	static int RenderEditorShot(const std::wstring& themeName, const std::wstring& path, const std::vector<std::wstring>& mediaPaths = {});
	static int ProbeFile(const std::wstring& path, const std::wstring& reportPath);
	static int ProbeHardware(const std::wstring& reportPath);
	static int ExportVideoCli(const std::vector<std::wstring>& arguments);
	static bool WriteTextReport(const std::wstring& report, const std::wstring& reportPath);
	static LightWinUI3::ThemeMode ParseTheme(const std::wstring& name);
	static int FindGroup(const std::wstring& name);


public:
	static int Run(const std::vector<std::wstring>& arguments);
};
