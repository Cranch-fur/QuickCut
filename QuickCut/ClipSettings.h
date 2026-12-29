#pragma once
#include <array>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Core/Graphics.h"
#include "Keyframes.h"
#include "Language.h"
#include "Looks.h"






/*
	Everything the panel on the right changes about a clip: its place in the picture, mask, color key, sound, speed, animations and colors.
	The numbers can be animated with keyframes. The pictures are made by ClipRenderer, the sound by the FFmpeg filter that's built here.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class ClipProperty
	{
		ScaleX, // Also the height when both are scaled together.
		ScaleY,
		PositionX,
		PositionY,
		Rotation,
		Opacity,

		KeyStrength,
		KeyShadow,

		MaskX,
		MaskY,
		MaskWidth,
		MaskHeight,
		MaskRotation,
		MaskFeather,
		MaskRounding,

		SkinSmoothing,
		SkinBrightness,
		SkinWarmth,

		Volume,

		AutoStrength,
		MatchStrength,
		LutStrength,
		Temperature,
		Tint,
		Saturation,
		Exposure,
		Contrast,
		Highlights,
		Shadows,
		Whites,
		Blacks,
		Brilliance,
		Sharpness,
		Clarity,
		Grain,
		Fade,
		Vignette,

		HueFirst, // Of the eight colors, their saturations and brightnesses follow.
		ColorSaturationFirst = HueFirst + 8,
		ColorBrightnessFirst = ColorSaturationFirst + 8,

		ColorMaskX = ColorBrightnessFirst + 8,
		ColorMaskY,
		ColorMaskWidth,
		ColorMaskHeight,
		ColorMaskRotation,
		ColorMaskFeather,
		ColorMaskRounding,
		Count,
	};




	struct ClipPropertyInfo
	{
		const wchar_t* name; // English, for Tr.
		float minimum;
		float maximum;
		float defaultValue;
		float step;
		int decimalPlaces;
		const wchar_t* unit;
	};

	const ClipPropertyInfo& GetClipPropertyInfo(ClipProperty property);




	enum class BlendMode
	{
		Normal,
		Darken,
		Multiply,
		ColorBurn,
		Lighten,
		Screen,
		ColorDodge,
		Overlay,
		SoftLight,
		HardLight,
		Difference,
		Count,
	};




	enum class ClipBackground
	{
		None,
		Blur,
		Color,
		Count,
	};




	enum class MaskShape
	{
		None,
		Split,
		Filmstrip,
		Circle,
		Rectangle,
		Star,
		Heart,
		Text,
		Brush, // Painted by hand.
		Count,
	};




	enum class VoiceEffect
	{
		None,
		High,
		Low,
		Chipmunk,
		Monster,
		Robot,
		Telephone,
		Megaphone,
		Echo,
		Hall,
		Underwater,
		Vibrato,
		Count,
	};




	/* Ten bands, each an octave wide. */
	static constexpr int equalizerBandCount = 10;
	int GetEqualizerFrequency(int band);
	std::vector<const wchar_t*> GetEqualizerPresets(); // Their names, the first one changes nothing.
	std::array<float, equalizerBandCount> GetEqualizerPreset(int index);




	enum class VoiceSeparation
	{
		None,
		KeepVoice,
		RemoveVoice,
		Count,
	};




	enum class SoundChannels
	{
		Unchanged,
		LeftToBoth,
		RightToBoth,
		Mono,
		Swapped,
		Count,
	};




	/* The ways to enlarge a clip that's smaller than its place in the video. What they need is described in Upscaler.h. */
	enum class UpscaleMethod
	{
		None,
		Nearest,
		Bilinear,
		Bicubic,
		Lanczos,
		Fsr1,
		Fsr2,
		Fsr3,
		Fsr4,
		Xess,
		Dlss,
		NvidiaVideo,
		IntelVideo,
		Count,
	};




	/* How large the picture is that the upscaler gets. All steps but the first two throw pixels away on purpose, as games do it to get faster. */
	enum class UpscaleInput
	{
		Auto,             // As large as the file.
		Native,           // As large as the result, it only gets cleaner.
		Quality,
		Balanced,
		Performance,
		UltraPerformance,
		Count,
	};




	/* Both are AMD's. RCAS was made for enlarged pictures, CAS for those that keep their size: it leaves edges alone that are sharp already. */
	enum class PictureSharpener
	{
		Rcas,
		Cas,
		Count,
	};




	enum class SpeedCurve
	{
		None,
		Custom,
		Montage,
		Hero,
		Bullet,
		JumpCut,
		FlashIn,
		FlashOut,
		Velocity,
		BeatDrop,
		DoubleHit,
		SlowFinish,
		Count,
	};




	enum class SlowMotion
	{
		Repeat,
		Blend,
		Flow,
		Count,
	};




	enum class ClipAnimationKind
	{
		In,
		Out,
		Combo, // An entrance and an exit together, chosen by one tile.
	};




	struct ClipAnimationInfo
	{
		const wchar_t* name;
		int category; // An index of GetClipAnimationCategories.
	};

	/* The first animation of every kind is "None". In, Out and Combo have the same list: a combo plays the same animation in and backwards out. */
	const std::vector<ClipAnimationInfo>& GetClipAnimations(ClipAnimationKind kind);
	std::wstring GetClipAnimationDisplayName(int index); // Translated for the interface.
	const std::vector<const wchar_t*>& GetClipAnimationCategories();

	/* The tiles in sight: "None", then the favorites, then the rest of the chosen group. Every word of the search has to be in the name, in the language of the program or in English. */
	std::vector<int> GetClipAnimationOrder(ClipAnimationKind kind, int category, const std::set<int>& favorites);
	std::vector<int> GetClipAnimationOrder(ClipAnimationKind kind, int category, const std::set<int>& favorites, const std::wstring& search);
	bool IsClipAnimationFound(int index, const std::wstring& search);




	/* A color lookup table from a .cube file. */
	struct ColorLut
	{
		std::wstring path;
		std::wstring name;
		int size = 0;
		std::vector<float> values; // Red changes first, three numbers for every color.
	};

	std::shared_ptr<const ColorLut> LoadColorLut(const std::wstring& path);




	/* How the picture moves, found by MotionAnalysis. Positions are parts of the width and the height. */
	struct MotionSample
	{
		float x = 0.0f;
		float y = 0.0f;
		float rotation = 0.0f;
	};

	struct MotionTrack
	{
		double step = 1.0 / 15.0; // Seconds of the file between two samples.
		std::vector<MotionSample> samples;

		MotionSample GetSample(double seconds) const;

		/* The movement without its shaking. */
		std::shared_ptr<const MotionTrack> Smooth(double windowSeconds) const;
	};




	/* A factor and an offset for red, green and blue. */
	struct ColorBalance
	{
		float gains[3] = { 1.0f, 1.0f, 1.0f };
		float offsets[3] = {};
	};




	/* One movement of the brush. Its places are parts of the picture's width and height, its size is a part of the height. */
	struct BrushStroke
	{
		bool isErasing = false;
		float size = 0.1f;
		std::vector<std::pair<float, float>> points;
	};

	/* Never changed after it was made, so the copies of a clip can share it. */
	using BrushStrokes = std::shared_ptr<const std::vector<BrushStroke>>;

	/* White where the brush was. The middle of the picture is at 0, 0. */
	void PaintBrushStrokes(Gdiplus::Graphics& graphics, const std::vector<BrushStroke>& strokes, float width, float height);




	struct MaskSettings
	{
		MaskShape shape = MaskShape::None;
		bool isInverted = false;
		std::wstring text = L"TEXT";
		BrushStrokes strokes;

		bool IsUsed() const; // As long as nothing is painted, the whole picture stays.
	};




	/* Times and how loud it is there, 1 = as it was recorded. Between two of them it changes in a straight line. */
	using LevelPoints = std::vector<std::pair<double, double>>;
	float GetLevelAt(const LevelPoints& points, double seconds);

	using CurvePoints = std::vector<std::pair<float, float>>; // From 0 to 1, sorted.




	struct ClipSettings
	{
		std::array<float, (size_t)ClipProperty::Count> values;
		KeyframeTracks keyframes;

		/* Picture. */
		bool isDisabled = false;           // Neither seen nor heard. Texts and stickers use it too.
		bool isPlaceholder = false;        // In a template: a picture that another file takes the place of, see Templates.
		bool isMirrored = false;
		float crop[4] = {};                // What's cut off at the left, top, right and bottom, in percent.
		bool isScaleUniform = true;
		bool isBlended = true;      // Opacity and mode.
		BlendMode blendMode = BlendMode::Normal;
		ClipBackground background = ClipBackground::None;
		Color backgroundColor = Color::FromArgb(255, 32, 34, 40);
		bool isStabilized = false;
		int stabilization = 1;      // Weak, recommended, strong.
		std::shared_ptr<const MotionTrack> motion;
		std::shared_ptr<const MotionTrack> smoothMotion;
		bool isMotionBlurred = false;
		float motionBlur = 50.0f;             // Percent of a thirtieth of a second, that's as long as the shutter of a film camera is open.
		double shownBlur = 0.0;               // The seconds of the file that flow into a single picture. It isn't saved, only the player needs it.
		bool isDenoised = false;
		UpscaleMethod upscaler = UpscaleMethod::None;
		UpscaleInput upscaleInput = UpscaleInput::Auto;
		int upscaleModel = 0;                 // Of DLSS: 0 = the recommended one, otherwise the number of the letter.
		PictureSharpener sharpener = PictureSharpener::Rcas;
		float upscaleSharpness = 0.0f;        // Percent. It works without an upscaler too.
		bool areFramesGenerated = false;      // A new picture between every two of the file.
		bool isDeflickered = false;
		bool isKeyed = false;
		Color keyColor = Color::FromArgb(255, 0, 200, 60);
		bool isMasked = true;
		MaskSettings mask;
		bool isRetouched = true;

		/* Tracking. */
		bool isTracked = false;
		float trackX = 0.5f;        // The place of the object in the first picture.
		float trackY = 0.5f;
		float trackSize = 0.25f;    // Of the height.
		float trackZoom = 1.5f;
		std::shared_ptr<const MotionTrack> track;

		/* Sound. */
		int audioTrack = 0;                // Of a file with several, -1 = all together.
		bool isSoundChanged = true; // Volume and fades.
		float fadeInSeconds = 0.0f;
		float fadeOutSeconds = 0.0f;
		bool isDucked = false;             // It gets quieter while someone speaks in another clip.
		float duckDecibels = 14.0f;        // By that much.
		std::shared_ptr<const std::vector<float>> beats; // The times in the file, null when nobody has looked for them.
		bool isEqualized = true;
		std::array<float, equalizerBandCount> equalizer = {}; // Decibels.
		bool isNormalized = false;
		bool isVoiceEnhanced = false;
		bool isNoiseReduced = false;
		VoiceSeparation separation = VoiceSeparation::None;
		SoundChannels channels = SoundChannels::Unchanged;
		VoiceEffect voice = VoiceEffect::None;

		/* Speed. */
		float speed = 1.0f;
		bool isPitchChanged = false;
		SpeedCurve speedCurve = SpeedCurve::None;
		CurvePoints speedPoints;    // The part of the file and the speed on its scale, see SpeedFromScale.
		SlowMotion slowMotion = SlowMotion::Repeat;

		/* Animations. */
		int animations[3] = {};     // In, out, loop.
		float animationSeconds[3] = { 0.5f, 0.5f, 1.0f };

		/* Colors. */
		bool isAutoColored = false;
		ColorBalance autoBalance;
		bool isMatched = false;
		std::wstring matchName;
		ColorBalance matchBalance;
		bool isLutUsed = true;
		std::shared_ptr<const ColorLut> lut;
		bool isSkinProtected = false;
		bool isAdjusted = true;
		bool isHslUsed = true;
		bool areCurvesUsed = true;
		CurvePoints curves[4];      // Brightness, red, green and blue. Empty = a straight line.
		bool isColorMasked = true;
		MaskSettings colorMask;


		ClipSettings();

		float Get(ClipProperty property, double seconds) const;
		bool IsSilent() const; // The sound was separated or turned all the way down.
		void Set(ClipProperty property, double seconds, float value);
		void ToggleKeyframe(ClipProperty property, double seconds);
		void Reset(ClipProperty property);
		bool IsDefault(ClipProperty property) const;
		bool AreDefault(ClipProperty first, ClipProperty last) const;

		bool ChangesColors() const;
		bool ChangesPicture() const; // Whether ClipRenderer has to draw the clip.
		bool IsSharpened() const { return upscaleSharpness >= 1.0f; }
		bool IsEnhanced() const { return upscaler != UpscaleMethod::None || IsSharpened() || areFramesGenerated; } // By Upscaler.h.
		bool IsCropped() const;
		bool ChangesTime() const;
		bool ChangesSound() const;
		bool IsEqualized() const;

		/*
			Takes only what's different between two states of another clip, for changing several clips at once.
			What was found out about the other file, such as its movements, stays there.
		*/
		void TakeChanges(const ClipSettings& before, const ClipSettings& after, double beforeSeconds, double seconds);

		/* What the button "Apply to all" and the presets take over. */
		void CopyColors(const ClipSettings& source);
	};




	/* The speed curves have 0.1 at the bottom, 1 in the middle and 10 at the top. */
	float SpeedFromScale(float scale);
	float ScaleFromSpeed(float speed);
	CurvePoints GetSpeedCurvePoints(SpeedCurve curve);

	/* A smooth line through the points. */
	float GetCurveValue(const CurvePoints& points, float x);




	/* Which moment of the file is shown at a time of the clip. */
	class ClipTimeMap
	{
	private:
		double sourceSeconds = 0.0;
		double durationSeconds = 0.0;
		float speed = 1.0f;
		std::vector<double> localTimes; // For equal parts of the file, only with a curve.


	public:
		ClipTimeMap(const ClipSettings& settings, double sourceSeconds);

		double GetDuration() const;
		double ToSource(double localSeconds) const;
		double ToLocal(double seconds) const;
		bool HasCurve() const;
		float GetSpeed() const;
	};




	/* How long the shutter is open, 0 without motion blur. */
	double GetShutterSeconds(const ClipSettings& settings);

	/* The filters that change the times of the pictures and sounds of a file that's read from the local time on, empty when nothing changes. */
	std::wstring BuildClipTimeFilter(const ClipSettings& settings, double sourceSeconds, double localSeconds);

	/* Everything about the sound of a clip. The levels are how much it's turned down for others, empty = never. */
	std::wstring BuildClipSoundFilter(const ClipSettings& settings, double sourceSeconds, double durationSeconds, double localSeconds, const LevelPoints& levels = LevelPoints(), bool isWithVolume = true);

	/* Volume, fades and levels together at the times of the clip. The player uses them by itself, so they can change while it plays. */
	LevelPoints GetClipLevels(const ClipSettings& settings, double durationSeconds, const LevelPoints& levels = LevelPoints());




	/* What an animation does to the picture at a moment. */
	struct AnimationState
	{
		float scaleX = 1.0f;
		float scaleY = 1.0f;
		float x = 0.0f;          // Parts of the canvas.
		float y = 0.0f;
		float rotation = 0.0f;
		float opacity = 1.0f;
		float blur = 0.0f;       // Of the height.
		float flash = 0.0f;      // Towards white.
		float colorShift = 0.0f; // Of the width.
		float tear = 0.0f;       // How far the stripes of a glitch are moved, of the width.
		float wipe = 1.0f;       // The shown part.
		int wipeShape = 0;       // From the left, from the top, circle, blinds, from the middle.
		float seed = 0.0f;
	};

	AnimationState GetAnimationState(const ClipSettings& settings, double localSeconds, double durationSeconds);
	AnimationState GetAnimationPart(ClipAnimationKind kind, int index, float part);




	/* Where the picture of a clip is on the canvas, in parts of its width and height. */
	struct ClipPlacement
	{
		float centerX = 0.5f;
		float centerY = 0.5f;
		float width = 1.0f;
		float height = 1.0f;
		float rotation = 0.0f;
	};

	ClipPlacement GetClipPlacement(const ClipSettings& settings, double localSeconds, double seconds, double durationSeconds, float pictureAspect, float canvasAspect, bool hasAnimation = true);




	const wchar_t* GetBlendModeName(BlendMode mode);
	const wchar_t* GetClipBackgroundName(ClipBackground background);
	const wchar_t* GetMaskShapeName(MaskShape shape);
	const wchar_t* GetVoiceEffectName(VoiceEffect effect);
	const wchar_t* GetVoiceSeparationName(VoiceSeparation separation);
	const wchar_t* GetSoundChannelsName(SoundChannels channels);
	const wchar_t* GetSpeedCurveName(SpeedCurve curve);
	const wchar_t* GetSlowMotionName(SlowMotion mode);

	/* Color presets are small text files in the folder of the user. */
	std::vector<std::wstring> GetColorPresets();
	std::wstring SaveColorPreset(const ClipSettings& settings);
	bool LoadColorPreset(const std::wstring& name, ClipSettings& settings);
}
