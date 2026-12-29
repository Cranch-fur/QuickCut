#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Core/Graphics.h"
#include "Core/Theme.h"






/* What the user has chosen for the whole program. It's in "settings.ini" next to the language in the application data. */
namespace QuickCut
{
	using namespace LightWinUI3;

	/* When the project is written to its file. */
	enum class SaveMode
	{
		EveryChange,
		EveryMinute,
		EveryFiveMinutes,
		ByHand,
	};




	class Settings
	{
	private:
		static std::wstring GetPath();


	public:
		static std::function<void(const std::wstring&, const std::wstring&)> onProjectsMoved; // The old and the new folder.


		static std::wstring GetText(const wchar_t* key, const std::wstring& fallback = L"");
		static void SetText(const wchar_t* key, const std::wstring& value);
		static int GetNumber(const wchar_t* key, int fallback);
		static void SetNumber(const wchar_t* key, int value);

		static SaveMode GetSaveMode();
		static ThemeMode GetTheme(); // Dark until another one is chosen.
		static void SetTheme(ThemeMode theme);
		static std::wstring GetFont(); // The font of the program. The one of the language when none was chosen or it isn't installed anymore, empty = what the library takes.
		static bool GetFontSmoothing(); // Anti-aliased text; off draws text without smoothing regardless of the Windows settings.
		static void SetFontSmoothing(bool smooth);
		static int GetBackupMinutes(); // Between two earlier versions, 0 = none are kept.

		/* With a separator at the end. The one in the documents is used while the chosen one is out of reach, like a drive that isn't plugged in. */
		static std::wstring GetDefaultProjectsFolder();
		static std::wstring GetProjectsFolder();
		static bool SetProjectsFolder(const std::wstring& folder, bool isMoving);

		/* Projects that were opened from somewhere else, for the start screen. */
		static std::vector<std::wstring> GetOtherProjects();
		static void AddOtherProject(const std::wstring& path);
		static void RemoveOtherProject(const std::wstring& path);

		/*
			All settings and the keyboard shortcuts in one file. Folders, what's known about the graphics card and the access for AI agents belong to this computer and stay here.
			Import returns false when the file isn't one of these.
		*/
		static bool Export(const std::wstring& path);
		static bool Import(const std::wstring& path);
	};




	/* The dialog of Windows, nothing when it was canceled. */
	std::wstring ChooseSettingsFile(HWND owner, bool isSaving);
	std::wstring ChooseFolder(HWND owner, const std::wstring& title, const std::wstring& startFolder = L"");
	bool CopyToClipboard(HWND owner, const std::wstring& text);
}
