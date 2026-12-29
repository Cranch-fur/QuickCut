#pragma once
#include <string>
#include <vector>

#include "Core/Graphics.h"






/*
	When the program breaks down, a report about it is written into the application data: what happened, where, and what was done just before.
	Nothing is sent anywhere. The next start tells the user about it.
*/
namespace QuickCut
{
	class CrashReport
	{
	private:
		static LONG WINAPI OnException(EXCEPTION_POINTERS* exception);
		static void OnTerminate();
		static void Write(EXCEPTION_POINTERS* exception, const wchar_t* reason);


	public:
		static void Install();

		/* The last few of them are in the report, so they shouldn't say anything private. */
		static void NoteAction(const std::wstring& action);

		static std::wstring GetFolder(); // With a separator at the end.

		/* The reports since the last time this was asked. */
		static std::vector<std::wstring> TakeNewReports();
	};
}
