#include "AgentServer.h"

#include <sddl.h>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

#include "Settings.h"






static constexpr UINT callMessage = WM_APP + 1;
static constexpr size_t longestMessage = 64u * 1024 * 1024;

/* Both threads hold it: when the program ends, the one that waits is gone before the other one gets to it. */
struct PassedCall
{
	std::string text;
	std::string answer;
	HANDLE doneEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

	~PassedCall()
	{
		CloseHandle(doneEvent);
	}
};

/* Two users who are logged in at the same time have their own ones. */
static std::wstring GetPipeName()
{
	DWORD session = 0;
	ProcessIdToSessionId(GetCurrentProcessId(), &session);
	return L"\\\\.\\pipe\\QuickCut.Agent." + std::to_wstring(session);
}

/* Reads or writes, but not for longer than this, and not when the event says stop. Returns how many bytes it were, 0 = it didn't work. */
static DWORD Transfer(HANDLE pipe, bool isWriting, char* bytes, DWORD count, DWORD milliseconds, HANDLE stopEvent)
{
	OVERLAPPED state = {};
	state.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (state.hEvent == nullptr)
		return 0;

	DWORD moved = 0;
	BOOL isDone = isWriting ? WriteFile(pipe, bytes, count, nullptr, &state) : ReadFile(pipe, bytes, count, nullptr, &state);
	if (isDone == FALSE && GetLastError() == ERROR_IO_PENDING)
	{
		HANDLE events[2] = { state.hEvent, stopEvent };
		if (WaitForMultipleObjects(stopEvent != nullptr ? 2 : 1, events, FALSE, milliseconds) != WAIT_OBJECT_0)
			CancelIoEx(pipe, &state);
		isDone = TRUE;
	}
	if (isDone == FALSE || GetOverlappedResult(pipe, &state, &moved, TRUE) == FALSE)
		moved = 0;
	CloseHandle(state.hEvent);
	return moved;
}

static bool WriteLine(HANDLE pipe, std::string text, HANDLE stopEvent)
{
	text += '\n';
	size_t place = 0;
	while (place < text.size())
	{
		DWORD moved = Transfer(pipe, true, text.data() + place, (DWORD)std::min(text.size() - place, (size_t)65536), 30000, stopEvent);
		if (moved == 0)
			return false;
		place += moved;
	}
	return true;
}

static bool ReadLine(HANDLE pipe, std::string& text, DWORD milliseconds, HANDLE stopEvent)
{
	std::vector<char> part(65536);
	text.clear();
	while (text.empty() || text.back() != '\n')
	{
		DWORD moved = Transfer(pipe, false, part.data(), (DWORD)part.size(), milliseconds, stopEvent);
		if (moved == 0 || text.size() + moved > longestMessage)
			return false;
		text.append(part.data(), moved);
	}
	text.pop_back();
	return true;
}




/* Only the user who runs the program gets access, neither other users nor other computers. */
static PSECURITY_DESCRIPTOR CreateAccess()
{
	PSECURITY_DESCRIPTOR access = nullptr;
	HANDLE token = nullptr;
	if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) == FALSE)
		return nullptr;

	BYTE buffer[256] = {};
	DWORD size = 0;
	LPWSTR user = nullptr;
	if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size) && ConvertSidToStringSidW(((TOKEN_USER*)buffer)->User.Sid, &user))
	{
		std::wstring rule = std::wstring(L"D:P(A;;GA;;;") + user + L")";
		ConvertStringSecurityDescriptorToSecurityDescriptorW(rule.c_str(), SDDL_REVISION_1, &access, nullptr);
		LocalFree(user);
	}
	CloseHandle(token);
	return access;
}

QuickCut::AgentServer::AgentServer()
{
	WNDCLASSW kind = {};
	kind.lpfnWndProc = ReceiverProc;
	kind.hInstance = GetModuleHandleW(nullptr);
	kind.lpszClassName = L"QuickCutAgentReceiver";
	RegisterClassW(&kind);
	receiver = CreateWindowExW(0, kind.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, kind.hInstance, nullptr);
	SetWindowLongPtrW(receiver, GWLP_USERDATA, (LONG_PTR)this);
	current = this;
	if (IsAllowed())
		Start();
}

QuickCut::AgentServer::~AgentServer()
{
	Stop();
	current = nullptr;
	DestroyWindow(receiver);
}

bool QuickCut::AgentServer::IsAllowed()
{
	return Settings::GetNumber(L"AgentAccess", 0) == 1;
}

void QuickCut::AgentServer::Allow(bool isAllowed)
{
	Settings::SetNumber(L"AgentAccess", isAllowed ? 1 : 0);
	if (current == nullptr)
		return;

	current->Stop();
	if (isAllowed)
		current->Start();
}

std::wstring QuickCut::AgentServer::GetSetup()
{
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	std::wstring escaped;
	for (wchar_t character : std::wstring(path))
		escaped += character == L'\\' ? L"\\\\" : std::wstring(1, character);
	return L"{\r\n  \"mcpServers\": {\r\n    \"quickcut\": {\r\n      \"command\": \"" + escaped + L"\",\r\n      \"args\": [\"--mcp\"]\r\n    }\r\n  }\r\n}\r\n";
}

void QuickCut::AgentServer::Start()
{
	if (worker.joinable() || receiver == nullptr)
		return;

	stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	worker = std::thread([this]() { Run(); });
}

void QuickCut::AgentServer::Stop()
{
	if (worker.joinable() == false)
		return;

	SetEvent(stopEvent);
	worker.join();
	CloseHandle(stopEvent);
	stopEvent = nullptr;
}

void QuickCut::AgentServer::Run()
{
	PSECURITY_DESCRIPTOR access = CreateAccess();
	if (access == nullptr)
		return;

	SECURITY_ATTRIBUTES attributes = { sizeof(SECURITY_ATTRIBUTES), access, FALSE };
	std::wstring name = GetPipeName();
	while (WaitForSingleObject(stopEvent, 0) != WAIT_OBJECT_0)
	{
		HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0, &attributes);
		if (pipe == INVALID_HANDLE_VALUE)
		{
			/* Another QuickCut is open and has it. */
			WaitForSingleObject(stopEvent, 2000);
			continue;
		}

		OVERLAPPED state = {};
		state.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		BOOL isConnected = ConnectNamedPipe(pipe, &state);
		DWORD problem = isConnected ? ERROR_PIPE_CONNECTED : GetLastError();
		if (problem == ERROR_IO_PENDING)
		{
			HANDLE events[2] = { state.hEvent, stopEvent };
			DWORD moved = 0;
			if (WaitForMultipleObjects(2, events, FALSE, INFINITE) != WAIT_OBJECT_0)
				CancelIoEx(pipe, &state);
			if (GetOverlappedResult(pipe, &state, &moved, TRUE))
				problem = ERROR_PIPE_CONNECTED;
		}
		if (problem == ERROR_PIPE_CONNECTED)
			Serve(pipe);
		CloseHandle(state.hEvent);
		CloseHandle(pipe);
	}
	LocalFree(access);
}

/* One call, then the other side is on its own again. */
void QuickCut::AgentServer::Serve(HANDLE pipe)
{
	std::shared_ptr<PassedCall> call = std::make_shared<PassedCall>();
	if (ReadLine(pipe, call->text, 10000, stopEvent) == false)
		return;

	/* It's posted and not sent, because Windows doesn't let some functions be used while a message is being sent. */
	std::shared_ptr<PassedCall>* passed = new std::shared_ptr<PassedCall>(call);
	if (PostMessageW(receiver, callMessage, 0, (LPARAM)passed) == FALSE)
	{
		delete passed;
		return;
	}
	HANDLE events[2] = { call->doneEvent, stopEvent };
	if (WaitForMultipleObjects(2, events, FALSE, INFINITE) != WAIT_OBJECT_0 || WriteLine(pipe, call->answer, stopEvent) == false)
		return;

	/* The other side closes the pipe when it has everything. */
	char rest = 0;
	Transfer(pipe, false, &rest, 1, 10000, stopEvent);
	DisconnectNamedPipe(pipe);
}

LRESULT CALLBACK QuickCut::AgentServer::ReceiverProc(HWND handle, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message != callMessage)
		return DefWindowProcW(handle, message, wParam, lParam);

	AgentServer* server = (AgentServer*)GetWindowLongPtrW(handle, GWLP_USERDATA);
	std::unique_ptr<std::shared_ptr<PassedCall>> passed((std::shared_ptr<PassedCall>*)lParam);
	PassedCall* call = passed->get();
	static bool isBusy = false;
	JsonValue request;
	const JsonValue* arguments = JsonReader(call->text).Parse(request) ? request.Find("arguments") : nullptr;
	const AgentTool* tool = FindAgentTool(JsonString(&request, "tool"));
	if (arguments == nullptr || tool == nullptr || server == nullptr || server->onCall == nullptr)
		call->answer = AgentAnswer::Problem("QuickCut doesn't know this tool. Was the program updated? Then restart the AI program.").ToText();
	else if (isBusy)
		call->answer = AgentAnswer::Problem("QuickCut is still busy with the call before.").ToText();
	else
	{
		isBusy = true;
		std::string problem = CheckAgentArguments(*tool, *arguments);
		call->answer = (problem.empty() ? server->onCall(tool->name, *arguments) : AgentAnswer::Problem(problem)).ToText();
		isBusy = false;
	}
	SetEvent(call->doneEvent);
	return 0;
}




/* A program the agent has started ends together with it. The editor shouldn't, and it mustn't write into the agent's streams. */
static bool StartEditor()
{
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	std::wstring command = std::wstring(L"\"") + path + L"\"";
	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process = {};
	BOOL isStarted = CreateProcessW(path, command.data(), nullptr, nullptr, FALSE, CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &startup, &process);
	if (isStarted == FALSE)
		isStarted = CreateProcessW(path, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process);
	if (isStarted == FALSE)
		return false;

	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	return true;
}

static HANDLE OpenPipe(bool canStart)
{
	std::wstring name = GetPipeName();
	bool isStarted = false;
	for (ULONGLONG begin = GetTickCount64(); GetTickCount64() - begin < 25000; Sleep(100))
	{
		HANDLE pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
		if (pipe != INVALID_HANDLE_VALUE)
			return pipe;

		/* Between two calls there's no pipe for a moment, so a program that's open is given some time. */
		if (GetLastError() == ERROR_PIPE_BUSY)
			WaitNamedPipeW(name.c_str(), 2000);
		else if (GetTickCount64() - begin > 1500 && isStarted == false)
		{
			if (canStart == false || StartEditor() == false)
				break;
			isStarted = true;
		}
	}
	return INVALID_HANDLE_VALUE;
}

static QuickCut::AgentAnswer PassCall(const std::string& tool, const QuickCut::JsonValue& arguments)
{
	using namespace QuickCut;
	if (AgentServer::IsAllowed() == false)
		return AgentAnswer::Problem("The user hasn't allowed AI agents to use QuickCut yet. Ask them to open QuickCut, choose Menu > AI agents and allow the access.");

	HANDLE pipe = OpenPipe(tool != "get_task" && tool != "cancel_task");
	if (pipe == INVALID_HANDLE_VALUE)
		return AgentAnswer::Problem("QuickCut couldn't be reached. Ask the user to start it.");

	JsonValue request;
	request.Set("tool", JsonText(tool)).Set("arguments", arguments);
	std::string text;
	AgentAnswer answer;
	bool isDone = WriteLine(pipe, WriteJson(request), nullptr) && ReadLine(pipe, text, 600000, nullptr) && AgentAnswer::FromText(text, answer);
	CloseHandle(pipe);
	return isDone ? answer : AgentAnswer::Problem("QuickCut didn't answer. Was it closed?");
}

int QuickCut::RunAgentBridge()
{
	HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
	HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
	if (input == nullptr || input == INVALID_HANDLE_VALUE || output == nullptr || output == INVALID_HANDLE_VALUE)
		return 1;

	std::mutex lock;
	std::condition_variable signal;
	std::deque<std::string> calls;
	std::set<std::string> canceled; // Requests that nobody waits for any more.
	std::atomic<bool> isEnding{ false };
	auto write = [&](std::string text)
	{
		if (text.empty())
			return;

		std::lock_guard<std::mutex> guard(lock);
		text += '\n';
		size_t place = 0;
		DWORD moved = 0;
		while (place < text.size() && WriteFile(output, text.data() + place, (DWORD)(text.size() - place), &moved, nullptr) && moved > 0)
			place += moved;
	};
	auto isCanceled = [&](const std::string& id)
	{
		std::lock_guard<std::mutex> guard(lock);
		return isEnding || canceled.count(id) > 0;
	};

	AgentProtocol protocol;
	protocol.onCanceled = [&](const std::string& id)
	{
		std::lock_guard<std::mutex> guard(lock);
		canceled.insert(id);
	};
	protocol.onCall = [&](const std::string& tool, const JsonValue& arguments, const std::string& id)
	{
		if (isCanceled(id))
			return AgentAnswer();

		/* Waiting for a task happens here, so the editor is free for others meanwhile. */
		double wait = tool == "get_task" ? JsonNumber(&arguments, "wait", 20.0) : 0.0;
		ULONGLONG begin = GetTickCount64();
		AgentAnswer answer = PassCall(tool, arguments);
		while (answer.isRunning && isCanceled(id) == false && GetTickCount64() - begin < wait * 1000.0)
		{
			Sleep(400);
			answer = PassCall(tool, arguments);
		}
		return answer;
	};

	std::thread worker([&]()
	{
		while (true)
		{
			std::string line;
			{
				std::unique_lock<std::mutex> guard(lock);
				signal.wait(guard, [&]() { return isEnding || calls.empty() == false; });
				if (isEnding)
					return;
				line = std::move(calls.front());
				calls.pop_front();
			}
			JsonValue message;
			JsonReader(line).Parse(message);
			std::string answer = protocol.Answer(line);
			if (isCanceled(WriteJson(*message.Find("id"))) == false)
				write(answer);
		}
	});

	std::string text;
	std::vector<char> part(65536);
	DWORD count = 0;
	while (ReadFile(input, part.data(), (DWORD)part.size(), &count, nullptr) && count > 0 && text.size() < longestMessage)
	{
		text.append(part.data(), count);
		size_t end = 0;
		while ((end = text.find('\n')) != std::string::npos)
		{
			std::string line = text.substr(0, end);
			text.erase(0, end + 1);
			if (line.empty() == false && line.back() == '\r')
				line.pop_back();
			if (line.empty())
				continue;
			if (AgentProtocol::IsCall(line))
			{
				std::lock_guard<std::mutex> guard(lock);
				calls.push_back(line);
				signal.notify_one();
			}
			else
				write(protocol.Answer(line));
		}
	}

	{
		std::lock_guard<std::mutex> guard(lock);
		isEnding = true;
		signal.notify_one();
	}
	worker.join();
	return 0;
}
