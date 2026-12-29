#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <atomic>
#include <functional>
#include <string>
#include <thread>

#include "AgentProtocol.h"






/*
	The connection between the open editor and the program an AI agent has started, a pipe that only the same user of this computer can open.
	Nothing listens before the user has allowed it in the settings.
*/
namespace QuickCut
{
	class AgentServer
	{
	private:
		static inline AgentServer* current = nullptr;

		HWND receiver = nullptr;  // Brings the calls into the thread of the window.
		HANDLE stopEvent = nullptr;
		std::thread worker;

		static LRESULT CALLBACK ReceiverProc(HWND handle, UINT message, WPARAM wParam, LPARAM lParam);
		void Run();
		void Serve(HANDLE pipe);
		void Start();
		void Stop();


	public:
		/* In the thread of the window. */
		std::function<AgentAnswer(const std::string&, const JsonValue&)> onCall;


		AgentServer();
		~AgentServer();
		AgentServer(const AgentServer&) = delete;
		AgentServer& operator=(const AgentServer&) = delete;

		static bool IsAllowed();
		static void Allow(bool isAllowed); // Kept in the settings.

		/* What has to be written into the settings of the AI program. */
		static std::wstring GetSetup();
	};




	/* "QuickCut.exe --mcp": passes the calls of an agent on to the editor, which is started when it's needed. Ends when the agent does. */
	int RunAgentBridge();
}
