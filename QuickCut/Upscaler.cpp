#include "Upscaler.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>

#include "Language.h"
#include "PictureScaling.h"
#include "Settings.h"
#include "UpscaleCard.h"






const wchar_t* QuickCut::GetUpscaleMethodName(UpscaleMethod method)
{
	static const wchar_t* const names[(int)UpscaleMethod::Count] = { L"Off", L"Nearest pixel", L"Bilinear", L"Bicubic", L"Lanczos", L"FSR 1 (any computer)", L"FSR 2", L"FSR 3.1", L"FSR 4 (Radeon)", L"XeSS", L"DLSS (GeForce RTX)", L"DLSS for video: RTX Video (GeForce RTX)", L"Intel Video Super Resolution" };
	return names[(int)method];
}

const wchar_t* QuickCut::GetUpscaleInputName(UpscaleInput input)
{
	static const wchar_t* const names[(int)UpscaleInput::Count] = { L"Size of the file", L"Same size, only cleaner", L"Quality (67 %)", L"Balanced (59 %)", L"Performance (50 %)", L"Ultra performance (33 %)" };
	return names[(int)input];
}




namespace QuickCut
{
	/* The last number is the one of the frame generation. */
	static constexpr int questionCount = (int)UpscaleMethod::Count + 1;

	struct Answer
	{
		UpscaleState state = UpscaleState::Unknown;
		std::wstring text;
	};

	static std::mutex answerMutex;
	static Answer answers[questionCount];
	static bool areWanted[questionCount] = {};
	static std::atomic<int> answerCount{ 0 };
	static std::thread answerThread;
	static bool isAnswering = false;

	static bool ToCardUpscaler(UpscaleMethod method, CardUpscaler& upscaler)
	{
		if (method < UpscaleMethod::Fsr2 || method >= UpscaleMethod::Count)
			return false;

		upscaler = (CardUpscaler)((int)method - (int)UpscaleMethod::Fsr2);
		return true;
	}

	/*
		A foreign library can take the whole program with it. So its number is written down before it's used for the first time and removed when that went well.
		When it's still there at the next start, it's left alone until the user wants to try it again.
	*/
	static int GetBlocked()
	{
		static const int blocked = []()
		{
			std::wstring text = Settings::GetText(L"upscalerTrial");
			return text.empty() ? -1 : _wtoi(text.c_str());
		}();
		return blocked;
	}

	static std::atomic<bool> isUnblocked{ false };

	class Trial
	{
	private:
		static inline std::mutex trialMutex;
		std::lock_guard<std::mutex> lock;


	public:
		explicit Trial(int question) : lock(trialMutex)
		{
			GetBlocked();
			Settings::SetText(L"upscalerTrial", std::to_wstring(question));
		}

		~Trial()
		{
			Settings::SetText(L"upscalerTrial", L"");
		}
	};

	static bool FindLibrary(int question, UpscaleLibrary& library)
	{
		if (question == (int)UpscaleMethod::Count)
		{
			library = UpscaleLibrary::FsrFrames;
			return true;
		}
		return UpscaleStatus::NeedsLibrary((UpscaleMethod)question, library);
	}

	/* Asks the card, which can take some seconds. */
	static Answer FindAnswer(int question)
	{
		{
			std::lock_guard<std::mutex> lock(answerMutex);
			if (answers[question].state != UpscaleState::Unknown)
				return answers[question];
		}

		Answer answer;
		CardUpscaler upscaler = CardUpscaler::Fsr2;
		UpscaleLibrary library = UpscaleLibrary::Fsr;
		bool isForFrames = question == (int)UpscaleMethod::Count;
		if (isForFrames == false && ToCardUpscaler((UpscaleMethod)question, upscaler) == false)
			answer.state = UpscaleState::Ready;
		else if (FindLibrary(question, library) && UpscaleLibraries::IsThere(library) == false)
		{
			answer.state = UpscaleState::NeedsLibrary;
			answer.text = std::to_wstring(UpscaleLibraries::GetMegabytes(library)) + L" MB";
		}
		else if (GetBlocked() == question && isUnblocked.load() == false)
		{
			answer.state = UpscaleState::Blocked;
			answer.text = Tr(L"QuickCut was closed unexpectedly while this was used for the first time, so it was turned off.");
		}
		else
		{
			Trial trial(question);
			bool isSupported = isForFrames ? UpscaleCard::CanGenerate(answer.text) : UpscaleCard::IsSupported(upscaler, answer.text);
			if (isSupported)
			{
				/* A small picture shows whether it really works. */
				const int side = 128;
				std::vector<BYTE> pixels((size_t)side * side * 4, 128);
				std::vector<BYTE> result;
				std::unique_ptr<CardSession> session = isForFrames ? UpscaleCard::OpenGenerator(side, side) : UpscaleCard::Open(upscaler, side, side, side * 2, side * 2, 0, 0.0f);
				isSupported = session != nullptr && session->Run(pixels, MotionField(), true, 33.3f, result);
				if (isSupported == false)
					answer.text = Tr(L"The card couldn't make a test picture.");
			}
			answer.state = isSupported ? UpscaleState::Ready : UpscaleState::Unsupported;
			if (isSupported)
			{
				std::wstring version = isForFrames ? L"" : UpscaleCard::GetVersion(upscaler);
				answer.text = UpscaleCard::GetCardName() + (version.empty() ? L"" : L", " + version);
			}
		}

		std::lock_guard<std::mutex> lock(answerMutex);
		answers[question] = answer;
		answerCount++;
		return answer;
	}

	static void AnswerQuestions()
	{
		for (;;)
		{
			int question = -1;
			{
				std::lock_guard<std::mutex> lock(answerMutex);
				for (int i = 0; i < questionCount && question < 0; i++)
				{
					if (areWanted[i])
						question = i, areWanted[i] = false;
				}
				if (question < 0)
				{
					isAnswering = false;
					return;
				}
			}
			FindAnswer(question);
		}
	}

	static UpscaleState GetAnswer(int question, std::wstring& text)
	{
		std::thread finished;
		std::lock_guard<std::mutex> lock(answerMutex);
		text = answers[question].text;
		if (answers[question].state == UpscaleState::Unknown)
		{
			areWanted[question] = true;
			if (isAnswering == false)
			{
				/* The thread before this one has nothing left to do, so this takes no time. */
				if (answerThread.joinable())
					answerThread.join();
				isAnswering = true;
				answerThread = std::thread(AnswerQuestions);
			}
		}
		return answers[question].state;
	}
}




bool QuickCut::UpscaleStatus::NeedsLibrary(UpscaleMethod method, UpscaleLibrary& library)
{
	switch (method)
	{
		case UpscaleMethod::Fsr2:
		case UpscaleMethod::Fsr3:
		case UpscaleMethod::Fsr4: library = UpscaleLibrary::Fsr; return true;
		case UpscaleMethod::Xess: library = UpscaleLibrary::Xess; return true;
		case UpscaleMethod::Dlss: library = UpscaleLibrary::Dlss; return true;
		default: return false;
	}
}

QuickCut::UpscaleState QuickCut::UpscaleStatus::Get(UpscaleMethod method, std::wstring& text)
{
	return GetAnswer((int)method, text);
}

QuickCut::UpscaleState QuickCut::UpscaleStatus::GetForFrames(std::wstring& text)
{
	return GetAnswer((int)UpscaleMethod::Count, text);
}

bool QuickCut::UpscaleStatus::IsReady(UpscaleMethod method)
{
	return FindAnswer((int)method).state == UpscaleState::Ready;
}

bool QuickCut::UpscaleStatus::AreFramesReady()
{
	return FindAnswer((int)UpscaleMethod::Count).state == UpscaleState::Ready;
}

int QuickCut::UpscaleStatus::GetAnswerCount()
{
	return answerCount.load();
}

void QuickCut::UpscaleStatus::Forget()
{
	isUnblocked = true;
	UpscaleCard::Forget();
	std::lock_guard<std::mutex> lock(answerMutex);
	for (Answer& answer : answers)
		answer = Answer();
	answerCount++;
}

void QuickCut::UpscaleStatus::Stop()
{
	std::thread thread;
	{
		std::lock_guard<std::mutex> lock(answerMutex);
		for (bool& isWanted : areWanted)
			isWanted = false;
		thread.swap(answerThread);
	}
	if (thread.joinable())
		thread.join();
}




struct QuickCut::FrameEnhancer::Sessions
{
	std::unique_ptr<CardSession> card;
	int cardWidth = 0;
	int cardHeight = 0;
	bool isTried = false;
	bool isBroken = false;
	MotionFinder finder;
	MotionField motion;
};

QuickCut::FrameEnhancer::FrameEnhancer(const ClipSettings& settings, int sourceWidth, int sourceHeight, int width, int height, double frameRate) : settings(settings), sourceWidth(sourceWidth), sourceHeight(sourceHeight), width(width), height(height), milliseconds((float)(1000.0 / std::max(1.0, frameRate))), sessions(std::make_unique<Sessions>())
{
}

QuickCut::FrameEnhancer::~FrameEnhancer()
{
}

bool QuickCut::FrameEnhancer::GetSourceSize(const ClipSettings& settings, int fileWidth, int fileHeight, int width, int height, int& sourceWidth, int& sourceHeight)
{
	sourceWidth = width;
	sourceHeight = height;
	if (fileWidth <= 0 || fileHeight <= 0 || width < 64 || height < 64)
		return false;
	if (settings.upscaler == UpscaleMethod::None)
		return settings.IsSharpened();

	static const double ratios[(int)UpscaleInput::Count] = { 1.0, 1.0, 1.5, 1.7, 2.0, 3.0 };
	double part = 1.0 / ratios[(int)settings.upscaleInput];
	double file = std::max((double)fileWidth / width, (double)fileHeight / height);
	if (settings.upscaleInput != UpscaleInput::Native)
		part = std::min(part, file);
	if (part > 0.96 && settings.upscaleInput != UpscaleInput::Native)
		return settings.IsSharpened();

	/* The scalers without any knowledge can't do anything for a picture that already has its size. */
	if (settings.upscaleInput == UpscaleInput::Native && settings.upscaler < UpscaleMethod::Fsr2)
		return settings.IsSharpened();
	sourceWidth = std::max(32, std::min(width, (int)std::lround(width * part / 2.0) * 2));
	sourceHeight = std::max(32, std::min(height, (int)std::lround(height * part / 2.0) * 2));
	return true;
}

/* At the size of the player the picture must not become smaller than the player: the card cleans it up at that very size. */
bool QuickCut::FrameEnhancer::GetPreviewSourceSize(const ClipSettings& settings, int fileWidth, int fileHeight, int width, int height, int& sourceWidth, int& sourceHeight)
{
	if (settings.upscaler != UpscaleMethod::None && settings.upscaleInput != UpscaleInput::Auto && fileWidth > 0 && fileHeight > 0 && width >= 64 && height >= 64)
	{
		sourceWidth = width;
		sourceHeight = height;
		return true;
	}
	return GetSourceSize(settings, fileWidth, fileHeight, width, height, sourceWidth, sourceHeight);
}

/* The libraries enlarge a picture up to three times. Lanczos does the rest. */
bool QuickCut::FrameEnhancer::RunOnCard(const std::vector<BYTE>& pixels, std::vector<BYTE>& result)
{
	CardUpscaler upscaler = CardUpscaler::Fsr2;
	Sessions& now = *sessions;
	if (ToCardUpscaler(settings.upscaler, upscaler) == false || now.isBroken)
		return false;

	if (now.isTried == false)
	{
		now.isTried = true;
		now.cardWidth = std::min(width, sourceWidth * 3);
		now.cardHeight = std::min(height, sourceHeight * 3);
		if (UpscaleStatus::IsReady(settings.upscaler))
			now.card = UpscaleCard::Open(upscaler, sourceWidth, sourceHeight, now.cardWidth, now.cardHeight, settings.upscaleModel, settings.sharpener == PictureSharpener::Rcas ? settings.upscaleSharpness / 100.0f : 0.0f);
	}
	if (now.card != nullptr && now.card->Run(pixels, now.motion, now.motion.isCut, milliseconds, result))
		return true;

	now.card.reset();
	now.isBroken = true;
	return false;
}

void QuickCut::FrameEnhancer::Enhance(std::vector<BYTE>& pixels, bool isAlone)
{
	if (pixels.size() < (size_t)sourceWidth * sourceHeight * 4)
		return;

	std::vector<BYTE> result;
	bool isDone = false;
	bool isSharp = false;
	bool isCleaned = settings.upscaler >= UpscaleMethod::Fsr2 && settings.upscaleInput != UpscaleInput::Auto;
	if (settings.upscaler == UpscaleMethod::None || (sourceWidth == width && sourceHeight == height && isCleaned == false))
	{
		/* It has its size already and is only sharpened. */
		result.swap(pixels);
		isDone = true;
	}
	else if (settings.upscaler >= UpscaleMethod::Fsr2 && sessions->isBroken == false)
	{
		bool isForDriver = settings.upscaler == UpscaleMethod::NvidiaVideo || settings.upscaler == UpscaleMethod::IntelVideo;
		if (isAlone)
			sessions->finder.Reset();

		/* The card works best on the picture it gets; the same one repeated doesn't make it better. */
		if (isForDriver == false)
			sessions->finder.Find(pixels, sourceWidth, sourceHeight, sessions->motion);
		isDone = RunOnCard(pixels, result);
		if (isDone && (sessions->cardWidth != width || sessions->cardHeight != height))
		{
			std::vector<BYTE> larger;
			ScalePicture(ScalingKernel::Lanczos, result, sessions->cardWidth, sessions->cardHeight, larger, width, height);
			result.swap(larger);
		}
		isSharp = isDone && settings.upscaler <= UpscaleMethod::Fsr4 && settings.sharpener == PictureSharpener::Rcas;
	}
	if (isDone == false)
	{
		if (sourceWidth == width && sourceHeight == height)
			result.swap(pixels); // It already has its size, so only sharpening can change it.
		else if (settings.upscaler == UpscaleMethod::Fsr1)
			ScalePictureFsr1(pixels, sourceWidth, sourceHeight, result, width, height);
		else
		{
			ScalingKernel kernel = settings.upscaler == UpscaleMethod::Nearest ? ScalingKernel::Nearest : settings.upscaler == UpscaleMethod::Bilinear ? ScalingKernel::Bilinear : settings.upscaler == UpscaleMethod::Bicubic ? ScalingKernel::Bicubic : ScalingKernel::Lanczos;
			ScalePicture(kernel, pixels, sourceWidth, sourceHeight, result, width, height);
		}
	}

	/* FSR brings RCAS along. */
	if (settings.sharpener == PictureSharpener::Cas)
		SharpenPictureCas(result, width, height, settings.upscaleSharpness / 100.0f);
	else if (isSharp == false)
		SharpenPicture(result, width, height, settings.upscaleSharpness / 100.0f);
	pixels.swap(result);
}

/*
	The upscalers work with 8 bits, which isn't enough for the soft gradients of HDR. So the picture itself is enlarged with all its bits,
	and only the details that the upscaler has found or sharpened are added. A single step of 8 bits is rounding, not a detail.
*/
void QuickCut::FrameEnhancer::Enhance(std::vector<unsigned short>& pixels)
{
	size_t count = (size_t)sourceWidth * sourceHeight * 4;
	if (pixels.size() < count)
		return;

	std::vector<BYTE> detailed(count);
	for (size_t i = 0; i < count; i++)
		detailed[i] = (BYTE)((pixels[i] + 128) / 257);
	bool isResized = sourceWidth != width || sourceHeight != height;
	ScalingKernel kernel = settings.upscaler == UpscaleMethod::Nearest ? ScalingKernel::Nearest : settings.upscaler == UpscaleMethod::Bilinear ? ScalingKernel::Bilinear : settings.upscaler == UpscaleMethod::Bicubic ? ScalingKernel::Bicubic : ScalingKernel::Lanczos;
	std::vector<BYTE> plain = detailed;
	if (isResized)
	{
		std::vector<BYTE> larger;
		ScalePicture(kernel, plain, sourceWidth, sourceHeight, larger, width, height);
		plain.swap(larger);
		std::vector<unsigned short> deep;
		ScalePicture(kernel, pixels, sourceWidth, sourceHeight, deep, width, height);
		pixels.swap(deep);
	}
	Enhance(detailed);

	size_t size = std::min(pixels.size(), std::min(plain.size(), detailed.size()));
	for (size_t i = 0; i < size; i++)
	{
		int difference = (int)detailed[i] - plain[i];
		if (difference > 1 || difference < -1)
			pixels[i] = (unsigned short)std::max(0, std::min(65535, pixels[i] + difference * 257));
	}
}

void QuickCut::FrameEnhancer::EnhanceAlone(const ClipSettings& settings, std::vector<BYTE>& pixels, int sourceWidth, int sourceHeight, int width, int height)
{
	struct Kept
	{
		std::wstring key;
		std::unique_ptr<FrameEnhancer> enhancer;
	};

	static std::mutex mutex;
	static std::vector<Kept>& kept = *new std::vector<Kept>();
	std::wstring key = std::to_wstring((int)settings.upscaler) + L"|" + std::to_wstring(settings.upscaleModel) + L"|" + std::to_wstring((int)settings.sharpener) + L"|" + std::to_wstring(settings.upscaleSharpness) + L"|" + std::to_wstring(sourceWidth) + L"x" + std::to_wstring(sourceHeight) + L"|" + std::to_wstring(width) + L"x" + std::to_wstring(height);
	std::lock_guard<std::mutex> lock(mutex);
	auto found = std::find_if(kept.begin(), kept.end(), [&key](const Kept& entry) { return entry.key == key; });
	if (found == kept.end() || found->enhancer->sessions->isBroken)
	{
		if (found != kept.end())
			kept.erase(found);
		if (kept.size() >= 2)
			kept.erase(kept.begin());
		kept.push_back({ key, std::make_unique<FrameEnhancer>(settings, sourceWidth, sourceHeight, width, height, 30.0) });
		found = std::prev(kept.end());
	}
	found->enhancer->Enhance(pixels, true);
}

bool QuickCut::FrameEnhancer::CanDouble(const ClipSettings& settings, double fileFrameRate, double speed, double frameRate)
{
	return settings.areFramesGenerated && fileFrameRate >= 1.0 && settings.speedCurve == SpeedCurve::None && fileFrameRate * std::max(0.05, speed) * 2.0 <= frameRate * 1.02;
}




struct QuickCut::FrameDoubler::Session
{
	std::unique_ptr<CardSession> card;
	bool isTried = false;
	MotionFinder finder;
	MotionField motion;
};

QuickCut::FrameDoubler::FrameDoubler(int width, int height, double frameRate) : width(width), height(height), milliseconds((float)(1000.0 / std::max(1.0, frameRate))), session(std::make_unique<Session>())
{
}

QuickCut::FrameDoubler::~FrameDoubler()
{
}

bool QuickCut::FrameDoubler::Double(const std::vector<BYTE>& pixels, std::vector<BYTE>& between)
{
	Session& now = *session;
	if (now.isTried == false)
	{
		now.isTried = true;
		if (UpscaleStatus::AreFramesReady())
			now.card = UpscaleCard::OpenGenerator(width, height);
	}

	bool isFirst = last.empty();
	bool isMade = false;
	if (now.card != nullptr)
	{
		now.finder.Find(pixels, width, height, now.motion);
		isMade = now.card->Run(pixels, now.motion, now.motion.isCut, milliseconds, between);
		if (isMade == false)
			now.card.reset();
		isMade = isMade && now.motion.isCut == false;
	}
	if (isMade == false && isFirst == false)
		between = last;
	last = pixels;
	return isFirst == false;
}
