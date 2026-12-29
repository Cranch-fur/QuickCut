#pragma once
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>






/*
	The languages of the program. English is the language of the source code: every text on the screen goes through Tr with its English version,
	and the current language looks up its translation. A text without a translation stays English, so an unfinished language is still usable.

	The built-in languages are the text files in "Languages", they're a part of the program. Russian is in LanguageRussian.cpp, because its list is the source of the others.
	More languages and corrections are files of the same kind in the Languages folder next to QuickCut.exe, for example sv.txt:

		// Lines like this one are ignored.
		"language" = "Svenska"
		"Export" = "Exportera"

	QuickCut.exe --language-template sv.txt writes such a file with every text in it, ready to be filled in.
*/
namespace QuickCut
{
	struct LanguageInfo
	{
		std::wstring code; // "en", "ru" or the name of the language's file.
		std::wstring name; // The way the language calls itself, with its English name when it has other letters.
	};




	class Language
	{
	private:
		static std::mutex mutex; // The export runs on a thread of its own and has messages too.
		static std::map<std::wstring, std::wstring> translations;
		static std::wstring currentCode;
		static bool isAutomatic;

		static std::wstring GetSettingsPath(bool createFolder);
		static std::wstring GetLanguagesFolder();
		static std::wstring ReadTextFile(const std::wstring& path);
		static bool WriteTextFile(const std::wstring& path, const std::wstring& text);
		static bool ReadQuoted(const std::wstring& line, size_t& position, std::wstring& text);
		static std::wstring Quote(const std::wstring& text);
		static std::map<std::wstring, std::wstring> ParseTranslations(const std::wstring& text);
		static std::map<std::wstring, std::wstring> ReadBuiltIn(const std::wstring& code);


	public:
		static constexpr const wchar_t* automaticCode = L"auto"; // The language of Windows, as long as nobody has chosen another one.
		static std::function<void()> onChanged; // Every text on the screen has to be set again.


		static std::vector<LanguageInfo> GetLanguages();
		static std::wstring GetCode(); // Never the automatic one, but the language it stands for.
		static bool IsAutomatic();
		static std::wstring GetSystemCode(); // The first language of Windows the program knows, otherwise English.
		static bool IsRightToLeft();
		static std::wstring GetFontFamily(); // Empty = the font of the system has all letters of the language.
		static bool Set(const std::wstring& code, bool isSaved = true);
		static void LoadSaved();

		static std::wstring Translate(const wchar_t* englishText);
		static bool WriteTemplate(const std::wstring& path);
	};




	/* One text in English and in another language. */
	struct Translation
	{
		const wchar_t* english;
		const wchar_t* translated;
	};

	const std::vector<Translation>& GetRussianTranslations();

	/* The text in the current language. */
	std::wstring Tr(const wchar_t* englishText);
}
