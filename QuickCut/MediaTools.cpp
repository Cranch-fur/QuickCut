#include "Media.h"
#include "MediaParts.h"






/* Longer work on files which isn't an export. */
namespace QuickCut
{
	using namespace MediaParts;

	bool IsSubtitleFile(const std::wstring& path)
	{
		static const wchar_t* const extensions[] = { L".srt", L".vtt", L".ass", L".ssa", L".sbv", L".lrc", L".smi", L".sub", L".ttml" };
		return ExtensionMatches(ExtensionOf(path), extensions);
	}

	std::wstring ConvertSubtitleFile(const std::wstring& path)
	{
		std::wstring target = CreateMediaTempPath(L".srt");
		ProcessOutput output = RunProcess(QuoteArgument(LocateMediaBackend().ffmpeg) + L" -hide_banner -loglevel error -nostdin -y -i " + QuoteArgument(path) + L" -map 0:s:0 -c:s srt " + QuoteArgument(target), 60000);
		if (output.started && output.exitCode == 0 && GetSizeOfFile(target) > 0)
			return target;
		DeleteFileW(target.c_str());
		return L"";
	}

	/* A decoded video needs a lot of memory, so it's turned around in short pieces which are joined from the last to the first. */
	bool CreateReversedFile(const MediaInfo& info, double start, double seconds, int audioTrack, const std::wstring& output, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress)
	{
		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty() || seconds <= 0.0)
			return false;

		auto format = [](double value) { return FormatNumber(value, L"%.4f"); };
		double frameBytes = std::max(1.0, info.width * (double)info.height * (info.bitDepth > 8 ? 3.0 : 1.5));
		double rate = std::max(1.0, std::min(240.0, info.frameRate));
		double piece = std::max(0.5, std::min(6.0, 500.0e6 / (frameBytes * rate)));
		piece = std::round(piece * rate) / rate; // Whole frames, so none is lost or seen twice.
		int count = std::max(1, (int)std::ceil(seconds / piece - 0.001));
		std::vector<std::wstring> files;
		std::wstring list;
		bool isDone = true;
		std::wstring prefix = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin -y";
		for (int i = count - 1; i >= 0 && isDone; i--)
		{
			std::wstring file = output + L".part" + std::to_wstring(i) + L".mkv";
			files.push_back(file);
			size_t separator = file.find_last_of(L"\\/");
			list += L"file '" + file.substr(separator + 1) + L"'\n";
			double from = i * piece;
			double length = std::min(piece, seconds - from);
			std::wstring depth = info.bitDepth > 8 ? L"yuv420p10le" : L"yuv420p";
			double lead = GetSeekLead(info.path, start + from);
			isDone = RunHiddenProcess(prefix + GetSeekOption(start + from - lead) + L" -t " + format(length + lead) + L" -i " + QuoteArgument(info.path) + L" -an -sn -dn -vf " + GetLeadFilter(lead) + L"reverse,setpts=PTS-STARTPTS -c:v libx264 -preset veryfast -crf 15 -pix_fmt " + depth + L" " + QuoteArgument(file), isCanceled, nullptr);
			if (onProgress)
				onProgress(0.9f * (count - i) / count);
		}

		std::wstring listPath = output + L".txt";
		files.push_back(listPath);
		if (isDone)
		{
			std::string bytes;
			int length = WideCharToMultiByte(CP_UTF8, 0, list.data(), (int)list.size(), nullptr, 0, nullptr, nullptr);
			bytes.resize((size_t)length);
			WideCharToMultiByte(CP_UTF8, 0, list.data(), (int)list.size(), bytes.data(), length, nullptr, nullptr);
			HANDLE file = CreateFileW(listPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
			DWORD written = 0;
			isDone = file != INVALID_HANDLE_VALUE && WriteFile(file, bytes.data(), (DWORD)bytes.size(), &written, nullptr) != FALSE;
			if (file != INVALID_HANDLE_VALUE)
				CloseHandle(file);

			std::wstring command = prefix + L" -f concat -safe 0 -i " + QuoteArgument(listPath);
			if (info.hasAudio)
				command += L" -ss " + format(start) + L" -t " + format(seconds) + L" -i " + QuoteArgument(info.path) + L" -filter_complex " + QuoteArgument(GetAudioSource(1, audioTrack, (int)info.audioTracks.size()) + L"areverse,asetpts=PTS-STARTPTS[sound]") + L" -map 0:v -map [sound] -c:a aac -b:a 256k";
			isDone = isDone && RunHiddenProcess(command + L" -c:v copy " + QuoteArgument(output), isCanceled, nullptr);
		}
		for (const std::wstring& file : files)
			DeleteFileW(file.c_str());
		if (isDone == false)
			DeleteFileW(output.c_str());
		if (onProgress)
			onProgress(1.0f);
		return isDone;
	}

	std::vector<double> FindSceneChanges(const MediaInfo& info, double start, double seconds, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress)
	{
		std::vector<double> times;
		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty())
			return times;

		std::string text;
		size_t position = 0;
		std::wstring command = QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin -ss " + FormatNumber(start, L"%.4f") + L" -t " + FormatNumber(seconds, L"%.4f") + L" -i " + QuoteArgument(info.path) + L" -an -sn -dn -vf " + QuoteArgument(L"scale=240:-2,select='gte(scene,0)',metadata=print:file=-") + L" -f null -";
		double time = 0.0;
		RunHiddenProcess(command, isCanceled, [&](const std::string& output)
		{
			/* Two lines for every frame: its time and how much is new in it. */
			text += output;
			size_t end = 0;
			while ((end = text.find('\n', position)) != std::string::npos)
			{
				std::string line = text.substr(position, end - position);
				position = end + 1;
				size_t place = line.find("pts_time:");
				if (place != std::string::npos)
				{
					time = std::strtod(line.c_str() + place + 9, nullptr);
					if (onProgress)
						onProgress((float)std::min(1.0, time / std::max(0.01, seconds)));
				}
				place = line.find("scene_score=");
				if (place != std::string::npos && std::strtod(line.c_str() + place + 12, nullptr) > 0.3 && time > 0.4 && time < seconds - 0.4 && (times.empty() || time - times.back() > 0.4))
					times.push_back(time);
			}
			text.erase(0, position);
			position = 0;
		});
		if (isCanceled.load())
			times.clear();
		for (double& found : times)
			found += start;
		return times;
	}

	bool RenderSpeechSound(const std::vector<MediaExportSound>& sounds, double seconds, const std::wstring& output)
	{
		MediaBackend backend = LocateMediaBackend();
		if (backend.ffmpeg.empty() || sounds.empty())
			return false;

		std::wstring inputs;
		std::wstring filter;
		std::wstring labels;
		for (size_t i = 0; i < sounds.size(); i++)
		{
			const MediaExportSound& sound = sounds[i];
			double readSeconds = sound.sourceSeconds > 0.0 ? sound.sourceSeconds : sound.durationSeconds;
			inputs += L" -ss " + FormatExportSeconds(sound.sourceStart) + L" -t " + FormatExportSeconds(readSeconds) + L" -i " + QuoteArgument(sound.path);
			std::wstring label = L"[s" + std::to_wstring(i) + L"]";
			filter += GetAudioSource((int)i, sound.audioTrack, sound.audioTrackCount) + (sound.filter.empty() ? L"" : sound.filter + L",") + L"aresample=16000,aformat=sample_fmts=fltp:channel_layouts=mono,atrim=duration=" + FormatExportSeconds(sound.durationSeconds) + L",adelay=" + std::to_wstring((long long)std::llround(sound.startSeconds * 1000.0)) + L":all=1" + label + L";";
			labels += label;
		}
		filter += labels + L"amix=inputs=" + std::to_wstring(sounds.size()) + L":duration=longest:normalize=0,apad=whole_dur=" + FormatExportSeconds(seconds) + L"[sound]";

		/* Many clips make a long line, so the graph goes into a file. */
		std::wstring script = output + L".filter";
		std::string bytes;
		for (wchar_t character : filter)
			bytes += (char)character;
		HANDLE file = CreateFileW(script.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;
		DWORD written = 0;
		WriteFile(file, bytes.data(), (DWORD)bytes.size(), &written, nullptr);
		CloseHandle(file);
		ProcessOutput result = RunProcess(QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin -y" + inputs + L" -filter_complex_script " + QuoteArgument(script) + L" -map [sound] -ac 1 -ar 16000 -c:a pcm_s16le " + QuoteArgument(output), 3600000);
		if (result.exitCode != 0)
			result = RunProcess(QuoteArgument(backend.ffmpeg) + L" -hide_banner -loglevel error -nostdin -y" + inputs + L" -/filter_complex " + QuoteArgument(script) + L" -map [sound] -ac 1 -ar 16000 -c:a pcm_s16le " + QuoteArgument(output), 3600000); // The newer name of the option.
		DeleteFileW(script.c_str());
		return result.started && result.exitCode == 0;
	}

	std::vector<std::pair<double, double>> FindHeardParts(const std::wstring& path, double seconds, const std::atomic<bool>& isCanceled)
	{
		std::vector<std::pair<double, double>> parts;
		MediaBackend backend = LocateMediaBackend();
		std::string text;
		if (backend.ffmpeg.empty() || RunHiddenProcess(QuoteArgument(backend.ffmpeg) + L" -hide_banner -nostats -nostdin -i " + QuoteArgument(path) + L" -af silencedetect=noise=-36dB:d=0.35 -f null -", isCanceled, [&text](const std::string& output) { text += output; }) == false)
			return parts;

		/* What's between two silences. */
		double start = 0.0;
		size_t position = 0;
		while (true)
		{
			size_t silence = text.find("silence_start:", position);
			double end = silence == std::string::npos ? seconds : std::strtod(text.c_str() + silence + 14, nullptr);
			if (end - start > 0.15)
				parts.push_back({ std::max(0.0, start), end });
			if (silence == std::string::npos)
				break;
			size_t next = text.find("silence_end:", silence);
			if (next == std::string::npos)
				break;
			start = std::strtod(text.c_str() + next + 12, nullptr);
			position = next;
		}
		return parts;
	}
}
