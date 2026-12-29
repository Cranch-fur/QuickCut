#include "Tests.h"

#include "Core/Window.h"

#include "AgentProtocol.h"
#include "Captions.h"
#include "ClipSettings.h"
#include "Downloads.h"
#include "Language.h"
#include "LaunchOptions.h"
#include "Translator.h"
#include "Updates.h"






namespace QuickCut::Tests
{
	static void TestCaptions()
	{
		std::vector<TimelineItem> items = ParseSubtitles(L"1\r\n00:00:01,500 --> 00:00:03,000\r\n<i>Hello</i>\r\nworld\r\n\r\n2\r\n00:01:00.250 --> 00:01:02.000\r\nSecond\r\n");
		Check(items.size() == 2 && items[0].text == L"Hello\nworld" && IsClose(items[1].startSeconds, 60.25), "subtitles from a file");
		Check(ParseSubtitles(FormatSubtitles(items)).size() == 2, "subtitles there and back");

		std::string report = R"({"transcription":[{"offsets":{"from":1000,"to":4000},"text":" Hello there, my friend","tokens":[
			{"text":"[_BEG_]","offsets":{"from":0,"to":0}},{"text":" Hel","offsets":{"from":1100,"to":1300}},{"text":"lo","offsets":{"from":1300,"to":1500}},
			{"text":" there","offsets":{"from":1600,"to":2000}},{"text":",","offsets":{"from":2000,"to":2050}},{"text":" my","offsets":{"from":2500,"to":2700}},
			{"text":" friend","offsets":{"from":2800,"to":3500}}]},{"offsets":{"from":5000,"to":6000},"text":" [MUSIC]","tokens":[]}]})";
		std::vector<Caption> captions;
		Check(ParseCaptionReport(report, captions) && captions.size() == 1 && captions[0].words.size() == 4 && IsClose(captions[0].words[1].startSeconds, 1.6), "words with their times");
		std::vector<Caption> parts = SplitCaptions(captions, 14);
		Check(parts.size() == 2 && parts[1].text == L"my friend" && IsClose(parts[1].startSeconds, 2.5), "long subtitles are divided between words", (double)parts.size());
	}

	/* Sentences are put together, translated and divided again. The translator itself is only asked when it's there. */
	static void TestTranslator()
	{
		Check(Translator::FindLanguage(L"Hello and welcome back to the channel, this is what we do") == L"en", "English is recognized");
		Check(Translator::FindLanguage(L"Hallo und willkommen zur\u00fcck, das ist nicht so schwer") == L"de", "German is recognized");
		Check(Translator::FindLanguage(L"\u041F\u0440\u0438\u0432\u0435\u0442, \u044D\u0442\u043E \u043C\u043E\u0439 \u043A\u0430\u043D\u0430\u043B \u0438 \u044F \u043D\u0435 \u043E\u0434\u0438\u043D") == L"ru", "Russian is recognized");
		Check(Translator::FindLanguage(L"\u3053\u3093\u306B\u3061\u306F\u4E16\u754C") == L"ja", "Japanese is recognized");

		std::vector<Caption> captions(4);
		captions[0].text = L"Today I want to show you";
		captions[1].text = L"how I built this table";
		captions[2].text = L"for less than twenty dollars.";
		captions[3].text = L"Thank you!";
		for (int i = 0; i < 4; i++)
		{
			captions[(size_t)i].startSeconds = i * 2.0;
			captions[(size_t)i].endSeconds = i * 2.0 + 1.8;
		}
		std::vector<Translator::Sentence> sentences = Translator::JoinCaptions(captions);
		Check(sentences.size() == 2 && sentences[0].starts.size() == 3 && sentences[1].starts.size() == 1, "three captions are one sentence", (double)sentences.size());

		std::wstring translation;
		std::vector<Translator::Link> links;
		Check(Translator::ReadAnswer("Sch\xC3\xB6n hier\t0:4=0:6 5:9=7:11 ", L"nice here", translation, links) && translation == L"Sch\u00f6n hier" && links.size() == 2 && links[1].to == 6 && links[1].toEnd == 10, "bytes become letters");

		const std::wstring from = L"en";
		if (Translator::CanTranslate(from, L"de") == false)
			return;
		std::atomic<bool> isCanceled{ false };
		std::vector<Caption> result;
		std::wstring error;
		Check(Translator::Translate(captions, from, L"de", result, error, isCanceled, nullptr) && result.size() == 4, "a translation", (double)result.size());
		if (result.size() == 4)
		{
			Check(result[0].text.find(L"Heute") == 0 && result[2].text.find(L"Dollar") != std::wstring::npos, "every caption has its part of the sentence");
			Check(result[1].startSeconds == 2.0 && result[1].text.empty() == false && result[3].text.find(L"ank") != std::wstring::npos, "with the times it had");
		}
		Check(Translator::CanTranslate(L"de", L"fr") && Translator::CanTranslate(L"bn", L"de") == false, "by way of English");
	}

	static void TestAgents()
	{
		JsonValue value;
		std::string text = R"({"a":[1,2.5,-0.0004,true,null],"b":"x\"\\\n\u00e9"})";
		Check(JsonReader(text).Parse(value) && WriteJson(value) == "{\"a\":[1,2.5,0,true,null],\"b\":\"x\\\"\\\\\\n\xC3\xA9\"}", "JSON there and back");
		Check(WriteJson(JsonNumber(4503599627370495.0)) == "4503599627370495", "large ids stay as they are");

		AgentProtocol protocol;
		std::string called;
		std::string canceled;
		protocol.onCall = [&](const std::string& tool, const JsonValue& arguments, const std::string& id)
		{
			called = tool + id + WriteJson(arguments);
			AgentAnswer answer;
			answer.AddText("fine");
			answer.AddPicture({ 1, 2, 3, 4 }, "image/jpeg");
			return answer;
		};
		protocol.onCanceled = [&](const std::string& id) { canceled = id; };
		auto ask = [&](const std::string& line)
		{
			std::string answer = protocol.Answer(line);
			JsonValue reply;
			JsonReader(answer).Parse(reply);
			return reply;
		};
		auto has = [](const JsonValue& reply, const std::string& part) { return WriteJson(reply).find(part) != std::string::npos; };

		/* With a greeting, as it was until 2025. */
		JsonValue reply = ask(R"({"jsonrpc":"2.0","id":"a","method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"test","version":"1"}}})");
		Check(has(reply, "\"protocolVersion\":\"2025-06-18\"") && has(reply, "\"serverInfo\"") && has(reply, "\"id\":\"a\""), "the greeting of the older revisions");
		Check(protocol.Answer(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").empty(), "a note has no answer");
		reply = ask(R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})");
		const JsonValue* tools = reply.Find("result") != nullptr ? reply.Find("result")->Find("tools") : nullptr;
		bool isWhole = tools != nullptr && tools->array.size() == GetAgentTools().size();
		for (size_t i = 0; isWhole && i < tools->array.size(); i++)
			isWhole = JsonString(tools->array[i].Find("inputSchema"), "type") == "object";
		Check(isWhole, "all tools have a schema");
		Check(has(ask(R"({"jsonrpc":"2.0","id":2,"method":"ping"})"), "\"result\":{}"), "a ping");

		/* Without one, since 2026. */
		const std::string meta = R"("_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}})";
		reply = ask(R"({"jsonrpc":"2.0","id":3,"method":"server/discover","params":{)" + meta + "}}");
		Check(has(reply, "\"supportedVersions\":[\"2026-07-28\"]") && has(reply, "\"resultType\":\"complete\"") && has(reply, "\"ttlMs\""), "what the server can do");
		Check(has(ask(R"({"jsonrpc":"2.0","id":4,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2031-01-01"}}})"), "-32022"), "a revision nobody knows yet");
		Check(has(ask(R"({"jsonrpc":"2.0","id":4,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28"}}})"), "-32602"), "a request without its capabilities");
		reply = ask(R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"split","arguments":{"times":[1.5]},)" + meta + "}}");
		Check(called == "split5{\"times\":[1.5]}" && has(reply, "\"data\":\"AQIDBA==\"") && has(reply, "\"isError\":false"), "a tool is called");

		called.clear();
		auto call = [&](const std::string& tool, const std::string& arguments) { return ask(R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":")" + tool + "\",\"arguments\":" + arguments + "}}"); };
		Check(has(call("format_disk", "{}"), "-32602"), "a tool that doesn't exist");
		Check(has(call("split", "{}"), "\"isError\":true") && has(call("split", R"({"times":"now"})"), "type array"), "missing and wrong arguments");
		Check(has(call("change_items", R"({"ids":[1],"sped":2})"), "sped") && has(call("change_items", R"({"ids":[1],"speed":1e999})"), "\"isError\":true") && has(call("add_text", R"({"text":"a","start":-1})"), "at least 0"), "unknown names and impossible numbers");
		auto fits = [](const char* tool, const char* arguments)
		{
			JsonValue value;
			return JsonReader(arguments).Parse(value) && CheckAgentArguments(*FindAgentTool(tool), value).empty();
		};
		Check(fits("create_project", R"({"aspect":"phone"})") && fits("set_project", R"({"aspect":"custom","markers":[{"time":1,"color":"red"}]})"), "the aspects and marker colors of the editor");
		Check(GetAgentTools().size() == 25, "twenty-five agent tools", (double)GetAgentTools().size());
		Check(fits("add_adjustment", R"({"start":1,"duration":3})") && fits("add_adjustment", "{}") && fits("add_adjustment", R"({"duration":0})") == false, "adjustment layers for agents");
		Check(fits("change_items", R"({"ids":[1],"transition":"None","adjust":{"clarity":50}})") && fits("add_text", R"({"text":"a","start":0,"keyframes":[{"property":"x","time":0,"value":0}]})"), "transitions, clarity and keyframes");
		Check(fits("change_items", R"({"ids":[1],"adjust":{"clarity":-5}})") == false, "clarity has no negative values");
		Check(fits("list_presets", R"({"kind":"effects","query":"glow"})") && fits("list_presets", R"({"kind":"filters","query":5})") == false, "searching the presets of an agent");
		Check(fits("export_video", R"({"path":"C:\\a.mp4","height":4320})") && fits("export_video", R"({"path":"C:\\a.apng","height":480})"), "8K and APNG exports");
		Check(called.empty(), "none of them gets through");
		protocol.Answer(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":7}})");
		Check(canceled == "7", "a request that's canceled");
		Check(has(ask("{\"jsonrpc\""), "-32700") && has(ask(R"({"jsonrpc":"2.0","id":8,"method":"resources/list"})"), "-32601"), "damaged and unknown requests");
	}

	static void TestUpdates()
	{
		Check(CompareVersions(L"1.4.0", L"v1.5") < 0 && CompareVersions(L"1.10", L"1.9.9") > 0 && CompareVersions(L"1.4", L"1.4.0") == 0, "older and newer versions");

		std::string checksum(64, 'A');
		std::string release = R"({"tag_name":"v1.5.0","assets":[{"name":"QuickCut.Setup.exe","digest":"sha256:)" + checksum + R"(","browser_download_url":"https://github.com/a/b/releases/download/v1.5.0/QuickCut.Setup.exe"}]})";
		UpdateInfo update;
		Check(ParseRelease(release, update) && update.version == L"1.5.0" && update.checksum == std::string(64, 'a'), "a release with an installer");
		Check(ParseRelease(R"({"tag_name":"v1.5.0","assets":[{"name":"QuickCut.Setup.exe"}]})", update) == false, "no installer without a checksum");
		Check(ParseRelease("<html>", update) == false, "an answer that isn't a release");
	}

	static void TestFiles()
	{
		std::wstring path = GetFolder() + L"abc.txt";
		HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		DWORD written = 0;
		WriteFile(file, "abc", 3, &written, nullptr);
		CloseHandle(file);
		Check(GetFileChecksum(path) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "the checksum of a file");

		/* What came with the program goes before what was downloaded. */
		std::wstring bundled = GetBundledFolder(L"Test");
		Check(FindToolFile(L"Temporary", L"none.txt") == GetToolFolder(L"Temporary") + L"none.txt", "a file that has to be downloaded");
		CreateDirectoryW(bundled.substr(0, bundled.size() - 5).c_str(), nullptr);
		CreateDirectoryW(bundled.c_str(), nullptr);
		CopyFileW(path.c_str(), (bundled + L"abc.txt").c_str(), FALSE);
		Check(FindToolFile(L"Test", L"abc.txt") == bundled + L"abc.txt", "a file that came with the program");
		DeleteFileW((bundled + L"abc.txt").c_str());
		RemoveDirectoryW(bundled.c_str());

		Check(Language::Set(L"ru", false) && Tr(L"Export") == L"\u042d\u043a\u0441\u043f\u043e\u0440\u0442", "Russian");
		Check(Language::Set(L"ru", false) && Tr(L"Favorites") == L"\u0418\u0437\u0431\u0440\u0430\u043d\u043d\u043e\u0435" && Tr(L"Add to the favorites") == L"\u0414\u043e\u0431\u0430\u0432\u0438\u0442\u044c \u0432 \u0438\u0437\u0431\u0440\u0430\u043d\u043d\u043e\u0435", "favorites in Russian");
		Check(Language::Set(L"ru", false) && Tr(L"Combo") == L"\u041a\u043e\u043c\u0431\u043e" && Tr(L"In duration") == L"\u0414\u043b\u0438\u0442\u0435\u043b\u044c\u043d\u043e\u0441\u0442\u044c \u0432\u0445\u043e\u0434\u0430" && GetClipAnimationDisplayName(33).find(L"\u0421\u043a\u043e\u043b") == 0 && GetClipAnimationDisplayName(33).find(L"\u00b7") != std::wstring::npos, "animation texts in Russian");
		Check(Language::Set(L"ru", false) && Tr(L"Search effects") == L"\u041f\u043e\u0438\u0441\u043a \u044d\u0444\u0444\u0435\u043a\u0442\u043e\u0432" && Tr(L"Search transitions") == L"\u041f\u043e\u0438\u0441\u043a \u043f\u0435\u0440\u0435\u0445\u043e\u0434\u043e\u0432" && Tr(L"Search filters") == L"\u041f\u043e\u0438\u0441\u043a \u0444\u0438\u043b\u044c\u0442\u0440\u043e\u0432", "search boxes in Russian");
		Check(Language::Set(L"en", false) && Tr(L"Export") == L"Export", "English again");
	}

	/* The places for numbers in a text, for example "%d%.1f". A translation with other ones would show nonsense or crash. */
	static std::wstring GetNumberPlaces(const std::wstring& text)
	{
		std::wstring places;
		for (size_t i = 0; i + 1 < text.size(); i++)
		{
			if (text[i] != L'%')
				continue;

			size_t end = text.find_first_not_of(L".0123456789", i + 1);
			if (end != std::wstring::npos && (text[end] == L'd' || text[end] == L'f' || text[end] == L's'))
				places += text.substr(i, end - i + 1);
		}
		return places;
	}

	static void TestLanguages()
	{
		std::vector<LanguageInfo> languages = Language::GetLanguages();
		Check(languages.size() >= 18, "the built-in languages");

		for (const LanguageInfo& language : languages)
		{
			if (language.code == L"en")
				continue;

			std::string code(language.code.begin(), language.code.end());
			Check(Language::Set(language.code, false) && Language::GetCode() == language.code && Language::IsAutomatic() == false, ("the language " + code).c_str());

			int translatedCount = 0;
			int wrongCount = 0;
			bool hasBrokenQuestionMarks = false;
			for (const Translation& text : GetRussianTranslations())
			{
				std::wstring translated = Tr(text.english);
				if (translated != text.english)
					translatedCount++;
				if (GetNumberPlaces(translated) != GetNumberPlaces(text.english) || (translated.back() == L' ') != (std::wstring(text.english).back() == L' '))
					wrongCount++;
				if (code == "ru" && std::wstring(text.english).find(L'?') == std::wstring::npos && translated.find(L'?') != std::wstring::npos)
					hasBrokenQuestionMarks = true;
			}
			Check(translatedCount > (int)GetRussianTranslations().size() * 4 / 5, ("most texts are translated: " + code).c_str());
			Check(wrongCount == 0, ("numbers and spaces of the texts: " + code).c_str());
			Check(hasBrokenQuestionMarks == false, ("no broken question marks in translations: " + code).c_str());
		}

		Check(Language::Set(Language::automaticCode, false) && Language::IsAutomatic() && Language::GetCode() == Language::GetSystemCode(), "the language of Windows");
		Check(Language::Set(L"ar", false) && Language::IsRightToLeft(), "Arabic runs from right to left");
		Check(Language::Set(L"en", false) && Language::IsRightToLeft() == false, "English doesn't");
	}

	static void TestLaunchOptions()
	{
		LaunchOptions options;
		Check(ParseLaunchOptions({}, options) && options.arguments.empty() && options.language.empty() && options.theme == LaunchOptions::ThemeChoice::Default && options.noGpu == false && options.maximized == false && options.help == false && options.version == false, "an empty command line opens the start screen");
		Check(ParseLaunchOptions({ L"--language", L"ru", L"my.qcproj" }, options) && options.language == L"ru" && options.arguments.size() == 1 && options.arguments[0] == L"my.qcproj", "a language before a project");
		Check(ParseLaunchOptions({ L"--no-gpu", L"--theme", L"BLACK", L"--maximized", L"--language", L"auto", L"--editor", L"a.mp4", L"b.mp4" }, options) && options.noGpu && options.theme == LaunchOptions::ThemeChoice::Black && options.maximized && options.language == L"auto" && options.arguments.size() == 3 && options.arguments[0] == L"--editor" && options.arguments[2] == L"b.mp4", "several switches before a command");
		Check(ParseLaunchOptions({ L"--no-hwaccel", L"--software", L"--theme", L"dark" }, options) && options.noGpu && options.theme == LaunchOptions::ThemeChoice::Dark, "the other names of the software mode");
		Check(ParseLaunchOptions({ L"--language-template", L"sv.txt" }, options) && options.language.empty() && options.arguments.size() == 2 && options.arguments[0] == L"--language-template", "the template command is not a language switch");
		Check(ParseLaunchOptions({ L"--language" }, options) == false && options.error.empty() == false, "a language switch needs a code");
		Check(ParseLaunchOptions({ L"--language", L"..\\secret" }, options) == false, "a language code cannot be a path");
		Check(ParseLaunchOptions({ L"--theme", L"neon" }, options) == false && options.error.empty() == false, "an unknown theme is an error");
		Check(ParseLaunchOptions({ L"--editor", L"--help" }, options) && options.help, "help wins over a command");
		Check(ParseLaunchOptions({ L"-h" }, options) && options.help && ParseLaunchOptions({ L"/?" }, options) && options.help, "the short names of help");
		Check(ParseLaunchOptions({ L"--version" }, options) && options.version && ParseLaunchOptions({ L"--list-languages" }, options) && options.listLanguages && options.arguments.empty(), "the version and the language list");
	}

	/* The player can only be as fast as the clock of the window. */
	static void TestFrameClock()
	{
		using namespace LightWinUI3;

		Window window;
		window.Create(L"Clock", 320, 200);
		for (int rate : { 60, 144, 240 })
		{
			int count = 0;
			double start = Animator::PreciseClock();
			int token = 0;
			Animator::Subscribe(&token, [&]()
			{
				count++;
				if (Animator::PreciseClock() - start >= 1000.0)
				{
					Animator::Unsubscribe(&token);
					PostQuitMessage(0);
				}
			});
			Animator::SetWantedRate(&token, rate);
			window.Run();
			double reached = count * 1000.0 / (Animator::PreciseClock() - start);
			Check(reached > rate * 0.9 && reached < rate * 1.1, "the clock of the window ticks " + std::to_string(rate) + " times a second", reached);
		}
		Check(Animator::GetWantedRate() == 0, "it rests afterwards");
	}
}




void QuickCut::Tests::TestTools()
{
	TestCaptions();
	TestTranslator();
	TestAgents();
	TestUpdates();
	TestFiles();
	TestLanguages();
	TestLaunchOptions();
	TestFrameClock();
}
