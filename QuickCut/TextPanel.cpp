#include "TextPanel.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

#include "Controls/Menus.h"
#include "Core/Window.h"
#include "Editor.h"
#include "TextRenderer.h"






namespace QuickCut
{
	static std::wstring ToLowerCase(std::wstring text)
	{
		for (wchar_t& character : text)
			character = (wchar_t)std::towlower(character);
		return text;
	}

	/* A few letters the way the renderer paints them, in the middle of a tile. */
	static void PaintSample(Graphics& graphics, const Rect& area, const TimelineItem& sample, double seconds)
	{
		PaintTimelineItem(*graphics.Native(), sample, area, seconds);
	}

	static TimelineItem CreateSample(const std::wstring& text, float size)
	{
		TimelineItem sample;
		sample.text = text;
		sample.size = size;
		sample.durationSeconds = 1.0;
		return sample;
	}

	/* Dark enough for white letters in both themes. */
	static void PaintSampleBackground(Graphics& graphics, const Rect& area)
	{
		graphics.FillLinearGradient(area, Color::FromArgb(255, 70, 76, 92), Color::FromArgb(255, 46, 50, 62), true);
	}

	static int CALLBACK CollectFont(const LOGFONTW* font, const TEXTMETRICW*, DWORD, LPARAM parameter)
	{
		std::wstring name = font->lfFaceName;
		if (name.empty() == false && name[0] != L'@')
			((std::vector<std::wstring>*)parameter)->push_back(name);
		return 1;
	}

	/* Fonts that only have symbols would make the program unreadable. */
	static int CALLBACK CollectLetterFont(const LOGFONTW* font, const TEXTMETRICW* metrics, DWORD type, LPARAM parameter)
	{
		return font->lfCharSet == SYMBOL_CHARSET ? 1 : CollectFont(font, metrics, type, parameter);
	}

	static std::vector<std::wstring> CollectFonts(FONTENUMPROCW collect)
	{
		std::vector<std::wstring> names;
		LOGFONTW wanted = {};
		wanted.lfCharSet = DEFAULT_CHARSET;
		HDC screen = GetDC(nullptr);
		EnumFontFamiliesExW(screen, &wanted, collect, (LPARAM)&names, 0);
		ReleaseDC(nullptr, screen);
		std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) { return ToLowerCase(a) < ToLowerCase(b); });
		names.erase(std::unique(names.begin(), names.end()), names.end());
		return names;
	}




	/* The rows of the font popup. */
	class EditorFontList : public EditorScrollView
	{
	private:
		static constexpr float rowHeight = 34.0f;

		std::vector<std::wstring> names;
		int hotIndex = -1;

		int RowAt(Point point) const
		{
			int row = (int)std::floor((point.y + scrollY) / rowHeight);
			return row >= 0 && row < (int)names.size() && point.x < bounds.width - scrollBarRoom ? row : -1;
		}


	public:
		std::wstring selected;
		std::wstring defaultFont; // Empty = the fonts are for a text in the video.
		std::function<void(const std::wstring&)> onChosen;
		std::function<void(const std::wstring&)> onHovered;


		EditorFontList()
		{
			focusable = true;
			navigatesParts = true;
		}

		void Describe(AccessibleElement& element) const override
		{
			element.role = AccessibleRole::List;
			element.name = Tr(L"Font");
		}

		/* The first row stands for no choice at all. */
		std::wstring GetRowText(size_t index) const
		{
			if (names[index].empty() == false)
				return names[index];
			return defaultFont.empty() ? Tr(L"System") : Tr(L"Default") + L" (" + defaultFont + L")";
		}

		void SetHot(int index)
		{
			if (index == hotIndex)
				return;

			hotIndex = index;
			Invalidate();
			if (onHovered)
				onHovered(index >= 0 ? names[(size_t)index] : selected);
		}

		int GetAccessiblePartCount() const override
		{
			return (int)names.size();
		}

		void DescribePart(int part, AccessibleElement& element) const override
		{
			element.role = AccessibleRole::ListItem;
			element.name = GetRowText((size_t)part);
			element.canClick = true;
			element.selectState = names[(size_t)part] == selected ? 1 : 0;
			element.position = part + 1;
			element.count = (int)names.size();
			element.bounds = Rect(0.0f, part * rowHeight - scrollY, bounds.width - scrollBarRoom, rowHeight);
		}

		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override
		{
			ShowRange(part * rowHeight, (part + 1) * rowHeight);
			EditorScrollView::UseAccessible(part, action, text, number);
		}

		void SetFilter(const std::wstring& filter)
		{
			names.clear();
			std::wstring wanted = ToLowerCase(filter);
			names.push_back(L"");
			if (ToLowerCase(GetRowText(0)).find(wanted) == std::wstring::npos)
				names.clear();
			for (const std::wstring& name : defaultFont.empty() ? GetFontFamilies() : GetProgramFonts())
			{
				if (ToLowerCase(name).find(wanted) != std::wstring::npos)
					names.push_back(name);
			}
			contentHeight = names.size() * rowHeight;
			hotIndex = -1;
			SetScroll(0.0f);
			UpdateScroll();
			for (size_t i = 0; i < names.size() && filter.empty(); i++)
			{
				if (names[i] == selected)
					SetScroll(i * rowHeight - bounds.height * 0.4f);
			}
			Invalidate();
		}

		void OnPaint(Graphics& graphics) override
		{
			const Palette& palette = GetPalette();
			Color surface = GetParentSurfaceColor();
			graphics.PushClip(GetLocalBounds());
			for (int i = std::max(0, (int)(scrollY / rowHeight)); i < (int)names.size() && i * rowHeight - scrollY < bounds.height; i++)
			{
				Rect row(0.0f, i * rowHeight - scrollY, bounds.width - scrollBarRoom, rowHeight);
				bool isSelected = names[(size_t)i] == selected;
				Color fill = isSelected || i == hotIndex ? Rendering::Compose(palette.subtleFillSecondary, surface) : surface;
				if (isSelected || i == hotIndex)
					graphics.FillRoundedRectangle(fill, row.Inflate(-2.0f, -1.0f), 4.0f);
				if (isSelected)
					graphics.FillRoundedRectangle(palette.accentDefault, Rect(row.x + 2.0f, row.y + 9.0f, 3.0f, rowHeight - 18.0f), 1.5f);

				Font font = Typography::GetFont(TextStyle::Body);
				font.family = names[(size_t)i].empty() ? defaultFont : names[(size_t)i];
				graphics.DrawText(GetRowText((size_t)i), font, Rect(row.x + 12.0f, row.y, row.width - 16.0f, row.height), Rendering::Compose(palette.textPrimary, fill), fill);
			}
			graphics.PopClip();
			if (names.empty())
				graphics.DrawText(Tr(L"Nothing was found."), Typography::GetFont(TextStyle::Body), Rect(12.0f, 0.0f, bounds.width - 24.0f, 40.0f), Rendering::Compose(palette.textSecondary, surface), surface);
		}

		void OnMouseMove(const MouseEventArgs& e) override
		{
			SetHot(RowAt(e.location));
			cursor = hotIndex >= 0 ? CursorType::Hand : CursorType::Arrow;
		}

		void OnMouseLeave() override
		{
			SetHot(-1);
		}

		bool OnMouseDown(const MouseEventArgs& e) override
		{
			return e.button == 1;
		}

		void OnMouseUp(const MouseEventArgs& e) override
		{
			int row = e.button == 1 ? RowAt(e.location) : -1;
			if (row >= 0 && onChosen)
			{
				std::function<void(const std::wstring&)> notify = onChosen; // The popup is gone after that.
				std::wstring name = names[(size_t)row];
				notify(name);
			}
		}
	};
}

const std::vector<std::wstring>& QuickCut::GetFontFamilies()
{
	static const std::vector<std::wstring> families = CollectFonts(CollectFont);
	return families;
}

/* GDI+ draws the program, it doesn't know every font Windows has. */
const std::vector<std::wstring>& QuickCut::GetProgramFonts()
{
	static const std::vector<std::wstring> families = []()
	{
		std::vector<std::wstring> names = CollectFonts(CollectLetterFont);
		names.erase(std::remove_if(names.begin(), names.end(), [](const std::wstring& name)
		{
			Gdiplus::FontFamily family(name.c_str());
			return family.IsAvailable() == FALSE || family.IsStyleAvailable(Gdiplus::FontStyleRegular) == FALSE;
		}), names.end());
		return names;
	}();

	return families;
}

QuickCut::EditorFontPopup::EditorFontPopup(const std::wstring& selected, float width, const std::wstring& defaultFont)
{
	const float height = 330.0f;
	float left = ContentLeft() + 6.0f;
	float top = ContentTop() + 6.0f;
	TextBox* box = Add(std::make_unique<TextBox>());
	box->placeholder = Tr(L"Search");
	box->SetBounds(left, top, width - 12.0f, 32.0f);
	EditorFontList* list = Add(std::make_unique<EditorFontList>());
	list->SetBounds(left, top + 38.0f, width - 12.0f, height - 50.0f);
	list->selected = selected;
	list->defaultFont = defaultFont;
	list->onHovered = [this](const std::wstring& name)
	{
		if (onFontHovered)
			onFontHovered(name);
	};
	list->SetFilter(L"");
	box->onTextChanged = [box, list]() { list->SetFilter(box->GetText()); };
	list->onChosen = [this](const std::wstring& name)
	{
		std::function<void(const std::wstring&)> notify = onFontChosen;
		Window* owner = window;
		if (owner != nullptr)
			owner->ClosePopup(this);
		if (notify)
			notify(name);
	};
	SetBounds(0.0f, 0.0f, ContentLeft() * 2.0f + width, ContentTop() * 2.0f + height);
}




QuickCut::EditorTextPanel::EditorTextPanel()
{
	presetButton = AddFooterButton();
	presetButton->onClick = [this]() { Run(TextCommand::SavePreset); };
}

bool QuickCut::EditorTextPanel::HasText() const
{
	return item.kind == TimelineItemKind::Text || item.kind == TimelineItemKind::Subtitle;
}

std::vector<QuickCut::EditorTextPanel::TabInfo> QuickCut::EditorTextPanel::GetTabs() const
{
	TabInfo animation = { L"Animation", { { L"In", (int)TextPage::AnimationIn }, { L"Out", (int)TextPage::AnimationOut }, { L"Loop", (int)TextPage::AnimationLoop } } };
	TabInfo tracking = { L"Tracking", { { L"Tracking", (int)TextPage::Tracking } } };
	if (HasText() == false)
		return { { L"Sticker", { { L"Basic", (int)TextPage::Basic } } }, animation, tracking };

	std::vector<TabInfo> tabs = { { item.kind == TimelineItemKind::Subtitle ? L"Subtitle" : L"Text", { { L"Basic", (int)TextPage::Basic }, { L"Bubble", (int)TextPage::Bubble }, { L"Effects", (int)TextPage::Effects } } }, animation };
	if (item.kind == TimelineItemKind::Text)
		tabs.push_back(tracking);
	tabs.push_back({ L"Text to speech", { { L"Text to speech", (int)TextPage::Speech } } });
	return tabs;
}

QuickCut::TextPage QuickCut::EditorTextPanel::GetPage() const
{
	return (TextPage)GetPageNumber();
}

void QuickCut::EditorTextPanel::ShowPage(TextPage page)
{
	ShowPageNumber((int)page);
}

void QuickCut::EditorTextPanel::OnPageChanged()
{
	if (search.empty() == false)
	{
		search.clear();
		UpdateRows(true);
	}
	if (onPageChanged)
		onPageChanged();
}

const QuickCut::SpeechSettings& QuickCut::EditorTextPanel::GetSpeech() const
{
	return speech;
}

void QuickCut::EditorTextPanel::SetItem(const TimelineItem& newItem, const TextContext& newContext)
{
	TextPage page = GetPage();
	bool isOtherKind = newItem.kind != item.kind;
	bool isOther = newItem.id != item.id || isOtherKind;
	item = newItem;
	context = newContext;
	shown = item.At(std::max(item.startSeconds, std::min(item.GetEndSeconds(), context.seconds)));
	if (isOtherKind)
		KeepPage((int)page);
	UpdateRows(isOther);
}

int QuickCut::EditorTextPanel::GetItemId() const
{
	return item.id;
}

void QuickCut::EditorTextPanel::FocusText()
{
	ShowPage(TextPage::Basic);
	FocusTextRow();
}

void QuickCut::EditorTextPanel::Change(const std::wstring& name, const std::function<void(TimelineItem&)>& apply)
{
	TimelineItem changed = shown;
	apply(changed);
	if (onItemChanged)
		onItemChanged(L"item " + std::to_wstring(item.id) + L" " + name + L" " + std::to_wstring(changeCount), changed);
}

void QuickCut::EditorTextPanel::Run(TextCommand command)
{
	if (onCommand)
		onCommand(command);
}

void QuickCut::EditorTextPanel::BuildRows()
{
	switch (GetPage())
	{
		case TextPage::Basic:
			if (item.kind == TimelineItemKind::Subtitle)
			{
				PropertyRow& own = AddRow(PropertyRowKind::Toggle, Tr(L"Only this subtitle"));
				own.hint = Tr(L"It keeps a look of its own. Select several subtitles to change them together, for example everything one person says.");
				own.isChecked = item.hasOwnLook;
				own.onChecked = [this](bool isOn) { Change(L"own look", [isOn](TimelineItem& changed) { changed.hasOwnLook = isOn; }); };
				AddDivider();
			}
			if (HasText())
				AddFontRows();
			if (HasText())
				AddSpokenRows();
			AddTransformRows();
			if (HasText())
				AddDecorationRows();
			AddTimeRows();
			break;

		case TextPage::Bubble: AddBubbleRows(); break;
		case TextPage::Effects: AddEffectRows(); break;
		case TextPage::AnimationIn: AddAnimationRows(TextAnimationKind::In); break;
		case TextPage::AnimationOut: AddAnimationRows(TextAnimationKind::Out); break;
		case TextPage::AnimationLoop: AddAnimationRows(TextAnimationKind::Loop); break;
		case TextPage::Tracking: AddTrackingRows(); break;
		default: AddSpeechRows(); break;
	}
	presetButton->visible = HasText() && GetPage() < TextPage::Tracking;
	presetButton->SetText(Tr(L"Save as a preset"));
}




/* The buttons for keyframes. Subtitles share their look, so they don't move on their own. */
void QuickCut::EditorTextPanel::SetKeys(PropertyRow& row, const std::vector<ItemProperty>& properties)
{
	if (properties.empty() || item.kind == TimelineItemKind::Subtitle)
		return;

	double local = context.seconds - item.startSeconds;
	std::vector<int> indices;
	bool hasAny = false;
	bool hasAll = true;
	for (ItemProperty property : properties)
	{
		indices.push_back((int)property);
		hasAny = hasAny || item.keyframes.HasTrack((int)property);
		hasAll = hasAll && item.keyframes.HasKeyframe((int)property, local);
	}

	row.isAnimatable = true;
	row.keyState = hasAll ? PropertyKeyState::On : hasAny ? PropertyKeyState::Between : PropertyKeyState::None;
	row.hasPreviousKey = item.keyframes.FindNeighbor(indices, local, -1) >= 0.0;
	row.hasNextKey = item.keyframes.FindNeighbor(indices, local, 1) >= 0.0;
	row.onKeyToggled = [this, indices, hasAll, local]()
	{
		if (local < -0.001 || local > item.durationSeconds + 0.001)
			return;

		Change(L"keyframe", [&](TimelineItem& changed)
		{
			for (int index : indices)
			{
				if (hasAll)
					changed.keyframes.Remove(index, local);
				else if (changed.keyframes.HasKeyframe(index, local) == false)
					changed.keyframes.Set(index, local, changed.GetValue((ItemProperty)index));
			}
		});
	};
	row.onKeyStep = [this, indices, local](int direction)
	{
		double target = item.keyframes.FindNeighbor(indices, local, direction);
		if (target >= 0.0 && onSeek)
			onSeek(item.startSeconds + target);
	};
}

QuickCut::PropertyNumber QuickCut::EditorTextPanel::CreateNumber(ItemProperty property)
{
	const ItemPropertyInfo& info = GetItemPropertyInfo(property);
	PropertyNumber number = CreatePlainNumber(shown.GetValue(property) * info.factor + info.offset, info.minimum, info.maximum, info.defaultValue, info.decimalPlaces, info.unit, [this, property](float value)
	{
		const ItemPropertyInfo& changedInfo = GetItemPropertyInfo(property);
		Change(L"value " + std::to_wstring((int)property), [&](TimelineItem& changed) { changed.SetValue(property, (value - changedInfo.offset) / changedInfo.factor); });
	});
	number.step = info.step;
	return number;
}

QuickCut::PropertyRow& QuickCut::EditorTextPanel::AddHeader(const std::wstring& name, bool TextSettings::* flag, const std::vector<ItemProperty>& properties, const std::function<void(TimelineItem&)>& reset)
{
	PropertyRow& row = AddSection(name);
	if (flag != nullptr)
	{
		row.isCheckable = true;
		row.isChecked = item.textSettings.*flag;
		row.onChecked = [this, flag, name](bool isChecked)
		{
			Change(name + L" on", [&](TimelineItem& changed)
			{
				changed.textSettings.*flag = isChecked;
				changed.textSettings.preset = -1;
			});
		};
	}
	row.onReset = [this, properties, reset, name]()
	{
		Change(name + L" reset", [&](TimelineItem& changed)
		{
			for (ItemProperty property : properties)
			{
				const ItemPropertyInfo& info = GetItemPropertyInfo(property);
				changed.keyframes.RemoveTrack((int)property);
				changed.SetValue(property, (info.defaultValue - info.offset) / info.factor);
			}
			if (reset)
				reset(changed);
		});
	};
	if (row.isCheckable == false || row.isChecked)
		SetKeys(row, properties);
	return row;
}

QuickCut::PropertyRow& QuickCut::EditorTextPanel::AddSlider(ItemProperty property, bool isEnabled)
{
	PropertyRow& row = AddRow(PropertyRowKind::Slider, Tr(GetItemPropertyInfo(property).name));
	row.isEnabled = isEnabled;
	row.numbers.push_back(CreateNumber(property));
	SetKeys(row, { property });
	return row;
}

QuickCut::PropertyRow& QuickCut::EditorTextPanel::AddNumbers(const std::wstring& name, const std::vector<ItemProperty>& properties, bool isEnabled)
{
	PropertyRow& row = AddRow(PropertyRowKind::Numbers, name);
	row.isEnabled = isEnabled;
	for (ItemProperty property : properties)
	{
		row.numbers.push_back(CreateNumber(property));
		if (properties.size() > 1)
			row.numbers.back().label = Tr(GetItemPropertyInfo(property).name);
	}
	SetKeys(row, properties);
	return row;
}

QuickCut::PropertyRow& QuickCut::EditorTextPanel::AddColor(const std::wstring& name, ItemProperty first, bool isEnabled)
{
	PropertyRow& row = AddRow(PropertyRowKind::Color, name);
	std::vector<ItemProperty> parts = { first, (ItemProperty)((int)first + 1), (ItemProperty)((int)first + 2) };
	row.isEnabled = isEnabled;
	row.color = Color::FromArgb(255, (BYTE)shown.GetValue(parts[0]), (BYTE)shown.GetValue(parts[1]), (BYTE)shown.GetValue(parts[2]));
	row.onColorChanged = [this, parts](Color color)
	{
		Change(L"color " + std::to_wstring((int)parts[0]), [&](TimelineItem& changed)
		{
			changed.SetValue(parts[0], (float)color.R());
			changed.SetValue(parts[1], (float)color.G());
			changed.SetValue(parts[2], (float)color.B());
			changed.textSettings.preset = -1;
		});
	};
	SetKeys(row, parts);
	return row;
}

/* Two or three tiles to choose the shape of a decoration from. */
void QuickCut::EditorTextPanel::AddShapes(const std::vector<std::wstring>& names, int selected, bool isEnabled, const std::function<void(Graphics&, const Rect&, Color, int)>& paint, const std::function<void(TimelineItem&, int)>& apply)
{
	PropertyRow& row = AddRow(PropertyRowKind::Tiles, L"");
	row.accessibleName = Tr(L"Shape");
	row.isEnabled = isEnabled;
	row.selectedIndex = selected;
	for (int i = 0; i < (int)names.size(); i++)
		row.tiles.push_back({ names[(size_t)i], [paint, i](Graphics& graphics, const Rect& area, Color background, float) { paint(graphics, area, background, i); } });
	row.onChosen = [this, apply](int index)
	{
		changeCount++;
		Change(L"shape", [&](TimelineItem& changed) { apply(changed, index); });
	};
}

void QuickCut::EditorTextPanel::AddSearch()
{
	PropertyRow& row = AddRow(PropertyRowKind::Text, L"");
	row.accessibleName = Tr(L"Search");
	row.text = search;
	row.placeholder = Tr(L"Search");
	row.onTextChanged = [this](const std::wstring& text)
	{
		search = text;
		UpdateRows(false);
	};
}

/* Names are found in the language of the program and in English. */
bool QuickCut::EditorTextPanel::IsFound(const wchar_t* name) const
{
	std::wstring wanted = ToLowerCase(search);
	return wanted.empty() || ToLowerCase(Tr(name)).find(wanted) != std::wstring::npos || ToLowerCase(name).find(wanted) != std::wstring::npos;
}




void QuickCut::EditorTextPanel::AddFontRows()
{
	const TextSettings& settings = shown.textSettings;
	PropertyRow& text = AddRow(PropertyRowKind::Text, L"");
	text.accessibleName = Tr(L"Text");
	text.isMultiline = true;
	text.text = item.text;
	text.onTextChanged = [this](const std::wstring& typed) { Change(L"text", [&](TimelineItem& changed) { changed.text = typed; }); };

	PropertyRow& font = AddRow(PropertyRowKind::Choice, Tr(L"Font"));
	font.text = settings.font.empty() ? Tr(L"System") : settings.font;
	font.onOpened = [this](const Rect& box)
	{
		if (window == nullptr)
			return;

		std::unique_ptr<EditorFontPopup> popup = std::make_unique<EditorFontPopup>(shown.textSettings.font, std::max(220.0f, box.width));
		popup->onFontChosen = [this](const std::wstring& name)
		{
			changeCount++;
			Change(L"font", [&](TimelineItem& changed) { changed.textSettings.font = name; });
		};
		Point place = popup->GetPositionAt(list, Point(box.x, box.Bottom() + 2.0f));
		window->OpenPopup(std::move(popup), place, list);
	};
	AddSlider(ItemProperty::Size);

	auto toggle = [this](const std::wstring& name, const std::function<void(TextSettings&)>& apply)
	{
		changeCount++;
		Change(name, [&](TimelineItem& changed) { apply(changed.textSettings); });
	};
	PropertyRow& pattern = AddRow(PropertyRowKind::Buttons, Tr(L"Pattern"));
	pattern.glyphs = { (int)ButtonGlyph::Bold, (int)ButtonGlyph::Underlined, (int)ButtonGlyph::Italic };
	pattern.toggled = { settings.isBold, settings.isUnderlined, settings.isItalic };
	pattern.options = { Tr(L"Bold"), Tr(L"Underlined"), Tr(L"Italic") };
	pattern.onChosen = [toggle](int index)
	{
		toggle(L"pattern", [index](TextSettings& changed)
		{
			bool& value = index == 0 ? changed.isBold : index == 1 ? changed.isUnderlined : changed.isItalic;
			value = value == false;
		});
	};

	PropertyRow& letters = AddRow(PropertyRowKind::Buttons, Tr(L"Capitals"));
	letters.glyphs = { (int)ButtonGlyph::UpperCase, (int)ButtonGlyph::LowerCase, (int)ButtonGlyph::TitleCase };
	letters.toggled = { settings.letterCase == LetterCase::Upper, settings.letterCase == LetterCase::Lower, settings.letterCase == LetterCase::Title };
	letters.options = { Tr(L"All capitals"), Tr(L"All small letters"), Tr(L"Every word starts with a capital") };
	letters.onChosen = [toggle](int index)
	{
		toggle(L"case", [index](TextSettings& changed)
		{
			LetterCase chosen = (LetterCase)((int)LetterCase::Upper + index);
			changed.letterCase = changed.letterCase == chosen ? LetterCase::AsTyped : chosen;
		});
	};

	AddColor(Tr(L"Color"), ItemProperty::TextColor, settings.effect == 0);
	AddNumbers(L"", { ItemProperty::LetterSpacing, ItemProperty::LineSpacing });

	PropertyRow& alignment = AddRow(PropertyRowKind::Buttons, Tr(L"Alignment"));
	for (int i = 0; i < 6; i++)
	{
		alignment.glyphs.push_back((int)ButtonGlyph::AlignText + i);
		alignment.toggled.push_back((int)settings.alignment == i);
	}
	alignment.options = { Tr(L"Left"), Tr(L"Centered"), Tr(L"Right"), Tr(L"Downwards from the top"), Tr(L"Downwards, centered"), Tr(L"Downwards from the bottom") };
	alignment.onChosen = [toggle](int index) { toggle(L"alignment", [index](TextSettings& changed) { changed.alignment = (TextAlignment)index; }); };
	AddDivider();

	if (AddHeader(Tr(L"Style"), nullptr, {}, [](TimelineItem& changed) { ApplyTextPreset(0, changed.textSettings, changed.color); }).isExpanded == false)
		return;

	PropertyRow& presets = AddRow(PropertyRowKind::Tiles, L"");
	presets.accessibleName = Tr(L"Style");
	presets.isCompact = true;
	presets.selectedIndex = settings.effect == 0 ? settings.preset : -1;
	for (int i = 0; i < (int)GetTextPresets().size(); i++)
	{
		TimelineItem sample = CreateSample(L"Aa", 0.62f);
		sample.textSettings.isBold = true;
		ApplyTextPreset(i, sample.textSettings, sample.color);
		sample.textSettings.hasBackground = false;
		std::wstring presetName = i == 0 ? Tr(L"None") : Tr(L"Style") + L" " + std::to_wstring(i);
		presets.tiles.push_back({ presetName, [i, sample](Graphics& graphics, const Rect& area, Color background, float)
		{
			if (i == 0)
			{
				PaintNoneTile(graphics, area, background);
				return;
			}

			unsigned int tile = GetTextPresets()[(size_t)i].tile;
			graphics.FillRectangle(tile != 0 ? ToColor(tile) : Color::FromArgb(255, 88, 92, 102), area);
			PaintSample(graphics, area, sample, -1.0);
		} });
	}
	presets.onChosen = [this](int index)
	{
		Change(L"preset", [index](TimelineItem& changed)
		{
			for (int i = (int)ItemProperty::TextColor; i < (int)ItemProperty::Count; i++)
				changed.keyframes.RemoveTrack(i);
			ApplyTextPreset(index, changed.textSettings, changed.color);
		});
	};
	AddDivider();
}

void QuickCut::EditorTextPanel::AddTransformRows()
{
	const TextSettings& settings = shown.textSettings;
	std::vector<ItemProperty> properties = { ItemProperty::ScaleX, ItemProperty::Horizontal, ItemProperty::Vertical, ItemProperty::Rotation };
	if (settings.isScaleUniform == false)
		properties.push_back(ItemProperty::ScaleY);
	bool isSubtitle = item.kind == TimelineItemKind::Subtitle;
	if (AddHeader(Tr(L"Transform"), nullptr, properties, [isSubtitle](TimelineItem& changed)
	{
		changed.textSettings.isScaleUniform = true;
		if (isSubtitle)
			changed.centerY = 0.88f;
	}).isExpanded)
	{
		if (HasText() == false)
			AddSlider(ItemProperty::Size).name = Tr(L"Size");
		PropertyRow& scale = AddSlider(ItemProperty::ScaleX);
		if (settings.isScaleUniform == false)
			scale.name = Tr(L"Width");
		scale.ticks = { 1.0f, 100.0f, 200.0f, 500.0f };
		if (settings.isScaleUniform == false)
			AddSlider(ItemProperty::ScaleY).ticks = { 1.0f, 100.0f, 200.0f, 500.0f };

		PropertyRow& uniform = AddRow(PropertyRowKind::Toggle, Tr(L"Uniform scale"));
		uniform.isChecked = settings.isScaleUniform;
		uniform.onChecked = [this](bool isOn)
		{
			Change(L"uniform", [isOn](TimelineItem& changed)
			{
				if (isOn == false)
				{
					changed.keyframes.RemoveTrack((int)ItemProperty::ScaleY);
					changed.textSettings.scaleY = changed.textSettings.scaleX;
				}
				changed.textSettings.isScaleUniform = isOn;
			});
		};
		AddNumbers(Tr(L"Position"), { ItemProperty::Horizontal, ItemProperty::Vertical });
		AddNumbers(Tr(L"Rotate"), { ItemProperty::Rotation }).isDialShown = true;

		PropertyRow& align = AddRow(PropertyRowKind::Buttons, L"");
		align.accessibleName = Tr(L"Alignment");
		align.glyphs = { 0, 1, 2, -1, 3, 4, 5 };
		align.options = { Tr(L"Align left"), Tr(L"Center horizontally"), Tr(L"Align right"), L"", Tr(L"Align top"), Tr(L"Center vertically"), Tr(L"Align bottom") };
		align.onChosen = [this](int index)
		{
			/* The height of the picture is 1000, only the proportions count. */
			bool isVertical = index > 3;
			int place = isVertical ? index - 5 : index - 1;
			TimelineItem still = shown;
			still.shownX = still.shownY = 0.0f;
			Rect canvas(0.0f, 0.0f, 1000.0f * context.canvasAspect, 1000.0f);
			Rect box = GetTimelineItemBounds(still, canvas);
			float before = isVertical ? box.y + box.height * 0.5f - still.centerY * canvas.height : box.x + box.width * 0.5f - still.centerX * canvas.width;
			float size = isVertical ? box.height / canvas.height : box.width / canvas.width;
			float center = 0.5f + place * (0.5f - size * 0.5f) - before / (isVertical ? canvas.height : canvas.width);
			Change(L"align", [&](TimelineItem& changed) { (isVertical ? changed.centerY : changed.centerX) = center; });
		};
	}
	AddDivider();

	if (AddHeader(Tr(L"Blend"), &TextSettings::isBlended, { ItemProperty::Opacity }, nullptr).isExpanded)
		AddSlider(ItemProperty::Opacity, item.textSettings.isBlended);
	AddDivider();

	if (HasText() == false && item.stickerIndex >= 0)
	{
		AddColor(Tr(L"Color"), ItemProperty::TextColor);
		AddDivider();
	}
}

void QuickCut::EditorTextPanel::AddDecorationRows()
{
	const TextSettings& settings = shown.textSettings;
	const TextSettings plain;
	bool isOn = settings.hasStroke && settings.effect == 0;
	if (AddHeader(Tr(L"Stroke"), &TextSettings::hasStroke, { ItemProperty::StrokeWidth }, [plain](TimelineItem& changed) { changed.textSettings.strokeColor = plain.strokeColor; }).isExpanded)
	{
		AddColor(Tr(L"Color"), ItemProperty::StrokeColor, isOn);
		AddSlider(ItemProperty::StrokeWidth, isOn);
		if (settings.hasStroke && settings.effect > 0)
			AddNote(Tr(L"The effect brings its own colors and outlines."));
	}
	AddDivider();

	isOn = settings.hasBackground;
	std::vector<ItemProperty> box = { ItemProperty::BackgroundOpacity, ItemProperty::BackgroundRounding, ItemProperty::BackgroundHeight, ItemProperty::BackgroundWidth, ItemProperty::BackgroundY, ItemProperty::BackgroundX };
	if (AddHeader(Tr(L"Background"), &TextSettings::hasBackground, box, [plain](TimelineItem& changed)
	{
		changed.textSettings.backgroundColor = plain.backgroundColor;
		changed.textSettings.backgroundShape = 0;
	}).isExpanded)
	{
		AddShapes({ Tr(L"One box"), Tr(L"Every line") }, settings.backgroundShape, isOn, [](Graphics& graphics, const Rect& area, Color, int index)
		{
			PaintSampleBackground(graphics, area);
			TimelineItem sample = CreateSample(L"AAAA\nAA", 0.3f);
			sample.textSettings.isBold = true;
			sample.textSettings.hasBackground = true;
			sample.textSettings.backgroundShape = index;
			sample.textSettings.backgroundRounding = 30.0f;
			sample.textSettings.backgroundHeight = 6.0f;
			PaintSample(graphics, area, sample, -1.0);
		}, [](TimelineItem& changed, int index) { changed.textSettings.backgroundShape = index; });
		AddColor(Tr(L"Color"), ItemProperty::BackgroundColor, isOn);
		for (ItemProperty property : box)
			AddSlider(property, isOn);
	}
	AddDivider();

	isOn = settings.hasGlow;
	std::vector<ItemProperty> glow = { ItemProperty::GlowIntensity, ItemProperty::GlowRange, ItemProperty::GlowY, ItemProperty::GlowX };
	if (AddHeader(Tr(L"Glow"), &TextSettings::hasGlow, glow, [plain](TimelineItem& changed)
	{
		changed.textSettings.glowColor = plain.glowColor;
		changed.textSettings.glowShape = plain.glowShape;
	}).isExpanded)
	{
		AddShapes({ Tr(L"Rays"), Tr(L"Soft") }, settings.glowShape, isOn, [](Graphics& graphics, const Rect& area, Color, int index)
		{
			PaintSampleBackground(graphics, area);
			TimelineItem sample = CreateSample(L"ABC", 0.42f);
			sample.textSettings.isBold = true;
			sample.textSettings.hasGlow = true;
			sample.textSettings.glowShape = index;
			sample.textSettings.glowIntensity = 60.0f;
			sample.textSettings.glowRange = 30.0f;
			sample.textSettings.glowColor = Color::FromArgb(255, 120, 200, 255);
			PaintSample(graphics, area, sample, -1.0);
		}, [](TimelineItem& changed, int index) { changed.textSettings.glowShape = index; });
		AddColor(Tr(L"Color"), ItemProperty::GlowColor, isOn);
		for (ItemProperty property : glow)
			AddSlider(property, isOn);
	}
	AddDivider();

	isOn = settings.hasShadow;
	std::vector<ItemProperty> shadow = { ItemProperty::ShadowOpacity, ItemProperty::ShadowBlur, ItemProperty::ShadowDistance, ItemProperty::ShadowAngle };
	if (AddHeader(Tr(L"Shadow"), &TextSettings::hasShadow, shadow, [plain](TimelineItem& changed) { changed.textSettings.shadowColor = plain.shadowColor; }).isExpanded)
	{
		AddColor(Tr(L"Color"), ItemProperty::ShadowColor, isOn);
		for (ItemProperty property : shadow)
			AddSlider(property, isOn);
	}
	AddDivider();

	isOn = settings.isCurved && settings.alignment < TextAlignment::VerticalTop;
	if (AddHeader(Tr(L"Curve"), &TextSettings::isCurved, { ItemProperty::Curve }, nullptr).isExpanded)
	{
		AddShapes({ Tr(L"Upwards"), Tr(L"Downwards") }, settings.curve < 0.0f ? 1 : 0, isOn, [](Graphics& graphics, const Rect& area, Color, int index)
		{
			PaintSampleBackground(graphics, area);
			TimelineItem sample = CreateSample(L"ABCDE", 0.3f);
			sample.textSettings.isBold = true;
			sample.textSettings.isCurved = true;
			sample.textSettings.curve = index == 0 ? 150.0f : -150.0f;
			PaintSample(graphics, area, sample, -1.0);
		}, [](TimelineItem& changed, int index)
		{
			float strength = std::max(1.0f, std::fabs(changed.textSettings.curve));
			changed.textSettings.curve = index == 0 ? strength : -strength;
		});
		AddSlider(ItemProperty::Curve, isOn);
		if (settings.isCurved && isOn == false)
			AddNote(Tr(L"A text that's written downwards stays straight."));
	}
	AddDivider();
}

void QuickCut::EditorTextPanel::AddTimeRows()
{
	PropertyRow& row = AddRow(PropertyRowKind::Numbers, L"");
	row.numbers.push_back(CreatePlainNumber((float)item.startSeconds, 0.0f, (float)std::max(context.totalSeconds, item.startSeconds), (float)item.startSeconds, 2, Tr(L" s"), [this](float value) { Change(L"start", [&](TimelineItem& changed) { changed.startSeconds = value; }); }));
	row.numbers.back().label = Tr(L"Start");
	row.numbers.push_back(CreatePlainNumber((float)item.durationSeconds, 0.1f, 36000.0f, (float)item.durationSeconds, 2, Tr(L" s"), [this](float value) { Change(L"duration", [&](TimelineItem& changed) { changed.durationSeconds = value; }); }));
	row.numbers.back().label = Tr(L"Duration");
	for (PropertyNumber& number : row.numbers)
		number.step = 0.1f;
}




void QuickCut::EditorTextPanel::AddBubbleRows()
{
	const TextSettings& settings = shown.textSettings;
	if (settings.bubble > 0)
	{
		PropertyRow& color = AddRow(PropertyRowKind::Color, Tr(L"Bubble"));
		color.color = settings.bubbleColor;
		color.onColorChanged = [this](Color changedColor) { Change(L"bubble color", [&](TimelineItem& changed) { changed.textSettings.bubbleColor = changedColor; }); };
		AddColor(Tr(L"Text"), ItemProperty::TextColor);
	}

	PropertyRow& row = AddRow(PropertyRowKind::Tiles, L"");
	row.accessibleName = Tr(L"Bubble");
	row.selectedIndex = settings.bubble;
	for (int i = 0; i < (int)GetTextBubbles().size(); i++)
	{
		const TextBubbleInfo& info = GetTextBubbles()[(size_t)i];
		TimelineItem sample = CreateSample(Tr(L"Text"), 0.23f);
		sample.color = ToColor(info.textColor);
		sample.textSettings.isBold = true;
		sample.textSettings.bubble = i;
		sample.textSettings.bubbleColor = ToColor(info.color);
		row.tiles.push_back({ Tr(info.name), [i, sample](Graphics& graphics, const Rect& area, Color background, float)
		{
			if (i == 0)
			{
				PaintNoneTile(graphics, area, background);
				return;
			}
			PaintSampleBackground(graphics, area);
			PaintSample(graphics, area, sample, -1.0);
		} });
	}
	row.onChosen = [this](int index)
	{
		Change(L"bubble", [index](TimelineItem& changed)
		{
			/* The letters have to be seen on the bubble. */
			const TextBubbleInfo& info = GetTextBubbles()[(size_t)index];
			changed.textSettings.bubble = index;
			if (index == 0)
				return;

			changed.textSettings.bubbleColor = ToColor(info.color);
			if (changed.textSettings.effect == 0)
			{
				ApplyTextPreset(0, changed.textSettings, changed.color);
				changed.color = ToColor(info.textColor);
			}
		});
	};
}

/* What happens while the words are said. */
void QuickCut::EditorTextPanel::AddSpokenRows()
{
	const TextSettings& settings = shown.textSettings;
	if (AddHeader(Tr(L"Spoken words"), nullptr, {}, [](TimelineItem& changed) { changed.textSettings.spokenStyle = SpokenStyle::None; }).isExpanded)
	{
		PropertyRow& style = AddRow(PropertyRowKind::Choice, Tr(L"Style"));
		style.options = { Tr(L"None"), Tr(L"Mark the spoken word"), Tr(L"Karaoke"), Tr(L"Appear when they're said") };
		style.selectedIndex = (int)settings.spokenStyle;
		style.onChosen = [this](int index)
		{
			changeCount++;
			Change(L"spoken", [index](TimelineItem& changed) { changed.textSettings.spokenStyle = (SpokenStyle)index; });
		};
		if (settings.spokenStyle == SpokenStyle::Current || settings.spokenStyle == SpokenStyle::UntilNow)
		{
			PropertyRow& row = AddRow(PropertyRowKind::Color, Tr(L"Color"));
			row.color = settings.spokenColor;
			row.onColorChanged = [this](Color color) { Change(L"spoken color", [color](TimelineItem& changed) { changed.textSettings.spokenColor = color; }); };
		}
		if (settings.spokenStyle != SpokenStyle::None && item.wordTimes.empty())
			AddRow(PropertyRowKind::Note, L"").hint = Tr(L"Subtitles from speech know when every word is said. In other texts the words share the time.");
	}
	AddDivider();
}

void QuickCut::EditorTextPanel::AddEffectRows()
{
	PropertyRow& row = AddRow(PropertyRowKind::Tiles, L"");
	row.accessibleName = Tr(L"Effect");
	row.selectedIndex = shown.textSettings.effect;
	for (int i = 0; i < (int)GetTextEffects().size(); i++)
	{
		TimelineItem sample = CreateSample(L"ABC", 0.46f);
		sample.textSettings.font = L"Arial";
		sample.textSettings.isBold = true;
		sample.textSettings.effect = i;
		row.tiles.push_back({ Tr(GetTextEffects()[(size_t)i].name), [i, sample](Graphics& graphics, const Rect& area, Color background, float)
		{
			if (i == 0)
			{
				PaintNoneTile(graphics, area, background);
				return;
			}
			PaintSampleBackground(graphics, area);
			PaintSample(graphics, area, sample, -1.0);
		} });
	}
	row.onChosen = [this](int index) { Change(L"effect", [index](TimelineItem& changed) { changed.textSettings.effect = index; }); };
}

void QuickCut::EditorTextPanel::AddAnimationRows(TextAnimationKind kind)
{
	int slot = (int)kind;
	const std::vector<TextAnimationInfo>& animations = GetTextAnimations(kind);
	AddSearch();
	if (item.textSettings.animations[slot] > 0)
	{
		PropertyRow length;
		length.kind = PropertyRowKind::Slider;
		length.name = kind == TextAnimationKind::Loop ? Tr(L"Length of a round") : Tr(L"Duration");
		float longest = (float)std::max(0.2, std::min(kind == TextAnimationKind::Loop ? 20.0 : 10.0, item.durationSeconds));
		length.numbers.push_back(CreatePlainNumber(item.textSettings.animationSeconds[slot], 0.1f, longest, TextSettings().animationSeconds[slot], 1, Tr(L" s"), [this, slot](float value) { Change(L"animation length", [&](TimelineItem& changed) { changed.textSettings.animationSeconds[slot] = value; }); }));
		pinnedRows.push_back(length);
	}

	/* Without letters only the animations of the whole item make sense. */
	bool isSticker = HasText() == false;
	std::vector<int> found;
	PropertyRow& row = AddRow(PropertyRowKind::Tiles, L"");
	row.accessibleName = Tr(L"Animation");
	for (int i = 0; i < (int)animations.size(); i++)
	{
		if (i > 0 && (IsFound(animations[(size_t)i].name) == false || (isSticker && animations[(size_t)i].unit != TextUnit::Whole)))
			continue;

		if (i == item.textSettings.animations[slot])
			row.selectedIndex = (int)found.size();
		found.push_back(i);
		TimelineItem sample = CreateSample(L"ABC123", 0.27f);
		if (isSticker)
		{
			sample = item;
			sample.keyframes = KeyframeTracks();
			sample.isTracked = false;
			sample.textSettings = TextSettings();
			sample.centerX = sample.centerY = 0.5f;
			sample.rotation = 0.0f;
			sample.size = 0.55f;
			sample.durationSeconds = 1.0;
		}
		sample.textSettings.isBold = true;
		sample.textSettings.animations[slot] = i;
		sample.textSettings.animationSeconds[slot] = 1.0f;
		row.tiles.push_back({ Tr(animations[(size_t)i].name), [i, kind, sample](Graphics& graphics, const Rect& area, Color background, float hoverSeconds)
		{
			if (i == 0)
			{
				PaintNoneTile(graphics, area, background);
				return;
			}

			/* A still tile shows a moment in the middle, the pointer lets it run. */
			double part = kind == TextAnimationKind::Loop ? 0.2 : kind == TextAnimationKind::Out ? 0.45 : 0.55;
			if (hoverSeconds >= 0.0f)
				part = std::min(0.999, std::fmod(hoverSeconds, 1.4));
			PaintSampleBackground(graphics, area);
			PaintSample(graphics, area, sample, part);
		} });
	}
	if (found.size() < 2 && search.empty() == false)
		AddNote(Tr(L"Nothing was found."));
	rows[1].onChosen = [this, slot, found](int index)
	{
		int animation = found[(size_t)index];
		double length = std::min((double)item.textSettings.animationSeconds[slot], item.durationSeconds);
		double target = slot == 0 ? item.startSeconds + length * 0.55 : item.GetEndSeconds() - length * 0.55;
		Change(L"animation", [slot, animation](TimelineItem& changed) { changed.textSettings.animations[slot] = animation; });

		/* The playhead goes to where the animation is seen. */
		if (animation > 0 && slot < 2 && onSeek)
			onSeek(target);
	};
}

void QuickCut::EditorTextPanel::AddTrackingRows()
{
	PropertyRow& header = AddSection(Tr(L"Tracking"));
	header.isExpandable = false;
	header.isCheckable = true;
	header.isChecked = item.isTracked;
	header.onChecked = [this](bool isChecked) { Change(L"tracking", [isChecked](TimelineItem& changed) { changed.isTracked = isChecked; }); };
	bool isRunning = context.taskProgress >= 0.0f;
	if (item.isTracked == false)
	{
		AddNote(Tr(L"The text moves together with a person or an object in the video below it."));
		return;
	}
	if (context.canTrack == false)
	{
		AddNote(Tr(L"There's no video below the text at the playhead."));
		return;
	}

	AddNote(item.track == nullptr ? Tr(L"Drag the frame in the player onto the object and choose how large it is, then start.") : Tr(L"The object is followed. Move the frame and start again to follow something else."));
	PropertyRow& size = AddRow(PropertyRowKind::Slider, Tr(L"Size of the frame"));
	size.isEnabled = isRunning == false;
	size.numbers.push_back(CreatePlainNumber(item.trackSize * 100.0f, 5.0f, 80.0f, 20.0f, 0, L"%", [this](float value) { Change(L"track size", [&](TimelineItem& changed) { changed.trackSize = value / 100.0f; changed.track = nullptr; }); }));
	PropertyRow& start = AddRow(PropertyRowKind::Command, isRunning ? Tr(L"Cancel") : item.track == nullptr ? Tr(L"Start tracking") : Tr(L"Track again"));
	start.progress = context.taskProgress;
	start.onChosen = [this, isRunning](int) { Run(isRunning ? TextCommand::CancelTask : TextCommand::Track); };
	if (item.track != nullptr)
		AddRow(PropertyRowKind::Command, Tr(L"Remove the tracking")).onChosen = [this](int) { Change(L"track", [](TimelineItem& changed) { changed.track = nullptr; }); };
}

void QuickCut::EditorTextPanel::AddSpeechRows()
{
	const std::vector<SpeechVoice>& voices = GetSpeechVoices();
	if (voices.empty())
	{
		AddNote(Tr(L"Windows has no voices yet. You can add some in its speech settings, then restart QuickCut."));
		AddRow(PropertyRowKind::Command, Tr(L"Open the speech settings")).onChosen = [this](int) { Run(TextCommand::OpenSpeechSettings); };
		return;
	}

	std::vector<std::wstring> languages;
	for (const SpeechVoice& voice : voices)
	{
		if (std::find(languages.begin(), languages.end(), voice.language) == languages.end())
			languages.push_back(voice.language);
	}
	std::sort(languages.begin(), languages.end());
	languages.insert(languages.begin(), Tr(L"All languages"));
	voiceLanguage = std::min(voiceLanguage, (int)languages.size() - 1);
	if (speech.voice.empty())
		speech.voice = voices.front().id;

	AddSearch();
	PropertyRow& filter = AddRow(PropertyRowKind::Choice, L"");
	filter.accessibleName = Tr(L"Language");
	filter.options = languages;
	filter.selectedIndex = voiceLanguage;
	filter.onChosen = [this](int index)
	{
		voiceLanguage = index;
		UpdateRows(false);
	};

	for (size_t i = 1; i < languages.size(); i++)
	{
		if (voiceLanguage > 0 && voiceLanguage != (int)i)
			continue;

		std::vector<std::wstring> ids;
		PropertyRow tiles;
		tiles.kind = PropertyRowKind::Tiles;
		tiles.accessibleName = Tr(L"Voice");
		for (const SpeechVoice& voice : voices)
		{
			if (voice.language != languages[i] || IsFound(voice.name.c_str()) == false)
				continue;

			if (voice.id == speech.voice)
				tiles.selectedIndex = (int)ids.size();
			ids.push_back(voice.id);
			bool isFemale = voice.isFemale;
			tiles.tiles.push_back({ voice.name, [isFemale](Graphics& graphics, const Rect& area, Color, float hoverSeconds)
			{
				/* A sound wave that moves below the pointer. */
				graphics.FillLinearGradient(area, isFemale ? Color::FromArgb(255, 150, 82, 190) : Color::FromArgb(255, 46, 120, 200), isFemale ? Color::FromArgb(255, 224, 92, 140) : Color::FromArgb(255, 40, 178, 170), true);
				for (int bar = 0; bar < 7; bar++)
				{
					float wave = 0.35f + 0.65f * std::fabs(std::sin(bar * 1.3f + (hoverSeconds >= 0.0f ? hoverSeconds * 6.0f : 0.6f)));
					float height = area.height * 0.46f * wave;
					graphics.FillRoundedRectangle(Color::FromArgb(235, 255, 255, 255), Rect(area.x + area.width * (0.2f + bar * 0.09f), area.y + (area.height - height) * 0.5f, area.width * 0.045f, height), 1.5f);
				}
			} });
		}
		if (ids.empty())
			continue;

		tiles.onChosen = [this, ids](int index)
		{
			speech.voice = ids[(size_t)index];
			UpdateRows(false);
			Run(TextCommand::ListenToVoice);
		};
		AddRow(PropertyRowKind::Header, languages[i]);
		rows.push_back(tiles);
	}

	AddDivider();
	PropertyRow& speed = AddRow(PropertyRowKind::Slider, Tr(L"Speed"));
	speed.numbers.push_back(CreatePlainNumber(speech.speed, 0.5f, 2.0f, 1.0f, 1, L"x", [this](float value) { speech.speed = value; }));
	speed.ticks = { 0.5f, 1.0f, 2.0f };
	PropertyRow& pitch = AddRow(PropertyRowKind::Slider, Tr(L"Pitch"));
	pitch.numbers.push_back(CreatePlainNumber(speech.pitch, -10.0f, 10.0f, 0.0f, 0, L"", [this](float value) { speech.pitch = value; }));
	PropertyRow& fit = AddRow(PropertyRowKind::Toggle, Tr(L"Show the text as long as it's spoken"));
	fit.isChecked = speech.isLengthFitted;
	fit.onChecked = [this](bool isOn)
	{
		speech.isLengthFitted = isOn;
		UpdateRows(false);
	};
	PropertyRow& create = AddRow(PropertyRowKind::Command, context.isSpeaking ? Tr(L"The voice is being recorded...") : Tr(L"Read the text aloud"));
	create.isEnabled = context.isSpeaking == false && item.text.empty() == false;
	create.onChosen = [this](int) { Run(TextCommand::CreateSpeech); };
	pinnedRows.push_back(create);
	rows.pop_back();
}
