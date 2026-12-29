#pragma once
#include <memory>
#include <string>
#include <vector>

#include "ClipSettings.h"
#include "FrameMotion.h"
#include "UpscaleLibraries.h"






/*
	Enlarges the pictures of a clip, for the player, for paused pictures and for the export alike.
	Between the ways that work everywhere and those that need a certain card there's always a way back: when the card can't, Lanczos is used and the panel says why.
*/
namespace QuickCut
{
	const wchar_t* GetUpscaleMethodName(UpscaleMethod method); // English, for Tr.
	const wchar_t* GetUpscaleInputName(UpscaleInput input);

	enum class UpscaleState
	{
		Unknown,      // It's still found out.
		Ready,
		NeedsLibrary, // It has to be downloaded.
		Unsupported,
		Blocked,      // The program ended while it was used for the first time.
	};




	/* What the settings panel says about the methods. */
	namespace UpscaleStatus
	{
		/* False for the ways that work everywhere. */
		bool NeedsLibrary(UpscaleMethod method, UpscaleLibrary& library);

		/* Never waits: the first question starts a thread that asks the card. The text is an explanation or the version. */
		UpscaleState Get(UpscaleMethod method, std::wstring& text);
		UpscaleState GetForFrames(std::wstring& text);

		/* The answer that's needed right now, for the threads that make the pictures. */
		bool IsReady(UpscaleMethod method);
		bool AreFramesReady();

		/* A number that changes with every new answer, so the panel knows when to look again. */
		int GetAnswerCount();

		/* After a download, or when the user wants to try a blocked one again. */
		void Forget();

		/* Waits for the thread. When the program ends. */
		void Stop();
	}




	/* The pictures of one clip, one after the other. */
	class FrameEnhancer
	{
	private:
		struct Sessions;

		ClipSettings settings;
		int sourceWidth = 0;
		int sourceHeight = 0;
		int width = 0;
		int height = 0;
		float milliseconds = 33.3f;
		std::unique_ptr<Sessions> sessions;

		bool RunOnCard(const std::vector<BYTE>& pixels, std::vector<BYTE>& result);


	public:
		FrameEnhancer(const ClipSettings& settings, int sourceWidth, int sourceHeight, int width, int height, double frameRate);
		~FrameEnhancer();
		FrameEnhancer(const FrameEnhancer&) = delete;
		FrameEnhancer& operator=(const FrameEnhancer&) = delete;

		/* The size the file has to be decoded in for a result of this size. False when there's nothing to do. */
		static bool GetSourceSize(const ClipSettings& settings, int fileWidth, int fileHeight, int width, int height, int& sourceWidth, int& sourceHeight);

		/* The same for the player and the cache. The picture is never made smaller than the player itself. */
		static bool GetPreviewSourceSize(const ClipSettings& settings, int fileWidth, int fileHeight, int width, int height, int& sourceWidth, int& sourceHeight);

		/* Enlarges the pixels where they are. A pause means that the picture isn't the next one but stands alone. */
		void Enhance(std::vector<BYTE>& pixels, bool isAlone = false);

		/* The same with 16 bits per color, for the export in HDR. */
		void Enhance(std::vector<unsigned short>& pixels);

		/* For a paused picture. The last enhancers are kept, because opening one takes longer than using it. */
		static void EnhanceAlone(const ClipSettings& settings, std::vector<BYTE>& pixels, int sourceWidth, int sourceHeight, int width, int height);

		/* Whether new pictures fit between those of the file: the video needs at least twice as many as the clip has. */
		static bool CanDouble(const ClipSettings& settings, double fileFrameRate, double speed, double frameRate);
	};




	/* The picture between the last one and this one. */
	class FrameDoubler
	{
	private:
		struct Session;

		int width = 0;
		int height = 0;
		float milliseconds = 33.3f;
		std::vector<BYTE> last;
		std::unique_ptr<Session> session;


	public:
		FrameDoubler(int width, int height, double frameRate);
		~FrameDoubler();
		FrameDoubler(const FrameDoubler&) = delete;
		FrameDoubler& operator=(const FrameDoubler&) = delete;

		/* The first picture has none before it, false then. After a cut the last picture is repeated. */
		bool Double(const std::vector<BYTE>& pixels, std::vector<BYTE>& between);
	};
}
