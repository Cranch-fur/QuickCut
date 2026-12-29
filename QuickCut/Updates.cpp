#include "Updates.h"

#include <algorithm>
#include <cwchar>

#include "Core/Graphics.h"

#include <shellapi.h>

#include "Downloads.h"
#include "Json.h"
#include "Settings.h"






namespace QuickCut
{
	static std::wstring FromUtf8(const std::string& bytes)
	{
		std::wstring text((size_t)MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), text.data(), (int)text.size());
		return text;
	}

	static bool FindRelease(UpdateInfo& update, bool& hasAnswer)
	{
		std::string text;
		hasAnswer = DownloadText(std::wstring(L"https://api.github.com/repos/") + updateRepository + L"/releases/latest", text, 1 << 20);
		if (hasAnswer == false || ParseRelease(text, update) == false || CompareVersions(programVersion, update.version) >= 0)
			return false;

		/* The installer only ever comes from the place it was published at. */
		std::wstring place = std::wstring(L"https://github.com/") + updateRepository + L"/releases/download/";
		return _wcsnicmp(update.address.c_str(), place.c_str(), place.size()) == 0;
	}
}




int QuickCut::CompareVersions(const std::wstring& first, const std::wstring& second)
{
	const wchar_t* a = first.c_str();
	const wchar_t* b = second.c_str();
	while (*a == L'v' || *a == L'V' || *a == L' ')
		a++;
	while (*b == L'v' || *b == L'V' || *b == L' ')
		b++;
	for (int i = 0; i < 4; i++)
	{
		wchar_t* end = nullptr;
		long left = std::wcstol(a, &end, 10);
		a = *end == L'.' ? end + 1 : end;
		long right = std::wcstol(b, &end, 10);
		b = *end == L'.' ? end + 1 : end;
		if (left != right)
			return left < right ? -1 : 1;
	}
	return 0;
}

bool QuickCut::ParseRelease(const std::string& text, UpdateInfo& update)
{
	JsonValue root;
	JsonReader reader(text);
	if (reader.Parse(root) == false)
		return false;

	update = UpdateInfo();
	update.version = FromUtf8(JsonString(&root, "tag_name"));
	update.notes = FromUtf8(JsonString(&root, "body"));
	if (update.version.empty() == false && (update.version[0] == L'v' || update.version[0] == L'V'))
		update.version.erase(0, 1);

	const std::string ending = "Setup.exe";
	const JsonValue* files = root.Find("assets");
	for (size_t i = 0; files != nullptr && i < files->array.size(); i++)
	{
		const JsonValue& file = files->array[i];
		std::string name = JsonString(&file, "name");
		std::string digest = JsonString(&file, "digest");
		if (name.size() < ending.size() || name.compare(name.size() - ending.size(), ending.size(), ending) != 0 || digest.compare(0, 7, "sha256:") != 0)
			continue;

		update.address = FromUtf8(JsonString(&file, "browser_download_url"));
		update.checksum = digest.substr(7);
		std::transform(update.checksum.begin(), update.checksum.end(), update.checksum.begin(), [](char letter) { return letter >= 'A' && letter <= 'F' ? (char)(letter - 'A' + 'a') : letter; });
	}
	return update.version.empty() == false && update.address.empty() == false && update.checksum.size() == 64;
}




QuickCut::UpdateCheck::~UpdateCheck()
{
	work->isCanceled = true;
}

bool QuickCut::UpdateCheck::IsPossible()
{
	return updateRepository[0] != L'\0';
}

QuickCut::UpdateInfo QuickCut::UpdateCheck::GetKnown()
{
	UpdateInfo update;
	update.version = Settings::GetText(L"KnownVersion", L"");
	if (IsPossible() == false || CompareVersions(programVersion, update.version) >= 0)
		update.version.clear();
	return update;
}

void QuickCut::UpdateCheck::LookInBackground()
{
	/* The number of the day, counted from 1601. */
	FILETIME now = {};
	GetSystemTimeAsFileTime(&now);
	int day = (int)((((unsigned long long)now.dwHighDateTime << 32) + now.dwLowDateTime) / 864000000000ull);
	if (IsPossible() == false || Settings::GetNumber(L"UpdateDay", 0) == day)
		return;

	Settings::SetNumber(L"UpdateDay", day);
	std::thread([]()
	{
		UpdateInfo update;
		bool hasAnswer = false;
		if (FindRelease(update, hasAnswer))
			Settings::SetText(L"KnownVersion", update.version);
	}).detach();
}

void QuickCut::UpdateCheck::Look()
{
	if (GetState() == State::Looking || GetState() == State::Downloading)
		return;

	work->state = (int)State::Looking;
	std::shared_ptr<Work> shared = work;
	std::thread([shared]()
	{
		bool hasAnswer = false;
		bool isFound = FindRelease(shared->update, hasAnswer);
		shared->state = (int)(isFound ? State::Found : hasAnswer ? State::Newest : State::Failed);
	}).detach();
}

void QuickCut::UpdateCheck::Download()
{
	if (GetState() != State::Found)
		return;

	work->progress = 0.0f;
	work->state = (int)State::Downloading;
	std::shared_ptr<Work> shared = work;
	std::thread([shared]()
	{
		std::wstring path = GetToolFolder(L"Updates") + L"QuickCut Setup.exe";
		bool isDone = DownloadFile(shared->update.address, path, shared->isCanceled, [&shared](float part) { shared->progress = part; }) && GetFileChecksum(path) == shared->update.checksum;
		if (isDone == false)
			DeleteFileW(path.c_str());
		shared->installer = path;
		shared->state = (int)(isDone ? State::Downloaded : State::Failed);
	}).detach();
}

QuickCut::UpdateCheck::State QuickCut::UpdateCheck::GetState() const
{
	return (State)work->state.load();
}

float QuickCut::UpdateCheck::GetProgress() const
{
	return work->progress;
}

const QuickCut::UpdateInfo& QuickCut::UpdateCheck::GetUpdate() const
{
	return work->update;
}

/* The file is looked at once more: it was on the disk for a while. */
bool QuickCut::UpdateCheck::Install() const
{
	if (GetState() != State::Downloaded || GetFileChecksum(work->installer) != work->update.checksum)
		return false;
	return (INT_PTR)ShellExecuteW(nullptr, L"open", work->installer.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
}
