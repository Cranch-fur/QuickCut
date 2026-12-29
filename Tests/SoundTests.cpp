#include "Tests.h"

#include <atomic>
#include <cmath>
#include <set>

#include "SoundAnalysis.h"
#include "SoundLibrary.h"
#include "SoundMixer.h"






namespace QuickCut::Tests
{
	static double GetLoudness(const std::vector<int16_t>& samples)
	{
		double sum = 0.0;
		for (int16_t sample : samples)
			sum += (double)sample * sample;
		return samples.empty() ? 0.0 : std::sqrt(sum / samples.size()) / 32768.0;
	}

	static void TestAnalysis()
	{
		std::atomic<bool> isCanceled{ false };
		std::shared_ptr<MediaAsset> talk = GetTalk();
		std::shared_ptr<const std::vector<float>> peaks = GetSoundPeaks(*talk, 0, true);
		Check(peaks != nullptr && peaks->size() > 700, "a hundred peaks a second");
		if (peaks == nullptr)
			return;

		std::vector<std::pair<double, double>> quiet = FindQuietParts(*peaks, talk->info.durationSeconds, 0.0, 8.0, QuietSettings());
		Check(quiet.size() == 3 && IsClose(quiet[1].first, 2.12, 0.05) && IsClose(quiet[1].second, 3.38, 0.05), "pauses with a little room around the words", (double)quiet.size());

		std::shared_ptr<MediaAsset> clicks = MakeMedia(L"clicks.wav", L"-f lavfi -i \"aevalsrc=0.8*sin(2*PI*1200*t)*lt(mod(t\\,0.5)\\,0.02):d=20\"");
		std::vector<float> beats = FindBeats(clicks->info, isCanceled);
		double worst = 0.0;
		for (float beat : beats)
			worst = std::max(worst, std::fabs(beat - std::round(beat * 2.0) / 2.0));
		Check(beats.size() >= 36 && beats.size() <= 42 && worst < 0.03, "two beats a second", worst);

		/* The same noise in two recordings, one began 4.3 seconds later. */
		std::shared_ptr<MediaAsset> first = MakeMedia(L"first.wav", L"-f lavfi -i \"anoisesrc=d=30:seed=5:a=0.6,volume='0.1+0.9*gt(sin(t*t*0.7)\\,0.3)':eval=frame\"");
		std::shared_ptr<MediaAsset> later = MakeMedia(L"later.wav", L"-ss 4.3 -t 15 -i \"" + first->info.path + L"\"");
		float confidence = 0.0f;
		double offset = FindSoundOffset(first->waveform, first->info.durationSeconds, later->waveform, later->info.durationSeconds, confidence);
		Check(IsClose(std::fabs(offset), 4.3, 0.03) && confidence > 0.3f, "two cameras by their sound", offset);
	}

	static void TestDucking()
	{
		Scene scene;
		scene.clips = { MakeClip(1, GetTalk(), 1.0, 0.0, 8.0) };
		TimelineItem music;
		music.id = 3;
		music.kind = TimelineItemKind::Sound;
		music.asset = GetVideo();
		music.durationSeconds = 10.0;
		music.settings.isDucked = true;
		scene.items = { music };
		/* The editor has the peaks from the filmstrip, which nobody makes here. */
		std::shared_ptr<const std::vector<float>> peaks = GetSoundPeaks(*GetTalk(), 0, true);
		std::shared_ptr<MediaFilmstrip> filmstrip = std::make_shared<MediaFilmstrip>();
		filmstrip->waveforms = { peaks != nullptr ? *peaks : std::vector<float>() };
		filmstrip->hasWaveform = true;
		GetTalk()->filmstrip = filmstrip;
		LevelPoints levels = GetDuckLevels(scene, 3);
		Check(IsClose(GetLevelAt(levels, 0.5), 1.0, 0.01) && GetLevelAt(levels, 2.5) < 0.5 && IsClose(GetLevelAt(levels, 9.5), 1.0, 0.01), "music is quieter while someone speaks", GetLevelAt(levels, 2.5));
	}

	/* A tone of 440 Hz lies in the band of 500 Hz. */
	static void TestEqualizer()
	{
		auto listen = [](int band, float gain)
		{
			ClipSettings settings;
			if (band >= 0)
				settings.equalizer[(size_t)band] = gain;
			SoundMixer mixer;
			MixedSound sound;
			sound.info = GetVideo()->info;
			sound.durationSeconds = 3.0;
			sound.filter = BuildClipSoundFilter(settings, 3.0, 3.0, 0.0);
			mixer.Add(1, sound);
			for (int i = 0; i < 300 && mixer.IsReady() == false; i++)
				Sleep(20);
			Sleep(1500);
			std::vector<int16_t> samples(48000 * 2);
			mixer.Mix(samples.data(), 48000);
			mixer.Mix(samples.data(), 48000);
			return GetLoudness(samples);
		};
		double plain = listen(-1, 0.0f);
		Check(ClipSettings().ChangesSound() == false, "a flat equalizer does nothing");
		double quiet = listen(4, -12.0f) / plain;
		Check(quiet > 0.2 && quiet < 0.4, "a band turned down", quiet);
		double loud = listen(4, 6.0f) / plain;
		Check(loud > 1.6 && loud < 2.1, "a band turned up", loud);
		double other = listen(9, -12.0f) / plain;
		Check(IsClose(other, 1.0, 0.05), "another band doesn't touch the tone", other);
	}

	static void TestLoudness()
	{
		std::shared_ptr<MediaAsset> tone = MakeMedia(L"tone.wav", L"-f lavfi -i \"sine=frequency=440:duration=3\"");
		std::atomic<bool> isCanceled{ false };
		double loud = 0.0;
		Check(MeasureClipLoudness(*tone, ClipSettings(), 0.0, 3.0, 3.0, isCanceled, loud) && loud > -40.0 && loud < -5.0, "the loudness of a tone", loud);

		ClipSettings quieter;
		quieter.values[(size_t)ClipProperty::Volume] = -10.0f;
		double quiet = 0.0;
		Check(MeasureClipLoudness(*tone, quieter, 0.0, 3.0, 3.0, isCanceled, quiet) && IsClose(quiet - loud, -10.0, 1.0), "a clip 10 dB quieter", quiet - loud);
	}

	static void TestMixer()
	{
		SoundMixer mixer;
		MixedSound sound;
		sound.info = GetVideo()->info;
		sound.startSeconds = 1.0;
		sound.durationSeconds = 2.0;
		sound.levels = { { 1.0, 1.0 }, { 2.0, 1.0 }, { 2.001, 0.5 }, { 3.0, 0.5 } };
		mixer.Add(7, sound);
		for (int i = 0; i < 300 && mixer.IsReady() == false; i++)
			Sleep(20);
		Sleep(1500);
		std::vector<int16_t> second(48000 * 2);
		mixer.Mix(second.data(), 48000);
		Check(GetLoudness(second) == 0.0, "silence before the sound");
		mixer.Mix(second.data(), 48000);
		double loud = GetLoudness(second);
		mixer.Mix(second.data(), 48000);
		Check(loud > 0.01 && IsClose(GetLoudness(second) / loud, 0.5, 0.03), "half as loud", GetLoudness(second) / loud);
	}

	/* The library keeps its old sounds and adds 250 bonus effects in twenty-five families of ten. */
	static void TestLibrary()
	{
		const std::vector<LibrarySound>& sounds = GetLibrarySounds();
		Check(sounds.size() == 331, "three hundred thirty-one library sounds", (double)sounds.size());
		std::set<std::wstring> names;
		std::set<std::wstring> ids;
		int bonusCount = 0;
		bool areDurationsGood = true;
		for (size_t i = 0; i < sounds.size(); i++)
		{
			names.insert(sounds[i].name);
			ids.insert(sounds[i].id);
			if (i >= 81)
			{
				bonusCount++;
				areDurationsGood = areDurationsGood && sounds[i].isMusic == false && sounds[i].isTrending == false && sounds[i].seconds > 0.05 && sounds[i].seconds < 3.0;
			}
		}
		Check(bonusCount == 250, "two hundred fifty bonus sound effects", bonusCount);
		Check((int)names.size() == (int)sounds.size() && (int)ids.size() == (int)sounds.size(), "every library sound has its own name and file", (double)names.size());
		Check(areDurationsGood, "bonus sound effects are short sounds");
		int goodSounds = 0;
		for (int index = 81; index < (int)sounds.size(); index++)
		{
			std::shared_ptr<MediaAsset> asset = GetLibrarySoundAsset(index);
			if (asset != nullptr && asset->info.hasAudio && asset->info.durationSeconds > 0.05 && asset->waveform.empty() == false)
				goodSounds++;
		}
		Check(goodSounds == 250, "every bonus sound can be played", goodSounds);
		int musicCount = 0;
		int extraMusicCount = 0;
		int modernMusicCount = 0;
		for (int i = 0; i < (int)sounds.size(); i++)
		{
			if (sounds[(size_t)i].isMusic)
				musicCount++;
			if (i >= 41 && i < 81)
			{
				extraMusicCount++;
				Check(sounds[(size_t)i].isMusic && sounds[(size_t)i].isTrending == false && sounds[(size_t)i].seconds >= 18.0, "new music track " + std::to_string(i), sounds[(size_t)i].seconds);
			}
			if (i >= 65 && i < 81)
				modernMusicCount++;
		}
		Check(musicCount == 54, "fifty-four songs in the music group", (double)musicCount);
		Check(extraMusicCount == 40, "forty new music tracks", (double)extraMusicCount);
		Check(modernMusicCount == 16, "sixteen modern music tracks", (double)modernMusicCount);
		for (int index : { 41, 44, 49, 54, 60, 64, 65, 68, 72, 76, 80 })
		{
			std::shared_ptr<MediaAsset> asset = GetLibrarySoundAsset(index);
			Check(asset != nullptr && asset->info.hasAudio && asset->info.durationSeconds > 15.0 && asset->waveform.empty() == false, "new music can be played " + std::to_string(index), asset != nullptr ? asset->info.durationSeconds : 0.0);
		}
	}
}




void QuickCut::Tests::TestSounds()
{
	TestAnalysis();
	TestDucking();
	TestEqualizer();
	TestLoudness();
	TestMixer();
	TestLibrary();
}
