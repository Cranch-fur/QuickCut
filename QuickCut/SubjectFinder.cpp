#include "SubjectFinder.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <memory>
#include <thread>
#include <vector>

#include "Core/Graphics.h"
#include "ThirdParty/onnxruntime/onnxruntime_c_api.h"

#include "ClipRenderer.h"
#include "Downloads.h"
#include "Language.h"






/* This file goes through every pixel of the video. The project compiles it with optimizations in Debug too. */
namespace QuickCut
{
	/* Fixed versions whose contents are known, see the checksums. */
	static const wchar_t* const libraryAddress = L"https://github.com/microsoft/onnxruntime/releases/download/v1.20.1/onnxruntime-win-x64-1.20.1.zip";
	static const char* const libraryChecksum = "78d447051e48bd2e1e778bba378bec4ece11191c9e538cf7b2c4a4565e8f5581";
	static const wchar_t* const libraryEntry = L"onnxruntime-win-x64-1.20.1/lib/onnxruntime.dll";
	static constexpr int libraryMegabytes = 63;

	struct SubjectModel
	{
		const wchar_t* address;
		const char* checksum;
		const wchar_t* file;
		int megabytes;
	};

	static const SubjectModel subjectModels[2] =
	{
		{ L"https://github.com/danielgatis/rembg/releases/download/v0.0.0/silueta.onnx", "75da6c8d2f8096ec743d071951be73b4a8bc7b3e51d9a6625d63644f90ffeedb", L"silueta.onnx", 43 },
		{ L"https://github.com/danielgatis/rembg/releases/download/v0.0.0/u2net_human_seg.onnx", "01eb6a29a5c4d8edb30b56adad9bb3a2a0535338e480724a213e0acfd2d1c73c", L"u2net_human_seg.onnx", 168 },
	};

	static constexpr int maskSide = 320; // The networks look at pictures of this size, whatever their shape.

	static std::wstring GetFolder()
	{
		return GetToolFolder(L"Subject");
	}




	/* One of the networks, ready to be asked. */
	class SubjectNetwork
	{
	private:
		HMODULE library = nullptr;
		const OrtApi* api = nullptr;
		OrtEnv* environment = nullptr;
		OrtSessionOptions* options = nullptr;
		OrtSession* session = nullptr;
		OrtMemoryInfo* memory = nullptr;
		std::string inputName;
		std::string outputName;
		std::vector<float> input;

		bool IsGood(OrtStatus* status) const
		{
			if (status == nullptr)
				return true;

			OutputDebugStringA(this->api->GetErrorMessage(status));
			this->api->ReleaseStatus(status);
			return false;
		}


	public:
		SubjectNetwork() = default;
		SubjectNetwork(const SubjectNetwork&) = delete;
		SubjectNetwork& operator=(const SubjectNetwork&) = delete;

		~SubjectNetwork()
		{
			if (this->api != nullptr)
			{
				if (this->memory != nullptr)
					this->api->ReleaseMemoryInfo(this->memory);
				if (this->session != nullptr)
					this->api->ReleaseSession(this->session);
				if (this->options != nullptr)
					this->api->ReleaseSessionOptions(this->options);
				if (this->environment != nullptr)
					this->api->ReleaseEnv(this->environment);
			}
			if (this->library != nullptr)
				FreeLibrary(this->library);
		}

		/* The whole path is given, because Windows has an older library with the same name. */
		bool Open(SubjectKind kind)
		{
			this->library = LoadLibraryExW(FindToolFile(L"Subject", L"onnxruntime.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
			using GetBase = const OrtApiBase* (ORT_API_CALL*)();
			GetBase getBase = this->library != nullptr ? (GetBase)(void*)GetProcAddress(this->library, "OrtGetApiBase") : nullptr;
			this->api = getBase != nullptr ? getBase()->GetApi(ORT_API_VERSION) : nullptr;
			if (this->api == nullptr)
				return false;

			std::wstring path = FindToolFile(L"Subject", subjectModels[(int)kind].file);
			int threads = std::max(1, std::min(12, (int)std::thread::hardware_concurrency() - 1));
			if (this->IsGood(this->api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "QuickCut", &this->environment)) == false ||
				this->IsGood(this->api->CreateSessionOptions(&this->options)) == false ||
				this->IsGood(this->api->SetIntraOpNumThreads(this->options, threads)) == false ||
				this->IsGood(this->api->SetSessionGraphOptimizationLevel(this->options, ORT_ENABLE_ALL)) == false ||
				this->IsGood(this->api->CreateSession(this->environment, path.c_str(), this->options, &this->session)) == false ||
				this->IsGood(this->api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &this->memory)) == false)
				return false;

			OrtAllocator* allocator = nullptr;
			char* name = nullptr;
			if (this->IsGood(this->api->GetAllocatorWithDefaultOptions(&allocator)) == false || this->IsGood(this->api->SessionGetInputName(this->session, 0, allocator, &name)) == false)
				return false;
			this->inputName = name;
			this->IsGood(this->api->AllocatorFree(allocator, name));
			if (this->IsGood(this->api->SessionGetOutputName(this->session, 0, allocator, &name)) == false)
				return false;
			this->outputName = name;
			this->IsGood(this->api->AllocatorFree(allocator, name));
			return true;
		}

		/* How much every place belongs to the subject, from 0 to 1. The picture is BGRA and has the size of the masks. */
		bool Find(const std::vector<BYTE>& pixels, std::vector<float>& mask)
		{
			const size_t count = (size_t)maskSide * maskSide;
			static const float means[3] = { 0.485f, 0.456f, 0.406f };
			static const float deviations[3] = { 0.229f, 0.224f, 0.225f };
			if (pixels.size() < count * 4)
				return false;

			int brightest = 1;
			for (size_t i = 0; i < count; i++)
				brightest = std::max(brightest, std::max((int)pixels[i * 4], std::max((int)pixels[i * 4 + 1], (int)pixels[i * 4 + 2])));
			this->input.resize(count * 3);
			for (int channel = 0; channel < 3; channel++)
			{
				for (size_t i = 0; i < count; i++)
					this->input[count * channel + i] = (pixels[i * 4 + 2 - channel] / (float)brightest - means[channel]) / deviations[channel];
			}

			const int64_t shape[4] = { 1, 3, maskSide, maskSide };
			const char* inputNames[1] = { this->inputName.c_str() };
			const char* outputNames[1] = { this->outputName.c_str() };
			OrtValue* tensor = nullptr;
			OrtValue* result = nullptr;
			float* values = nullptr;
			bool isDone = this->IsGood(this->api->CreateTensorWithDataAsOrtValue(this->memory, this->input.data(), this->input.size() * sizeof(float), shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &tensor)) &&
				this->IsGood(this->api->Run(this->session, nullptr, inputNames, (const OrtValue* const*)&tensor, 1, outputNames, 1, &result)) &&
				this->IsGood(this->api->GetTensorMutableData(result, (void**)&values));
			if (isDone)
				mask.assign(values, values + count);
			if (result != nullptr)
				this->api->ReleaseValue(result);
			if (tensor != nullptr)
				this->api->ReleaseValue(tensor);
			return isDone;
		}
	};




	static bool Prepare(SubjectKind kind, std::wstring& error, const std::atomic<bool>& isCanceled, const SubjectProgress& onProgress)
	{
		std::wstring folder = GetFolder();
		const SubjectModel& model = subjectModels[(int)kind];
		int missing = GetMissingSubjectMegabytes(kind);
		ULARGE_INTEGER room = {};
		if (missing > 0 && GetDiskFreeSpaceExW(folder.c_str(), &room, nullptr, nullptr) && room.QuadPart / 1048576 < (unsigned long long)missing + 500)
		{
			error = Tr(L"There isn't enough room on the disk for the subject recognition.");
			return false;
		}

		bool isReady = true;
		if (FileExists(FindToolFile(L"Subject", L"onnxruntime.dll")) == false)
		{
			std::wstring archive = folder + L"library.zip";
			std::wstring unpacked = folder + L"onnxruntime-win-x64-1.20.1";
			isReady = DownloadFile(libraryAddress, archive, isCanceled, [&](float part) { onProgress(Tr(L"Downloading the subject recognition"), part); }) &&
				GetFileChecksum(archive) == libraryChecksum &&
				UnpackArchive(archive, folder, libraryEntry, isCanceled) &&
				MoveFileExW((unpacked + L"\\lib\\onnxruntime.dll").c_str(), (folder + L"onnxruntime.dll").c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
			DeleteFileW(archive.c_str());

			/* Without tar everything was unpacked, most of it is of no use here. */
			std::atomic<bool> isNever{ false };
			if (FileExists(unpacked))
				RunHiddenProcess(L"cmd.exe /d /c rd /s /q onnxruntime-win-x64-1.20.1", isNever, nullptr, folder);
		}
		if (isReady && FileExists(FindToolFile(L"Subject", model.file)) == false)
		{
			std::wstring path = folder + model.file + L".new";
			isReady = DownloadFile(model.address, path, isCanceled, [&](float part) { onProgress(Tr(L"Downloading the subject recognition"), part); }) &&
				GetFileChecksum(path) == model.checksum &&
				MoveFileExW(path.c_str(), (folder + model.file).c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
			DeleteFileW(path.c_str());
		}
		if (isReady == false)
			error = Tr(L"The subject recognition couldn't be downloaded. Is the computer connected to the internet?");
		return isReady;
	}

	/* The average of the pixels each new one covers, or the closest ones when the picture gets larger. */
	static void Shrink(const std::vector<BYTE>& pixels, int width, int height, int newWidth, int newHeight, std::vector<BYTE>& result)
	{
		result.resize((size_t)newWidth * newHeight * 4);
		ForEachRow(newHeight, [&](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				int top = (int)((long long)y * height / newHeight);
				int bottom = std::max(top + 1, (int)((long long)(y + 1) * height / newHeight));
				for (int x = 0; x < newWidth; x++)
				{
					int left = (int)((long long)x * width / newWidth);
					int right = std::max(left + 1, (int)((long long)(x + 1) * width / newWidth));
					int sums[3] = {};
					for (int row = top; row < bottom; row++)
					{
						const BYTE* pixel = &pixels[((size_t)row * width + left) * 4];
						for (int column = left; column < right; column++, pixel += 4)
						{
							for (int channel = 0; channel < 3; channel++)
								sums[channel] += pixel[channel];
						}
					}
					int count = (right - left) * (bottom - top);
					BYTE* target = &result[((size_t)y * newWidth + x) * 4];
					for (int channel = 0; channel < 3; channel++)
						target[channel] = (BYTE)(sums[channel] / count);
					target[3] = 255;
				}
			}
		});
	}

	/* A value between the points of a plane, the coordinates go from 0 to 1. */
	static float Sample(const std::vector<float>& plane, int width, int height, float x, float y)
	{
		float px = std::max(0.0f, std::min(width - 1.001f, x * width - 0.5f));
		float py = std::max(0.0f, std::min(height - 1.001f, y * height - 0.5f));
		int left = (int)px;
		int top = (int)py;
		float partX = px - left;
		float partY = py - top;
		const float* row = &plane[(size_t)top * width + left];
		return (row[0] * (1.0f - partX) + row[1] * partX) * (1.0f - partY) + (row[width] * (1.0f - partX) + row[width + 1] * partX) * partY;
	}

	static void BoxBlur(std::vector<float>& plane, int width, int height, int radius)
	{
		std::vector<float> passed(plane.size());
		for (int y = 0; y < height; y++)
		{
			const float* from = &plane[(size_t)y * width];
			double sum = 0.0;
			for (int x = -radius; x <= radius; x++)
				sum += from[std::max(0, std::min(width - 1, x))];
			for (int x = 0; x < width; x++)
			{
				passed[(size_t)y * width + x] = (float)(sum / (radius * 2 + 1));
				sum += from[std::min(width - 1, x + radius + 1)] - from[std::max(0, x - radius)];
			}
		}
		std::vector<double> sums((size_t)width, 0.0);
		for (int y = -radius; y <= radius; y++)
		{
			for (int x = 0; x < width; x++)
				sums[(size_t)x] += passed[(size_t)std::max(0, std::min(height - 1, y)) * width + x];
		}
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				plane[(size_t)y * width + x] = (float)(sums[(size_t)x] / (radius * 2 + 1));
				sums[(size_t)x] += passed[(size_t)std::min(height - 1, y + radius + 1) * width + x] - passed[(size_t)std::max(0, y - radius) * width + x];
			}
		}
	}

	/* The mask is much coarser than the picture. A guided filter lays its edges where those of the picture are (K. He, "Fast Guided Filter"). */
	static void ApplyMask(std::vector<BYTE>& pixels, int width, int height, const std::vector<float>& mask)
	{
		int smallWidth = width >= height ? 560 : std::max(2, 560 * width / height);
		int smallHeight = width >= height ? std::max(2, 560 * height / width) : 560;
		smallWidth = std::max(2, std::min(smallWidth, width));
		smallHeight = std::max(2, std::min(smallHeight, height));
		std::vector<BYTE> reduced;
		Shrink(pixels, width, height, smallWidth, smallHeight, reduced);

		size_t count = (size_t)smallWidth * smallHeight;
		std::vector<float> light(count);
		std::vector<float> wanted(count);
		std::vector<float> squares(count);
		std::vector<float> products(count);
		for (int y = 0; y < smallHeight; y++)
		{
			for (int x = 0; x < smallWidth; x++)
			{
				size_t i = (size_t)y * smallWidth + x;
				light[i] = (0.0722f * reduced[i * 4] + 0.7152f * reduced[i * 4 + 1] + 0.2126f * reduced[i * 4 + 2]) / 255.0f;
				wanted[i] = Sample(mask, maskSide, maskSide, (x + 0.5f) / smallWidth, (y + 0.5f) / smallHeight);
				squares[i] = light[i] * light[i];
				products[i] = light[i] * wanted[i];
			}
		}
		std::vector<float> coarse = wanted;
		const int radius = 5;
		for (std::vector<float>* plane : { &light, &wanted, &squares, &products })
			BoxBlur(*plane, smallWidth, smallHeight, radius);
		std::vector<float>& slopes = products;
		std::vector<float>& offsets = squares;
		for (size_t i = 0; i < count; i++)
		{
			float slope = (products[i] - light[i] * wanted[i]) / (squares[i] - light[i] * light[i] + 0.0012f);
			slopes[i] = slope;
			offsets[i] = wanted[i] - slope * light[i];
		}
		BoxBlur(slopes, smallWidth, smallHeight, radius);
		BoxBlur(offsets, smallWidth, smallHeight, radius);

		ForEachRow(height, [&](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				float placeY = (y + 0.5f) / height;
				for (int x = 0; x < width; x++)
				{
					float placeX = (x + 0.5f) / width;
					BYTE* pixel = &pixels[((size_t)y * width + x) * 4];
					float rough = Sample(coarse, smallWidth, smallHeight, placeX, placeY);
					float value = (0.0722f * pixel[0] + 0.7152f * pixel[1] + 0.2126f * pixel[2]) / 255.0f;
					float fine = Sample(slopes, smallWidth, smallHeight, placeX, placeY) * value + Sample(offsets, smallWidth, smallHeight, placeX, placeY);

					/* Where the network is sure it's right. The rest is a little narrower than the mask, so nothing of the background shines at the edges. */
					float alpha = rough > 0.985f ? 1.0f : rough < 0.015f ? 0.0f : std::max(0.0f, std::min(1.0f, (fine - 0.12f) / 0.76f));
					pixel[3] = (BYTE)(pixel[3] * alpha + 0.5f);
				}
			}
		});
	}

	/* An FFmpeg that gets pictures from here. */
	class PictureWriter
	{
	private:
		HANDLE process = nullptr;
		HANDLE pipe = nullptr;


	public:
		~PictureWriter()
		{
			this->Close(true);
		}

		bool Start(const std::wstring& arguments)
		{
			SECURITY_ATTRIBUTES security = { sizeof(security), nullptr, TRUE };
			HANDLE input = nullptr;
			if (CreatePipe(&input, &this->pipe, &security, 1 << 20) == FALSE)
				return false;

			SetHandleInformation(this->pipe, HANDLE_FLAG_INHERIT, 0);
			HANDLE nothing = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			STARTUPINFOW startup = {};
			startup.cb = sizeof(startup);
			startup.dwFlags = STARTF_USESTDHANDLES;
			startup.hStdInput = input;
			startup.hStdOutput = nothing;
			startup.hStdError = nothing;
			std::wstring command = L"\"" + GetFfmpegPath() + L"\" -hide_banner -loglevel error -y" + arguments;
			PROCESS_INFORMATION information = {};
			BOOL isCreated = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &information);
			CloseHandle(input);
			if (nothing != INVALID_HANDLE_VALUE)
				CloseHandle(nothing);
			if (isCreated == FALSE)
				return false;

			CloseHandle(information.hThread);
			this->process = information.hProcess;
			return true;
		}

		bool Write(const std::vector<BYTE>& bytes)
		{
			size_t written = 0;
			while (written < bytes.size())
			{
				DWORD part = 0;
				if (WriteFile(this->pipe, bytes.data() + written, (DWORD)std::min((size_t)1 << 20, bytes.size() - written), &part, nullptr) == FALSE || part == 0)
					return false;
				written += part;
			}
			return true;
		}

		/* Waits until the file is finished and tells if it worked. */
		bool Close(bool isStopped)
		{
			if (this->pipe != nullptr)
				CloseHandle(this->pipe);
			this->pipe = nullptr;
			if (this->process == nullptr)
				return false;

			DWORD code = 1;
			if (isStopped)
				TerminateProcess(this->process, 1);
			WaitForSingleObject(this->process, isStopped ? 3000 : INFINITE);
			GetExitCodeProcess(this->process, &code);
			CloseHandle(this->process);
			this->process = nullptr;
			return isStopped == false && code == 0;
		}
	};

	static std::wstring GetTimeText(double value)
	{
		wchar_t text[32] = {};
		swprintf(text, 32, L"%.4f", value);
		for (wchar_t* letter = text; *letter != L'\0'; letter++)
			*letter = *letter == L',' ? L'.' : *letter;
		return text;
	}
}




int QuickCut::GetMissingSubjectMegabytes(SubjectKind kind)
{
	const SubjectModel& model = subjectModels[(int)kind];
	return (FileExists(FindToolFile(L"Subject", L"onnxruntime.dll")) ? 0 : libraryMegabytes) + (FileExists(FindToolFile(L"Subject", model.file)) ? 0 : model.megabytes);
}

bool QuickCut::RemoveBackground(const MediaInfo& info, double start, double seconds, int audioTrack, SubjectKind kind, const std::wstring& output, std::wstring& error, const std::atomic<bool>& isCanceled, const SubjectProgress& onProgress)
{
	if (Prepare(kind, error, isCanceled, onProgress) == false)
		return false;

	onProgress(Tr(L"Cutting out the background"), 0.0f);
	SubjectNetwork network;
	if (network.Open(kind) == false)
	{
		error = Tr(L"The subject recognition doesn't work on this computer. It needs Windows 10 or newer.");
		return false;
	}

	error = Tr(L"The video couldn't be read.");
	int width = 0;
	int height = 0;
	GetFittedSize(info, 4096, 4096, width, height);
	std::vector<BYTE> tiny;
	std::vector<float> mask;
	if (info.mediaType != MediaType::Video)
	{
		MediaDecodedFrame frame;
		if (DecodeMediaFrame(info.path, info, 0.0, width, height, frame) == false || frame.width <= 0)
			return false;

		Shrink(frame.pixels, frame.width, frame.height, maskSide, maskSide, tiny);
		if (network.Find(tiny, mask) == false)
			return false;
		ApplyMask(frame.pixels, frame.width, frame.height, mask);
		return SaveMediaFrameToPng(frame, output, &error);
	}


	/* ProRes 4444 keeps the transparency and is quick to go through. */
	double rate = std::max(1.0, std::min(240.0, info.frameRate > 0.0 ? info.frameRate : 25.0));
	std::wstring rateText = GetTimeText(rate);
	std::wstring size = std::to_wstring(width) + L"x" + std::to_wstring(height);
	std::wstring times = L" -ss " + GetTimeText(start) + L" -t " + GetTimeText(seconds) + L" -i \"" + info.path + L"\"";
	MediaPipeReader reader;
	PictureWriter writer;
	std::wstring command = L" -f rawvideo -pix_fmt bgra -video_size " + size + L" -framerate " + rateText + L" -i pipe:0";
	if (info.hasAudio)
		command += times + L" -filter_complex \"" + GetAudioSource(1, audioTrack, (int)info.audioTracks.size()) + L"asetpts=PTS-STARTPTS[sound]\" -map 0:v -map [sound] -c:a pcm_s16le";
	command += L" -c:v prores_ks -profile:v 4444 -alpha_bits 8 -vendor apl0 -vf scale=out_color_matrix=bt709:out_range=tv,format=yuva444p10le -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv \"" + output + L"\"";
	if (reader.StartFFmpeg(times + L" -an -sn -dn -vf \"fps=" + rateText + L"," + BuildPlainVideoFilter(info, width, height) + L"\" -f rawvideo -pix_fmt bgra pipe:1") == false || writer.Start(command) == false)
		return false;

	/* Of quick videos only every second picture is looked at, the masks of the others lie between those of their neighbors. */
	int step = rate > 48.0 ? 3 : rate > 20.0 ? 2 : 1;
	long long expected = std::max(1ll, (long long)std::ceil(seconds * rate));
	long long number = 0;
	std::deque<std::vector<BYTE>> waiting;
	std::vector<float> before;
	std::vector<float> between;
	bool isEnded = false;
	bool isDone = true;
	auto writeWaiting = [&](size_t total)
	{
		for (size_t i = 1; waiting.empty() == false && isDone; i++)
		{
			const std::vector<float>* shown = &mask;
			if (i < total && before.empty() == false)
			{
				float part = (float)i / total;
				between.resize(mask.size());
				for (size_t j = 0; j < mask.size(); j++)
					between[j] = before[j] + (mask[j] - before[j]) * part;
				shown = &between;
			}
			ApplyMask(waiting.front(), width, height, *shown);
			isDone = writer.Write(waiting.front());
			waiting.pop_front();
		}
	};
	while (isDone && isEnded == false && isCanceled.load() == false)
	{
		std::vector<BYTE> pixels((size_t)width * height * 4);
		isEnded = reader.Read(pixels.data(), pixels.size()) == false;
		if (isEnded == false)
			waiting.push_back(std::move(pixels));
		if (waiting.empty() || (isEnded == false && number++ % step != 0))
			continue;

		before = mask;
		Shrink(waiting.back(), width, height, maskSide, maskSide, tiny);
		isDone = network.Find(tiny, mask);

		/* A little of the mask before calms the edges, but not when the picture is another one. */
		float difference = 0.0f;
		for (size_t i = 0; i < before.size() && isDone; i++)
			difference += std::fabs(mask[i] - before[i]);
		if (before.empty() == false && difference / before.size() < 0.06f)
		{
			for (size_t i = 0; i < mask.size(); i++)
				mask[i] = mask[i] * 0.75f + before[i] * 0.25f;
		}
		else
			before.clear();
		if (isDone)
			writeWaiting(waiting.size());
		onProgress(Tr(L"Cutting out the background"), std::min(1.0f, (float)number / expected));
	}
	reader.Stop();
	bool isWritten = writer.Close(isDone == false || isCanceled.load() || number == 0);
	if (isWritten == false)
		DeleteFileW(output.c_str());
	return isWritten;
}

bool QuickCut::FollowSubject(const MediaInfo& info, double start, double seconds, MotionTrack& track, std::wstring& error, const std::atomic<bool>& isCanceled, const SubjectProgress& onProgress)
{
	if (Prepare(SubjectKind::Anything, error, isCanceled, onProgress) == false)
		return false;

	onProgress(Tr(L"Looking for the subject"), 0.0f);
	SubjectNetwork network;
	if (network.Open(SubjectKind::Anything) == false)
	{
		error = Tr(L"The subject recognition doesn't work on this computer. It needs Windows 10 or newer.");
		return false;
	}

	/* Ten pictures a second are enough to see where a shot begins, and three to know where the subject is. */
	error = Tr(L"The video couldn't be read.");
	const double rate = 10.0;
	bool isVideo = info.mediaType == MediaType::Video;
	std::wstring side = std::to_wstring(maskSide);
	MediaPipeReader reader;
	if (reader.StartFFmpeg((isVideo ? L" -ss " + GetTimeText(start) + L" -t " + GetTimeText(seconds) : std::wstring()) + L" -i \"" + info.path + L"\" -an -sn -dn" + (isVideo ? L"" : L" -frames:v 1") + L" -vf \"" + (isVideo ? L"fps=10," : L"") + BuildPlainVideoFilter(info, maskSide, maskSide) + L"\" -f rawvideo -pix_fmt bgra pipe:1") == false)
		return false;

	struct Place
	{
		float x = 0.5f;
		float y = 0.5f;
		bool isKnown = false;
		bool isShotStart = false;
	};
	std::vector<Place> places;
	std::vector<BYTE> pixels((size_t)maskSide * maskSide * 4);
	std::vector<BYTE> last;
	std::vector<float> mask;
	int sinceLast = 0;
	while (isCanceled.load() == false && reader.Read(pixels.data(), pixels.size()))
	{
		Place place;
		long long difference = 0;
		for (size_t i = 0; i < last.size(); i += 4 * 7)
			difference += std::abs(pixels[i + 1] - last[i + 1]);
		place.isShotStart = last.empty() || difference / (double)(last.size() / 28) > 34.0;
		last = pixels;
		if (place.isShotStart || ++sinceLast >= 3)
		{
			sinceLast = 0;
			if (network.Find(pixels, mask) == false)
				return false;

			/* The upper part counts more: that's where the faces are. */
			double sum = 0.0;
			double sumX = 0.0;
			double sumY = 0.0;
			for (int y = 0; y < maskSide; y++)
			{
				for (int x = 0; x < maskSide; x++)
				{
					double weight = mask[(size_t)y * maskSide + x] > 0.4f ? 1.5 - (double)y / maskSide : 0.0;
					sum += weight;
					sumX += weight * (x + 0.5);
					sumY += weight * (y + 0.5);
				}
			}
			if (sum > maskSide * maskSide * 0.004)
			{
				place.isKnown = true;
				place.x = (float)(sumX / sum / maskSide);
				place.y = (float)(sumY / sum / maskSide);
			}
		}
		places.push_back(place);
		onProgress(Tr(L"Looking for the subject"), (float)std::min(1.0, places.size() / std::max(1.0, seconds * rate)));
	}
	reader.Stop();
	if (isCanceled.load() || places.empty())
		return false;


	/* Every shot for itself: what isn't known lies between the known places, small movements are left out, the others are smoothed. */
	track.step = 1.0 / rate;
	track.samples.assign((size_t)std::ceil(start * rate) + places.size() + 1, MotionSample());
	size_t offset = (size_t)std::lround(start * rate);
	for (size_t first = 0; first < places.size();)
	{
		size_t end = first + 1;
		while (end < places.size() && places[end].isShotStart == false)
			end++;

		std::vector<Place> shot(places.begin() + (std::ptrdiff_t)first, places.begin() + (std::ptrdiff_t)end);
		int known = -1;
		for (int i = 0; i < (int)shot.size(); i++)
		{
			if (shot[(size_t)i].isKnown == false)
				continue;

			for (int j = known + 1; j < i; j++)
			{
				float part = known < 0 ? 1.0f : (float)(j - known) / (i - known);
				const Place& from = shot[(size_t)std::max(0, known < 0 ? i : known)];
				shot[(size_t)j].x = from.x + (shot[(size_t)i].x - from.x) * part;
				shot[(size_t)j].y = from.y + (shot[(size_t)i].y - from.y) * part;
			}
			known = i;
		}
		for (size_t j = (size_t)(known + 1); known >= 0 && j < shot.size(); j++)
			shot[j] = shot[(size_t)known];

		const float still = 0.045f;
		float x = shot[0].x;
		float y = shot[0].y;
		for (Place& place : shot)
		{
			x = std::max(place.x - still, std::min(place.x + still, x));
			y = std::max(place.y - still, std::min(place.y + still, y));
			place.x = x;
			place.y = y;
		}
		const int reach = 8;
		for (int i = 0; i < (int)shot.size(); i++)
		{
			float sum = 0.0f;
			MotionSample sample;
			for (int j = -reach; j <= reach; j++)
			{
				const Place& place = shot[(size_t)std::max(0, std::min((int)shot.size() - 1, i + j))];
				float weight = std::exp(-(float)(j * j) / (reach * reach * 0.35f));
				sum += weight;
				sample.x += place.x * weight;
				sample.y += place.y * weight;
			}
			sample.x /= sum;
			sample.y /= sum;
			size_t target = offset + first + (size_t)i;
			if (target < track.samples.size())
				track.samples[target] = sample;
		}
		first = end;
	}
	for (size_t i = 0; i < offset && i < track.samples.size(); i++)
		track.samples[i] = track.samples[offset];
	for (size_t i = offset + places.size(); i < track.samples.size(); i++)
		track.samples[i] = track.samples[i - 1];
	return true;
}
