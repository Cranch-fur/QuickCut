#include "SoundLibrary.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include <shlobj.h>






namespace QuickCut
{
	static constexpr int sampleRate = 44100;
	static constexpr double pi = 3.14159265358979;

	/* Adds up tones and noise, then writes them down as a stereo WAV file. */
	class SoundBuilder
	{
	private:
		std::vector<float> left;
		std::vector<float> right;
		unsigned int noiseState = 12345u;

		float NextNoise()
		{
			noiseState = noiseState * 1664525u + 1013904223u;
			return (float)((noiseState >> 8) & 0xFFFF) / 32768.0f - 1.0f;
		}

		void Add(size_t index, float value, float pan)
		{
			if (index >= left.size())
				return;

			left[index] += value * std::min(1.0f, 1.0f - pan);
			right[index] += value * std::min(1.0f, 1.0f + pan);
		}


	public:
		explicit SoundBuilder(double seconds) : left((size_t)(seconds * sampleRate)), right((size_t)(seconds * sampleRate))
		{
		}

		/* A tone from one frequency to another. The shape adds overtones: 0 = a sine, 1 = close to a square. */
		void AddTone(double start, double duration, double fromFrequency, double toFrequency, double volume, double attack, double decay, double shape = 0.0, float pan = 0.0f)
		{
			double phase = 0.0;
			size_t count = (size_t)(duration * sampleRate);
			size_t first = (size_t)(start * sampleRate);
			for (size_t i = 0; i < count; i++)
			{
				double time = (double)i / sampleRate;
				double part = time / duration;
				phase += 2.0 * pi * fromFrequency * std::pow(toFrequency / fromFrequency, part) / sampleRate;
				double level = std::min(1.0, time / attack) * std::exp(-time * decay) * std::min(1.0, (duration - time) / 0.01);
				double wave = std::sin(phase);
				if (shape > 0.0)
					wave = wave * (1.0 - shape) + (std::sin(phase) + std::sin(phase * 3.0) / 3.0 + std::sin(phase * 5.0) / 5.0) * shape;
				Add(first + i, (float)(wave * level * volume), pan);
			}
		}

		/* Noise through a band filter whose frequency moves. */
		void AddNoise(double start, double duration, double fromFrequency, double toFrequency, double volume, double attack, double decay, double narrowness = 1.0, bool isRising = false, float pan = 0.0f)
		{
			double low = 0.0;
			double band = 0.0;
			size_t count = (size_t)(duration * sampleRate);
			size_t first = (size_t)(start * sampleRate);
			for (size_t i = 0; i < count; i++)
			{
				double time = (double)i / sampleRate;
				double part = time / duration;
				double frequency = fromFrequency * std::pow(toFrequency / fromFrequency, part);
				double step = 2.0 * std::sin(pi * std::min(0.22, frequency / sampleRate));
				double high = NextNoise() - low - band / narrowness;
				band += step * high;
				low += step * band;

				double level = isRising ? part * part : std::min(1.0, time / attack) * std::exp(-time * decay);
				level *= std::min(1.0, (duration - time) / 0.015);
				Add(first + i, (float)(band * level * volume), pan);
			}
		}

		void AddKick(double start, double volume)
		{
			AddTone(start, 0.32, 150.0, 42.0, volume, 0.002, 9.0);
			AddNoise(start, 0.02, 3000.0, 2000.0, volume * 0.25, 0.001, 200.0);
		}

		void AddSnare(double start, double volume)
		{
			AddNoise(start, 0.2, 2600.0, 1800.0, volume, 0.001, 22.0);
			AddTone(start, 0.12, 210.0, 160.0, volume * 0.6, 0.001, 26.0);
		}

		void AddHat(double start, double volume)
		{
			AddNoise(start, 0.06, 9000.0, 9000.0, volume, 0.001, 70.0, 2.0, false, 0.25f);
		}

		/* A piano key counted from middle C. */
		static double Note(int key)
		{
			return 261.6256 * std::pow(2.0, key / 12.0);
		}

		void AddEcho(double delay, float amount)
		{
			size_t distance = (size_t)(delay * sampleRate);
			for (size_t i = distance; i < left.size(); i++)
			{
				left[i] += right[i - distance] * amount;
				right[i] += left[i - distance] * amount;
			}
		}

		/* Pushes everything against a soft limit, which makes it fat and a little dirty. */
		void Drive(float amount)
		{
			for (size_t i = 0; i < left.size(); i++)
			{
				left[i] = std::tanh(left[i] * amount);
				right[i] = std::tanh(right[i] * amount);
			}
		}

		/* The metallic bell every phonk song has. */
		void AddCowbell(double start, int key, double volume, float pan = 0.0f)
		{
			double frequency = Note(key);
			AddTone(start, 0.32, frequency, frequency, volume, 0.001, 11.0, 0.9, pan);
			AddTone(start, 0.32, frequency * 1.483, frequency * 1.483, volume * 0.7, 0.001, 13.0, 0.9, pan);
			AddNoise(start, 0.015, 5200.0, 4000.0, volume * 0.5, 0.0005, 200.0);
		}

		bool Write(const std::wstring& path) const
		{
			float peak = 0.0001f;
			for (size_t i = 0; i < left.size(); i++)
				peak = std::max(peak, std::max(std::fabs(left[i]), std::fabs(right[i])));

			std::vector<short> samples;
			samples.reserve(left.size() * 2);
			for (size_t i = 0; i < left.size(); i++)
			{
				samples.push_back((short)std::lround(left[i] / peak * 26000.0f));
				samples.push_back((short)std::lround(right[i] / peak * 26000.0f));
			}

			unsigned int dataSize = (unsigned int)(samples.size() * sizeof(short));
			std::vector<BYTE> header(44);
			auto put = [&header](size_t offset, unsigned int value, size_t size) { std::memcpy(&header[offset], &value, size); };
			std::memcpy(&header[0], "RIFF", 4);
			put(4, 36 + dataSize, 4);
			std::memcpy(&header[8], "WAVEfmt ", 8);
			put(16, 16, 4);
			put(20, 1, 2);
			put(22, 2, 2);
			put(24, sampleRate, 4);
			put(28, sampleRate * 4, 4);
			put(32, 4, 2);
			put(34, 16, 2);
			std::memcpy(&header[36], "data", 4);
			put(40, dataSize, 4);

			HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE)
				return false;

			DWORD headerWritten = 0;
			DWORD dataWritten = 0;
			bool isWritten = WriteFile(file, header.data(), (DWORD)header.size(), &headerWritten, nullptr) && WriteFile(file, samples.data(), dataSize, &dataWritten, nullptr) && dataWritten == dataSize;
			CloseHandle(file);
			if (isWritten == false)
				DeleteFileW(path.c_str());
			return isWritten;
		}
	};




	static void BuildMusic(SoundBuilder& sound, int index, double seconds)
	{
		/* Every song is a progression of four chords, played again until the time is over. */
		static const int chords[10][4][3] =
		{
			{ { 0, 4, 7 }, { -3, 0, 4 }, { 5, 9, 12 }, { 7, 11, 14 } },
			{ { -3, 0, 4 }, { 5, 9, 12 }, { 0, 4, 7 }, { 7, 11, 14 } },
			{ { 2, 5, 9 }, { 7, 11, 14 }, { 0, 4, 11 }, { -3, 0, 7 } },
			{ { 0, 3, 7 }, { -4, 0, 3 }, { 3, 7, 10 }, { -2, 2, 5 } },
			{ { 0, 7, 12 }, { 5, 12, 17 }, { -3, 4, 12 }, { 7, 14, 19 } },
			{ { -3, 0, 4 }, { -7, -3, 0 }, { 0, 4, 7 }, { -5, -1, 2 } },
			{ { -3, 0, 7 }, { -3, 0, 5 }, { -7, 0, 5 }, { -5, 2, 7 } },
			{ { 0, 3, 7 }, { 0, 3, 8 }, { -2, 3, 7 }, { -5, 2, 7 } },
			{ { 0, 4, 7 }, { 5, 9, 12 }, { 7, 11, 14 }, { 5, 9, 12 } },
			{ { 0, 4, 9 }, { 5, 9, 12 }, { 2, 5, 12 }, { 7, 11, 17 } },
		};
		const auto& song = chords[index];
		const double barSeconds[10] = { 2.0, 4.0, 2.75, 1.875, 4.0, 1.8824, 3.0, 2.2857, 2.1818, 2.4 };
		double bar = barSeconds[index];
		double beat = bar / 4.0;

		int barCount = (int)std::ceil(seconds / bar - 0.01);
		for (int i = 0; i < barCount; i++)
		{
			const int* chord = song[i % 4];
			double start = i * bar;

			if (index == 0) // Upbeat.
			{
				for (int step = 0; step < 8; step++)
				{
					sound.AddTone(start + step * beat / 2.0, 0.24, SoundBuilder::Note(chord[step % 3] + (step % 4 == 3 ? 12 : 0)), SoundBuilder::Note(chord[step % 3] + (step % 4 == 3 ? 12 : 0)), 0.3, 0.004, 9.0, 0.25, step % 2 == 0 ? -0.3f : 0.3f);
					sound.AddHat(start + step * beat / 2.0, step % 2 == 0 ? 0.1 : 0.18);
				}
				for (int step = 0; step < 4; step++)
				{
					sound.AddKick(start + step * beat, 0.9);
					sound.AddTone(start + step * beat + beat / 2.0, 0.2, SoundBuilder::Note(chord[0] - 24), SoundBuilder::Note(chord[0] - 24), 0.5, 0.005, 8.0, 0.4);
				}
				sound.AddSnare(start + beat, 0.4);
				sound.AddSnare(start + beat * 3.0, 0.4);
			}
			else if (index == 1 || index == 4) // Calm and dreamy: long soft chords.
			{
				for (int voice = 0; voice < 3; voice++)
				{
					double frequency = SoundBuilder::Note(chord[voice] - (index == 1 ? 12 : 0));
					sound.AddTone(start, bar + 0.8, frequency, frequency, 0.24, 1.2, 0.35, 0.0, voice * 0.4f - 0.4f);
					sound.AddTone(start, bar + 0.8, frequency * 1.004, frequency * 1.004, 0.18, 1.4, 0.35, 0.0, 0.4f - voice * 0.4f);
				}
				sound.AddTone(start, bar, SoundBuilder::Note(chord[0] - 24), SoundBuilder::Note(chord[0] - 24), 0.3, 0.6, 0.4);
				for (int step = 0; step < (index == 4 ? 8 : 4); step++)
				{
					double frequency = SoundBuilder::Note(chord[(step * 2) % 3] + 12);
					sound.AddTone(start + step * bar / (index == 4 ? 8.0 : 4.0), 0.9, frequency, frequency, index == 4 ? 0.16 : 0.1, 0.005, 4.0, 0.0, step % 2 == 0 ? 0.5f : -0.5f);
				}
			}
			else if (index == 2) // Lo-fi.
			{
				for (int voice = 0; voice < 3; voice++)
				{
					double frequency = SoundBuilder::Note(chord[voice]);
					sound.AddTone(start + 0.01 * voice, bar * 0.7, frequency, frequency * 0.998, 0.2, 0.01, 1.6, 0.12);
					sound.AddTone(start + beat * 2.5 + 0.01 * voice, bar * 0.35, frequency, frequency, 0.14, 0.01, 2.5, 0.12);
				}
				sound.AddTone(start, beat * 1.5, SoundBuilder::Note(chord[0] - 24), SoundBuilder::Note(chord[0] - 24), 0.45, 0.01, 1.5);
				sound.AddKick(start, 0.8);
				sound.AddKick(start + beat * 2.25, 0.7);
				sound.AddSnare(start + beat, 0.28);
				sound.AddSnare(start + beat * 3.0, 0.28);
				for (int step = 0; step < 8; step++)
					sound.AddHat(start + step * beat / 2.0 + (step % 2 == 1 ? 0.03 : 0.0), 0.08);
			}
			else if (index == 5) // Dance: a kick on every beat, the chords in between.
			{
				for (int step = 0; step < 4; step++)
				{
					sound.AddKick(start + step * beat, 1.0);
					sound.AddHat(start + step * beat + beat / 2.0, 0.24);
					for (int voice = 0; voice < 3; voice++)
						sound.AddTone(start + step * beat + beat / 2.0, 0.28, SoundBuilder::Note(chord[voice] + 12), SoundBuilder::Note(chord[voice] + 12), 0.16, 0.004, 7.0, 0.5, voice * 0.35f - 0.35f);
				}
				for (int step = 0; step < 8; step++)
					sound.AddTone(start + step * beat / 2.0 + beat / 4.0, 0.2, SoundBuilder::Note(chord[0] - 24), SoundBuilder::Note(chord[0] - 24), 0.45, 0.004, 8.0, 0.6);
				sound.AddSnare(start + beat, 0.32);
				sound.AddSnare(start + beat * 3.0, 0.32);
			}
			else if (index == 6) // Cinematic: low strings that get louder, and a heavy drum.
			{
				for (int voice = 0; voice < 3; voice++)
				{
					for (int detune = -1; detune <= 1; detune++)
						sound.AddTone(start, bar + 0.6, SoundBuilder::Note(chord[voice] - 12) * (1.0 + detune * 0.003), SoundBuilder::Note(chord[voice] - 12) * (1.0 + detune * 0.003), 0.12, 0.8, 0.12, 0.35, detune * 0.5f);
				}
				for (int step = 0; step < 6; step++)
					sound.AddTone(start + step * bar / 6.0, 0.3, SoundBuilder::Note(chord[step % 3] - 12), SoundBuilder::Note(chord[step % 3] - 12), 0.24, 0.006, 6.0, 0.5, step % 2 == 0 ? -0.3f : 0.3f);
				sound.AddTone(start, 1.4, 70.0, 38.0, i % 2 == 0 ? 1.1 : 0.7, 0.003, 3.2);
				sound.AddNoise(start, 0.4, 500.0, 90.0, 0.35, 0.002, 8.0);
			}
			else if (index == 7) // Hip-hop.
			{
				const double kicks[4] = { 0.0, 0.75, 2.0, 2.75 };
				for (double kick : kicks)
				{
					sound.AddKick(start + kick * beat, 1.0);
					sound.AddTone(start + kick * beat, 0.5, SoundBuilder::Note(chord[0] - 24), SoundBuilder::Note(chord[0] - 24) * 0.98, 0.5, 0.005, 3.5, 0.1);
				}
				sound.AddSnare(start + beat, 0.5);
				sound.AddSnare(start + beat * 3.0, 0.5);
				for (int step = 0; step < 12; step++)
					sound.AddHat(start + step * beat / 3.0, step % 3 == 0 ? 0.2 : 0.1);
				for (int step = 0; step < 3; step++)
					sound.AddTone(start + (step * 1.5) * beat, 0.7, SoundBuilder::Note(chord[step] + 12), SoundBuilder::Note(chord[step] + 12), 0.2, 0.006, 4.0, 0.08, step * 0.4f - 0.4f);
			}
			else if (index == 8) // Funny: short plucked notes that hop around.
			{
				for (int step = 0; step < 8; step++)
				{
					double frequency = SoundBuilder::Note(chord[(step * 2 + i) % 3] + (step % 3 == 0 ? 12 : 0));
					sound.AddTone(start + step * beat / 2.0 + (step % 2 == 1 ? beat * 0.12 : 0.0), 0.18, frequency, frequency * 1.01, 0.36, 0.002, 16.0, 0.2, step % 2 == 0 ? -0.25f : 0.25f);
				}
				for (int step = 0; step < 4; step++)
				{
					int key = step % 2 == 0 ? chord[0] - 12 : chord[2] - 24;
					sound.AddTone(start + step * beat, 0.22, SoundBuilder::Note(key), SoundBuilder::Note(key), 0.5, 0.004, 9.0, 0.3);
					sound.AddNoise(start + step * beat + beat / 2.0, 0.04, 3200.0, 2600.0, 0.2, 0.001, 90.0, 2.5);
				}
			}
			else if (index == 9) // Holidays: bells over soft chords.
			{
				for (int voice = 0; voice < 3; voice++)
					sound.AddTone(start, bar + 0.5, SoundBuilder::Note(chord[voice] - 12), SoundBuilder::Note(chord[voice] - 12), 0.16, 0.5, 0.5, 0.0, voice * 0.4f - 0.4f);
				for (int step = 0; step < 8; step++)
				{
					double frequency = SoundBuilder::Note(chord[(step * 2 + i % 2) % 3] + 24);
					for (int overtone = 1; overtone <= 3; overtone++)
						sound.AddTone(start + step * beat / 2.0, 1.2, frequency * (overtone * overtone * 0.5 + 0.5), frequency * (overtone * overtone * 0.5 + 0.5), 0.16 / overtone, 0.002, 3.0 + overtone * 2.0, 0.0, step % 2 == 0 ? 0.4f : -0.4f);
					sound.AddNoise(start + step * beat / 2.0, 0.1, 8000.0, 8000.0, 0.07, 0.004, 35.0, 4.0, false, 0.1f);
				}
			}
			else // Chiptune.
			{
				for (int step = 0; step < 16; step++)
				{
					double frequency = SoundBuilder::Note(chord[step % 3] + (step / 4 % 2) * 12);
					sound.AddTone(start + step * beat / 4.0, beat / 4.0 * 0.9, frequency, frequency, 0.2, 0.002, 6.0, 1.0);
				}
				for (int step = 0; step < 4; step++)
					sound.AddTone(start + step * beat, beat * 0.8, SoundBuilder::Note(chord[0] - 24), SoundBuilder::Note(chord[0] - 24), 0.3, 0.002, 3.0, 1.0);
				sound.AddKick(start, 0.6);
				sound.AddSnare(start + beat, 0.25);
				sound.AddKick(start + beat * 2.0, 0.6);
				sound.AddSnare(start + beat * 3.0, 0.25);
			}
		}
	}

	/* The songs of short videos. All of them have 120 beats a minute, like the effects on the beat. */
	static void BuildTrendMusic(SoundBuilder& sound, const std::wstring& id, double seconds)
	{
		const double beat = 0.5;
		const double bar = beat * 4.0;
		int barCount = (int)std::ceil(seconds / bar - 0.01);
		for (int i = 0; i < barCount; i++)
		{
			double start = i * bar;
			bool isFull = i >= 2; // The first two bars only build up.
			auto bass = [&](double at, double length, int key, int toKey, double volume) { sound.AddTone(start + at * beat, length * beat, SoundBuilder::Note(key), SoundBuilder::Note(toKey), volume, 0.004, 1.6, 0.35); };
			if (id == L"phonk")
			{
				static const int melody[2][16] = { { 0, -99, 0, 3, -99, 0, -99, -2, 0, -99, 0, 7, -99, 5, 3, -99 }, { 0, -99, 0, 3, -99, 0, -99, -2, -4, -99, -4, 0, -99, -2, -5, -99 } };
				static const int roots[4] = { 0, 0, -4, -2 };
				for (int step = 0; step < 16; step++)
				{
					if (melody[i % 2][step] > -90)
						sound.AddCowbell(start + step * beat / 4.0, melody[i % 2][step] + 7, 0.34, step % 2 == 0 ? -0.2f : 0.2f);
					if (isFull)
						sound.AddHat(start + step * beat / 4.0, step % 4 == 2 ? 0.26 : 0.1);
				}
				if (isFull)
				{
					int root = roots[i % 4] - 29;
					sound.AddKick(start, 1.3);
					sound.AddKick(start + beat * 1.5, 1.1);
					sound.AddKick(start + beat * 2.75, 1.0);
					sound.AddSnare(start + beat, 0.75);
					sound.AddSnare(start + beat * 3.0, 0.75);
					bass(0.0, 1.4, root, root, 1.0);
					bass(1.5, 1.2, root, root + 3, 0.9);
					bass(2.75, 1.2, root + 5, root, 0.9);
				}
			}
			else if (id == L"trap")
			{
				static const int roots[4] = { 0, 0, -4, -5 };
				static const int bells[8] = { 12, 15, 19, 15, 12, 14, 10, 7 };
				for (int step = 0; step < 8; step++)
				{
					double frequency = SoundBuilder::Note(bells[step] + roots[i % 4]);
					sound.AddTone(start + step * beat / 2.0, 0.9, frequency, frequency, 0.17, 0.003, 4.5, 0.05, step % 2 == 0 ? -0.4f : 0.4f);
				}
				if (isFull)
				{
					for (int step = 0; step < 16; step++)
						sound.AddHat(start + step * beat / 4.0, 0.16);
					for (int roll = 0; roll < 6; roll++)
						sound.AddHat(start + beat * (i % 2 == 0 ? 1.5 : 3.0) + roll * beat / 12.0, 0.1 + roll * 0.02);
					sound.AddSnare(start + beat * 2.0, 0.8);
					sound.AddKick(start, 1.1);
					sound.AddKick(start + beat * 1.25, 0.9);
					sound.AddKick(start + beat * 3.25, 0.9);
					bass(0.0, 1.9, roots[i % 4] - 26, roots[i % 4] - 26, 0.9);
					bass(3.25, 0.7, roots[i % 4] - 26, roots[i % 4] - 19, 0.8);
				}
			}
			else if (id == L"hype")
			{
				static const int chords[4][3] = { { 0, 3, 7 }, { -4, 0, 3 }, { 3, 7, 10 }, { -2, 2, 5 } };
				const int* chord = chords[i % 4];
				static const double stabs[5] = { 0.0, 0.75, 1.5, 2.5, 3.25 };
				for (double stab : stabs)
				{
					for (int voice = 0; voice < 3; voice++)
					{
						for (int detune = -1; detune <= 1; detune++)
							sound.AddTone(start + stab * beat, 0.3, SoundBuilder::Note(chord[voice]) * (1.0 + detune * 0.006), SoundBuilder::Note(chord[voice]) * (1.0 + detune * 0.006), isFull ? 0.14 : 0.08, 0.003, 6.0, 0.8, detune * 0.6f);
					}
				}
				for (int step = 0; step < 4; step++)
				{
					if (isFull)
					{
						sound.AddKick(start + step * beat, 1.2);
						sound.AddHat(start + (step + 0.5) * beat, 0.3);
						bass(step + 0.5, 0.45, chord[0] - 24, chord[0] - 24, 0.7);
					}
				}
				if (isFull)
				{
					sound.AddSnare(start + beat, 0.6);
					sound.AddSnare(start + beat * 3.0, 0.6);
				}
				else
				{
					/* The snare gets faster until it breaks loose. */
					int hits = i == 0 ? 4 : 16;
					for (int step = 0; step < hits; step++)
						sound.AddSnare(start + step * bar / hits, 0.2 + 0.3 * (i + (double)step / hits) / 2.0);
				}
			}
			else // The dark one: slow piano over a deep drone.
			{
				static const int notes[4][4] = { { 0, 7, 3, 7 }, { 0, 8, 3, 8 }, { -2, 5, 2, 5 }, { -5, 2, -1, 2 } };
				for (int step = 0; step < 4; step++)
				{
					double frequency = SoundBuilder::Note(notes[i % 4][step]);
					for (int overtone = 1; overtone <= 4; overtone++)
						sound.AddTone(start + step * beat, 1.8, frequency * overtone, frequency * overtone, 0.3 / (overtone * overtone), 0.003, 1.8 + overtone, 0.0, step * 0.25f - 0.4f);
				}
				sound.AddTone(start, bar + 0.4, SoundBuilder::Note(notes[i % 4][0] - 24), SoundBuilder::Note(notes[i % 4][0] - 24), 0.4, 0.4, 0.3, 0.3);
				if (isFull)
				{
					sound.AddTone(start, 1.2, 78.0, 34.0, 1.2, 0.003, 3.6);
					sound.AddNoise(start + beat * 2.0, 0.3, 1500.0, 700.0, 0.6, 0.001, 14.0);
					for (int step = 0; step < 8; step++)
						sound.AddNoise(start + step * beat / 2.0, 0.03, 7000.0, 6000.0, 0.09, 0.001, 110.0, 2.0);
				}
			}
		}
		sound.Drive(id == L"phonk" ? 1.9f : id == L"dark" ? 0.9f : 1.2f);
	}

	/* Forty more songs: twenty styles, two different pieces in each. Every one has its own tempo, key, chord progression and melody. */
	static void BuildExtraMusic(SoundBuilder& sound, int variant, double seconds)
	{
		static const int progressions[20][2][4][3] =
		{
			{ { { 0, 3, 7 }, { -4, 0, 3 }, { 3, 7, 10 }, { -2, 2, 5 } }, { { 0, 3, 7 }, { 5, 8, 12 }, { -4, 0, 3 }, { -2, 2, 5 } } },
			{ { { 0, 4, 7 }, { -3, 0, 4 }, { 5, 9, 12 }, { 7, 11, 14 } }, { { 0, 4, 7 }, { 7, 11, 14 }, { 5, 9, 12 }, { -3, 0, 4 } } },
			{ { { 0, 4, 7 }, { 9, 12, 16 }, { 5, 9, 12 }, { 7, 11, 14 } }, { { -3, 0, 4 }, { 5, 9, 12 }, { 0, 4, 7 }, { 7, 11, 14 } } },
			{ { { 0, 3, 7 }, { -5, -2, 2 }, { 3, 7, 10 }, { -2, 2, 5 } }, { { 0, 3, 7 }, { 5, 8, 12 }, { -5, -2, 2 }, { 7, 10, 14 } } },
			{ { { 0, 4, 10 }, { -5, -1, 2 }, { 5, 9, 12 }, { 7, 10, 14 } }, { { -3, 0, 4 }, { 5, 8, 12 }, { 0, 4, 7 }, { 7, 11, 14 } } },
			{ { { 0, 7, 12 }, { 5, 12, 17 }, { -3, 4, 12 }, { 7, 14, 19 } }, { { -3, 4, 12 }, { 0, 7, 12 }, { 5, 12, 17 }, { -5, 2, 7 } } },
			{ { { 0, 4, 7 }, { 5, 9, 12 }, { 7, 11, 14 }, { 0, 4, 7 } }, { { 0, 4, 7 }, { -3, 0, 4 }, { 5, 9, 12 }, { 7, 11, 14 } } },
			{ { { 0, 3, 7 }, { 5, 8, 12 }, { -2, 2, 5 }, { 3, 7, 10 } }, { { 0, 4, 7 }, { 7, 11, 14 }, { 5, 9, 12 }, { 2, 5, 9 } } },
			{ { { 0, 3, 7 }, { -4, 0, 3 }, { -5, -2, 2 }, { -2, 2, 5 } }, { { 0, 3, 7 }, { 3, 7, 10 }, { -5, -2, 2 }, { -4, 0, 3 } } },
			{ { { 0, 3, 7 }, { -4, 0, 3 }, { 5, 8, 12 }, { 7, 10, 14 } }, { { -3, 0, 4 }, { 5, 8, 12 }, { 7, 11, 14 }, { 0, 4, 7 } } },
			{ { { 0, 4, 7 }, { 5, 9, 12 }, { 7, 11, 14 }, { 0, 4, 7 } }, { { 0, 4, 7 }, { -3, 0, 4 }, { 5, 9, 12 }, { 7, 11, 14 } } },
			{ { { 0, 4, 7 }, { 9, 12, 16 }, { 5, 9, 12 }, { 7, 11, 14 } }, { { 0, 4, 7 }, { -3, 0, 4 }, { 5, 9, 12 }, { -5, 0, 4 } } },
			/* House, Afrobeat, Drill, Future bass, Latin pop, Drum and bass, Lo-fi, Synthpop. */
			{ { { 0, 4, 7 }, { -3, 0, 4 }, { 5, 9, 12 }, { 7, 11, 14 } }, { { 0, 3, 7 }, { -4, 0, 3 }, { 3, 7, 10 }, { -2, 2, 5 } } },
			{ { { 0, 4, 7 }, { 5, 9, 12 }, { -3, 0, 4 }, { 7, 11, 14 } }, { { 0, 3, 7 }, { 7, 10, 14 }, { -2, 2, 5 }, { 5, 8, 12 } } },
			{ { { 0, 3, 7 }, { -4, 0, 3 }, { -5, -2, 2 }, { -2, 2, 5 } }, { { 0, 3, 7 }, { 3, 7, 10 }, { -4, 0, 3 }, { -5, -2, 2 } } },
			{ { { 0, 4, 7 }, { 5, 9, 12 }, { -3, 0, 4 }, { 7, 11, 14 } }, { { 0, 4, 7 }, { 9, 12, 16 }, { 5, 9, 12 }, { 7, 11, 14 } } },
			{ { { 0, 4, 7 }, { -5, -1, 2 }, { 5, 9, 12 }, { 7, 11, 14 } }, { { 0, 4, 7 }, { 5, 9, 12 }, { -5, -1, 2 }, { -3, 0, 4 } } },
			{ { { 0, 3, 7 }, { -5, -2, 2 }, { -3, 0, 4 }, { -2, 2, 5 } }, { { 0, 3, 7 }, { 5, 8, 12 }, { -5, -2, 2 }, { 7, 10, 14 } } },
			{ { { 0, 3, 7 }, { -4, 0, 3 }, { 5, 8, 12 }, { -2, 2, 5 } }, { { 0, 4, 7 }, { -3, 0, 4 }, { 5, 9, 12 }, { 7, 11, 14 } } },
			{ { { 0, 4, 7 }, { -3, 0, 4 }, { 5, 9, 12 }, { 7, 11, 14 } }, { { 0, 4, 7 }, { 5, 9, 12 }, { -3, 0, 4 }, { 7, 11, 14 } } },
		};
		static const double tempos[40] = { 110, 100, 92, 108, 76, 68, 106, 118, 88, 96, 60, 66, 132, 150, 84, 96, 70, 76, 90, 104, 112, 88, 72, 64, 124, 122, 104, 108, 140, 142, 150, 146, 96, 100, 174, 170, 82, 78, 118, 120 };
		static const int roots[40] = { -12, -10, -7, -5, -9, -7, -11, -9, -8, -6, -12, -10, -6, -4, -7, -5, -12, -10, -9, -7, -7, -5, -9, -7, -7, -9, -5, -7, -12, -10, -8, -6, -7, -5, -9, -7, -10, -8, -6, -8 };

		int index = ((variant % 40) + 40) % 40;
		int engine = index / 2;
		int sub = index % 2;
		int root = roots[index];
		double beat = 60.0 / tempos[index];
		double bar = beat * 4.0;
		int bars = (int)std::ceil(seconds / bar - 0.01);
		auto key = [&](int offset) { return SoundBuilder::Note(root + offset); };

		for (int b = 0; b < bars; b++)
		{
			double start = b * bar;
			const int* chord = progressions[engine][sub][b % 4];
			auto tone = [&](double at, double length, double frequency, double volume, double decay, double shape = 0.0, float pan = 0.0f)
			{
				sound.AddTone(start + at, length, frequency, frequency, volume, 0.004, decay, shape, pan);
			};
			auto hit = [&](double at, double length, double from, double to, double volume, double decay, double shape = 0.0, float pan = 0.0f)
			{
				sound.AddTone(start + at, length, from, to, volume, 0.004, decay, shape, pan);
			};
			switch (engine)
			{
				case 0: // Synthwave: arpeggio, saw bass and a steady four-on-the-floor.
				{
					for (int step = 0; step < 8; step++)
					{
						double frequency = key(chord[step % 3] + (step % 4 == 3 ? 12 : 0));
						tone(step * beat * 0.5, 0.26, frequency, 0.24, 8.0, 0.55, step % 2 == 0 ? -0.35f : 0.35f);
						sound.AddHat(start + step * beat * 0.5, step % 2 == 0 ? 0.1 : 0.18);
					}
					for (int step = 0; step < 4; step++)
					{
						sound.AddKick(start + step * beat, 0.95);
						hit(step * beat, 0.44, key(chord[0] - 24), key(chord[0] - 24), 0.5, 8.0, 0.55);
						tone(step * beat, 0.5, key(chord[step % 3] - 12), 0.12, 3.0, 0.2, step * 0.3f - 0.3f);
					}
					sound.AddSnare(start + beat, 0.4);
					sound.AddSnare(start + beat * 3.0, 0.4);
					break;
				}

				case 1: // Acoustic: plucked strings, a soft kick and a shaker.
				{
					static const int shape[8] = { 0, 1, 2, 1, 0, 2, 1, 2 };
					for (int step = 0; step < 8; step++)
						tone(step * beat * 0.5, 0.55, key(chord[shape[step]] + (step % 3 == 0 ? 12 : 0)), 0.3, 12.0, 0.25, step % 2 == 0 ? -0.3f : 0.3f);
					hit(0.0, 0.5, key(chord[0] - 24), key(chord[0] - 24), 0.42, 8.0, 0.2);
					hit(beat * 2.0, 0.5, key(chord[0] - 24), key(chord[0] - 24), 0.38, 8.0, 0.2);
					sound.AddKick(start, 0.55);
					sound.AddKick(start + beat * 2.0, 0.45);
					for (int step = 0; step < 8; step++)
						sound.AddNoise(start + step * beat * 0.5 + beat * 0.25, 0.06, 6500.0, 6000.0, 0.06, 0.002, 50.0, 2.5, false, 0.25f);
					break;
				}

				case 2: // Piano: rolling arpeggios with a warm pad.
				{
					static const int arp[8] = { 0, 1, 2, 1, 2, 1, 0, 1 };
					for (int step = 0; step < 8; step++)
					{
						double frequency = key(chord[arp[step]] + (step == 4 ? 12 : 0));
						for (int overtone = 1; overtone <= 3; overtone++)
							tone(step * beat * 0.5, 0.7, frequency * overtone, 0.26 / (overtone * overtone), 2.2 + overtone, 0.0, step * 0.12f - 0.3f);
					}
					for (int voice = 0; voice < 3; voice++)
						tone(0.0, bar + 0.5, key(chord[voice] - 12), 0.14, 0.5, 0.15, voice * 0.4f - 0.4f);
					hit(0.0, 1.2, key(chord[0] - 24), key(chord[0] - 24), 0.3, 1.4, 0.1);
					break;
				}

				case 3: // Funk: syncopated bass, claps and short clavinet stabs.
				{
					static const double bassAt[5] = { 0.0, 0.75, 1.5, 2.25, 3.0 };
					for (int step = 0; step < 5; step++)
						hit(bassAt[step] * beat, 0.3, key(chord[step % 2] - 24), key(chord[step % 2] - 24), 0.52, 8.0, 0.65);
					for (int step = 0; step < 16; step++)
						sound.AddHat(start + step * beat * 0.25, step % 4 == 2 ? 0.2 : 0.09);
					sound.AddSnare(start + beat, 0.38);
					sound.AddSnare(start + beat * 3.0, 0.38);
					for (int stab = 0; stab < 4; stab++)
						for (int voice = 0; voice < 3; voice++)
							tone((stab + (stab % 2 == 0 ? 0.5 : 0.25)) * beat, 0.16, key(chord[voice] + 12), 0.15, 10.0, 0.8, voice * 0.3f - 0.3f);
					sound.AddKick(start, 0.9);
					sound.AddKick(start + beat * 2.5, 0.8);
					break;
				}

				case 4: // Jazz: walking bass, ride cymbal and loose seventh chords.
				{
					for (int step = 0; step < 4; step++)
						hit(step * beat, 0.42, key(chord[step % 3] - 24), key(chord[step % 3] - 24), 0.42, 6.0, 0.2);
					for (int step = 0; step < 4; step++)
					{
						sound.AddNoise(start + step * beat, 0.1, 5200.0, 4200.0, 0.16, 0.002, 32.0, 3.0, false, 0.3f);
						sound.AddNoise(start + step * beat + beat * 0.66, 0.06, 5600.0, 4800.0, 0.1, 0.002, 45.0, 3.0, false, -0.25f);
					}
					for (int stab = 0; stab < 2; stab++)
						for (int voice = 0; voice < 3; voice++)
							tone(stab * beat * 2.0 + (stab == 1 ? beat * 0.5 : 0.0), 0.45, key(chord[voice] + 12), 0.16, 4.5, 0.25, voice * 0.4f - 0.4f);
					break;
				}

				case 5: // Ambient: long detuned pads and a slow bell melody.
				{
					for (int voice = 0; voice < 3; voice++)
					{
						for (int detune = -1; detune <= 1; detune++)
							tone(0.0, bar + 0.8, key(chord[voice] - 12) * (1.0 + detune * 0.004), 0.14, 0.3, 0.05, detune * 0.6f);
					}
					static const int bell[4] = { 2, 1, 0, 2 };
					for (int step = 0; step < 4; step++)
						tone(step * beat, 1.6, key(chord[bell[step]] + 24), 0.17, 2.0, 0.05, step % 2 == 0 ? -0.4f : 0.4f);
					hit(0.0, bar + 0.4, key(chord[0] - 24), key(chord[0] - 24), 0.3, 0.3, 0.0);
					break;
				}

				case 6: // Chiptune: square waves, fast arpeggios and noise drums.
				{
					for (int step = 0; step < 16; step++)
					{
						double frequency = key(chord[step % 3] + ((step / 4) % 2) * 12 + 12);
						tone(step * beat * 0.25, beat * 0.22, frequency, 0.19, 6.0, 1.0);
					}
					for (int step = 0; step < 4; step++)
						tone(step * beat, beat * 0.8, key(chord[0] - 24), 0.3, 3.0, 1.0);
					sound.AddKick(start, 0.65);
					sound.AddSnare(start + beat, 0.28);
					sound.AddKick(start + beat * 2.0, 0.65);
					sound.AddSnare(start + beat * 3.0, 0.28);
					for (int step = 0; step < 8; step++)
						tone(step * beat * 0.5, 0.2, key(chord[(step * 2) % 3] + 24), 0.13, 7.0, 1.0, step % 2 == 0 ? -0.35f : 0.35f);
					break;
				}

				case 7: // Reggae: off-beat skanks, round bass and a one-drop beat.
				{
					for (int step = 0; step < 4; step++)
						for (int voice = 0; voice < 3; voice++)
							tone((step + 0.5) * beat, 0.22, key(chord[voice] + 12), 0.18, 9.0, 0.5, voice * 0.35f - 0.35f);
					for (double at : { 0.0, 1.5, 2.5, 3.5 })
						hit(at * beat, 0.42, key(chord[0] - 24), key(chord[0] - 24), 0.5, 6.0, 0.3);
					sound.AddKick(start + beat * 2.0, 0.9);
					sound.AddSnare(start + beat * 2.0, 0.32);
					for (int step = 0; step < 8; step++)
						sound.AddHat(start + step * beat * 0.5, step % 2 == 0 ? 0.1 : 0.18);
					break;
				}

				case 8: // Trap: long 808 bass, rolling hats and a dark bell line.
				{
					for (double at : { 0.0, 1.5, 2.75 })
					{
						hit(at * beat, 0.75, key(chord[0] - 24), key(chord[0] - 24), 0.7, 2.5, 0.35);
						sound.AddKick(start + at * beat, 1.0);
					}
					sound.AddSnare(start + beat * 2.0, 0.65);
					for (int step = 0; step < 16; step++)
						sound.AddHat(start + step * beat * 0.25, step % 4 == 2 ? 0.16 : 0.08);
					for (int roll = 0; roll < 6; roll++)
						sound.AddHat(start + beat * 3.0 + roll * beat / 12.0, 0.08 + roll * 0.015);
					static const int bell[4] = { 12, 15, 19, 15 };
					for (int step = 0; step < 4; step++)
						tone(step * beat, 0.8, key(bell[step] + chord[0]), 0.16, 4.0, 0.05, step % 2 == 0 ? -0.4f : 0.4f);
					break;
				}

				case 9: // Orchestral: strings, horns and timpani hits.
				{
					for (int voice = 0; voice < 3; voice++)
						for (int detune = -1; detune <= 1; detune++)
							tone(0.0, bar + 0.3, key(chord[voice] - 12) * (1.0 + detune * 0.003), 0.12, 0.4, 0.3, detune * 0.5f);
					tone(0.0, beat * 2.0, key(chord[2] + 12), 0.22, 1.2, 0.2, -0.2f);
					tone(beat * 2.0, beat * 1.5, key(chord[1] + 12), 0.2, 1.2, 0.2, 0.2f);
					hit(0.0, 1.0, key(chord[0] - 24), key(chord[0] - 24) * 0.94, 0.8, 2.5, 0.1);
					hit(beat * 2.5, 0.8, key(chord[0] - 24), key(chord[0] - 24) * 0.94, 0.55, 2.8, 0.1);
					for (int roll = 0; roll < 6; roll++)
						sound.AddSnare(start + beat * 3.0 + roll * beat / 12.0, 0.12 + roll * 0.02);
					break;
				}

				case 10: // Festive: bells, sleigh bells and a soft warm bed.
				{
					for (int step = 0; step < 8; step++)
					{
						double frequency = key(chord[(step * 2 + sub) % 3] + 24);
						for (int overtone = 1; overtone <= 3; overtone++)
							tone(step * beat * 0.5, 1.1, frequency * (overtone * overtone * 0.5 + 0.5), 0.15 / overtone, 3.0 + overtone * 2.0, 0.0, step % 2 == 0 ? 0.4f : -0.4f);
						sound.AddNoise(start + step * beat * 0.5, 0.09, 8200.0, 8200.0, 0.07, 0.003, 38.0, 4.0, false, 0.1f);
					}
					for (int voice = 0; voice < 3; voice++)
						tone(0.0, bar + 0.4, key(chord[voice] - 12), 0.14, 0.5, 0.05, voice * 0.4f - 0.4f);
					sound.AddKick(start, 0.55);
					sound.AddKick(start + beat * 2.0, 0.45);
					break;
				}

				case 12: // House: four-on-the-floor, offbeat hats, piano stabs and a deep bass.
				{
					for (int step = 0; step < 4; step++)
					{
						sound.AddKick(start + step * beat, 0.95);
						sound.AddHat(start + (step + 0.5) * beat, 0.22);
						hit(step * beat + beat * 0.5, 0.36, key(chord[0] - 24), key(chord[0] - 24), 0.55, 7.0, 0.35);
					}
					sound.AddSnare(start + beat, 0.34);
					sound.AddSnare(start + beat * 3.0, 0.34);
					for (int step = 0; step < 8; step++)
					{
						double at = step * beat * 0.5 + beat * 0.5;
						for (int voice = 0; voice < 3; voice++)
							tone(at, 0.22, key(chord[voice] + 12), 0.15, 10.0, 0.5, voice * 0.3f - 0.3f);
					}
					for (int step = 0; step < 16; step++)
					{
						sound.AddHat(start + step * beat * 0.25, step % 4 == 2 ? 0.10 : 0.045);
						if (step % 4 == 2)
							tone(step * beat * 0.25, 0.18, key(chord[(step / 4) % 3] + 24), 0.10, 9.0, 0.6, step % 2 == 0 ? -0.4f : 0.4f);
					}
					break;
				}

				case 13: // Afrobeat: shakers, marimba plucks, round bass and a syncopated kick.
				{
					static const double kicks[4] = { 0.0, 1.5, 2.0, 3.25 };
					for (double at : kicks)
						sound.AddKick(start + at * beat, 0.78);
					for (double at : { 0.75, 1.75, 2.5, 3.5 })
						sound.AddSnare(start + at * beat, 0.18);
					for (int step = 0; step < 16; step++)
					{
						sound.AddNoise(start + step * beat * 0.25, 0.05, 7000.0, 6200.0, step % 2 == 0 ? 0.07 : 0.04, 0.002, 55.0, 2.5, false, 0.25f);
						if (step % 2 == 0 || step % 5 == 3)
							tone(step * beat * 0.25, 0.28, key(chord[step % 3] + 12 + (step % 5 == 4 ? 12 : 0)), 0.18, 11.0, 0.35, step % 2 == 0 ? -0.3f : 0.3f);
					}
					for (double at : { 0.0, 1.5, 2.5, 3.0 })
						hit(at * beat, 0.42, key(chord[0] - 24), key(chord[0] - 24 + ((int)(at * 2.0) % 2 == 0 ? 0 : 7)), 0.48, 6.0, 0.3);
					for (int voice = 0; voice < 3; voice++)
						tone(0.0, bar + 0.4, key(chord[voice] - 12), 0.09, 0.5, 0.1, voice * 0.4f - 0.4f);
					break;
				}

				case 14: // Drill: sliding 808 bass, skittering hats and a dark bell line.
				{
					static const int bells[8] = { 12, 15, 14, 12, 19, 17, 15, 12 };
					for (int step = 0; step < 8; step++)
					{
						double frequency = key(bells[step] + chord[0]);
						tone(step * beat * 0.5, 0.7, frequency, 0.16, 5.0, 0.05, step % 2 == 0 ? -0.4f : 0.4f);
					}
					sound.AddSnare(start + beat * 2.0, 0.68);
					for (int step = 0; step < 16; step++)
						sound.AddHat(start + step * beat * 0.25, step % 4 == 2 ? 0.15 : 0.07);
					for (int roll = 0; roll < 6; roll++)
						sound.AddHat(start + beat * 1.5 + roll * beat / 12.0, 0.08 + roll * 0.015);
					for (int roll = 0; roll < 4; roll++)
						sound.AddHat(start + beat * 3.5 + roll * beat / 10.0, 0.08 + roll * 0.018);
					sound.AddKick(start, 1.0);
					sound.AddKick(start + beat * 1.75, 0.9);
					sound.AddKick(start + beat * 2.5, 0.85);
					sound.AddKick(start + beat * 3.25, 0.9);
					hit(0.0, 1.3, key(chord[0] - 24), key(chord[0] - 24), 0.78, 2.2, 0.35);
					hit(1.75 * beat, 0.85, key(chord[0] - 24), key(chord[2] - 24), 0.68, 2.5, 0.35);
					hit(2.5 * beat, 1.15, key(chord[0] - 24), key(chord[0] - 24), 0.72, 2.2, 0.35);
					break;
				}

				case 15: // Future bass: wide supersaw chords, a bright lead and a sub bass.
				{
					static const double stabs[6] = { 0.0, 0.75, 1.5, 2.0, 2.75, 3.5 };
					for (double at : stabs)
					{
						for (int voice = 0; voice < 3; voice++)
							for (int detune = -1; detune <= 1; detune++)
								tone(at * beat, 0.38, key(chord[voice] + 12) * (1.0 + detune * 0.006), 0.07, 4.8, 0.8, detune * 0.5f + voice * 0.2f - 0.2f);
					}
					sound.AddKick(start, 0.9);
					sound.AddKick(start + beat * 1.5, 0.85);
					sound.AddKick(start + beat * 2.5, 0.85);
					sound.AddSnare(start + beat, 0.5);
					sound.AddSnare(start + beat * 3.0, 0.5);
					for (int step = 0; step < 16; step++)
						sound.AddHat(start + step * beat * 0.25, step % 4 == 2 ? 0.11 : 0.05);
					for (double at : { 0.0, 1.5, 2.5, 3.25 })
						hit(at * beat, 0.62, key(chord[0] - 24), key(chord[0] - 24), 0.55, 3.0, 0.25);
					static const int lead[8] = { 12, 19, 16, 14, 12, 19, 21, 19 };
					for (int step = 0; step < 8; step++)
						tone(step * beat * 0.5, 0.3, key(chord[0] + lead[step]), 0.12, 6.0, 0.45, step % 2 == 0 ? -0.35f : 0.35f);
					break;
				}

				case 16: // Latin pop: dembow drums, plucked guitar, shakers and brass stabs.
				{
					for (int step = 0; step < 4; step++)
						sound.AddKick(start + step * beat, 0.72);
					for (double at : { 0.75, 1.5, 2.75, 3.5 })
						sound.AddSnare(start + at * beat, 0.3);
					for (int step = 0; step < 16; step++)
						sound.AddNoise(start + step * beat * 0.25, 0.05, 7600.0, 6800.0, step % 2 == 0 ? 0.07 : 0.04, 0.002, 55.0, 2.5, false, 0.25f);
					for (int step = 0; step < 8; step++)
					{
						double at = step * beat * 0.5;
						for (int voice = 0; voice < 3; voice++)
							tone(at, 0.34, key(chord[voice] + 12), 0.15, 10.0, 0.25, voice * 0.3f - 0.3f);
					}
					for (double at : { 0.0, 0.75, 1.5, 2.0, 2.75, 3.5 })
						hit(at * beat, 0.36, key(chord[0] - 24), key(chord[0] - 24 + ((int)(at * 2.0) % 2 == 0 ? 0 : 7)), 0.46, 6.0, 0.3);
					for (double at : { 0.0, 2.5 })
						for (int voice = 0; voice < 3; voice++)
							tone(at * beat, 0.32, key(chord[voice] + 12), 0.13, 7.0, 0.7, voice * 0.3f - 0.3f);
					break;
				}

				case 17: // Drum and bass: fast breakbeat, sub bass and an atmospheric pad.
				{
					static const bool kickSteps[16] = { true, false, false, true, false, false, false, false, true, false, true, false, false, false, true, false };
					static const bool snareSteps[16] = { false, false, false, false, true, false, false, true, false, false, false, false, true, false, false, true };
					for (int step = 0; step < 16; step++)
					{
						double at = step * beat * 0.25;
						if (kickSteps[step])
							sound.AddKick(start + at, 0.82);
						if (snareSteps[step])
							sound.AddSnare(start + at, step == 4 || step == 12 ? 0.52 : 0.2);
						sound.AddHat(start + at, step % 4 == 2 ? 0.11 : 0.05);
						if (step % 2 == 0)
							tone(at, 0.16, key(chord[step % 3] + 24), 0.07, 9.0, 0.4, step % 4 == 0 ? -0.35f : 0.35f);
					}
					for (double at : { 0.0, 1.5, 2.5, 3.25 })
						hit(at * beat, 0.42, key(chord[0] - 24), key(chord[0] - 24), 0.52, 4.0, 0.25);
					for (int voice = 0; voice < 3; voice++)
						tone(0.0, bar + 0.3, key(chord[voice] - 12), 0.10, 0.6, 0.15, voice * 0.4f - 0.4f);
					break;
				}

				case 18: // Lo-fi: dusty swung drums, electric piano chords and vinyl hiss.
				{
					sound.AddNoise(start, bar, 2600.0, 2300.0, 0.028, 0.06, 0.0, 1.4, false, 0.0f);
					sound.AddKick(start, 0.65);
					sound.AddKick(start + beat * 1.25, 0.55);
					sound.AddKick(start + beat * 2.5, 0.58);
					sound.AddSnare(start + beat, 0.3);
					sound.AddSnare(start + beat * 3.0, 0.32);
					for (double at : { 0.5, 1.75, 2.5, 3.25 })
						sound.AddNoise(start + at * beat, 0.07, 5200.0, 4200.0, 0.09, 0.004, 42.0, 2.0, false, 0.2f);
					for (int step = 0; step < 4; step++)
					{
						if (step != 0 && step != 2)
							continue;
						for (int voice = 0; voice < 3; voice++)
							tone(step * beat, bar * 0.75, key(chord[voice] + 12) * 1.001, 0.14, 1.2, 0.2, voice * 0.3f - 0.3f);
					}
					hit(0.0, 0.8, key(chord[0] - 24), key(chord[0] - 24), 0.42, 2.2, 0.2);
					hit(2.0 * beat, 0.7, key(chord[0] - 24 + 7), key(chord[0] - 24 + 7), 0.36, 2.2, 0.2);
					static const int melody[8] = { 12, 10, 7, 10, 12, 15, 14, 10 };
					for (int step = 0; step < 8; step++)
						tone(step * beat * 0.5, 0.7, key(chord[0] + melody[step]), 0.11, 3.0, 0.1, step % 2 == 0 ? -0.25f : 0.25f);
					break;
				}

				case 19: // Synthpop: gated drums, saw bass, a bright arpeggio and a singing lead.
				{
					for (int step = 0; step < 4; step++)
					{
						sound.AddKick(start + step * beat, 0.85);
						sound.AddHat(start + (step + 0.5) * beat, 0.18);
					}
					sound.AddSnare(start + beat, 0.42);
					sound.AddSnare(start + beat * 3.0, 0.42);
					for (int step = 0; step < 8; step++)
						hit(step * beat * 0.5, 0.3, key(chord[step % 3] - 24), key(chord[step % 3] - 24), 0.42, 8.0, 0.55, step % 2 == 0 ? -0.2f : 0.2f);
					for (int step = 0; step < 16; step++)
						tone(step * beat * 0.25, 0.2, key(chord[(step * 2) % 3] + 24), 0.11, 8.0, 0.55, step % 2 == 0 ? -0.4f : 0.4f);
					static const int lead[8] = { 19, 17, 15, 17, 19, 22, 21, 17 };
					for (int step = 0; step < 8; step++)
						tone(step * beat * 0.5, 0.36, key(chord[0] + lead[step]), 0.12, 5.0, 0.4, step % 2 == 0 ? 0.3f : -0.3f);
					break;
				}

				default: // Lullaby: a music box over a soft pad.
				{
					static const int box[8] = { 0, 1, 2, 1, 0, 2, 1, 2 };
					for (int step = 0; step < 8; step++)
					{
						double frequency = key(chord[box[step]] + 24);
						for (int overtone = 1; overtone <= 3; overtone++)
							tone(step * beat * 0.5, 0.8, frequency * overtone, 0.2 / (overtone * overtone), 3.5 + overtone, 0.0, step % 2 == 0 ? -0.3f : 0.3f);
					}
					for (int voice = 0; voice < 3; voice++)
						tone(0.0, bar + 0.5, key(chord[voice] - 12), 0.12, 0.4, 0.0, voice * 0.35f - 0.35f);
					break;
				}
			}
		}
		if (engine == 5 || engine == 11 || engine == 15 || engine == 18)
			sound.AddEcho(0.34, 0.20f);
		else if (engine == 0 || engine == 9 || engine == 17 || engine == 19)
			sound.AddEcho(0.27, 0.15f);
	}

	/* The 250 bonus sound effects: twenty-five families of ten characters each. */
	static void BuildExtraEffect(SoundBuilder& sound, int family, int variant)
	{
		static const double pitchMul[10] = { 0.9, 1.15, 0.7, 1.25, 0.95, 1.05, 1.45, 0.55, 1.1, 0.8 };
		static const double lengthMul[10] = { 1.15, 0.85, 1.35, 0.7, 1.1, 1.0, 0.6, 1.6, 0.75, 1.5 };
		static const double freqMul[10] = { 0.85, 1.4, 0.65, 1.5, 0.9, 1.2, 1.7, 0.55, 1.1, 0.8 };
		static const double attackTime[10] = { 0.02, 0.002, 0.01, 0.0008, 0.008, 0.003, 0.001, 0.012, 0.001, 0.04 };
		static const double decayMul[10] = { 0.8, 1.2, 0.7, 1.5, 0.9, 1.0, 1.7, 0.6, 1.3, 0.65 };
		static const float panPos[10] = { -0.25f, 0.2f, 0.0f, 0.35f, -0.15f, 0.15f, 0.4f, -0.35f, 0.1f, -0.2f };

		const double pitch = pitchMul[variant];
		const double length = lengthMul[variant];
		const double bright = freqMul[variant];
		const double attack = attackTime[variant];
		const double decay = decayMul[variant];
		const float pan = panPos[variant];
		const double base = 261.6256 * pitch;

		switch (family)
		{
			case 0: // Bell
				for (int i = 0; i < 4; i++)
				{
					double frequency = base * 2.0 * (1.0 + i * 0.79);
					sound.AddTone(0.0, 1.5 * length, frequency, frequency * 0.998, 0.65 / (i + 1.0), 0.002, (3.0 + i * 2.2) * decay, 0.05, pan + (i - 1.5f) * 0.12f);
				}
				sound.AddNoise(0.0, 0.12, 7000.0 * bright, 5500.0 * bright, 0.12, 0.004, 32.0 * decay, 3.0, false, pan);
				break;

			case 1: // Chime
				for (int i = 0; i < 5; i++)
				{
					double frequency = base * 2.0 * (1.0 + i * 0.19);
					double start = i * 0.085 * length;
					sound.AddTone(start, 0.9 * length, frequency, frequency, 0.42, 0.003, (4.0 + i * 0.6) * decay, 0.08, (i % 2 == 0 ? -1.0f : 1.0f) * 0.35f);
				}
				sound.AddNoise(0.0, 0.3 * length, 5000.0 * bright, 8000.0 * bright, 0.08, 0.02, 9.0 * decay, 2.5, true, pan);
				break;

			case 2: // Pop
				sound.AddTone(0.0, 0.16 * length, base * 2.2, base * 5.5, 1.0, 0.002, 26.0 * decay, 0.1, pan);
				sound.AddNoise(0.0, 0.025, 3200.0 * bright, 1800.0, 0.35, 0.0005, 150.0 * decay, 2.0, false, pan);
				break;

			case 3: // Click
				sound.AddNoise(0.0, 0.035 * length, 4200.0 * bright, 2800.0 * bright, 1.0, 0.0005, 170.0 * decay, 2.5, false, pan);
				sound.AddTone(0.0, 0.05 * length, 1700.0 * pitch, 1200.0 * pitch, 0.55, 0.0005, 110.0 * decay, 0.2, pan);
				break;

			case 4: // Whoosh
				sound.AddNoise(0.0, 0.36 * length, 280.0 * bright, 2500.0 * bright, 1.0, std::max(0.01, attack), 0.0, 2.0, true, pan);
				sound.AddNoise(0.34 * length, 0.4 * length, 2500.0 * bright, 240.0 * bright, 0.9, 0.002, 7.0 * decay, 2.0, false, -pan);
				break;

			case 5: // Sweep
				sound.AddTone(0.0, 0.55 * length, base * 1.4, base * 4.2 * bright, 0.75, attack, 2.8 * decay, 0.2, pan);
				sound.AddNoise(0.0, 0.55 * length, 500.0 * bright, 3800.0 * bright, 0.35, 0.02, 0.0, 2.4, true, -pan);
				break;

			case 6: // Riser
				sound.AddNoise(0.0, 1.7 * length, 160.0 * bright, 5200.0 * bright, 0.8, 0.08, 0.0, 3.0, true, pan);
				sound.AddTone(0.0, 1.7 * length, base * 0.5, base * 3.2, 0.3, 0.45 * length, 0.0, 0.3, -pan);
				break;

			case 7: // Impact
				sound.AddTone(0.0, 1.5 * length, 105.0 * pitch, 30.0 * pitch, 1.25, 0.002, 3.0 * decay, 0.12, pan);
				sound.AddTone(0.0, 0.45 * length, 230.0 * pitch, 62.0, 0.65, 0.001, 9.0 * decay, 0.1, -pan);
				sound.AddNoise(0.0, 0.95 * length, 1300.0 * bright, 110.0, 0.7, 0.001, 5.0 * decay, 1.0, false, pan);
				sound.Drive(variant == 7 ? 1.8f : 1.3f);
				break;

			case 8: // Thud
				sound.AddTone(0.0, 0.4 * length, 100.0 * pitch, 42.0 * pitch, 1.0, 0.004, 15.0 * decay, 0.1, pan);
				sound.AddNoise(0.0, 0.09 * length, 420.0 * bright, 170.0, 0.45, 0.001, 55.0 * decay, 1.0, false, pan);
				break;

			case 9: // Tap
				sound.AddNoise(0.0, 0.045 * length, 2600.0 * bright, 1700.0 * bright, 0.85, 0.0005, 100.0 * decay, 2.0, false, pan);
				sound.AddTone(0.0, 0.055 * length, 920.0 * pitch, 520.0 * pitch, 0.55, 0.0005, 90.0 * decay, 0.2, -pan);
				break;

			case 10: // Snap
				sound.AddNoise(0.0, 0.055 * length, 5000.0 * bright, 2400.0 * bright, 1.0, 0.0005, 90.0 * decay, 2.5, false, pan);
				sound.AddNoise(0.035 * length, 0.07 * length, 3600.0 * bright, 1800.0, 0.75, 0.0005, 65.0 * decay, 2.0, false, -pan);
				sound.AddTone(0.0, 0.07 * length, 700.0 * pitch, 420.0 * pitch, 0.35, 0.0005, 75.0 * decay, 0.3, pan);
				break;

			case 11: // Buzz
				sound.AddTone(0.0, 0.36 * length, base * 0.5, base * 0.44, 0.8, 0.012, 4.0 * decay, 1.0, pan);
				sound.AddTone(0.02, 0.3 * length, base * 0.25, base * 0.25, 0.45, 0.012, 4.0 * decay, 1.0, -pan);
				sound.AddNoise(0.0, 0.2 * length, 2200.0 * bright, 2200.0 * bright, 0.12, 0.01, 8.0 * decay, 3.0, false, pan);
				break;

			case 12: // Blip
				sound.AddTone(0.0, 0.1 * length, base * 4.0, base * 4.0, 1.0, 0.001, 30.0 * decay, 0.6, pan);
				sound.AddTone(0.11 * length, 0.08 * length, base * 5.0, base * 5.0, 0.45, 0.001, 36.0 * decay, 0.6, -pan);
				break;

			case 13: // Laser
				sound.AddTone(0.0, 0.38 * length, base * 8.0, base * 0.55, 0.95, 0.002, 5.5 * decay, 0.7, pan);
				sound.AddTone(0.0, 0.28 * length, base * 12.0, base * 1.8, 0.3, 0.002, 8.0 * decay, 0.3, -pan);
				break;

			case 14: // Zap
				for (int i = 0; i < 7; i++)
				{
					double time = i * 0.038 * length;
					if (i % 2 == 0)
						sound.AddNoise(time, 0.04, 3000.0 + (i * 577) % 4200, 1200.0, 0.75, 0.0005, 25.0 * decay, 3.0, false, (i % 3 - 1) * 0.35f);
					else
						sound.AddTone(time, 0.045, 180.0 * pitch + (i * 811) % 1600, 140.0 * pitch + (i * 433) % 900, 0.55, 0.0005, 10.0 * decay, 1.0, (i % 3 - 1) * 0.3f);
				}
				break;

			case 15: // Sparkle
				for (int i = 0; i < 11; i++)
				{
					double time = 0.75 * length * ((i * 7) % 11) / 11.0;
					double frequency = base * (3.0 + ((i * 5) % 9) * 0.45) * bright;
					sound.AddTone(time, 0.55 * length, frequency, frequency, 0.38 / (1.0 + (i % 3) * 0.2), 0.002, (5.0 + (i % 4) * 1.5) * decay, 0.02, ((i * 3) % 7 - 3) * 0.18f);
				}
				sound.AddNoise(0.0, 0.8 * length, 6500.0 * bright, 8500.0 * bright, 0.1, 0.08, 4.0 * decay, 3.0, false, pan);
				break;

			case 16: // Coin
				sound.AddTone(0.0, 0.5 * length, 1975.5 * pitch, 1975.5 * pitch, 0.6, 0.001, 7.0 * decay, 0.1, pan);
				sound.AddTone(0.085 * length, 0.65 * length, 2637.0 * pitch, 2637.0 * pitch, 0.65, 0.001, 6.0 * decay, 0.1, -pan);
				sound.AddTone(0.17 * length, 0.5 * length, 3136.0 * pitch, 3136.0 * pitch, 0.35, 0.001, 8.0 * decay, 0.05, pan);
				sound.AddNoise(0.0, 0.15 * length, 5200.0 * bright, 3200.0 * bright, 0.25, 0.001, 35.0 * decay, 2.0, false, pan);
				break;

			case 17: // Drum
				sound.AddKick(0.0, 1.0);
				sound.AddKick(0.28 * length, 0.85);
				sound.AddSnare(0.14 * length, 0.55);
				sound.AddSnare(0.42 * length, 0.6);
				for (int i = 0; i < 6; i++)
					sound.AddHat(i * 0.14 * length, i % 2 == 0 ? 0.2 : 0.12);
				break;

			case 18: // Cymbal
				sound.AddNoise(0.0, 0.95 * length, 7200.0 * bright, 5200.0 * bright, 0.85, 0.001, 3.8 * decay, 2.0, false, pan);
				sound.AddNoise(0.0, 0.6 * length, 9000.0 * bright, 8000.0 * bright, 0.3, 0.001, 6.0 * decay, 3.0, false, -pan);
				sound.AddTone(0.0, 0.25 * length, 480.0 * pitch, 420.0 * pitch, 0.25, 0.001, 12.0 * decay, 0.9, pan);
				break;

			case 19: // Horn
				for (int voice = 0; voice < 3; voice++)
				{
					double frequency = base * (0.5 + voice * 0.13);
					sound.AddTone(0.0, 0.85 * length, frequency, frequency * 0.985, 0.5, 0.03 * length, 1.4 * decay, 1.0, pan + (voice - 1) * 0.3f);
				}
				sound.AddNoise(0.0, 0.25 * length, 1200.0 * bright, 800.0, 0.1, 0.01, 8.0 * decay, 1.5, false, pan);
				sound.Drive(variant == 7 ? 1.7f : 1.25f);
				break;

			case 20: // Whistle
				sound.AddTone(0.0, 0.62 * length, base * 3.0, base * 5.2, 0.8, 0.02 * length, 2.3 * decay, 0.1, pan);
				sound.AddTone(0.08 * length, 0.45 * length, base * 3.4, base * 4.8, 0.25, 0.02, 3.0 * decay, 0.05, -pan);
				sound.AddNoise(0.0, 0.5 * length, 3500.0 * bright, 5500.0 * bright, 0.08, 0.04, 0.0, 4.0, true, pan);
				break;

			case 21: // Bubble
				for (int i = 0; i < 6; i++)
				{
					double start = i * 0.085 * length;
					double from = base * (1.4 + i * 0.35);
					double to = from * (1.8 + (i % 3) * 0.25);
					sound.AddTone(start, 0.12 * length, from, to, 0.6, 0.003, 16.0 * decay, 0.05, (i % 2 == 0 ? -1.0f : 1.0f) * 0.3f);
					sound.AddNoise(start, 0.025, 1800.0 * bright, 2600.0 * bright, 0.15, 0.001, 90.0, 2.5, false, pan);
				}
				break;

			case 22: // Water
				sound.AddNoise(0.0, 1.1 * length, 500.0 * bright, 280.0, 0.35, 0.12, 1.2 * decay, 1.2, false, pan);
				for (int i = 0; i < 9; i++)
				{
					double time = 0.95 * length * ((i * 5) % 9) / 9.0;
					double frequency = base * (2.0 + ((i * 3) % 5) * 0.4);
					sound.AddTone(time, 0.13 * length, frequency, frequency * 1.25, 0.45, 0.002, 20.0 * decay, 0.05, ((i * 4) % 7 - 3) * 0.2f);
					sound.AddNoise(time, 0.05, 2400.0 * bright, 1400.0, 0.18, 0.001, 70.0, 2.0, false, pan);
				}
				break;

			case 23: // Wind
				sound.AddNoise(0.0, 1.45 * length, 230.0 * bright, 520.0 * bright, 0.8, 0.3 * length, 0.35, 1.2, false, pan);
				sound.AddNoise(0.15 * length, 1.2 * length, 480.0 * bright, 190.0, 0.5, 0.25, 0.45, 1.5, false, -pan);
				sound.AddTone(0.0, 1.2 * length, base * 0.25, base * 0.3, 0.2, 0.4 * length, 0.4, 0.05, pan);
				break;

			default: // Glitch
				for (int i = 0; i < 14; i++)
				{
					double time = i * 0.042 * length + ((i * 7) % 5) * 0.003;
					if (i % 3 == 0)
						sound.AddNoise(time, 0.04, 1400.0 * bright + (i * 733) % 4800, 900.0, 0.8, 0.0005, 22.0 * decay, 3.0, false, (i % 5 - 2) * 0.32f);
					else
						sound.AddTone(time, 0.038, 170.0 * pitch + (i * 977) % 2200, 150.0 * pitch + (i * 541) % 1700, 0.55, 0.0005, 9.0 * decay, 1.0, (i % 5 - 2) * 0.3f);
				}
				break;
		}
	}

	static void BuildEffect(SoundBuilder& sound, const std::wstring& id)
	{
		if (id == L"whoosh")
		{
			sound.AddNoise(0.0, 0.35, 300.0, 2600.0, 1.0, 0.1, 0.0, 2.0, true, -0.4f);
			sound.AddNoise(0.34, 0.4, 2600.0, 250.0, 1.0, 0.002, 7.0, 2.0, false, 0.4f);
		}
		else if (id == L"riser")
		{
			sound.AddNoise(0.0, 2.4, 200.0, 7000.0, 0.8, 0.1, 0.0, 3.0, true);
			sound.AddTone(0.0, 2.4, 110.0, 880.0, 0.25, 2.0, 0.0, 0.3);
		}
		else if (id == L"impact")
		{
			sound.AddTone(0.0, 1.6, 95.0, 30.0, 1.0, 0.002, 3.2);
			sound.AddNoise(0.0, 0.9, 1400.0, 120.0, 0.8, 0.001, 6.0);
		}
		else if (id == L"pop")
			sound.AddTone(0.0, 0.12, 380.0, 1100.0, 1.0, 0.003, 26.0);
		else if (id == L"click")
		{
			sound.AddNoise(0.0, 0.03, 4200.0, 3000.0, 1.0, 0.0005, 180.0, 3.0);
			sound.AddTone(0.0, 0.04, 1700.0, 1200.0, 0.5, 0.0005, 120.0);
		}
		else if (id == L"ding")
		{
			for (int i = 0; i < 4; i++)
				sound.AddTone(0.0, 1.6, 1318.5 * (1.0 + i * 1.38), 1318.5 * (1.0 + i * 1.38), 0.6 / (i + 1.0), 0.002, 3.0 + i * 2.5);
		}
		else if (id == L"success")
		{
			const int notes[4] = { 0, 4, 7, 12 };
			for (int i = 0; i < 4; i++)
				sound.AddTone(i * 0.11, 0.7, SoundBuilder::Note(notes[i] + 12), SoundBuilder::Note(notes[i] + 12), 0.5, 0.004, 5.0, 0.15);
		}
		else if (id == L"error")
		{
			sound.AddTone(0.0, 0.22, 196.0, 190.0, 0.7, 0.004, 1.0, 1.0);
			sound.AddTone(0.26, 0.4, 147.0, 140.0, 0.7, 0.004, 2.0, 1.0);
		}
		else if (id == L"shutter")
		{
			sound.AddNoise(0.0, 0.05, 3800.0, 2200.0, 1.0, 0.0005, 70.0, 1.5);
			sound.AddNoise(0.11, 0.07, 2800.0, 1500.0, 0.8, 0.0005, 55.0, 1.5);
		}
		else if (id == L"typing")
		{
			const double times[9] = { 0.0, 0.13, 0.22, 0.37, 0.46, 0.6, 0.69, 0.84, 1.0 };
			for (int i = 0; i < 9; i++)
			{
				sound.AddNoise(times[i], 0.035, 2400.0 + i % 3 * 500.0, 1800.0, 0.7 + i % 2 * 0.3, 0.0005, 110.0, 2.5, false, (i % 3 - 1) * 0.3f);
				sound.AddTone(times[i], 0.04, 320.0, 200.0, 0.4, 0.0005, 90.0);
			}
		}
		else if (id == L"laser")
			sound.AddTone(0.0, 0.4, 2400.0, 160.0, 1.0, 0.002, 5.0, 0.6);
		else if (id == L"heartbeat")
		{
			for (int i = 0; i < 2; i++)
			{
				sound.AddTone(i * 0.95, 0.3, 72.0, 44.0, 1.0, 0.008, 14.0);
				sound.AddTone(i * 0.95 + 0.26, 0.3, 62.0, 40.0, 0.75, 0.008, 14.0);
			}
		}
		else if (id == L"boom")
		{
			sound.AddTone(0.0, 2.2, 74.0, 33.0, 1.3, 0.002, 2.0, 0.12);
			sound.AddTone(0.0, 0.5, 210.0, 60.0, 0.7, 0.001, 9.0);
			sound.AddNoise(0.0, 1.2, 420.0, 80.0, 0.5, 0.001, 4.5);
			sound.Drive(1.6f);
		}
		else if (id == L"bassdrop")
		{
			sound.AddNoise(0.0, 0.9, 400.0, 6000.0, 0.5, 0.05, 0.0, 2.5, true);
			sound.AddTone(0.9, 2.0, 170.0, 28.0, 1.4, 0.003, 1.1, 0.25);
			sound.AddNoise(0.9, 0.5, 2600.0, 200.0, 0.8, 0.001, 9.0);
			sound.Drive(1.5f);
		}
		else if (id == L"vinyl")
		{
			/* A record that's pulled back and forth. */
			sound.AddNoise(0.0, 0.13, 700.0, 2600.0, 0.9, 0.01, 2.0, 4.0);
			sound.AddNoise(0.13, 0.12, 2600.0, 600.0, 0.9, 0.005, 2.0, 4.0);
			sound.AddNoise(0.27, 0.34, 900.0, 4200.0, 1.0, 0.01, 3.0, 5.0);
			sound.AddTone(0.0, 0.25, 300.0, 900.0, 0.3, 0.01, 4.0, 0.6);
			sound.AddTone(0.27, 0.34, 260.0, 1300.0, 0.35, 0.01, 5.0, 0.6);
		}
		else if (id == L"rewind")
		{
			for (int i = 0; i < 26; i++)
				sound.AddTone(i * 0.045, 0.05, 500.0 + (i * 397) % 900 + i * 40.0, 900.0 + (i * 211) % 700 + i * 50.0, 0.4, 0.003, 8.0, 0.5, (i % 3 - 1) * 0.4f);
			sound.AddNoise(0.0, 1.25, 1500.0, 5200.0, 0.4, 0.05, 0.0, 2.0);
		}
		else if (id == L"airhorn")
		{
			const double starts[4] = { 0.0, 0.17, 0.34, 0.51 };
			for (int i = 0; i < 4; i++)
			{
				double length = i == 3 ? 0.85 : 0.13;
				for (int voice = 0; voice < 3; voice++)
					sound.AddTone(starts[i], length, 466.0 * (1.0 + voice * 0.004) * (voice == 2 ? 1.26 : 1.0), 452.0 * (1.0 + voice * 0.004) * (voice == 2 ? 1.26 : 1.0), 0.45, 0.012, 0.6, 1.0, voice * 0.4f - 0.4f);
			}
			sound.Drive(1.5f);
		}
		else if (id == L"fail")
		{
			const int notes[4] = { -2, -3, -4, -5 };
			for (int i = 0; i < 4; i++)
			{
				double frequency = SoundBuilder::Note(notes[i]);
				sound.AddTone(i * 0.36, i == 3 ? 1.1 : 0.32, frequency, frequency * (i == 3 ? 0.9 : 0.985), 0.6, 0.02, i == 3 ? 1.4 : 1.0, 0.7);
			}
		}
		else if (id == L"suspense")
		{
			for (int i = 0; i < 3; i++)
			{
				double time = i < 2 ? i * 0.32 : 0.64;
				double length = i < 2 ? 0.28 : 2.0;
				for (int key : { -24, -12, -9, -6 })
					sound.AddTone(time, length, SoundBuilder::Note(key - (i == 2 ? 1 : 0)), SoundBuilder::Note(key - (i == 2 ? 1 : 0)), 0.35, 0.006, i < 2 ? 5.0 : 1.6, 0.6, key * 0.02f + 0.3f);
				sound.AddTone(time, 0.6, 90.0, 40.0, 0.9, 0.002, 6.0);
			}
		}
		else if (id == L"cash")
		{
			sound.AddNoise(0.0, 0.05, 3000.0, 1800.0, 0.8, 0.001, 60.0, 2.0);
			sound.AddNoise(0.09, 0.08, 1800.0, 1200.0, 0.6, 0.001, 40.0, 2.0);
			for (int i = 0; i < 3; i++)
			{
				sound.AddTone(0.16, 1.0, 2093.0 * (1.0 + i * 0.77), 2093.0 * (1.0 + i * 0.77), 0.5 / (i + 1.0), 0.001, 4.0 + i * 2.0);
				sound.AddTone(0.24, 1.0, 2637.0 * (1.0 + i * 0.77), 2637.0 * (1.0 + i * 0.77), 0.5 / (i + 1.0), 0.001, 4.0 + i * 2.0);
			}
		}
		else if (id == L"cowbell")
		{
			sound.AddCowbell(0.0, 7, 0.8);
			sound.Drive(1.4f);
		}
		else if (id == L"glitch")
		{
			for (int i = 0; i < 14; i++)
			{
				double time = i * 0.045 + (i * 7 % 5) * 0.004;
				if (i % 3 == 0)
					sound.AddNoise(time, 0.035, 1200.0 + (i * 731) % 5200, 900.0, 0.8, 0.0005, 20.0, 3.0, false, (i % 5 - 2) * 0.35f);
				else
					sound.AddTone(time, 0.032, 180.0 + (i * 977) % 2400, 160.0 + (i * 541) % 1900, 0.5, 0.0005, 8.0, 1.0, (i % 5 - 2) * 0.35f);
			}
		}
		else if (id == L"swish")
			sound.AddNoise(0.0, 0.26, 900.0, 5200.0, 1.0, 0.06, 14.0, 2.5, false, 0.2f);
		else if (id == L"drumroll")
		{
			for (int i = 0; i < 44; i++)
				sound.AddSnare(i * 0.045, 0.2 + 0.5 * i / 44.0);
			sound.AddKick(2.0, 1.2);
			sound.AddNoise(2.0, 1.2, 7000.0, 5200.0, 0.8, 0.001, 3.5);
		}
		else if (id == L"bonk")
		{
			sound.AddTone(0.0, 0.3, 620.0, 380.0, 1.0, 0.001, 20.0, 0.15);
			sound.AddTone(0.0, 0.2, 1480.0, 1100.0, 0.4, 0.001, 38.0);
			sound.AddNoise(0.0, 0.03, 2200.0, 1200.0, 0.6, 0.0005, 120.0);
		}
		else if (id == L"levelup")
		{
			const int notes[6] = { 0, 4, 7, 12, 16, 19 };
			for (int i = 0; i < 6; i++)
				sound.AddTone(i * 0.075, i == 5 ? 0.7 : 0.09, SoundBuilder::Note(notes[i] + 12), SoundBuilder::Note(notes[i] + 12), 0.5, 0.002, i == 5 ? 4.0 : 3.0, 1.0);
		}
		else if (id.rfind(L"x_", 0) == 0)
		{
			static const wchar_t* const families[25] = { L"bell", L"chime", L"pop", L"click", L"whoosh", L"sweep", L"riser", L"impact", L"thud", L"tap", L"snap", L"buzz", L"blip", L"laser", L"zap", L"sparkle", L"coin", L"drum", L"cymbal", L"horn", L"whistle", L"bubble", L"water", L"wind", L"glitch" };
			static const wchar_t* const variants[10] = { L"soft", L"bright", L"deep", L"sharp", L"warm", L"cold", L"tiny", L"giant", L"fast", L"slow" };
			std::wstring key = id.substr(2);
			for (int family = 0; family < 25; family++)
			{
				for (int variant = 0; variant < 10; variant++)
				{
					if (key == std::wstring(variants[variant]) + L"_" + families[family])
					{
						BuildExtraEffect(sound, family, variant);
						return;
					}
				}
			}
		}
		else // Applause.
		{
			for (int i = 0; i < 420; i++)
			{
				double time = 3.2 * ((i * 7919) % 420) / 420.0;
				double level = std::min(1.0, time / 0.3) * std::min(1.0, (3.4 - time) / 1.4);
				sound.AddNoise(time, 0.03, 900.0 + (i * 53) % 1600, 900.0, level * 0.35, 0.0008, 95.0, 1.6, false, ((i * 31) % 100) / 50.0f - 1.0f);
			}
		}
	}

	static std::wstring GetSoundFolder()
	{
		wchar_t folder[MAX_PATH] = {};
		if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, folder)))
			return L"";

		std::wstring path = std::wstring(folder) + L"\\QuickCut";
		CreateDirectoryW(path.c_str(), nullptr);
		path += L"\\Sounds";
		CreateDirectoryW(path.c_str(), nullptr);
		return path + L"\\";
	}
}




const std::vector<QuickCut::LibrarySound>& QuickCut::GetLibrarySounds()
{
	static const std::vector<LibrarySound> sounds =
	{
		{ L"upbeat", L"Upbeat", true, 16.0 }, { L"calm", L"Calm", true, 32.0 }, { L"lofi", L"Lo-fi", true, 22.0 }, { L"chiptune", L"Chiptune", true, 15.0 }, { L"dreamy", L"Dreamy", true, 32.0 }, { L"dance", L"Dance", true, 30.1 }, { L"cinematic", L"Cinematic", true, 36.0 }, { L"hiphop", L"Hip-hop", true, 27.4 }, { L"funny", L"Funny", true, 26.2 }, { L"holidays", L"Holidays", true, 28.8 },
		{ L"whoosh", L"Whoosh", false, 0.8 }, { L"riser", L"Riser", false, 2.45 }, { L"impact", L"Impact", false, 1.6 }, { L"pop", L"Pop", false, 0.15 }, { L"click", L"Click", false, 0.1 },
		{ L"ding", L"Ding", false, 1.6 }, { L"success", L"Success", false, 1.1 }, { L"error", L"Mistake", false, 0.7 }, { L"shutter", L"Camera shutter", false, 0.25 }, { L"typing", L"Typing", false, 1.1 },
		{ L"laser", L"Laser", false, 0.45 }, { L"heartbeat", L"Heartbeat", false, 1.9 }, { L"applause", L"Applause", false, 3.4 },

		{ L"phonk", L"Phonk", true, 32.0, true }, { L"trap", L"Trap", true, 32.0, true }, { L"hype", L"Hype", true, 32.0, true }, { L"dark", L"Cold stare", true, 32.0, true },
		{ L"boom", L"Deep boom", false, 2.2, true }, { L"bassdrop", L"Bass drop", false, 2.9, true }, { L"vinyl", L"Record scratch", false, 0.65, true }, { L"rewind", L"Tape rewind", false, 1.3, true }, { L"airhorn", L"Air horn", false, 1.4, true },
		{ L"fail", L"Sad trombone", false, 2.2, true }, { L"suspense", L"Suspense", false, 2.7, true }, { L"cash", L"Cash register", false, 1.3, true }, { L"cowbell", L"Cowbell", false, 0.4, true }, { L"glitch", L"Glitch", false, 0.7, true },
		{ L"swish", L"Quick swish", false, 0.3, true }, { L"drumroll", L"Drum roll", false, 3.2, true }, { L"bonk", L"Bonk", false, 0.35, true }, { L"levelup", L"Level up", false, 1.1, true },

		/* Twenty-four more songs, twelve styles of two pieces each. */
		{ L"m_neon_drive", L"Neon Drive", true, 28.0 }, { L"m_night_runner", L"Night Runner", true, 28.8 }, { L"m_campfire_guitar", L"Campfire Guitar", true, 26.1 }, { L"m_sunny_ukulele", L"Sunny Ukulele", true, 24.4 },
		{ L"m_piano_letters", L"Piano Letters", true, 31.6 }, { L"m_cinema_lights", L"Cinema Lights", true, 35.3 }, { L"m_city_funk", L"City Funk", true, 27.2 }, { L"m_disco_pocket", L"Disco Pocket", true, 24.4 },
		{ L"m_midnight_jazz", L"Midnight Jazz", true, 27.3 }, { L"m_sunday_lounge", L"Sunday Lounge", true, 30.0 }, { L"m_deep_space", L"Deep Space", true, 40.0 }, { L"m_weightless", L"Weightless", true, 36.4 },
		{ L"m_pixel_quest", L"Pixel Quest", true, 21.8 }, { L"m_boss_rush", L"Boss Rush", true, 19.2 }, { L"m_island_time", L"Island Time", true, 25.7 }, { L"m_sunset_ska", L"Sunset Ska", true, 25.0 },
		{ L"m_trap_nights", L"Trap Nights", true, 30.9 }, { L"m_hood_bounce", L"Hood Bounce", true, 31.6 }, { L"m_epic_rise", L"Epic Rise", true, 29.3 }, { L"m_heros_march", L"Hero's March", true, 27.7 },
		{ L"m_jingle_bells", L"Jingle Bells", true, 25.7 }, { L"m_cozy_holidays", L"Cozy Holidays", true, 27.3 }, { L"m_music_box", L"Music Box", true, 30.0 }, { L"m_sweet_dreams", L"Sweet Dreams", true, 33.8 },

		/* Sixteen more songs in eight modern styles, two pieces each. */
		{ L"m_house_lights", L"House Lights", true, 28.8 }, { L"m_velvet_groove", L"Velvet Groove", true, 26.7 },
		{ L"m_golden_coast", L"Golden Coast", true, 27.7 }, { L"m_sunbeat", L"Sunbeat", true, 25.6 },
		{ L"m_night_drill", L"Night Drill", true, 30.0 }, { L"m_cold_streets", L"Cold Streets", true, 28.8 },
		{ L"m_neon_skies", L"Neon Skies", true, 29.5 }, { L"m_cloud_surge", L"Cloud Surge", true, 27.2 },
		{ L"m_fiesta_azul", L"Fiesta Azul", true, 26.4 }, { L"m_bailando_sol", L"Bailando Sol", true, 28.0 },
		{ L"m_hyperdrive", L"Hyperdrive", true, 30.7 }, { L"m_midnight_express", L"Midnight Express", true, 29.1 },
		{ L"m_rainy_window", L"Rainy Window", true, 32.0 }, { L"m_slow_sunday", L"Slow Sunday", true, 34.0 },
		{ L"m_retro_future", L"Retro Future", true, 28.2 }, { L"m_starlight_drive", L"Starlight Drive", true, 30.4 },

		/* The 250 bonus sound effects, twenty-five families of ten characters. */
		{ L"x_soft_bell", L"Soft Bell", false, 2.07 },
		{ L"x_bright_bell", L"Bright Bell", false, 1.53 },
		{ L"x_deep_bell", L"Deep Bell", false, 2.43 },
		{ L"x_sharp_bell", L"Sharp Bell", false, 1.26 },
		{ L"x_warm_bell", L"Warm Bell", false, 1.98 },
		{ L"x_cold_bell", L"Cold Bell", false, 1.80 },
		{ L"x_tiny_bell", L"Tiny Bell", false, 1.08 },
		{ L"x_giant_bell", L"Giant Bell", false, 2.88 },
		{ L"x_fast_bell", L"Fast Bell", false, 1.35 },
		{ L"x_slow_bell", L"Slow Bell", false, 2.70 },
		{ L"x_soft_chime", L"Soft Chime", false, 1.61 },
		{ L"x_bright_chime", L"Bright Chime", false, 1.19 },
		{ L"x_deep_chime", L"Deep Chime", false, 1.89 },
		{ L"x_sharp_chime", L"Sharp Chime", false, 0.98 },
		{ L"x_warm_chime", L"Warm Chime", false, 1.54 },
		{ L"x_cold_chime", L"Cold Chime", false, 1.40 },
		{ L"x_tiny_chime", L"Tiny Chime", false, 0.84 },
		{ L"x_giant_chime", L"Giant Chime", false, 2.24 },
		{ L"x_fast_chime", L"Fast Chime", false, 1.05 },
		{ L"x_slow_chime", L"Slow Chime", false, 2.10 },
		{ L"x_soft_pop", L"Soft Pop", false, 0.34 },
		{ L"x_bright_pop", L"Bright Pop", false, 0.26 },
		{ L"x_deep_pop", L"Deep Pop", false, 0.41 },
		{ L"x_sharp_pop", L"Sharp Pop", false, 0.21 },
		{ L"x_warm_pop", L"Warm Pop", false, 0.33 },
		{ L"x_cold_pop", L"Cold Pop", false, 0.30 },
		{ L"x_tiny_pop", L"Tiny Pop", false, 0.18 },
		{ L"x_giant_pop", L"Giant Pop", false, 0.48 },
		{ L"x_fast_pop", L"Fast Pop", false, 0.22 },
		{ L"x_slow_pop", L"Slow Pop", false, 0.45 },
		{ L"x_soft_click", L"Soft Click", false, 0.17 },
		{ L"x_bright_click", L"Bright Click", false, 0.13 },
		{ L"x_deep_click", L"Deep Click", false, 0.20 },
		{ L"x_sharp_click", L"Sharp Click", false, 0.10 },
		{ L"x_warm_click", L"Warm Click", false, 0.17 },
		{ L"x_cold_click", L"Cold Click", false, 0.15 },
		{ L"x_tiny_click", L"Tiny Click", false, 0.09 },
		{ L"x_giant_click", L"Giant Click", false, 0.24 },
		{ L"x_fast_click", L"Fast Click", false, 0.11 },
		{ L"x_slow_click", L"Slow Click", false, 0.22 },
		{ L"x_soft_whoosh", L"Soft Whoosh", false, 0.92 },
		{ L"x_bright_whoosh", L"Bright Whoosh", false, 0.68 },
		{ L"x_deep_whoosh", L"Deep Whoosh", false, 1.08 },
		{ L"x_sharp_whoosh", L"Sharp Whoosh", false, 0.56 },
		{ L"x_warm_whoosh", L"Warm Whoosh", false, 0.88 },
		{ L"x_cold_whoosh", L"Cold Whoosh", false, 0.80 },
		{ L"x_tiny_whoosh", L"Tiny Whoosh", false, 0.48 },
		{ L"x_giant_whoosh", L"Giant Whoosh", false, 1.28 },
		{ L"x_fast_whoosh", L"Fast Whoosh", false, 0.60 },
		{ L"x_slow_whoosh", L"Slow Whoosh", false, 1.20 },
		{ L"x_soft_sweep", L"Soft Sweep", false, 0.80 },
		{ L"x_bright_sweep", L"Bright Sweep", false, 0.59 },
		{ L"x_deep_sweep", L"Deep Sweep", false, 0.94 },
		{ L"x_sharp_sweep", L"Sharp Sweep", false, 0.49 },
		{ L"x_warm_sweep", L"Warm Sweep", false, 0.77 },
		{ L"x_cold_sweep", L"Cold Sweep", false, 0.70 },
		{ L"x_tiny_sweep", L"Tiny Sweep", false, 0.42 },
		{ L"x_giant_sweep", L"Giant Sweep", false, 1.12 },
		{ L"x_fast_sweep", L"Fast Sweep", false, 0.52 },
		{ L"x_slow_sweep", L"Slow Sweep", false, 1.05 },
		{ L"x_soft_riser", L"Soft Riser", false, 2.07 },
		{ L"x_bright_riser", L"Bright Riser", false, 1.53 },
		{ L"x_deep_riser", L"Deep Riser", false, 2.43 },
		{ L"x_sharp_riser", L"Sharp Riser", false, 1.26 },
		{ L"x_warm_riser", L"Warm Riser", false, 1.98 },
		{ L"x_cold_riser", L"Cold Riser", false, 1.80 },
		{ L"x_tiny_riser", L"Tiny Riser", false, 1.08 },
		{ L"x_giant_riser", L"Giant Riser", false, 2.88 },
		{ L"x_fast_riser", L"Fast Riser", false, 1.35 },
		{ L"x_slow_riser", L"Slow Riser", false, 2.70 },
		{ L"x_soft_impact", L"Soft Impact", false, 1.84 },
		{ L"x_bright_impact", L"Bright Impact", false, 1.36 },
		{ L"x_deep_impact", L"Deep Impact", false, 2.16 },
		{ L"x_sharp_impact", L"Sharp Impact", false, 1.12 },
		{ L"x_warm_impact", L"Warm Impact", false, 1.76 },
		{ L"x_cold_impact", L"Cold Impact", false, 1.60 },
		{ L"x_tiny_impact", L"Tiny Impact", false, 0.96 },
		{ L"x_giant_impact", L"Giant Impact", false, 2.56 },
		{ L"x_fast_impact", L"Fast Impact", false, 1.20 },
		{ L"x_slow_impact", L"Slow Impact", false, 2.40 },
		{ L"x_soft_thud", L"Soft Thud", false, 0.57 },
		{ L"x_bright_thud", L"Bright Thud", false, 0.42 },
		{ L"x_deep_thud", L"Deep Thud", false, 0.68 },
		{ L"x_sharp_thud", L"Sharp Thud", false, 0.35 },
		{ L"x_warm_thud", L"Warm Thud", false, 0.55 },
		{ L"x_cold_thud", L"Cold Thud", false, 0.50 },
		{ L"x_tiny_thud", L"Tiny Thud", false, 0.30 },
		{ L"x_giant_thud", L"Giant Thud", false, 0.80 },
		{ L"x_fast_thud", L"Fast Thud", false, 0.38 },
		{ L"x_slow_thud", L"Slow Thud", false, 0.75 },
		{ L"x_soft_tap", L"Soft Tap", false, 0.17 },
		{ L"x_bright_tap", L"Bright Tap", false, 0.13 },
		{ L"x_deep_tap", L"Deep Tap", false, 0.20 },
		{ L"x_sharp_tap", L"Sharp Tap", false, 0.10 },
		{ L"x_warm_tap", L"Warm Tap", false, 0.17 },
		{ L"x_cold_tap", L"Cold Tap", false, 0.15 },
		{ L"x_tiny_tap", L"Tiny Tap", false, 0.09 },
		{ L"x_giant_tap", L"Giant Tap", false, 0.24 },
		{ L"x_fast_tap", L"Fast Tap", false, 0.11 },
		{ L"x_slow_tap", L"Slow Tap", false, 0.22 },
		{ L"x_soft_snap", L"Soft Snap", false, 0.23 },
		{ L"x_bright_snap", L"Bright Snap", false, 0.17 },
		{ L"x_deep_snap", L"Deep Snap", false, 0.27 },
		{ L"x_sharp_snap", L"Sharp Snap", false, 0.14 },
		{ L"x_warm_snap", L"Warm Snap", false, 0.22 },
		{ L"x_cold_snap", L"Cold Snap", false, 0.20 },
		{ L"x_tiny_snap", L"Tiny Snap", false, 0.12 },
		{ L"x_giant_snap", L"Giant Snap", false, 0.32 },
		{ L"x_fast_snap", L"Fast Snap", false, 0.15 },
		{ L"x_slow_snap", L"Slow Snap", false, 0.30 },
		{ L"x_soft_buzz", L"Soft Buzz", false, 0.52 },
		{ L"x_bright_buzz", L"Bright Buzz", false, 0.38 },
		{ L"x_deep_buzz", L"Deep Buzz", false, 0.61 },
		{ L"x_sharp_buzz", L"Sharp Buzz", false, 0.32 },
		{ L"x_warm_buzz", L"Warm Buzz", false, 0.50 },
		{ L"x_cold_buzz", L"Cold Buzz", false, 0.45 },
		{ L"x_tiny_buzz", L"Tiny Buzz", false, 0.27 },
		{ L"x_giant_buzz", L"Giant Buzz", false, 0.72 },
		{ L"x_fast_buzz", L"Fast Buzz", false, 0.34 },
		{ L"x_slow_buzz", L"Slow Buzz", false, 0.68 },
		{ L"x_soft_blip", L"Soft Blip", false, 0.29 },
		{ L"x_bright_blip", L"Bright Blip", false, 0.21 },
		{ L"x_deep_blip", L"Deep Blip", false, 0.34 },
		{ L"x_sharp_blip", L"Sharp Blip", false, 0.17 },
		{ L"x_warm_blip", L"Warm Blip", false, 0.28 },
		{ L"x_cold_blip", L"Cold Blip", false, 0.25 },
		{ L"x_tiny_blip", L"Tiny Blip", false, 0.15 },
		{ L"x_giant_blip", L"Giant Blip", false, 0.40 },
		{ L"x_fast_blip", L"Fast Blip", false, 0.19 },
		{ L"x_slow_blip", L"Slow Blip", false, 0.38 },
		{ L"x_soft_laser", L"Soft Laser", false, 0.52 },
		{ L"x_bright_laser", L"Bright Laser", false, 0.38 },
		{ L"x_deep_laser", L"Deep Laser", false, 0.61 },
		{ L"x_sharp_laser", L"Sharp Laser", false, 0.32 },
		{ L"x_warm_laser", L"Warm Laser", false, 0.50 },
		{ L"x_cold_laser", L"Cold Laser", false, 0.45 },
		{ L"x_tiny_laser", L"Tiny Laser", false, 0.27 },
		{ L"x_giant_laser", L"Giant Laser", false, 0.72 },
		{ L"x_fast_laser", L"Fast Laser", false, 0.34 },
		{ L"x_slow_laser", L"Slow Laser", false, 0.68 },
		{ L"x_soft_zap", L"Soft Zap", false, 0.40 },
		{ L"x_bright_zap", L"Bright Zap", false, 0.30 },
		{ L"x_deep_zap", L"Deep Zap", false, 0.47 },
		{ L"x_sharp_zap", L"Sharp Zap", false, 0.24 },
		{ L"x_warm_zap", L"Warm Zap", false, 0.39 },
		{ L"x_cold_zap", L"Cold Zap", false, 0.35 },
		{ L"x_tiny_zap", L"Tiny Zap", false, 0.21 },
		{ L"x_giant_zap", L"Giant Zap", false, 0.56 },
		{ L"x_fast_zap", L"Fast Zap", false, 0.26 },
		{ L"x_slow_zap", L"Slow Zap", false, 0.52 },
		{ L"x_soft_sparkle", L"Soft Sparkle", false, 1.38 },
		{ L"x_bright_sparkle", L"Bright Sparkle", false, 1.02 },
		{ L"x_deep_sparkle", L"Deep Sparkle", false, 1.62 },
		{ L"x_sharp_sparkle", L"Sharp Sparkle", false, 0.84 },
		{ L"x_warm_sparkle", L"Warm Sparkle", false, 1.32 },
		{ L"x_cold_sparkle", L"Cold Sparkle", false, 1.20 },
		{ L"x_tiny_sparkle", L"Tiny Sparkle", false, 0.72 },
		{ L"x_giant_sparkle", L"Giant Sparkle", false, 1.92 },
		{ L"x_fast_sparkle", L"Fast Sparkle", false, 0.90 },
		{ L"x_slow_sparkle", L"Slow Sparkle", false, 1.80 },
		{ L"x_soft_coin", L"Soft Coin", false, 0.92 },
		{ L"x_bright_coin", L"Bright Coin", false, 0.68 },
		{ L"x_deep_coin", L"Deep Coin", false, 1.08 },
		{ L"x_sharp_coin", L"Sharp Coin", false, 0.56 },
		{ L"x_warm_coin", L"Warm Coin", false, 0.88 },
		{ L"x_cold_coin", L"Cold Coin", false, 0.80 },
		{ L"x_tiny_coin", L"Tiny Coin", false, 0.48 },
		{ L"x_giant_coin", L"Giant Coin", false, 1.28 },
		{ L"x_fast_coin", L"Fast Coin", false, 0.60 },
		{ L"x_slow_coin", L"Slow Coin", false, 1.20 },
		{ L"x_soft_drum", L"Soft Drum", false, 1.03 },
		{ L"x_bright_drum", L"Bright Drum", false, 0.77 },
		{ L"x_deep_drum", L"Deep Drum", false, 1.22 },
		{ L"x_sharp_drum", L"Sharp Drum", false, 0.63 },
		{ L"x_warm_drum", L"Warm Drum", false, 0.99 },
		{ L"x_cold_drum", L"Cold Drum", false, 0.90 },
		{ L"x_tiny_drum", L"Tiny Drum", false, 0.54 },
		{ L"x_giant_drum", L"Giant Drum", false, 1.44 },
		{ L"x_fast_drum", L"Fast Drum", false, 0.68 },
		{ L"x_slow_drum", L"Slow Drum", false, 1.35 },
		{ L"x_soft_cymbal", L"Soft Cymbal", false, 1.15 },
		{ L"x_bright_cymbal", L"Bright Cymbal", false, 0.85 },
		{ L"x_deep_cymbal", L"Deep Cymbal", false, 1.35 },
		{ L"x_sharp_cymbal", L"Sharp Cymbal", false, 0.70 },
		{ L"x_warm_cymbal", L"Warm Cymbal", false, 1.10 },
		{ L"x_cold_cymbal", L"Cold Cymbal", false, 1.00 },
		{ L"x_tiny_cymbal", L"Tiny Cymbal", false, 0.60 },
		{ L"x_giant_cymbal", L"Giant Cymbal", false, 1.60 },
		{ L"x_fast_cymbal", L"Fast Cymbal", false, 0.75 },
		{ L"x_slow_cymbal", L"Slow Cymbal", false, 1.50 },
		{ L"x_soft_horn", L"Soft Horn", false, 1.15 },
		{ L"x_bright_horn", L"Bright Horn", false, 0.85 },
		{ L"x_deep_horn", L"Deep Horn", false, 1.35 },
		{ L"x_sharp_horn", L"Sharp Horn", false, 0.70 },
		{ L"x_warm_horn", L"Warm Horn", false, 1.10 },
		{ L"x_cold_horn", L"Cold Horn", false, 1.00 },
		{ L"x_tiny_horn", L"Tiny Horn", false, 0.60 },
		{ L"x_giant_horn", L"Giant Horn", false, 1.60 },
		{ L"x_fast_horn", L"Fast Horn", false, 0.75 },
		{ L"x_slow_horn", L"Slow Horn", false, 1.50 },
		{ L"x_soft_whistle", L"Soft Whistle", false, 0.92 },
		{ L"x_bright_whistle", L"Bright Whistle", false, 0.68 },
		{ L"x_deep_whistle", L"Deep Whistle", false, 1.08 },
		{ L"x_sharp_whistle", L"Sharp Whistle", false, 0.56 },
		{ L"x_warm_whistle", L"Warm Whistle", false, 0.88 },
		{ L"x_cold_whistle", L"Cold Whistle", false, 0.80 },
		{ L"x_tiny_whistle", L"Tiny Whistle", false, 0.48 },
		{ L"x_giant_whistle", L"Giant Whistle", false, 1.28 },
		{ L"x_fast_whistle", L"Fast Whistle", false, 0.60 },
		{ L"x_slow_whistle", L"Slow Whistle", false, 1.20 },
		{ L"x_soft_bubble", L"Soft Bubble", false, 0.80 },
		{ L"x_bright_bubble", L"Bright Bubble", false, 0.59 },
		{ L"x_deep_bubble", L"Deep Bubble", false, 0.94 },
		{ L"x_sharp_bubble", L"Sharp Bubble", false, 0.49 },
		{ L"x_warm_bubble", L"Warm Bubble", false, 0.77 },
		{ L"x_cold_bubble", L"Cold Bubble", false, 0.70 },
		{ L"x_tiny_bubble", L"Tiny Bubble", false, 0.42 },
		{ L"x_giant_bubble", L"Giant Bubble", false, 1.12 },
		{ L"x_fast_bubble", L"Fast Bubble", false, 0.52 },
		{ L"x_slow_bubble", L"Slow Bubble", false, 1.05 },
		{ L"x_soft_water", L"Soft Water", false, 1.38 },
		{ L"x_bright_water", L"Bright Water", false, 1.02 },
		{ L"x_deep_water", L"Deep Water", false, 1.62 },
		{ L"x_sharp_water", L"Sharp Water", false, 0.84 },
		{ L"x_warm_water", L"Warm Water", false, 1.32 },
		{ L"x_cold_water", L"Cold Water", false, 1.20 },
		{ L"x_tiny_water", L"Tiny Water", false, 0.72 },
		{ L"x_giant_water", L"Giant Water", false, 1.92 },
		{ L"x_fast_water", L"Fast Water", false, 0.90 },
		{ L"x_slow_water", L"Slow Water", false, 1.80 },
		{ L"x_soft_wind", L"Soft Wind", false, 1.84 },
		{ L"x_bright_wind", L"Bright Wind", false, 1.36 },
		{ L"x_deep_wind", L"Deep Wind", false, 2.16 },
		{ L"x_sharp_wind", L"Sharp Wind", false, 1.12 },
		{ L"x_warm_wind", L"Warm Wind", false, 1.76 },
		{ L"x_cold_wind", L"Cold Wind", false, 1.60 },
		{ L"x_tiny_wind", L"Tiny Wind", false, 0.96 },
		{ L"x_giant_wind", L"Giant Wind", false, 2.56 },
		{ L"x_fast_wind", L"Fast Wind", false, 1.20 },
		{ L"x_slow_wind", L"Slow Wind", false, 2.40 },
		{ L"x_soft_glitch", L"Soft Glitch", false, 0.80 },
		{ L"x_bright_glitch", L"Bright Glitch", false, 0.59 },
		{ L"x_deep_glitch", L"Deep Glitch", false, 0.94 },
		{ L"x_sharp_glitch", L"Sharp Glitch", false, 0.49 },
		{ L"x_warm_glitch", L"Warm Glitch", false, 0.77 },
		{ L"x_cold_glitch", L"Cold Glitch", false, 0.70 },
		{ L"x_tiny_glitch", L"Tiny Glitch", false, 0.42 },
		{ L"x_giant_glitch", L"Giant Glitch", false, 1.12 },
		{ L"x_fast_glitch", L"Fast Glitch", false, 0.52 },
		{ L"x_slow_glitch", L"Slow Glitch", false, 1.05 },
	};

	return sounds;
}

std::shared_ptr<QuickCut::MediaAsset> QuickCut::GetLibrarySoundAsset(int index)
{
	static std::map<int, std::shared_ptr<MediaAsset>> assets;
	if (index < 0 || index >= (int)GetLibrarySounds().size())
		return nullptr;

	auto known = assets.find(index);
	if (known != assets.end())
		return known->second;

	const LibrarySound& info = GetLibrarySounds()[(size_t)index];
	std::wstring path = GetSoundFolder() + info.id + L".wav";
	if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		SoundBuilder sound(info.seconds);
		if (info.isMusic && info.isTrending)
			BuildTrendMusic(sound, info.id, info.seconds);
		else if (info.isMusic && index >= 41)
			BuildExtraMusic(sound, index - 41, info.seconds);
		else if (info.isMusic)
		{
			BuildMusic(sound, index, info.seconds);
			sound.AddEcho(0.31, index == 3 ? 0.12f : 0.25f);
		}
		else
			BuildEffect(sound, info.id);

		if (sound.Write(path) == false)
			return nullptr;
	}

	auto asset = std::make_shared<MediaAsset>();
	asset->info.path = path;
	asset->info.fileName = std::wstring(info.id) + L".wav";
	asset->info.mediaType = MediaType::Audio;
	asset->info.container = MediaContainer::Wav;
	asset->info.audioCodec = L"pcm_s16le";
	asset->info.codecName = L"pcm_s16le";
	asset->info.audioChannels = 2;
	asset->info.audioSampleRate = sampleRate;
	asset->info.durationSeconds = info.seconds;
	asset->info.hasAudio = true;
	asset->info.isSupported = true;
	DecodeAudioWaveform(path, asset->info, asset->waveform, 128);
	assets[index] = asset;
	return asset;
}
