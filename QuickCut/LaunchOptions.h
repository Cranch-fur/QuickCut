#pragma once
#include <cstddef>
#include <cwctype>
#include <string>
#include <vector>




/*
	The switches that can be put before a project or a command. They only change this run of the program:
	the saved settings stay as they are. The rest of the command line is left for QuickCutApp::Run.
*/
namespace QuickCut
{
	struct LaunchOptions
	{
		enum class ThemeChoice
		{
			Default,
			System,
			Light,
			Dark,
			Black,
		};

		std::wstring language; // Empty when --language wasn't given.
		ThemeChoice theme = ThemeChoice::Default;
		bool noGpu = false;
		bool maximized = false;
		bool help = false;
		bool version = false;
		bool listLanguages = false;
		std::vector<std::wstring> arguments; // Everything from the first project or command on.
		std::wstring error;                  // Not empty when the switches are wrong.
	};



	inline std::wstring LowerLaunchText(std::wstring text)
	{
		for (wchar_t& character : text)
			character = (wchar_t)std::towlower(character);
		return text;
	}

	/* Returns false when a switch is wrong, with the reason in options.error. Help and version win over everything else. */
	inline bool ParseLaunchOptions(const std::vector<std::wstring>& allArguments, LaunchOptions& options)
	{
		options = LaunchOptions();
		for (const std::wstring& argument : allArguments)
		{
			std::wstring lower = LowerLaunchText(argument);
			if (lower == L"--help" || lower == L"-h" || lower == L"-?" || lower == L"/?")
			{
				options.help = true;
				return true;
			}
			if (lower == L"--version")
			{
				options.version = true;
				return true;
			}
		}

		size_t index = 0;
		while (index < allArguments.size())
		{
			const std::wstring& argument = allArguments[index];
			std::wstring lower = LowerLaunchText(argument);
			if (lower == L"--list-languages")
			{
				options.listLanguages = true;
				index++;
			}
			else if (lower == L"--no-gpu" || lower == L"--no-hwaccel" || lower == L"--software")
			{
				options.noGpu = true;
				index++;
			}
			else if (lower == L"--maximized")
			{
				options.maximized = true;
				index++;
			}
			else if (lower == L"--language")
			{
				if (index + 1 >= allArguments.size() || allArguments[index + 1].empty() || allArguments[index + 1].find_first_of(L"\\/:.") != std::wstring::npos)
				{
					options.error = L"The --language switch needs a language code, for example en, ru, de or auto. Use --list-languages to see all codes.";
					return false;
				}
				options.language = allArguments[index + 1];
				index += 2;
			}
			else if (lower == L"--theme")
			{
				if (index + 1 >= allArguments.size())
				{
					options.error = L"The --theme switch needs light, dark, black or system.";
					return false;
				}
				std::wstring value = LowerLaunchText(allArguments[index + 1]);
				if (value == L"system")
					options.theme = LaunchOptions::ThemeChoice::System;
				else if (value == L"light")
					options.theme = LaunchOptions::ThemeChoice::Light;
				else if (value == L"dark")
					options.theme = LaunchOptions::ThemeChoice::Dark;
				else if (value == L"black")
					options.theme = LaunchOptions::ThemeChoice::Black;
				else
				{
					options.error = L"Unknown theme: " + allArguments[index + 1] + L". Use light, dark, black or system.";
					return false;
				}
				index += 2;
			}
			else
				break;
		}

		options.arguments.assign(allArguments.begin() + (std::ptrdiff_t)index, allArguments.end());
		return true;
	}
}
