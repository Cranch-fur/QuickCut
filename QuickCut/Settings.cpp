#include "Settings.h"

#include <shlobj.h>
#include <commdlg.h>
#include <algorithm>

#include "Core/Typography.h"
#include "Hotkeys.h"
#include "Language.h"
#include "ProjectFile.h"

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")






std::function<void(const std::wstring&, const std::wstring&)> QuickCut::Settings::onProjectsMoved;




/* The functions of Windows only keep letters of every language when the file starts with the mark for UTF-16. */
std::wstring QuickCut::Settings::GetPath()
{
	wchar_t folder[MAX_PATH] = {};
	if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, folder)))
		return L"";

	std::wstring path = std::wstring(folder) + L"\\QuickCut";
	SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
	path += L"\\settings.ini";
	HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file != INVALID_HANDLE_VALUE)
	{
		const wchar_t start[] = L"\xFEFF[QuickCut]\r\n";
		DWORD written = 0;
		WriteFile(file, start, (DWORD)(sizeof(start) - sizeof(wchar_t)), &written, nullptr);
		CloseHandle(file);
	}
	return path;
}

std::wstring QuickCut::Settings::GetText(const wchar_t* key, const std::wstring& fallback)
{
	std::vector<wchar_t> text(16384, L'\0');
	GetPrivateProfileStringW(L"QuickCut", key, fallback.c_str(), text.data(), (DWORD)text.size(), GetPath().c_str());
	return text.data();
}

void QuickCut::Settings::SetText(const wchar_t* key, const std::wstring& value)
{
	WritePrivateProfileStringW(L"QuickCut", key, value.empty() ? nullptr : value.c_str(), GetPath().c_str());
}

int QuickCut::Settings::GetNumber(const wchar_t* key, int fallback)
{
	std::wstring text = GetText(key);
	return text.empty() ? fallback : _wtoi(text.c_str());
}

void QuickCut::Settings::SetNumber(const wchar_t* key, int value)
{
	SetText(key, std::to_wstring(value));
}

QuickCut::SaveMode QuickCut::Settings::GetSaveMode()
{
	return (SaveMode)std::max(0, std::min((int)SaveMode::ByHand, GetNumber(L"SaveMode", 0)));
}

LightWinUI3::ThemeMode QuickCut::Settings::GetTheme()
{
	int number = GetNumber(L"Theme", (int)ThemeMode::Dark);
	return number >= (int)ThemeMode::System && number <= (int)ThemeMode::Black ? (ThemeMode)number : ThemeMode::Dark;
}

void QuickCut::Settings::SetTheme(ThemeMode theme)
{
	SetNumber(L"Theme", (int)theme);
	Theme::SetMode(theme);
}

std::wstring QuickCut::Settings::GetFont()
{
	std::wstring chosen = GetText(L"Font");
	return Typography::IsFamilyInstalled(chosen) ? chosen : Language::GetFontFamily();
}

bool QuickCut::Settings::GetFontSmoothing()
{
	return GetNumber(L"FontSmoothing", 1) != 0;
}

void QuickCut::Settings::SetFontSmoothing(bool smooth)
{
	SetNumber(L"FontSmoothing", smooth ? 1 : 0);
	Typography::SetFontSmoothing(smooth);
}

int QuickCut::Settings::GetBackupMinutes()
{
	return std::max(0, std::min(1440, GetNumber(L"BackupMinutes", 5)));
}




std::wstring QuickCut::Settings::GetDefaultProjectsFolder()
{
	wchar_t documents[MAX_PATH] = {};
	if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, documents)) && FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, documents)))
		return L".\\";
	return std::wstring(documents) + L"\\QuickCut\\";
}

std::wstring QuickCut::Settings::GetProjectsFolder()
{
	for (std::wstring folder : { GetText(L"ProjectsFolder"), GetDefaultProjectsFolder() })
	{
		if (folder.empty())
			continue;
		if (folder.back() != L'\\')
			folder += L'\\';
		SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
		DWORD attributes = GetFileAttributesW(folder.c_str());
		if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
			return folder;
	}
	return GetDefaultProjectsFolder();
}

/* Recordings aren't moved: the projects know them by their old place. */
bool QuickCut::Settings::SetProjectsFolder(const std::wstring& folder, bool isMoving)
{
	std::wstring from = GetProjectsFolder();
	std::wstring to = folder.empty() || folder.back() == L'\\' ? folder : folder + L"\\";
	if (to.empty() || _wcsicmp(from.c_str(), to.c_str()) == 0)
		return true;

	SHCreateDirectoryExW(nullptr, to.c_str(), nullptr);
	std::wstring test = to + L"QuickCut.test";
	HANDLE file = CreateFileW(test.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	CloseHandle(file);

	bool isDone = true;
	std::vector<std::wstring> projects = ProjectFile::GetProjectPaths(from);
	SetText(L"ProjectsFolder", to);
	for (const std::wstring& path : projects)
	{
		if (isMoving)
			isDone = ProjectFile::Move(path, to) && isDone;
	}
	if (onProjectsMoved)
		onProjectsMoved(from, to);
	return isDone;
}




std::vector<std::wstring> QuickCut::Settings::GetOtherProjects()
{
	std::vector<std::wstring> paths;
	std::wstring text = GetText(L"OtherProjects");
	size_t start = 0;
	while (start < text.size())
	{
		size_t end = std::min(text.size(), text.find(L'|', start)); // No path can have this sign.
		if (end > start)
			paths.push_back(text.substr(start, end - start));
		start = end + 1;
	}
	return paths;
}

void QuickCut::Settings::AddOtherProject(const std::wstring& path)
{
	RemoveOtherProject(path);
	std::wstring text = path;
	std::vector<std::wstring> paths = GetOtherProjects();
	for (size_t i = 0; i < paths.size() && i < 30; i++)
		text += L"|" + paths[i];
	SetText(L"OtherProjects", text);
}

void QuickCut::Settings::RemoveOtherProject(const std::wstring& path)
{
	std::wstring text;
	for (const std::wstring& other : GetOtherProjects())
	{
		if (_wcsicmp(other.c_str(), path.c_str()) != 0)
			text += (text.empty() ? L"" : L"|") + other;
	}
	SetText(L"OtherProjects", text);
}




/* Only these are in the file. A file from somebody else can't change anything apart from them. */
static const wchar_t* const portableSettings[] =
{
	L"Theme", L"Font", L"FontSmoothing", L"SaveMode", L"BackupMinutes", L"PreviewCache", L"PreviewCacheSize", L"PreviewFrameRate", L"ProxyMode", L"Export", L"favorites", L"scopes", L"EmptyAreas",
	L"pauseThreshold", L"pauseMilliseconds", L"pauseMargin", L"stutterMilliseconds", L"stutterLongest", L"stutterArea", L"recordFrameRate", L"recordComputerSound",
};
static const wchar_t* const portableSection = L"QuickCut settings";




bool QuickCut::Settings::Export(const std::wstring& path)
{
	HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;

	std::wstring start = L"\xFEFF[" + std::wstring(portableSection) + L"]\r\nVersion=1\r\n";
	DWORD written = 0;
	bool isDone = WriteFile(file, start.c_str(), (DWORD)(start.size() * sizeof(wchar_t)), &written, nullptr) != FALSE;
	CloseHandle(file);

	std::wstring language = Language::IsAutomatic() ? Language::automaticCode : Language::GetCode();
	isDone = WritePrivateProfileStringW(portableSection, L"Language", language.c_str(), path.c_str()) != FALSE && isDone;
	for (const wchar_t* key : portableSettings)
	{
		std::wstring value = GetText(key);
		if (value.empty() == false)
			isDone = WritePrivateProfileStringW(portableSection, key, value.c_str(), path.c_str()) != FALSE && isDone;
	}
	return HotkeySettings::Export(path) && isDone;
}

/* What isn't in the file had its default on the other computer, so it gets it here too. */
bool QuickCut::Settings::Import(const std::wstring& path)
{
	if (GetPrivateProfileIntW(portableSection, L"Version", 0, path.c_str()) < 1)
		return false;

	std::vector<wchar_t> text(16384, L'\0');
	for (const wchar_t* key : portableSettings)
	{
		GetPrivateProfileStringW(portableSection, key, L"", text.data(), (DWORD)text.size(), path.c_str());
		SetText(key, text.data());
	}
	HotkeySettings::Import(path);
	Theme::SetMode(GetTheme());
	Typography::SetFontSmoothing(GetFontSmoothing());

	/* The language sets every text and the font again. */
	GetPrivateProfileStringW(portableSection, L"Language", L"", text.data(), (DWORD)text.size(), path.c_str());
	std::wstring language = text.data();
	bool isKnown = language == Language::automaticCode;
	for (const LanguageInfo& info : Language::GetLanguages())
		isKnown = isKnown || info.code == language;
	if ((isKnown == false || Language::Set(language) == false) && Language::onChanged)
		Language::onChanged();
	return true;
}

std::wstring QuickCut::ChooseSettingsFile(HWND owner, bool isSaving)
{
	std::vector<wchar_t> file(4096, L'\0');
	std::wstring suggested = isSaving ? L"QuickCut.qcsettings" : L"";
	std::copy(suggested.begin(), suggested.end(), file.begin());
	std::wstring filter = Tr(L"QuickCut settings") + std::wstring(1, L'\0') + L"*.qcsettings" + std::wstring(2, L'\0');
	OPENFILENAMEW dialog = {};
	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = owner;
	dialog.lpstrFilter = filter.c_str();
	dialog.lpstrFile = file.data();
	dialog.nMaxFile = (DWORD)file.size();
	dialog.lpstrDefExt = L"qcsettings";
	dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | (isSaving ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
	BOOL isChosen = isSaving ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
	return isChosen != FALSE ? file.data() : L"";
}

std::wstring QuickCut::ChooseFolder(HWND owner, const std::wstring& title, const std::wstring& startFolder)
{
	std::wstring result;
	HRESULT started = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	IFileOpenDialog* dialog = nullptr;
	if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
	{
		DWORD options = 0;
		dialog->GetOptions(&options);
		dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
		dialog->SetTitle(title.c_str());
		IShellItem* start = nullptr;
		if (startFolder.empty() == false && SUCCEEDED(SHCreateItemFromParsingName(startFolder.c_str(), nullptr, IID_PPV_ARGS(&start))))
		{
			dialog->SetFolder(start);
			start->Release();
		}
		IShellItem* item = nullptr;
		if (SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResult(&item)))
		{
			wchar_t* path = nullptr;
			if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
			{
				result = path;
				CoTaskMemFree(path);
			}
			item->Release();
		}
		dialog->Release();
	}
	if (SUCCEEDED(started))
		CoUninitialize();
	return result;
}

bool QuickCut::CopyToClipboard(HWND owner, const std::wstring& text)
{
	if (OpenClipboard(owner) == FALSE)
		return false;

	EmptyClipboard();
	HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
	void* place = memory != nullptr ? GlobalLock(memory) : nullptr;
	bool isCopied = place != nullptr;
	if (isCopied)
	{
		memcpy(place, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
		GlobalUnlock(memory);
		isCopied = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
	}
	if (isCopied == false && memory != nullptr)
		GlobalFree(memory);
	CloseClipboard();
	return isCopied;
}
