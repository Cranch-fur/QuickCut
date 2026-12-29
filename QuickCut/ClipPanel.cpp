#include "ClipPanel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <list>
#include <unordered_map>

#include "ClipRenderer.h"
#include "Controls/Menus.h"
#include "Core/Window.h"
#include "Editor.h"
#include "Settings.h"






namespace QuickCut
{
	static ClipProperty Next(ClipProperty property, int offset)
	{
		return (ClipProperty)((int)property + offset);
	}

	static std::vector<ClipProperty> GetRange(ClipProperty first, ClipProperty last)
	{
		std::vector<ClipProperty> properties;
		for (int i = (int)first; i <= (int)last; i++)
			properties.push_back((ClipProperty)i);
		return properties;
	}

	template<typename T>
	static std::vector<std::wstring> GetNames(const wchar_t* (*getName)(T))
	{
		std::vector<std::wstring> names;
		for (int i = 0; i < (int)T::Count; i++)
			names.push_back(Tr(getName((T)i)));
		return names;
	}

	static const std::vector<Color>& GetHueColors()
	{
		static const std::vector<Color> colors =
		{
			Color::FromArgb(255, 235, 64, 64), Color::FromArgb(255, 240, 146, 56), Color::FromArgb(255, 238, 222, 48), Color::FromArgb(255, 66, 214, 74),
			Color::FromArgb(255, 60, 220, 220), Color::FromArgb(255, 66, 134, 240), Color::FromArgb(255, 150, 72, 235), Color::FromArgb(255, 235, 66, 200),
		};

		return colors;
	}

	/* The favorites of the animations are kept in the settings under the kind "anim". */
	static std::vector<std::wstring> GetFavoriteNames()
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

	static std::set<int> GetAnimationFavorites()
	{
		return GetFavoriteIds(GetFavoriteNames(), L"anim");
	}

	static void SetAnimationFavorite(int id, bool isFavorite)
	{
		std::wstring changed = L"anim" + std::to_wstring(id);
		std::wstring text = isFavorite ? changed : L"";
		for (const std::wstring& name : GetFavoriteNames())
		{
			if (name != changed)
				text += (text.empty() ? L"" : L" ") + name;
		}
		Settings::SetText(L"favorites", text);
	}

	void PaintAnimationTile(Graphics& graphics, const Rect& area, const std::shared_ptr<Gdiplus::Bitmap>& picture, const AnimationState& state)
	{
		Gdiplus::Graphics& native = *graphics.Native();
		graphics.FillRectangle(Color::FromArgb(255, 16, 17, 20), area);
		Gdiplus::GraphicsState saved = native.Save();
		/* The tiles are tiny and there are dozens of them on screen; the high quality filter of the page
		   makes each rotated and scaled preview several times slower without a visible gain here. */
		Gdiplus::InterpolationMode previousMode = native.GetInterpolationMode();
		native.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
		native.SetClip(Gdiplus::RectF(area.x, area.y, area.width, area.height), Gdiplus::CombineModeIntersect);
		native.TranslateTransform(area.x + area.width * (0.5f + state.x), area.y + area.height * (0.5f + state.y));
		native.RotateTransform(state.rotation);
		native.ScaleTransform(std::fabs(state.scaleX) < 0.02f ? 0.02f : state.scaleX, std::fabs(state.scaleY) < 0.02f ? 0.02f : state.scaleY);

		Gdiplus::RectF target(-area.width * 0.5f, -area.height * 0.5f, area.width, area.height);
		if (state.wipe < 0.999f)
		{
			float part = state.wipe;
			Gdiplus::GraphicsPath shape;
			if (state.wipeShape == 0)
				shape.AddRectangle(Gdiplus::RectF(target.X, target.Y, target.Width * part, target.Height));
			else if (state.wipeShape == 1)
				shape.AddRectangle(Gdiplus::RectF(target.X, target.Y, target.Width, target.Height * part));
			else if (state.wipeShape == 2)
				shape.AddEllipse(-area.width * 0.72f * part, -area.width * 0.72f * part, area.width * 1.44f * part, area.width * 1.44f * part);
			else if (state.wipeShape == 3)
			{
				for (int i = 0; i < 8; i++)
					shape.AddRectangle(Gdiplus::RectF(target.X, target.Y + target.Height * i / 8.0f, target.Width, target.Height * part / 8.0f));
			}
			else
				shape.AddRectangle(Gdiplus::RectF(-area.width * 0.5f * part, target.Y, area.width * part, target.Height));
			native.SetClip(&shape, Gdiplus::CombineModeIntersect);
		}

		auto draw = [&](float offset, float opacity)
		{
			bool isPlain = opacity >= 0.999f && state.flash <= 0.001f;
			Gdiplus::ImageAttributes attributes;
			if (isPlain == false)
			{
				Gdiplus::ColorMatrix matrix = { { { 1, 0, 0, 0, 0 }, { 0, 1, 0, 0, 0 }, { 0, 0, 1, 0, 0 }, { 0, 0, 0, opacity, 0 }, { state.flash, state.flash, state.flash, 0, 1 } } };
				attributes.SetColorMatrix(&matrix);
			}
			Gdiplus::RectF moved = target;
			moved.X += offset * area.width;
			if (picture == nullptr)
			{
				Gdiplus::SolidBrush brush(Gdiplus::Color((BYTE)(opacity * 255.0f), 96, 120, 170));
				native.FillRectangle(&brush, moved);
				return;
			}

			/* The picture fills the tile without changing its proportions: the longer side is cut off evenly. */
			float width = (float)picture->GetWidth();
			float height = (float)picture->GetHeight();
			float areaRatio = area.width / std::max(1.0f, area.height);
			float sourceWidth = width;
			float sourceHeight = height;
			if (width / std::max(1.0f, height) > areaRatio)
				sourceWidth = height * areaRatio;
			else
				sourceHeight = width / areaRatio;
			native.DrawImage(picture.get(), moved, (width - sourceWidth) * 0.5f, (height - sourceHeight) * 0.5f, sourceWidth, sourceHeight, Gdiplus::UnitPixel, isPlain ? nullptr : &attributes);
		};
		draw(0.0f, state.opacity);
		float spread = state.colorShift * 2.0f + state.tear + state.blur * 1.5f;
		if (spread > 0.004f)
		{
			draw(spread, state.opacity * 0.4f);
			draw(-spread, state.opacity * 0.4f);
		}
		native.Restore(saved);
		native.SetInterpolationMode(previousMode);
	}

	/* Still animation tiles are the same picture every time; keeping the painted thumbnails makes scrolling fast. */
	namespace
	{
		struct AnimationStillKey
		{
			int kind = 0;
			int index = 0;
			const Gdiplus::Bitmap* picture = nullptr;
			int width = 0;
			int height = 0;

			bool operator==(const AnimationStillKey& other) const
			{
				return kind == other.kind && index == other.index && picture == other.picture && width == other.width && height == other.height;
			}
		};

		struct AnimationStillKeyHash
		{
			size_t operator()(const AnimationStillKey& key) const
			{
				size_t hash = (size_t)key.kind * 73856093u ^ (size_t)key.index * 19349663u;
				hash ^= (size_t)(uintptr_t)key.picture * 83492791u;
				hash ^= (size_t)key.width * 2654435761u ^ (size_t)key.height * 2246822519u;
				return hash;
			}
		};

		struct AnimationStillEntry
		{
			AnimationStillKey key;
			std::weak_ptr<Gdiplus::Bitmap> source;
			std::shared_ptr<Gdiplus::Bitmap> picture;
		};

		class AnimationStillCache
		{
		private:
			static constexpr size_t maximumEntries = 256;
			std::list<AnimationStillEntry> entries;
			std::unordered_map<AnimationStillKey, std::list<AnimationStillEntry>::iterator, AnimationStillKeyHash> index;

		public:
			std::shared_ptr<Gdiplus::Bitmap> Find(const AnimationStillKey& key)
			{
				auto found = index.find(key);
				if (found == index.end())
					return nullptr;
				std::list<AnimationStillEntry>::iterator entry = found->second;
				std::shared_ptr<Gdiplus::Bitmap> source = entry->source.lock();
				if (source == nullptr || source.get() != key.picture)
				{
					index.erase(found);
					entries.erase(entry);
					return nullptr;
				}
				entries.splice(entries.begin(), entries, entry);
				return entry->picture;
			}

			void Add(const AnimationStillKey& key, const std::shared_ptr<Gdiplus::Bitmap>& source, const std::shared_ptr<Gdiplus::Bitmap>& picture)
			{
				entries.push_front({ key, source, picture });
				index[key] = entries.begin();
				while (entries.size() > maximumEntries)
				{
					const AnimationStillEntry& last = entries.back();
					index.erase(last.key);
					entries.pop_back();
				}
			}

			void Clear()
			{
				index.clear();
				entries.clear();
			}
		};

		AnimationStillCache& GetAnimationStillCache()
		{
			static AnimationStillCache cache;
			return cache;
		}

		std::shared_ptr<Gdiplus::Bitmap> MakeAnimationStill(const AnimationStillKey& key, const std::shared_ptr<Gdiplus::Bitmap>& picture, const AnimationState& state)
		{
			auto bitmap = std::make_shared<Gdiplus::Bitmap>(key.width, key.height, PixelFormat32bppARGB);
			if (bitmap->GetLastStatus() != Gdiplus::Ok)
				return nullptr;

			Gdiplus::Graphics native(bitmap.get());
			native.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			native.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
			native.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
			Graphics graphics(&native);
			PaintAnimationTile(graphics, Rect(0.0f, 0.0f, (float)key.width, (float)key.height), picture, state);
			return bitmap;
		}
	}

	/* Draws a still animation tile from the cache, making it the first time it's seen. The hot tile is painted live. */
	static void PaintAnimationStillTile(Graphics& graphics, const Rect& area, const std::shared_ptr<Gdiplus::Bitmap>& picture, ClipAnimationKind kind, int index, const AnimationState& state)
	{
		if (picture == nullptr)
		{
			PaintAnimationTile(graphics, area, picture, state);
			return;
		}

		float scale = 1.0f;
		Gdiplus::Matrix transform;
		if (graphics.Native() != nullptr && graphics.Native()->GetTransform(&transform) == Gdiplus::Ok)
		{
			Gdiplus::REAL elements[6] = {};
			transform.GetElements(elements);
			float scaleX = std::hypot(elements[0], elements[1]);
			float scaleY = std::hypot(elements[2], elements[3]);
			float found = std::max(scaleX, scaleY);
			if (found > 0.1f && found < 8.0f)
				scale = found;
		}

		AnimationStillKey key;
		key.kind = (int)kind;
		key.index = index;
		key.picture = picture.get();
		key.width = std::max(1, (int)std::lround(area.width * scale));
		key.height = std::max(1, (int)std::lround(area.height * scale));

		AnimationStillCache& cache = GetAnimationStillCache();
		std::shared_ptr<Gdiplus::Bitmap> bitmap = cache.Find(key);
		if (bitmap == nullptr)
		{
			bitmap = MakeAnimationStill(key, picture, state);
			if (bitmap != nullptr)
				cache.Add(key, picture, bitmap);
		}
		if (bitmap != nullptr)
			graphics.DrawVideo(bitmap.get(), area);
		else
			PaintAnimationTile(graphics, area, picture, state);
	}

	void StopAnimationPreviewCache()
	{
		GetAnimationStillCache().Clear();
	}

	static void PaintMaskTile(Graphics& graphics, const Rect& area, Color background, MaskShape shape)
	{
		if (shape == MaskShape::None)
		{
			PaintNoneTile(graphics, area, background);
			return;
		}

		Color line = Rendering::Compose(Theme::GetPalette().textSecondary, background);
		Color fill = Theme::GetPalette().accentDefault;
		float side = area.width * 0.56f;
		Rect frame(area.x + (area.width - side) * 0.5f, area.y + (area.height - side) * 0.5f, side, side);
		graphics.DrawRoundedRectangle(line, frame, 2.0f, 1.3f);
		Gdiplus::RectF inner(frame.x + side * 0.18f, frame.y + side * 0.18f, side * 0.64f, side * 0.64f);
		if (shape == MaskShape::Split)
			inner = Gdiplus::RectF(frame.x + 1.0f, frame.y + side * 0.5f, side - 2.0f, side * 0.5f - 1.0f);
		else if (shape == MaskShape::Filmstrip)
			inner = Gdiplus::RectF(frame.x + 1.0f, frame.y + side * 0.28f, side - 2.0f, side * 0.44f);
		if (shape == MaskShape::Brush)
		{
			std::vector<Point> stroke;
			for (int i = 0; i <= 20; i++)
				stroke.push_back(Point(frame.x + side * (0.2f + 0.6f * i / 20.0f), frame.y + side * (0.5f - 0.22f * std::sin(i / 20.0f * 6.2831853f))));
			graphics.DrawLines(fill, stroke, side * 0.2f);
			return;
		}
		Gdiplus::GraphicsPath path;
		AddMaskPath(shape, L"T", 0.0f, inner, path);
		Gdiplus::SolidBrush brush(Gdiplus::Color(255, (BYTE)fill.R(), (BYTE)fill.G(), (BYTE)fill.B()));
		graphics.Native()->FillPath(&brush, &path);
	}
}




QuickCut::EditorClipPanel::EditorClipPanel()
{
	resetButton = AddFooterButton();
	applyButton = AddFooterButton();
	presetButton = AddFooterButton();
	applyButton->onClick = [this]() { Run(ClipCommand::ApplyToAll); };
	presetButton->onClick = [this]() { ShowFooterMenu(); };
	resetButton->onClick = [this]()
	{
		changeCount++;
		Change(L"speed reset", [](ClipSettings& changed)
		{
			changed.speed = 1.0f;
			changed.speedCurve = SpeedCurve::None;
			changed.speedPoints.clear();
			changed.isPitchChanged = false;
			changed.slowMotion = SlowMotion::Repeat;
		});
	};
}

std::vector<QuickCut::EditorClipPanel::TabInfo> QuickCut::EditorClipPanel::GetTabs() const
{
	if (context.kind == ClipKind::Sound)
	{
		return
		{
			{ L"Basic", { { L"Basic", (int)ClipPage::Sound } } },
			{ L"Voice changer", { { L"Voice changer", (int)ClipPage::Voice } } },
			{ L"Speed", { { L"Standard", (int)ClipPage::Speed } } },
		};
	}

	if (context.kind == ClipKind::Adjustment)
	{
		return
		{
			{ L"Effects", { { L"Basic", (int)ClipPage::Effects } } },
			{ L"Adjust", { { L"Basic", (int)ClipPage::Colors }, { L"HSL", (int)ClipPage::Hsl }, { L"Curves", (int)ClipPage::Curves } } },
			{ L"Mask", { { L"Mask", (int)ClipPage::Mask } } },
		};
	}

	std::vector<TabInfo> tabs =
	{
		{ context.kind == ClipKind::Video ? L"Video" : L"Picture", { { L"Basic", (int)ClipPage::Basic }, { L"Cutout", (int)ClipPage::Cutout }, { L"Mask", (int)ClipPage::Mask }, { L"Retouch", (int)ClipPage::Retouch } } },
	};
	if (context.kind == ClipKind::Video)
	{
		tabs.push_back({ L"Audio", { { L"Basic", (int)ClipPage::Sound }, { L"Voice changer", (int)ClipPage::Voice } } });
		tabs.push_back({ L"Speed", { { L"Standard", (int)ClipPage::Speed } } });
		if (context.isOverlay == false)
			tabs.back().pages.push_back({ L"Curve", (int)ClipPage::SpeedCurve });
	}
	tabs.push_back({ L"Effects", { { L"Basic", (int)ClipPage::Effects } } });
	tabs.push_back({ L"Animation", { { L"In", (int)ClipPage::AnimationIn }, { L"Out", (int)ClipPage::AnimationOut }, { L"Combo", (int)ClipPage::AnimationCombo } } });
	if (context.kind == ClipKind::Video)
		tabs.push_back({ L"Tracking", { { L"Tracking", (int)ClipPage::Tracking } } });
	tabs.push_back({ L"Adjust", { { L"Basic", (int)ClipPage::Colors }, { L"HSL", (int)ClipPage::Hsl }, { L"Curves", (int)ClipPage::Curves }, { L"Mask", (int)ClipPage::ColorMask } } });
	return tabs;
}

QuickCut::ClipPage QuickCut::EditorClipPanel::GetPage() const
{
	return (ClipPage)GetPageNumber();
}

int QuickCut::EditorClipPanel::GetHueIndex() const
{
	return hueIndex;
}

void QuickCut::EditorClipPanel::SetHueIndex(int index)
{
	hueIndex = std::max(0, std::min(7, index));
	UpdateRows(false);
}

void QuickCut::EditorClipPanel::ShowPage(ClipPage page)
{
	ShowPageNumber((int)page);
}

void QuickCut::EditorClipPanel::ShowSection(ClipPage page, const std::wstring& name)
{
	ShowSectionOf((int)page, name);
}

void QuickCut::EditorClipPanel::OnPageChanged()
{
	/* The search stays while In, Out and Combo are open, and starts empty next time. */
	ClipPage page = GetPage();
	if (page != ClipPage::AnimationIn && page != ClipPage::AnimationOut && page != ClipPage::AnimationCombo)
		animationSearch.clear();
	if (onPageChanged)
		onPageChanged();
}

void QuickCut::EditorClipPanel::SetClip(const ClipSettings& newSettings, const ClipContext& newContext)
{
	/* The same tab stays open when another clip has it too. */
	ClipPage page = GetPage();
	std::vector<TabInfo> oldTabs = GetTabs();
	bool isOtherKind = newContext.kind != context.kind || newContext.isOverlay != context.isOverlay;
	bool isOtherClip = newContext.id != context.id || isOtherKind;
	if (isOtherKind)
		animationSearch.clear();
	settings = newSettings;
	context = newContext;
	look = newContext.look;
	std::vector<TabInfo> newTabs = GetTabs();
	bool areTabsChanged = oldTabs.size() != newTabs.size();
	for (size_t i = 0; areTabsChanged == false && i < oldTabs.size(); i++)
		areTabsChanged = oldTabs[i].name != newTabs[i].name || oldTabs[i].pages.size() != newTabs[i].pages.size();
	if (areTabsChanged || isOtherKind)
		KeepPage((int)page);
	UpdateRows(isOtherClip);
}

void QuickCut::EditorClipPanel::SetTime(double localSeconds)
{
	if (std::fabs(context.localSeconds - localSeconds) < 0.0005)
		return;

	context.localSeconds = localSeconds;
	bool hasMarker = GetPage() == ClipPage::SpeedCurve && settings.speedCurve != SpeedCurve::None;
	if (visible && (settings.keyframes.IsEmpty() == false || look.effectKeys.IsEmpty() == false || hasMarker))
		UpdateRows(false);
}

void QuickCut::EditorClipPanel::Change(const std::wstring& name, const std::function<void(ClipSettings&)>& apply)
{
	ClipSettings changed = settings;
	apply(changed);
	if (onSettingsChanged)
		onSettingsChanged(L"clip " + std::to_wstring(context.id) + L" " + name + L" " + std::to_wstring(changeCount), changed);
}

/* The effects are part of the look of the clip, not of its settings. */
void QuickCut::EditorClipPanel::ChangeLook(const std::wstring& name, const std::function<void(ClipLook&)>& apply)
{
	ClipLook changed = look;
	apply(changed);
	if (onLookChanged)
		onLookChanged(L"clip " + std::to_wstring(context.id) + L" look " + name + L" " + std::to_wstring(changeCount), apply);
}

void QuickCut::EditorClipPanel::Run(ClipCommand command, int value)
{
	if (onCommand)
		onCommand(command, value);
}

/* The presets of the color page. */
void QuickCut::EditorClipPanel::ShowFooterMenu()
{
	std::vector<MenuItem> items = { MenuItem::Create(Tr(L"Save as a preset"), [this]() { Run(ClipCommand::SavePreset); }) };
	std::vector<std::wstring> presets = GetColorPresets();
	if (presets.empty() == false)
		items.push_back(MenuItem::Separator());
	for (int i = 0; i < (int)presets.size() && i < 20; i++)
		items.push_back(MenuItem::Create(presets[(size_t)i], [this, i]() { changeCount++; Run(ClipCommand::LoadPreset, i); }));
	MenuPopup::Open(this, items, presetButton->LocalToWindow(Point(0.0f, -8.0f - items.size() * 32.0f)));
}




/* The buttons for keyframes of one or more values. A heading animates everything below it together. */
void QuickCut::EditorClipPanel::SetKeys(PropertyRow& row, const std::vector<ClipProperty>& properties)
{
	if (properties.empty())
		return;

	double seconds = context.localSeconds;
	std::vector<int> indices;
	bool hasAny = false;
	bool hasAll = true;
	for (ClipProperty property : properties)
	{
		indices.push_back((int)property);
		hasAny = hasAny || settings.keyframes.HasTrack((int)property);
		hasAll = hasAll && settings.keyframes.HasKeyframe((int)property, seconds);
	}

	row.isAnimatable = true;
	row.keyState = hasAll ? PropertyKeyState::On : hasAny ? PropertyKeyState::Between : PropertyKeyState::None;
	row.hasPreviousKey = settings.keyframes.FindNeighbor(indices, seconds, -1) >= 0.0;
	row.hasNextKey = settings.keyframes.FindNeighbor(indices, seconds, 1) >= 0.0;
	row.onKeyToggled = [this, properties, hasAll]()
	{
		Change(L"keyframe", [this, properties, hasAll](ClipSettings& changed)
		{
			for (ClipProperty property : properties)
			{
				if (changed.keyframes.HasKeyframe((int)property, context.localSeconds) == hasAll)
					changed.ToggleKeyframe(property, context.localSeconds);
			}
		});
	};
	row.onKeyStep = [this, indices](int direction)
	{
		double target = settings.keyframes.FindNeighbor(indices, context.localSeconds, direction);
		if (target >= 0.0 && onSeek)
			onSeek(target);
	};
}

QuickCut::PropertyRow& QuickCut::EditorClipPanel::AddHeader(const std::wstring& name, bool ClipSettings::* flag, const std::vector<ClipProperty>& properties, const std::function<void(ClipSettings&)>& reset)
{
	PropertyRow& row = AddSection(name);
	if (flag != nullptr)
	{
		row.isCheckable = true;
		row.isChecked = settings.*flag;
		row.onChecked = [this, flag, name](bool isChecked) { Change(name + L" on", [flag, isChecked](ClipSettings& changed) { changed.*flag = isChecked; }); };
	}
	if (properties.empty() == false || reset)
	{
		row.onReset = [this, properties, reset, name]()
		{
			Change(name + L" reset", [&properties, &reset](ClipSettings& changed)
			{
				for (ClipProperty property : properties)
					changed.Reset(property);
				if (reset)
					reset(changed);
			});
		};
	}
	if (row.isCheckable == false || row.isChecked)
		SetKeys(row, properties);
	return row;
}

QuickCut::PropertyNumber QuickCut::EditorClipPanel::CreateNumber(ClipProperty property)
{
	const ClipPropertyInfo& info = GetClipPropertyInfo(property);
	PropertyNumber number;
	number.value = settings.Get(property, context.localSeconds);
	number.minimum = info.minimum;
	number.maximum = info.maximum;
	number.defaultValue = info.defaultValue;
	number.step = info.step;
	number.decimalPlaces = info.decimalPlaces;
	number.unit = info.unit;
	number.onChanged = [this, property](float value)
	{
		Change(L"value " + std::to_wstring((int)property), [this, property, value](ClipSettings& changed) { changed.Set(property, context.localSeconds, value); });
	};
	return number;
}

QuickCut::PropertyRow& QuickCut::EditorClipPanel::AddSlider(ClipProperty property, bool isEnabled)
{
	PropertyRow& row = AddRow(PropertyRowKind::Slider, Tr(GetClipPropertyInfo(property).name));
	row.isEnabled = isEnabled;
	row.numbers.push_back(CreateNumber(property));
	SetKeys(row, { property });
	return row;
}

QuickCut::PropertyRow& QuickCut::EditorClipPanel::AddNumbers(const std::wstring& name, const std::vector<ClipProperty>& properties, bool isEnabled)
{
	PropertyRow& row = AddRow(PropertyRowKind::Numbers, name);
	row.isEnabled = isEnabled;
	for (ClipProperty property : properties)
	{
		row.numbers.push_back(CreateNumber(property));
		if (properties.size() > 1)
			row.numbers.back().label = GetClipPropertyInfo(property).name;
	}
	SetKeys(row, properties);
	return row;
}

QuickCut::PropertyRow& QuickCut::EditorClipPanel::AddValueSlider(const std::wstring& name, float value, float minimum, float maximum, float defaultValue, int decimalPlaces, const std::wstring& unit, const std::function<void(ClipSettings&, float)>& apply)
{
	PropertyRow& row = AddRow(PropertyRowKind::Slider, name);
	PropertyNumber number = CreatePlainNumber(value, minimum, maximum, defaultValue, decimalPlaces, unit, [this, apply, name](float changedValue) { Change(name, [&apply, changedValue](ClipSettings& changed) { apply(changed, changedValue); }); });
	row.numbers.push_back(number);
	return row;
}

QuickCut::PropertyRow& QuickCut::EditorClipPanel::AddToggle(const std::wstring& name, const std::wstring& hint, bool isChecked, const std::function<void(ClipSettings&, bool)>& apply)
{
	PropertyRow& row = AddRow(PropertyRowKind::Toggle, name);
	row.hint = hint;
	row.isChecked = isChecked;
	row.onChecked = [this, apply, name](bool isOn) { Change(name, [&apply, isOn](ClipSettings& changed) { apply(changed, isOn); }); };
	return row;
}

QuickCut::PropertyRow& QuickCut::EditorClipPanel::AddChoice(const std::wstring& name, const std::vector<std::wstring>& options, int selected, const std::function<void(ClipSettings&, int)>& apply)
{
	PropertyRow& row = AddRow(PropertyRowKind::Choice, name);
	row.options = options;
	row.selectedIndex = selected;
	row.onChosen = [this, apply, name](int index) { changeCount++; Change(name, [&apply, index](ClipSettings& changed) { apply(changed, index); }); };
	return row;
}



void QuickCut::EditorClipPanel::AddBasicRows()
{
	std::vector<ClipProperty> transform = { ClipProperty::ScaleX, ClipProperty::PositionX, ClipProperty::PositionY, ClipProperty::Rotation };
	if (settings.isScaleUniform == false)
		transform.push_back(ClipProperty::ScaleY);
	if (AddHeader(Tr(L"Transform"), nullptr, transform, [](ClipSettings& changed) { changed.isScaleUniform = true; changed.Reset(ClipProperty::ScaleY); }).isExpanded)
	{
		PropertyRow& scale = AddSlider(ClipProperty::ScaleX);
		if (settings.isScaleUniform == false)
			scale.name = Tr(L"Width");
		scale.ticks = { 1.0f, 100.0f, 200.0f, 500.0f };
		if (settings.isScaleUniform == false)
			AddSlider(ClipProperty::ScaleY).ticks = { 1.0f, 100.0f, 200.0f, 500.0f };
		AddToggle(Tr(L"Uniform scale"), L"", settings.isScaleUniform, [this](ClipSettings& changed, bool isOn)
		{
			/* The height starts where the width is. */
			if (isOn == false)
			{
				changed.keyframes.RemoveTrack((int)ClipProperty::ScaleY);
				changed.values[(size_t)ClipProperty::ScaleY] = changed.Get(ClipProperty::ScaleX, context.localSeconds);
			}
			changed.isScaleUniform = isOn;
		});
		AddNumbers(Tr(L"Position"), { ClipProperty::PositionX, ClipProperty::PositionY });
		AddNumbers(Tr(L"Rotate"), { ClipProperty::Rotation }).isDialShown = true;

		PropertyRow& align = AddRow(PropertyRowKind::Buttons, L"");
		align.accessibleName = Tr(L"Alignment");
		align.glyphs = { 0, 1, 2, -1, 3, 4, 5 };
		align.options = { Tr(L"Align left"), Tr(L"Center horizontally"), Tr(L"Align right"), L"", Tr(L"Align top"), Tr(L"Center vertically"), Tr(L"Align bottom") };
		align.onChosen = [this](int index)
		{
			bool isVertical = index > 3;
			int place = isVertical ? index - 5 : index - 1;
			ClipSettings still = settings;
			still.isTracked = false;
			still.isStabilized = false;
			ClipPlacement placement = GetClipPlacement(still, context.localSeconds, 0.0, context.durationSeconds, context.pictureAspect, context.canvasAspect, false);
			float size = isVertical ? placement.height : placement.width;
			Change(L"align", [&](ClipSettings& changed) { changed.Set(isVertical ? ClipProperty::PositionY : ClipProperty::PositionX, context.localSeconds, place * (0.5f - size * 0.5f) * 100.0f); });
		};
	}
	AddDivider();

	PropertyRow& crop = AddHeader(Tr(L"Crop"), nullptr, {}, [](ClipSettings& changed) { std::fill(changed.crop, changed.crop + 4, 0.0f); });
	if (crop.isExpanded)
	{
		static const wchar_t* const names[4] = { L"Left", L"Top", L"Right", L"Bottom" };
		for (int i = 0; i < 4; i++)
		{
			/* Something always stays of the picture. */
			float most = std::max(0.0f, 95.0f - settings.crop[(i + 2) % 4]);
			AddValueSlider(Tr(names[i]), settings.crop[i], 0.0f, most, 0.0f, 1, L"%", [i](ClipSettings& changed, float value) { changed.crop[i] = value; });
		}
		PropertyRow& fit = AddRow(PropertyRowKind::Command, Tr(L"Fill the picture with the rest"));
		fit.isEnabled = settings.IsCropped();
		fit.onChosen = [this](int)
		{
			ClipSettings still = settings;
			still.isTracked = false;
			still.isStabilized = false;
			still.Reset(ClipProperty::ScaleX);
			still.isScaleUniform = true;
			ClipPlacement placement = GetClipPlacement(still, context.localSeconds, 0.0, context.durationSeconds, context.pictureAspect, context.canvasAspect, false);
			float wide = placement.width * (100.0f - settings.crop[0] - settings.crop[2]) / 100.0f;
			float high = placement.height * (100.0f - settings.crop[1] - settings.crop[3]) / 100.0f;
			float scale = std::max(1.0f, std::min(500.0f, std::min(1.0f / std::max(0.01f, wide), 1.0f / std::max(0.01f, high)) * 100.0f));
			changeCount++;
			Change(L"fit crop", [&](ClipSettings& changed)
			{
				changed.isScaleUniform = true;
				changed.Set(ClipProperty::ScaleX, context.localSeconds, scale);
				changed.Set(ClipProperty::PositionX, context.localSeconds, (changed.crop[2] - changed.crop[0]) * 0.5f * placement.width * scale / 100.0f);
				changed.Set(ClipProperty::PositionY, context.localSeconds, (changed.crop[3] - changed.crop[1]) * 0.5f * placement.height * scale / 100.0f);
			});
		};
	}
	AddDivider();
	AddToggle(Tr(L"Mirror"), L"", settings.isMirrored, [](ClipSettings& changed, bool isOn) { changed.isMirrored = isOn; });
	AddDivider();

	if (AddHeader(Tr(L"Blend"), &ClipSettings::isBlended, { ClipProperty::Opacity }, [](ClipSettings& changed) { changed.blendMode = BlendMode::Normal; }).isExpanded)
	{
		AddSlider(ClipProperty::Opacity, settings.isBlended);
		PropertyRow& mode = AddChoice(Tr(L"Mode"), GetNames(GetBlendModeName), (int)settings.blendMode, [](ClipSettings& changed, int index) { changed.blendMode = (BlendMode)index; });
		mode.isEnabled = settings.isBlended;
		if (settings.isBlended && settings.blendMode != BlendMode::Normal && settings.background == ClipBackground::None && context.isOverlay == false)
			AddNote(Tr(L"The clip is blended with its background. Choose one below to see a difference."));
	}
	AddDivider();

	if (context.isOverlay == false && AddHeader(Tr(L"Background"), nullptr, {}, [](ClipSettings& changed) { changed.background = ClipBackground::None; }).isExpanded)
	{
		AddChoice(L"", GetNames(GetClipBackgroundName), (int)settings.background, [](ClipSettings& changed, int index) { changed.background = (ClipBackground)index; }).accessibleName = Tr(L"Background");
		if (settings.background == ClipBackground::Color)
		{
			PropertyRow& row = AddRow(PropertyRowKind::Color, Tr(L"Color"));
			row.color = settings.backgroundColor;
			row.onColorChanged = [this](Color color) { Change(L"background color", [color](ClipSettings& changed) { changed.backgroundColor = color; }); };
		}
	}

	if (context.kind == ClipKind::Picture)
	{
		AddDivider();
		PropertyRow& row = AddValueSlider(Tr(L"Duration"), (float)context.durationSeconds, 0.1f, 60.0f, 5.0f, 1, Tr(L" s"), nullptr);
		row.numbers.front().onChanged = [this](float value)
		{
			if (onDurationChanged)
				onDurationChanged(value);
		};
	}

	if (context.kind == ClipKind::Video)
	{
		AddDivider();
		PropertyRow& stabilization = AddHeader(Tr(L"Stabilization"), &ClipSettings::isStabilized, {}, nullptr);
		stabilization.onChecked = [this](bool isChecked)
		{
			Change(L"stabilize", [isChecked](ClipSettings& changed) { changed.isStabilized = isChecked; });
			if (isChecked && settings.motion == nullptr)
				Run(ClipCommand::Stabilize);
			else if (isChecked == false && context.taskProgress >= 0.0f)
				Run(ClipCommand::CancelTask);
		};
		if (stabilization.isExpanded)
		{
			AddChoice(Tr(L"Level"), { Tr(L"Weak"), Tr(L"Recommended"), Tr(L"Strong") }, settings.stabilization, [](ClipSettings& changed, int index)
			{
				static const double windows[3] = { 0.4, 0.9, 1.8 };
				changed.stabilization = index;
				if (changed.motion != nullptr)
					changed.smoothMotion = changed.motion->Smooth(windows[index]);
			}).isEnabled = settings.isStabilized;
			if (settings.isStabilized && settings.motion == nullptr && context.taskProgress >= 0.0f)
			{
				PropertyRow& row = AddRow(PropertyRowKind::Command, Tr(L"Cancel"));
				row.progress = context.taskProgress;
				row.onChosen = [this](int)
				{
					Run(ClipCommand::CancelTask);
					Change(L"stabilize", [](ClipSettings& changed) { changed.isStabilized = false; });
				};
			}
		}
	}

	AddDivider();
	AddToggle(Tr(L"Reduce picture noise"), L"", settings.isDenoised, [](ClipSettings& changed, bool isOn) { changed.isDenoised = isOn; });
	if (context.kind == ClipKind::Video)
		AddToggle(Tr(L"Remove flicker"), Tr(L"Evens out the brightness of the frames. You see it during playback and in the exported video."), settings.isDeflickered, [](ClipSettings& changed, bool isOn) { changed.isDeflickered = isOn; });
	AddDivider();
	PropertyRow& shutter = AddHeader(Tr(L"Motion blur"), &ClipSettings::isMotionBlurred, {}, [](ClipSettings& changed)
	{
		changed.isMotionBlurred = false;
		changed.motionBlur = ClipSettings().motionBlur;
	});
	if (shutter.isExpanded)
	{
		AddValueSlider(Tr(L"Strength"), settings.motionBlur, 0.0f, 100.0f, 50.0f, 0, L" %", [](ClipSettings& changed, float value) { changed.motionBlur = value; }).isEnabled = settings.isMotionBlurred;
		AddNote(Tr(L"Blurs the moves, zooms and turns of the clip and its faster parts, as a camera does it."));
	}
	AddUpscaleRows();
}

/* What the card says to a method, and what can be done about it. */
void QuickCut::EditorClipPanel::AddUpscaleState(UpscaleState state, const std::wstring& text, int library)
{
	switch (state)
	{
		case UpscaleState::Unknown: AddNote(Tr(L"The graphics card is being checked...")); break;
		case UpscaleState::Ready: AddNote(Tr(L"Ready: ") + text); break;
		case UpscaleState::Unsupported: AddNote(text + L" " + Tr(L"Lanczos is used instead.")); break;

		case UpscaleState::NeedsLibrary:
			AddNote(Tr(L"The library belongs to its maker and isn't a part of QuickCut. It's downloaded once from their official page on GitHub, and you agree to their license with it."));
			AddRow(PropertyRowKind::Command, Tr(L"Download") + L" " + UpscaleLibraries::GetName((UpscaleLibrary)library) + L" (" + text + L")").onChosen = [this, library](int) { Run(ClipCommand::DownloadUpscaler, library); };
			AddRow(PropertyRowKind::Command, Tr(L"Read the license")).onChosen = [this, library](int) { Run(ClipCommand::ShowUpscalerLicense, library); };
			break;

		default:
			AddNote(text);
			AddRow(PropertyRowKind::Command, Tr(L"Try it again")).onChosen = [this](int) { Run(ClipCommand::RetryUpscaler, 0); };
			break;
	}
}

void QuickCut::EditorClipPanel::AddUpscaleRows()
{
	PropertyRow& header = AddHeader(Tr(L"Upscaling and sharpening"), nullptr, {}, [](ClipSettings& changed)
	{
		const ClipSettings plain;
		changed.upscaler = plain.upscaler;
		changed.upscaleInput = plain.upscaleInput;
		changed.upscaleModel = plain.upscaleModel;
		changed.sharpener = plain.sharpener;
		changed.upscaleSharpness = plain.upscaleSharpness;
		changed.areFramesGenerated = plain.areFramesGenerated;
	});
	if (header.isExpanded == false)
		return;

	AddChoice(Tr(L"Method"), GetNames(GetUpscaleMethodName), (int)settings.upscaler, [](ClipSettings& changed, int index) { changed.upscaler = (UpscaleMethod)index; });
	if (settings.upscaler == UpscaleMethod::None)
		AddNote(Tr(L"Makes clips sharper that are smaller than the video. It works in the player and in the exported video."));
	else
	{
		if (settings.upscaler >= UpscaleMethod::Fsr2)
		{
			std::wstring text;
			UpscaleState state = UpscaleStatus::Get(settings.upscaler, text);
			UpscaleLibrary library = UpscaleLibrary::Fsr;
			UpscaleStatus::NeedsLibrary(settings.upscaler, library);
			AddUpscaleState(state, text, (int)library);
		}
		if (settings.upscaler == UpscaleMethod::Dlss)
		{
			/* The numbers of NVIDIA's letters. */
			static const int models[7] = { 0, 11, 10, 13, 12, 5, 6 };
			static const wchar_t* const names[7] = { L"Recommended", L"K: transformer, best picture", L"J: transformer, fewer trails", L"M: transformer, for performance", L"L: transformer, for ultra performance", L"E: older network", L"F: older network" };
			std::vector<std::wstring> options;
			int selected = 0;
			for (int i = 0; i < 7; i++)
			{
				options.push_back(Tr(names[i]));
				if (models[i] == settings.upscaleModel)
					selected = i;
			}
			AddChoice(Tr(L"Model"), options, selected, [](ClipSettings& changed, int index) { changed.upscaleModel = models[index]; });
		}
		AddChoice(Tr(L"Size before"), GetNames(GetUpscaleInputName), (int)settings.upscaleInput, [](ClipSettings& changed, int index) { changed.upscaleInput = (UpscaleInput)index; });
		if (settings.upscaleInput == UpscaleInput::Auto && context.fileWidth > 0)
		{
			wchar_t text[256] = {};
			swprintf(text, 256, Tr(L"The file has %d x %d pixels. You see a difference as soon as the player or the exported video is larger.").c_str(), context.fileWidth, context.fileHeight);
			AddNote(text);
		}
		if (settings.upscaleInput > UpscaleInput::Native)
			AddNote(Tr(L"The clip is made smaller first, as games do it. That's faster, but \"Size of the file\" looks better."));
	}
	AddChoice(Tr(L"Sharpen with"), { Tr(L"RCAS: for enlarged pictures"), Tr(L"CAS: spares sharp edges") }, (int)settings.sharpener, [](ClipSettings& changed, int index) { changed.sharpener = (PictureSharpener)index; });
	AddValueSlider(Tr(L"Sharpness"), settings.upscaleSharpness, 0.0f, 100.0f, 0.0f, 0, L" %", [](ClipSettings& changed, float value) { changed.upscaleSharpness = value; });
	if (settings.IsEnhanced())
		AddRow(PropertyRowKind::Command, Tr(L"Use it for all clips")).onChosen = [this](int) { Run(ClipCommand::UpscaleAll, 0); };

	if (context.kind != ClipKind::Video)
		return;

	AddToggle(Tr(L"Generate frames"), Tr(L"Makes a new picture between every two of the clip (AMD FSR Frame Generation). The video needs at least twice as many frames a second as the clip has, in the player too."), settings.areFramesGenerated, [](ClipSettings& changed, bool isOn) { changed.areFramesGenerated = isOn; });
	if (settings.areFramesGenerated)
	{
		std::wstring text;
		UpscaleState state = UpscaleStatus::GetForFrames(text);
		if (state == UpscaleState::Unsupported)
			AddNote(text + L" " + Tr(L"The pictures are repeated instead."));
		else
			AddUpscaleState(state, text, (int)UpscaleLibrary::FsrFrames);
	}
}

void QuickCut::EditorClipPanel::AddCutoutRows()
{
	if (AddHeader(Tr(L"Remove the background"), nullptr, {}, nullptr).isExpanded)
	{
		AddRow(PropertyRowKind::Command, Tr(L"Keep what's in front")).onChosen = [this](int) { Run(ClipCommand::RemoveBackground, 0); };
		AddRow(PropertyRowKind::Command, Tr(L"Keep only people")).onChosen = [this](int) { Run(ClipCommand::RemoveBackground, 1); };
		AddNote(Tr(L"The computer finds the subject by itself. A longer clip takes some minutes, the progress is above the timeline."));
	}
	AddDivider();

	std::vector<ClipProperty> properties = { ClipProperty::KeyStrength, ClipProperty::KeyShadow };
	if (AddHeader(Tr(L"Chroma key"), &ClipSettings::isKeyed, properties, [](ClipSettings& changed) { changed.keyColor = ClipSettings().keyColor; }).isExpanded == false)
		return;

	PropertyRow& row = AddRow(PropertyRowKind::Color, Tr(L"Color"));
	row.isEnabled = settings.isKeyed;
	row.hasPicker = true;
	row.isPicking = context.isPicking;
	row.color = settings.keyColor;
	row.onChosen = [this](int) { Run(ClipCommand::PickKeyColor); };
	row.onColorChanged = [this](Color color) { Change(L"key color", [color](ClipSettings& changed) { changed.keyColor = color; }); };
	AddSlider(ClipProperty::KeyStrength, settings.isKeyed);
	AddSlider(ClipProperty::KeyShadow, settings.isKeyed);
	AddNote(Tr(L"Makes one color transparent, for example a green screen. Take the pipette and click on it in the player."));
}

void QuickCut::EditorClipPanel::AddMaskRows(bool isForColors)
{
	const MaskSettings& mask = isForColors ? settings.colorMask : settings.mask;
	bool ClipSettings::* flag = isForColors ? &ClipSettings::isColorMasked : &ClipSettings::isMasked;
	MaskSettings ClipSettings::* target = isForColors ? &ClipSettings::colorMask : &ClipSettings::mask;
	ClipProperty first = isForColors ? ClipProperty::ColorMaskX : ClipProperty::MaskX;
	PropertyRow& header = AddHeader(Tr(L"Mask"), flag, GetRange(first, Next(first, 6)), [target](ClipSettings& changed) { changed.*target = MaskSettings(); });
	bool isUsed = settings.*flag;
	if (header.isExpanded == false)
		return;

	PropertyRow& shapes = AddRow(PropertyRowKind::Tiles, L"");
	shapes.accessibleName = Tr(L"Shape");
	shapes.isEnabled = isUsed;
	shapes.selectedIndex = (int)mask.shape;
	for (int i = 0; i < (int)MaskShape::Count; i++)
		shapes.tiles.push_back({ Tr(GetMaskShapeName((MaskShape)i)), [i](Graphics& graphics, const Rect& area, Color background, float) { PaintMaskTile(graphics, area, background, (MaskShape)i); } });
	shapes.onChosen = [this, target](int index) { Change(L"mask shape", [target, index](ClipSettings& changed) { (changed.*target).shape = (MaskShape)index; }); };

	if (isForColors)
		AddNote(Tr(L"All color changes only work inside of the mask."));
	if (mask.shape == MaskShape::None)
		return;

	if (mask.shape == MaskShape::Text)
	{
		PropertyRow& text = AddRow(PropertyRowKind::Text, Tr(L"Text"));
		text.isEnabled = isUsed;
		text.text = mask.text;
		text.onTextChanged = [this, target](const std::wstring& typed) { Change(L"mask text", [target, &typed](ClipSettings& changed) { (changed.*target).text = typed; }); };
	}
	bool isBox = mask.shape != MaskShape::Split && mask.shape != MaskShape::Filmstrip && mask.shape != MaskShape::Brush;
	if (mask.shape == MaskShape::Brush)
		AddBrushRows(isForColors, isUsed);
	AddNumbers(Tr(L"Position"), { first, Next(first, 1) }, isUsed);
	AddNumbers(Tr(L"Rotate"), { Next(first, 4) }, isUsed).isDialShown = true;
	if (isBox)
		AddSlider(Next(first, 2), isUsed);
	if (mask.shape != MaskShape::Split && mask.shape != MaskShape::Brush)
		AddSlider(Next(first, 3), isUsed);
	AddSlider(Next(first, 5), isUsed);
	if (mask.shape == MaskShape::Rectangle)
		AddSlider(Next(first, 6), isUsed);
	AddToggle(Tr(L"Invert"), L"", mask.isInverted, [target](ClipSettings& changed, bool isOn) { (changed.*target).isInverted = isOn; }).isEnabled = isUsed;
}

/* How the brush works belongs to the panel, only the strokes belong to the clip. */
void QuickCut::EditorClipPanel::AddBrushRows(bool isForColors, bool isUsed)
{
	MaskSettings ClipSettings::* target = isForColors ? &ClipSettings::colorMask : &ClipSettings::mask;
	const BrushStrokes& strokes = (settings.*target).strokes;
	auto update = [this]()
	{
		UpdateRows(false);
		if (onPageChanged)
			onPageChanged();
	};
	PropertyRow& toggle = AddRow(PropertyRowKind::Toggle, Tr(L"Paint in the player"));
	toggle.hint = Tr(L"What's red stays in the picture. Turn it off to see the result.");
	if (isForColors)
		toggle.hint = Tr(L"The colors change where it's red. Turn it off to see the result.");
	toggle.isChecked = isPainting;
	toggle.isEnabled = isUsed;
	toggle.onChecked = [this, update](bool isOn)
	{
		isPainting = isOn;
		update();
	};
	PropertyRow& mode = AddRow(PropertyRowKind::Choice, Tr(L"Brush"));
	mode.options = { Tr(L"Paint"), Tr(L"Erase") };
	mode.selectedIndex = isErasing ? 1 : 0;
	mode.isEnabled = isUsed && isPainting;
	mode.onChosen = [this, update](int index)
	{
		isErasing = index == 1;
		update();
	};
	PropertyRow& size = AddRow(PropertyRowKind::Slider, Tr(L"Size of the brush"));
	size.isEnabled = isUsed && isPainting;
	size.numbers.push_back(CreatePlainNumber(brushSize, 1.0f, 60.0f, 12.0f, 0, L"%", [this, update](float value)
	{
		brushSize = value;
		update();
	}));
	bool hasStrokes = isUsed && strokes != nullptr && strokes->empty() == false;
	PropertyRow& back = AddRow(PropertyRowKind::Command, Tr(L"Take back the last stroke"));
	back.isEnabled = hasStrokes;
	back.onChosen = [this, target](int)
	{
		changeCount++;
		Change(L"brush back", [target](ClipSettings& changed)
		{
			MaskSettings& mask = changed.*target;
			if (mask.strokes != nullptr && mask.strokes->empty() == false)
				mask.strokes = std::make_shared<const std::vector<BrushStroke>>(mask.strokes->begin(), mask.strokes->end() - 1);
		});
	};
	PropertyRow& clear = AddRow(PropertyRowKind::Command, Tr(L"Remove everything painted"));
	clear.isEnabled = hasStrokes;
	clear.onChosen = [this, target](int)
	{
		changeCount++;
		Change(L"brush clear", [target](ClipSettings& changed) { (changed.*target).strokes = nullptr; });
	};
	AddDivider();
}

bool QuickCut::EditorClipPanel::IsPainting() const
{
	bool isForColors = GetPage() == ClipPage::ColorMask;
	if (visible == false || isPainting == false || (GetPage() != ClipPage::Mask && isForColors == false))
		return false;
	return isForColors ? settings.isColorMasked && settings.colorMask.shape == MaskShape::Brush : settings.isMasked && settings.mask.shape == MaskShape::Brush;
}

bool QuickCut::EditorClipPanel::IsErasing() const
{
	return isErasing;
}

float QuickCut::EditorClipPanel::GetBrushSize() const
{
	return brushSize / 100.0f;
}

QuickCut::MaskSettings QuickCut::ClipSettings::* QuickCut::EditorClipPanel::GetMaskOf(ClipPage page)
{
	return page == ClipPage::ColorMask ? &ClipSettings::colorMask : &ClipSettings::mask;
}

void QuickCut::EditorClipPanel::AddRetouchRows()
{
	if (AddHeader(Tr(L"Skin"), &ClipSettings::isRetouched, GetRange(ClipProperty::SkinSmoothing, ClipProperty::SkinWarmth), nullptr).isExpanded == false)
		return;

	AddSlider(ClipProperty::SkinSmoothing, settings.isRetouched);
	AddSlider(ClipProperty::SkinBrightness, settings.isRetouched);
	AddSlider(ClipProperty::SkinWarmth, settings.isRetouched);
	AddNote(Tr(L"Skin is found by its color, so other things in the same color change a little too."));
}

void QuickCut::EditorClipPanel::AddSoundRows()
{
	if (context.hasSound == false)
	{
		AddNote(Tr(L"This clip has no sound."));
		return;
	}

	if (context.audioTracks.empty() == false)
	{
		int count = (int)context.audioTracks.size();
		AddChoice(Tr(L"Sound track of the file"), context.audioTracks, settings.audioTrack < 0 ? count - 1 : std::min(settings.audioTrack, count - 2), [count](ClipSettings& changed, int index) { changed.audioTrack = index == count - 1 ? -1 : index; });
		AddDivider();
	}

	float longest = (float)std::max(0.1, std::min(10.0, context.durationSeconds));
	if (AddHeader(Tr(L"Basic"), &ClipSettings::isSoundChanged, { ClipProperty::Volume }, [](ClipSettings& changed) { changed.fadeInSeconds = changed.fadeOutSeconds = 0.0f; }).isExpanded)
	{
		AddSlider(ClipProperty::Volume, settings.isSoundChanged).ticks = { -60.0f, -20.0f, 0.0f, 20.0f };
		AddValueSlider(Tr(L"Fade in"), settings.fadeInSeconds, 0.0f, longest, 0.0f, 1, Tr(L" s"), [](ClipSettings& changed, float value) { changed.fadeInSeconds = value; }).isEnabled = settings.isSoundChanged;
		AddValueSlider(Tr(L"Fade out"), settings.fadeOutSeconds, 0.0f, longest, 0.0f, 1, Tr(L" s"), [](ClipSettings& changed, float value) { changed.fadeOutSeconds = value; }).isEnabled = settings.isSoundChanged;
	}
	AddDivider();
	if (AddHeader(Tr(L"Equalizer"), &ClipSettings::isEqualized, {}, [](ClipSettings& changed) { changed.equalizer = {}; }).isExpanded)
	{
		std::vector<std::wstring> names;
		int chosen = -1;
		for (const wchar_t* name : GetEqualizerPresets())
		{
			if (settings.equalizer == GetEqualizerPreset((int)names.size()))
				chosen = (int)names.size();
			names.push_back(Tr(name));
		}
		if (chosen < 0)
		{
			chosen = (int)names.size();
			names.push_back(Tr(L"Own settings"));
		}
		int presetCount = (int)GetEqualizerPresets().size();
		AddChoice(L"", names, chosen, [presetCount](ClipSettings& changed, int index)
		{
			if (index < presetCount)
				changed.equalizer = GetEqualizerPreset(index);
		}).isEnabled = settings.isEqualized;
		rows.back().accessibleName = Tr(L"Preset");
		PropertyRow& bands = AddRow(PropertyRowKind::Equalizer, L"");
		bands.accessibleName = Tr(L"Equalizer");
		bands.isEnabled = settings.isEqualized;
		for (int i = 0; i < equalizerBandCount; i++)
		{
			int frequency = GetEqualizerFrequency(i);
			PropertyNumber number = CreatePlainNumber(settings.equalizer[(size_t)i], -12.0f, 12.0f, 0.0f, 1, L" dB", [this, i](float value) { Change(L"equalizer " + std::to_wstring(i), [i, value](ClipSettings& changed) { changed.equalizer[(size_t)i] = value; }); });
			number.label = frequency >= 1000 ? std::to_wstring(frequency / 1000) + L"k" : std::to_wstring(frequency);
			bands.numbers.push_back(number);
		}
	}
	AddDivider();
	AddToggle(Tr(L"Quieter while someone speaks"), Tr(L"For music: every other sound that doesn't have this counts as speech."), settings.isDucked, [](ClipSettings& changed, bool isOn) { changed.isDucked = isOn; });
	if (settings.isDucked)
		AddValueSlider(Tr(L"Quieter by"), settings.duckDecibels, 3.0f, 40.0f, 14.0f, 0, L" dB", [](ClipSettings& changed, float value) { changed.duckDecibels = value; });
	AddDivider();
	AddToggle(Tr(L"Normalize loudness"), Tr(L"Brings the clip to the usual loudness of online videos."), settings.isNormalized, [](ClipSettings& changed, bool isOn) { changed.isNormalized = isOn; });
	AddDivider();
	AddRow(PropertyRowKind::Command, Tr(L"Level the volume on all tracks")).onChosen = [this](int) { Run(ClipCommand::LevelVolume); };
	AddNote(Tr(L"Makes every sound clip on the timeline equally loud. It changes their volume, not the loudness inside a clip."));
	AddDivider();
	AddToggle(Tr(L"Enhance voice"), Tr(L"Makes speech clearer and evens out its loudness."), settings.isVoiceEnhanced, [](ClipSettings& changed, bool isOn) { changed.isVoiceEnhanced = isOn; });
	AddDivider();
	AddToggle(Tr(L"Reduce noise"), Tr(L"Takes away steady noise such as wind or a fan."), settings.isNoiseReduced, [](ClipSettings& changed, bool isOn) { changed.isNoiseReduced = isOn; });
	AddDivider();
	bool isStereo = context.channelCount >= 2;
	AddChoice(Tr(L"Separate the voice"), GetNames(GetVoiceSeparationName), (int)settings.separation, [](ClipSettings& changed, int index) { changed.separation = (VoiceSeparation)index; }).isEnabled = isStereo;
	AddNote(isStereo ? Tr(L"Works with stereo sound whose voice is in the middle, like most songs and films.") : Tr(L"This needs stereo sound, the clip is mono."));
	AddChoice(Tr(L"Channels"), GetNames(GetSoundChannelsName), (int)settings.channels, [](ClipSettings& changed, int index) { changed.channels = (SoundChannels)index; }).isEnabled = isStereo;
}

void QuickCut::EditorClipPanel::AddVoiceRows()
{
	if (context.hasSound == false)
	{
		AddNote(Tr(L"This clip has no sound."));
		return;
	}

	PropertyRow& row = AddRow(PropertyRowKind::Tiles, L"");
	row.accessibleName = Tr(L"Voice");
	row.selectedIndex = (int)settings.voice;
	for (int i = 0; i < (int)VoiceEffect::Count; i++)
	{
		row.tiles.push_back({ Tr(GetVoiceEffectName((VoiceEffect)i)), [i](Graphics& graphics, const Rect& area, Color background, float)
		{
			if (i == 0)
			{
				PaintNoneTile(graphics, area, background);
				return;
			}

			/* A wave that looks a bit like the voice sounds. */
			static const float frequencies[(int)VoiceEffect::Count] = { 0, 6, 2, 9, 1.5f, 4, 5, 5, 3, 3, 1.2f, 4 };
			VoiceEffect effect = (VoiceEffect)i;
			std::vector<Point> points;
			for (int x = 0; x <= 40; x++)
			{
				float part = x / 40.0f;
				float height = std::sin(part * frequencies[i] * 6.2831853f);
				if (effect == VoiceEffect::Robot || effect == VoiceEffect::Megaphone)
					height = height > 0.0f ? 0.8f : -0.8f;
				else if (effect == VoiceEffect::Echo || effect == VoiceEffect::Hall)
					height *= effect == VoiceEffect::Echo ? 1.0f - std::fmod(part * 3.0f, 1.0f) : 1.0f - part;
				else if (effect == VoiceEffect::Vibrato)
					height = std::sin(part * 25.0f + std::sin(part * 12.0f) * 3.0f);
				else
					height *= std::sin(part * 3.14159265f);
				points.push_back(Point(area.x + 9.0f + part * (area.width - 18.0f), area.y + area.height * 0.5f - height * area.height * 0.26f));
			}
			graphics.DrawLines(Rendering::Compose(Theme::GetPalette().accentTextPrimary, background), points, 1.6f);
		} });
	}
	row.onChosen = [this](int index) { Change(L"voice", [index](ClipSettings& changed) { changed.voice = (VoiceEffect)index; }); };
}

void QuickCut::EditorClipPanel::AddSpeedRows()
{
	bool isCurved = settings.speedCurve != SpeedCurve::None;
	PropertyRow& speed = AddValueSlider(Tr(L"Speed"), settings.speed, 0.1f, 10.0f, 1.0f, 2, L"x", [](ClipSettings& changed, float value) { changed.speed = value; });
	speed.ticks = { 0.1f, 1.0f, 2.0f, 5.0f, 10.0f };
	speed.numbers.front().step = 0.1f;
	speed.isEnabled = isCurved == false;

	PropertyRow& duration = AddRow(PropertyRowKind::Numbers, Tr(L"Duration"));
	duration.isEnabled = isCurved == false;
	PropertyNumber number;
	number.value = (float)context.durationSeconds;
	number.minimum = (float)(context.sourceSeconds / 10.0);
	number.maximum = (float)(context.sourceSeconds * 10.0);
	number.step = 0.1f;
	number.decimalPlaces = 1;
	number.unit = Tr(L" s");
	number.onChanged = [this](float value) { Change(L"duration", [this, value](ClipSettings& changed) { changed.speed = std::max(0.1f, std::min(10.0f, (float)(context.sourceSeconds / std::max(0.01f, value)))); }); };
	duration.numbers.push_back(number);

	if (isCurved)
		AddNote(Tr(L"A speed curve is used, see the page beside this one."));
	else if (context.hasSound)
		AddToggle(Tr(L"Change the pitch of the sound"), Tr(L"Faster sounds higher, slower sounds lower."), settings.isPitchChanged, [](ClipSettings& changed, bool isOn) { changed.isPitchChanged = isOn; });
	if (context.kind != ClipKind::Video)
		return;

	AddDivider();
	bool isSlow = isCurved || settings.speed < 0.95f;
	AddChoice(Tr(L"Smooth slow motion"), GetNames(GetSlowMotionName), (int)settings.slowMotion, [](ClipSettings& changed, int index) { changed.slowMotion = (SlowMotion)index; }).isEnabled = isSlow;
	if (isSlow == false)
		AddNote(Tr(L"Only for clips that are slower than normal."));
	else if (settings.slowMotion == SlowMotion::Flow)
		AddNote(Tr(L"The player blends the frames, the optical flow is only calculated for the exported video."));
}

void QuickCut::EditorClipPanel::AddSpeedCurveRows()
{
	PropertyRow& row = AddRow(PropertyRowKind::Tiles, L"");
	row.accessibleName = Tr(L"Speed curve");
	row.selectedIndex = (int)settings.speedCurve;
	for (int i = 0; i < (int)SpeedCurve::Count; i++)
	{
		row.tiles.push_back({ Tr(GetSpeedCurveName((SpeedCurve)i)), [i](Graphics& graphics, const Rect& area, Color background, float)
		{
			if (i == 0)
			{
				PaintNoneTile(graphics, area, background);
				return;
			}

			Color line = Rendering::Compose(Theme::GetPalette().controlStrongStrokeDisabled, background);
			graphics.FillRectangle(line, Rect(area.x + 6.0f, area.y + area.height * 0.5f, area.width - 12.0f, 1.0f));
			CurvePoints points = GetSpeedCurvePoints((SpeedCurve)i);
			if ((SpeedCurve)i == SpeedCurve::Custom)
				points = { { 0.0f, 0.4f }, { 0.3f, 0.7f }, { 0.6f, 0.35f }, { 1.0f, 0.6f } };
			std::vector<Point> shape;
			for (int x = 0; x <= 40; x++)
				shape.push_back(Point(area.x + 8.0f + (area.width - 16.0f) * x / 40.0f, area.y + area.height * (0.88f - 0.76f * GetCurveValue(points, x / 40.0f))));
			graphics.DrawLines(Color::FromArgb(255, 240, 196, 40), shape, 1.8f);
		} });
	}
	row.onChosen = [this](int index)
	{
		Change(L"speed curve", [index](ClipSettings& changed)
		{
			/* "Custom" goes on with the curve that's there. */
			if ((SpeedCurve)index != SpeedCurve::Custom || changed.speedPoints.empty())
				changed.speedPoints = index == 0 ? CurvePoints() : GetSpeedCurvePoints((SpeedCurve)index);
			changed.speedCurve = (SpeedCurve)index;
		});
	};
	if (settings.speedCurve == SpeedCurve::None)
		return;

	ClipTimeMap map(settings, context.sourceSeconds);
	wchar_t text[96] = {};
	swprintf(text, 96, Tr(L"Duration: %.1f s, before %.1f s").c_str(), map.GetDuration(), context.sourceSeconds);
	AddNote(text);
	PropertyRow& curve = AddRow(PropertyRowKind::Curve, L"");
	curve.accessibleName = Tr(L"Speed curve");
	curve.isSpeedCurve = true;
	curve.points = settings.speedPoints.empty() ? GetSpeedCurvePoints(settings.speedCurve) : settings.speedPoints;
	curve.curveColor = Color::FromArgb(255, 240, 196, 40);
	curve.marker = (float)(map.ToSource(context.localSeconds) / std::max(0.01, context.sourceSeconds));
	curve.onCurveChanged = [this](const CurvePoints& points) { Change(L"speed points", [&points](ClipSettings& changed) { changed.speedPoints = points; }); };
	AddNote(Tr(L"Drag the points, click to add one, double-click to remove it."));
}

void QuickCut::EditorClipPanel::AddAnimationRows(ClipAnimationKind kind)
{
	const bool isCombo = kind == ClipAnimationKind::Combo;
	const int slot = isCombo ? 2 : (int)kind;
	const std::vector<ClipAnimationInfo>& animations = GetClipAnimations(kind);
	std::vector<std::wstring> categories;
	for (const wchar_t* name : GetClipAnimationCategories())
		categories.push_back(Tr(name));
	PropertyRow& search = AddRow(PropertyRowKind::Text, L"");
	search.accessibleName = Tr(L"Search animations");
	search.text = animationSearch;
	search.placeholder = Tr(L"Search animations");
	search.onTextChanged = [this](const std::wstring& text)
	{
		animationSearch = text;
		UpdateRows(true);
	};
	PropertyRow& filter = AddRow(PropertyRowKind::Choice, L"");
	filter.accessibleName = Tr(L"Category");
	filter.options = categories;
	filter.selectedIndex = animationCategory;
	filter.onChosen = [this](int index)
	{
		animationCategory = index;
		UpdateRows(false);
	};

	/* A combo is in both the In and the Out slot at once, and only then one of its tiles is chosen. */
	int selectedAnimation = isCombo
		? (settings.animations[0] == settings.animations[1] ? settings.animations[0] : -1)
		: settings.animations[slot];

	/* The length stays in sight below the tiles. */
	auto addDuration = [this](int secondsSlot, const std::wstring& name)
	{
		float longest = (float)std::max(0.2, std::min(10.0, context.durationSeconds));
		AddValueSlider(name, settings.animationSeconds[secondsSlot], 0.1f, longest, 0.5f, 1, Tr(L" s"), [secondsSlot](ClipSettings& changed, float value) { changed.animationSeconds[secondsSlot] = value; });
		pinnedRows.push_back(rows.back());
		rows.pop_back();
	};
	if (isCombo)
	{
		if (selectedAnimation > 0)
		{
			addDuration(0, Tr(L"In duration"));
			addDuration(1, Tr(L"Out duration"));
		}
	}
	else if (settings.animations[slot] > 0)
		addDuration(slot, Tr(L"Duration"));

	/* Favorites come first in the list, without a group of their own. */
	std::set<int> favorites = GetAnimationFavorites();
	std::vector<int> shown = GetClipAnimationOrder(kind, animationCategory, favorites, animationSearch);
	PropertyRow& row = AddRow(PropertyRowKind::Tiles, L"");
	row.accessibleName = Tr(L"Animation");
	row.hasFavorites = true;
	for (int position = 0; position < (int)shown.size(); position++)
	{
		int i = shown[(size_t)position];
		if (i == selectedAnimation)
			row.selectedIndex = position;
		std::shared_ptr<Gdiplus::Bitmap> picture = context.thumbnail;
		PropertyTile tile;
		tile.name = GetClipAnimationDisplayName(i);
		tile.isFavorite = favorites.count(i) > 0;
		tile.paint = [i, kind, picture](Graphics& graphics, const Rect& area, Color background, float hoverSeconds)
		{
			if (i == 0)
			{
				PaintNoneTile(graphics, area, background);
				return;
			}

			if (kind == ClipAnimationKind::Combo)
			{
				AnimationState state;
				if (hoverSeconds < 0.0f)
				{
					state = GetAnimationPart(ClipAnimationKind::In, i, 0.38f);
					PaintAnimationStillTile(graphics, area, picture, kind, i, state);
					return;
				}
				/* First the entrance, a short rest, then the exit backwards, then a short rest. */
				float time = std::fmod(hoverSeconds, 2.6f);
				if (time < 1.0f)
					state = GetAnimationPart(ClipAnimationKind::In, i, time);
				else if (time >= 1.3f && time < 2.3f)
					state = GetAnimationPart(ClipAnimationKind::Out, i, 1.0f - (time - 1.3f));
				PaintAnimationTile(graphics, area, picture, state);
				return;
			}

			/* A still tile shows a moment in the middle, the pointer lets it run. */
			if (hoverSeconds < 0.0f)
			{
				PaintAnimationStillTile(graphics, area, picture, kind, i, GetAnimationPart(kind, i, 0.38f));
				return;
			}
			float part = std::min(1.0f, std::fmod(hoverSeconds, 1.4f));
			if (kind == ClipAnimationKind::Out)
				part = 1.0f - part;
			PaintAnimationTile(graphics, area, picture, GetAnimationPart(kind, i, part));
		};
		row.tiles.push_back(std::move(tile));
	}
	row.onChosen = [this, kind, slot, isCombo, shown](int index)
	{
		if (index < 0 || index >= (int)shown.size())
			return;

		int animation = shown[(size_t)index];
		if (isCombo)
		{
			Change(L"animation", [animation](ClipSettings& changed)
			{
				changed.animations[0] = animation;
				changed.animations[1] = animation;
				changed.animations[2] = 0;
			});
		}
		else
			Change(L"animation", [slot, animation](ClipSettings& changed) { changed.animations[slot] = animation; });

		/* The playhead goes to where the animation is seen. */
		if (animation > 0 && onSeek)
		{
			if (kind == ClipAnimationKind::Out)
			{
				double length = std::min((double)settings.animationSeconds[1], context.durationSeconds);
				onSeek(context.durationSeconds - length * 0.4);
			}
			else
			{
				double length = std::min((double)settings.animationSeconds[0], context.durationSeconds);
				onSeek(length * 0.4);
			}
		}
	};
	row.onFavoriteChanged = [this, shown](int index, bool isFavorite)
	{
		if (index < 0 || index >= (int)shown.size())
			return;
		SetAnimationFavorite(shown[(size_t)index], isFavorite);
		UpdateRows(false);
	};
	if (animationSearch.empty() == false && shown.size() < 2 && IsClipAnimationFound(0, animationSearch) == false)
		AddNote(Tr(L"Nothing was found."));
}

void QuickCut::EditorClipPanel::AddTrackingRows()
{
	AddHeader(Tr(L"Follow an object"), &ClipSettings::isTracked, {}, nullptr).isExpandable = false;
	bool isRunning = context.taskProgress >= 0.0f;
	if (settings.isTracked == false)
	{
		AddNote(Tr(L"The picture moves so that a person or an object stays in the middle."));
		return;
	}

	AddNote(settings.track == nullptr ? Tr(L"Drag the frame in the player onto the object and choose how large it is, then start.") : Tr(L"The object is followed. Move the frame and start again to follow something else."));
	AddValueSlider(Tr(L"Size of the frame"), settings.trackSize * 100.0f, 5.0f, 80.0f, 25.0f, 0, L"%", [](ClipSettings& changed, float value) { changed.trackSize = value / 100.0f; }).isEnabled = isRunning == false;
	PropertyRow& start = AddRow(PropertyRowKind::Command, isRunning ? Tr(L"Cancel") : settings.track == nullptr ? Tr(L"Start tracking") : Tr(L"Track again"));
	start.progress = context.taskProgress;
	start.onChosen = [this, isRunning](int) { Run(isRunning ? ClipCommand::CancelTask : ClipCommand::Track); };

	AddDivider();
	AddValueSlider(Tr(L"Zoom"), settings.trackZoom * 100.0f, 100.0f, 600.0f, 150.0f, 0, L"%", [](ClipSettings& changed, float value) { changed.trackZoom = value / 100.0f; });
	AddNote(Tr(L"With more zoom the picture can move further without showing its edges."));
	AddRow(PropertyRowKind::Command, Tr(L"Keep the subject visible")).onChosen = [this](int) { Run(ClipCommand::Reframe); };
	if (settings.track != nullptr)
		AddRow(PropertyRowKind::Command, Tr(L"Remove the tracking")).onChosen = [this](int) { Change(L"track", [](ClipSettings& changed) { changed.track = nullptr; }); };
}

/* Every applied effect has a section of its own here: it can be opened, its strength changed and animated, reset or taken off. */
void QuickCut::EditorClipPanel::AddEffectRows()
{
	if (look.effects.empty())
	{
		AddNote(Tr(L"No active effects yet"));
		AddNote(Tr(L"Choose effects on the Effects tab, then set them up here."));
		return;
	}

	bool hasBeat = std::any_of(look.effects.begin(), look.effects.end(), [](LookEffect effect) { return IsBeatEffect(effect); });
	if (hasBeat)
	{
		PropertyRow& music = AddRow(PropertyRowKind::Toggle, Tr(L"Follow the music"));
		music.isChecked = look.isOnMusic;
		music.hint = Tr(L"The effects on the beat follow the music of the clip.");
		if (look.isOnMusic && (look.musicSpeed != 1.0f || look.musicStart != 0.0f))
			music.hint += L" (" + std::to_wstring((int)std::lround(120.0f * look.musicSpeed)) + L" " + Tr(L"beats a minute") + L")";
		music.onChecked = [this](bool isOn) { ChangeLook(L"music", [isOn](ClipLook& changed) { changed.isOnMusic = isOn; }); };
		AddDivider();
	}

	for (LookEffect effect : look.effects)
	{
		std::wstring name = Tr(GetLookEffectName(effect));
		PropertyRow& header = AddSection(name);
		header.onReset = [this, effect, name]()
		{
			ChangeLook(name + L" reset", [effect](ClipLook& changed)
			{
				changed.effectKeys.RemoveTrack((int)effect);
				changed.effectStrengths[(size_t)effect] = 0.6f;
			});
		};
		if (header.isExpanded)
		{
			AddEffectStrength(effect);
			PropertyRow& remove = AddRow(PropertyRowKind::Command, Tr(L"Remove effect"));
			remove.onChosen = [this, effect](int)
			{
				ChangeLook(L"remove effect", [effect](ClipLook& changed)
				{
					auto found = std::find(changed.effects.begin(), changed.effects.end(), effect);
					if (found != changed.effects.end())
						changed.effects.erase(found);
					changed.effectKeys.RemoveTrack((int)effect);
				});
			};
		}
		AddDivider();
	}
}

/* The strength of one effect, with keyframes of its own. */
void QuickCut::EditorClipPanel::AddEffectStrength(LookEffect effect)
{
	double local = context.localSeconds;
	float strength = look.GetStrength(effect, local);
	PropertyRow& row = AddRow(PropertyRowKind::Slider, Tr(L"Strength"));
	row.numbers.push_back(CreatePlainNumber(strength * 100.0f, 0.0f, 100.0f, 60.0f, 0, L"%", [this, effect](float value)
	{
		ChangeLook(L"effect strength", [this, effect, value](ClipLook& changed) { changed.SetStrength(effect, context.localSeconds, value / 100.0f); });
	}));

	row.isAnimatable = true;
	bool hasTrack = look.effectKeys.HasTrack((int)effect);
	bool hasKey = look.effectKeys.HasKeyframe((int)effect, local);
	row.keyState = hasTrack == false ? PropertyKeyState::None : hasKey ? PropertyKeyState::On : PropertyKeyState::Between;
	row.hasPreviousKey = look.effectKeys.FindNeighbor({ (int)effect }, local, -1) >= 0.0;
	row.hasNextKey = look.effectKeys.FindNeighbor({ (int)effect }, local, 1) >= 0.0;
	row.onKeyToggled = [this, effect]()
	{
		ChangeLook(L"effect keyframe", [this, effect](ClipLook& changed)
		{
			double local = context.localSeconds;
			float strength = changed.GetStrength(effect, local);
			if (changed.effectKeys.HasKeyframe((int)effect, local))
				changed.effectKeys.Remove((int)effect, local);
			else
				changed.effectKeys.Set((int)effect, local, strength);
			if (changed.effectKeys.HasTrack((int)effect) == false)
				changed.effectStrengths[(size_t)effect] = strength;
		});
	};
	row.onKeyStep = [this, effect](int direction)
	{
		double target = look.effectKeys.FindNeighbor({ (int)effect }, context.localSeconds, direction);
		if (target >= 0.0 && onSeek)
			onSeek(target);
	};
}

void QuickCut::EditorClipPanel::AddColorRows()
{
	PropertyRow& automatic = AddHeader(Tr(L"Auto adjust"), &ClipSettings::isAutoColored, { ClipProperty::AutoStrength }, nullptr);
	automatic.onChecked = [this](bool isChecked)
	{
		if (isChecked)
			Run(ClipCommand::FindColors);
		else
			Change(L"auto", [](ClipSettings& changed) { changed.isAutoColored = false; });
	};
	if (automatic.isExpanded)
		AddSlider(ClipProperty::AutoStrength, settings.isAutoColored);
	AddDivider();

	PropertyRow& match = AddHeader(Tr(L"Match the colors"), &ClipSettings::isMatched, { ClipProperty::MatchStrength }, nullptr);
	bool canMatch = context.otherClips.empty() == false;
	match.isEnabled = canMatch;
	match.onChecked = [this](bool isChecked)
	{
		if (isChecked)
			Run(ClipCommand::MatchColors, context.otherClips.front().first);
		else
			Change(L"match", [](ClipSettings& changed) { changed.isMatched = false; });
	};
	if (match.isExpanded)
	{
		PropertyRow& clip = AddRow(PropertyRowKind::Choice, Tr(L"Clip to match"));
		clip.isEnabled = settings.isMatched;
		clip.text = canMatch ? settings.matchName : Tr(L"There's no other clip");
		for (const std::pair<int, std::wstring>& other : context.otherClips)
			clip.options.push_back(other.second);
		std::vector<std::pair<int, std::wstring>> others = context.otherClips;
		clip.onChosen = [this, others](int index) { changeCount++; Run(ClipCommand::MatchColors, others[(size_t)index].first); };
		AddSlider(ClipProperty::MatchStrength, settings.isMatched);
	}
	AddDivider();

	if (AddHeader(Tr(L"LUT"), &ClipSettings::isLutUsed, { ClipProperty::LutStrength }, [](ClipSettings& changed) { changed.lut = nullptr; changed.isSkinProtected = false; }).isExpanded)
	{
		bool hasLut = settings.lut != nullptr;
		PropertyRow& file = AddRow(PropertyRowKind::Choice, Tr(L"Name"));
		file.isEnabled = settings.isLutUsed;
		file.options = { Tr(L"None"), Tr(L"Open a .cube file...") };
		file.selectedIndex = hasLut ? -1 : 0;
		file.text = hasLut ? settings.lut->name : L"";
		file.onChosen = [this](int index)
		{
			changeCount++;
			if (index == 1)
				Run(ClipCommand::ChooseLut);
			else
				Change(L"lut", [](ClipSettings& changed) { changed.lut = nullptr; });
		};
		AddSlider(ClipProperty::LutStrength, settings.isLutUsed && hasLut);
		AddToggle(Tr(L"Protect skin tones"), Tr(L"Keeps the color of skin more natural."), settings.isSkinProtected, [](ClipSettings& changed, bool isOn) { changed.isSkinProtected = isOn; }).isEnabled = settings.isLutUsed && hasLut;
	}
	AddDivider();

	if (AddHeader(Tr(L"Adjust"), &ClipSettings::isAdjusted, GetRange(ClipProperty::Temperature, ClipProperty::Vignette), nullptr).isExpanded == false)
		return;

	for (ClipProperty property : GetRange(ClipProperty::Temperature, ClipProperty::Vignette))
	{
		if (property == ClipProperty::Exposure || property == ClipProperty::Sharpness)
			AddDivider();
		PropertyRow& row = AddSlider(property, settings.isAdjusted);
		if (property == ClipProperty::Temperature)
			row.gradient = { Color::FromArgb(255, 40, 90, 235), Color::FromArgb(255, 140, 140, 140), Color::FromArgb(255, 245, 205, 40) };
		else if (property == ClipProperty::Tint)
			row.gradient = { Color::FromArgb(255, 40, 170, 50), Color::FromArgb(255, 140, 140, 140), Color::FromArgb(255, 220, 40, 200) };
		else if (property == ClipProperty::Saturation)
			row.gradient = { Color::FromArgb(255, 110, 110, 110), Color::FromArgb(255, 170, 90, 90), Color::FromArgb(255, 235, 40, 40) };
	}
}

void QuickCut::EditorClipPanel::AddHslRows()
{
	std::vector<ClipProperty> all = GetRange(ClipProperty::HueFirst, Next(ClipProperty::ColorBrightnessFirst, 7));
	AddHeader(Tr(L"Single colors"), &ClipSettings::isHslUsed, all, nullptr).isExpandable = false;
	PropertyRow& colors = AddRow(PropertyRowKind::Swatches, L"");
	colors.accessibleName = Tr(L"Color");
	colors.isEnabled = settings.isHslUsed;
	colors.hasPicker = true;
	colors.isPicking = context.isPicking;
	colors.swatches = GetHueColors();
	colors.selectedIndex = hueIndex;
	colors.options = { Tr(L"Red"), Tr(L"Orange"), Tr(L"Yellow"), Tr(L"Green"), Tr(L"Cyan"), Tr(L"Blue"), Tr(L"Purple"), Tr(L"Pink") };
	colors.onChosen = [this](int index)
	{
		if (index < 0)
		{
			Run(ClipCommand::PickHue);
			return;
		}
		hueIndex = index;
		UpdateRows(false);
	};

	const std::vector<Color>& hues = GetHueColors();
	Color color = hues[(size_t)hueIndex];
	AddSlider(Next(ClipProperty::HueFirst, hueIndex), settings.isHslUsed).gradient = { hues[(size_t)(hueIndex + 7) % 8], color, hues[(size_t)(hueIndex + 1) % 8] };
	AddSlider(Next(ClipProperty::ColorSaturationFirst, hueIndex), settings.isHslUsed).gradient = { Color::FromArgb(255, 128, 128, 128), color };
	AddSlider(Next(ClipProperty::ColorBrightnessFirst, hueIndex), settings.isHslUsed).gradient = { Color::FromArgb(255, 20, 20, 20), color, Color::FromArgb(255, 245, 245, 245) };
}

void QuickCut::EditorClipPanel::AddCurveRows()
{
	AddHeader(Tr(L"Curves"), &ClipSettings::areCurvesUsed, {}, [this](ClipSettings& changed) { changed.curves[curveIndex].clear(); }).isExpandable = false;
	static const Color colors[4] = { Color::FromArgb(255, 170, 170, 170), Color::FromArgb(255, 235, 70, 70), Color::FromArgb(255, 60, 200, 80), Color::FromArgb(255, 70, 130, 245) };
	PropertyRow& channels = AddRow(PropertyRowKind::Swatches, L"");
	channels.accessibleName = Tr(L"Channel");
	channels.isEnabled = settings.areCurvesUsed;
	channels.swatches = { colors[0], colors[1], colors[2], colors[3] };
	channels.selectedIndex = curveIndex;
	channels.options = { Tr(L"Brightness"), Tr(L"Red"), Tr(L"Green"), Tr(L"Blue") };
	channels.onChosen = [this](int index)
	{
		curveIndex = std::max(0, index);
		UpdateRows(false);
	};

	PropertyRow& curve = AddRow(PropertyRowKind::Curve, L"");
	curve.accessibleName = Tr(L"Curve");
	curve.isEnabled = settings.areCurvesUsed;
	curve.points = settings.curves[curveIndex].empty() ? CurvePoints{ { 0.0f, 0.0f }, { 1.0f, 1.0f } } : settings.curves[curveIndex];
	curve.curveColor = colors[curveIndex];
	curve.onCurveChanged = [this](const CurvePoints& points) { Change(L"curve", [this, &points](ClipSettings& changed) { changed.curves[curveIndex] = points; }); };
	AddNote(Tr(L"Drag the points, click to add one, double-click to remove it."));
}




void QuickCut::EditorClipPanel::BuildRows()
{
	ClipPage page = GetPage();
	switch (page)
	{
		case ClipPage::Basic: AddBasicRows(); break;
		case ClipPage::Cutout: AddCutoutRows(); break;
		case ClipPage::Mask: AddMaskRows(false); break;
		case ClipPage::Retouch: AddRetouchRows(); break;
		case ClipPage::Sound: AddSoundRows(); break;
		case ClipPage::Voice: AddVoiceRows(); break;
		case ClipPage::Speed: AddSpeedRows(); break;
		case ClipPage::SpeedCurve: AddSpeedCurveRows(); break;
		case ClipPage::AnimationIn: AddAnimationRows(ClipAnimationKind::In); break;
		case ClipPage::AnimationOut: AddAnimationRows(ClipAnimationKind::Out); break;
		case ClipPage::AnimationCombo: AddAnimationRows(ClipAnimationKind::Combo); break;
		case ClipPage::Tracking: AddTrackingRows(); break;
		case ClipPage::Effects: AddEffectRows(); break;
		case ClipPage::Colors: AddColorRows(); break;
		case ClipPage::Hsl: AddHslRows(); break;
		case ClipPage::Curves: AddCurveRows(); break;
		default: AddMaskRows(true); break;
	}

	bool isColorPage = page >= ClipPage::Colors;
	applyButton->visible = isColorPage;
	presetButton->visible = isColorPage;
	resetButton->visible = page == ClipPage::Speed || page == ClipPage::SpeedCurve;
	applyButton->SetText(Tr(L"Apply to all"));
	presetButton->SetText(Tr(L"Presets"));
	resetButton->SetText(Tr(L"Reset"));
}
