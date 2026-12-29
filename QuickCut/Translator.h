#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "Captions.h"






/*
	Translates subtitles with the translator of Firefox. It and its languages come with the program (libraries\Translate), so nothing is sent anywhere.
	Every folder there, such as en-de, holds one direction. Between two languages that have no folder of their own the way goes through English.
*/
namespace QuickCut
{
	namespace Translator
	{
		/* The codes of the languages it can translate from and to. Nothing when the translator isn't there. */
		std::vector<std::wstring> GetSourceLanguages();
		std::vector<std::wstring> GetTargetLanguages(const std::wstring& from);
		bool CanTranslate(const std::wstring& from, const std::wstring& to);
		std::wstring GetLanguageName(const std::wstring& code); // In the language of Windows.

		/* What language a text is in, from its letters and its most usual words. Empty when it isn't clear. */
		std::wstring FindLanguage(const std::wstring& text);

		/*
			The result has as many captions as there were, with the same times. Sentences that run over several captions are translated as a whole
			and divided again where the same thing is said. Takes a while, so it runs in a thread of its own. The error is in the language of the program.
		*/
		bool Translate(const std::vector<Caption>& captions, const std::wstring& from, const std::wstring& to, std::vector<Caption>& result, std::wstring& error, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress);




		/* A sentence out of one or more captions. */
		struct Sentence
		{
			std::wstring text;
			std::vector<std::pair<size_t, int>> starts; // Where in the text which caption begins.

			int GetCaption(size_t place) const;
		};

		/* A piece of the translation and the piece of the text it comes from. */
		struct Link
		{
			size_t from = 0;
			size_t fromEnd = 0;
			size_t to = 0;
			size_t toEnd = 0;
		};

		std::vector<Sentence> JoinCaptions(const std::vector<Caption>& captions);
		std::vector<std::wstring> DivideTranslation(const Sentence& sentence, const std::wstring& translation, const std::vector<Link>& links);

		/* A line of the answer. The places in it are bytes of UTF-8, here they become letters. */
		bool ReadAnswer(const std::string& line, const std::wstring& text, std::wstring& translation, std::vector<Link>& links);
	}
}
