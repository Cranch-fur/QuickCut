#pragma once
#include <array>
#include <string>
#include <vector>

#include "Core/Graphics.h"
#include "Keyframes.h"






/*
	The look of a clip: a filter, effects and the transition at its start.
	The preview and the export get their pictures from the same FFmpeg filter, which is built here, so both look the same.
	The small pictures of the library are too many for FFmpeg, their looks are calculated here pixel by pixel.
*/
namespace QuickCut
{
	enum class LookEffect
	{
		Blur,
		Glow,
		FilmGrain,
		ColorShift,
		Vhs,
		ScanLines,
		Pixelate,
		Mirror,
		Sketch,
		Negative,
		Posterize,
		Vignette,
		Shake,
		OldFilm,
		Crisp,
		Fisheye,
		Thermal,
		NeonEdges,
		Emboss,
		NightVision,
		Strobe,
		LightTrails,
		Ghost,
		Kaleidoscope,
		Letterbox,
		Dream,
		Mogg, // From here on they're the ones known from short videos.
		Phonk,
		DeepFried,
		BeatZoom,
		BeatFlash,
		BassShake,
		ColorPulse,
		NegativeFlash,
		GrayBeat,
		GlitchJumps,
		SpeedZoom,
		ManyScreens,
		Strips,
		Dizzy,
		Comic,
		AngelGlow,
		Bloom,
		SoftFocus,
		Orton,
		Fog,
		ChromaticGlow,
		TiltShift,
		Spotlight,
		VerticalMirror,
		QuadMirror,
		Mosaic,
		Prism,
		RadialBlur,
		InkOutline,
		EdgeGlow,
		Charcoal,
		Watercolor,
		StainedGlass,
		Interlace,
		StaticTv,
		TrackingError,
		Projector,
		CrtGlow,
		FilmStrip,
		Polaroid,
		HeartGlow,
		Flicker,
		Pulse,
		Breathing,
		BounceZoom,
		Drift,
		Handheld,
		KenBurns,
		LightLeak,
		Rainbow,
		VignettePulse,
		ScreenRoll,
		/* Modern effects, added after the original set so saved projects keep their numbers. */
		MotionBlur,
		VerticalBlur,
		AnamorphicBloom,
		GlassRipple,
		BlockGlitch,
		RgbDrift,
		Halftone,
		StarFilter,
		LightSweep,
		NeonScan,
		Count,
	};




	enum class LookTransition
	{
		None,
		Fade,
		ThroughBlack,
		ThroughWhite,
		WipeLeft,
		WipeRight,
		WipeUp,
		WipeDown,
		SlideLeft,
		SlideRight,
		SlideUp,
		SlideDown,
		CircleOpen,
		CircleClose,
		ZoomIn,
		Dissolve, // From here on they're only drawn by MixTransition, FFmpeg has none that look the same.
		Pixels,
		Clock,
		SoftLeft,
		SoftRight,
		SqueezeSideways,
		SqueezeDown,
		DoorsOpen,
		DoorsClose,
		Diagonal,
		Cover,
		Reveal,
		BlurThrough,
		Gray,
		Glitch,
		Burn,
		WhipLeft, // From here on they're drawn by MixTrendTransition.
		WhipRight,
		WhipUp,
		WhipDown,
		SpinBlur,
		ZoomPunch,
		ZoomPullOut,
		Warp,
		FlashBang,
		ShakeCut,
		RgbSplit,
		Mogg,
		BassDrop,
		StrobeCut,
		NegativeHit,
		Slices,
		LightLeak,
		FilmRoll,
		TapeRewind,
		TvOff,
		Shatter,
		Swirl,
		Ripple,
		PageTurn,
		Cube,
		HeartOpen,
		StarOpen,
		Blinds,
		Checkerboard,
		PaperTear,
		AnimeLines,
		Ink,
		BounceIn,
		Aura,
		Snapshot,
		Heartbeat, // From here on they're grouped by genre: short videos, travel and games.
		PhonkDrift,
		Datamosh,
		FlipCut,
		Paparazzi,
		Shockwave,
		PaintPop,
		LockIn,
		HypeBeam,
		BeatGrid,
		WindowSeat,
		Postcard,
		RoadTrip,
		BoardingPass,
		PassportStamp,
		CloudPass,
		OceanWave,
		Sunrise,
		CompassSpin,
		GlobeSpin,
		TntBlast,
		TetrisDrop,
		PixelRespawn,
		GameOver,
		Portal,
		Hitmarker,
		LevelUp,
		BossLightning,
		NitroBoost,
		LoadingScreen,
		CrossZoom, // From here on they're the popular transitions, each a single effect of its own.
		ColorFlash,
		ShineSweep,
		Aperture,
		ShutterSnap,
		DiamondWipe,
		HexGrid,
		TriangleWave,
		SpiralSwipe,
		Pinwheel,
		StageCurtain,
		VenetianTwist,
		DominoWave,
		TileSwap,
		GravityDrop,
		ElasticSnap,
		Pendulum,
		CardFlip,
		Carousel,
		TunnelZoom,
		Hyperspace,
		BlackHole,
		DollyZoom,
		Parallax,
		NeonPulse,
		LaserScan,
		Hologram,
		SignalLoss,
		CrtRoll,
		PixelSort,
		Halftone,
		CodeRain,
		BokehDrift,
		LensFlare,
		Aurora,
		RainbowSweep,
		Eclipse,
		Confetti,
		Fireworks,
		Sparkles,
		BubblePop,
		PaintDrip,
		Tornado,
		Spotlight,
		DiscoBall,
		FilmLeader,
		VignettePulse,
		RollSpin,
		QuadPush,
		SmearCut,
		RibbonWipe, // From here on they're the extra transitions, drawn by MixTrendTransition as well.
		CrossOpen,
		XWipe,
		ChevronWipe,
		ZigzagWipe,
		WaveWipe,
		StepWipe,
		CornerWipe,
		FanOpen,
		Accordion,
		OrigamiFold,
		EnvelopeOpen,
		PanelSlide,
		ScrollUnroll,
		MapFold,
		JigsawSwap,
		BrickWall,
		MosaicBuild,
		VoronoiShift,
		RingWipe,
		ZoomWhip,
		SpinWhip,
		FocusPull,
		DepthPush,
		PerspectiveTilt,
		ThreeDSwing,
		ThreeDTurn,
		PageFlutter,
		RollUp,
		CylinderSpin,
		Vortex,
		Whirlpool,
		RippleZoom,
		LiquidMelt,
		HeatHaze,
		GlitchBars,
		PixelSwarm,
		PixelRain,
		DitherDissolve,
		NoiseGate,
		StaticBurst,
		ChannelSurf,
		TickerWipe,
		FrameDrop,
		PrismShift,
		ChromaticSlide,
		DataStream,
		CircuitTrace,
		RadarSweep,
		SonarPulse,
		OceanSwell,
		WindGust,
		Sandstorm,
		SnowDrift,
		RainStreaks,
		StormFlash,
		FogRoll,
		CloudWipe,
		SunsetGlow,
		FireflyDrift,
		PetalFall,
		LeafBlow,
		BubblesRise,
		SmokeWisp,
		DustPuff,
		ColorBars,
		RainbowCurtain,
		LightBeams,
		GlowBloom,
		StarburstFlash,
		LensBlink,
		DuotoneFade,
		SolarFlip,
		SpectrumRipple,
		NeonGrid,
		StarIris,
		DiamondGrid,
		TriangleTiles,
		HexSpin,
		SpiralTiles,
		ConcentricRings,
		TargetZoom,
		BannerUnroll,
		FlagWave,
		PaperPlane,
		Streamers,
		FilmFlicker,
		DollyRoll,
		MiniatureTilt,
		LensCap,
		SplitDiopter,
		ShutterDrag,
		DoubleExposure,
		FeatherWipe,
		NeonTrail,
		KaleidoFold,
		BokehBloom,
		GhostEcho,
		GlowWipe,
		RibbonTwist,
		AmberWipe, // From here on they are the bonus transitions, one hundred fifty more drawn by MixTrendTransition.
		AquaWipe,
		CoralWipe,
		EmeraldWipe,
		IndigoWipe,
		LilacWipe,
		MagentaWipe,
		OpalWipe,
		RubyWipe,
		VioletWipe,
		AmberSlide,
		AquaSlide,
		CoralSlide,
		EmeraldSlide,
		IndigoSlide,
		LilacSlide,
		MagentaSlide,
		OpalSlide,
		RubySlide,
		VioletSlide,
		AmberZoom,
		AquaZoom,
		CoralZoom,
		EmeraldZoom,
		IndigoZoom,
		LilacZoom,
		MagentaZoom,
		OpalZoom,
		RubyZoom,
		VioletZoom,
		AmberSpin,
		AquaSpin,
		CoralSpin,
		EmeraldSpin,
		IndigoSpin,
		LilacSpin,
		MagentaSpin,
		OpalSpin,
		RubySpin,
		VioletSpin,
		AmberFlip,
		AquaFlip,
		CoralFlip,
		EmeraldFlip,
		IndigoFlip,
		LilacFlip,
		MagentaFlip,
		OpalFlip,
		RubyFlip,
		VioletFlip,
		AmberFold,
		AquaFold,
		CoralFold,
		EmeraldFold,
		IndigoFold,
		LilacFold,
		MagentaFold,
		OpalFold,
		RubyFold,
		VioletFold,
		AmberBlur,
		AquaBlur,
		CoralBlur,
		EmeraldBlur,
		IndigoBlur,
		LilacBlur,
		MagentaBlur,
		OpalBlur,
		RubyBlur,
		VioletBlur,
		AmberBeam,
		AquaBeam,
		CoralBeam,
		EmeraldBeam,
		IndigoBeam,
		LilacBeam,
		MagentaBeam,
		OpalBeam,
		RubyBeam,
		VioletBeam,
		AmberWave,
		AquaWave,
		CoralWave,
		EmeraldWave,
		IndigoWave,
		LilacWave,
		MagentaWave,
		OpalWave,
		RubyWave,
		VioletWave,
		AmberTiles,
		AquaTiles,
		CoralTiles,
		EmeraldTiles,
		IndigoTiles,
		LilacTiles,
		MagentaTiles,
		OpalTiles,
		RubyTiles,
		VioletTiles,
		AmberGlitch,
		AquaGlitch,
		CoralGlitch,
		EmeraldGlitch,
		IndigoGlitch,
		LilacGlitch,
		MagentaGlitch,
		OpalGlitch,
		RubyGlitch,
		VioletGlitch,
		AmberBurst,
		AquaBurst,
		CoralBurst,
		EmeraldBurst,
		IndigoBurst,
		LilacBurst,
		MagentaBurst,
		OpalBurst,
		RubyBurst,
		VioletBurst,
		AmberBloom,
		AquaBloom,
		CoralBloom,
		EmeraldBloom,
		IndigoBloom,
		LilacBloom,
		MagentaBloom,
		OpalBloom,
		RubyBloom,
		VioletBloom,
		AmberDrift,
		AquaDrift,
		CoralDrift,
		EmeraldDrift,
		IndigoDrift,
		LilacDrift,
		MagentaDrift,
		OpalDrift,
		RubyDrift,
		VioletDrift,
		AmberPrism,
		AquaPrism,
		CoralPrism,
		EmeraldPrism,
		IndigoPrism,
		LilacPrism,
		MagentaPrism,
		OpalPrism,
		RubyPrism,
		VioletPrism,
		/* Modern transitions, added after the bonus set so saved projects keep their numbers. */
		LiquidGlass,
		LumaWipe,
		EchoTrail,
		ZoomGlitch,
		PrismCurtain,
		KineticPush,
		DreamDissolve,
		InkBloom,
		LightSpeed,
		PixelMelt,
		CrystalWipe,
		NeonOrbit,
		FocusSplit,
		CometSweep,
		SoftGlitch,
		EchoZoom,
		PrismSlice,
		HoloScan,
		Starfall,
		GlassLens,
		/* From here on they are the ultra transitions: ten families and sixty-one colors each. */
		Count,
	};




	struct ClipLook
	{
		int filterIndex = 0;                 // 0 = no filter.
		float filterStrength = 1.0f;
		std::vector<LookEffect> effects;     // In the order they were added.
		std::array<float, (size_t)LookEffect::Count> effectStrengths;
		KeyframeTracks effectKeys;           // The strengths that change, with the number of the effect. The times are those of the clip.
		LookTransition transition = LookTransition::None;
		float transitionSeconds = 0.6f;
		bool isOnMusic = true;               // The effects on the beat follow the music, see MusicBeats.
		float musicSpeed = 1.0f;             // How much faster than 120 beats a minute it is, and how far its beat is when the clip starts.
		float musicStart = 0.0f;
		double shownSeconds = 0.0;           // The moment of the clip the filter starts at. It isn't saved, only the player needs it.

		ClipLook();
		bool HasEffect(LookEffect effect) const;
		void ToggleEffect(LookEffect effect);
		float GetStrength(LookEffect effect, double seconds) const;
		void SetStrength(LookEffect effect, double seconds, float strength);

		/* What the clip looks like at one moment of it. */
		ClipLook At(double seconds) const;
		bool ChangesPicture() const;
	};




	/* Three rows (red, green, blue) of a factor per color and an offset from 0 to 1. */
	struct ColorMatrix
	{
		float values[3][4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } };

		ColorMatrix Then(const ColorMatrix& next) const;
		ColorMatrix Blend(float strength) const;

		static ColorMatrix Saturation(float amount);
		static ColorMatrix Gain(float red, float green, float blue);
		static ColorMatrix Offset(float red, float green, float blue);
		static ColorMatrix Contrast(float amount);
	};




	int GetLookFilterCount();
	const wchar_t* GetLookFilterName(int index); // English, for Tr.
	ColorMatrix GetLookFilterMatrix(int index);
	const wchar_t* GetLookEffectName(LookEffect effect);
	const wchar_t* GetLookTransitionName(LookTransition transition);

	/* The groups on the tabs. The first one holds everything, a preset belongs to one of the others. */
	const std::vector<const wchar_t*>& GetLookFilterCategories();
	const std::vector<const wchar_t*>& GetLookEffectCategories();
	const std::vector<const wchar_t*>& GetLookTransitionCategories();
	int GetLookFilterCategory(int index);
	int GetLookEffectCategory(LookEffect effect);
	int GetLookTransitionCategory(LookTransition transition);

	/* Whether the effect changes with the time, so it's worth to be shown moving. */
	bool IsMovingEffect(LookEffect effect);

	/* The effects on the beat are made for music with 120 beats a minute. With other music their time runs faster or slower. */
	static constexpr double beatSeconds = 0.5;
	bool IsBeatEffect(LookEffect effect);

	/* The parts of the effects that LookPainter needs too. */
	ColorMatrix GetMoggMatrix(float strength);
	ColorMatrix GetPhonkMatrix(float strength);
	ColorMatrix GetDeepFriedMatrix(float strength);
	ColorMatrix GetComicMatrix(float strength);
	ColorMatrix GetAngelMatrix(float strength);
	int GetScreenCount(float strength);

	/* The FFmpeg filter of a picture with this size, empty when nothing changes. The labels of its branches start with the name, which has to be different for every clip. */
	std::wstring BuildLookFilter(const ClipLook& look, int width, int height, const std::wstring& name);

	/* The name FFmpeg's xfade has for the transition. */
	std::wstring GetTransitionFilterName(LookTransition transition);

	/* The same looks for small pictures with BGRA pixels. */
	void ApplyLookToPixels(const ClipLook& look, int width, int height, std::vector<BYTE>& pixels);

	/*
		The parts of a look that the graphics card draws itself: a color matrix, grain and a vignette.
		False when an effect is among them that only FFmpeg or the pixel routines can make.
	*/
	bool GetCardLookParts(const ClipLook& look, double seconds, ColorMatrix& matrix, float& grain, float& vignette);
	bool IsCardLookEffect(LookEffect effect); // Whether the effect is slow in FFmpeg and fast on the card.

	/* Mixes two pictures of the same size the way xfade does, from 0 (only the first one) to 1 (only the second one). */
	void MixTransition(LookTransition transition, float progress, int width, int height, const std::vector<BYTE>& from, const std::vector<BYTE>& to, std::vector<BYTE>& mixed);
}
