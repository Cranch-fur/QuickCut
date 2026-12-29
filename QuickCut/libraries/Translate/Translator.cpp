/*
	The program QuickCut starts to translate subtitles. It's a small shell around the translator of Firefox (Bergamot by Mozilla and others, MPL 2.0).

	Translator.exe text.txt result.txt en-de               English to German, with the model in the folder en-de
	Translator.exe text.txt result.txt de-en en-fr         German to French by way of English

	It runs in the folder of the models. The text has one sentence per line (UTF-8), the result one line for each of them:
	translation TAB a:b=c:d a:b=c:d ...
	c:d is a piece of the translation, a:b the piece of the text it comes from, both as positions in bytes. An empty line stays empty.
	While it works it says how many lines are done.
*/
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "translator/parser.h"
#include "translator/response.h"
#include "translator/response_options.h"
#include "translator/service.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

using namespace marian::bergamot;






/* The files of a model are named after what's in them: model.*, lex.* and one vocabulary, or one for each of the two languages. */
static std::string FindFile(const std::string& folder, const std::string& start)
{
	std::string found;
	if (DIR* directory = opendir(folder.c_str()))
	{
		while (dirent* entry = readdir(directory))
		{
			std::string name = entry->d_name;
			if (name.compare(0, start.size(), start) == 0)
				found = folder + "/" + name;
		}
		closedir(directory);
	}
	return found;
}

static std::shared_ptr<TranslationModel> LoadModel(const std::string& folder)
{
	std::string model = FindFile(folder, "model.");
	std::string shortlist = FindFile(folder, "lex.");
	std::string sourceWords = FindFile(folder, "vocab.");
	std::string targetWords = sourceWords;
	if (sourceWords.empty())
	{
		sourceWords = FindFile(folder, "srcvocab.");
		targetWords = FindFile(folder, "trgvocab.");
	}

	if (model.empty() || shortlist.empty() || sourceWords.empty() || targetWords.empty())
	{
		std::cerr << "There's no model in " << folder << std::endl;
		return nullptr;
	}

	std::string config =
		"models: [" + model + "]\n"
		"vocabs: [" + sourceWords + ", " + targetWords + "]\n"
		"shortlist: [" + shortlist + ", false]\n"
		"beam-size: 1\n"
		"normalize: 1.0\n"
		"word-penalty: 0\n"
		"max-length-break: 128\n"
		"mini-batch-words: 1024\n"
		"workspace: 128\n"
		"max-length-factor: 2.0\n"
		"skip-cost: true\n"
		"cpu-threads: 0\n"
		"quiet: true\n"
		"quiet-translation: true\n"
		"gemm-precision: int8shiftAlphaAll\n"
		"ssplit-mode: sentence\n"
		"alignment: soft\n";
	return marian::New<TranslationModel>(parseOptionsFromString(config), 1);
}




/* Every piece of the translation with the piece of the text it comes from most likely. */
static void WriteAnswer(FILE* file, const Response& response)
{
	std::string line = response.target.text;
	for (char& letter : line)
	{
		if (letter == '\t' || letter == '\n' || letter == '\r')
			letter = ' ';
	}
	line += '\t';

	for (size_t sentence = 0; sentence < response.alignments.size(); sentence++)
	{
		const std::vector<std::vector<float>>& alignment = response.alignments[sentence];
		size_t sourceCount = response.source.numWords(sentence);
		size_t targetCount = response.target.numWords(sentence);
		for (size_t t = 0; t < std::min(alignment.size(), targetCount); t++)
		{
			size_t best = 0;
			for (size_t s = 1; s < std::min(alignment[t].size(), sourceCount); s++)
			{
				if (alignment[t][s] > alignment[t][best])
					best = s;
			}

			if (sourceCount == 0)
				continue;

			ByteRange from = response.source.wordAsByteRange(sentence, best);
			ByteRange to = response.target.wordAsByteRange(sentence, t);
			if (from.end > from.begin && to.end > to.begin)
				line += std::to_string(from.begin) + ":" + std::to_string(from.end) + "=" + std::to_string(to.begin) + ":" + std::to_string(to.end) + " ";
		}
	}

	line += '\n';
	fwrite(line.data(), 1, line.size(), file);
}

/* The paths can have letters of any language in them, main only gets those of the computer's own. */
static FILE* OpenFile(int index, char* argv[], bool isWritten)
{
#ifdef _WIN32
	(void)argv;
	int count = 0;
	wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
	FILE* file = arguments != nullptr && index < count ? _wfopen(arguments[index], isWritten ? L"wb" : L"rb") : nullptr;
	LocalFree(arguments);
	return file;
#else
	return fopen(argv[index], isWritten ? "wb" : "rb");
#endif
}

static bool ReadLine(FILE* file, std::string& line)
{
	line.clear();
	int letter = 0;
	while ((letter = fgetc(file)) != EOF && letter != '\n')
	{
		if (letter != '\r')
			line += (char)letter;
	}
	return letter != EOF || line.empty() == false;
}

int main(int argc, char* argv[])
{
	if (argc < 4 || argc > 5)
	{
		std::cerr << "Translator.exe text.txt result.txt en-de, or Translator.exe text.txt result.txt de-en en-fr" << std::endl;
		return 2;
	}

	std::shared_ptr<TranslationModel> first = LoadModel(argv[3]);
	std::shared_ptr<TranslationModel> second = argc > 4 ? LoadModel(argv[4]) : nullptr;
	FILE* input = OpenFile(1, argv, false);
	FILE* output = OpenFile(2, argv, true);
	if (first == nullptr || (argc > 4 && second == nullptr) || input == nullptr || output == nullptr)
		return 3;


	/* A few lines at a time: that's a lot faster than one by one, and QuickCut still sees the progress. */
	const size_t groupSize = 16;
	BlockingService service(BlockingService::Config{});
	ResponseOptions options;
	options.alignment = true;

	size_t doneCount = 0;
	bool isAtEnd = false;
	while (isAtEnd == false)
	{
		std::vector<std::string> lines;
		std::string line;
		while (lines.size() < groupSize && isAtEnd == false)
		{
			if (ReadLine(input, line))
				lines.push_back(line);
			else
				isAtEnd = true;
		}
		if (lines.empty())
			break;

		doneCount += lines.size();
		std::vector<ResponseOptions> allOptions(lines.size(), options);
		std::vector<Response> answers = second != nullptr ?
			service.pivotMultiple(first, second, std::move(lines), allOptions) :
			service.translateMultiple(first, std::move(lines), allOptions);
		for (const Response& answer : answers)
			WriteAnswer(output, answer);
		printf("done %d\n", (int)doneCount);
		fflush(stdout);
	}

	fclose(input);
	return fclose(output) == 0 ? 0 : 4;
}
