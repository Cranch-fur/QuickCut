#include "SoundAnalysis.h"
#include "MediaParts.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdlib>






namespace QuickCut
{
	static constexpr double pi = 3.14159265358979;

	/* The usual fast Fourier transform for a power of two. */
	static void Transform(std::vector<std::complex<float>>& values)
	{
		size_t count = values.size();
		for (size_t i = 1, j = 0; i < count; i++)
		{
			size_t bit = count >> 1;
			for (; j & bit; bit >>= 1)
				j ^= bit;
			j ^= bit;
			if (i < j)
				std::swap(values[i], values[j]);
		}
		for (size_t length = 2; length <= count; length <<= 1)
		{
			std::complex<float> step((float)std::cos(2.0 * pi / length), (float)-std::sin(2.0 * pi / length));
			for (size_t start = 0; start < count; start += length)
			{
				std::complex<float> factor(1.0f, 0.0f);
				for (size_t i = 0; i < length / 2; i++, factor *= step)
				{
					std::complex<float> first = values[start + i];
					std::complex<float> second = values[start + i + length / 2] * factor;
					values[start + i] = first + second;
					values[start + i + length / 2] = first - second;
				}
			}
		}
	}

	/* How much louder it gets at every moment, without the slow changes. */
	static std::vector<float> GetOnsets(const std::vector<float>& peaks)
	{
		std::vector<float> onsets(peaks.size(), 0.0f);
		for (size_t i = 1; i < peaks.size(); i++)
			onsets[i] = std::max(0.0f, std::log(0.01f + peaks[i]) - std::log(0.01f + peaks[i - 1]));
		double sum = 0.0;
		for (float value : onsets)
			sum += value;
		float average = (float)(sum / std::max((size_t)1, onsets.size()));
		for (float& value : onsets)
			value -= average;
		return onsets;
	}
}




std::shared_ptr<const std::vector<float>> QuickCut::GetSoundPeaks(const MediaAsset& asset, int audioTrack, bool isWaiting)
{
	if (asset.info.mediaType == MediaType::Audio)
		return std::shared_ptr<const std::vector<float>>(std::shared_ptr<void>(), &asset.waveform);
	if (asset.info.hasAudio == false)
		return nullptr;

	if (asset.filmstrip != nullptr && asset.filmstrip->hasWaveform && asset.filmstrip->waveforms.empty() == false)
	{
		size_t index = (size_t)std::max(0, std::min((int)asset.filmstrip->waveforms.size() - 1, audioTrack));
		return std::shared_ptr<const std::vector<float>>(asset.filmstrip, &asset.filmstrip->waveforms[index]);
	}
	if (isWaiting == false)
		return nullptr;

	std::shared_ptr<std::vector<float>> peaks = std::make_shared<std::vector<float>>();
	return DecodeAudioWaveform(asset.info.path, asset.info, *peaks, (int)std::max(256.0, asset.info.durationSeconds * 100.0), std::max(0, audioTrack)) ? peaks : nullptr;
}

std::vector<std::pair<double, double>> QuickCut::FindQuietParts(const std::vector<float>& peaks, double fileSeconds, double from, double to, const QuietSettings& settings)
{
	std::vector<std::pair<double, double>> parts;
	if (peaks.empty() || fileSeconds <= 0.0 || to <= from)
		return parts;

	double rate = peaks.size() / fileSeconds;
	float limit = std::pow(10.0f, settings.threshold / 20.0f);
	int first = std::max(0, (int)(from * rate));
	int last = std::min((int)peaks.size(), (int)std::ceil(to * rate));

	/* A click of less than 40 ms isn't speech. */
	int shortestSound = std::max(1, (int)(0.04 * rate));
	int start = first;
	int loud = 0;
	auto finish = [&](int end)
	{
		double begin = start == first ? from : start / rate + settings.margin;
		double finish = end >= last ? to : end / rate - settings.margin;
		if ((end - start) / rate >= settings.shortestQuiet && finish - begin > 0.05)
			parts.push_back({ begin, finish });
	};
	for (int i = first; i < last; i++)
	{
		if (peaks[(size_t)i] < limit)
		{
			loud = 0;
			continue;
		}
		if (++loud < shortestSound)
			continue;
		if (loud == shortestSound)
			finish(i - shortestSound + 1);
		start = i + 1;
	}
	finish(last);
	return parts;
}




/*
	First how strongly something new begins at every moment, then the tempo that fits it best,
	and at last the row of beats that keeps this tempo and hits the most beginnings.
*/
std::vector<float> QuickCut::FindBeats(const MediaInfo& info, const std::atomic<bool>& isCanceled)
{
	static constexpr int sampleRate = 11025;
	static constexpr int hop = 110;    // About 10 ms.
	static constexpr int window = 512;
	const double frameRate = (double)sampleRate / hop;

	MediaPipeReader reader;
	if (reader.StartFFmpeg(L" -i \"" + info.path + L"\" -vn -sn -dn -t 1800 -ac 1 -ar " + std::to_wstring(sampleRate) + L" -f s16le -acodec pcm_s16le pipe:1") == false)
		return {};

	std::vector<int16_t> samples;
	std::vector<int16_t> block(16384);
	while (isCanceled == false)
	{
		size_t bytes = reader.ReadSome((BYTE*)block.data(), block.size() * sizeof(int16_t));
		if (bytes == 0)
			break;
		samples.insert(samples.end(), block.begin(), block.begin() + (std::ptrdiff_t)(bytes / sizeof(int16_t)));
	}
	if (isCanceled || samples.size() < (size_t)sampleRate * 3)
		return {};


	std::vector<float> weights((size_t)window);
	for (int i = 0; i < window; i++)
		weights[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2.0 * pi * i / window));
	int count = (int)((samples.size() - window) / hop);
	std::vector<float> onsets((size_t)count, 0.0f);
	std::vector<float> before((size_t)window / 2, 0.0f);
	std::vector<std::complex<float>> spectrum((size_t)window);
	for (int frame = 0; frame < count && isCanceled == false; frame++)
	{
		for (int i = 0; i < window; i++)
			spectrum[(size_t)i] = samples[(size_t)frame * hop + i] / 32768.0f * weights[(size_t)i];
		Transform(spectrum);
		float sum = 0.0f;
		for (int i = 1; i < window / 2; i++)
		{
			float level = std::log(1.0f + 100.0f * std::abs(spectrum[(size_t)i]));
			sum += std::max(0.0f, level - before[(size_t)i]) * (i < 12 ? 2.0f : 1.0f); // Drums are at the bottom.
			before[(size_t)i] = level;
		}
		onsets[(size_t)frame] = frame == 0 ? 0.0f : sum;
	}

	/* The average of the second around it is taken away, so loud and quiet passages count the same. */
	std::vector<double> sums((size_t)count + 1, 0.0);
	for (int i = 0; i < count; i++)
		sums[(size_t)i + 1] = sums[(size_t)i] + onsets[(size_t)i];
	std::vector<float> strengths((size_t)count);
	double squares = 0.0;
	for (int i = 0; i < count; i++)
	{
		int first = std::max(0, i - 50);
		int last = std::min(count, i + 50);
		strengths[(size_t)i] = std::max(0.0f, onsets[(size_t)i] - (float)((sums[(size_t)last] - sums[(size_t)first]) / (last - first)));
		squares += strengths[(size_t)i] * strengths[(size_t)i];
	}
	float deviation = (float)std::sqrt(squares / count);
	if (deviation < 0.0001f)
		return {};
	for (float& strength : strengths)
		strength /= deviation;


	/* Most music has between 60 and 180 beats a minute, around 120 is the most likely. */
	int bestLag = 0;
	double bestScore = 0.0;
	double average = 0.0;
	int lags = 0;
	auto correlate = [&](int lag)
	{
		double sum = 0.0;
		for (int i = lag; i < count; i++)
			sum += strengths[(size_t)i] * strengths[(size_t)(i - lag)];
		return sum / std::max(1, count - lag);
	};
	for (int lag = (int)(frameRate * 60.0 / 190.0); lag <= (int)(frameRate * 60.0 / 55.0); lag++)
	{
		double value = correlate(lag);
		average += value;
		lags++;
		double distance = std::log2(60.0 * frameRate / lag / 120.0);
		double score = (value + 0.5 * correlate(lag * 2)) * std::exp(-0.5 * distance * distance / 0.81);
		if (score > bestScore)
		{
			bestScore = score;
			bestLag = lag;
		}
	}
	if (bestLag == 0 || correlate(bestLag) < average / std::max(1, lags) * 1.15)
		return {};


	std::vector<float> totals((size_t)count);
	std::vector<int> previous((size_t)count, -1);
	for (int i = 0; i < count; i++)
	{
		float best = 0.0f;
		for (int j = i - bestLag * 2; j <= i - bestLag / 2; j++)
		{
			if (j < 0)
				continue;
			float bend = std::log((float)(i - j) / bestLag);
			float total = totals[(size_t)j] - 100.0f * bend * bend;
			if (total > best)
			{
				best = total;
				previous[(size_t)i] = j;
			}
		}
		totals[(size_t)i] = strengths[(size_t)i] + best;
	}

	int position = count - 1;
	for (int i = std::max(0, count - bestLag * 2); i < count; i++)
	{
		if (totals[(size_t)i] > totals[(size_t)position])
			position = i;
	}
	std::vector<float> beats;
	for (; position >= 0; position = previous[(size_t)position])
		beats.push_back((float)((position + 1.5) / frameRate)); // The middle of the window is where it's heard.
	std::reverse(beats.begin(), beats.end());
	return beats;
}




double QuickCut::FindSoundOffset(const std::vector<float>& first, double firstSeconds, const std::vector<float>& second, double secondSeconds, float& confidence)
{
	confidence = 0.0f;
	std::vector<float> a = GetOnsets(first);
	std::vector<float> b = GetOnsets(second);
	if (a.size() < 100 || b.size() < 100 || firstSeconds <= 0.0 || secondSeconds <= 0.0)
		return 0.0;

	/* A multiplication of the spectra compares all distances at once. */
	double rate = a.size() / firstSeconds;
	size_t size = 1;
	while (size < a.size() + b.size())
		size <<= 1;
	std::vector<std::complex<float>> spectrumA(size);
	std::vector<std::complex<float>> spectrumB(size);
	double squareA = 0.0;
	double squareB = 0.0;
	for (size_t i = 0; i < a.size(); i++)
	{
		spectrumA[i] = a[i];
		squareA += a[i] * a[i];
	}
	for (size_t i = 0; i < b.size(); i++)
	{
		spectrumB[i] = b[i];
		squareB += b[i] * b[i];
	}
	Transform(spectrumA);
	Transform(spectrumB);
	for (size_t i = 0; i < size; i++)
		spectrumA[i] = std::conj(std::conj(spectrumA[i]) * spectrumB[i]);
	Transform(spectrumA);

	size_t best = 0;
	for (size_t i = 1; i < size; i++)
	{
		if (spectrumA[i].real() > spectrumA[best].real())
			best = i;
	}

	/* Between the neighbors, so it's more exact than one peak. */
	auto at = [&](size_t index) { return (double)spectrumA[(index + size) % size].real(); };
	double left = at(best + size - 1);
	double middle = at(best);
	double right = at(best + 1);
	double bend = left - 2.0 * middle + right;
	double part = std::fabs(bend) > 0.000001 ? 0.5 * (left - right) / bend : 0.0;
	double lag = (best > size / 2 ? (double)best - (double)size : (double)best) + std::max(-0.5, std::min(0.5, part));

	double shorter = (double)std::min(a.size(), b.size());
	confidence = (float)std::max(0.0, std::min(1.0, middle / size / std::sqrt(std::max(0.0001, squareA / a.size() * squareB / b.size())) / shorter));
	return lag / rate;
}




QuickCut::LevelPoints QuickCut::GetDuckLevels(const Scene& scene, int id)
{
	const TimelineItem* ducked = scene.FindItem(id);
	int index = scene.FindClip(id);
	if (index < 0 && ducked == nullptr)
		return {};

	const ClipSettings& settings = index >= 0 ? scene.clips[(size_t)index].settings : ducked->settings;
	if (settings.isDucked == false)
		return {};

	double from = index >= 0 ? scene.clips[(size_t)index].startSeconds : ducked->startSeconds;
	double duration = index >= 0 ? scene.clips[(size_t)index].durationSeconds : ducked->durationSeconds;


	/* Every other sound that isn't turned down itself counts as speech. */
	const double rate = 20.0;
	std::vector<bool> isSpoken((size_t)std::max(1.0, std::ceil(duration * rate)) + 1, false);
	auto listen = [&](const MediaAsset& asset, const ClipSettings& other, double start, double length, double sourceStart, double sourceSeconds)
	{
		if (other.isDucked || other.isDisabled || start >= from + duration || start + length <= from)
			return;

		std::shared_ptr<const std::vector<float>> peaks = GetSoundPeaks(asset, other.audioTrack, false);
		if (peaks == nullptr || peaks->empty() || asset.info.durationSeconds <= 0.0)
			return;

		double peakRate = peaks->size() / asset.info.durationSeconds;
		ClipTimeMap map(other, sourceSeconds);
		int first = std::max(0, (int)((start - from) * rate));
		int last = std::min((int)isSpoken.size(), (int)((start + length - from) * rate) + 1);
		for (int i = first; i < last; i++)
		{
			double local = from + i / rate - start;
			if (local < 0.0 || local > length || (other.isSoundChanged && other.Get(ClipProperty::Volume, local) < -40.0f))
				continue;

			int place = (int)((sourceStart + map.ToSource(local)) * peakRate);
			for (int j = std::max(0, place); j < std::min((int)peaks->size(), place + (int)(peakRate / rate) + 1); j++)
				isSpoken[(size_t)i] = isSpoken[(size_t)i] || (*peaks)[(size_t)j] > 0.09f;
		}
	};
	if (scene.GetLane(Scene::mainSoundLane).isMuted == false)
	{
		for (const EditorTimelineClip& clip : scene.clips)
		{
			if (clip.id != id && clip.HasSound())
				listen(*clip.asset, clip.settings, clip.startSeconds, clip.durationSeconds, clip.sourceStart, clip.sourceSeconds);
		}
	}
	for (const TimelineItem& item : scene.items)
	{
		if (item.id != id && item.HasSound() && scene.GetLane(Scene::GetLaneOf(item)).isMuted == false)
			listen(*item.asset, item.settings, item.startSeconds, item.durationSeconds, item.sourceStart, item.durationSeconds * item.settings.speed);
	}


	/* It gets quieter just before the first word, and doesn't come back in every short pause. */
	const double before = 0.25;
	const double pause = 0.9;
	const double after = 0.7;
	double low = std::pow(10.0, -std::fabs(settings.duckDecibels) / 20.0);
	std::vector<std::pair<double, double>> parts;
	for (size_t i = 0; i < isSpoken.size(); i++)
	{
		if (isSpoken[i] == false)
			continue;
		double time = i / rate;
		if (parts.empty() || time - parts.back().second > pause)
			parts.push_back({ time, time + 1.0 / rate });
		else
			parts.back().second = time + 1.0 / rate;
	}
	LevelPoints levels;
	for (const std::pair<double, double>& part : parts)
	{
		if (part.second - part.first < 0.12)
			continue;
		if (levels.empty() || part.first - before > levels.back().first)
			levels.push_back({ part.first - before, 1.0 });
		else
			levels.back() = { part.first - before * 0.5, low };
		levels.push_back({ part.first, low });
		levels.push_back({ part.second + 0.15, low });
		levels.push_back({ part.second + 0.15 + after, 1.0 });
	}
	return levels;
}

void QuickCut::CompareRecording(const SoundRecording& first, SoundRecording& other)
{
	std::shared_ptr<const std::vector<float>> peaks = GetSoundPeaks(*first.asset, first.audioTrack, true);
	std::shared_ptr<const std::vector<float>> otherPeaks = GetSoundPeaks(*other.asset, other.audioTrack, true);
	if (peaks != nullptr && otherPeaks != nullptr)
		other.offset = FindSoundOffset(*peaks, first.asset->info.durationSeconds, *otherPeaks, other.asset->info.durationSeconds, other.confidence);
}

/* Decodes the used part of the sound through the filters of the clip and asks FFmpeg for its loudness. */
bool QuickCut::MeasureClipLoudness(const MediaAsset& asset, const ClipSettings& settings, double sourceStart, double sourceSeconds, double durationSeconds, const std::atomic<bool>& isCanceled, double& loudness)
{
	MediaParts::MediaBackend backend = MediaParts::LocateMediaBackend();
	if (backend.ffmpeg.empty() || asset.info.hasAudio == false || sourceSeconds <= 0.05 || durationSeconds <= 0.05)
		return false;

	std::wstring soundFilter = BuildClipSoundFilter(settings, sourceSeconds, durationSeconds, 0.0, LevelPoints(), true);
	std::wstring source = GetAudioSource(0, settings.audioTrack, (int)asset.info.audioTracks.size());
	std::wstring chain = source + (soundFilter.empty() ? L"" : soundFilter + L",")
		+ L"aresample=48000,aformat=sample_fmts=fltp:sample_rates=48000:channel_layouts=stereo,atrim=duration=" + MediaParts::FormatExportSeconds(durationSeconds)
		+ L",loudnorm=I=-14:TP=-1:LRA=11:print_format=json[sound]";
	std::wstring command = MediaParts::QuoteArgument(backend.ffmpeg) + L" -hide_banner -nostats -nostdin -ss " + MediaParts::FormatExportSeconds(std::max(0.0, sourceStart))
		+ L" -t " + MediaParts::FormatExportSeconds(sourceSeconds) + L" -i " + MediaParts::QuoteArgument(asset.info.path)
		+ L" -filter_complex " + MediaParts::QuoteArgument(chain) + L" -map [sound] -f null -";

	std::string output;
	if (RunHiddenProcess(command, isCanceled, [&output](const std::string& part) { output += part; }) == false)
		return false;

	/* The loudness of what came in stands in the JSON that loudnorm prints at the end. */
	size_t place = output.rfind("\"input_i\"");
	if (place == std::string::npos)
		return false;
	size_t colon = output.find(':', place);
	size_t quote = colon == std::string::npos ? std::string::npos : output.find('"', colon);
	if (quote == std::string::npos)
		return false;

	double value = std::strtod(output.c_str() + quote + 1, nullptr);
	if (std::isfinite(value) == false || value <= -70.0)
		return false;
	loudness = value;
	return true;
}
