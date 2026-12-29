#include "Translator.h"

#include <algorithm>
#include <climits>
#include <cwctype>
#include <map>

#include "Downloads.h"
#include "Language.h"







namespace QuickCut
{
	static const wchar_t* const translatorLanguages[] = { L"en", L"ar", L"bn", L"de", L"es", L"fr", L"hi", L"id", L"it", L"ja", L"ko", L"pl", L"pt", L"ru", L"tr", L"ur", L"vi", L"zh" };

	static std::string ToBytes(const std::wstring& text)
	{
		std::string bytes((size_t)WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), bytes.data(), (int)bytes.size(), nullptr, nullptr);
		return bytes;
	}

	static std::wstring FromBytes(const std::string& bytes)
	{
		std::wstring text((size_t)MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), text.data(), (int)text.size());
		return text;
	}

	static bool WriteBytes(const std::wstring& path, const std::string& bytes)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		DWORD written = 0;
		bool isWritten = WriteFile(file, bytes.data(), (DWORD)bytes.size(), &written, nullptr) && written == bytes.size();
		CloseHandle(file);
		return isWritten;
	}

	static bool ReadBytes(const std::wstring& path, std::string& bytes)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		bytes.clear();
		std::vector<char> buffer(65536);
		DWORD count = 0;
		while (ReadFile(file, buffer.data(), (DWORD)buffer.size(), &count, nullptr) && count > 0)
			bytes.append(buffer.data(), count);
		CloseHandle(file);
		return true;
	}

	/* One direction, such as en-de. */
	static bool HasDirection(const std::wstring& from, const std::wstring& to)
	{
		std::wstring folder = GetBundledFolder(L"Translate") + from + L"-" + to;
		DWORD attributes = GetFileAttributesW(folder.c_str());
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	}

	/* Letters that need no spaces between words. */
	static bool IsWordOfItsOwn(wchar_t letter)
	{
		return (letter >= 0x3040 && letter <= 0x30FF) || (letter >= 0x3400 && letter <= 0x9FFF) || (letter >= 0xF900 && letter <= 0xFAFF);
	}

	static bool EndsSentence(const std::wstring& text)
	{
		size_t last = text.find_last_not_of(L" \"')]»”’」』");
		return last != std::wstring::npos && wcschr(L".!?…。！？।۔؟", text[last]) != nullptr;
	}

	static std::wstring TrimSpaces(const std::wstring& text)
	{
		size_t first = text.find_first_not_of(L' ');
		return first == std::wstring::npos ? L"" : text.substr(first, text.find_last_not_of(L' ') - first + 1);
	}
}




std::vector<std::wstring> QuickCut::Translator::GetSourceLanguages()
{
	std::vector<std::wstring> list;
	if (FileExists(GetBundledFolder(L"Translate") + L"Translator.exe") == false)
		return list;

	for (const wchar_t* code : translatorLanguages)
	{
		if (wcscmp(code, L"en") == 0 || HasDirection(code, L"en"))
			list.push_back(code);
	}
	return list;
}

std::vector<std::wstring> QuickCut::Translator::GetTargetLanguages(const std::wstring& from)
{
	std::vector<std::wstring> list;
	for (const wchar_t* code : translatorLanguages)
	{
		if (CanTranslate(from, code))
			list.push_back(code);
	}
	return list;
}

bool QuickCut::Translator::CanTranslate(const std::wstring& from, const std::wstring& to)
{
	return from != to && (HasDirection(from, to) || (from != L"en" && to != L"en" && HasDirection(from, L"en") && HasDirection(L"en", to)));
}

std::wstring QuickCut::Translator::GetLanguageName(const std::wstring& code)
{
	wchar_t name[96] = {};
	return GetLocaleInfoEx(code.c_str(), LOCALE_SLOCALIZEDLANGUAGENAME, name, 96) > 0 && name[0] != L'\0' ? name : code;
}

std::wstring QuickCut::Translator::FindLanguage(const std::wstring& text)
{
	/* The script is enough for most of them. */
	int latin = 0;
	int cyrillic = 0;
	int arabic = 0;
	int urdu = 0;
	int hindi = 0;
	int bengali = 0;
	int kana = 0;
	int chinese = 0;
	int korean = 0;
	for (wchar_t letter : text)
	{
		latin += (letter < 0x0250 || (letter >= 0x1E00 && letter < 0x1F00)) && iswalpha(letter) ? 1 : 0;
		cyrillic += letter >= 0x0400 && letter < 0x0530 ? 1 : 0;
		arabic += letter >= 0x0600 && letter < 0x0700 ? 1 : 0;
		urdu += wcschr(L"ٹڈڑںےگچپکی", letter) != nullptr && letter != 0 ? 1 : 0;
		hindi += letter >= 0x0900 && letter < 0x0980 ? 1 : 0;
		bengali += letter >= 0x0980 && letter < 0x0A00 ? 1 : 0;
		kana += letter >= 0x3040 && letter < 0x3100 ? 1 : 0;
		chinese += letter >= 0x3400 && letter < 0xA000 ? 1 : 0;
		korean += letter >= 0xAC00 && letter < 0xD7B0 ? 1 : 0;
	}
	int most = std::max({ latin, cyrillic, arabic, hindi, bengali, kana + chinese, korean });
	if (most < 3)
		return L"";
	if (most == kana + chinese)
		return kana * 8 > chinese ? L"ja" : L"zh";
	if (most == cyrillic)
		return L"ru";
	if (most == arabic)
		return urdu * 12 > arabic ? L"ur" : L"ar";
	if (most == hindi)
		return L"hi";
	if (most == bengali)
		return L"bn";
	if (most == korean)
		return L"ko";


	/* The others share their letters, but not their little words. */
	struct Words
	{
		const wchar_t* code;
		const wchar_t* list;
		const wchar_t* letters; // Hardly any of the others has them.
	};

	static const Words known[] =
	{
		{ L"en", L" the and you that is it of to what this are was have for we they not with i'm it's don't ", L"" },
		{ L"de", L" der die das und ist nicht ich du wir sie es ein eine zu mit auf den war aber auch wie was ", L"ßäö" },
		{ L"es", L" el la los las que de y es en un una no por con para pero como más está esto muy yo ", L"ñ¿¡" },
		{ L"fr", L" le la les des et est je tu vous nous il elle pas que qui un une dans pour ce c'est sur avec mais ", L"èêœç" },
		{ L"it", L" il lo la gli che di è e non un una per sono con ma come questo della nel più ho io ", L"ìò" },
		{ L"pt", L" o os as que de e é não um uma para com por mas como mais está isso eu você em do da ", L"ãõ" },
		{ L"pl", L" i w na się nie to jest że z do jak co ale tak ja ty my jestem dla czy ", L"ąęłśżźćń" },
		{ L"tr", L" bir ve bu çok ama ne için da de var ben sen o biz değil gibi daha mi mı ", L"ğış" },
		{ L"id", L" yang dan di ini itu tidak dengan untuk dari ada saya kamu kita akan ke bisa sudah juga apa ", L"" },
		{ L"vi", L" là và của không có tôi bạn một này cho được với những các người đã thì ", L"đơưạảấầẩậắằẳặẹẻẽếềểễệỉịọỏốồổỗộớờởỡợụủứừửữựỳỷỹ" },
	};
	std::wstring lower = L" ";
	for (wchar_t letter : text)
	{
		wchar_t lowered = letter == 0x2019 ? L'\'' : (wchar_t)towlower(letter);
		lower += iswalpha(lowered) || lowered == L'\'' ? lowered : L' ';
	}
	lower += L' ';

	const wchar_t* best = L"";
	double bestPoints = 0.0;
	double secondPoints = 0.0;
	for (const Words& language : known)
	{
		double points = 0.0;
		std::wstring list = language.list;
		for (size_t from = 1; from < lower.size();)
		{
			size_t to = lower.find(L' ', from);
			if (to == std::wstring::npos)
				break;
			if (to > from && list.find(lower.substr(from - 1, to - from + 2)) != std::wstring::npos)
				points += 1.0;
			from = to + 1;
		}
		for (wchar_t letter : lower)
			points += letter != 0 && wcschr(language.letters, letter) != nullptr ? 0.4 : 0.0;
		if (points > bestPoints)
		{
			secondPoints = bestPoints;
			bestPoints = points;
			best = language.code;
		}
		else
			secondPoints = std::max(secondPoints, points);
	}
	return bestPoints >= 1.0 && bestPoints > secondPoints * 1.15 ? best : L"";
}




int QuickCut::Translator::Sentence::GetCaption(size_t place) const
{
	int caption = starts.empty() ? 0 : starts.front().second;
	for (const std::pair<size_t, int>& start : starts)
	{
		if (start.first <= place)
			caption = start.second;
	}
	return caption;
}

std::vector<QuickCut::Translator::Sentence> QuickCut::Translator::JoinCaptions(const std::vector<Caption>& captions)
{
	const size_t longestSentence = 400;
	const double longestPause = 1.5;
	const size_t mostCaptions = 8;

	std::vector<Sentence> sentences;
	bool isOpen = false;
	double lastEnd = 0.0;
	for (int i = 0; i < (int)captions.size(); i++)
	{
		std::wstring text = captions[(size_t)i].text;
		for (wchar_t& letter : text)
			letter = letter == L'\n' || letter == L'\r' || letter == L'\t' ? L' ' : letter;
		text = TrimSpaces(text);
		if (text.empty())
			continue;

		/* A new speaker is usually marked with a dash. */
		bool isSpeaker = text[0] == L'-' || text[0] == L'–' || text[0] == L'—';
		if (isOpen == false || isSpeaker || captions[(size_t)i].startSeconds - lastEnd > longestPause || sentences.back().text.size() + text.size() > longestSentence || sentences.back().starts.size() >= mostCaptions)
			sentences.push_back({});
		Sentence& sentence = sentences.back();
		if (sentence.text.empty() == false && (IsWordOfItsOwn(sentence.text.back()) && IsWordOfItsOwn(text[0])) == false)
			sentence.text += L' ';
		sentence.starts.push_back({ sentence.text.size(), i });
		sentence.text += text;
		lastEnd = captions[(size_t)i].endSeconds;
		isOpen = EndsSentence(text) == false;
	}
	return sentences;
}

bool QuickCut::Translator::ReadAnswer(const std::string& line, const std::wstring& text, std::wstring& translation, std::vector<Link>& links)
{
	links.clear();
	size_t tab = line.find('\t');
	std::string bytes = line.substr(0, tab);
	translation = FromBytes(bytes);
	if (tab == std::string::npos)
		return false;

	/* The letter each byte belongs to. */
	auto count = [](const std::wstring& letters)
	{
		std::vector<size_t> places;
		for (size_t i = 0; i < letters.size(); i++)
		{
			bool isPair = letters[i] >= 0xD800 && letters[i] < 0xDC00 && i + 1 < letters.size();
			size_t size = isPair ? 4 : letters[i] < 0x80 ? 1 : letters[i] < 0x800 ? 2 : 3;
			places.insert(places.end(), size, i);
			i += isPair ? 1 : 0;
		}
		places.push_back(letters.size());
		return places;
	};
	std::vector<size_t> from = count(text);
	std::vector<size_t> to = count(translation);
	const char* at = line.c_str() + tab + 1;
	size_t values[4] = {};
	int used = 0;
	while (sscanf_s(at, "%zu:%zu=%zu:%zu %n", &values[0], &values[1], &values[2], &values[3], &used) == 4)
	{
		links.push_back({ from[std::min(from.size() - 1, values[0])], from[std::min(from.size() - 1, values[1])], to[std::min(to.size() - 1, values[2])], to[std::min(to.size() - 1, values[3])] });
		at += used;
	}
	return true;
}

/*
	The translation is cut between words. A good place has the words of the earlier captions before it and those of the later ones behind it,
	and if there's a choice, a comma before it. Every caption gets something as long as there are enough words.
*/
std::vector<std::wstring> QuickCut::Translator::DivideTranslation(const Sentence& sentence, const std::wstring& translation, const std::vector<Link>& links)
{
	size_t count = sentence.starts.size();
	if (count <= 1)
		return { TrimSpaces(translation) };

	struct Word
	{
		size_t start = 0;
		size_t end = 0;
		double part = 0.0; // Which caption it comes from, counted from 0.
	};

	std::vector<Word> words;
	for (size_t i = 0; i < translation.size();)
	{
		if (translation[i] == L' ')
		{
			i++;
			continue;
		}

		Word word;
		word.start = i++;
		if (IsWordOfItsOwn(translation[word.start]) == false)
		{
			while (i < translation.size() && translation[i] != L' ' && IsWordOfItsOwn(translation[i]) == false)
				i++;
		}
		/* A line never begins with a comma or a full stop. */
		while (i < translation.size() && wcschr(L"、。，．！？）」』,.!?;:…", translation[i]) != nullptr)
			i++;
		word.end = i;
		words.push_back(word);
	}

	for (size_t i = 0; i < words.size(); i++)
	{
		double sum = 0.0;
		int found = 0;
		for (const Link& link : links)
		{
			if (link.to >= words[i].end || link.toEnd <= words[i].start)
				continue;
			int caption = sentence.GetCaption(link.from);
			for (size_t k = 0; k < count; k++)
			{
				if (sentence.starts[k].second == caption)
					sum += (double)k;
			}
			found++;
		}

		/* Without a link it's where it would be when both were spoken at the same speed. */
		if (found > 0)
			words[i].part = sum / found;
		else
		{
			size_t place = (size_t)((double)words[i].start / std::max((size_t)1, translation.size()) * sentence.text.size());
			for (size_t k = 0; k < count; k++)
			{
				if (sentence.starts[k].first <= place)
					words[i].part = (double)k;
			}
		}
	}

	std::vector<std::wstring> parts(count);
	if (words.size() < count)
	{
		for (size_t i = 0; i < words.size(); i++)
			parts[i] = translation.substr(words[i].start, words[i].end - words[i].start);
		return parts;
	}

	/* best[k][i]: the lowest price for giving the first i words to the first k captions. */
	const double never = 1e12;
	std::vector<std::vector<double>> best(count + 1, std::vector<double>(words.size() + 1, never));
	std::vector<std::vector<size_t>> before(count + 1, std::vector<size_t>(words.size() + 1, 0));
	best[0][0] = 0.0;
	double pace = (double)translation.size() / std::max((size_t)1, sentence.text.size());
	for (size_t k = 1; k <= count; k++)
	{
		size_t sourceEnd = k < count ? sentence.starts[k].first : sentence.text.size();
		double usual = std::max(1.0, (double)(sourceEnd - sentence.starts[k - 1].first) * pace);
		for (size_t from = k - 1; from < words.size(); from++)
		{
			if (best[k - 1][from] >= never)
				continue;

			double price = 0.0;
			for (size_t to = from + 1; to <= words.size(); to++)
			{
				price += std::abs(words[to - 1].part - (double)(k - 1));
				double length = (double)(words[to - 1].end - words[from].start);
				wchar_t last = translation[words[to - 1].end - 1];
				bool isPause = to == words.size() || wcschr(L",;:.!?…、。，！？،؛", last) != nullptr;
				double sum = best[k - 1][from] + price + std::abs(length - usual) / usual * 0.8 + (isPause ? 0.0 : 0.35);
				if (sum < best[k][to])
				{
					best[k][to] = sum;
					before[k][to] = from;
				}
			}
		}
	}
	size_t to = words.size();
	for (size_t k = count; k > 0; k--)
	{
		size_t from = before[k][to];
		parts[k - 1] = translation.substr(words[from].start, words[to - 1].end - words[from].start);
		to = from;
	}
	return parts;
}




bool QuickCut::Translator::Translate(const std::vector<Caption>& captions, const std::wstring& from, const std::wstring& to, std::vector<Caption>& result, std::wstring& error, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress)
{
	result = captions;
	for (Caption& caption : result)
	{
		caption.text.clear();
		caption.words.clear();
	}

	std::wstring bundled = GetBundledFolder(L"Translate");
	std::vector<Sentence> sentences = JoinCaptions(captions);
	if (CanTranslate(from, to) == false || FileExists(bundled + L"Translator.exe") == false)
	{
		error = Tr(L"The translator can't do these two languages.");
		return false;
	}
	if (sentences.empty())
	{
		error = Tr(L"There are no subtitles to translate.");
		return false;
	}

	std::string lines;
	for (const Sentence& sentence : sentences)
		lines += ToBytes(sentence.text) + "\n";
	std::wstring folder = GetToolFolder(L"Translate") + std::to_wstring(GetCurrentProcessId());
	std::wstring input = folder + L"-text.txt";
	std::wstring output = folder + L"-result.txt";
	DeleteFileW(output.c_str());
	std::wstring command = L"\"" + bundled + L"Translator.exe\" \"" + input + L"\" \"" + output + L"\" ";
	command += HasDirection(from, to) ? from + L"-" + to : from + L"-en en-" + to;

	/* It says after every few lines how many are done. */
	std::string said;
	bool isDone = WriteBytes(input, lines) && RunHiddenProcess(command, isCanceled, [&](const std::string& text)
	{
		said += text;
		size_t end = said.rfind('\n');
		if (end == std::string::npos)
			return;
		size_t start = said.rfind("done ", end);
		if (start != std::string::npos && onProgress != nullptr)
			onProgress(std::min(1.0f, (float)std::atoi(said.c_str() + start + 5) / sentences.size()));
		said.erase(0, end + 1);
	}, bundled);

	std::string answer;
	isDone = isDone && isCanceled.load() == false && ReadBytes(output, answer);
	DeleteFileW(input.c_str());
	DeleteFileW(output.c_str());
	size_t place = 0;
	for (size_t i = 0; isDone && i < sentences.size(); i++)
	{
		size_t end = answer.find('\n', place);
		if (end == std::string::npos)
		{
			isDone = false;
			break;
		}

		std::wstring translation;
		std::vector<Link> links;
		ReadAnswer(answer.substr(place, end - place), sentences[i].text, translation, links);
		std::vector<std::wstring> parts = DivideTranslation(sentences[i], translation, links);
		for (size_t k = 0; k < parts.size() && k < sentences[i].starts.size(); k++)
			result[(size_t)sentences[i].starts[k].second].text = parts[k];
		place = end + 1;
	}
	if (isDone == false)
		error = Tr(L"The translation didn't work.");
	return isDone;
}
