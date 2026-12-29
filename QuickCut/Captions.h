#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "Media.h"






/*
	Writes subtitles down from what's said in a video. The speech recognition is whisper.cpp, a free program that works without the internet:
	it and the fast model come with the program. What isn't there is downloaded once after the user has agreed.
*/
namespace QuickCut
{
	struct CaptionModel
	{
		const wchar_t* name;  // English, for Tr.
		const wchar_t* file;
		int megabytes;
	};

	const std::vector<CaptionModel>& GetCaptionModels();

	struct CaptionLanguage
	{
		std::wstring code;    // "auto" for the first one.
		std::wstring name;
	};

	const std::vector<CaptionLanguage>& GetCaptionLanguages();




	struct CaptionWord
	{
		double startSeconds = 0.0;
		double endSeconds = 0.0;
		std::wstring text;
	};




	struct Caption
	{
		double startSeconds = 0.0;
		double endSeconds = 0.0;
		std::wstring text;
		std::vector<CaptionWord> words; // As they're separated by spaces. Empty = nobody knows when they were said.
	};




	struct CaptionRequest
	{
		std::vector<MediaExportSound> sounds; // The places are those of the timeline.
		double totalSeconds = 0.0;
		bool isTextWanted = true;             // Otherwise only the times are looked for, that needs nothing but FFmpeg.
		int model = 1;
		std::wstring language = L"auto";
		int longestLine = 42;                 // Letters.
	};

	/* What still has to be downloaded for a model, in megabytes. 0 = everything is here. */
	int GetMissingCaptionMegabytes(int model);

	/* Takes minutes, so it runs in a thread of its own. The error is in the language of the program. */
	bool CreateCaptions(const CaptionRequest& request, std::vector<Caption>& captions, std::wstring& error, const std::atomic<bool>& isCanceled, const std::function<void(const std::wstring&, float)>& onProgress);

	/* The report whisper writes with every word in it. */
	bool ParseCaptionReport(const std::string& report, std::vector<Caption>& captions);

	/* Cuts long captions between words. A part has the time of its words, or its share when nobody knows them. */
	std::vector<Caption> SplitCaptions(const std::vector<Caption>& captions, int longestLine);
}
