#include "Language.h"

#include <algorithm>
#include <sstream>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <objidl.h>
#include <shlobj.h>
#include <gdiplus.h>






std::mutex QuickCut::Language::mutex;
std::map<std::wstring, std::wstring> QuickCut::Language::translations;
std::wstring QuickCut::Language::currentCode = L"en";
bool QuickCut::Language::isAutomatic = false;
std::function<void()> QuickCut::Language::onChanged;




/* A built-in language. The font is only given when the usual one of Windows doesn't have its letters. */
struct BuiltInLanguage
{
	const wchar_t* code;
	const wchar_t* name;
	WORD systemLanguage;
	std::vector<const wchar_t*> fonts;
};

static const std::vector<BuiltInLanguage>& GetBuiltInLanguages()
{
	static const std::vector<BuiltInLanguage> languages =
	{
		{ L"en", L"English", LANG_ENGLISH, {} },
		{ L"ar", L"\u0627\u0644\u0639\u0631\u0628\u064A\u0629 (Arabic)", LANG_ARABIC, { L"Segoe UI", L"Tahoma" } },
		{ L"bn", L"\u09AC\u09BE\u0982\u09B2\u09BE (Bengali)", LANG_BENGALI, { L"Nirmala UI", L"Noto Sans Bengali", L"Vrinda" } },
		{ L"de", L"Deutsch", LANG_GERMAN, {} },
		{ L"es", L"Espa\u00F1ol", LANG_SPANISH, {} },
		{ L"fr", L"Fran\u00E7ais", LANG_FRENCH, {} },
		{ L"hi", L"\u0939\u093F\u0928\u094D\u0926\u0940 (Hindi)", LANG_HINDI, { L"Nirmala UI", L"Noto Sans Devanagari", L"Mangal" } },
		{ L"id", L"Bahasa Indonesia", LANG_INDONESIAN, {} },
		{ L"it", L"Italiano", LANG_ITALIAN, {} },
		{ L"ja", L"\u65E5\u672C\u8A9E (Japanese)", LANG_JAPANESE, { L"Yu Gothic UI", L"Meiryo UI", L"Noto Sans CJK JP", L"MS UI Gothic" } },
		{ L"ko", L"\uD55C\uAD6D\uC5B4 (Korean)", LANG_KOREAN, { L"Malgun Gothic", L"Noto Sans CJK KR", L"Gulim" } },
		{ L"pl", L"Polski", LANG_POLISH, {} },
		{ L"pt", L"Portugu\u00EAs (Brasil)", LANG_PORTUGUESE, {} },
		{ L"ru", L"\u0420\u0443\u0441\u0441\u043A\u0438\u0439", LANG_RUSSIAN, {} },
		{ L"tr", L"T\u00FCrk\u00E7e", LANG_TURKISH, {} },
		{ L"ur", L"\u0627\u0631\u062F\u0648 (Urdu)", LANG_URDU, { L"Segoe UI", L"Tahoma" } },
		{ L"vi", L"Ti\u1EBFng Vi\u1EC7t", LANG_VIETNAMESE, {} },
		{ L"zh", L"\u7B80\u4F53\u4E2D\u6587 (Chinese)", LANG_CHINESE, { L"Microsoft YaHei UI", L"Microsoft YaHei", L"Noto Sans CJK SC", L"SimSun" } },
	};
	return languages;
}




std::wstring QuickCut::Tr(const wchar_t* englishText)
{
	return Language::Translate(englishText);
}




std::wstring QuickCut::Language::GetSettingsPath(bool createFolder)
{
	wchar_t folder[MAX_PATH] = {};
	if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, folder)))
		return L"";

	std::wstring path = std::wstring(folder) + L"\\QuickCut";
	if (createFolder)
		CreateDirectoryW(path.c_str(), nullptr);

	return path + L"\\language.txt";
}

std::wstring QuickCut::Language::GetLanguagesFolder()
{
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	std::wstring folder = path;
	return folder.substr(0, folder.find_last_of(L"\\/") + 1) + L"Languages\\";
}

/* Reads a UTF-8 file, an empty text means there isn't one. */
std::wstring QuickCut::Language::ReadTextFile(const std::wstring& path)
{
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return L"";

	std::string bytes;
	char buffer[4096] = {};
	DWORD readCount = 0;
	while (ReadFile(file, buffer, sizeof(buffer), &readCount, nullptr) && readCount > 0)
		bytes.append(buffer, readCount);
	CloseHandle(file);

	if (bytes.compare(0, 3, "\xEF\xBB\xBF") == 0)
		bytes.erase(0, 3);
	if (bytes.empty())
		return L"";

	int length = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
	std::wstring text((size_t)length, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), text.data(), length);
	return text;
}

bool QuickCut::Language::WriteTextFile(const std::wstring& path, const std::wstring& text)
{
	int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
	std::string bytes((size_t)length, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), bytes.data(), length, nullptr, nullptr);

	HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;

	DWORD writtenCount = 0;
	bool isWritten = WriteFile(file, bytes.data(), (DWORD)bytes.size(), &writtenCount, nullptr) && writtenCount == bytes.size();
	CloseHandle(file);
	return isWritten;
}

/* Reads the next text in quotation marks and moves the position behind it. */
bool QuickCut::Language::ReadQuoted(const std::wstring& line, size_t& position, std::wstring& text)
{
	text.clear();
	position = line.find(L'"', position);
	if (position == std::wstring::npos)
		return false;

	for (position++; position < line.size(); position++)
	{
		wchar_t character = line[position];
		if (character == L'"')
		{
			position++;
			return true;
		}

		if (character == L'\\' && position + 1 < line.size())
		{
			position++;
			character = line[position] == L'n' ? L'\n' : line[position];
		}
		text.push_back(character);
	}

	return false;
}

std::wstring QuickCut::Language::Quote(const std::wstring& text)
{
	std::wstring quoted = L"\"";
	for (wchar_t character : text)
	{
		if (character == L'\n')
		{
			quoted += L"\\n";
			continue;
		}

		if (character == L'"' || character == L'\\')
			quoted.push_back(L'\\');
		quoted.push_back(character);
	}

	return quoted + L"\"";
}

std::map<std::wstring, std::wstring> QuickCut::Language::ParseTranslations(const std::wstring& text)
{
	std::map<std::wstring, std::wstring> parsed;
	std::wistringstream lines(text);
	std::wstring line;
	while (std::getline(lines, line))
	{
		size_t first = line.find_first_not_of(L" \t\r");
		if (first == std::wstring::npos || line[first] != L'"')
			continue;

		size_t position = first;
		std::wstring english;
		std::wstring translated;
		if (ReadQuoted(line, position, english) && ReadQuoted(line, position, translated) && translated.empty() == false)
			parsed[english] = translated;
	}

	return parsed;
}




/* The built-in languages, then those in the Languages folder. */
std::vector<QuickCut::LanguageInfo> QuickCut::Language::GetLanguages()
{
	std::vector<LanguageInfo> languages;
	for (const BuiltInLanguage& language : GetBuiltInLanguages())
		languages.push_back({ language.code, language.name });

	WIN32_FIND_DATAW found = {};
	HANDLE search = FindFirstFileW((GetLanguagesFolder() + L"*.txt").c_str(), &found);
	if (search == INVALID_HANDLE_VALUE)
		return languages;

	do
	{
		std::wstring code = found.cFileName;
		code = code.substr(0, code.find_last_of(L'.'));
		if (std::any_of(languages.begin(), languages.end(), [&code](const LanguageInfo& language) { return language.code == code; }))
			continue;

		std::map<std::wstring, std::wstring> texts = ParseTranslations(ReadTextFile(GetLanguagesFolder() + found.cFileName));
		if (texts.empty())
			continue;

		auto name = texts.find(L"language");
		languages.push_back({ code, name != texts.end() ? name->second : code });
	}
	while (FindNextFileW(search, &found));
	FindClose(search);

	return languages;
}

std::wstring QuickCut::Language::GetCode()
{
	std::lock_guard<std::mutex> lock(mutex);
	return currentCode;
}

bool QuickCut::Language::IsAutomatic()
{
	std::lock_guard<std::mutex> lock(mutex);
	return isAutomatic;
}

std::wstring QuickCut::Language::GetSystemCode()
{
	/* Names like "de-DE" in the order the user has given them, each with a zero at its end. */
	std::vector<std::wstring> names;
	ULONG count = 0;
	ULONG length = 0;
	if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &length) && length > 0)
	{
		std::vector<wchar_t> buffer(length);
		if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &length))
		{
			for (const wchar_t* name = buffer.data(); *name != 0; name += wcslen(name) + 1)
				names.push_back(name);
		}
	}

	std::vector<LanguageInfo> languages = GetLanguages();
	for (const std::wstring& name : names)
	{
		std::wstring code = name.substr(0, name.find(L'-'));
		for (const std::wstring& wanted : { name, code })
		{
			for (const LanguageInfo& language : languages)
			{
				if (_wcsicmp(language.code.c_str(), wanted.c_str()) == 0)
					return language.code;
			}
		}
	}

	WORD system = PRIMARYLANGID(GetUserDefaultUILanguage());
	for (const BuiltInLanguage& language : GetBuiltInLanguages())
	{
		if (language.systemLanguage == system)
			return language.code;
	}
	return L"en";
}

bool QuickCut::Language::IsRightToLeft()
{
	std::wstring code = GetCode();
	return code == L"ar" || code == L"ur" || code == L"fa" || code == L"he";
}

std::wstring QuickCut::Language::GetFontFamily()
{
	std::wstring code = GetCode();
	for (const BuiltInLanguage& language : GetBuiltInLanguages())
	{
		if (language.code != code)
			continue;
		for (const wchar_t* font : language.fonts)
		{
			if (Gdiplus::FontFamily(font).IsAvailable())
				return font;
		}
	}
	return L"";
}

/* The files are in the program itself, see QuickCut.rc. */
std::map<std::wstring, std::wstring> QuickCut::Language::ReadBuiltIn(const std::wstring& code)
{
	std::map<std::wstring, std::wstring> texts;
	if (code == L"ru")
	{
		for (const Translation& translation : GetRussianTranslations())
			texts[translation.english] = translation.translated;
		return texts;
	}

	HMODULE program = GetModuleHandleW(nullptr);
	HRSRC place = FindResourceW(program, (L"LANGUAGE_" + code).c_str(), RT_RCDATA);
	HGLOBAL data = place != nullptr ? LoadResource(program, place) : nullptr;
	const char* bytes = data != nullptr ? (const char*)LockResource(data) : nullptr;
	int size = place != nullptr ? (int)SizeofResource(program, place) : 0;
	if (bytes == nullptr || size <= 0)
		return texts;

	std::wstring text((size_t)MultiByteToWideChar(CP_UTF8, 0, bytes, size, nullptr, 0), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, bytes, size, text.data(), (int)text.size());
	return ParseTranslations(text);
}

/* A file in the Languages folder can also correct the texts of a built-in language. */
bool QuickCut::Language::Set(const std::wstring& wanted, bool isSaved)
{
	std::wstring code = wanted == automaticCode ? GetSystemCode() : wanted;
	std::map<std::wstring, std::wstring> loaded = ReadBuiltIn(code);
	std::map<std::wstring, std::wstring> fromFile = ParseTranslations(ReadTextFile(GetLanguagesFolder() + code + L".txt"));
	for (const auto& text : fromFile)
		loaded[text.first] = text.second;

	if (loaded.empty() && code != L"en")
		return false;

	{
		std::lock_guard<std::mutex> lock(mutex);
		translations = std::move(loaded);
		currentCode = code;
		isAutomatic = wanted == automaticCode;
	}

	if (isSaved)
		WriteTextFile(GetSettingsPath(true), wanted);

	if (onChanged)
		onChanged();

	return true;
}

/* The language chosen the last time, the one of Windows at the first start. */
void QuickCut::Language::LoadSaved()
{
	std::wstring code = ReadTextFile(GetSettingsPath(false));
	size_t end = code.find_last_not_of(L" \t\r\n");
	code = end == std::wstring::npos ? L"" : code.substr(0, end + 1);
	if (code.empty() || code.find_first_of(L"\\/:.") != std::wstring::npos || Set(code, false) == false)
		Set(automaticCode, false);
}




std::wstring QuickCut::Language::Translate(const wchar_t* englishText)
{
	std::lock_guard<std::mutex> lock(mutex);
	auto found = translations.find(englishText);
	return found != translations.end() ? found->second : std::wstring(englishText);
}

/* Every text of the program with an empty translation. The Russian list has all of them, so it's the source of the template. */
bool QuickCut::Language::WriteTemplate(const std::wstring& path)
{
	std::vector<std::wstring> texts;
	for (const Translation& translation : GetRussianTranslations())
		texts.push_back(translation.english);
	std::sort(texts.begin(), texts.end());

	std::wstring content = L"// Write the translation between the second pair of quotation marks. Texts left empty stay English.\r\n// Save the file as UTF-8 in the Languages folder next to QuickCut.exe. Its name is the code of the language, for example sv.txt.\r\n\"language\" = \"\"\r\n\r\n";
	for (const std::wstring& text : texts)
		content += Quote(text) + L" = \"\"\r\n";

	return WriteTextFile(path, content);
}
