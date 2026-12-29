#include "ProjectFile.h"

#include "Settings.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <functional>
#include <map>
#include <set>
#include <thread>

#include <shellapi.h>
#include <shlobj.h>

#include "SoundLibrary.h"






namespace QuickCut
{
	static const wchar_t* const extension = L".qcproj";

	/* The names of the values in the file. They have to stay the same, the order in the enumeration may change. */
	static std::wstring GetPropertyKey(ClipProperty property)
	{
		static const std::vector<std::wstring> keys = []()
		{
			std::vector<std::wstring> list =
			{
				L"scaleX", L"scaleY", L"positionX", L"positionY", L"rotation", L"opacity", L"keyStrength", L"keyShadow",
				L"maskX", L"maskY", L"maskWidth", L"maskHeight", L"maskRotation", L"maskFeather", L"maskRounding", L"skinSmoothing", L"skinBrightness", L"skinWarmth", L"volume",
				L"autoStrength", L"matchStrength", L"lutStrength", L"temperature", L"tint", L"saturation", L"exposure", L"contrast", L"highlights", L"shadows", L"whites", L"blacks", L"brilliance", L"sharpness", L"clarity", L"grain", L"fade", L"vignette",
			};
			for (const wchar_t* name : { L"hue", L"colorSaturation", L"colorBrightness" })
			{
				for (int i = 0; i < 8; i++)
					list.push_back(name + std::to_wstring(i));
			}
			for (const wchar_t* name : { L"colorMaskX", L"colorMaskY", L"colorMaskWidth", L"colorMaskHeight", L"colorMaskRotation", L"colorMaskFeather", L"colorMaskRounding" })
				list.push_back(name);
			return list;
		}();

		return keys[(size_t)property];
	}

	static std::string ToUtf8(const std::wstring& text)
	{
		int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
		std::string bytes((size_t)length, '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), bytes.data(), length, nullptr, nullptr);
		return bytes;
	}

	static std::wstring FromUtf8(const std::string& bytes)
	{
		int length = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
		std::wstring text((size_t)length, L'\0');
		MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), text.data(), length);
		return text;
	}

	static bool ReadBytes(const std::wstring& path, std::string& bytes)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		std::vector<char> buffer(65536);
		DWORD count = 0;
		while (ReadFile(file, buffer.data(), (DWORD)buffer.size(), &count, nullptr) && count > 0)
			bytes.append(buffer.data(), count);
		CloseHandle(file);
		return true;
	}

	/* First into another file, so a full disk or a crash never destroys the last good version. */
	static bool WriteBytes(const std::wstring& path, const std::string& bytes)
	{
		std::wstring temporary = path + L".new";
		HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		DWORD written = 0;
		bool isWritten = WriteFile(file, bytes.data(), (DWORD)bytes.size(), &written, nullptr) && written == bytes.size() && FlushFileBuffers(file);
		CloseHandle(file);
		if (isWritten && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
			return true;

		DeleteFileW(temporary.c_str());
		return false;
	}

	static std::vector<std::wstring> SplitText(const std::wstring& text, wchar_t separator)
	{
		std::vector<std::wstring> parts;
		size_t start = 0;
		while (start <= text.size())
		{
			size_t end = std::min(text.find(separator, start), text.size());
			if (end > start)
				parts.push_back(text.substr(start, end - start));
			start = end + 1;
		}
		return parts;
	}

	static std::wstring NumberText(double value)
	{
		wchar_t buffer[48] = {};
		swprintf(buffer, 48, L"%.6g", value);
		return buffer;
	}

	static double ToNumber(const std::wstring& text)
	{
		return std::wcstod(text.c_str(), nullptr);
	}




	/* One block of the file, "[clip]" with its lines. */
	struct FileSection
	{
		std::wstring name;
		std::map<std::wstring, std::wstring> values;
	};




	/* Writes the fields it's shown that aren't the default. */
	class FieldWriter
	{
	private:
		std::wstring& text;


	public:
		explicit FieldWriter(std::wstring& text) : text(text)
		{
		}

		void Add(const std::wstring& key, const std::wstring& value)
		{
			std::wstring escaped;
			for (wchar_t character : value)
				escaped += character == L'\\' ? L"\\\\" : character == L'\n' ? L"\\n" : character == L'\r' ? L"" : std::wstring(1, character);
			text += key + L"=" + escaped + L"\n";
		}

		void Visit(const wchar_t* key, std::wstring& value, const std::wstring& fallback) { if (value != fallback) Add(key, value); }
		void Visit(const wchar_t* key, bool& value, bool fallback) { if (value != fallback) Add(key, value ? L"1" : L"0"); }
		void Visit(const wchar_t* key, int& value, int fallback) { if (value != fallback) Add(key, std::to_wstring(value)); }
		void Visit(const wchar_t* key, float& value, float fallback) { if (value != fallback) Add(key, NumberText(value)); }
		void Visit(const wchar_t* key, double& value, double fallback) { if (value != fallback) { wchar_t buffer[48] = {}; swprintf(buffer, 48, L"%.6f", value); Add(key, buffer); } }

		void Visit(const wchar_t* key, Color& value, Color fallback)
		{
			if (value.R() == fallback.R() && value.G() == fallback.G() && value.B() == fallback.B())
				return;

			wchar_t buffer[16] = {};
			swprintf(buffer, 16, L"%02X%02X%02X", (int)value.R(), (int)value.G(), (int)value.B());
			Add(key, buffer);
		}

		void Visit(const wchar_t* key, CurvePoints& value, const CurvePoints& fallback)
		{
			if (value == fallback)
				return;

			std::wstring list;
			for (const std::pair<float, float>& point : value)
				list += NumberText(point.first) + L":" + NumberText(point.second) + L";";
			Add(key, list);
		}

		void Visit(const wchar_t* key, KeyframeTracks& value, const std::function<std::wstring(int)>& getName, int count)
		{
			for (int i = 0; i < count; i++)
			{
				const std::vector<Keyframe>* track = value.GetTrack(i);
				if (track == nullptr)
					continue;

				std::wstring list;
				for (const Keyframe& keyframe : *track)
				{
					/* Older versions don't know the curves, they get the movement that's the most similar one. */
					KeyframeEasing easing = keyframe.easing == KeyframeEasing::Custom ? KeyframeEasing::EaseInOut : keyframe.easing;
					list += NumberText(keyframe.seconds) + L":" + NumberText(keyframe.value) + L":" + std::to_wstring((int)easing) + L";";
				}
				Add(key + getName(i), list);
				std::wstring curves;
				for (const Keyframe& keyframe : *track)
				{
					if (keyframe.easing == KeyframeEasing::Custom)
						curves += NumberText(keyframe.seconds) + L":" + NumberText(keyframe.curve.x1) + L":" + NumberText(keyframe.curve.y1) + L":" + NumberText(keyframe.curve.x2) + L":" + NumberText(keyframe.curve.y2) + L";";
				}
				if (curves.empty() == false)
					Add(L"curveOf." + (key + getName(i)), curves);
			}
		}

		void Visit(const wchar_t* key, std::shared_ptr<const MotionTrack>& value)
		{
			if (value == nullptr)
				return;

			std::wstring list = NumberText(value->step) + L";";
			for (const MotionSample& sample : value->samples)
				list += NumberText(sample.x) + L":" + NumberText(sample.y) + L":" + NumberText(sample.rotation) + L";";
			Add(key, list);
		}
	};




	/* What a clip shows doesn't depend on its sound. The cache and the change check leave the sound out. */
	static void StripAudio(ClipSettings& settings)
	{
		const ClipSettings plain;
		settings.values[(size_t)ClipProperty::Volume] = plain.values[(size_t)ClipProperty::Volume];
		settings.keyframes.RemoveTrack((int)ClipProperty::Volume);
		settings.audioTrack = plain.audioTrack;
		settings.isSoundChanged = plain.isSoundChanged;
		settings.fadeInSeconds = plain.fadeInSeconds;
		settings.fadeOutSeconds = plain.fadeOutSeconds;
		settings.isDucked = plain.isDucked;
		settings.duckDecibels = plain.duckDecibels;
		settings.beats = nullptr;
		settings.isEqualized = plain.isEqualized;
		settings.equalizer = plain.equalizer;
		settings.isNormalized = plain.isNormalized;
		settings.isVoiceEnhanced = plain.isVoiceEnhanced;
		settings.isNoiseReduced = plain.isNoiseReduced;
		settings.separation = plain.separation;
		settings.channels = plain.channels;
		settings.voice = plain.voice;
		settings.isPitchChanged = plain.isPitchChanged;
	}

	/* Writes only what changes the picture. Sound fields and sound-only switches stay out, and the large tracks are known by their address. */
	class VisualWriter
	{
	private:
		FieldWriter& writer;

		static bool IsSoundKey(const wchar_t* key)
		{
			static const wchar_t* const keys[] = { L"volume", L"audioTrack", L"isDucked", L"duckDecibels", L"beats", L"isSoundChanged", L"fadeIn", L"fadeOut", L"isEqualized", L"isNormalized", L"isVoiceEnhanced", L"isNoiseReduced", L"separation", L"channels", L"voice", L"isPitchChanged", L"isOnMusic" };
			for (const wchar_t* soundKey : keys)
			{
				if (std::wcscmp(key, soundKey) == 0)
					return true;
			}
			return std::wcsncmp(key, L"equalizer", 9) == 0;
		}


	public:
		explicit VisualWriter(FieldWriter& writer) : writer(writer)
		{
		}

		void Visit(const wchar_t* key, std::wstring& value, const std::wstring& fallback) { if (IsSoundKey(key) == false) writer.Visit(key, value, fallback); }
		void Visit(const wchar_t* key, bool& value, bool fallback) { if (IsSoundKey(key) == false) writer.Visit(key, value, fallback); }
		void Visit(const wchar_t* key, int& value, int fallback) { if (IsSoundKey(key) == false) writer.Visit(key, value, fallback); }
		void Visit(const wchar_t* key, float& value, float fallback) { if (IsSoundKey(key) == false) writer.Visit(key, value, fallback); }
		void Visit(const wchar_t* key, double& value, double fallback) { if (IsSoundKey(key) == false) writer.Visit(key, value, fallback); }
		void Visit(const wchar_t* key, Color& value, Color fallback) { if (IsSoundKey(key) == false) writer.Visit(key, value, fallback); }
		void Visit(const wchar_t* key, CurvePoints& value, const CurvePoints& fallback) { if (IsSoundKey(key) == false) writer.Visit(key, value, fallback); }

		void Visit(const wchar_t* key, KeyframeTracks& value, const std::function<std::wstring(int)>& getName, int count)
		{
			if (IsSoundKey(key))
				return;
			if (std::wcscmp(key, L"key.") == 0)
			{
				KeyframeTracks visual = value;
				visual.RemoveTrack((int)ClipProperty::Volume);
				writer.Visit(key, visual, getName, count);
				return;
			}
			writer.Visit(key, value, getName, count);
		}

		/* The movements of a clip never change after they were found, so their address tells whether it's the same one. */
		void Visit(const wchar_t* key, std::shared_ptr<const MotionTrack>& value)
		{
			if (value == nullptr || IsSoundKey(key))
				return;
			writer.Add(key, std::to_wstring((unsigned long long)(size_t)value.get()));
		}
	};



	/* The other way around: every field gets its line when there is one. */
	class FieldReader
	{
	private:
		const FileSection& section;


	public:
		explicit FieldReader(const FileSection& section) : section(section)
		{
		}

		const std::wstring* Find(const std::wstring& key) const
		{
			auto found = section.values.find(key);
			return found != section.values.end() ? &found->second : nullptr;
		}

		void Visit(const wchar_t* key, std::wstring& value, const std::wstring&) { if (const std::wstring* text = Find(key)) value = *text; }
		void Visit(const wchar_t* key, bool& value, bool) { if (const std::wstring* text = Find(key)) value = *text == L"1"; }
		void Visit(const wchar_t* key, int& value, int) { if (const std::wstring* text = Find(key)) value = (int)ToNumber(*text); }
		void Visit(const wchar_t* key, float& value, float) { if (const std::wstring* text = Find(key)) value = (float)ToNumber(*text); }
		void Visit(const wchar_t* key, double& value, double) { if (const std::wstring* text = Find(key)) value = ToNumber(*text); }

		void Visit(const wchar_t* key, Color& value, Color)
		{
			const std::wstring* text = Find(key);
			if (text == nullptr)
				return;

			unsigned long number = std::wcstoul(text->c_str(), nullptr, 16);
			value = Color::FromArgb(255, (uint8_t)(number >> 16 & 0xFFu), (uint8_t)(number >> 8 & 0xFFu), (uint8_t)(number & 0xFFu));
		}

		void Visit(const wchar_t* key, CurvePoints& value, const CurvePoints&)
		{
			const std::wstring* text = Find(key);
			if (text == nullptr)
				return;

			value.clear();
			for (const std::wstring& part : SplitText(*text, L';'))
			{
				std::vector<std::wstring> numbers = SplitText(part, L':');
				if (numbers.size() == 2)
					value.push_back({ (float)ToNumber(numbers[0]), (float)ToNumber(numbers[1]) });
			}
		}

		void Visit(const wchar_t* key, KeyframeTracks& value, const std::function<std::wstring(int)>& getName, int count)
		{
			for (int i = 0; i < count; i++)
			{
				const std::wstring* text = Find(key + getName(i));
				if (text == nullptr)
					continue;

				for (const std::wstring& part : SplitText(*text, L';'))
				{
					std::vector<std::wstring> numbers = SplitText(part, L':');
					if (numbers.size() != 3)
						continue;
					value.Set(i, ToNumber(numbers[0]), (float)ToNumber(numbers[1]));
					value.SetEasing(i, ToNumber(numbers[0]), (KeyframeEasing)std::max(0, std::min((int)KeyframeEasing::Hold, (int)ToNumber(numbers[2]))));
				}
				const std::wstring* curves = Find(L"curveOf." + (key + getName(i)));
				for (const std::wstring& part : curves != nullptr ? SplitText(*curves, L';') : std::vector<std::wstring>())
				{
					std::vector<std::wstring> numbers = SplitText(part, L':');
					if (numbers.size() != 5)
						continue;

					auto limit = [&numbers](int index, float low, float high) { return std::max(low, std::min(high, (float)ToNumber(numbers[(size_t)index]))); };
					value.SetEasing(i, ToNumber(numbers[0]), KeyframeEasing::Custom, { limit(1, 0.0f, 1.0f), limit(2, -20.0f, 20.0f), limit(3, 0.0f, 1.0f), limit(4, -20.0f, 20.0f) });
				}
			}
		}

		void Visit(const wchar_t* key, std::shared_ptr<const MotionTrack>& value)
		{
			const std::wstring* text = Find(key);
			std::vector<std::wstring> parts = text != nullptr ? SplitText(*text, L';') : std::vector<std::wstring>();
			if (parts.size() < 2)
				return;

			std::shared_ptr<MotionTrack> track = std::make_shared<MotionTrack>();
			track->step = std::max(0.001, ToNumber(parts[0]));
			for (size_t i = 1; i < parts.size(); i++)
			{
				std::vector<std::wstring> numbers = SplitText(parts[i], L':');
				if (numbers.size() == 3)
					track->samples.push_back({ (float)ToNumber(numbers[0]), (float)ToNumber(numbers[1]), (float)ToNumber(numbers[2]) });
			}
			value = track;
		}
	};




	/* The lines of every block, the first block has no name. */
	static std::vector<FileSection> ParseSections(const std::vector<std::wstring>& lines)
	{
		std::vector<FileSection> sections(1);
		for (size_t i = 1; i < lines.size(); i++)
		{
			std::wstring line = lines[i];
			if (line.empty() == false && line.back() == L'\r')
				line.pop_back();
			if (line.size() > 2 && line.front() == L'[' && line.back() == L']')
			{
				sections.push_back({ line.substr(1, line.size() - 2), {} });
				continue;
			}

			size_t equals = line.find(L'=');
			if (equals == std::wstring::npos)
				continue;

			std::wstring value;
			for (size_t j = equals + 1; j < line.size(); j++)
			{
				if (line[j] == L'\\' && j + 1 < line.size())
					value += line[++j] == L'n' ? L'\n' : line[j];
				else
					value += line[j];
			}
			sections.back().values[line.substr(0, equals)] = value;
		}
		return sections;
	}

	/* An enumeration is a number in the file, one that this version doesn't know becomes the first value. */
	template<typename Visitor, typename T>
	static void VisitChoice(Visitor& visitor, const wchar_t* key, T& value, T fallback)
	{
		int number = (int)value;
		visitor.Visit(key, number, (int)fallback);
		value = number >= 0 && number < (int)T::Count ? (T)number : (T)0;
	}

	template<typename Visitor>
	static void VisitBalance(Visitor& visitor, const std::wstring& key, ColorBalance& balance)
	{
		for (int i = 0; i < 3; i++)
		{
			visitor.Visit((key + L"Gain" + std::to_wstring(i)).c_str(), balance.gains[i], 1.0f);
			visitor.Visit((key + L"Offset" + std::to_wstring(i)).c_str(), balance.offsets[i], 0.0f);
		}
	}

	/* Every stroke is "+0.1|x:y|x:y", with a minus when it takes something away. */
	template<typename Visitor>
	static void VisitStrokes(Visitor& visitor, const wchar_t* key, BrushStrokes& strokes)
	{
		std::wstring text;
		auto place = [](float value) { return NumberText(std::round(value * 10000.0) / 10000.0); };
		for (size_t i = 0; strokes != nullptr && i < strokes->size(); i++)
		{
			const BrushStroke& stroke = (*strokes)[i];
			text += (stroke.isErasing ? L"-" : L"+") + place(stroke.size);
			for (const std::pair<float, float>& point : stroke.points)
				text += L"|" + place(point.first) + L":" + place(point.second);
			text += L";";
		}
		visitor.Visit(key, text, L"");
		if (strokes != nullptr || text.empty())
			return;

		std::shared_ptr<std::vector<BrushStroke>> read = std::make_shared<std::vector<BrushStroke>>();
		for (const std::wstring& line : SplitText(text, L';'))
		{
			BrushStroke stroke;
			std::vector<std::wstring> parts = SplitText(line, L'|');
			stroke.isErasing = parts.empty() == false && parts.front().front() == L'-';
			stroke.size = parts.empty() ? 0.1f : std::max(0.002f, std::min(2.0f, (float)std::fabs(ToNumber(parts.front()))));
			for (size_t i = 1; i < parts.size(); i++)
			{
				std::vector<std::wstring> numbers = SplitText(parts[i], L':');
				if (numbers.size() == 2)
					stroke.points.push_back({ (float)ToNumber(numbers[0]), (float)ToNumber(numbers[1]) });
			}
			if (stroke.points.empty() == false)
				read->push_back(stroke);
		}
		strokes = read;
	}

	template<typename Visitor>
	static void VisitLook(Visitor& visitor, ClipLook& look)
	{
		visitor.Visit(L"filter", look.filterIndex, 0);
		visitor.Visit(L"filterStrength", look.filterStrength, 1.0f);
		visitor.Visit(L"isOnMusic", look.isOnMusic, true);
		visitor.Visit(L"musicSpeed", look.musicSpeed, 1.0f);
		visitor.Visit(L"musicStart", look.musicStart, 0.0f);

		/* Until version 1.4 all effects had the same strength. */
		float strength = 0.6f;
		visitor.Visit(L"effectStrength", strength, 0.6f);
		VisitChoice(visitor, L"transition", look.transition, LookTransition::None);
		visitor.Visit(L"transitionSeconds", look.transitionSeconds, 0.6f);
		std::wstring effects;
		for (LookEffect effect : look.effects)
			effects += std::to_wstring((int)effect) + L":" + NumberText(look.effectStrengths[(size_t)effect]) + L";";
		visitor.Visit(L"effects", effects, L"");
		look.effects.clear();
		for (const std::wstring& effect : SplitText(effects, L';'))
		{
			std::vector<std::wstring> parts = SplitText(effect, L':');
			int number = parts.empty() ? -1 : (int)ToNumber(parts[0]);
			if (number < 0 || number >= (int)LookEffect::Count)
				continue;

			look.effects.push_back((LookEffect)number);
			look.effectStrengths[(size_t)number] = parts.size() > 1 ? (float)ToNumber(parts[1]) : strength;
		}
		visitor.Visit(L"effectKey.", look.effectKeys, [](int index) { return std::to_wstring(index); }, (int)LookEffect::Count);
		look.filterIndex = std::max(0, std::min(GetLookFilterCount() - 1, look.filterIndex));
	}

	template<typename Visitor>
	static void VisitSettings(Visitor& visitor, ClipSettings& settings)
	{
		const ClipSettings plain;
		for (int i = 0; i < (int)ClipProperty::Count; i++)
			visitor.Visit(GetPropertyKey((ClipProperty)i).c_str(), settings.values[(size_t)i], plain.values[(size_t)i]);
		visitor.Visit(L"key.", settings.keyframes, [](int index) { return GetPropertyKey((ClipProperty)index); }, (int)ClipProperty::Count);

		visitor.Visit(L"isScaleUniform", settings.isScaleUniform, true);
		visitor.Visit(L"isPlaceholder", settings.isPlaceholder, false);
		visitor.Visit(L"isMirrored", settings.isMirrored, false);
		static const wchar_t* const cropKeys[4] = { L"cropLeft", L"cropTop", L"cropRight", L"cropBottom" };
		for (int i = 0; i < 4; i++)
			visitor.Visit(cropKeys[i], settings.crop[i], 0.0f);
		visitor.Visit(L"audioTrack", settings.audioTrack, 0);
		visitor.Visit(L"isDucked", settings.isDucked, false);
		visitor.Visit(L"duckDecibels", settings.duckDecibels, 14.0f);
		std::wstring beats;
		for (size_t i = 0; settings.beats != nullptr && i < settings.beats->size(); i++)
			beats += std::to_wstring((int)std::lround((*settings.beats)[i] * 1000.0f)) + L";";
		visitor.Visit(L"beats", beats, L"");
		if (settings.beats == nullptr && beats.empty() == false)
		{
			std::shared_ptr<std::vector<float>> times = std::make_shared<std::vector<float>>();
			for (const std::wstring& time : SplitText(beats, L';'))
				times->push_back((float)ToNumber(time) / 1000.0f);
			settings.beats = times;
		}
		visitor.Visit(L"isBlended", settings.isBlended, true);
		VisitChoice(visitor, L"blendMode", settings.blendMode, BlendMode::Normal);
		VisitChoice(visitor, L"background", settings.background, ClipBackground::None);
		visitor.Visit(L"backgroundColor", settings.backgroundColor, plain.backgroundColor);
		visitor.Visit(L"isStabilized", settings.isStabilized, false);
		visitor.Visit(L"stabilization", settings.stabilization, 1);
		visitor.Visit(L"motion", settings.motion);
		visitor.Visit(L"isMotionBlurred", settings.isMotionBlurred, false);
		visitor.Visit(L"motionBlur", settings.motionBlur, 50.0f);
		visitor.Visit(L"isDenoised", settings.isDenoised, false);
		VisitChoice(visitor, L"upscaler", settings.upscaler, UpscaleMethod::None);
		VisitChoice(visitor, L"upscaleInput", settings.upscaleInput, UpscaleInput::Auto);
		visitor.Visit(L"upscaleModel", settings.upscaleModel, 0);
		VisitChoice(visitor, L"sharpener", settings.sharpener, PictureSharpener::Rcas);
		visitor.Visit(L"upscaleSharpness", settings.upscaleSharpness, 0.0f);
		visitor.Visit(L"areFramesGenerated", settings.areFramesGenerated, false);
		visitor.Visit(L"isDeflickered", settings.isDeflickered, false);
		visitor.Visit(L"isKeyed", settings.isKeyed, false);
		visitor.Visit(L"keyColor", settings.keyColor, plain.keyColor);
		visitor.Visit(L"isMasked", settings.isMasked, true);
		VisitChoice(visitor, L"maskShape", settings.mask.shape, MaskShape::None);
		visitor.Visit(L"isMaskInverted", settings.mask.isInverted, false);
		visitor.Visit(L"maskText", settings.mask.text, plain.mask.text);
		VisitStrokes(visitor, L"maskStrokes", settings.mask.strokes);
		visitor.Visit(L"isRetouched", settings.isRetouched, true);

		visitor.Visit(L"isTracked", settings.isTracked, false);
		visitor.Visit(L"trackX", settings.trackX, 0.5f);
		visitor.Visit(L"trackY", settings.trackY, 0.5f);
		visitor.Visit(L"trackSize", settings.trackSize, 0.25f);
		visitor.Visit(L"trackZoom", settings.trackZoom, 1.5f);
		visitor.Visit(L"track", settings.track);

		visitor.Visit(L"isSoundChanged", settings.isSoundChanged, true);
		visitor.Visit(L"fadeIn", settings.fadeInSeconds, 0.0f);
		visitor.Visit(L"fadeOut", settings.fadeOutSeconds, 0.0f);
		visitor.Visit(L"isEqualized", settings.isEqualized, true);
		for (int i = 0; i < equalizerBandCount; i++)
		{
			visitor.Visit((L"equalizer" + std::to_wstring(GetEqualizerFrequency(i))).c_str(), settings.equalizer[(size_t)i], 0.0f);
			settings.equalizer[(size_t)i] = std::max(-12.0f, std::min(12.0f, settings.equalizer[(size_t)i]));
		}
		visitor.Visit(L"isNormalized", settings.isNormalized, false);
		visitor.Visit(L"isVoiceEnhanced", settings.isVoiceEnhanced, false);
		visitor.Visit(L"isNoiseReduced", settings.isNoiseReduced, false);
		VisitChoice(visitor, L"separation", settings.separation, VoiceSeparation::None);
		VisitChoice(visitor, L"channels", settings.channels, SoundChannels::Unchanged);
		VisitChoice(visitor, L"voice", settings.voice, VoiceEffect::None);

		visitor.Visit(L"speed", settings.speed, 1.0f);
		visitor.Visit(L"isPitchChanged", settings.isPitchChanged, false);
		VisitChoice(visitor, L"speedCurve", settings.speedCurve, SpeedCurve::None);
		visitor.Visit(L"speedPoints", settings.speedPoints, CurvePoints());
		VisitChoice(visitor, L"slowMotion", settings.slowMotion, SlowMotion::Repeat);
		settings.speed = std::max(0.1f, std::min(10.0f, settings.speed));

		static const wchar_t* const animationKeys[3] = { L"animationIn", L"animationOut", L"animationLoop" };
		static const wchar_t* const animationSecondsKeys[3] = { L"animationInSeconds", L"animationOutSeconds", L"animationLoopSeconds" };
		for (int i = 0; i < 3; i++)
		{
			visitor.Visit(animationKeys[i], settings.animations[i], 0);
			visitor.Visit(animationSecondsKeys[i], settings.animationSeconds[i], plain.animationSeconds[i]);
			if (i < 2)
				settings.animations[i] = std::max(0, std::min((int)GetClipAnimations((ClipAnimationKind)i).size() - 1, settings.animations[i]));
			else
			{
				/* The old loop animation is gone. A combo is kept in the In and Out slots. */
				settings.animations[2] = 0;
				settings.animationSeconds[2] = plain.animationSeconds[2];
			}
		}

		visitor.Visit(L"isAutoColored", settings.isAutoColored, false);
		VisitBalance(visitor, L"auto", settings.autoBalance);
		visitor.Visit(L"isMatched", settings.isMatched, false);
		visitor.Visit(L"matchName", settings.matchName, L"");
		VisitBalance(visitor, L"match", settings.matchBalance);
		visitor.Visit(L"isLutUsed", settings.isLutUsed, true);
		std::wstring lut = settings.lut != nullptr ? settings.lut->path : L"";
		visitor.Visit(L"lut", lut, L"");
		if (settings.lut == nullptr && lut.empty() == false)
			settings.lut = LoadColorLut(lut);
		visitor.Visit(L"isSkinProtected", settings.isSkinProtected, false);
		visitor.Visit(L"isAdjusted", settings.isAdjusted, true);
		visitor.Visit(L"isHslUsed", settings.isHslUsed, true);
		visitor.Visit(L"areCurvesUsed", settings.areCurvesUsed, true);
		static const wchar_t* const curveKeys[4] = { L"curve", L"curveRed", L"curveGreen", L"curveBlue" };
		for (int i = 0; i < 4; i++)
			visitor.Visit(curveKeys[i], settings.curves[i], CurvePoints());
		visitor.Visit(L"isColorMasked", settings.isColorMasked, true);
		VisitChoice(visitor, L"colorMaskShape", settings.colorMask.shape, MaskShape::None);
		visitor.Visit(L"isColorMaskInverted", settings.colorMask.isInverted, false);
		visitor.Visit(L"colorMaskText", settings.colorMask.text, plain.colorMask.text);
		VisitStrokes(visitor, L"colorMaskStrokes", settings.colorMask.strokes);

		static const double windows[3] = { 0.4, 0.9, 1.8 };
		settings.stabilization = std::max(0, std::min(2, settings.stabilization));
		if (settings.motion != nullptr && settings.smoothMotion == nullptr)
			settings.smoothMotion = settings.motion->Smooth(windows[settings.stabilization]);
	}

	template<typename Visitor>
	static void VisitClip(Visitor& visitor, EditorTimelineClip& clip)
	{
		visitor.Visit(L"group", clip.group, 0);
		visitor.Visit(L"id", clip.id, 0);
		visitor.Visit(L"name", clip.name, L"");
		visitor.Visit(L"start", clip.startSeconds, -1.0);
		visitor.Visit(L"duration", clip.durationSeconds, -1.0);
		visitor.Visit(L"sourceStart", clip.sourceStart, 0.0);
		visitor.Visit(L"sourceSeconds", clip.sourceSeconds, -1.0);
		visitor.Visit(L"isDisabled", clip.settings.isDisabled, false);
		VisitLook(visitor, clip.look);
		VisitSettings(visitor, clip.settings);
	}

	/* What a text looks like. Older projects only have the number of a template, it's turned into its settings. */
	template<typename Visitor>
	static void VisitTextLook(Visitor& visitor, TimelineItem& item)
	{
		const TextSettings plain;
		TextSettings& settings = item.textSettings;
		int version = std::is_same<Visitor, FieldWriter>::value ? 1 : 0;
		visitor.Visit(L"textLook", version, 0);
		if (version == 0 && (item.kind == TimelineItemKind::Text || item.kind == TimelineItemKind::Subtitle))
		{
			int style = 0;
			visitor.Visit(L"style", style, 0);
			ApplyTextStyle(item, style);
			item.color = Color::FromArgb(255, 255, 255, 255);
		}
		visitor.Visit(L"color", item.color, Color::FromArgb(255, 255, 255, 255));

		visitor.Visit(L"font", settings.font, L"");
		visitor.Visit(L"isBold", settings.isBold, false);
		visitor.Visit(L"isItalic", settings.isItalic, false);
		visitor.Visit(L"isUnderlined", settings.isUnderlined, false);
		VisitChoice(visitor, L"letterCase", settings.letterCase, LetterCase::AsTyped);
		VisitChoice(visitor, L"alignment", settings.alignment, plain.alignment);
		visitor.Visit(L"preset", settings.preset, 0);
		visitor.Visit(L"isTextUniform", settings.isScaleUniform, true);
		visitor.Visit(L"isTextBlended", settings.isBlended, true);
		for (int i = (int)ItemProperty::ScaleX; i < (int)ItemProperty::TextColor; i++)
		{
			ItemProperty property = (ItemProperty)i;
			const ItemPropertyInfo& info = GetItemPropertyInfo(property);
			float value = item.GetValue(property);
			visitor.Visit((std::wstring(L"text.") + info.key).c_str(), value, info.defaultValue);
			item.SetValue(property, value);
		}

		visitor.Visit(L"hasStroke", settings.hasStroke, false);
		visitor.Visit(L"strokeColor", settings.strokeColor, plain.strokeColor);
		visitor.Visit(L"hasBox", settings.hasBackground, false);
		visitor.Visit(L"boxShape", settings.backgroundShape, 0);
		visitor.Visit(L"boxColor", settings.backgroundColor, plain.backgroundColor);
		visitor.Visit(L"hasGlow", settings.hasGlow, false);
		visitor.Visit(L"glowShape", settings.glowShape, 1);
		visitor.Visit(L"glowColor", settings.glowColor, plain.glowColor);
		visitor.Visit(L"hasShadow", settings.hasShadow, false);
		visitor.Visit(L"shadowColor", settings.shadowColor, plain.shadowColor);
		visitor.Visit(L"isCurved", settings.isCurved, false);
		visitor.Visit(L"bubble", settings.bubble, 0);
		visitor.Visit(L"bubbleColor", settings.bubbleColor, plain.bubbleColor);
		visitor.Visit(L"textEffect", settings.effect, 0);
		VisitChoice(visitor, L"spokenStyle", settings.spokenStyle, SpokenStyle::None);
		visitor.Visit(L"spokenColor", settings.spokenColor, plain.spokenColor);
		static const wchar_t* const animationKeys[3] = { L"textAnimationIn", L"textAnimationOut", L"textAnimationLoop" };
		static const wchar_t* const secondsKeys[3] = { L"textAnimationInSeconds", L"textAnimationOutSeconds", L"textAnimationLoopSeconds" };
		for (int i = 0; i < 3; i++)
		{
			visitor.Visit(animationKeys[i], settings.animations[i], 0);
			visitor.Visit(secondsKeys[i], settings.animationSeconds[i], plain.animationSeconds[i]);
			settings.animations[i] = std::max(0, std::min((int)GetTextAnimations((TextAnimationKind)i).size() - 1, settings.animations[i]));
		}

		settings.bubble = std::max(0, std::min((int)GetTextBubbles().size() - 1, settings.bubble));
		settings.effect = std::max(0, std::min((int)GetTextEffects().size() - 1, settings.effect));
		settings.preset = std::max(-1, std::min((int)GetTextPresets().size() - 1, settings.preset));
		settings.backgroundShape = std::max(0, std::min(1, settings.backgroundShape));
		settings.glowShape = std::max(0, std::min(1, settings.glowShape));
	}

	template<typename Visitor>
	static void VisitItem(Visitor& visitor, TimelineItem& item)
	{
		int kind = (int)item.kind;
		visitor.Visit(L"kind", kind, -1);
		item.kind = kind >= 0 && kind <= (int)TimelineItemKind::Adjustment ? (TimelineItemKind)kind : TimelineItemKind::Text;
		visitor.Visit(L"id", item.id, 0);
		visitor.Visit(L"layer", item.layer, -1000);
		visitor.Visit(L"group", item.group, 0);
		visitor.Visit(L"isDisabled", item.settings.isDisabled, false);
		visitor.Visit(L"start", item.startSeconds, -1.0);
		visitor.Visit(L"duration", item.durationSeconds, -1.0);
		visitor.Visit(L"text", item.text, L"");
		VisitTextLook(visitor, item);
		visitor.Visit(L"hasOwnLook", item.hasOwnLook, false);
		visitor.Visit(L"wordTimes", item.wordTimes, CurvePoints());
		visitor.Visit(L"sticker", item.stickerIndex, -1);
		visitor.Visit(L"picture", item.picturePath, L"");
		visitor.Visit(L"centerX", item.centerX, 0.5f);
		visitor.Visit(L"centerY", item.centerY, 0.5f);
		visitor.Visit(L"size", item.size, 0.09f);
		visitor.Visit(L"textRotation", item.rotation, 0.0f);
		visitor.Visit(L"textOpacity", item.opacity, 1.0f);
		visitor.Visit(L"textKey.", item.keyframes, [](int index) { return std::wstring(GetItemPropertyInfo((ItemProperty)index).key); }, (int)ItemProperty::Count);
		visitor.Visit(L"sourceStart", item.sourceStart, 0.0);
		visitor.Visit(L"isTextTracked", item.isTracked, false);
		visitor.Visit(L"textTrackX", item.trackX, 0.5f);
		visitor.Visit(L"textTrackY", item.trackY, 0.5f);
		visitor.Visit(L"textTrackSize", item.trackSize, 0.2f);
		visitor.Visit(L"textTrackStart", item.trackStart, 0.0);
		visitor.Visit(L"textTrack", item.track);
		item.stickerIndex = std::max(-1, std::min(GetStickerCount() - 1, item.stickerIndex));
		if (item.HasSettings() == false)
			return;

		VisitLook(visitor, item.look);
		VisitSettings(visitor, item.settings);
	}




	/* A file that's gone keeps its place, so the project can be saved again without losing anything. */
	/* The lanes, clips, items and markers. The visitors take references, nothing is changed. */
	static void WriteScene(Scene& scene, std::wstring& content, const std::function<int(const std::shared_ptr<MediaAsset>&)>& getIndex, bool isVisualOnly = false)
	{
		FieldWriter contentWriter(content);
		for (const std::pair<const int, LaneState>& lane : scene.lanes)
		{
			LaneState state = lane.second;
			int height = (int)state.height;
			if (state.isHidden == false && state.isLocked == false && state.isMuted == false && height == 0 && state.wavePercent == 30)
				continue;

			content += L"\n[lane]\n";
			contentWriter.Add(L"key", std::to_wstring(lane.first));
			contentWriter.Add(L"state", std::to_wstring((lane.second.isHidden ? 1 : 0) + (lane.second.isLocked ? 2 : 0) + (lane.second.isMuted ? 4 : 0)));
			contentWriter.Visit(L"height", height, 0);
			contentWriter.Visit(L"wave", state.wavePercent, 30);
		}
		for (EditorTimelineClip& clip : scene.clips)
		{
			content += L"\n[clip]\n";
			if (clip.asset != nullptr)
				contentWriter.Add(L"file", std::to_wstring(getIndex(clip.asset)));
			if (clip.cameras != nullptr)
			{
				std::wstring cameras;
				for (const CameraAngle& angle : *clip.cameras)
					cameras += std::to_wstring(getIndex(angle.asset)) + L":" + NumberText(angle.fileStart) + L";";
				contentWriter.Add(L"cameras", cameras);
				contentWriter.Add(L"camera", std::to_wstring(clip.camera));
			}
			if (isVisualOnly)
			{
				VisualWriter visualWriter(contentWriter);
				VisitClip(visualWriter, clip);
			}
			else
				VisitClip(contentWriter, clip);
		}
		for (TimelineItem& item : scene.items)
		{
			content += L"\n[item]\n";
			if (item.asset != nullptr)
				contentWriter.Add(L"file", std::to_wstring(getIndex(item.asset)));
			if (isVisualOnly)
			{
				VisualWriter visualWriter(contentWriter);
				VisitItem(visualWriter, item);
			}
			else
				VisitItem(contentWriter, item);
		}
		for (const TimelineMarker& marker : scene.markers)
		{
			content += L"\n[marker]\n";
			contentWriter.Add(L"at", NumberText(marker.seconds));
			contentWriter.Add(L"color", std::to_wstring(marker.color));
			if (marker.name.empty() == false)
				contentWriter.Add(L"name", marker.name);
		}
	}

	static std::shared_ptr<MediaAsset> CreateMissingAsset(const std::wstring& path, double durationSeconds)
	{
		std::shared_ptr<MediaAsset> asset = std::make_shared<MediaAsset>();
		asset->info.path = path;
		asset->info.fileName = path.substr(path.find_last_of(L"\\/") + 1);
		asset->info.mediaType = GetMediaTypeForPath(path);
		asset->info.durationSeconds = durationSeconds;
		asset->info.width = 1920;
		asset->info.height = 1080;
		return asset;
	}

	static std::shared_ptr<MediaAsset> LoadAsset(const std::wstring& path)
	{
		if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
		{
			/* The sounds of the library are made again when they were cleaned up. */
			for (int i = 0; i < (int)GetLibrarySounds().size(); i++)
			{
				std::wstring name = std::wstring(L"\\") + GetLibrarySounds()[(size_t)i].id + L".wav";
				if (path.size() > name.size() && path.compare(path.size() - name.size(), name.size(), name) == 0)
					return GetLibrarySoundAsset(i);
			}
			return nullptr;
		}

		std::shared_ptr<MediaAsset> asset = std::make_shared<MediaAsset>();
		return ImportMediaAsset(path, *asset) ? asset : nullptr;
	}

	static std::wstring CleanFileName(const std::wstring& name)
	{
		std::wstring clean;
		for (wchar_t character : name)
			clean += character < 32 || std::wcschr(L"<>:\"/\\|?*", character) != nullptr ? L'_' : character;
		while (clean.empty() == false && (clean.back() == L' ' || clean.back() == L'.'))
			clean.pop_back();
		return clean.empty() ? L"Project" : clean.substr(0, 120);
	}

	static std::wstring GetPicturePath(const std::wstring& path)
	{
		return path.substr(0, path.size() - std::wcslen(extension)) + L".png";
	}

	static std::wstring GetCoverPath(const std::wstring& path)
	{
		return path.substr(0, path.size() - std::wcslen(extension)) + L".cover.png";
	}

	/* A copy of the picture, so its file isn't kept open. */
	static std::shared_ptr<Gdiplus::Bitmap> LoadPictureFile(const std::wstring& path)
	{
		std::string bytes;
		IStream* stream = ReadBytes(path, bytes) ? SHCreateMemStream((const BYTE*)bytes.data(), (UINT)bytes.size()) : nullptr;
		if (stream == nullptr)
			return nullptr;

		std::shared_ptr<Gdiplus::Bitmap> picture;
		{
			Gdiplus::Bitmap loaded(stream);
			if (loaded.GetLastStatus() == Gdiplus::Ok && loaded.GetWidth() > 0)
			{
				picture = std::make_shared<Gdiplus::Bitmap>(loaded.GetWidth(), loaded.GetHeight(), PixelFormat32bppARGB);
				Gdiplus::Graphics graphics(picture.get());
				graphics.DrawImage(&loaded, Gdiplus::Rect(0, 0, (INT)loaded.GetWidth(), (INT)loaded.GetHeight()));
			}
		}
		stream->Release();
		return picture;
	}

	/* With a separator at the end. */
	static std::wstring GetFolderOf(const std::wstring& path)
	{
		return path.substr(0, path.find_last_of(L"\\/") + 1);
	}

	static std::wstring GetVersionsFolder(const std::wstring& path)
	{
		std::wstring name = path.substr(path.find_last_of(L"\\/") + 1);
		return GetFolderOf(path) + L"Backups\\" + name.substr(0, name.size() - std::wcslen(extension));
	}

	static bool GetChanged(const std::wstring& path, unsigned long long& changed, std::wstring& date)
	{
		WIN32_FILE_ATTRIBUTE_DATA data = {};
		if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) == FALSE)
			return false;

		changed = ((unsigned long long)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
		FILETIME local = {};
		SYSTEMTIME time = {};
		FileTimeToLocalFileTime(&data.ftLastWriteTime, &local);
		FileTimeToSystemTime(&local, &time);
		wchar_t day[64] = {};
		wchar_t clock[32] = {};
		GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &time, nullptr, day, 64);
		GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &time, nullptr, clock, 32);
		date = std::wstring(day) + L" " + clock;
		return true;
	}

	static bool HasFile(const std::wstring& path)
	{
		return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
	}

	/* The places of all files in a folder and the ones in it by their names. Not more than a hundred thousand, somebody could choose a whole disk. */
	static void ListFiles(const std::wstring& folder, std::map<std::wstring, std::wstring>& files, int depth = 0)
	{
		WIN32_FIND_DATAW found = {};
		HANDLE search = FindFirstFileW((folder + L"\\*").c_str(), &found);
		if (search == INVALID_HANDLE_VALUE)
			return;

		do
		{
			std::wstring name = found.cFileName;
			if (name == L"." || name == L".." || (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
				continue;
			if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
			{
				std::transform(name.begin(), name.end(), name.begin(), [](wchar_t character) { return (wchar_t)std::towlower(character); });
				files.emplace(name, folder + L"\\" + found.cFileName);
			}
			else if (depth < 12)
				ListFiles(folder + L"\\" + name, files, depth + 1);
		}
		while (files.size() < 100000 && FindNextFileW(search, &found));
		FindClose(search);
	}

	/* Only the first lines are needed for the start screen. */
	static bool ReadHead(const std::wstring& path, std::wstring& name, double& durationSeconds)
	{
		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		char buffer[2048] = {};
		DWORD count = 0;
		ReadFile(file, buffer, sizeof(buffer) - 1, &count, nullptr);
		CloseHandle(file);
		std::vector<std::wstring> lines = SplitText(FromUtf8(std::string(buffer, count)), L'\n');
		for (const std::wstring& line : lines)
		{
			if (line.compare(0, 5, L"name=") == 0)
				name = line.substr(5);
			else if (line.compare(0, 9, L"duration=") == 0)
				durationSeconds = ToNumber(line.substr(9));
			else if (line == L"[media]" || line == L"[clip]" || line == L"[item]" || line == L"[lane]")
				break;
		}
		return lines.empty() == false && lines.front().compare(0, 16, L"QuickCut project") == 0;
	}
}




std::wstring QuickCut::ProjectFile::GetFolder()
{
	return Settings::GetProjectsFolder();
}

bool QuickCut::ProjectFile::IsProject(const std::wstring& path)
{
	size_t length = std::wcslen(extension);
	return path.size() > length && _wcsicmp(path.c_str() + path.size() - length, extension) == 0;
}

std::vector<std::wstring> QuickCut::ProjectFile::GetProjectPaths(const std::wstring& folder)
{
	std::vector<std::wstring> paths;
	WIN32_FIND_DATAW found = {};
	HANDLE search = FindFirstFileW((folder + L"*" + extension).c_str(), &found);
	if (search == INVALID_HANDLE_VALUE)
		return paths;

	do
	{
		if (IsProject(found.cFileName))
			paths.push_back(folder + found.cFileName);
	}
	while (FindNextFileW(search, &found));
	FindClose(search);
	return paths;
}

bool QuickCut::ProjectFile::ReadInfo(const std::wstring& path, ProjectInfo& project)
{
	project.path = path;
	if (GetChanged(path, project.changed, project.date) == false || ReadHead(path, project.name, project.durationSeconds) == false)
		return false;

	project.picture = LoadPictureFile(GetPicturePath(project.path));
	return true;
}

std::vector<QuickCut::ProjectInfo> QuickCut::ProjectFile::GetProjects()
{
	std::vector<ProjectInfo> projects;
	std::vector<std::wstring> paths = GetProjectPaths(GetFolder());
	for (const std::wstring& other : Settings::GetOtherProjects())
	{
		if (std::none_of(paths.begin(), paths.end(), [&other](const std::wstring& path) { return _wcsicmp(path.c_str(), other.c_str()) == 0; }))
			paths.push_back(other);
	}
	for (const std::wstring& path : paths)
	{
		ProjectInfo project;
		if (ReadInfo(path, project))
			projects.push_back(project);
	}
	std::sort(projects.begin(), projects.end(), [](const ProjectInfo& a, const ProjectInfo& b) { return a.changed > b.changed; });
	return projects;
}

std::wstring QuickCut::ProjectFile::CreatePath(const std::wstring& name, const std::wstring& folder)
{
	std::wstring base = (folder.empty() ? GetFolder() : folder) + CleanFileName(name);
	std::wstring path = base + extension;
	for (int i = 2; GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; i++)
		path = base + L" (" + std::to_wstring(i) + L")" + extension;
	return path;
}

std::wstring QuickCut::ProjectFile::CreateName()
{
	std::wstring name = Tr(L"Untitled project");
	for (int i = 2; GetFileAttributesW((GetFolder() + CleanFileName(name) + extension).c_str()) != INVALID_FILE_ATTRIBUTES; i++)
		name = Tr(L"Untitled project") + L" " + std::to_wstring(i);
	return name;
}

bool QuickCut::ProjectFile::Save(const std::wstring& path, const ProjectData& project)
{
	ProjectData copy = project; // The visitor takes references, nothing is changed.
	std::wstring text = L"QuickCut project 1\n";
	FieldWriter writer(text);
	writer.Add(L"name", project.name);
	double duration = project.scene.GetEndSeconds();
	writer.Visit(L"duration", duration, -1.0);
	writer.Visit(L"aspect", copy.aspect, 0);
	writer.Visit(L"playhead", copy.playheadSeconds, 0.0);
	writer.Visit(L"timelineName", copy.timelineName, L"");
	writer.Visit(L"timelineIndex", copy.timelineIndex, 0);
	writer.Visit(L"timelineId", copy.timelineId, 0);

	/* Clips name their file by its number in this list. */
	std::vector<std::shared_ptr<MediaAsset>> assets = project.media;
	auto getIndex = [&assets](const std::shared_ptr<MediaAsset>& asset)
	{
		for (int i = 0; i < (int)assets.size(); i++)
		{
			if (assets[(size_t)i]->info.path == asset->info.path)
				return i;
		}
		assets.push_back(asset);
		return (int)assets.size() - 1;
	};
	std::wstring content;
	FieldWriter contentWriter(content);
	if (copy.cover.isChosen)
	{
		content += L"\n[cover]\n";
		contentWriter.Visit(L"isFromFile", copy.cover.isFromFile, false);
		contentWriter.Visit(L"seconds", copy.cover.seconds, 0.0);
		contentWriter.Visit(L"path", copy.cover.file, L"");
		contentWriter.Visit(L"isExported", copy.cover.isExported, true);
		for (TimelineItem& item : copy.cover.texts)
		{
			content += L"\n[covertext]\n";
			VisitItem(contentWriter, item);
		}
	}
	auto writeScene = [&](Scene& scene) { WriteScene(scene, content, getIndex); };
	writeScene(copy.scene);
	for (ProjectTimeline& timeline : copy.otherTimelines)
	{
		/* Everything behind this heading belongs to it. */
		content += L"\n[timeline]\n";
		contentWriter.Add(L"name", timeline.name);
		contentWriter.Visit(L"playhead", timeline.playheadSeconds, 0.0);
		contentWriter.Visit(L"id", timeline.id, 0);
		writeScene(timeline.scene);
	}

	for (size_t i = 0; i < assets.size(); i++)
	{
		text += L"\n[media]\n";
		writer.Add(L"path", assets[i]->info.path);
		if (i >= project.media.size())
			writer.Add(L"isListed", L"0");
		if (assets[i]->nestedTimeline != 0)
		{
			writer.Add(L"nestedTimeline", std::to_wstring(assets[i]->nestedTimeline));
			writer.Add(L"nestedKey", assets[i]->nestedKey);
			writer.Add(L"nestedName", assets[i]->info.fileName);
		}
	}
	return WriteBytes(path, ToUtf8(text + content));
}

std::wstring QuickCut::ProjectFile::GetSceneKey(const Scene& scene)
{
	Scene copy = scene;
	copy.markers.clear();
	for (std::pair<const int, LaneState>& lane : copy.lanes)
	{
		/* How the timeline looks doesn't change the video. */
		lane.second.height = LaneHeight::Default;
		lane.second.wavePercent = 30;
	}
	std::wstring files;
	std::wstring text;
	auto add = [&files](const std::shared_ptr<MediaAsset>& asset)
	{
		files += asset->info.path + asset->nestedKey + L"|";
		return 0;
	};
	WriteScene(copy, text, add);
	unsigned long long hash = 1469598103934665603ull;
	for (wchar_t character : text + files)
		hash = (hash ^ (unsigned long long)character) * 1099511628211ull;
	wchar_t key[32] = {};
	swprintf(key, 32, L"%016llx", hash);
	return key;
}

/* The same, but only what changes the picture: sound tracks, volumes, fades, beats and lane switches of sound are left out. */
std::wstring QuickCut::ProjectFile::GetVisualSceneKey(const Scene& scene)
{
	Scene copy = scene;
	copy.markers.clear();
	for (EditorTimelineClip& clip : copy.clips)
		StripAudio(clip.settings);
	copy.items.erase(std::remove_if(copy.items.begin(), copy.items.end(), [](const TimelineItem& item) { return item.IsVisual() == false; }), copy.items.end());
	for (TimelineItem& item : copy.items)
	{
		if (item.HasSettings())
			StripAudio(item.settings);
	}

	/* A hidden lane only matters where it hides something, and a lock or mute never changes a picture. */
	std::set<int> usedLanes;
	if (copy.clips.empty() == false)
		usedLanes.insert(0);
	for (const TimelineItem& item : copy.items)
		usedLanes.insert(Scene::GetLaneOf(item));
	copy.lanes.clear();
	for (int lane : usedLanes)
	{
		if (scene.GetLane(lane).isHidden == false)
			continue;
		LaneState state;
		state.isHidden = true;
		copy.lanes[lane] = state;
	}

	std::wstring files;
	std::wstring text;
	auto add = [&files](const std::shared_ptr<MediaAsset>& asset)
	{
		files += asset->info.path + asset->nestedKey + L"|";
		return 0;
	};
	WriteScene(copy, text, add, true);
	unsigned long long hash = 1469598103934665603ull;
	for (wchar_t character : text + files)
		hash = (hash ^ (unsigned long long)character) * 1099511628211ull;
	wchar_t key[32] = {};
	swprintf(key, 32, L"%016llx", hash);
	return key;
}

bool QuickCut::ProjectFile::Load(const std::wstring& path, ProjectData& project, const std::wstring& searchFolder)
{
	std::map<std::wstring, std::wstring> otherFiles;
	if (searchFolder.empty() == false)
		ListFiles(searchFolder, otherFiles);
	auto findFile = [&](const std::wstring& file) -> std::wstring
	{
		bool isWhole = file.size() > 1 && (file[1] == L':' || file[0] == L'\\' || file[0] == L'/');
		std::wstring place = isWhole ? file : GetFolderOf(path) + file;
		if (HasFile(place))
			return place;

		std::wstring name = file.substr(file.find_last_of(L"\\/") + 1);
		std::wstring packed = GetFolderOf(path) + L"Media\\" + name;
		if (HasFile(packed))
			return packed;
		std::transform(name.begin(), name.end(), name.begin(), [](wchar_t character) { return (wchar_t)std::towlower(character); });
		auto other = otherFiles.find(name);
		return other != otherFiles.end() ? other->second : place;
	};

	std::string bytes;
	if (ReadBytes(path, bytes) == false)
		return false;

	std::vector<std::wstring> lines = SplitText(FromUtf8(bytes), L'\n');
	if (lines.empty() || lines.front().compare(0, 16, L"QuickCut project") != 0)
		return false;
	std::vector<FileSection> sections = ParseSections(lines);
	FieldReader head(sections.front());
	head.Visit(L"name", project.name, L"");
	head.Visit(L"aspect", project.aspect, 0);
	head.Visit(L"playhead", project.playheadSeconds, 0.0);
	head.Visit(L"timelineName", project.timelineName, L"");
	head.Visit(L"timelineIndex", project.timelineIndex, 0);
	head.Visit(L"timelineId", project.timelineId, 0);


	/* The files are read by a few threads together, that's a lot faster than one after the other. */
	std::vector<std::wstring> paths;
	std::vector<bool> isListed;
	std::vector<FileSection> nested; // Those of compound clips have more to say.
	for (const FileSection& section : sections)
	{
		if (section.name != L"media")
			continue;

		FieldReader reader(section);
		std::wstring file;
		bool isInList = true;
		reader.Visit(L"path", file, L"");
		reader.Visit(L"isListed", isInList, true);
		paths.push_back(findFile(file));
		isListed.push_back(isInList);
		nested.push_back(section);
	}
	std::vector<std::shared_ptr<MediaAsset>> assets(paths.size());
	std::atomic<size_t> next{ 0 };
	std::vector<std::thread> threads;
	for (size_t i = 0; i < std::min((size_t)4, paths.size()); i++)
	{
		threads.emplace_back([&]()
		{
			for (size_t index = next++; index < paths.size(); index = next++)
				assets[index] = LoadAsset(paths[index]);
		});
	}
	for (std::thread& thread : threads)
		thread.join();
	for (size_t i = 0; i < assets.size(); i++)
	{
		FieldReader reader(nested[i]);
		int id = 0;
		reader.Visit(L"nestedTimeline", id, 0);
		if (id == 0)
			continue;

		/* A lost one isn't missing, it's made again from its timeline. */
		std::wstring key;
		std::wstring name;
		reader.Visit(L"nestedKey", key, L"");
		reader.Visit(L"nestedName", name, L"");
		if (assets[i] == nullptr)
		{
			assets[i] = CreateMissingAsset(paths[i], 1.0);
			assets[i]->info.hasAudio = true;
			key.clear();
		}
		assets[i]->nestedTimeline = id;
		assets[i]->nestedKey = key;
		assets[i]->info.fileName = name;
	}

	auto findAsset = [&](size_t index, double seconds) -> std::shared_ptr<MediaAsset>
	{
		if (index >= assets.size())
			return nullptr;
		if (assets[index] == nullptr)
		{
			assets[index] = CreateMissingAsset(paths[index], seconds);
			project.missingFiles.push_back(paths[index]);
		}
		if (assets[index]->thumbnail == nullptr && assets[index]->waveform.empty())
			assets[index]->info.durationSeconds = std::max(assets[index]->info.durationSeconds, seconds);
		return assets[index];
	};
	auto getAsset = [&](const FileSection& section, double seconds)
	{
		auto file = section.values.find(L"file");
		return findAsset(file != section.values.end() ? (size_t)ToNumber(file->second) : assets.size(), seconds);
	};

	/* The pieces of a clip share their cameras again. */
	std::map<std::wstring, CameraGroup> cameraGroups;
	auto getCameras = [&](const std::wstring& text) -> CameraGroup
	{
		CameraGroup& known = cameraGroups[text];
		if (known != nullptr)
			return known;

		std::shared_ptr<std::vector<CameraAngle>> angles = std::make_shared<std::vector<CameraAngle>>();
		for (const std::wstring& part : SplitText(text, L';'))
		{
			std::vector<std::wstring> numbers = SplitText(part, L':');
			std::shared_ptr<MediaAsset> asset = numbers.size() == 2 ? findAsset((size_t)ToNumber(numbers[0]), 0.0) : nullptr;
			if (asset == nullptr)
				return nullptr;
			angles->push_back({ asset, ToNumber(numbers[1]) });
		}
		known = angles;
		return known;
	};

	Scene* scene = &project.scene;
	for (const FileSection& section : sections)
	{
		FieldReader reader(section);
		if (section.name == L"timeline")
		{
			project.otherTimelines.push_back({});
			reader.Visit(L"name", project.otherTimelines.back().name, L"");
			reader.Visit(L"playhead", project.otherTimelines.back().playheadSeconds, 0.0);
			reader.Visit(L"id", project.otherTimelines.back().id, 0);
			scene = &project.otherTimelines.back().scene;
		}
		else if (section.name == L"marker")
		{
			TimelineMarker marker;
			reader.Visit(L"at", marker.seconds, 0.0);
			reader.Visit(L"color", marker.color, 0);
			reader.Visit(L"name", marker.name, L"");
			scene->markers.push_back(marker);
		}
		else if (section.name == L"cover")
		{
			project.cover.isChosen = true;
			reader.Visit(L"isFromFile", project.cover.isFromFile, false);
			reader.Visit(L"seconds", project.cover.seconds, 0.0);
			reader.Visit(L"path", project.cover.file, L"");
			reader.Visit(L"isExported", project.cover.isExported, true);
			if (project.cover.file.empty() == false)
				project.cover.file = findFile(project.cover.file);
		}
		else if (section.name == L"covertext")
		{
			TimelineItem item;
			VisitItem(reader, item);
			project.cover.texts.push_back(item);
		}
		else if (section.name == L"lane")
		{
			int key = 0;
			int state = 0;
			reader.Visit(L"key", key, 0);
			reader.Visit(L"state", state, 0);
			LaneState& lane = scene->lanes[key];
			lane.isHidden = (state & 1) != 0;
			lane.isLocked = (state & 2) != 0;
			lane.isMuted = (state & 4) != 0;
			int height = 0;
			reader.Visit(L"height", height, 0);
			lane.height = (LaneHeight)std::max(0, std::min((int)LaneHeight::Tall, height));
			reader.Visit(L"wave", lane.wavePercent, 30);
			lane.wavePercent = std::max(10, std::min(100, lane.wavePercent));
		}
		else if (section.name == L"clip")
		{
			EditorTimelineClip clip;
			VisitClip(reader, clip);
			clip.asset = getAsset(section, clip.sourceStart + clip.sourceSeconds);
			std::wstring cameras;
			reader.Visit(L"cameras", cameras, L"");
			reader.Visit(L"camera", clip.camera, 0);
			clip.cameras = cameras.empty() ? nullptr : getCameras(cameras);
			if (clip.cameras == nullptr || clip.camera < 0 || clip.camera >= (int)clip.cameras->size())
			{
				clip.cameras = nullptr;
				clip.camera = 0;
			}
			if (clip.asset != nullptr && clip.durationSeconds > 0.0)
				scene->clips.push_back(clip);
		}
		else if (section.name == L"item")
		{
			TimelineItem item;
			VisitItem(reader, item);
			if (item.HasSettings() && item.kind != TimelineItemKind::Adjustment)
			{
				item.asset = getAsset(section, item.sourceStart + item.durationSeconds * item.settings.speed);
				if (item.asset == nullptr)
					continue;
			}
			if (item.picturePath.empty() == false)
			{
				MediaInfo info;
				MediaDecodedFrame frame;
				if (ProbeMediaFile(item.picturePath, info) && DecodeMediaFrame(item.picturePath, info, 0.0, 1080, 1080, frame))
					item.picture = CreateMediaBitmap(frame.width, frame.height, frame.pixels);
				else
					project.missingFiles.push_back(item.picturePath);
			}
			if (item.durationSeconds > 0.0)
				scene->items.push_back(item);
		}
	}

	for (size_t i = 0; i < assets.size(); i++)
	{
		if (isListed[i] == false)
			continue;
		if (assets[i] == nullptr)
		{
			assets[i] = CreateMissingAsset(paths[i], 1.0);
			project.missingFiles.push_back(paths[i]);
		}
		project.media.push_back(assets[i]);
	}
	return true;
}

void QuickCut::ProjectFile::SavePicture(const std::wstring& path, const MediaDecodedFrame& frame)
{
	SaveMediaFrameToPng(frame, GetPicturePath(path));
}

void QuickCut::ProjectFile::SaveCover(const std::wstring& path, const MediaDecodedFrame& frame)
{
	SaveMediaFrameToPng(frame, GetCoverPath(path));
}

std::shared_ptr<Gdiplus::Bitmap> QuickCut::ProjectFile::LoadCover(const std::wstring& path)
{
	return LoadPictureFile(GetCoverPath(path));
}

void QuickCut::ProjectFile::DeleteCover(const std::wstring& path)
{
	DeleteFileW(GetCoverPath(path).c_str());
}

bool QuickCut::ProjectFile::HasPicture(const std::wstring& path)
{
	return GetFileAttributesW(GetPicturePath(path).c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring QuickCut::ProjectFile::Rename(const std::wstring& path, const std::wstring& name)
{
	/* Only the line with the name changes, the media don't have to be read for it. */
	std::string bytes;
	if (ReadBytes(path, bytes) == false)
		return L"";

	size_t start = bytes.find("\nname=");
	size_t end = start != std::string::npos ? bytes.find('\n', start + 1) : std::string::npos;
	if (end == std::string::npos)
		return L"";

	std::wstring clean = name;
	std::replace(clean.begin(), clean.end(), L'\n', L' ');
	std::replace(clean.begin(), clean.end(), L'\\', L'/');
	bytes.replace(start, end - start, "\nname=" + ToUtf8(clean));
	std::wstring target = GetFolderOf(path) + CleanFileName(name) + extension;
	if (_wcsicmp(target.c_str(), path.c_str()) != 0)
		target = CreatePath(name, GetFolderOf(path));
	if (WriteBytes(target, bytes) == false)
		return L"";

	if (_wcsicmp(target.c_str(), path.c_str()) != 0)
	{
		MoveFileExW(GetPicturePath(path).c_str(), GetPicturePath(target).c_str(), MOVEFILE_REPLACE_EXISTING);
		MoveFileExW(GetCoverPath(path).c_str(), GetCoverPath(target).c_str(), MOVEFILE_REPLACE_EXISTING);
		MoveFileW(GetVersionsFolder(path).c_str(), GetVersionsFolder(target).c_str());
		DeleteFileW(path.c_str());
		std::vector<std::wstring> others = Settings::GetOtherProjects();
		if (std::find(others.begin(), others.end(), path) != others.end())
		{
			Settings::RemoveOtherProject(path);
			Settings::AddOtherProject(target);
		}
	}
	return target;
}

std::wstring QuickCut::ProjectFile::Duplicate(const std::wstring& path)
{
	std::wstring name;
	double duration = 0.0;
	if (ReadHead(path, name, duration) == false)
		return L"";

	name += L" - " + Tr(L"copy");
	std::wstring target = CreatePath(name);
	if (CopyFileW(path.c_str(), target.c_str(), TRUE) == FALSE)
		return L"";

	CopyFileW(GetPicturePath(path).c_str(), GetPicturePath(target).c_str(), FALSE);
	CopyFileW(GetCoverPath(path).c_str(), GetCoverPath(target).c_str(), FALSE);
	std::wstring renamed = Rename(target, name);
	return renamed.empty() ? target : renamed;
}

bool QuickCut::ProjectFile::Move(const std::wstring& path, const std::wstring& folder)
{
	std::wstring name = path.substr(path.find_last_of(L"\\/") + 1);
	std::wstring target = CreatePath(name.substr(0, name.size() - std::wcslen(extension)), folder);
	if (MoveFileExW(path.c_str(), target.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH) == FALSE)
		return false;

	MoveFileExW(GetPicturePath(path).c_str(), GetPicturePath(target).c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING);
	MoveFileExW(GetCoverPath(path).c_str(), GetCoverPath(target).c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING);
	MoveFileExW(GetRecoveryPath(path).c_str(), GetRecoveryPath(target).c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING);
	std::wstring versions = GetVersionsFolder(target);
	for (const ProjectVersion& version : GetVersions(path))
	{
		SHCreateDirectoryExW(nullptr, versions.c_str(), nullptr);
		MoveFileExW(version.path.c_str(), (versions + version.path.substr(version.path.find_last_of(L'\\'))).c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING);
	}
	RemoveDirectoryW(GetVersionsFolder(path).c_str());
	return true;
}




/* All of the last hour stay, then one for every hour of a day and one for every day of a month. */
bool QuickCut::ProjectFile::KeepVersion(const std::wstring& path)
{
	std::string bytes;
	if (ReadBytes(path, bytes) == false || bytes.find("\n[") == std::string::npos) // There's nothing in it yet.
		return false;

	WIN32_FILE_ATTRIBUTE_DATA data = {};
	GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data);
	FILETIME local = {};
	SYSTEMTIME time = {};
	FileTimeToLocalFileTime(&data.ftLastWriteTime, &local);
	FileTimeToSystemTime(&local, &time);
	wchar_t name[64] = {};
	swprintf(name, 64, L"\\%04d-%02d-%02d %02d-%02d-%02d", (int)time.wYear, (int)time.wMonth, (int)time.wDay, (int)time.wHour, (int)time.wMinute, (int)time.wSecond);
	std::wstring folder = GetVersionsFolder(path);
	SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
	std::wstring target = folder + name + extension;
	if (HasFile(target) == false && CopyFileW(path.c_str(), target.c_str(), TRUE) == FALSE)
		return false;

	const unsigned long long hour = 36000000000ull;
	std::vector<ProjectVersion> versions = GetVersions(path);
	unsigned long long now = versions.empty() ? 0 : versions.front().changed;
	unsigned long long lastPart = ~0ull;
	for (const ProjectVersion& version : versions)
	{
		unsigned long long age = now - version.changed;
		if (age < hour)
			continue;

		unsigned long long part = age < hour * 24 ? version.changed / hour : version.changed / (hour * 24) + (1ull << 60);
		if (part == lastPart || age > hour * 24 * 31)
			DeleteFileW(version.path.c_str());
		lastPart = part;
	}
	return true;
}

std::vector<QuickCut::ProjectVersion> QuickCut::ProjectFile::GetVersions(const std::wstring& path)
{
	std::vector<ProjectVersion> versions;
	for (const std::wstring& file : GetProjectPaths(GetVersionsFolder(path) + L"\\"))
	{
		ProjectVersion version;
		std::wstring name;
		version.path = file;
		if (GetChanged(file, version.changed, version.date) && ReadHead(file, name, version.durationSeconds))
			versions.push_back(version);
	}
	std::sort(versions.begin(), versions.end(), [](const ProjectVersion& a, const ProjectVersion& b) { return a.changed > b.changed; });
	return versions;
}

/* The version from now is kept too, so nothing is lost by it. */
bool QuickCut::ProjectFile::RestoreVersion(const std::wstring& path, const std::wstring& version)
{
	KeepVersion(path);
	std::string bytes;
	return ReadBytes(version, bytes) && WriteBytes(path, bytes);
}

std::wstring QuickCut::ProjectFile::GetRecoveryPath(const std::wstring& path)
{
	return path + L".recovery";
}

bool QuickCut::ProjectFile::HasRecovery(const std::wstring& path)
{
	unsigned long long saved = 0;
	unsigned long long recovered = 0;
	std::wstring date;
	return GetChanged(GetRecoveryPath(path), recovered, date) && (GetChanged(path, saved, date) == false || recovered > saved);
}




std::wstring QuickCut::ProjectFile::Pack(const ProjectData& project, const std::wstring& folder, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress)
{
	std::wstring base = folder + (folder.empty() || folder.back() == L'\\' ? L"" : L"\\") + CleanFileName(project.name);
	std::wstring place = base;
	for (int i = 2; HasFile(place); i++)
		place = base + L" (" + std::to_wstring(i) + L")";
	if (SHCreateDirectoryExW(nullptr, (place + L"\\Media").c_str(), nullptr) != ERROR_SUCCESS)
		return L"";

	/* Every file once, wherever it's used. */
	ProjectData copy = project;
	std::vector<std::shared_ptr<MediaAsset>*> uses;
	std::map<const void*, std::shared_ptr<std::vector<CameraAngle>>> cameras;
	auto collect = [&uses, &cameras](Scene& scene)
	{
		for (EditorTimelineClip& clip : scene.clips)
		{
			uses.push_back(&clip.asset);
			if (clip.cameras == nullptr)
				continue;

			std::shared_ptr<std::vector<CameraAngle>>& angles = cameras[clip.cameras.get()];
			if (angles == nullptr)
			{
				angles = std::make_shared<std::vector<CameraAngle>>(*clip.cameras);
				for (CameraAngle& angle : *angles)
					uses.push_back(&angle.asset);
			}
			clip.cameras = angles;
		}
		for (TimelineItem& item : scene.items)
			uses.push_back(&item.asset);
	};
	for (std::shared_ptr<MediaAsset>& asset : copy.media)
		uses.push_back(&asset);
	collect(copy.scene);
	for (ProjectTimeline& timeline : copy.otherTimelines)
		collect(timeline.scene);

	std::map<std::wstring, std::shared_ptr<MediaAsset>> packed;
	double totalBytes = 0.0;
	for (const std::shared_ptr<MediaAsset>* use : uses)
	{
		WIN32_FILE_ATTRIBUTE_DATA data = {};
		if (*use != nullptr && packed.emplace((*use)->info.path, nullptr).second && GetFileAttributesExW((*use)->info.path.c_str(), GetFileExInfoStandard, &data))
			totalBytes += data.nFileSizeHigh * 4294967296.0 + data.nFileSizeLow;
	}

	struct CopyState
	{
		const std::atomic<bool>& isCanceled;
		const std::function<void(float)>& onProgress;
		double doneBytes = 0.0;
		double totalBytes = 0.0;
	};
	CopyState state{ isCanceled, onProgress, 0.0, std::max(1.0, totalBytes) };
	auto report = [](LARGE_INTEGER, LARGE_INTEGER transferred, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, LPVOID data) -> DWORD
	{
		CopyState* copyState = (CopyState*)data;
		if (copyState->onProgress)
			copyState->onProgress((float)((copyState->doneBytes + (double)transferred.QuadPart) / copyState->totalBytes));
		return copyState->isCanceled ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
	};

	bool isDone = true;
	std::set<std::wstring> names;
	for (std::shared_ptr<MediaAsset>* use : uses)
	{
		if (*use == nullptr)
			continue;

		std::wstring source = (*use)->info.path;
		std::shared_ptr<MediaAsset>& target = packed[source];
		if (target == nullptr)
		{
			std::wstring file = source.substr(source.find_last_of(L"\\/") + 1);
			size_t point = std::min(file.size(), file.find_last_of(L'.'));
			std::wstring name = file;
			auto isNew = [&names](std::wstring wanted)
			{
				std::transform(wanted.begin(), wanted.end(), wanted.begin(), [](wchar_t character) { return (wchar_t)std::towlower(character); });
				return names.insert(wanted).second;
			};
			for (int i = 2; isNew(name) == false; i++)
				name = file.substr(0, point) + L" (" + std::to_wstring(i) + L")" + file.substr(point);
			target = std::make_shared<MediaAsset>(**use);
			if (HasFile(source))
			{
				WIN32_FILE_ATTRIBUTE_DATA data = {};
				GetFileAttributesExW(source.c_str(), GetFileExInfoStandard, &data);
				isDone = isDone && isCanceled == false && CopyFileExW(source.c_str(), (place + L"\\Media\\" + name).c_str(), report, &state, nullptr, 0) != FALSE;
				state.doneBytes += data.nFileSizeHigh * 4294967296.0 + data.nFileSizeLow;
				if (onProgress)
					onProgress((float)(state.doneBytes / state.totalBytes));
				target->info.path = L"Media\\" + name; // From the place of the project on, so the folder can be moved anywhere.
			}
		}
		*use = target;
	}

	/* The picture the cover was made from. */
	if (isDone && copy.cover.isChosen && copy.cover.isFromFile && HasFile(copy.cover.file))
	{
		std::wstring name = L"Cover - " + copy.cover.file.substr(copy.cover.file.find_last_of(L"\\/") + 1);
		if (CopyFileW(copy.cover.file.c_str(), (place + L"\\Media\\" + name).c_str(), TRUE) != FALSE)
			copy.cover.file = L"Media\\" + name;
	}

	std::wstring path = place + place.substr(place.find_last_of(L'\\')) + extension;
	if (isDone && Save(path, copy))
	{
		if (copy.cover.isChosen && project.sourcePath.empty() == false)
			CopyFileW(GetCoverPath(project.sourcePath).c_str(), GetCoverPath(path).c_str(), FALSE);
		return path;
	}

	/* Half of a copy is of no use. */
	for (const std::wstring& name : names)
		DeleteFileW((place + L"\\Media\\" + name).c_str());
	RemoveDirectoryW((place + L"\\Media").c_str());
	RemoveDirectoryW(place.c_str());
	return L"";
}




bool QuickCut::ProjectFile::Delete(const std::wstring& path)
{
	std::wstring files;
	for (const std::wstring& file : { path, GetPicturePath(path), GetCoverPath(path), GetVersionsFolder(path), GetRecoveryPath(path) })
	{
		if (HasFile(file))
			files += file + std::wstring(1, L'\0');
	}
	Settings::RemoveOtherProject(path);
	files += std::wstring(1, L'\0');

	SHFILEOPSTRUCTW operation = {};
	operation.wFunc = FO_DELETE;
	operation.pFrom = files.c_str();
	operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
	return SHFileOperationW(&operation) == 0;
}




namespace QuickCut
{
	static std::wstring GetTextPresetFolder()
	{
		wchar_t folder[MAX_PATH] = {};
		if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, folder)))
			return L"";

		std::wstring path = std::wstring(folder) + L"\\QuickCut\\Text presets";
		SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
		return path + L"\\";
	}
}

std::vector<std::wstring> QuickCut::ProjectFile::GetTextPresets()
{
	std::vector<std::wstring> names;
	WIN32_FIND_DATAW found = {};
	HANDLE search = FindFirstFileW((GetTextPresetFolder() + L"*.txt").c_str(), &found);
	if (search == INVALID_HANDLE_VALUE)
		return names;

	do
	{
		std::wstring name = found.cFileName;
		names.push_back(name.substr(0, name.size() - 4));
	}
	while (FindNextFileW(search, &found));
	FindClose(search);
	std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() != b.size() ? a.size() < b.size() : a < b; });
	return names;
}

std::wstring QuickCut::ProjectFile::SaveTextPreset(const TimelineItem& item)
{
	TimelineItem copy = item;
	std::wstring text = L"QuickCut text preset 1\n";
	FieldWriter writer(text);
	VisitTextLook(writer, copy);
	writer.Visit(L"size", copy.size, 0.0f);
	for (int i = 1; i < 10000; i++)
	{
		std::wstring name = Tr(L"My style") + L" " + std::to_wstring(i);
		std::wstring path = GetTextPresetFolder() + name + L".txt";
		if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
			return WriteBytes(path, ToUtf8(text)) ? name : L"";
	}
	return L"";
}

/* Changes the look and the size, but neither the text nor its place. */
bool QuickCut::ProjectFile::LoadTextPreset(const std::wstring& name, TimelineItem& item)
{
	std::string bytes;
	if (ReadBytes(GetTextPresetFolder() + name + L".txt", bytes) == false)
		return false;

	std::vector<std::wstring> lines = SplitText(FromUtf8(bytes), L'\n');
	if (lines.empty() || lines.front().compare(0, 20, L"QuickCut text preset") != 0)
		return false;

	std::vector<FileSection> sections = ParseSections(lines);
	FieldReader reader(sections.front());
	item.textSettings = TextSettings();
	item.color = Color::FromArgb(255, 255, 255, 255);
	VisitTextLook(reader, item);
	reader.Visit(L"size", item.size, 0.0f);
	item.size = std::max(0.01f, std::min(1.0f, item.size));
	return true;
}

bool QuickCut::ProjectFile::DeleteTextPreset(const std::wstring& name)
{
	return DeleteFileW((GetTextPresetFolder() + name + L".txt").c_str()) != FALSE;
}
