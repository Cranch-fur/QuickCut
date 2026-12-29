#pragma once
#include <string>




/*
	A small moving sign that the program is busy, shown over a window of the program.
	It lives in a thread of its own, so it keeps moving while the window itself is blocked, e.g. while a project is being read.
*/
namespace QuickCut
{
	class LoadingOverlay
	{
	private:
		struct Impl;
		Impl* impl = nullptr;


	public:
		/* ownerWindow is the HWND the sign is shown over, text is already translated. */
		LoadingOverlay(void* ownerWindow, const std::wstring& text);
		~LoadingOverlay();

		LoadingOverlay(const LoadingOverlay&) = delete;
		LoadingOverlay& operator=(const LoadingOverlay&) = delete;

		/* Takes the sign away. Happens by itself when it goes out of scope. */
		void Stop();
	};
}
