#include "Editor.h"

#include "Settings.h"

#include <atomic>
#include <cwctype>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "LookPainter.h"
#include "ReadyLooks.h"
#include "TrendTexts.h"






/*
	The tabs of the editor behind the media (sound, text, stickers, effects, transitions, subtitles, filters and correction)
	and what they change about the looks of the clips.
*/
namespace QuickCut
{
	enum EditorTab
	{
		MediaTab,
		SoundTab,
		TextTab,
		StickerTab,
		EffectTab,
		TransitionTab,
		SubtitleTab,
		FilterTab,
		CorrectionTab,
	};

	static bool IsLookTab(int tab)
	{
		return tab == EffectTab || tab == TransitionTab || tab == FilterTab || tab == CorrectionTab;
	}

	/* The rows of the correction, the same values as on the page "Adjust" of the clip. */
	static const int correctionCount = (int)ClipProperty::Vignette - (int)ClipProperty::Temperature + 1;

	static ClipProperty GetCorrection(int row)
	{
		return (ClipProperty)((int)ClipProperty::Temperature + row);
	}

	/* Where a transition shows best what it does, for its still picture. */
	static float GetTransitionMoment(LookTransition transition)
	{
		switch (transition)
		{
			case LookTransition::ThroughBlack:
			case LookTransition::ThroughWhite: return 0.32f;
			case LookTransition::WhipLeft:
			case LookTransition::WhipRight:
			case LookTransition::WhipUp:
			case LookTransition::WhipDown: return 0.31f;
			case LookTransition::SpinBlur:
			case LookTransition::ZoomPunch:
			case LookTransition::ZoomPullOut:
			case LookTransition::Warp: return 0.38f;
			case LookTransition::FlashBang: return 0.44f;
			case LookTransition::Mogg: return 0.42f;
			case LookTransition::BassDrop: return 0.68f;
			case LookTransition::NegativeHit: return 0.55f;
			case LookTransition::TvOff: return 0.26f;
			case LookTransition::HeartOpen:
			case LookTransition::StarOpen: return 0.5f;
			case LookTransition::BounceIn: return 0.25f;
			case LookTransition::Snapshot: return 0.62f;
			case LookTransition::Heartbeat: return 0.26f;
			case LookTransition::FlipCut: return 0.4f;
			case LookTransition::Paparazzi: return 0.42f;
			case LookTransition::PaintPop: return 0.55f;
			case LookTransition::LockIn: return 0.58f;
			case LookTransition::WindowSeat: return 0.52f;
			case LookTransition::Postcard: return 0.55f;
			case LookTransition::Sunrise: return 0.55f;
			case LookTransition::CompassSpin: return 0.34f;
			case LookTransition::TntBlast: return 0.5f;
			case LookTransition::TetrisDrop: return 0.5f;
			case LookTransition::PixelRespawn: return 0.6f;
			case LookTransition::GameOver: return 0.35f;
			case LookTransition::Hitmarker: return 0.56f;
			case LookTransition::LevelUp: return 0.44f;
			case LookTransition::BossLightning: return 0.38f;
			case LookTransition::NitroBoost: return 0.38f;
			case LookTransition::LoadingScreen: return 0.45f;
			case LookTransition::ShutterSnap: return 0.42f;
			case LookTransition::GravityDrop: return 0.42f;
			case LookTransition::Pendulum: return 0.42f;
			case LookTransition::CardFlip: return 0.36f;
			case LookTransition::CodeRain: return 0.55f;
			case LookTransition::Confetti: return 0.55f;
			case LookTransition::Fireworks: return 0.55f;
			case LookTransition::FilmLeader: return 0.32f;
			case LookTransition::VignettePulse: return 0.32f;
			case LookTransition::QuadPush: return 0.42f;
			case LookTransition::CrossOpen:
			case LookTransition::XWipe:
			case LookTransition::BrickWall:
			case LookTransition::MosaicBuild:
			case LookTransition::RingWipe:
			case LookTransition::DepthPush:
			case LookTransition::PerspectiveTilt:
			case LookTransition::ThreeDSwing:
			case LookTransition::ThreeDTurn:
			case LookTransition::RollUp:
			case LookTransition::CylinderSpin:
			case LookTransition::Vortex:
			case LookTransition::Whirlpool:
			case LookTransition::RippleZoom:
			case LookTransition::LiquidMelt:
			case LookTransition::HeatHaze:
			case LookTransition::GlitchBars:
			case LookTransition::PixelSwarm:
			case LookTransition::PixelRain:
			case LookTransition::DitherDissolve:
			case LookTransition::NoiseGate:
			case LookTransition::StaticBurst:
			case LookTransition::ChannelSurf:
			case LookTransition::TickerWipe:
			case LookTransition::FrameDrop:
			case LookTransition::PrismShift:
			case LookTransition::ChromaticSlide:
			case LookTransition::DataStream:
			case LookTransition::CircuitTrace:
			case LookTransition::RadarSweep:
			case LookTransition::SonarPulse:
			case LookTransition::OceanSwell:
			case LookTransition::WindGust:
			case LookTransition::Sandstorm:
			case LookTransition::SnowDrift:
			case LookTransition::RainStreaks:
			case LookTransition::StormFlash:
			case LookTransition::FogRoll:
			case LookTransition::SunsetGlow:
			case LookTransition::FireflyDrift:
			case LookTransition::PetalFall:
			case LookTransition::LeafBlow:
			case LookTransition::BubblesRise:
			case LookTransition::SmokeWisp:
			case LookTransition::DustPuff:
			case LookTransition::ColorBars:
			case LookTransition::RainbowCurtain:
			case LookTransition::LightBeams:
			case LookTransition::GlowBloom:
			case LookTransition::StarburstFlash:
			case LookTransition::LensBlink:
			case LookTransition::DuotoneFade:
			case LookTransition::SolarFlip:
			case LookTransition::SpectrumRipple:
			case LookTransition::NeonGrid:
			case LookTransition::StarIris:
			case LookTransition::DiamondGrid:
			case LookTransition::TriangleTiles:
			case LookTransition::HexSpin:
			case LookTransition::SpiralTiles:
			case LookTransition::ConcentricRings:
			case LookTransition::TargetZoom:
			case LookTransition::BannerUnroll:
			case LookTransition::PaperPlane:
			case LookTransition::Streamers:
			case LookTransition::MiniatureTilt:
			case LookTransition::LensCap:
			case LookTransition::SplitDiopter:
			case LookTransition::ShutterDrag:
			case LookTransition::DoubleExposure:
			case LookTransition::KaleidoFold:
			case LookTransition::BokehBloom:
			case LookTransition::GhostEcho:
			case LookTransition::FocusPull:
			case LookTransition::JigsawSwap:
			case LookTransition::VoronoiShift:
			case LookTransition::FlagWave:
			case LookTransition::FilmFlicker:
			case LookTransition::DollyRoll: return 0.5f;
			case LookTransition::CloudWipe:
			case LookTransition::RibbonWipe:
			case LookTransition::ChevronWipe:
			case LookTransition::ZigzagWipe:
			case LookTransition::WaveWipe:
			case LookTransition::StepWipe:
			case LookTransition::CornerWipe:
			case LookTransition::FanOpen:
			case LookTransition::ScrollUnroll:
			case LookTransition::MapFold:
			case LookTransition::Accordion:
			case LookTransition::OrigamiFold:
			case LookTransition::EnvelopeOpen:
			case LookTransition::PanelSlide:
			case LookTransition::PageFlutter:
			case LookTransition::FeatherWipe:
			case LookTransition::NeonTrail:
			case LookTransition::GlowWipe:
			case LookTransition::RibbonTwist: return 0.45f;
			default: return 0.45f;
		}
	}

	static int FindReadyAnimation(int look)
	{
		const std::vector<ClipAnimationInfo>& animations = GetClipAnimations(ClipAnimationKind::In);
		for (int i = 0; i < (int)animations.size(); i++)
		{
			if (std::wstring(GetReadyLooks()[(size_t)look].animationIn) == animations[(size_t)i].name)
				return i;
		}
		return 0;
	}

	static std::wstring FormatPercent(float value)
	{
		return std::to_wstring((int)std::lround(value)) + L" %";
	}

	static std::wstring FormatSigned(float value)
	{
		int rounded = (int)std::lround(value);
		return (rounded > 0 ? L"+" : L"") + std::to_wstring(rounded);
	}

	/*
		Own preview pictures of the library, next to QuickCut.exe:
		- Resources\transitions\from_<name>.png and to_<name>.png: the two sides of a transition;
		- Resources\previews\<name>.png: the picture an effect, a filter or a ready look is shown on.
		(.jpg, .jpeg and .bmp work too.) Which one takes which picture is chosen below in code by name.
		Without a picture they show the frame of the clip or a painted scene.
	*/
	static std::wstring GetResourceFolder(const wchar_t* name)
	{
		wchar_t executable[MAX_PATH] = {};
		DWORD length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
		std::wstring folder(executable, length);
		size_t separator = folder.find_last_of(L"\\/");
		return (separator == std::wstring::npos ? L"" : folder.substr(0, separator + 1)) + L"Resources\\" + name + L"\\";
	}

	static bool IsPhotoExtension(const std::wstring& extension)
	{
		return _wcsicmp(extension.c_str(), L".png") == 0 || _wcsicmp(extension.c_str(), L".jpg") == 0 || _wcsicmp(extension.c_str(), L".jpeg") == 0 || _wcsicmp(extension.c_str(), L".bmp") == 0;
	}

	static std::wstring FindPhotoFile(const std::wstring& folder, const std::wstring& name)
	{
		for (const wchar_t* extension : { L".png", L".jpg", L".jpeg", L".bmp" })
		{
			std::wstring path = folder + name + extension;
			if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
				return path;
		}
		return L"";
	}

	static bool LoadPhotoFile(const std::wstring& path, int width, int height, std::vector<BYTE>& pixels)
	{
		if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
			return false;

		Gdiplus::Bitmap image(path.c_str());
		if (image.GetLastStatus() != Gdiplus::Ok || image.GetWidth() == 0 || image.GetHeight() == 0)
			return false;

		pixels.assign((size_t)width * height * 4, 0);
		Gdiplus::Bitmap canvas(width, height, width * 4, PixelFormat32bppRGB, pixels.data());
		Gdiplus::Graphics native(&canvas);
		native.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
		native.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
		float scale = std::max(width / (float)image.GetWidth(), height / (float)image.GetHeight());
		float pictureWidth = image.GetWidth() * scale;
		float pictureHeight = image.GetHeight() * scale;
		native.DrawImage(&image, Gdiplus::RectF((width - pictureWidth) * 0.5f, (height - pictureHeight) * 0.5f, pictureWidth, pictureHeight));
		native.Flush();
		for (size_t i = 3; i < pixels.size(); i += 4)
			pixels[i] = 255;
		return true;
	}

	/*
		Pictures the library shows effects, filters and ready looks on. They are real photographs from
		Resources\previews and Resources\transitions. Neighbours never use the same picture: the
		index steps through the pool by five, and eleven pictures are coprime with five.
	*/
	static const wchar_t* const previewPhotoNames[] =
	{
		L"sunny", L"magenta", L"city",
		L"from_golden_hour", L"to_golden_hour", L"from_pink_city", L"to_pink_city",
		L"from_waterfall", L"to_waterfall", L"from_colosseum", L"to_colosseum",
	};
	static constexpr int previewPhotoCount = (int)(sizeof(previewPhotoNames) / sizeof(previewPhotoNames[0]));

	static const wchar_t* GetPreviewPhotoName(int index)
	{
		int position = (index * 5 + 1) % previewPhotoCount;
		if (position < 0)
			position += previewPhotoCount;
		return previewPhotoNames[position];
	}

	static const wchar_t* GetTransitionPhotoName(LookTransition)
	{
		return nullptr;
	}

	static const wchar_t* GetEffectPhotoName(LookEffect effect)
	{
		return GetPreviewPhotoName((int)effect);
	}

	static const wchar_t* GetFilterPhotoName(int filter)
	{
		return GetPreviewPhotoName(filter + 4);
	}

	/* A ready look is shown on the picture of its filter, or of its first effect when it has no filter. */
	static const wchar_t* GetReadyLookPhotoName(int look)
	{
		const ReadyLook& ready = GetReadyLooks()[(size_t)look];
		std::wstring filter = ready.filter != nullptr ? ready.filter : L"";
		if (filter.empty() == false && filter != L"No filter")
		{
			for (int i = 0; i < GetLookFilterCount(); i++)
			{
				if (filter == GetLookFilterName(i))
					return GetFilterPhotoName(i);
			}
		}
		return ready.effects.empty() ? L"" : GetEffectPhotoName(ready.effects.front().first);
	}

	using PreviewPhotoPair = std::pair<std::vector<BYTE>, std::vector<BYTE>>;

	struct TransitionPhotoPair
	{
		std::wstring name; // The part after "from_" and "to_", lower case.
		std::shared_ptr<const PreviewPhotoPair> pixels;
	};

	static bool LoadNamedPhoto(const std::wstring& name, int width, int height, std::vector<BYTE>& pixels)
	{
		std::wstring path = FindPhotoFile(GetResourceFolder(L"previews"), name);
		if (path.empty())
			path = FindPhotoFile(GetResourceFolder(L"transitions"), name);
		return LoadPhotoFile(path, width, height, pixels);
	}

	/* Every ordered pair of two different library pictures, so no transition has to reuse its neighbour's pair. */
	static std::vector<TransitionPhotoPair> LoadTransitionPhotoPairs(int width, int height)
	{
		std::vector<TransitionPhotoPair> pairs;
		std::vector<std::shared_ptr<const std::vector<BYTE>>> photos;
		for (int i = 0; i < previewPhotoCount; i++)
		{
			auto pixels = std::make_shared<std::vector<BYTE>>();
			if (LoadNamedPhoto(previewPhotoNames[i], width, height, *pixels))
				photos.push_back(pixels);
		}
		int count = (int)photos.size();
		for (int step = 1; step < count; step++)
		{
			for (int first = 0; first < count; first++)
			{
				auto pair = std::make_shared<PreviewPhotoPair>(*photos[(size_t)first], *photos[(size_t)((first + step) % count)]);
				pairs.push_back({ L"", pair });
			}
		}
		return pairs;
	}

	static std::shared_ptr<const PreviewPhotoPair> FindTransitionPhotoPair(const std::vector<TransitionPhotoPair>& pairs, LookTransition, int index)
	{
		if (pairs.empty())
			return nullptr;
		return pairs[(size_t)((index * 7 + 3) % (int)pairs.size())].pixels;
	}

	static std::shared_ptr<const std::vector<BYTE>> LoadPreviewPhoto(const std::wstring& name, int width, int height)
	{
		auto pixels = std::make_shared<std::vector<BYTE>>();
		return LoadNamedPhoto(name, width, height, *pixels) ? std::shared_ptr<const std::vector<BYTE>>(pixels) : nullptr;
	}

	/*
		The preview pictures of the look tabs are expensive to make: every filter, effect and transition applies
		its look or mixes two pictures for a small thumbnail. They are made once here and kept, in the background
		after the editor is built, so opening a tab or changing its group only picks the ready tiles.
	*/
	static constexpr int previewWidth = 144;
	static constexpr int previewHeight = 81;

	struct LookPreviewEntry
	{
		std::shared_ptr<const std::vector<BYTE>> source; // The picture before the look, when there is one.
		std::shared_ptr<Gdiplus::Bitmap> picture;        // The picture after the look.
	};

	class LibraryPreviewCache
	{
	private:
		std::mutex lock;
		std::unordered_map<std::wstring, std::shared_ptr<const std::vector<BYTE>>> photos;
		std::unordered_map<std::wstring, std::shared_ptr<Gdiplus::Bitmap>> photoBitmaps;
		std::shared_ptr<const std::vector<TransitionPhotoPair>> transitionPairs;
		std::vector<std::shared_ptr<const LookPreviewEntry>> effectPreviews;
		std::vector<std::shared_ptr<const LookPreviewEntry>> filterPreviews;
		std::vector<std::shared_ptr<const LookPreviewEntry>> readyLookPreviews;
		std::vector<std::shared_ptr<const LookPreviewEntry>> transitionPreviews;
		std::thread worker;
		std::atomic<bool> isStarted{ false };
		std::atomic<bool> isStopping{ false };

		template<typename T>
		std::shared_ptr<const T> FindEntry(const std::vector<std::shared_ptr<const T>>& entries, int index)
		{
			std::lock_guard<std::mutex> guard(lock);
			return index >= 0 && index < (int)entries.size() ? entries[(size_t)index] : nullptr;
		}

		template<typename T>
		std::shared_ptr<const T> StoreEntry(std::vector<std::shared_ptr<const T>>& entries, int index, const std::shared_ptr<const T>& entry)
		{
			std::lock_guard<std::mutex> guard(lock);
			if (index < 0)
				return nullptr;
			if ((int)entries.size() <= index)
				entries.resize((size_t)index + 1);
			if (entries[(size_t)index] == nullptr)
				entries[(size_t)index] = entry;
			return entries[(size_t)index];
		}

	public:
		std::shared_ptr<const std::vector<BYTE>> GetPhoto(const std::wstring& name)
		{
			if (name.empty())
				return nullptr;
			{
				std::lock_guard<std::mutex> guard(lock);
				auto found = photos.find(name);
				if (found != photos.end())
					return found->second;
			}
			auto pixels = LoadPreviewPhoto(name, previewWidth, previewHeight);
			std::lock_guard<std::mutex> guard(lock);
			return photos.emplace(name, pixels).first->second;
		}

		std::shared_ptr<Gdiplus::Bitmap> GetPhotoBitmap(const std::wstring& name)
		{
			if (name.empty())
				return nullptr;
			{
				std::lock_guard<std::mutex> guard(lock);
				auto found = photoBitmaps.find(name);
				if (found != photoBitmaps.end())
					return found->second;
			}
			std::shared_ptr<const std::vector<BYTE>> pixels = GetPhoto(name);
			if (pixels == nullptr)
				return nullptr;
			std::shared_ptr<Gdiplus::Bitmap> bitmap = CreateMediaBitmap(previewWidth, previewHeight, *pixels);
			std::lock_guard<std::mutex> guard(lock);
			return photoBitmaps.emplace(name, bitmap).first->second;
		}

		std::shared_ptr<const std::vector<TransitionPhotoPair>> GetTransitionPairs()
		{
			{
				std::lock_guard<std::mutex> guard(lock);
				if (transitionPairs != nullptr)
					return transitionPairs;
			}

			std::vector<std::shared_ptr<const std::vector<BYTE>>> loaded;
			for (int i = 0; i < previewPhotoCount; i++)
			{
				auto pixels = GetPhoto(previewPhotoNames[i]);
				if (pixels != nullptr)
					loaded.push_back(pixels);
			}

			auto built = std::make_shared<std::vector<TransitionPhotoPair>>();
			int count = (int)loaded.size();
			for (int step = 1; step < count; step++)
			{
				for (int first = 0; first < count; first++)
				{
					auto pair = std::make_shared<PreviewPhotoPair>(*loaded[(size_t)first], *loaded[(size_t)((first + step) % count)]);
					built->push_back({ L"", pair });
				}
			}

			std::shared_ptr<const std::vector<TransitionPhotoPair>> result = built;
			std::lock_guard<std::mutex> guard(lock);
			if (transitionPairs == nullptr)
				transitionPairs = result;
			return transitionPairs;
		}

		std::shared_ptr<const PreviewPhotoPair> GetTransitionPair(int transition)
		{
			auto pairs = GetTransitionPairs();
			if (pairs == nullptr || pairs->empty())
				return nullptr;
			return FindTransitionPhotoPair(*pairs, (LookTransition)transition, transition);
		}

		std::shared_ptr<const LookPreviewEntry> FindEffectPreview(int effect)
		{
			return FindEntry(effectPreviews, effect);
		}

		std::shared_ptr<const LookPreviewEntry> GetEffectPreview(int effect)
		{
			if (effect < 0 || effect >= (int)LookEffect::Count)
				return nullptr;
			auto existing = FindEntry(effectPreviews, effect);
			if (existing != nullptr)
				return existing;

			auto entry = std::make_shared<LookPreviewEntry>();
			entry->source = GetPhoto(GetEffectPhotoName((LookEffect)effect));
			if (entry->source != nullptr)
			{
				ClipLook look;
				look.effects.push_back((LookEffect)effect);
				std::vector<BYTE> pixels = *entry->source;
				ApplyLookToPixels(look, previewWidth, previewHeight, pixels);
				entry->picture = CreateMediaBitmap(previewWidth, previewHeight, pixels);
			}
			std::shared_ptr<const LookPreviewEntry> stored = entry;
			return StoreEntry(effectPreviews, effect, stored);
		}

		std::shared_ptr<const LookPreviewEntry> FindFilterPreview(int filter)
		{
			return FindEntry(filterPreviews, filter);
		}

		std::shared_ptr<const LookPreviewEntry> GetFilterPreview(int filter)
		{
			if (filter < 0 || filter >= GetLookFilterCount())
				return nullptr;
			auto existing = FindEntry(filterPreviews, filter);
			if (existing != nullptr)
				return existing;

			auto entry = std::make_shared<LookPreviewEntry>();
			entry->source = GetPhoto(GetFilterPhotoName(filter));
			if (entry->source != nullptr)
			{
				ClipLook look;
				look.filterIndex = filter;
				std::vector<BYTE> pixels = *entry->source;
				ApplyLookToPixels(look, previewWidth, previewHeight, pixels);
				entry->picture = CreateMediaBitmap(previewWidth, previewHeight, pixels);
			}
			std::shared_ptr<const LookPreviewEntry> stored = entry;
			return StoreEntry(filterPreviews, filter, stored);
		}

		std::shared_ptr<const LookPreviewEntry> FindReadyLookPreview(int look)
		{
			return FindEntry(readyLookPreviews, look);
		}

		std::shared_ptr<const LookPreviewEntry> GetReadyLookPreview(int look)
		{
			if (look < 0 || look >= (int)GetReadyLooks().size())
				return nullptr;
			auto existing = FindEntry(readyLookPreviews, look);
			if (existing != nullptr)
				return existing;

			auto entry = std::make_shared<LookPreviewEntry>();
			entry->source = GetPhoto(GetReadyLookPhotoName(look));
			if (entry->source != nullptr)
			{
				ClipLook ready = GetReadyClipLook(look);
				std::vector<BYTE> pixels = *entry->source;
				ApplyLookToFrame(ready, 0.12, previewWidth, previewHeight, pixels);
				entry->picture = CreateMediaBitmap(previewWidth, previewHeight, pixels);
			}
			std::shared_ptr<const LookPreviewEntry> stored = entry;
			return StoreEntry(readyLookPreviews, look, stored);
		}

		std::shared_ptr<const LookPreviewEntry> FindTransitionPreview(int transition)
		{
			return FindEntry(transitionPreviews, transition);
		}

		std::shared_ptr<const LookPreviewEntry> GetTransitionPreview(int transition)
		{
			if (transition < 0 || transition >= (int)LookTransition::Count)
				return nullptr;
			auto existing = FindEntry(transitionPreviews, transition);
			if (existing != nullptr)
				return existing;

			auto entry = std::make_shared<LookPreviewEntry>();
			std::shared_ptr<const PreviewPhotoPair> pair = GetTransitionPair(transition);
			if (pair != nullptr)
			{
				std::vector<BYTE> mixed = pair->second;
				if (transition > 0)
					MixTransition((LookTransition)transition, GetTransitionMoment((LookTransition)transition), previewWidth, previewHeight, pair->first, pair->second, mixed);
				entry->picture = CreateMediaBitmap(previewWidth, previewHeight, mixed);
			}
			std::shared_ptr<const LookPreviewEntry> stored = entry;
			return StoreEntry(transitionPreviews, transition, stored);
		}

		void StartWarmup()
		{
			bool expected = false;
			if (isStarted.compare_exchange_strong(expected, true) == false)
				return;

			worker = std::thread([this]()
			{
				for (int i = 0; i < previewPhotoCount && isStopping == false; i++)
					GetPhoto(previewPhotoNames[i]);
				if (isStopping)
					return;

				GetTransitionPairs();
				for (int i = 0; i < (int)LookEffect::Count && isStopping == false; i++)
					GetEffectPreview(i);
				for (int i = 0; i < (int)GetReadyLooks().size() && isStopping == false; i++)
					GetReadyLookPreview(i);
				for (int i = 0; i < GetLookFilterCount() && isStopping == false; i++)
					GetFilterPreview(i);
				for (int i = 0; i < (int)LookTransition::Count && isStopping == false; i++)
					GetTransitionPreview(i);
			});
		}

		void Stop()
		{
			isStopping = true;
			if (worker.joinable())
				worker.join();
		}

		void Clear()
		{
			std::lock_guard<std::mutex> guard(lock);
			photos.clear();
			photoBitmaps.clear();
			transitionPairs.reset();
			effectPreviews.clear();
			filterPreviews.clear();
			readyLookPreviews.clear();
			transitionPreviews.clear();
		}
	};

	static LibraryPreviewCache& GetLibraryPreviewCache()
	{
		static LibraryPreviewCache cache;
		return cache;
	}

	void WarmLibraryPreviewCache()
	{
		GetLibraryPreviewCache().StartWarmup();
	}

	void StopLibraryPreviewCache()
	{
		LibraryPreviewCache& cache = GetLibraryPreviewCache();
		cache.Stop();
		cache.Clear();
	}

}


namespace QuickCut
{
/* Left half: the frame before the effect or filter. Right half: the frame after it. */
static void PaintBeforeAfterBitmaps(Graphics& graphics, const Rect& area, Gdiplus::Bitmap* before, Gdiplus::Bitmap* after)
{
	if (before == nullptr || after == nullptr)
		return;

	float middle = area.x + area.width * 0.5f;
	graphics.PushClip(Rect(area.x, area.y, area.width * 0.5f, area.height));
	graphics.DrawImage(before, area);
	graphics.PopClip();
	graphics.PushClip(Rect(middle, area.y, area.width - area.width * 0.5f, area.height));
	graphics.DrawImage(after, area);
	graphics.PopClip();
	graphics.DrawLine(Color::FromArgb(235, 255, 255, 255), Point(middle, area.y + 3.0f), Point(middle, area.Bottom() - 3.0f), 1.5f, true);

	Font font = Typography::GetFont(TextStyle::Caption);
	TextFormat centered;
	centered.horizontal = TextHorizontalAlignment::Center;
	const wchar_t* labels[2] = { L"Before", L"After" };
	float labelWidth = area.width * 0.5f - 8.0f;
	for (int side = 0; side < 2; side++)
	{
		Rect badge(side == 0 ? area.x + 4.0f : middle + 4.0f, area.Bottom() - 21.0f, std::max(20.0f, labelWidth), 17.0f);
		graphics.FillRoundedRectangle(Color::FromArgb(175, 0, 0, 0), badge, 4.0f);
		graphics.DrawText(Tr(labels[side]), font, badge, Color::FromArgb(255, 255, 255, 255), centered);
	}
}

static void PaintBeforeAfterTile(Graphics& graphics, const Rect& area, const std::vector<BYTE>& before, const std::vector<BYTE>& after, int width, int height)
{
	auto beforeBitmap = CreateMediaBitmap(width, height, before);
	auto afterBitmap = CreateMediaBitmap(width, height, after);
	PaintBeforeAfterBitmaps(graphics, area, beforeBitmap.get(), afterBitmap.get());
}
}




void QuickCut::EditorPage::BuildTabs()
{
	for (int i = 0; i < 3; i++)
	{
		tabButtons[i] = leftPanel->Add(std::make_unique<EditorCommandButton>(L"", EditorGlyph::None, EditorButtonStyle::Standard));
		tabButtons[i]->onClick = [this, i]() { OnTabButton(i); };
	}

	targetLabel = leftPanel->Add(std::make_unique<Label>(L"", TextStyle::Caption, TextLevel::Secondary));
	libraryRail = leftPanel->Add(std::make_unique<EditorMediaRail>());
	libraryRail->SetItems({ L"", L"", L"" });
	libraryRail->SetSelectedIndex(0, false);
	libraryRail->onSelectedIndexChanged = [this](int index)
	{
		if (activeTab == SubtitleTab)
		{
			subtitlePage = (SubtitlePage)index;
			UpdateTab();
			LayoutLeftPanel();
			return;
		}
		int* category = GetCategory();
		if (category == nullptr)
			return;
		*category = index;
		StopAudition();
		UpdateTabTiles();
		UpdateLookTarget(true);
	};

	libraryGrid = leftPanel->Add(std::make_unique<EditorLibraryGrid>());
	libraryGrid->onTileClick = [this](int id) { OnTileClicked(id); };
	libraryGrid->onTileAdd = [this](int id) { OnTileAdded(id); };
	libraryGrid->onTileDragged = [this](int id, Point point, bool isDropped) { DragLibraryTile(id, point, isDropped); };
	libraryGrid->onTileDragCanceled = [this]() { timeline->CancelTileDrop(); };

	libraryGrid->onFavoriteChanged = [this](int id, bool isFavorite) { ChangeFavorite(id, isFavorite); };
	libraryGrid->onTileMenu = [this](int id, Point point) { ShowTileMenu(id, point); };
	captionList = leftPanel->Add(std::make_unique<EditorPropertyList>());
	captionList->visible = false;
	ApplyTextStyle(subtitleLook, 2);

	lookSliders = leftPanel->Add(std::make_unique<EditorSliderList>());
	musicBox = leftPanel->Add(std::make_unique<CheckBox>());
	musicBox->visible = false;
	musicBox->onCheckStateChanged = [this]()
	{
		bool isOn = musicBox->IsChecked();
		SceneVisual visual = GetTargetVisual();
		if (visual.look != nullptr && visual.look->isOnMusic != isOn)
			ChangeLook(L"", [isOn](ClipLook& look) { look.isOnMusic = isOn; });
	};
	transcript = leftPanel->Add(std::make_unique<EditorTranscript>());
	transcript->visible = false;
	transcript->onSeek = [this](double seconds)
	{
		if (isPlaying)
			StopPlayback(false);
		timeline->SetPlayheadSeconds(seconds);
	};
	transcript->onRemoved = [this](const std::vector<std::pair<double, double>>& parts) { RemoveTimeParts(parts); };
	lookSliders->onValueChanged = [this](int row, float value) { OnLookSliderChanged(row, value); };
	lookSliders->onKeyToggled = [this](int row) { OnLookKeyToggled(row); };
	lookSliders->onKeyStep = [this](int row, int direction) { OnLookKeyStep(row, direction); };

	subtitleList = leftPanel->Add(std::make_unique<EditorSubtitleList>());
	subtitleList->onSelected = [this](int id)
	{
		const TimelineItem* item = timeline->GetScene().FindItem(id);
		if (item == nullptr)
			return;

		timeline->SetPlayheadSeconds((float)item->startSeconds + 0.01f);
		timeline->Select(id);
	};

	BuildTextPanel();
	BuildTransitionPanel();
	BuildTools();

	itemsLayer->onItemSelected = [this](int id) { timeline->Select(std::max(0, id)); };
	itemsLayer->onChangeStarted = [this]() { SaveUndoState(L"move " + std::to_wstring(timeline->GetSelectedId())); };
	itemsLayer->onItemChanged = [this](const TimelineItem& item) { ChangeItem(item); };

	timeline->onSelectionChanged = [this]() { OnSelectionChanged(); };
	timeline->onChangeStarted = [this]() { SaveUndoState(L""); };
	timeline->onOpened = [this]() { OpenCompound(); };
	timeline->onSceneChanged = [this](bool isDone)
	{
		if (isDone)
			OnSceneEdited(true);
		else
			OnTimelineDragChanged();
	};
	timeline->onClicked = [this](bool isSound)
	{
		if (isSound)
			clipPanel->ShowPage(ClipPage::Sound);
	};
	timeline->onTaskCanceled = [this]() { StopFileTask(); };
	timeline->onMenu = [this](Point point) { ShowTimelineMenu(point); };
	timeline->onCommand = [this](TimelineCommand command) { OnToolbarCommand(command); };
	timeline->isCommandEnabled = [this](TimelineCommand command) { return IsToolbarCommandEnabled(command); };
}

/* The chosen group of tiles, nullptr on the tabs without groups. */
int* QuickCut::EditorPage::GetCategory()
{
	switch (activeTab)
	{
		case SoundTab: return &soundCategory;
		case TextTab: return &textCategory;
		case StickerTab: return &stickerCategory;
		case EffectTab: return &effectCategory;
		case TransitionTab: return &transitionCategory;
		case FilterTab: return &filterCategory;
		default: return nullptr;
	}
}

std::vector<std::wstring> QuickCut::EditorPage::GetCategories() const
{
	std::vector<std::wstring> categories;
	auto add = [&categories](const std::vector<const wchar_t*>& names)
	{
		for (const wchar_t* name : names)
			categories.push_back(Tr(name));
	};
	switch (activeTab)
	{
		case SoundTab: return { Tr(L"Favorites"), Tr(L"Music"), Tr(L"Sound effects"), Tr(L"Imported") };
		case TextTab:
			categories = { Tr(L"Favorites"), Tr(L"All"), Tr(L"Basic") };
			for (const wchar_t* name : GetTrendTextCategories())
				categories.push_back(Tr(name));
			categories.push_back(Tr(L"My presets"));
			return categories;
		case StickerTab: return { Tr(L"Favorites"), Tr(L"All") };
		case EffectTab:
			categories.push_back(Tr(L"Favorites"));
			categories.push_back(Tr(L"Ready looks"));
			add(GetLookEffectCategories());
			break;

		case TransitionTab:
			categories.push_back(Tr(L"Favorites"));
			add(GetLookTransitionCategories());
			break;
		case FilterTab:
			categories.push_back(Tr(L"Favorites"));
			add(GetLookFilterCategories());
			break;
		default: break;
	}
	return categories;
}

/* The group a tile belongs to, 0 = it's shown in all of them. */
int QuickCut::EditorPage::GetTileCategory(int id) const
{
	switch (activeTab)
	{
		case TextTab:
			if (id >= presetTile && id < trendTextTile)
				return (int)GetTrendTextCategories().size() + 3; // My presets.
			if (id >= trendTextTile && id < trendTextTile + (int)GetTrendTexts().size())
				return 2 + GetTrendTextCategory(id - trendTextTile);
			return 2; // The twelve basic styles.
		case EffectTab: return id >= readyLookTile ? 0 : GetLookEffectCategory((LookEffect)id);
		case TransitionTab: return GetLookTransitionCategory((LookTransition)id);
		case FilterTab: return GetLookFilterCategory(id);
		default: return 0;
	}
}

/* Shows the controls the tab needs and fills them. */
void QuickCut::EditorPage::UpdateTab()
{
	if (isBuilt == false)
		return;

	int tab = activeTab;
	importButton->visible = tab == MediaTab;
	recordButton->visible = tab == MediaTab;
	viewButton->visible = tab == MediaTab;
	sortButton->visible = tab == MediaTab;
	filterButton->visible = tab == MediaTab;
	mediaList->visible = tab == MediaTab;
	searchBox->visible = tab == MediaTab || tab == SoundTab || tab == TextTab || tab == StickerTab || tab == EffectTab || tab == TransitionTab || tab == FilterTab;
	const wchar_t* searchLabel = tab == EffectTab ? L"Search effects" : tab == TransitionTab ? L"Search transitions" : tab == FilterTab ? L"Search filters" : L"Search";
	searchBox->accessibleName = Tr(searchLabel);
	searchBox->placeholder = Tr(searchLabel);
	searchBox->Invalidate();
	libraryRail->visible = tab == SubtitleTab || GetCategory() != nullptr;
	if (tab == SubtitleTab)
	{
		libraryRail->SetItems({ Tr(L"My subtitles"), Tr(L"Transcript"), Tr(L"Automatic"), Tr(L"Translate"), Tr(L"Styles") });
		libraryRail->SetSelectedIndex((int)subtitlePage, false);
		libraryRail->accessibleName = Tr(L"Subtitles");
	}
	else if (GetCategory() != nullptr)
	{
		libraryRail->SetItems(GetCategories());
		libraryRail->SetSelectedIndex(*GetCategory(), false);
		libraryRail->accessibleName = Tr(L"Categories");
	}
	const std::vector<std::wstring>& tabTitles = tabBar->GetTitles();
	libraryGrid->accessibleName = tab == SubtitleTab ? Tr(L"Styles") : tab >= 0 && tab < (int)tabTitles.size() ? tabTitles[(size_t)tab] : Tr(L"Library");
	lookSliders->accessibleName = tab == FilterTab ? Tr(L"Filters") : Tr(L"Settings");
	captionList->accessibleName = tab == SubtitleTab ? Tr(L"Subtitles") : Tr(L"Settings");
	captionList->visible = tab == SubtitleTab && (subtitlePage == SubtitlePage::Automatic || subtitlePage == SubtitlePage::Translation);
	libraryGrid->visible = tab != MediaTab && tab != CorrectionTab && (tab != SubtitleTab || subtitlePage == SubtitlePage::Styles);
	lookSliders->visible = IsLookTab(tab) && tab != EffectTab; // The applied effects are set up in the panel on the right.
	musicBox->visible = false;
	subtitleList->visible = tab == SubtitleTab && subtitlePage == SubtitlePage::List;
	transcript->visible = tab == SubtitleTab && subtitlePage == SubtitlePage::Transcript;
	targetLabel->visible = IsLookTab(tab);

	std::vector<std::wstring> buttons;
	if (tab == SoundTab)
		buttons = { Tr(L"Import") };
	else if (tab == TextTab)
		buttons = { Tr(L"Add a text") };
	else if (tab == StickerTab)
		buttons = { Tr(L"Your picture...") };
	else if (tab == SubtitleTab && subtitlePage == SubtitlePage::Transcript)
		buttons = { Tr(L"Cut out the marked part") };
	else if (tab == SubtitleTab)
		buttons = { Tr(L"Add"), Tr(L"Import SRT..."), Tr(L"Export SRT...") };
	else if (tab == CorrectionTab)
		buttons = { Tr(L"Apply to all"), Tr(L"Reset"), Tr(L"New layer") };
	else if (tab == TransitionTab)
		buttons = { Tr(L"Apply to all") };
	else if (IsLookTab(tab))
		buttons = { Tr(L"Apply to all"), Tr(L"New layer") };
	for (int i = 0; i < 3; i++)
	{
		tabButtons[i]->visible = i < (int)buttons.size();
		if (i < (int)buttons.size())
			tabButtons[i]->SetText(buttons[(size_t)i]);
	}

	libraryGrid->hasAddButton = tab == SoundTab || tab == TextTab || tab == StickerTab;
	libraryGrid->canDragTiles = tab == TransitionTab || tab == EffectTab || tab == FilterTab || tab == TextTab || tab == StickerTab || tab == SoundTab;
	libraryGrid->dragHint = tab == TransitionTab ? L"Drag it to a cut on the timeline." : tab == EffectTab || tab == FilterTab ? L"Drag it to a clip on the timeline." : L"Drag it to the timeline.";
	libraryGrid->minimumTileWidth = tab == StickerTab ? 72.0f : 104.0f;
	libraryGrid->pictureRatio = tab == StickerTab ? 1.0f : 9.0f / 16.0f;
	lookTargetClip = -2;
	UpdateTabTiles();
	UpdateCaptionRows();
	UpdateLookTarget(true);
	UpdateItemViews();
	leftPanel->Invalidate();
}

/* The rows below the heading of the panel, from this height on. */
void QuickCut::EditorPage::LayoutTab(float top)
{
	const float padding = 12.0f;
	const float gap = 8.0f;
	const float rowHeight = 28.0f;
	const float railWidth = activeTab == TransitionTab ? 136.0f : 118.0f;
	float width = leftPanel->bounds.width;
	float height = leftPanel->bounds.height;
	float y = top;
	bool hasCategories = GetCategory() != nullptr;
	float left = hasCategories ? padding + railWidth : padding; // Of everything beside the groups.

	if (IsLookTab(activeTab))
	{
		/* Buttons on the right, the name of the clip they are about takes the rest. */
		float x = width - padding;
		for (int i = 0; i < 3; i++)
		{
			if (tabButtons[i]->visible == false)
				continue;

			float buttonWidth = tabButtons[i]->GetPreferredWidth(10.0f);
			x -= buttonWidth;
			tabButtons[i]->SetBounds(x, y, buttonWidth, rowHeight);
			x -= gap;
		}
		targetLabel->SetBounds(padding, y, std::max(10.0f, x - padding), rowHeight);
		y += rowHeight + 4.0f;

		if (activeTab == CorrectionTab)
		{
			lookSliders->SetBounds(padding, y, std::max(20.0f, width - padding - 3.0f), std::max(20.0f, height - y - 6.0f));
			return;
		}

		searchBox->SetBounds(padding, y, std::max(40.0f, width - padding * 2.0f), rowHeight);
		y += rowHeight + 6.0f;

		libraryRail->SetBounds(padding - 4.0f, y, railWidth, std::max(20.0f, height - y - 6.0f));

		/* Every effect has a strength of its own in the panel on the right. */
		float rowCount = activeTab == EffectTab ? 0.0f : 1.0f;
		lookSliders->SetBounds(left, y, std::max(20.0f, width - left - 3.0f), EditorSliderList::rowHeight * rowCount);
		y += EditorSliderList::rowHeight * rowCount + (activeTab == EffectTab ? 0.0f : 2.0f);
		if (musicBox->visible)
		{
			musicBox->SetBounds(left + 2.0f, y, std::max(20.0f, width - left - 8.0f), 28.0f);
			y += 32.0f;
		}
	}
	else if (activeTab == SubtitleTab)
	{
		/* The buttons share the width when their texts don't fit beside each other. */
		float preferred[3] = {};
		float sum = gap * 2.0f;
		for (int i = 0; i < 3; i++)
		{
			preferred[i] = tabButtons[i]->GetPreferredWidth(10.0f);
			sum += preferred[i];
		}
		float room = width - padding * 2.0f;
		float x = padding;
		for (int i = 0; i < 3; i++)
		{
			float buttonWidth = sum <= room ? preferred[i] : std::floor((room - gap * 2.0f) * preferred[i] / (sum - gap * 2.0f));
			tabButtons[i]->SetBounds(x, y, buttonWidth, rowHeight);
			x += buttonWidth + gap;
		}
		y += rowHeight + 8.0f;
		libraryRail->SetBounds(padding - 4.0f, y, 108.0f, std::max(20.0f, height - y - 6.0f));
		left = padding + 100.0f + gap;
		subtitleList->SetBounds(left, y, std::max(20.0f, width - left - 3.0f), std::max(20.0f, height - y - 6.0f));
		transcript->SetBounds(left, y, std::max(20.0f, width - left - 3.0f), std::max(20.0f, height - y - 6.0f));
		captionList->SetBounds(left - 8.0f, y, std::max(20.0f, width - left + 5.0f), std::max(20.0f, height - y - 6.0f));
		libraryGrid->SetBounds(left - 6.0f, y, std::max(60.0f, width - left + 3.0f), std::max(20.0f, height - y - 6.0f));
		return;
	}
	else
	{
		float buttonWidth = tabButtons[0]->GetPreferredWidth();
		tabButtons[0]->SetBounds(padding, y, buttonWidth, rowHeight);
		searchBox->SetBounds(padding + buttonWidth + gap, y, std::max(40.0f, width - padding * 2.0f - buttonWidth - gap), rowHeight);
		y += rowHeight + 6.0f;
	}

	float gridX = left - 6.0f;
	if (activeTab == SoundTab || activeTab == TextTab || activeTab == StickerTab)
		libraryRail->SetBounds(padding - 4.0f, y, railWidth, std::max(20.0f, height - y - 6.0f));
	libraryGrid->SetBounds(gridX, y, std::max(60.0f, width - 3.0f - gridX), std::max(20.0f, height - y - 6.0f));
}




/* A picture to show looks on: the clip's own or a painted landscape. */
std::vector<BYTE> QuickCut::EditorPage::CreateSamplePixels(const std::shared_ptr<MediaAsset>& asset, int seed, int width, int height) const
{
	std::vector<BYTE> pixels((size_t)width * height * 4, 0);
	{
		Gdiplus::Bitmap canvas(width, height, width * 4, PixelFormat32bppRGB, pixels.data());
		Gdiplus::Graphics native(&canvas);
		Graphics graphics(&native);
		Rect area(0.0f, 0.0f, (float)width, (float)height);
		if (asset != nullptr && asset->thumbnail != nullptr)
		{
			/* The middle of the picture fills the tile. */
			float pictureWidth = (float)asset->thumbnail->GetWidth();
			float pictureHeight = (float)asset->thumbnail->GetHeight();
			float scale = std::max(width / pictureWidth, height / pictureHeight);
			graphics.DrawImage(asset->thumbnail.get(), Rect((width - pictureWidth * scale) * 0.5f - 1.0f, (height - pictureHeight * scale) * 0.5f - 1.0f, pictureWidth * scale + 2.0f, pictureHeight * scale + 2.0f));
		}
		else
			PaintMiniScene(graphics, area, seed, 0, 0.0f);
		native.Flush();
	}

	for (size_t i = 3; i < pixels.size(); i += 4)
		pixels[i] = 255;
	return pixels;
}

std::vector<const QuickCut::EditorMediaItem*> QuickCut::EditorPage::GetImportedSounds() const
{
	std::vector<const EditorMediaItem*> sounds;
	for (const EditorMediaItem& item : mediaList->GetItems())
	{
		if (item.asset != nullptr && item.asset->info.mediaType == MediaType::Audio)
			sounds.push_back(&item);
	}

	return sounds;
}

/* What the favorites of this tab are called in the settings, the number of the tile follows. */
std::wstring QuickCut::EditorPage::GetFavoriteKind() const
{
	switch (activeTab)
	{
		case SoundTab: return soundCategory != 3 ? L"sound" : L"";
		case TextTab: return L"text";
		case StickerTab: return L"sticker";
		case EffectTab: return L"effect";
		case FilterTab: return L"filter";
		case TransitionTab: return L"transition";
		default: return L"";
	}
}

std::vector<std::wstring> QuickCut::EditorPage::GetFavorites()
{
	std::vector<std::wstring> favorites;
	std::wstring name;
	for (wchar_t character : Settings::GetText(L"favorites") + L" ")
	{
		if (character != L' ')
			name += character;
		else if (name.empty() == false)
			favorites.push_back(std::move(name)), name.clear();
	}
	return favorites;
}

void QuickCut::EditorPage::ChangeFavorite(int id, bool isFavorite)
{
	std::wstring changed = GetFavoriteKind() + std::to_wstring(id);
	std::wstring text = isFavorite ? changed : L"";
	for (const std::wstring& name : GetFavorites())
	{
		if (name != changed)
			text += (text.empty() ? L"" : L" ") + name;
	}
	Settings::SetText(L"favorites", text);
	UpdateTabTiles();
	UpdateLookTarget(true);
}

void QuickCut::EditorPage::UpdateTabTiles()
{
	std::vector<LibraryTile> tiles;

	/* The favorites of this tab, by the numbers of the tiles. */
	std::vector<std::wstring> favorites = GetFavorites();
	std::wstring kind = GetFavoriteKind();
	libraryGrid->hasFavorites = kind.empty() == false;
	std::set<int> favoriteIds = GetFavoriteIds(favorites, kind);
	auto isFavorite = [&favoriteIds](int id) { return favoriteIds.find(id) != favoriteIds.end(); };

	/* Which group is open and what it means: favorites are -1, all is 0, the rest are the numbers of the looks. */
	const bool hasIntrinsicCategories = activeTab == TextTab || activeTab == EffectTab || activeTab == TransitionTab || activeTab == FilterTab;
	const bool hasFavoritesCategory = activeTab == SoundTab || activeTab == StickerTab || hasIntrinsicCategories;
	const bool isFavoritesSelected = hasFavoritesCategory && *GetCategory() == 0;
	int selectedCategory = 0;
	bool isReadyLooksSelected = false;
	if (activeTab == SoundTab)
		selectedCategory = soundCategory - 1;
	else if (activeTab == TextTab)
		selectedCategory = textCategory;
	else if (activeTab == StickerTab)
		selectedCategory = stickerCategory - 1;
	else if (activeTab == EffectTab)
	{
		isReadyLooksSelected = effectCategory == 1;
		selectedCategory = effectCategory >= 2 ? effectCategory - 2 : 0;
	}
	else if (activeTab == TransitionTab)
		selectedCategory = transitionCategory - 1;
	else if (activeTab == FilterTab)
		selectedCategory = filterCategory - 1;

	if (activeTab == SoundTab)
	{
		auto addSound = [&tiles](int id, const std::wstring& name, double seconds, const std::vector<float>& peaks, int seed)
		{
			LibraryTile tile;
			tile.id = id;
			tile.name = name;
			tile.badge = GetMediaDurationLabel(std::max(1.0, seconds));
			tile.paint = [peaks, seed](Graphics& graphics, const Rect& area, Color background)
			{
				Color base = Rendering::Compose(Theme::GetPalette().accentDefault.WithAlphaFactor(0.22f), background);
				graphics.FillRectangle(base, area);
				Color color = Rendering::Compose(Theme::GetPalette().accentTextPrimary, base);
				int count = std::max(8, (int)(area.width / 4.0f));
				for (int i = 0; i < count; i++)
				{
					float level = peaks.empty() ? 0.2f + 0.7f * std::fabs(std::sin(i * 0.53f + seed) * std::sin(i * 0.17f + seed * 2.1f)) : peaks[std::min(peaks.size() - 1, (size_t)i * peaks.size() / count)];
					float barHeight = std::max(2.0f, level * area.height * 0.6f);
					graphics.FillRoundedRectangle(color, Rect(area.x + 3.0f + i * (area.width - 6.0f) / count, area.y + (area.height - barHeight) * 0.5f, 2.0f, barHeight), 1.0f);
				}
			};
			tiles.push_back(tile);
		};

		if (soundCategory == 0)
		{
			for (int i = 0; i < (int)GetLibrarySounds().size(); i++)
			{
				if (isFavorite(i))
					addSound(i, Tr(GetLibrarySounds()[(size_t)i].name), GetLibrarySounds()[(size_t)i].seconds, {}, i);
			}
		}
		else if (selectedCategory != 2)
		{
			for (int i = 0; i < (int)GetLibrarySounds().size(); i++)
			{
				const LibrarySound& sound = GetLibrarySounds()[(size_t)i];
				if (sound.isMusic == (selectedCategory == 0))
					addSound(i, Tr(sound.name), sound.seconds, {}, i);
			}
		}
		else
		{
			std::vector<const EditorMediaItem*> sounds = GetImportedSounds();
			for (int i = 0; i < (int)sounds.size(); i++)
				addSound(1000 + i, sounds[(size_t)i]->name, sounds[(size_t)i]->asset->info.durationSeconds, sounds[(size_t)i]->asset->waveform, i);
		}
	}
	else if (activeTab == TextTab)
	{
		/* Every group is built, then the generic filter below keeps only the chosen category (or the favorites). */
		for (int i = 0; i < (int)GetTrendTexts().size(); i++)
		{
			int id = trendTextTile + i;
			if (isFavoritesSelected && isFavorite(id) == false)
				continue;
			LibraryTile tile;
			tile.id = id;
			TimelineItem sample;
			ApplyTrendText(sample, i);
			tile.name = sample.text;
			TimelineItem preview = sample;
			if (preview.text.size() > 17)
			{
				/* Long phrases are wrapped over two lines in the tile so they stay readable. */
				size_t middle = preview.text.size() / 2;
				size_t space = preview.text.rfind(L' ', middle);
				size_t next = preview.text.find(L' ', middle);
				if (space != std::wstring::npos && space > 5 && (next == std::wstring::npos || middle - space <= next - middle))
					preview.text.replace(space, 1, L"\n");
				else if (next != std::wstring::npos)
					preview.text.replace(next, 1, L"\n");
			}
			preview.size = preview.text.find(L'\n') != std::wstring::npos ? 0.27f : std::min(0.42f, 3.4f / std::max(1.0f, (float)preview.text.size()));
			preview.durationSeconds = 3.0;
			auto paint = [preview](Graphics& graphics, const Rect& area, double seconds)
			{
				graphics.FillLinearGradient(area, Color::FromArgb(255, 70, 58, 100), Color::FromArgb(255, 34, 30, 52), true);
				PaintTimelineItem(*graphics.Native(), preview, area, seconds);
			};
			tile.paint = [paint](Graphics& graphics, const Rect& area, Color) { paint(graphics, area, -1.0); };
			tile.animate = [paint](Graphics& graphics, const Rect& area, float seconds) { paint(graphics, area, std::fmod(seconds, 3.0f)); };
			tiles.push_back(tile);
		}
		for (int i = 0; i < (int)GetTextStyles().size(); i++)
		{
			if (isFavoritesSelected && isFavorite(i) == false)
				continue;
			LibraryTile tile;
			tile.id = i;
			tile.name = Tr(GetTextStyles()[(size_t)i].name);
			TimelineItem sample;
			sample.text = Tr(L"Text");
			ApplyTextStyle(sample, i);
			sample.size = 0.5f;
			tile.paint = [sample](Graphics& graphics, const Rect& area, Color)
			{
				graphics.FillLinearGradient(area, Color::FromArgb(255, 84, 92, 112), Color::FromArgb(255, 52, 57, 72), true);
				PaintTimelineItem(*graphics.Native(), sample, area);
			};
			tiles.push_back(tile);
		}
		if (isFavoritesSelected || selectedCategory == (int)GetTrendTextCategories().size() + 3)
		{
			std::vector<LibraryTile> presets;
			AddPresetTiles(presets, Tr(L"Text"), 0.5f);
			for (LibraryTile& tile : presets)
			{
				if (isFavoritesSelected == false || isFavorite(tile.id))
					tiles.push_back(std::move(tile));
			}
		}
	}
	else if (activeTab == SubtitleTab)
	{
		for (int i = 0; i < (int)GetSubtitleStyles().size(); i++)
		{
			LibraryTile tile;
			tile.id = i;
			tile.name = Tr(GetSubtitleStyles()[(size_t)i].name);
			TimelineItem sample;
			GetSubtitleStyles()[(size_t)i].apply(sample);
			sample.text = Tr(L"Subtitle");
			sample.size = 0.3f;
			sample.durationSeconds = 2.5;
			auto paint = [sample](Graphics& graphics, const Rect& area, double seconds)
			{
				graphics.FillLinearGradient(area, Color::FromArgb(255, 84, 92, 112), Color::FromArgb(255, 52, 57, 72), true);
				PaintTimelineItem(*graphics.Native(), sample, area, seconds);
			};
			tile.paint = [paint](Graphics& graphics, const Rect& area, Color) { paint(graphics, area, -1.0); };
			if (sample.textSettings.HasAnimation())
				tile.animate = [paint](Graphics& graphics, const Rect& area, float seconds) { paint(graphics, area, std::fmod(seconds, 2.5f)); };
			tiles.push_back(tile);
		}
		AddPresetTiles(tiles, Tr(L"Subtitle"), 0.3f);
	}
	else if (activeTab == StickerTab)
	{
		for (int i = 0; i < GetStickerCount(); i++)
		{
			if (isFavoritesSelected && isFavorite(i) == false)
				continue;
			LibraryTile tile;
			tile.id = i;
			tile.name = Tr(GetStickerName(i));
			tile.paint = [i](Graphics& graphics, const Rect& area, Color background)
			{
				/* White stickers need a darker background to be seen in the light theme. */
				graphics.FillRectangle(Rendering::Compose(Color::FromArgb(60, 90, 100, 125), background), area);
				float side = std::min(area.width, area.height) * 0.72f;
				PaintSticker(*graphics.Native(), i, Gdiplus::RectF(area.x + (area.width - side) * 0.5f, area.y + (area.height - side) * 0.5f, side, side), GetStickerColor(i), 1.0f);
			};
			tiles.push_back(tile);
		}
	}
	else if (activeTab == EffectTab || activeTab == FilterTab)
	{
		/* The pictures come from the cache, which is filled in the background. A tile that's painted before its
		   picture is ready asks for it then, so opening a tab never waits for hundreds of previews. */
		auto fallback = std::make_shared<std::shared_ptr<const std::vector<BYTE>>>();
		auto getFallback = [this, fallback]() -> std::shared_ptr<const std::vector<BYTE>>
		{
			if (*fallback == nullptr)
				*fallback = std::make_shared<const std::vector<BYTE>>(CreateSamplePixels(GetTargetVisual().asset, 1, previewWidth, previewHeight));
			return *fallback;
		};

		if (activeTab == EffectTab && (isReadyLooksSelected || isFavoritesSelected))
		{
			for (int i = 0; i < (int)GetReadyLooks().size(); i++)
			{
				int id = readyLookTile + i;
				if (isFavoritesSelected && isFavorite(id) == false)
					continue;
				LibraryTile tile;
				tile.id = id;
				tile.name = Tr(GetReadyLooks()[(size_t)i].name);
				tile.searchName = GetReadyLooks()[(size_t)i].name;
				const ClipLook look = GetReadyClipLook(i);
				const int animation = FindReadyAnimation(i);
				const float inSeconds = GetReadyLooks()[(size_t)i].inSeconds;
				tile.paint = [i, getFallback](Graphics& graphics, const Rect& area, Color)
				{
					LibraryPreviewCache& cache = GetLibraryPreviewCache();
					std::shared_ptr<const LookPreviewEntry> entry = cache.GetReadyLookPreview(i);
					if (entry != nullptr && entry->picture != nullptr)
					{
						graphics.DrawImage(entry->picture.get(), area);
						return;
					}
					std::shared_ptr<const std::vector<BYTE>> source = entry != nullptr && entry->source != nullptr ? entry->source : getFallback();
					if (source == nullptr)
						return;
					std::vector<BYTE> pixels = *source;
					ClipLook ready = GetReadyClipLook(i);
					ApplyLookToFrame(ready, 0.12, previewWidth, previewHeight, pixels);
					graphics.DrawImage(CreateMediaBitmap(previewWidth, previewHeight, pixels).get(), area);
				};
				tile.animate = [i, look, animation, inSeconds, getFallback](Graphics& graphics, const Rect& area, float seconds)
				{
					LibraryPreviewCache& cache = GetLibraryPreviewCache();
					std::shared_ptr<const LookPreviewEntry> entry = cache.GetReadyLookPreview(i);
					std::shared_ptr<const std::vector<BYTE>> source = entry != nullptr && entry->source != nullptr ? entry->source : getFallback();
					if (source == nullptr)
						return;
					std::vector<BYTE> pixels = *source;
					ApplyLookToFrame(look, seconds, previewWidth, previewHeight, pixels);
					std::shared_ptr<Gdiplus::Bitmap> bitmap = CreateMediaBitmap(previewWidth, previewHeight, pixels);
					float part = animation > 0 ? std::min(1.0f, std::fmod(seconds, 3.0f) / inSeconds) : 1.0f;
					PaintAnimationTile(graphics, area, bitmap, GetAnimationPart(ClipAnimationKind::In, animation, part));
				};
				tiles.push_back(tile);
			}
		}

		int count = activeTab == EffectTab && isReadyLooksSelected ? 0 : activeTab == EffectTab ? (int)LookEffect::Count : GetLookFilterCount();
		for (int i = 0; i < count; i++)
		{
			if (isFavoritesSelected)
			{
				if (isFavorite(i) == false)
					continue;
			}
			else if (selectedCategory > 0)
			{
				if (activeTab == EffectTab && GetLookEffectCategory((LookEffect)i) != selectedCategory)
					continue;
				if (activeTab == FilterTab && i != 0 && GetLookFilterCategory(i) != selectedCategory)
					continue;
			}
			LibraryTile tile;
			tile.id = i;
			const bool isEffect = activeTab == EffectTab;
			const wchar_t* originalName = isEffect ? GetLookEffectName((LookEffect)i) : GetLookFilterName(i);
			tile.name = Tr(originalName);
			tile.searchName = originalName;
			const wchar_t* photoName = isEffect ? GetEffectPhotoName((LookEffect)i) : GetFilterPhotoName(i);
			tile.paint = [i, isEffect, getFallback](Graphics& graphics, const Rect& area, Color)
			{
				LibraryPreviewCache& cache = GetLibraryPreviewCache();
				std::shared_ptr<const LookPreviewEntry> entry = isEffect ? cache.GetEffectPreview(i) : cache.GetFilterPreview(i);
				if (entry != nullptr && entry->picture != nullptr)
				{
					graphics.DrawImage(entry->picture.get(), area);
					return;
				}
				std::shared_ptr<const std::vector<BYTE>> source = entry != nullptr && entry->source != nullptr ? entry->source : getFallback();
				if (source == nullptr)
					return;
				std::vector<BYTE> pixels = *source;
				ClipLook look;
				if (isEffect)
					look.effects.push_back((LookEffect)i);
				else
					look.filterIndex = i;
				ApplyLookToPixels(look, previewWidth, previewHeight, pixels);
				graphics.DrawImage(CreateMediaBitmap(previewWidth, previewHeight, pixels).get(), area);
			};
			if (isEffect && IsMovingEffect((LookEffect)i))
			{
				tile.animate = [i, getFallback](Graphics& graphics, const Rect& area, float seconds)
				{
					LibraryPreviewCache& cache = GetLibraryPreviewCache();
					std::shared_ptr<const LookPreviewEntry> entry = cache.GetEffectPreview(i);
					std::shared_ptr<const std::vector<BYTE>> source = entry != nullptr && entry->source != nullptr ? entry->source : getFallback();
					if (source == nullptr)
						return;
					std::vector<BYTE> after = *source;
					ClipLook look;
					look.effects.push_back((LookEffect)i);
					ApplyLookToFrame(look, seconds, previewWidth, previewHeight, after);
					std::shared_ptr<Gdiplus::Bitmap> beforeBitmap = entry != nullptr && entry->source != nullptr ? cache.GetPhotoBitmap(GetEffectPhotoName((LookEffect)i)) : CreateMediaBitmap(previewWidth, previewHeight, *source);
					std::shared_ptr<Gdiplus::Bitmap> afterBitmap = CreateMediaBitmap(previewWidth, previewHeight, after);
					PaintBeforeAfterBitmaps(graphics, area, beforeBitmap.get(), afterBitmap.get());
				};
			}
			else
			{
				tile.hoverPaint = [i, isEffect, photoName, getFallback](Graphics& graphics, const Rect& area)
				{
					LibraryPreviewCache& cache = GetLibraryPreviewCache();
					std::shared_ptr<const LookPreviewEntry> entry = isEffect ? cache.GetEffectPreview(i) : cache.GetFilterPreview(i);
					std::shared_ptr<const std::vector<BYTE>> source = entry != nullptr && entry->source != nullptr ? entry->source : getFallback();
					if (source == nullptr)
						return;
					std::shared_ptr<Gdiplus::Bitmap> afterBitmap = entry != nullptr ? entry->picture : nullptr;
					if (afterBitmap == nullptr)
					{
						std::vector<BYTE> pixels = *source;
						ClipLook look;
						if (isEffect)
							look.effects.push_back((LookEffect)i);
						else
							look.filterIndex = i;
						ApplyLookToPixels(look, previewWidth, previewHeight, pixels);
						afterBitmap = CreateMediaBitmap(previewWidth, previewHeight, pixels);
					}
					std::shared_ptr<Gdiplus::Bitmap> beforeBitmap = entry != nullptr && entry->source != nullptr ? cache.GetPhotoBitmap(photoName != nullptr ? photoName : L"") : CreateMediaBitmap(previewWidth, previewHeight, *source);
					PaintBeforeAfterBitmaps(graphics, area, beforeBitmap.get(), afterBitmap.get());
				};
			}
			tiles.push_back(tile);
		}
	}
	else if (activeTab == TransitionTab)
	{
		const Scene& scene = timeline->GetScene();
		int target = scene.FindClip(GetTargetClip());
		auto getFallbackPair = [this, target](int index) -> std::shared_ptr<const PreviewPhotoPair>
		{
			const Scene& current = timeline->GetScene();
			std::vector<BYTE> to = CreateSamplePixels(target >= 0 && target < (int)current.clips.size() ? current.clips[(size_t)target].asset : nullptr, 3 + index * 3, previewWidth, previewHeight);
			std::vector<BYTE> from = CreateSamplePixels(target > 0 && target - 1 < (int)current.clips.size() ? current.clips[(size_t)target - 1].asset : nullptr, 6 + index * 3, previewWidth, previewHeight);
			return std::make_shared<const PreviewPhotoPair>(from, to);
		};
		for (int i = 0; i < (int)LookTransition::Count; i++)
		{
			if (isFavoritesSelected)
			{
				if (isFavorite(i) == false)
					continue;
			}
			else if (selectedCategory > 0 && i != 0 && GetLookTransitionCategory((LookTransition)i) != selectedCategory)
				continue;
			LibraryTile tile;
			tile.id = i;
			const wchar_t* originalName = GetLookTransitionName((LookTransition)i);
			tile.name = Tr(originalName);
			tile.searchName = originalName;
			tile.paint = [i, getFallbackPair](Graphics& graphics, const Rect& area, Color)
			{
				LibraryPreviewCache& cache = GetLibraryPreviewCache();
				std::shared_ptr<const LookPreviewEntry> entry = cache.GetTransitionPreview(i);
				if (entry != nullptr && entry->picture != nullptr)
				{
					graphics.DrawImage(entry->picture.get(), area);
					return;
				}
				std::shared_ptr<const PreviewPhotoPair> shared = cache.GetTransitionPair(i);
				if (shared == nullptr)
					shared = getFallbackPair(i);
				std::vector<BYTE> mixed = shared->second;
				if (i > 0)
					MixTransition((LookTransition)i, GetTransitionMoment((LookTransition)i), previewWidth, previewHeight, shared->first, shared->second, mixed);
				graphics.DrawImage(CreateMediaBitmap(previewWidth, previewHeight, mixed).get(), area);
			};

			/* A moment of the first picture, the transition, and a moment of the second one. */
			if (i > 0)
				tile.animate = [i, getFallbackPair](Graphics& graphics, const Rect& area, float seconds)
				{
					LibraryPreviewCache& cache = GetLibraryPreviewCache();
					std::shared_ptr<const PreviewPhotoPair> shared = cache.GetTransitionPair(i);
					if (shared == nullptr)
						shared = getFallbackPair(i);
					std::vector<BYTE> pixels;
					MixTransition((LookTransition)i, (std::fmod(seconds, 1.7f) - 0.2f) / 1.0f, previewWidth, previewHeight, shared->first, shared->second, pixels);
					graphics.DrawImage(CreateMediaBitmap(previewWidth, previewHeight, pixels).get(), area);
				};
			tiles.push_back(tile);
		}
	}

	/* Only the chosen group. "None" is always there, and so is everything without a group. */
	if (isFavoritesSelected)
		tiles.erase(std::remove_if(tiles.begin(), tiles.end(), [&isFavorite](const LibraryTile& tile)
		{
			return isFavorite(tile.id) == false;
		}), tiles.end());
	else if (hasIntrinsicCategories && selectedCategory > 0 && !(activeTab == TextTab && selectedCategory == 1))
		tiles.erase(std::remove_if(tiles.begin(), tiles.end(), [this, selectedCategory](const LibraryTile& tile)
		{
			bool isNone = tile.id == 0 && (activeTab == FilterTab || activeTab == TransitionTab);
			return isNone == false && GetTileCategory(tile.id) != selectedCategory;
		}), tiles.end());

	/* The favorites come first, but nothing comes before "none". */
	for (LibraryTile& tile : tiles)
		tile.isFavorite = libraryGrid->hasFavorites && isFavorite(tile.id);
	bool hasNone = (activeTab == FilterTab || activeTab == TransitionTab) && isFavoritesSelected == false;
	if (tiles.empty() == false)
		std::stable_partition(tiles.begin() + (hasNone ? 1 : 0), tiles.end(), [](const LibraryTile& tile) { return tile.isFavorite; });
	libraryGrid->SetTiles(std::move(tiles));
}




/* The clip the looks are for: the selected one or the one of the main track below the playhead. 0 when there's none. */
int QuickCut::EditorPage::GetTargetClip() const
{
	const Scene& scene = timeline->GetScene();
	const TimelineItem* item = timeline->GetSelectedItem();
	if (timeline->GetSelectedClip() != nullptr)
		return timeline->GetSelectedId();
	if (timeline->GetSelectedTransition() != nullptr)
		return timeline->GetSelectedTransition()->id;
	if (timeline->GetSelectedTransitionItem() != nullptr)
		return timeline->GetSelectedTransitionItem()->id;
	if (item != nullptr && (item->kind == TimelineItemKind::Clip || (item->kind == TimelineItemKind::Adjustment && activeTab != TransitionTab)))
		return item->id;

	int index = scene.FindClipAt(timeline->GetPlayheadSeconds());
	if (index < 0 && scene.clips.empty() == false && timeline->GetPlayheadSeconds() >= scene.GetClipsEnd() - 0.05)
		index = (int)scene.clips.size() - 1;
	return index >= 0 ? scene.clips[(size_t)index].id : 0;
}

QuickCut::SceneVisual QuickCut::EditorPage::GetTargetVisual() const
{
	SceneVisual visual;
	int target = GetTargetClip();
	const TimelineItem* item = timeline->GetScene().FindItem(target);
	if (item != nullptr && item->kind == TimelineItemKind::Adjustment)
		visual = { item->id, nullptr, &item->look, &item->settings, item->startSeconds, item->durationSeconds, 0.0, item->durationSeconds };
	else
		timeline->GetScene().GetVisual(target, visual);
	return visual;
}

/* Shows the look of the target clip in the open tab. */
void QuickCut::EditorPage::UpdateLookTarget(bool isForced)
{
	if (isBuilt == false || IsLookTab(activeTab) == false)
		return;

	SceneVisual visual = GetTargetVisual();
	int target = visual.look != nullptr ? visual.id : 0;
	bool isMoving = target != 0 && (activeTab == EffectTab ? visual.look->effectKeys.IsEmpty() == false : activeTab == CorrectionTab && visual.settings->keyframes.IsEmpty() == false);
	if (target == lookTargetClip && isForced == false && isMoving == false)
		return;

	bool isOtherClip = target != lookTargetClip;
	bool isFirstTime = lookTargetClip == -2;
	lookTargetClip = target;
	if (isOtherClip && isFirstTime == false && activeTab != CorrectionTab)
		UpdateTabTiles();

	ClipLook look = target != 0 ? *visual.look : ClipLook();
	targetLabel->text = target != 0 ? (visual.asset != nullptr ? visual.asset->info.fileName : Tr(L"Adjustment layer")) : Tr(L"There's no clip at the playhead");
	targetLabel->Invalidate();

	std::vector<SliderRow> rows;
	if (activeTab == FilterTab)
		rows.push_back({ Tr(L"Strength"), 0.0f, 100.0f, look.filterStrength * 100.0f, 100.0f, FormatPercent });
	else if (activeTab == EffectTab)
	{
		/* The applied effects and their settings are in the panel on the right, on the tab "Effects". */
	}
	else if (activeTab == TransitionTab)
		rows.push_back({ Tr(L"Duration"), 0.1f, 5.0f, look.transitionSeconds, 0.6f, [](float value) { wchar_t text[16] = {}; swprintf(text, 16, Tr(L"%.1f s").c_str(), value); return std::wstring(text); } });
	else
	{
		ClipSettings settings = target != 0 ? *visual.settings : ClipSettings();
		double local = GetLocalSeconds(visual.startSeconds, visual.durationSeconds);
		for (int i = 0; i < correctionCount; i++)
		{
			const ClipPropertyInfo& info = GetClipPropertyInfo(GetCorrection(i));
			SliderRow row = { Tr(info.name), info.minimum, info.maximum, settings.Get(GetCorrection(i), local), info.defaultValue, FormatSigned };
			int property = (int)GetCorrection(i);
			row.keyState = settings.keyframes.HasTrack(property) == false ? 0 : settings.keyframes.HasKeyframe(property, local) ? 2 : 1;
			row.hasPreviousKey = settings.keyframes.FindNeighbor({ property }, local, -1) >= 0.0;
			row.hasNextKey = settings.keyframes.FindNeighbor({ property }, local, 1) >= 0.0;
			rows.push_back(row);
		}
	}
	bool isOtherHeight = false;
	musicBox->visible = false;
	shownEffectRows = 0;
	lookSliders->SetRows(rows);
	if (isOtherHeight)
		LayoutLeftPanel();
	lookSliders->SetEnabled(target != 0);

	int tab = activeTab;
	libraryGrid->SetChecked([&look, tab, target](int id)
	{
		if (target == 0)
			return false;
		if (tab == EffectTab)
			return id >= readyLookTile ? FindReadyLook(look) == id - readyLookTile : look.HasEffect((LookEffect)id);
		return tab == FilterTab ? look.filterIndex == id : (int)look.transition == id;
	});
	for (EditorCommandButton* button : tabButtons)
		button->SetEnabled(target != 0);
}

/* Changes the look of the target clip and shows the result. The same change right after itself is undone together with it. */
void QuickCut::EditorPage::ChangeLook(const std::wstring& change, const std::function<void(ClipLook&)>& apply, bool isForAllClips)
{
	int target = GetTargetClip();
	if (target == 0)
		return;

	SaveUndoState(change);
	bool isForSelection = timeline->IsSelected(target) && activeTab != TransitionTab;
	timeline->ChangeScene([&](Scene& scene)
	{
		for (EditorTimelineClip& clip : scene.clips)
		{
			if (clip.id == target || isForAllClips || (isForSelection && timeline->IsSelected(clip.id)))
				apply(clip.look);
		}
		for (TimelineItem& item : scene.items)
		{
			if (item.id == target || ((isForAllClips || (isForSelection && timeline->IsSelected(item.id))) && item.kind == TimelineItemKind::Clip))
				apply(item.look);
		}
	});
	OnSceneEdited(true);
}

/* A second click on the same look takes it off again. */
void QuickCut::EditorPage::ChooseReadyLook(int index, bool isForAllClips)
{
	SceneVisual visual = GetTargetVisual();
	if (visual.look == nullptr)
		return;

	int target = GetTargetClip();
	bool isRemoved = isForAllClips == false && FindReadyLook(*visual.look) == index;
	bool isForSelection = timeline->IsSelected(target);
	auto change = [index, isRemoved](ClipLook& look, ClipSettings& settings)
	{
		if (isRemoved)
			RemoveReadyLook(look, settings);
		else
			ApplyReadyLook(index, look, settings);
	};

	SaveUndoState(L"");
	timeline->ChangeScene([&](Scene& scene)
	{
		for (EditorTimelineClip& clip : scene.clips)
		{
			if (clip.id == target || isForAllClips || (isForSelection && timeline->IsSelected(clip.id)))
				change(clip.look, clip.settings);
		}
		for (TimelineItem& item : scene.items)
		{
			if (item.id == target || ((isForAllClips || (isForSelection && timeline->IsSelected(item.id))) && item.kind == TimelineItemKind::Clip))
				change(item.look, item.settings);
		}
	});
	OnSceneEdited(true);
}

void QuickCut::EditorPage::OnLookSliderChanged(int row, float value)
{
	int tab = activeTab;
	if (tab == CorrectionTab)
	{
		SceneVisual visual = GetTargetVisual();
		double local = GetLocalSeconds(visual.startSeconds, visual.durationSeconds);
		ChangeColors(L"correction " + std::to_wstring(row), [row, value, local](ClipSettings& settings) { settings.Set(GetCorrection(row), local, std::round(value)); });
		return;
	}

	SceneVisual visual = GetTargetVisual();
	double local = GetLocalSeconds(visual.startSeconds, visual.durationSeconds);
	ChangeLook(L"look " + std::to_wstring(tab) + L" " + std::to_wstring(row), [tab, row, value, local](ClipLook& look)
	{
		if (tab == FilterTab)
			look.filterStrength = value / 100.0f;
		else if (tab == EffectTab && row < (int)look.effects.size())
			look.SetStrength(look.effects[(size_t)row], local, value / 100.0f);
		else
			look.transitionSeconds = std::round(value * 10.0f) / 10.0f;
	});
}

/* The diamond beside the strength of an effect or a color. */
void QuickCut::EditorPage::OnLookKeyToggled(int row)
{
	SceneVisual visual = GetTargetVisual();
	if (visual.look == nullptr)
		return;

	double local = GetLocalSeconds(visual.startSeconds, visual.durationSeconds);
	if (activeTab == CorrectionTab)
	{
		ChangeColors(L"", [row, local](ClipSettings& settings) { settings.ToggleKeyframe(GetCorrection(row), local); });
		return;
	}
	if (row >= (int)visual.look->effects.size())
		return;

	LookEffect effect = visual.look->effects[(size_t)row];
	ChangeLook(L"", [effect, local](ClipLook& look)
	{
		float strength = look.GetStrength(effect, local);
		if (look.effectKeys.HasKeyframe((int)effect, local))
			look.effectKeys.Remove((int)effect, local);
		else
			look.effectKeys.Set((int)effect, local, strength);
		if (look.effectKeys.HasTrack((int)effect) == false)
			look.effectStrengths[(size_t)effect] = strength;
	});
}

void QuickCut::EditorPage::OnLookKeyStep(int row, int direction)
{
	SceneVisual visual = GetTargetVisual();
	if (visual.look == nullptr || (activeTab == EffectTab && row >= (int)visual.look->effects.size()))
		return;

	double local = GetLocalSeconds(visual.startSeconds, visual.durationSeconds);
	double found = activeTab == EffectTab ? visual.look->effectKeys.FindNeighbor({ (int)visual.look->effects[(size_t)row] }, local, direction) : visual.settings->keyframes.FindNeighbor({ (int)GetCorrection(row) }, local, direction);
	if (found >= 0.0)
		timeline->SetPlayheadSeconds(visual.startSeconds + found);
}

void QuickCut::EditorPage::OnTabButton(int index)
{
	switch (activeTab)
	{
		case SoundTab:
		{
			int count = ImportMediaFiles(ChooseMediaFiles(window != nullptr ? window->GetHandle() : nullptr, 1, true));
			if (count <= 0)
				return;

			libraryRail->SetSelectedIndex(3, false);
			soundCategory = 3;
			UpdateTabTiles();
			return;
		}

		case TextTab:
			AddText(0);
			return;

		case StickerTab:
			AddPictureSticker();
			return;

		case SubtitleTab:
			if (subtitlePage == SubtitlePage::Transcript)
				transcript->RemoveSelection();
			else if (index == 0)
				AddSubtitle();
			else if (index == 1)
				ImportSubtitles();
			else
				ExportSubtitles();
			return;

		default:
			break;
	}

	if (index == (activeTab == CorrectionTab ? 2 : 1))
	{
		AddAdjustment();
		return;
	}

	SceneVisual visual = GetTargetVisual();
	if (visual.look == nullptr)
		return;

	if (activeTab == CorrectionTab)
	{
		ClipSettings settings = *visual.settings;
		ChangeColors(L"", [index, settings](ClipSettings& changed)
		{
			if (index == 0)
				changed.CopyColors(settings);
			for (int i = 0; index == 1 && i < correctionCount; i++)
				changed.Reset(GetCorrection(i));
		}, index == 0);
		return;
	}

	if (activeTab == EffectTab && effectCategory == 1 && FindReadyLook(*visual.look) >= 0)
	{
		ChooseReadyLook(FindReadyLook(*visual.look), true);
		return;
	}

	int tab = activeTab;
	ClipLook source = *visual.look;
	ChangeLook(L"", [tab, source](ClipLook& look)
	{
		if (tab == FilterTab)
		{
			look.filterIndex = source.filterIndex;
			look.filterStrength = source.filterStrength;
		}
		else if (tab == EffectTab)
		{
			look.effects = source.effects;
			look.effectStrengths = source.effectStrengths;
			look.effectKeys = source.effectKeys;
		}
		else
		{
			look.transition = source.transition;
			look.transitionSeconds = source.transitionSeconds;
		}
	}, true);
}

void QuickCut::EditorPage::OnTileClicked(int id)
{
	switch (activeTab)
	{
		case SoundTab:
		{
			/* A click plays the sound, another one stops it. */
			bool wasPlaying = libraryGrid->activeId == id;
			StopAudition();
			if (wasPlaying)
				return;

			if (isPlaying)
				StopPlayback(true);
			std::vector<const EditorMediaItem*> sounds = GetImportedSounds();
			std::shared_ptr<MediaAsset> asset = id < 1000 ? GetLibrarySoundAsset(id) : id - 1000 < (int)sounds.size() ? sounds[(size_t)(id - 1000)]->asset : nullptr;
			if (asset != nullptr && auditionStream.Start(asset->info.path, asset->info, 0.0))
				libraryGrid->activeId = id;
			libraryGrid->Invalidate();
			return;
		}

		case TextTab:
		case StickerTab:
		{
			/* A double click is one wish, not two. */
			ULONGLONG now = GetTickCount64();
			if (id != lastAddedTile || now - lastAddTime > GetDoubleClickTime())
				OnTileAdded(id);
			lastAddedTile = id;
			lastAddTime = now;
			return;
		}

		case SubtitleTab:
			ChooseSubtitleStyle(id);
			return;

		case EffectTab:
			if (id >= readyLookTile)
			{
				ChooseReadyLook(id - readyLookTile, false);
				if (GetTargetVisual().look != nullptr)
					clipPanel->ShowPage(ClipPage::Effects);
				return;
			}
			ChangeLook(L"", [id](ClipLook& look) { look.ToggleEffect((LookEffect)id); });
			if (GetTargetVisual().look != nullptr)
				clipPanel->ShowPage(ClipPage::Effects);
			return;

		case FilterTab:
			ChangeLook(L"", [id](ClipLook& look) { look.filterIndex = id; });
			return;

		case TransitionTab:
		{
			ChangeLook(L"", [id](ClipLook& look) { look.transition = (LookTransition)id; });

			/* The player shows the cut, the middle of the transition. */
			SceneVisual visual = GetTargetVisual();
			if (visual.look != nullptr && id > 0 && isPlaying == false)
				timeline->SetPlayheadSeconds(visual.startSeconds);
			if (visual.look != nullptr && id > 0)
				timeline->SelectTransition(visual.id);
			else if (timeline->GetSelectedClip() == nullptr)
				timeline->Select(0);
			return;
		}

		default:
			return;
	}
}

void QuickCut::EditorPage::OnTileAdded(int id)
{
	if (activeTab == TextTab && id >= presetTile && id < trendTextTile)
	{
		std::vector<std::wstring> presets = ProjectFile::GetTextPresets();
		if (id - presetTile < (int)presets.size())
			AddText(0, presets[(size_t)(id - presetTile)]);
		return;
	}
	if (activeTab == SubtitleTab)
	{
		ChooseSubtitleStyle(id);
		return;
	}

	if (activeTab == TextTab)
		AddText(id);
	else if (activeTab == StickerTab)
		AddSticker(id);
	else if (activeTab == SoundTab)
	{
		StopAudition();
		std::vector<const EditorMediaItem*> sounds = GetImportedSounds();
		if (id < 1000)
			AddSound(Tr(GetLibrarySounds()[(size_t)id].name), GetLibrarySoundAsset(id));
		else if (id - 1000 < (int)sounds.size())
			AddSound(sounds[(size_t)(id - 1000)]->name, sounds[(size_t)(id - 1000)]->asset);
	}
}

void QuickCut::EditorPage::StopAudition()
{
	auditionStream.Stop();
	if (libraryGrid == nullptr || libraryGrid->activeId < 0)
		return;

	libraryGrid->activeId = -1;
	libraryGrid->Invalidate();
}

/* A tile pulled out of the library goes to the timeline: each tab has its own idea of where it lands. */
void QuickCut::EditorPage::DragLibraryTile(int tileId, Point point, bool isDropped)
{
	switch (activeTab)
	{
		case TransitionTab: DragTransitionTile(tileId, point, isDropped); return;
		case EffectTab: DragEffectTile(tileId, point, isDropped); return;
		case FilterTab: DragFilterTile(tileId, point, isDropped); return;
		case TextTab:
		case StickerTab: DragItemTile(tileId, point, isDropped); return;
		case SoundTab: DragSoundTile(tileId, point, isDropped); return;
		default: break;
	}
	if (isDropped)
		timeline->CancelTileDrop();
}

/* An effect or a ready look dropped on a clip is put on that clip. */
void QuickCut::EditorPage::DragEffectTile(int tileId, Point point, bool isDropped)
{
	bool isReady = tileId >= readyLookTile;
	int readyIndex = tileId - readyLookTile;
	std::wstring name = isReady
		? (readyIndex >= 0 && readyIndex < (int)GetReadyLooks().size() ? Tr(GetReadyLooks()[(size_t)readyIndex].name) : std::wstring())
		: Tr(GetLookEffectName((LookEffect)tileId));
	bool isOver = timeline->ShowEffectDrop(timeline->WindowToLocal(point), name);
	if (isDropped == false)
		return;

	int target = timeline->TakeEffectDropTarget();
	if (isOver == false || target == 0)
		return;

	if (isPlaying)
		StopPlayback(false);
	StopSourceAnimation();
	LeaveSourcePreview();
	SaveUndoState(L"");
	bool isApplied = false;
	timeline->ChangeScene([&](Scene& scene)
	{
		auto apply = [&](ClipLook& look, ClipSettings& settings)
		{
			if (isReady)
			{
				if (readyIndex >= 0 && readyIndex < (int)GetReadyLooks().size())
					ApplyReadyLook(readyIndex, look, settings);
			}
			else if (look.HasEffect((LookEffect)tileId) == false)
				look.ToggleEffect((LookEffect)tileId);
			isApplied = true;
		};

		int index = scene.FindClip(target);
		if (index >= 0)
			apply(scene.clips[(size_t)index].look, scene.clips[(size_t)index].settings);
		else if (TimelineItem* item = scene.FindItem(target); item != nullptr && (item->kind == TimelineItemKind::Clip || item->kind == TimelineItemKind::Adjustment))
			apply(item->look, item->settings);
	});
	if (isApplied == false)
		return;

	timeline->Select(target);
	OnSceneEdited(true);
	clipPanel->ShowPage(ClipPage::Effects);
}

/* A filter dropped on a clip replaces the filter of that clip. */
void QuickCut::EditorPage::DragFilterTile(int tileId, Point point, bool isDropped)
{
	int filter = tileId;
	bool isValid = filter >= 0 && filter < GetLookFilterCount();
	std::wstring name = isValid ? Tr(GetLookFilterName(filter)) : std::wstring();
	bool isOver = timeline->ShowEffectDrop(timeline->WindowToLocal(point), name);
	if (isDropped == false)
		return;

	int target = timeline->TakeEffectDropTarget();
	if (isOver == false || target == 0 || isValid == false)
		return;

	if (isPlaying)
		StopPlayback(false);
	StopSourceAnimation();
	LeaveSourcePreview();
	SaveUndoState(L"");
	bool isApplied = false;
	timeline->ChangeScene([&](Scene& scene)
	{
		auto apply = [&](ClipLook& look)
		{
			look.filterIndex = filter;
			isApplied = true;
		};

		int index = scene.FindClip(target);
		if (index >= 0)
			apply(scene.clips[(size_t)index].look);
		else if (TimelineItem* item = scene.FindItem(target); item != nullptr && (item->kind == TimelineItemKind::Clip || item->kind == TimelineItemKind::Adjustment))
			apply(item->look);
	});
	if (isApplied == false)
		return;

	timeline->Select(target);
	OnSceneEdited(true);
}

/* A text or a sticker dropped on the timeline starts where it was let go, in front of the picture. */
void QuickCut::EditorPage::DragItemTile(int tileId, Point point, bool isDropped)
{
	bool isText = activeTab == TextTab;
	TimelineItem item;
	std::wstring label;
	if (isText)
	{
		item.kind = TimelineItemKind::Text;
		item.text = Tr(L"Your text");
		if (tileId >= trendTextTile)
		{
			ApplyTrendText(item, tileId - trendTextTile);
			label = item.text;
		}
		else if (tileId >= presetTile)
		{
			std::vector<std::wstring> presets = ProjectFile::GetTextPresets();
			int index = tileId - presetTile;
			std::wstring preset = index >= 0 && index < (int)presets.size() ? presets[(size_t)index] : L"";
			if (preset.empty() || ProjectFile::LoadTextPreset(preset, item) == false)
				ApplyTextStyle(item, 0);
			label = preset.empty() ? Tr(L"Your text") : preset;
		}
		else
		{
			ApplyTextStyle(item, tileId);
			label = Tr(GetTextStyles()[(size_t)std::max(0, std::min((int)GetTextStyles().size() - 1, tileId))].name);
		}
	}
	else
	{
		item.kind = TimelineItemKind::Sticker;
		item.stickerIndex = tileId;
		item.text = Tr(GetStickerName(tileId));
		item.color = GetStickerColor(tileId);
		item.size = 0.3f;
		label = item.text;
	}

	bool isOver = timeline->ShowItemDrop(timeline->WindowToLocal(point), item.kind, label, item.durationSeconds);
	if (isDropped == false)
		return;
	if (isOver == false)
	{
		timeline->CancelMediaDrop();
		return;
	}

	if (isPlaying)
		StopPlayback(false);
	StopSourceAnimation();
	LeaveSourcePreview();
	int newId = nextId++;
	if (timeline->DropItem(item, newId) == false)
		return;

	const TimelineItem* added = timeline->GetScene().FindItem(newId);
	if (added != nullptr)
	{
		double playhead = timeline->GetPlayheadSeconds();
		if (playhead < added->startSeconds || playhead >= added->GetEndSeconds() - 0.01)
			timeline->SetPlayheadSeconds(added->startSeconds);
	}
	if (isText && itemPanel != nullptr)
		itemPanel->FocusText();
}

/* A sound dropped on the timeline starts where it was let go, on a sound lane. */
void QuickCut::EditorPage::DragSoundTile(int tileId, Point point, bool isDropped)
{
	std::vector<const EditorMediaItem*> sounds = GetImportedSounds();
	std::wstring name;
	std::shared_ptr<MediaAsset> asset;
	if (tileId < 1000)
	{
		if (tileId >= 0 && tileId < (int)GetLibrarySounds().size())
		{
			name = Tr(GetLibrarySounds()[(size_t)tileId].name);
			asset = GetLibrarySoundAsset(tileId);
		}
	}
	else if (tileId - 1000 >= 0 && tileId - 1000 < (int)sounds.size())
	{
		name = sounds[(size_t)(tileId - 1000)]->name;
		asset = sounds[(size_t)(tileId - 1000)]->asset;
	}
	if (asset == nullptr)
	{
		if (isDropped)
			timeline->CancelMediaDrop();
		return;
	}

	TimelineItem item;
	item.kind = TimelineItemKind::Sound;
	item.text = name;
	item.asset = asset;
	item.durationSeconds = std::max(0.1, asset->info.durationSeconds);
	bool isOver = timeline->ShowItemDrop(timeline->WindowToLocal(point), item.kind, name, item.durationSeconds);
	if (isDropped == false)
		return;
	if (isOver == false)
	{
		timeline->CancelMediaDrop();
		return;
	}

	StopAudition();
	if (isPlaying)
		StopPlayback(false);
	StopSourceAnimation();
	LeaveSourcePreview();
	timeline->DropItem(item, nextId++);
}
