#include "Captions.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <thread>

#include "Downloads.h"
#include "Json.h"
#include "Language.h"
#include "TimelineItems.h"







namespace QuickCut
{
	/* A fixed version whose contents are known, see the checksum. */
	static const wchar_t* const programAddress = L"https://github.com/ggml-org/whisper.cpp/releases/download/v1.8.2/whisper-bin-x64.zip";
	static const char* const programChecksum = "b1514ebc099765e39fa37eb780b92a140a94c86bb0b3b3d98226b38825979732";
	static const wchar_t* const modelAddress = L"https://huggingface.co/ggerganov/whisper.cpp/resolve/main/";
	static constexpr int programMegabytes = 14; // Unpacked.

	static std::wstring GetFolder()
	{
		return GetToolFolder(L"Speech");
	}

	static std::wstring GetProgramPath()
	{
		return FindToolFile(L"Speech", L"Release\\whisper-cli.exe");
	}

	/* The program runs in the folder it may write to, so a model that came with QuickCut is linked there. Where that isn't possible it's copied. */
	static bool PrepareModel(const std::wstring& file)
	{
		std::wstring wanted = GetFolder() + file;
		std::wstring bundled = GetBundledFolder(L"Speech") + file;
		if (FileExists(wanted) || FileExists(bundled) == false)
			return FileExists(wanted);

		std::wstring part = wanted + L".new";
		DeleteFileW(part.c_str());
		return CreateHardLinkW(wanted.c_str(), bundled.c_str(), nullptr) != FALSE || (CopyFileW(bundled.c_str(), part.c_str(), FALSE) != FALSE && MoveFileExW(part.c_str(), wanted.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE);
	}

	static std::wstring FromUtf8(const std::string& bytes)
	{
		std::wstring text((size_t)MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), text.data(), (int)text.size());
		return text;
	}

	static bool ReadBytes(const std::wstring& path, std::string& bytes)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		bytes.clear();
		char buffer[8192];
		DWORD count = 0;
		while (ReadFile(file, buffer, sizeof(buffer), &count, nullptr) && count > 0)
			bytes.append(buffer, count);
		CloseHandle(file);
		return true;
	}

	static bool ReadUtf8(const std::wstring& path, std::wstring& text)
	{
		std::string bytes;
		if (ReadBytes(path, bytes) == false)
			return false;

		text = FromUtf8(bytes);
		return true;
	}
}




const std::vector<QuickCut::CaptionModel>& QuickCut::GetCaptionModels()
{
	static const std::vector<CaptionModel> models =
	{
		{ L"Fast", L"ggml-base-q5_1.bin", 60 },
		{ L"Good", L"ggml-small-q5_1.bin", 190 },
		{ L"Best, slow", L"ggml-large-v3-turbo-q5_0.bin", 574 },
	};

	return models;
}

const std::vector<QuickCut::CaptionLanguage>& QuickCut::GetCaptionLanguages()
{
	static const std::vector<CaptionLanguage> languages = []()
	{
		std::vector<CaptionLanguage> list;
		for (const wchar_t* code : { L"en", L"ru", L"uk", L"be", L"kk", L"de", L"fr", L"es", L"it", L"pt", L"nl", L"pl", L"cs", L"ro", L"hu", L"sv", L"no", L"da", L"fi", L"el", L"bg", L"sr", L"tr", L"ar", L"he", L"fa", L"hi", L"id", L"vi", L"th", L"ja", L"ko", L"zh" })
		{
			wchar_t name[96] = {};
			if (GetLocaleInfoEx(code, LOCALE_SLOCALIZEDLANGUAGENAME, name, 96) == 0 || name[0] == L'\0')
				swprintf(name, 96, L"%ls", code);
			list.push_back({ code, name });
		}
		std::sort(list.begin(), list.end(), [](const CaptionLanguage& a, const CaptionLanguage& b) { return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE, a.name.c_str(), -1, b.name.c_str(), -1) == CSTR_LESS_THAN; });
		list.insert(list.begin(), { L"auto", L"" });
		return list;
	}();

	return languages;
}

int QuickCut::GetMissingCaptionMegabytes(int model)
{
	const CaptionModel& wanted = GetCaptionModels()[(size_t)std::max(0, std::min((int)GetCaptionModels().size() - 1, model))];
	return (FileExists(GetProgramPath()) ? 0 : programMegabytes) + (FileExists(FindToolFile(L"Speech", wanted.file)) ? 0 : wanted.megabytes);
}

std::vector<QuickCut::Caption> QuickCut::SplitCaptions(const std::vector<Caption>& captions, int longestLine)
{
	std::vector<Caption> result;
	size_t longest = (size_t)std::max(8, longestLine);
	for (const Caption& caption : captions)
	{
		std::wstring text;
		for (wchar_t character : caption.text)
			text += character == L'\n' || character == L'\r' || character == L'\t' ? L' ' : character;
		while (text.empty() == false && text.front() == L' ')
			text.erase(text.begin());
		while (text.empty() == false && text.back() == L' ')
			text.pop_back();

		/* The end of a sentence is the best place, then a comma, then any space close to the end of the line. */
		std::vector<std::wstring> pieces;
		while (text.size() > longest)
		{
			size_t cut = 0;
			for (const wchar_t* marks : { L".!?…。！？", L",;:，、", L" " })
			{
				for (size_t i = longest; i > longest * 2 / 5 && cut == 0; i--)
				{
					if (wcschr(marks, text[i - 1]) != nullptr && (marks[0] == L' ' || i == text.size() || text[i] == L' ' || text[i - 1] > 0x2FFF))
						cut = i;
				}
				if (cut > 0)
					break;
			}
			if (cut == 0)
				cut = longest;
			pieces.push_back(text.substr(0, cut));
			text.erase(0, cut);
			while (text.empty() == false && text.front() == L' ')
				text.erase(text.begin());
		}
		if (text.empty() == false)
			pieces.push_back(text);

		size_t sum = 0;
		for (std::wstring& piece : pieces)
		{
			while (piece.empty() == false && piece.back() == L' ')
				piece.pop_back();
			sum += piece.size();
		}
		double time = caption.startSeconds;
		size_t firstWord = 0;
		for (const std::wstring& piece : pieces)
		{
			size_t count = piece.empty() ? 0 : 1 + (size_t)std::count(piece.begin(), piece.end(), L' ');
			if (count > 0 && firstWord + count <= caption.words.size())
			{
				Caption part;
				part.text = piece;
				part.words.assign(caption.words.begin() + (std::ptrdiff_t)firstWord, caption.words.begin() + (std::ptrdiff_t)(firstWord + count));
				part.startSeconds = part.words.front().startSeconds;
				part.endSeconds = part.words.back().endSeconds;
				firstWord += count;
				result.push_back(part);
				continue;
			}

			double length = (caption.endSeconds - caption.startSeconds) * piece.size() / std::max((size_t)1, sum);
			result.push_back({ time, time + length, piece, {} });
			time += length;
		}
	}
	return result;
}

bool QuickCut::ParseCaptionReport(const std::string& report, std::vector<Caption>& captions)
{
	JsonValue root;
	JsonReader reader(report);
	if (reader.Parse(root) == false)
		return false;

	const JsonValue* parts = root.Find("transcription");
	if (parts == nullptr || parts->type != JsonValue::Type::Array)
		return false;

	for (const JsonValue& part : parts->array)
	{
		const JsonValue* tokens = part.Find("tokens");
		Caption caption;
		caption.startSeconds = JsonNumber(part.Find("offsets"), "from") / 1000.0;
		caption.endSeconds = JsonNumber(part.Find("offsets"), "to") / 1000.0;

		/* Words come in pieces, and even a letter can be divided. A new word begins with a space. */
		std::string bytes;
		double from = 0.0;
		double to = 0.0;
		auto finish = [&]()
		{
			std::wstring text = FromUtf8(bytes);
			size_t first = text.find_first_not_of(L' ');
			if (first != std::wstring::npos)
				caption.words.push_back({ from, std::max(to, from + 0.02), text.substr(first) });
			bytes.clear();
		};
		for (size_t i = 0; tokens != nullptr && i < tokens->array.size(); i++)
		{
			const JsonValue& token = tokens->array[i];
			std::string text = JsonString(&token, "text");
			if (text.empty() || text.compare(0, 2, "[_") == 0 || text.compare(0, 2, "<|") == 0)
				continue;

			if (text[0] == ' ')
				finish();
			if (bytes.empty())
				from = JsonNumber(token.Find("offsets"), "from") / 1000.0;
			to = JsonNumber(token.Find("offsets"), "to") / 1000.0;
			bytes += text;
		}
		finish();

		for (const CaptionWord& word : caption.words)
			caption.text += (caption.text.empty() ? L"" : L" ") + word.text;
		if (caption.text.empty())
			caption.text = FromUtf8(JsonString(&part, "text"));
		while (caption.text.empty() == false && caption.text.front() == L' ')
			caption.text.erase(caption.text.begin());

		/* Sounds such as [MUSIC] aren't speech. */
		if (caption.text.empty() || caption.text[0] == L'[' || caption.text[0] == L'(' || caption.text[0] == L'\u266A')
			continue;

		/* The words follow each other inside of the caption, also when the report isn't so sure about it. */
		double last = caption.startSeconds;
		for (CaptionWord& word : caption.words)
		{
			word.startSeconds = std::max(last, std::min(caption.endSeconds, word.startSeconds));
			word.endSeconds = std::max(word.startSeconds + 0.02, word.endSeconds);
			last = word.startSeconds;
		}
		captions.push_back(caption);
	}
	return true;
}

bool QuickCut::CreateCaptions(const CaptionRequest& request, std::vector<Caption>& captions, std::wstring& error, const std::atomic<bool>& isCanceled, const std::function<void(const std::wstring&, float)>& onProgress)
{
	captions.clear();
	std::wstring folder = GetFolder();
	const CaptionModel& model = GetCaptionModels()[(size_t)std::max(0, std::min((int)GetCaptionModels().size() - 1, request.model))];
	if (request.isTextWanted)
	{
		int missing = GetMissingCaptionMegabytes(request.model);
		ULARGE_INTEGER room = {};
		if (missing > 0 && GetDiskFreeSpaceExW(folder.c_str(), &room, nullptr, nullptr) && room.QuadPart / 1048576 < (unsigned long long)missing + 100)
		{
			error = Tr(L"There isn't enough room on the disk for the speech recognition.");
			return false;
		}

		if (FileExists(GetProgramPath()) == false)
		{
			std::wstring archive = folder + L"whisper.zip";
			bool isLoaded = DownloadFile(programAddress, archive, isCanceled, [&](float part) { onProgress(Tr(L"Downloading the speech recognition"), part); });
			if (isLoaded && GetFileChecksum(archive) != programChecksum)
				isLoaded = false;
			isLoaded = isLoaded && UnpackArchive(archive, folder, L"", isCanceled) && FileExists(GetProgramPath());
			DeleteFileW(archive.c_str());
			if (isLoaded == false)
			{
				error = Tr(L"The speech recognition couldn't be downloaded. Is the computer connected to the internet?");
				return false;
			}
		}
		if (PrepareModel(model.file) == false && DownloadFile(std::wstring(modelAddress) + model.file, folder + model.file, isCanceled, [&](float part) { onProgress(Tr(L"Downloading the language model"), part); }) == false)
		{
			error = Tr(L"The speech recognition couldn't be downloaded. Is the computer connected to the internet?");
			return false;
		}
	}

	onProgress(Tr(L"Preparing the sound"), 0.0f);
	std::wstring sound = folder + L"sound.wav";
	if (RenderSpeechSound(request.sounds, request.totalSeconds, sound) == false)
	{
		error = Tr(L"There's no sound that could be listened to.");
		return false;
	}

	if (request.isTextWanted == false)
	{
		onProgress(Tr(L"Looking for speech"), 0.5f);
		for (const std::pair<double, double>& part : FindHeardParts(sound, request.totalSeconds, isCanceled))
		{
			/* Nobody reads longer than five seconds at one text. */
			int count = std::max(1, (int)std::ceil((part.second - part.first) / 5.0));
			for (int i = 0; i < count; i++)
				captions.push_back({ part.first + (part.second - part.first) * i / count, part.first + (part.second - part.first) * (i + 1) / count, L"...", {} });
		}
		DeleteFileW(sound.c_str());
		return isCanceled.load() == false;
	}

	/* The program gets short names inside of its folder, so letters of any language in the path do no harm. */
	std::wstring result = folder + L"captions.srt";
	std::wstring report = folder + L"captions.json";
	DeleteFileW(result.c_str());
	DeleteFileW(report.c_str());
	int threads = std::max(1, (int)std::thread::hardware_concurrency() - 1);
	std::wstring command = L"\"" + GetProgramPath() + L"\" -m " + model.file + L" -f sound.wav -l " + request.language + L" -t " + std::to_wstring(std::min(16, threads)) + L" -osrt -ojf -of captions -pp";
	std::string text;
	onProgress(Tr(L"Listening to the video"), 0.0f);
	bool isDone = RunHiddenProcess(command, isCanceled, [&](const std::string& output)
	{
		text += output;
		size_t place = text.rfind("progress =");
		if (place != std::string::npos && text.find('%', place) != std::string::npos)
			onProgress(Tr(L"Listening to the video"), std::max(0.0f, std::min(1.0f, (float)std::atof(text.c_str() + place + 10) / 100.0f)));
		if (text.size() > 4096)
			text.erase(0, text.size() - 1024);
	}, folder);
	DeleteFileW(sound.c_str());

	std::wstring written;
	if (isDone == false || ReadUtf8(result, written) == false)
	{
		error = Tr(L"The speech recognition couldn't work on this sound.");
		return false;
	}

	DeleteFileW(result.c_str());

	/* The report knows when every word was said. */
	std::string details;
	bool isParsed = ReadBytes(report, details) && ParseCaptionReport(details, captions);
	DeleteFileW(report.c_str());
	if (isParsed)
	{
		captions = SplitCaptions(captions, request.longestLine);
		return true;
	}

	captions.clear();
	for (const TimelineItem& item : ParseSubtitles(written))
	{
		/* Sounds such as [MUSIC] aren't speech. */
		std::wstring spoken = item.text;
		size_t first = spoken.find_first_not_of(L' ');
		if (first == std::wstring::npos || spoken[first] == L'[' || spoken[first] == L'(' || spoken[first] == L'♪')
			continue;
		captions.push_back({ item.startSeconds, item.GetEndSeconds(), spoken.substr(first), {} });
	}
	captions = SplitCaptions(captions, request.longestLine);
	return true;
}
