#pragma once
#include <string>
#include <vector>






/* The voices Windows can read texts with, and recordings of them. */
namespace QuickCut
{
	struct SpeechVoice
	{
		std::wstring id;
		std::wstring name;
		std::wstring language; // Its name in the language of Windows.
		bool isFemale = false;
	};

	/* Looked up once. */
	const std::vector<SpeechVoice>& GetSpeechVoices();

	/* Writes a WAV file, takes a moment. The speed is a factor, the pitch goes from -10 to 10. */
	bool CreateSpeech(const std::wstring& text, const std::wstring& voice, float speed, float pitch, const std::wstring& path);
}
