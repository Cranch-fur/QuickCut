#include "Hotkeys.h"

#include <shlobj.h>








namespace QuickCut
{
	using namespace LightWinUI3;

	static HotkeyBinding MakeHotkeyBinding(bool control, bool shift, bool alt, int key)
	{
		HotkeyBinding binding;
		binding.control = control;
		binding.shift = shift;
		binding.alt = alt;
		binding.key = key;
		return binding;
	}

	static HotkeyBinding MakeSpecialHotkey(HotkeySpecialKey key)
	{
		HotkeyBinding binding;
		binding.key = (int)key;
		return binding;
	}

	/* Turns "Ctrl + Shift + =" into "Ctrl + +" and ignores the Shift needed for the tilde key. */
	static int NormalizeHotkeyKey(int key, bool& shift)
	{
		if (key == VK_OEM_PLUS)
		{
			shift = false;
			return VK_ADD;
		}

		if (key == VK_OEM_MINUS)
		{
			shift = false;
			return VK_SUBTRACT;
		}

		if (key == VK_OEM_3)
		{
			shift = false;
			return VK_OEM_3;
		}

		return key;
	}

	static std::vector<HotkeyActionInfo> CreateHotkeyActions()
	{
		std::vector<HotkeyActionInfo> list;
		auto add = [&list](HotkeyAction action, HotkeyCategory category, const wchar_t* label, const HotkeyBinding& binding)
		{
			HotkeyActionInfo info;
			info.action = action;
			info.category = category;
			info.label = label;
			info.defaultBinding = binding;
			list.push_back(info);
		};

		/* The timeline: the left column first, then the right one. */
		add(HotkeyAction::Split, HotkeyCategory::Timeline, L"Split", MakeHotkeyBinding(true, false, false, 'B'));
		add(HotkeyAction::SplitAll, HotkeyCategory::Timeline, L"Split all", MakeHotkeyBinding(true, true, false, 'B'));
		add(HotkeyAction::MagnetMainTrack, HotkeyCategory::Timeline, L"Main track magnet on/off", MakeHotkeyBinding(false, false, false, 'P'));
		add(HotkeyAction::SnapToggle, HotkeyCategory::Timeline, L"Snapping on/off", MakeHotkeyBinding(false, false, false, 'N'));
		add(HotkeyAction::ZoomIn, HotkeyCategory::Timeline, L"Zoom in", MakeHotkeyBinding(true, false, false, VK_ADD));
		add(HotkeyAction::ZoomOut, HotkeyCategory::Timeline, L"Zoom out", MakeHotkeyBinding(true, false, false, VK_SUBTRACT));
		add(HotkeyAction::ZoomScroll, HotkeyCategory::Timeline, L"Zoom in/out", MakeHotkeyBinding(true, false, false, (int)HotkeySpecialKey::Scroll));
		add(HotkeyAction::ScrollVertical, HotkeyCategory::Timeline, L"Up/down", MakeHotkeyBinding(false, false, false, (int)HotkeySpecialKey::Scroll));
		add(HotkeyAction::ScrollHorizontal, HotkeyCategory::Timeline, L"Left/right", MakeHotkeyBinding(false, false, true, (int)HotkeySpecialKey::Scroll));
		add(HotkeyAction::ExtractAudio, HotkeyCategory::Timeline, L"Separate the sound", MakeHotkeyBinding(true, true, false, 'S'));
		add(HotkeyAction::PrevFrame, HotkeyCategory::Timeline, L"Previous frame", MakeHotkeyBinding(false, false, false, VK_LEFT));
		add(HotkeyAction::NextFrame, HotkeyCategory::Timeline, L"Next frame", MakeHotkeyBinding(false, false, false, VK_RIGHT));
		add(HotkeyAction::FirstFrame, HotkeyCategory::Timeline, L"To the first frame", MakeHotkeyBinding(false, false, false, VK_HOME));
		add(HotkeyAction::LastFrame, HotkeyCategory::Timeline, L"To the last frame", MakeHotkeyBinding(false, false, false, VK_END));
		add(HotkeyAction::LastTrimPoint, HotkeyCategory::Timeline, L"Previous cut", MakeHotkeyBinding(false, false, false, VK_UP));
		add(HotkeyAction::NextTrimPoint, HotkeyCategory::Timeline, L"Next cut", MakeHotkeyBinding(false, false, false, VK_DOWN));
		add(HotkeyAction::Deselect, HotkeyCategory::Timeline, L"Clear the selection", MakeHotkeyBinding(false, false, true, 'X'));
		add(HotkeyAction::SpeedPanel, HotkeyCategory::Timeline, L"Show the speed panel", MakeHotkeyBinding(true, false, false, 'R'));
		add(HotkeyAction::VolumeUp, HotkeyCategory::Timeline, L"Volume +1 dB", MakeHotkeyBinding(true, false, false, VK_OEM_PERIOD));
		add(HotkeyAction::VolumeDown, HotkeyCategory::Timeline, L"Volume -1 dB", MakeHotkeyBinding(true, false, false, VK_OEM_COMMA));

		add(HotkeyAction::SlideLeft, HotkeyCategory::Timeline, L"Play backwards, faster with every press", MakeHotkeyBinding(false, false, false, 'J'));
		add(HotkeyAction::SlideStop, HotkeyCategory::Timeline, L"Stop playing", MakeHotkeyBinding(false, false, false, 'K'));
		add(HotkeyAction::SlideRight, HotkeyCategory::Timeline, L"Play forwards, faster with every press", MakeHotkeyBinding(false, false, false, 'L'));
		add(HotkeyAction::DeleteLeft, HotkeyCategory::Timeline, L"Delete what's on the left", MakeHotkeyBinding(false, false, false, 'Q'));
		add(HotkeyAction::DeleteRight, HotkeyCategory::Timeline, L"Delete what's on the right", MakeHotkeyBinding(false, false, false, 'W'));
		add(HotkeyAction::AddKeyframe, HotkeyCategory::Timeline, L"Add a keyframe", MakeHotkeyBinding(false, true, true, 'K'));
		add(HotkeyAction::StepForward, HotkeyCategory::Timeline, L"Several frames forward", MakeHotkeyBinding(false, true, false, VK_RIGHT));
		add(HotkeyAction::StepBackward, HotkeyCategory::Timeline, L"Several frames back", MakeHotkeyBinding(false, true, false, VK_LEFT));
		add(HotkeyAction::FitTimeline, HotkeyCategory::Timeline, L"Fit to the timeline", MakeHotkeyBinding(false, true, false, 'Z'));
		add(HotkeyAction::Freeze, HotkeyCategory::Timeline, L"Freeze this picture", MakeHotkeyBinding(false, false, false, 'F'));
		add(HotkeyAction::SelectTool, HotkeyCategory::Timeline, L"Select", MakeHotkeyBinding(false, false, false, 'A'));
		add(HotkeyAction::SplitTool, HotkeyCategory::Timeline, L"Split with the mouse", MakeHotkeyBinding(false, false, false, 'B'));
		add(HotkeyAction::SlipTool, HotkeyCategory::Timeline, L"Slip: another part of the file", MakeHotkeyBinding(false, false, false, 'Y'));
		add(HotkeyAction::SlideTool, HotkeyCategory::Timeline, L"Slide: move between the neighbors", MakeHotkeyBinding(false, false, false, 'U'));
		add(HotkeyAction::SelectEverything, HotkeyCategory::Timeline, L"Select everything", MakeHotkeyBinding(true, false, false, 'A'));
		add(HotkeyAction::SelectLeft, HotkeyCategory::Timeline, L"Select everything on the left", MakeHotkeyBinding(false, false, false, VK_OEM_4));
		add(HotkeyAction::SelectRight, HotkeyCategory::Timeline, L"Select everything on the right", MakeHotkeyBinding(false, false, false, VK_OEM_6));
		add(HotkeyAction::Marker, HotkeyCategory::Timeline, L"Add a marker", MakeHotkeyBinding(false, false, false, 'M'));
		add(HotkeyAction::ToggleAxis, HotkeyCategory::Timeline, L"Preview axis on/off", MakeHotkeyBinding(false, false, false, 'S'));
		add(HotkeyAction::ToggleLink, HotkeyCategory::Timeline, L"Linking on/off", MakeHotkeyBinding(false, false, false, VK_OEM_3));
		add(HotkeyAction::ToggleClip, HotkeyCategory::Timeline, L"Turn the clip on or off", MakeHotkeyBinding(false, false, false, 'V'));
		add(HotkeyAction::Group, HotkeyCategory::Timeline, L"Group", MakeHotkeyBinding(true, false, false, 'G'));
		add(HotkeyAction::Ungroup, HotkeyCategory::Timeline, L"Take the group apart", MakeHotkeyBinding(true, true, false, 'G'));
		add(HotkeyAction::Compound, HotkeyCategory::Timeline, L"Make a compound clip", MakeHotkeyBinding(false, false, true, 'G'));
		add(HotkeyAction::PreparePreview, HotkeyCategory::Timeline, L"Prepare the preview", MakeHotkeyBinding(false, false, false, VK_F6));
		add(HotkeyAction::SelectRange, HotkeyCategory::Timeline, L"Export only this clip", MakeHotkeyBinding(false, true, false, 'X'));
		add(HotkeyAction::OpenFileFolder, HotkeyCategory::Other, L"Open the folder of the file", HotkeyBinding{});
		add(HotkeyAction::VoiceOver, HotkeyCategory::Other, L"Record the microphone", MakeHotkeyBinding(false, false, false, 'R'));

		/* Player tab: 4 actions in the left column and 4 in the right one. */
		add(HotkeyAction::PlayPause, HotkeyCategory::Player, L"Play/pause", MakeHotkeyBinding(false, false, false, VK_SPACE));
		add(HotkeyAction::ToggleFullscreen, HotkeyCategory::Player, L"Turn full screen on/off", MakeHotkeyBinding(true, true, false, 'F'));
		add(HotkeyAction::ZoomPlayerIn, HotkeyCategory::Player, L"Zoom the player in", MakeHotkeyBinding(false, true, true, VK_ADD));
		add(HotkeyAction::ZoomPlayerOut, HotkeyCategory::Player, L"Zoom the player out", MakeHotkeyBinding(false, true, true, VK_SUBTRACT));
		add(HotkeyAction::ZoomPlayerFit, HotkeyCategory::Player, L"Fit to the player window", MakeHotkeyBinding(false, true, true, 'Z'));

		/* Main tab: 9 actions in the left column and 8 in the right one. */
		add(HotkeyAction::Copy, HotkeyCategory::Main, L"Copy", MakeHotkeyBinding(true, false, false, 'C'));
		add(HotkeyAction::Cut, HotkeyCategory::Main, L"Cut", MakeHotkeyBinding(true, false, false, 'X'));
		add(HotkeyAction::Paste, HotkeyCategory::Main, L"Paste", MakeHotkeyBinding(true, false, false, 'V'));
		add(HotkeyAction::CopyParams, HotkeyCategory::Main, L"Copy the parameters", MakeHotkeyBinding(true, true, false, 'C'));
		add(HotkeyAction::PasteAttributes, HotkeyCategory::Main, L"Paste the attributes", MakeHotkeyBinding(true, true, false, 'V'));
		add(HotkeyAction::DeleteItem, HotkeyCategory::Main, L"Delete", MakeHotkeyBinding(false, false, false, VK_BACK));
		add(HotkeyAction::Undo, HotkeyCategory::Main, L"Undo", MakeHotkeyBinding(true, false, false, 'Z'));
		add(HotkeyAction::Redo, HotkeyCategory::Main, L"Redo", MakeHotkeyBinding(true, true, false, 'Z'));
		add(HotkeyAction::Save, HotkeyCategory::Main, L"Save now", MakeHotkeyBinding(true, false, false, 'S'));
		add(HotkeyAction::OpenProject, HotkeyCategory::Main, L"Open a project", MakeHotkeyBinding(true, false, false, 'O'));
		add(HotkeyAction::SaveAs, HotkeyCategory::Main, L"Save as", HotkeyBinding{});
		add(HotkeyAction::ImportMedia, HotkeyCategory::Main, L"Import media", MakeHotkeyBinding(true, false, false, 'I'));
		add(HotkeyAction::ExportFrame, HotkeyCategory::Main, L"Export the current frame", HotkeyBinding{});
		add(HotkeyAction::Export, HotkeyCategory::Main, L"Export", MakeHotkeyBinding(true, false, false, 'E'));
		add(HotkeyAction::NewProject, HotkeyCategory::Main, L"New project", MakeHotkeyBinding(true, false, false, 'N'));
		add(HotkeyAction::ToggleMediaPanel, HotkeyCategory::Other, L"Show/hide the media panel", MakeHotkeyBinding(false, false, false, VK_TAB));
		add(HotkeyAction::Exit, HotkeyCategory::Other, L"Exit", MakeHotkeyBinding(true, false, false, 'Q'));
		add(HotkeyAction::Fullscreen, HotkeyCategory::Main, L"Full screen", MakeHotkeyBinding(true, false, false, 'F'));
		add(HotkeyAction::ExitFullscreen, HotkeyCategory::Main, L"Leave full screen", MakeHotkeyBinding(false, false, false, VK_ESCAPE));

		/* Other tab: a single action. */

		return list;
	}

	struct HotkeyChange
	{
		HotkeyAction action;
		HotkeyBinding binding;
	};

	/* What a profile has instead of the keys of QuickCut. An action that loses its key to another one has none, unless it's in the list too. */
	static std::vector<HotkeyBinding> CreateHotkeyDefaults(const std::vector<HotkeyChange>& changes)
	{
		const std::vector<HotkeyActionInfo>& actions = GetHotkeyActions();
		std::vector<HotkeyBinding> table;
		std::vector<bool> isChanged(actions.size(), false);
		for (const HotkeyActionInfo& info : actions)
			table.push_back(info.defaultBinding);

		for (const HotkeyChange& change : changes)
		{
			int index = GetHotkeyActionIndex(change.action);
			if (index < 0)
				continue;

			table[(size_t)index] = change.binding;
			isChanged[(size_t)index] = true;
		}

		for (const HotkeyChange& change : changes)
		{
			for (size_t i = 0; i < table.size(); i++)
			{
				if (isChanged[i] == false && table[i] == change.binding)
					table[i] = HotkeyBinding{};
			}
		}
		return table;
	}

	/* The keys Premiere Pro has in Windows, as far as there's the same action here. */
	static std::vector<HotkeyBinding> CreatePremiereDefaults()
	{
		return CreateHotkeyDefaults(
		{
			{ HotkeyAction::Split, MakeHotkeyBinding(true, false, false, 'K') },
			{ HotkeyAction::SplitAll, MakeHotkeyBinding(true, true, false, 'K') },
			{ HotkeyAction::SelectTool, MakeHotkeyBinding(false, false, false, 'V') },
			{ HotkeyAction::SplitTool, MakeHotkeyBinding(false, false, false, 'C') },
			{ HotkeyAction::SlipTool, MakeHotkeyBinding(false, false, false, 'Y') },
			{ HotkeyAction::SlideTool, MakeHotkeyBinding(false, false, false, 'U') },
			{ HotkeyAction::SnapToggle, MakeHotkeyBinding(false, false, false, 'S') },
			{ HotkeyAction::ToggleAxis, MakeHotkeyBinding(false, true, false, 'S') },
			{ HotkeyAction::ZoomIn, MakeHotkeyBinding(false, false, false, VK_ADD) },
			{ HotkeyAction::ZoomOut, MakeHotkeyBinding(false, false, false, VK_SUBTRACT) },
			{ HotkeyAction::FitTimeline, MakeHotkeyBinding(false, false, false, VK_OEM_5) },
			{ HotkeyAction::DeleteLeft, MakeHotkeyBinding(false, false, false, 'Q') },
			{ HotkeyAction::DeleteRight, MakeHotkeyBinding(false, false, false, 'W') },
			{ HotkeyAction::SelectRight, MakeHotkeyBinding(false, false, false, 'A') },
			{ HotkeyAction::SelectLeft, MakeHotkeyBinding(false, true, false, 'A') },
			{ HotkeyAction::Deselect, MakeHotkeyBinding(true, true, false, 'A') },
			{ HotkeyAction::VolumeUp, MakeHotkeyBinding(false, false, false, VK_OEM_6) },
			{ HotkeyAction::VolumeDown, MakeHotkeyBinding(false, false, false, VK_OEM_4) },
			{ HotkeyAction::ExtractAudio, MakeHotkeyBinding(true, false, false, 'L') },
			{ HotkeyAction::ToggleClip, MakeHotkeyBinding(false, true, false, 'E') },
			{ HotkeyAction::SelectRange, MakeHotkeyBinding(false, false, false, 'X') },
			{ HotkeyAction::PreparePreview, MakeHotkeyBinding(false, false, false, VK_RETURN) },
			{ HotkeyAction::ToggleFullscreen, MakeHotkeyBinding(true, false, false, VK_OEM_3) },
			{ HotkeyAction::PasteAttributes, MakeHotkeyBinding(true, false, true, 'V') },
			{ HotkeyAction::SaveAs, MakeHotkeyBinding(true, true, false, 'S') },
			{ HotkeyAction::NewProject, MakeHotkeyBinding(true, false, true, 'N') },
			{ HotkeyAction::Export, MakeHotkeyBinding(true, false, false, 'M') },
			{ HotkeyAction::ExportFrame, MakeHotkeyBinding(true, true, false, 'E') },
		});
	}

	/* The keys of the edit page of DaVinci Resolve in Windows, as far as there's the same action here. */
	static std::vector<HotkeyBinding> CreateResolveDefaults()
	{
		return CreateHotkeyDefaults(
		{
			{ HotkeyAction::Split, MakeHotkeyBinding(true, false, false, 'B') },
			{ HotkeyAction::SplitAll, MakeHotkeyBinding(true, true, false, 'B') },
			{ HotkeyAction::SelectTool, MakeHotkeyBinding(false, false, false, 'A') },
			{ HotkeyAction::SplitTool, MakeHotkeyBinding(false, false, false, 'B') },
			{ HotkeyAction::SlipTool, MakeHotkeyBinding(false, false, false, 'S') },
			{ HotkeyAction::SlideTool, MakeHotkeyBinding(false, true, false, 'S') },
			{ HotkeyAction::ToggleAxis, MakeHotkeyBinding(false, false, true, 'S') },
			{ HotkeyAction::SnapToggle, MakeHotkeyBinding(false, false, false, 'N') },
			{ HotkeyAction::FitTimeline, MakeHotkeyBinding(false, true, false, 'Z') },
			{ HotkeyAction::DeleteLeft, MakeHotkeyBinding(false, true, false, VK_OEM_4) },
			{ HotkeyAction::DeleteRight, MakeHotkeyBinding(false, true, false, VK_OEM_6) },
			{ HotkeyAction::SelectRight, MakeHotkeyBinding(false, false, false, 'Y') },
			{ HotkeyAction::SelectLeft, MakeHotkeyBinding(true, false, false, 'Y') },
			{ HotkeyAction::Deselect, MakeHotkeyBinding(true, true, false, 'A') },
			{ HotkeyAction::ToggleClip, MakeHotkeyBinding(false, false, false, 'D') },
			{ HotkeyAction::Freeze, MakeHotkeyBinding(false, true, false, 'R') },
			{ HotkeyAction::ExtractAudio, MakeHotkeyBinding(true, false, true, 'L') },
			{ HotkeyAction::ToggleLink, MakeHotkeyBinding(true, true, false, 'L') },
			{ HotkeyAction::ToggleFullscreen, MakeHotkeyBinding(true, false, false, 'F') },
			{ HotkeyAction::Fullscreen, MakeHotkeyBinding(true, true, false, 'F') },
			{ HotkeyAction::PasteAttributes, MakeHotkeyBinding(false, false, true, 'V') },
			{ HotkeyAction::SaveAs, MakeHotkeyBinding(true, true, false, 'S') },
			{ HotkeyAction::ExportFrame, MakeHotkeyBinding(true, false, true, 'G') },
		});
	}

	const std::vector<HotkeyActionInfo>& GetHotkeyActions()
	{
		static const std::vector<HotkeyActionInfo> actions = CreateHotkeyActions();
		return actions;
	}

	int GetHotkeyActionIndex(HotkeyAction action)
	{
		const std::vector<HotkeyActionInfo>& actions = GetHotkeyActions();
		for (int i = 0; i < (int)actions.size(); i++)
		{
			if (actions[i].action == action)
				return i;
		}

		return -1;
	}

	std::wstring GetHotkeyCategoryName(HotkeyCategory category)
	{
		switch (category)
		{
			case HotkeyCategory::Timeline: return Tr(L"Timeline");
			case HotkeyCategory::Player: return Tr(L"Player");
			case HotkeyCategory::Main: return Tr(L"General");
			case HotkeyCategory::Other: return Tr(L"Other");
		}

		return L"";
	}

	std::wstring GetHotkeyKeyLabel(int key)
	{
		if (key >= 'A' && key <= 'Z')
			return std::wstring(1, (wchar_t)key);
		if (key >= '0' && key <= '9')
			return std::wstring(1, (wchar_t)key);
		if (key >= VK_F1 && key <= VK_F24)
			return L"F" + std::to_wstring(key - VK_F1 + 1);
		if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
			return L"Num " + std::to_wstring(key - VK_NUMPAD0);

		switch (key)
		{
			case VK_SPACE: return L"Space";
			case VK_RETURN: return L"Enter";
			case VK_ESCAPE: return L"Esc";
			case VK_TAB: return L"Tab";
			case VK_BACK: return L"Backspace";
			case VK_DELETE: return L"Delete";
			case VK_INSERT: return L"Insert";
			case VK_HOME: return L"Home";
			case VK_END: return L"End";
			case VK_PRIOR: return L"PgUp";
			case VK_NEXT: return L"PgDn";
			case VK_LEFT: return L"←";
			case VK_RIGHT: return L"→";
			case VK_UP: return L"↑";
			case VK_DOWN: return L"↓";
			case VK_ADD: return L"+";
			case VK_SUBTRACT: return L"−";
			case VK_OEM_PLUS: return L"+";
			case VK_OEM_MINUS: return L"−";
			case VK_OEM_COMMA: return L",";
			case VK_OEM_PERIOD: return L".";
			case VK_OEM_1: return L";";
			case VK_OEM_2: return L"/";
			case VK_OEM_3: return L"~";
			case VK_OEM_4: return L"[";
			case VK_OEM_5: return L"\\";
			case VK_OEM_6: return L"]";
			case VK_OEM_7: return L"'";
			case (int)HotkeySpecialKey::Scroll: return Tr(L"Scroll");
			case (int)HotkeySpecialKey::HoldControl: return Tr(L"Hold Ctrl");
			case (int)HotkeySpecialKey::MouseLeft: return Tr(L"LMB");
			default: return L"?";
		}
	}

	std::wstring FormatHotkeyBinding(const HotkeyBinding& binding, bool compact)
	{
		if (binding.IsAssigned() == false)
			return L"";
		if (binding.key == (int)HotkeySpecialKey::HoldControl)
			return Tr(L"Hold Ctrl");

		std::vector<std::wstring> parts;
		if (binding.control)
			parts.push_back(L"Ctrl");
		if (binding.shift)
			parts.push_back(L"Shift");
		if (binding.alt)
			parts.push_back(L"Alt");
		parts.push_back(GetHotkeyKeyLabel(binding.key));

		std::wstring result;
		for (int i = 0; i < (int)parts.size(); i++)
		{
			if (i > 0)
				result += compact ? L"+" : L" + ";
			result += parts[i];
		}

		return result;
	}

	bool IsHotkeyModifierKey(int virtualKey)
	{
		switch (virtualKey)
		{
			case VK_CONTROL:
			case VK_LCONTROL:
			case VK_RCONTROL:
			case VK_SHIFT:
			case VK_LSHIFT:
			case VK_RSHIFT:
			case VK_MENU:
			case VK_LMENU:
			case VK_RMENU:
			case VK_LWIN:
			case VK_RWIN:
				return true;
			default:
				return false;
		}
	}

	bool HotkeyBindingMatches(const HotkeyBinding& binding, const KeyEventArgs& e)
	{
		if (binding.IsAssigned() == false || binding.key >= (int)HotkeySpecialKey::Scroll)
			return false;

		bool shift = e.shift;
		int key = NormalizeHotkeyKey(e.virtualKey, shift);
		return binding.key == key && binding.control == e.control && binding.shift == shift && binding.alt == e.alt;
	}

	HotkeyBinding HotkeyBindingFromKeyEvent(const KeyEventArgs& e)
	{
		HotkeyBinding binding;
		bool shift = e.shift;
		binding.key = NormalizeHotkeyKey(e.virtualKey, shift);
		binding.control = e.control;
		binding.shift = shift;
		binding.alt = e.alt;
		return binding;
	}

	bool HotkeyBinding::IsAssigned() const
	{
		return this->key != 0;
	}

	bool HotkeyBinding::operator==(const HotkeyBinding& other) const
	{
		return this->control == other.control && this->shift == other.shift && this->alt == other.alt && this->key == other.key;
	}

	bool HotkeyBinding::operator!=(const HotkeyBinding& other) const
	{
		return !(*this == other);
	}

	std::function<void()> HotkeySettings::onImported;

	/* The names of the sections in the file. The first and the last one were the only two sets before there were profiles. */
	static const wchar_t* const profileSections[(int)HotkeyProfile::Count] = { L"Set 1", L"Premiere", L"Resolve", L"Set 2" };




	HotkeySettings::HotkeySettings()
	{
		this->EnsureSized();
	}

	/* The keys a profile has until somebody changes them. */
	const std::vector<HotkeyBinding>& HotkeySettings::GetDefaults(int preset)
	{
		static const std::vector<HotkeyBinding> standard = CreateHotkeyDefaults({});
		static const std::vector<HotkeyBinding> premiere = CreatePremiereDefaults();
		static const std::vector<HotkeyBinding> resolve = CreateResolveDefaults();
		return preset == (int)HotkeyProfile::Premiere ? premiere : preset == (int)HotkeyProfile::Resolve ? resolve : standard;
	}

	void HotkeySettings::EnsureSized()
	{
		for (int p = 0; p < presetCount; p++)
		{
			if (this->presets[p].size() != GetDefaults(p).size())
				this->presets[p] = GetDefaults(p);
		}
	}

	static std::wstring GetHotkeyFile()
	{
		wchar_t folder[MAX_PATH] = {};
		if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, folder)))
			return L"";

		std::wstring path = std::wstring(folder) + L"\\QuickCut";
		CreateDirectoryW(path.c_str(), nullptr);
		return path + L"\\hotkeys.ini";
	}

	/* Only what differs from the defaults is in the file, by the English name of the action. */
	void HotkeySettings::Load()
	{
		std::wstring path = GetHotkeyFile();
		const std::vector<HotkeyActionInfo>& actions = GetHotkeyActions();
		this->ResetAll();

		/* Files from before the profiles only have the number of the set. */
		wchar_t profile[64] = {};
		GetPrivateProfileStringW(L"Shortcuts", L"Profile", L"", profile, 64, path.c_str());
		if (profile[0] == L'\0')
			this->SetPreset(GetPrivateProfileIntW(L"Shortcuts", L"Set", 0, path.c_str()) == 1 ? (int)HotkeyProfile::Own : (int)HotkeyProfile::QuickCut);
		for (int preset = 0; preset < presetCount; preset++)
		{
			if (_wcsicmp(profile, profileSections[preset]) == 0)
				this->SetPreset(preset);
		}

		for (int preset = 0; preset < presetCount; preset++)
		{
			std::wstring section = profileSections[preset];
			for (size_t i = 0; i < actions.size(); i++)
			{
				int value = (int)GetPrivateProfileIntW(section.c_str(), actions[i].label.c_str(), -1, path.c_str());
				if (value < 0)
					continue;

				HotkeyBinding binding;
				binding.key = value & 0xFFFF;
				binding.control = (value & 0x10000) != 0;
				binding.shift = (value & 0x20000) != 0;
				binding.alt = (value & 0x40000) != 0;
				this->presets[preset][i] = binding;
			}
		}
	}

	void HotkeySettings::Save() const
	{
		std::wstring path = GetHotkeyFile();
		const std::vector<HotkeyActionInfo>& actions = GetHotkeyActions();
		WritePrivateProfileStringW(L"Shortcuts", L"Set", nullptr, path.c_str());
		WritePrivateProfileStringW(L"Shortcuts", L"Profile", profileSections[this->activePreset], path.c_str());
		for (int preset = 0; preset < presetCount; preset++)
		{
			std::wstring section = profileSections[preset];
			for (size_t i = 0; i < actions.size(); i++)
			{
				const HotkeyBinding& binding = this->presets[preset][i];
				std::wstring value = std::to_wstring(binding.key | (binding.control ? 0x10000 : 0) | (binding.shift ? 0x20000 : 0) | (binding.alt ? 0x40000 : 0));
				bool isDefault = binding == GetDefaults(preset)[i];
				WritePrivateProfileStringW(section.c_str(), actions[i].label.c_str(), isDefault ? nullptr : value.c_str(), path.c_str());
			}
		}
	}

	/* Every section as it is, an empty one takes the old keys away. */
	static bool CopyHotkeySections(const std::wstring& from, const std::wstring& to)
	{
		bool isDone = true;
		std::vector<wchar_t> text(32767, L'\0');
		auto copy = [&](const wchar_t* section)
		{
			text.assign(text.size(), L'\0'); // The list ends with two zeros.
			GetPrivateProfileSectionW(section, text.data(), (DWORD)text.size(), from.c_str());
			isDone = WritePrivateProfileSectionW(section, text.data(), to.c_str()) != FALSE && isDone;
		};
		copy(L"Shortcuts");
		for (const wchar_t* section : profileSections)
			copy(section);
		return isDone;
	}

	bool HotkeySettings::Export(const std::wstring& path)
	{
		/* The file of an older version gets its new form first. */
		HotkeySettings current;
		current.Load();
		current.Save();
		return CopyHotkeySections(GetHotkeyFile(), path);
	}

	bool HotkeySettings::Import(const std::wstring& path)
	{
		wchar_t profile[64] = {};
		GetPrivateProfileStringW(L"Shortcuts", L"Profile", L"", profile, 64, path.c_str());
		if (profile[0] == L'\0' || CopyHotkeySections(path, GetHotkeyFile()) == false)
			return false;

		if (onImported)
			onImported();
		return true;
	}

	int HotkeySettings::GetPreset() const
	{
		return this->activePreset;
	}

	void HotkeySettings::SetPreset(int preset)
	{
		this->activePreset = std::max(0, std::min(presetCount - 1, preset));
	}

	int HotkeySettings::GetPresetCount()
	{
		return presetCount;
	}

	std::wstring HotkeySettings::GetPresetName(int preset)
	{
		switch ((HotkeyProfile)preset)
		{
			case HotkeyProfile::Premiere: return L"Adobe Premiere Pro";
			case HotkeyProfile::Resolve: return L"DaVinci Resolve";
			case HotkeyProfile::Own: return Tr(L"My shortcuts");
			default: return L"QuickCut";
		}
	}

	HotkeyBinding HotkeySettings::GetBinding(HotkeyAction action) const
	{
		int index = GetHotkeyActionIndex(action);
		return index >= 0 ? this->GetBindingAt(index) : HotkeyBinding{};
	}

	const HotkeyBinding& HotkeySettings::GetBindingAt(int actionIndex) const
	{
		int preset = std::max(0, std::min(presetCount - 1, this->activePreset));
		const std::vector<HotkeyBinding>& table = this->presets[preset];
		if (actionIndex < 0 || actionIndex >= (int)table.size())
		{
			static const HotkeyBinding empty;
			return empty;
		}

		return table[actionIndex];
	}

	void HotkeySettings::SetBinding(int actionIndex, const HotkeyBinding& binding, bool clearConflicts)
	{
		this->EnsureSized();
		int preset = std::max(0, std::min(presetCount - 1, this->activePreset));
		std::vector<HotkeyBinding>& table = this->presets[preset];
		if (actionIndex < 0 || actionIndex >= (int)table.size())
			return;

		if (clearConflicts && binding.IsAssigned())
		{
			for (int i = 0; i < (int)table.size(); i++)
			{
				if (i != actionIndex && table[i] == binding)
					table[i] = HotkeyBinding{};
			}
		}

		table[actionIndex] = binding;
	}

	void HotkeySettings::ClearBinding(int actionIndex)
	{
		int preset = std::max(0, std::min(presetCount - 1, this->activePreset));
		std::vector<HotkeyBinding>& table = this->presets[preset];
		if (actionIndex >= 0 && actionIndex < (int)table.size())
			table[actionIndex] = HotkeyBinding{};
	}

	int HotkeySettings::FindConflict(int actionIndex, const HotkeyBinding& binding) const
	{
		if (binding.IsAssigned() == false)
			return -1;

		int preset = std::max(0, std::min(presetCount - 1, this->activePreset));
		const std::vector<HotkeyBinding>& table = this->presets[preset];
		for (int i = 0; i < (int)table.size(); i++)
		{
			if (i != actionIndex && table[i] == binding)
				return i;
		}

		return -1;
	}

	int HotkeySettings::FindAction(const KeyEventArgs& e) const
	{
		int preset = std::max(0, std::min(presetCount - 1, this->activePreset));
		const std::vector<HotkeyBinding>& table = this->presets[preset];
		for (int i = 0; i < (int)table.size(); i++)
		{
			if (HotkeyBindingMatches(table[i], e))
				return i;
		}

		return -1;
	}

	void HotkeySettings::ResetCategory(HotkeyCategory category)
	{
		this->EnsureSized();
		int preset = std::max(0, std::min(presetCount - 1, this->activePreset));
		std::vector<HotkeyBinding>& table = this->presets[preset];
		const std::vector<HotkeyActionInfo>& actions = GetHotkeyActions();
		for (int i = 0; i < (int)actions.size() && i < (int)table.size(); i++)
		{
			if (actions[i].category == category)
				table[i] = GetDefaults(preset)[i];
		}
	}

	void HotkeySettings::ResetAll()
	{
		for (int p = 0; p < presetCount; p++)
			this->presets[p] = GetDefaults(p);
	}

	bool HotkeySettings::operator==(const HotkeySettings& other) const
	{
		if (this->activePreset != other.activePreset)
			return false;
		for (int p = 0; p < presetCount; p++)
		{
			if (this->presets[p] != other.presets[p])
				return false;
		}

		return true;
	}

	bool HotkeySettings::operator!=(const HotkeySettings& other) const
	{
		return !(*this == other);
	}




	HotkeysDialog::HotkeysDialog(const HotkeySettings& settings) : original(settings), working(settings)
	{
		navigatesParts = true;
		this->focusable = true;
		this->accessibleName = Tr(L"Keyboard shortcuts");
		this->shadowMargin = 16.0f;
		this->padding = 0.0f;
		this->cornerRadius = 8.0f;
		this->backgroundColor = Theme::GetPalette().solidBackgroundBase;
		this->surfaceColor = this->backgroundColor;
	}

	void HotkeysDialog::OnThemeChanged()
	{
		this->backgroundColor = this->GetPalette().solidBackgroundBase;
		Popup::OnThemeChanged();
	}

	/* In the middle of the window, a low one gets a shorter list. The top stays where it is when a category has fewer rows. */
	void HotkeysDialog::FitInto(Size client)
	{
		const float margin = 8.0f;
		const float fixedHeight = panelTop + panelPadding * 2.0f + 64.0f;
		float m = this->shadowMargin;
		this->contentWidth = std::max(600.0f, std::min(800.0f, client.width - margin * 2.0f));
		this->wrappedLabels.clear();
		this->listHeightLimit = std::max(rowMinHeight * 3.0f, std::min(maxListHeight, client.height - margin * 2.0f - fixedHeight));

		float x = std::max(margin, std::round((client.width - contentWidth) * 0.5f));
		float y = std::max(margin, std::round((client.height - this->listHeightLimit - fixedHeight) * 0.5f));
		this->SetBounds(x - m, y - m, contentWidth + m * 2.0f, this->GetContentHeight() + m * 2.0f);
		this->SetScroll(this->scrollY);
	}

	void HotkeysDialog::ShowAt(Window* window)
	{
		if (window == nullptr)
			return;

		this->FitInto(window->GetLogicalSize());
		window->OpenPopup(std::unique_ptr<Control>(this), Point(this->bounds.x, this->bounds.y));
		window->SetFocusControl(this, false);
	}

	const HotkeySettings& HotkeysDialog::GetWorkingSettings() const
	{
		return this->working;
	}

	bool HotkeysDialog::IsDirty() const
	{
		return this->working != this->original;
	}

	std::vector<int> HotkeysDialog::GetCategoryActions(HotkeyCategory category) const
	{
		std::vector<int> indices;
		const std::vector<HotkeyActionInfo>& actions = GetHotkeyActions();
		for (int i = 0; i < (int)actions.size(); i++)
		{
			if (actions[i].category == category)
				indices.push_back(i);
		}

		return indices;
	}

	/* The label column always has the same width, so every label is measured once and then remembered. */
	const std::vector<std::wstring>& HotkeysDialog::WrapLabel(const std::wstring& text, float maxWidth) const
	{
		auto known = this->wrappedLabels.find(text);
		if (known != this->wrappedLabels.end())
			return known->second;

		Font font = Typography::GetBodyFont();
		std::vector<std::wstring> lines;
		std::wstring current;
		size_t start = 0;
		while (start <= text.size())
		{
			size_t end = text.find(L' ', start);
			std::wstring word = text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
			if (word.empty() == false)
			{
				std::wstring candidate = current.empty() ? word : current + L" " + word;
				if (current.empty() == false && Graphics::MeasureText(candidate, font).width > maxWidth)
				{
					lines.push_back(current);
					current = word;
				}
				else
					current = candidate;
			}

			if (end == std::wstring::npos)
				break;
			start = end + 1;
		}

		if (current.empty() == false || lines.empty())
			lines.push_back(current);
		return this->wrappedLabels[text] = std::move(lines);
	}

	float HotkeysDialog::GetLabelWidth() const
	{
		float listWidth = contentWidth - panelSide * 2.0f - panelPadding * 2.0f - 14.0f;
		float columnWidth = listWidth * 0.5f;
		return columnWidth - 14.0f - 10.0f - keyAreaWidth;
	}

	std::vector<HotkeysDialog::RowLayout> HotkeysDialog::BuildRows(HotkeyCategory category, float& totalHeight) const
	{
		std::vector<RowLayout> rows;
		std::vector<int> indices = this->GetCategoryActions(category);
		const std::vector<HotkeyActionInfo>& actions = GetHotkeyActions();
		int count = (int)indices.size();
		int leftCount = (count + 1) / 2;
		float labelWidth = this->GetLabelWidth();
		float y = 0.0f;

		for (int i = 0; i < leftCount; i++)
		{
			RowLayout row;
			row.leftAction = indices[i];
			row.rightAction = (i + leftCount < count) ? indices[i + leftCount] : -1;
			int leftLines = (int)this->WrapLabel(actions[row.leftAction].GetLabel(), labelWidth).size();
			int rightLines = row.rightAction >= 0 ? (int)this->WrapLabel(actions[row.rightAction].GetLabel(), labelWidth).size() : 0;
			int lineCount = std::max(1, std::max(leftLines, rightLines));
			row.height = std::max(rowMinHeight, (float)lineCount * rowLineHeight + 8.0f);
			row.top = y;
			y += row.height;
			rows.push_back(row);
		}

		totalHeight = y;
		return rows;
	}

	float HotkeysDialog::GetPanelHeight() const
	{
		float totalHeight = 0.0f;
		this->BuildRows(this->activeCategory, totalHeight);
		float listHeight = std::min(totalHeight, this->listHeightLimit);
		return std::max(rowMinHeight, listHeight) + panelPadding * 2.0f;
	}

	float HotkeysDialog::GetContentHeight() const
	{
		return panelTop + this->GetPanelHeight() + 16.0f + 32.0f + 16.0f;
	}

	Rect HotkeysDialog::GetCloseBounds() const
	{
		float m = this->shadowMargin;
		return Rect(m + contentWidth - panelSide - 28.0f, m + 8.0f, 28.0f, 28.0f);
	}

	Rect HotkeysDialog::GetTabBounds(int index) const
	{
		float m = this->shadowMargin;
		float x = m + panelSide;
		float y = m + 46.0f;
		Font font = Typography::GetBodyFont();
		for (int i = 0; i < 4; i++)
		{
			std::wstring title = GetHotkeyCategoryName((HotkeyCategory)i);
			float width = std::max(48.0f, Graphics::MeasureText(title, font).width + 28.0f);
			if (i == index)
				return Rect(x, y, width, 32.0f);
			x += width + 4.0f;
		}

		return Rect();
	}

	int HotkeysDialog::GetTabAt(Point point) const
	{
		for (int i = 0; i < 4; i++)
		{
			if (this->GetTabBounds(i).Contains(point))
				return i;
		}

		return -1;
	}

	Rect HotkeysDialog::GetPresetBounds() const
	{
		float m = this->shadowMargin;
		return Rect(m + contentWidth - panelSide - 176.0f, m + 46.0f, 176.0f, 32.0f);
	}

	Rect HotkeysDialog::GetPresetOptionBounds(int index) const
	{
		Rect preset = this->GetPresetBounds();
		return Rect(preset.x, preset.Bottom() + 2.0f + index * 32.0f, preset.width, 32.0f);
	}

	Rect HotkeysDialog::GetPanelBounds() const
	{
		float m = this->shadowMargin;
		return Rect(m + panelSide, m + panelTop, contentWidth - panelSide * 2.0f, this->GetPanelHeight());
	}

	Rect HotkeysDialog::GetListBounds() const
	{
		Rect panel = this->GetPanelBounds();
		return Rect(panel.x + panelPadding, panel.y + panelPadding, panel.width - panelPadding * 2.0f - 14.0f, panel.height - panelPadding * 2.0f);
	}

	float HotkeysDialog::GetDividerX() const
	{
		Rect list = this->GetListBounds();
		return list.x + list.width * 0.5f;
	}

	Rect HotkeysDialog::GetColumnRowBounds(bool rightColumn, const RowLayout& row) const
	{
		Rect list = this->GetListBounds();
		float dividerX = this->GetDividerX();
		float y = list.y + row.top - this->scrollY;
		if (rightColumn)
			return Rect(dividerX + 2.0f, y, list.Right() - dividerX - 2.0f, row.height);
		return Rect(list.x, y, dividerX - list.x - 2.0f, row.height);
	}

	Rect HotkeysDialog::GetKeyAreaBounds(bool rightColumn, const Rect& rowBounds) const
	{
		Rect list = this->GetListBounds();
		float dividerX = this->GetDividerX();
		float columnRight = rightColumn ? list.Right() : dividerX - 2.0f;
		return Rect(columnRight - 12.0f - keyAreaWidth, rowBounds.y + (rowBounds.height - 28.0f) * 0.5f, keyAreaWidth, 28.0f);
	}

	Rect HotkeysDialog::GetFieldBounds(bool rightColumn, const Rect& rowBounds) const
	{
		Rect keyArea = this->GetKeyAreaBounds(rightColumn, rowBounds);
		return Rect(keyArea.x, keyArea.y, fieldWidth, keyArea.height);
	}

	Rect HotkeysDialog::GetClearBounds(bool rightColumn, const Rect& rowBounds) const
	{
		Rect keyArea = this->GetKeyAreaBounds(rightColumn, rowBounds);
		return Rect(keyArea.Right() - 24.0f, keyArea.y + 3.0f, clearWidth, 22.0f);
	}

	Rect HotkeysDialog::GetFooterButtonBounds(int index) const
	{
		Rect panel = this->GetPanelBounds();
		float m = this->shadowMargin;
		float y = panel.Bottom() + 16.0f;
		Rect reset(m + panelSide, y, 84.0f, 32.0f);
		Rect cancel(m + contentWidth - panelSide - 92.0f, y, 92.0f, 32.0f);
		Rect save(cancel.x - 10.0f - 96.0f, y, 96.0f, 32.0f);
		if (index == 0)
			return reset;
		if (index == 1)
			return save;
		if (index == 2)
			return cancel;
		return Rect();
	}

	int HotkeysDialog::GetFooterButtonAt(Point point) const
	{
		for (int i = 0; i < 3; i++)
		{
			if (this->GetFooterButtonBounds(i).Contains(point))
				return i;
		}

		return -1;
	}

	Rect HotkeysDialog::GetScrollTrackBounds() const
	{
		Rect panel = this->GetPanelBounds();
		Rect list = this->GetListBounds();
		return Rect(panel.Right() - 12.0f, list.y + 4.0f, scrollBarWidth, std::max(1.0f, list.height - 8.0f));
	}

	Rect HotkeysDialog::GetScrollThumbBounds() const
	{
		float totalHeight = 0.0f;
		this->BuildRows(this->activeCategory, totalHeight);
		Rect list = this->GetListBounds();
		if (totalHeight <= list.height + 0.5f)
			return Rect();

		Rect track = this->GetScrollTrackBounds();
		float thumbHeight = std::min(track.height, std::max(28.0f, track.height * list.height / totalHeight));
		float maxScroll = std::max(1.0f, totalHeight - list.height);
		float t = std::max(0.0f, std::min(1.0f, this->scrollY / maxScroll));
		return Rect(track.x, track.y + (track.height - thumbHeight) * t, track.width, thumbHeight);
	}

	float HotkeysDialog::GetMaxScroll() const
	{
		float totalHeight = 0.0f;
		this->BuildRows(this->activeCategory, totalHeight);
		Rect list = this->GetListBounds();
		return std::max(0.0f, totalHeight - list.height);
	}

	void HotkeysDialog::SetScroll(float value)
	{
		value = std::max(0.0f, std::min(this->GetMaxScroll(), value));
		if (std::fabs(value - this->scrollY) < 0.01f)
			return;

		this->scrollY = value;
		this->Invalidate();
	}

	void HotkeysDialog::UpdateDialogHeight()
	{
		float m = this->shadowMargin;
		float newHeight = this->GetContentHeight() + m * 2.0f;
		this->SetBounds(this->bounds.x, this->bounds.y, this->bounds.width, newHeight);
	}

	int HotkeysDialog::FindRowIndexForAction(const std::vector<RowLayout>& rows, int actionIndex) const
	{
		for (int i = 0; i < (int)rows.size(); i++)
		{
			if (rows[i].leftAction == actionIndex || rows[i].rightAction == actionIndex)
				return i;
		}

		return -1;
	}

	int HotkeysDialog::RowActionAt(Point point, bool& onClear, Rect& rowBounds) const
	{
		onClear = false;
		Rect list = this->GetListBounds();
		if (list.Contains(point) == false)
			return -1;

		float totalHeight = 0.0f;
		std::vector<RowLayout> rows = this->BuildRows(this->activeCategory, totalHeight);
		float localY = point.y - list.y + this->scrollY;
		int rowIndex = -1;
		for (int i = 0; i < (int)rows.size(); i++)
		{
			if (localY >= rows[i].top && localY < rows[i].top + rows[i].height)
			{
				rowIndex = i;
				break;
			}
		}

		if (rowIndex < 0)
			return -1;

		bool rightColumn = point.x >= this->GetDividerX();
		int action = rightColumn ? rows[rowIndex].rightAction : rows[rowIndex].leftAction;
		if (action < 0)
			return -1;

		rowBounds = this->GetColumnRowBounds(rightColumn, rows[rowIndex]);
		onClear = this->GetClearBounds(rightColumn, rowBounds).Contains(point);
		return action;
	}

	void HotkeysDialog::SelectCategory(HotkeyCategory category)
	{
		this->activeCategory = category;
		this->scrollY = 0.0f;
		this->presetOpen = false;
		this->captureAction = -1;
		this->hotAction = -1;
		this->hotPart = 0;
		this->pressedPart = 0;
		this->pressedAction = -1;
		this->pressedCategory = -1;
		this->pressedFooter = -1;
		this->UpdateDialogHeight();
		this->Invalidate();
	}

	void HotkeysDialog::SelectPreset(int preset)
	{
		this->working.SetPreset(preset);
		this->scrollY = 0.0f;
		this->presetOpen = false;
		this->presetHot = -1;
		this->captureAction = -1;
		this->hotAction = -1;
		this->Invalidate();
	}

	void HotkeysDialog::BeginCapture(int actionIndex)
	{
		this->captureAction = actionIndex;
		this->Invalidate();
	}

	void HotkeysDialog::CancelCapture()
	{
		this->captureAction = -1;
		this->Invalidate();
	}

	void HotkeysDialog::FinishCapture(const HotkeyBinding& binding)
	{
		if (this->captureAction < 0)
			return;

		this->working.SetBinding(this->captureAction, binding, true);
		this->captureAction = -1;
		this->Invalidate();
	}

	void HotkeysDialog::ClearAction(int actionIndex)
	{
		this->working.ClearBinding(actionIndex);
		if (this->captureAction == actionIndex)
			this->captureAction = -1;
		this->Invalidate();
	}

	void HotkeysDialog::PerformClose()
	{
		if (this->window != nullptr)
			this->window->ClosePopup();
	}

	void HotkeysDialog::PaintTab(Graphics& graphics, int index, const Rect& bounds, bool selected, bool hot, bool pressed, Color surface)
	{
		const Palette& palette = this->GetPalette();
		Color fill = Color::Transparent();
		if (pressed)
			fill = palette.controlFillTertiary;
		else if (selected)
			fill = palette.controlFillSecondary;
		else if (hot)
			fill = palette.subtleFillSecondary;

		Color background = Rendering::Compose(fill, surface);
		graphics.FillRoundedRectangle(fill, bounds, 4.0f);
		if (selected)
			graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeSecondary, background), bounds, 4.0f, 1.0f);

		Color text = selected ? palette.textPrimary : palette.textSecondary;
		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		format.vertical = VerticalAlignment::Center;
		graphics.DrawText(GetHotkeyCategoryName((HotkeyCategory)index), Typography::GetBodyFont(), bounds, Rendering::Compose(text, background), background, format);
	}

	void HotkeysDialog::PaintMouseKeycap(Graphics& graphics, const Rect& bounds)
	{
		Color fill = Color::FromArgb(255, 245, 245, 245);
		Color border = Color::FromArgb(255, 208, 208, 208);
		Color ink = Color::FromArgb(255, 26, 26, 26);
		graphics.FillRoundedRectangle(fill, bounds, 4.0f);
		graphics.DrawRoundedRectangle(border, bounds, 4.0f, 1.0f);

		float cx = bounds.x + bounds.width * 0.5f;
		float cy = bounds.y + bounds.height * 0.5f;
		graphics.FillPolygon(ink, { Point(cx - 3.5f, cy - 6.0f), Point(cx - 3.5f, cy + 5.0f), Point(cx - 0.5f, cy + 2.2f), Point(cx + 2.0f, cy + 6.0f), Point(cx + 4.0f, cy + 5.0f), Point(cx + 1.5f, cy + 1.4f), Point(cx + 5.0f, cy + 1.4f) });
	}

	void HotkeysDialog::PaintKeycaps(Graphics& graphics, const HotkeyBinding& binding, const Rect& area)
	{
		if (binding.IsAssigned() == false)
			return;

		Font font = Typography::GetFont(TextStyle::Caption);
		Color badgeFill = Color::FromArgb(255, 245, 245, 245);
		Color badgeBorder = Color::FromArgb(255, 208, 208, 208);
		Color badgeText = Color::FromArgb(255, 26, 26, 26);

		if (binding.key == (int)HotkeySpecialKey::HoldControl)
		{
			std::wstring label = GetHotkeyKeyLabel(binding.key);
			float width = Graphics::MeasureText(label, font).width + 20.0f;
			Rect badge(area.Right() - width, area.y + (area.height - 22.0f) * 0.5f, width, 22.0f);
			graphics.FillRoundedRectangle(badgeFill, badge, 4.0f);
			graphics.DrawRoundedRectangle(badgeBorder, badge, 4.0f, 1.0f);
			TextFormat format;
			format.horizontal = TextHorizontalAlignment::Center;
			format.vertical = VerticalAlignment::Center;
			graphics.DrawText(label, font, badge, badgeText, badgeFill, format);
			return;
		}

		struct Token
		{
			std::wstring text;
			bool mouse = false;
			bool wide = false;
		};

		std::vector<Token> tokens;
		if (binding.control)
			tokens.push_back({ L"Ctrl", false, false });
		if (binding.shift)
			tokens.push_back({ L"Shift", false, false });
		if (binding.alt)
			tokens.push_back({ L"Alt", false, false });
		if (binding.key == (int)HotkeySpecialKey::MouseLeft)
			tokens.push_back({ L"", true, false });
		else if (binding.key == (int)HotkeySpecialKey::Scroll)
			tokens.push_back({ Tr(L"Scroll"), false, true });
		else
			tokens.push_back({ GetHotkeyKeyLabel(binding.key), false, false });

		float gap = 5.0f;
		float totalWidth = 0.0f;
		std::vector<float> widths;
		for (const Token& token : tokens)
		{
			float width = 22.0f;
			if (token.mouse == false)
			{
				float textWidth = Graphics::MeasureText(token.text, font).width;
				width = token.wide ? std::max(24.0f, textWidth + 14.0f) : std::max(20.0f, textWidth + 12.0f);
			}

			widths.push_back(width);
			totalWidth += width;
		}

		totalWidth += gap * std::max(0, (int)tokens.size() - 1);
		float x = area.Right() - totalWidth;
		float y = area.y + (area.height - 20.0f) * 0.5f;

		for (int i = 0; i < (int)tokens.size(); i++)
		{
			const Token& token = tokens[i];
			float width = widths[i];
			Rect badge(x, y, width, 20.0f);
			if (token.mouse)
				this->PaintMouseKeycap(graphics, badge);
			else
			{
				graphics.FillRoundedRectangle(badgeFill, badge, 4.0f);
				graphics.DrawRoundedRectangle(badgeBorder, badge, 4.0f, 1.0f);
				TextFormat format;
				format.horizontal = TextHorizontalAlignment::Center;
				format.vertical = VerticalAlignment::Center;
				graphics.DrawText(token.text, font, badge, badgeText, badgeFill, format);
			}

			x += width + gap;
		}
	}

	void HotkeysDialog::PaintRowContent(Graphics& graphics, int actionIndex, const Rect& rowBounds, bool rightColumn, bool hot, bool capturing, Color surface)
	{
		const Palette& palette = this->GetPalette();
		const std::vector<HotkeyActionInfo>& actions = GetHotkeyActions();
		if (actionIndex < 0 || actionIndex >= (int)actions.size())
			return;

		Color rowFill = capturing ? palette.controlFillTertiary : hot ? palette.subtleFillTertiary : Color::Transparent();
		Color background = Rendering::Compose(rowFill, surface);
		if (rowFill.IsTransparent() == false)
			graphics.FillRoundedRectangle(rowFill, rowBounds.Inflate(-2.0f, -2.0f), 4.0f);

		std::vector<std::wstring> lines = this->WrapLabel(actions[actionIndex].GetLabel(), this->GetLabelWidth());
		float labelHeight = (float)lines.size() * rowLineHeight;
		float startY = rowBounds.y + (rowBounds.height - labelHeight) * 0.5f;
		TextFormat labelFormat;
		labelFormat.vertical = VerticalAlignment::Center;
		labelFormat.singleLine = true;
		labelFormat.ellipsis = false;
		for (int i = 0; i < (int)lines.size(); i++)
		{
			Rect lineRect(rowBounds.x + 14.0f, startY + i * rowLineHeight, this->GetLabelWidth(), rowLineHeight);
			graphics.DrawText(lines[i], Typography::GetBodyFont(), lineRect, Rendering::Compose(palette.textPrimary, background), background, labelFormat);
		}

		HotkeyBinding binding = this->working.GetBindingAt(actionIndex);
		Rect keyArea = this->GetKeyAreaBounds(rightColumn, rowBounds);
		Rect field = this->GetFieldBounds(rightColumn, rowBounds);
		Rect clear = this->GetClearBounds(rightColumn, rowBounds);
		bool showField = hot || capturing;

		if (showField)
		{
			Color fieldFill = capturing ? palette.controlFillInputActive : palette.controlFillTertiary;
			Color fieldBorder = capturing ? palette.accentDefault : palette.controlStrokeSecondary;
			Color fieldBackground = Rendering::Compose(fieldFill, background);
			graphics.FillRoundedRectangle(fieldFill, field, 4.0f);
			graphics.DrawRoundedRectangle(Rendering::Compose(fieldBorder, fieldBackground), field, 4.0f, capturing ? 1.5f : 1.0f);

			if (binding.IsAssigned() == false && capturing)
			{
				TextFormat placeholderFormat;
				placeholderFormat.horizontal = TextHorizontalAlignment::Center;
				placeholderFormat.vertical = VerticalAlignment::Center;
				graphics.DrawText(Tr(L"Press..."), Typography::GetFont(TextStyle::Caption), field, Rendering::Compose(palette.textTertiary, fieldBackground), fieldBackground, placeholderFormat);
			}

			if (binding.IsAssigned())
			{
				Rect inner(field.x + 4.0f, field.y, field.width - 28.0f, field.height);
				this->PaintKeycaps(graphics, binding, inner);
			}

			if (this->hotClear && hot)
			{
				Color clearFill = palette.subtleFillSecondary;
				graphics.FillRoundedRectangle(clearFill, clear.Inflate(-2.0f, -2.0f), 4.0f);
			}

			Color clearColor = Rendering::Compose(hot ? palette.textPrimary : palette.textSecondary, background);
			Point center(clear.x + clear.width * 0.5f, clear.y + clear.height * 0.5f);
			graphics.DrawLine(clearColor, Point(center.x - 4.0f, center.y - 4.0f), Point(center.x + 4.0f, center.y + 4.0f), 1.3f);
			graphics.DrawLine(clearColor, Point(center.x + 4.0f, center.y - 4.0f), Point(center.x - 4.0f, center.y + 4.0f), 1.3f);
		}
		else if (binding.IsAssigned())
		{
			this->PaintKeycaps(graphics, binding, Rect(keyArea.x, keyArea.y, keyArea.width, keyArea.height));
		}
	}

	void HotkeysDialog::PaintFooterButton(Graphics& graphics, const Rect& bounds, const std::wstring& text, bool accent, bool enabled, bool hot, bool pressed, Color surface)
	{
		const Palette& palette = this->GetPalette();
		Color fill;
		Color border;
		Color textColor;

		if (accent)
		{
			fill = enabled ? palette.accentDefault : palette.accentDefault.WithAlphaFactor(0.35f);
			if (enabled && pressed)
				fill = palette.accentTertiary;
			else if (enabled && hot)
				fill = palette.accentSecondary;
			border = palette.controlStrokeOnAccentDefault;
			textColor = enabled ? palette.textOnAccentPrimary : palette.textDisabled;
		}
		else
		{
			fill = enabled ? palette.controlFillDefault : palette.controlFillDisabled;
			if (enabled && pressed)
				fill = palette.controlFillTertiary;
			else if (enabled && hot)
				fill = palette.controlFillSecondary;
			border = enabled ? palette.controlStrokeDefault : palette.controlStrokeSecondary;
			textColor = enabled ? palette.textPrimary : palette.textDisabled;
		}

		Color background = Rendering::Compose(fill, surface);
		graphics.FillRoundedRectangle(fill, bounds, Rendering::controlCornerRadius);
		graphics.DrawRoundedRectangle(Rendering::Compose(border, background), bounds, Rendering::controlCornerRadius, 1.0f);

		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		format.vertical = VerticalAlignment::Center;
		graphics.DrawText(text, Typography::GetBodyFont(), bounds, Rendering::Compose(textColor, background), background, format);
	}

	void HotkeysDialog::PaintPresetDropdown(Graphics& graphics, Color surface)
	{
		const Palette& palette = this->GetPalette();
		int count = HotkeySettings::GetPresetCount();
		Rect preset = this->GetPresetBounds();
		Rect box(preset.x, preset.Bottom() + 2.0f, preset.width, count * 32.0f + 4.0f);
		Color fill = palette.solidBackgroundTertiary;
		graphics.FillRoundedRectangle(fill, box, 4.0f);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeSecondary, surface), box, 4.0f, 1.0f);

		for (int i = 0; i < count; i++)
		{
			Rect option = this->GetPresetOptionBounds(i);
			bool selected = i == this->working.GetPreset();
			bool hot = i == this->hotPresetOption || i == this->presetHot;
			Color itemFill = selected ? palette.subtleFillSecondary : hot ? palette.subtleFillTertiary : Color::Transparent();
			Color itemBackground = Rendering::Compose(itemFill, fill);
			if (selected || hot)
				graphics.FillRoundedRectangle(itemFill, option.Inflate(-4.0f, -2.0f), 4.0f);

			TextFormat format;
			format.vertical = VerticalAlignment::Center;
			graphics.DrawText(HotkeySettings::GetPresetName(i), Typography::GetBodyFont(), Rect(option.x + 12.0f, option.y, option.width - 24.0f, option.height), Rendering::Compose(palette.textPrimary, itemBackground), itemBackground, format);
		}
	}

	void HotkeysDialog::PaintTooltip(Graphics& graphics, Color surface)
	{
		int actionIndex = this->captureAction >= 0 ? this->captureAction : ((this->hotPart == 1 || this->hotPart == 2) ? this->hotAction : -1);
		if (actionIndex < 0)
			return;

		float totalHeight = 0.0f;
		std::vector<RowLayout> rows = this->BuildRows(this->activeCategory, totalHeight);
		int rowIndex = this->FindRowIndexForAction(rows, actionIndex);
		if (rowIndex < 0)
			return;

		bool rightColumn = rows[rowIndex].rightAction == actionIndex;
		Rect rowBounds = this->GetColumnRowBounds(rightColumn, rows[rowIndex]);
		Rect list = this->GetListBounds();
		if (rowBounds.Bottom() <= list.y || rowBounds.y >= list.Bottom())
			return;

		std::wstring text = this->captureAction >= 0 ? Tr(L"Press the keys, Esc cancels") : Tr(L"Click to change the shortcut");
		Font font = Typography::GetFont(TextStyle::Caption);
		Size textSize = Graphics::MeasureText(text, font);
		float width = textSize.width + 16.0f;
		float height = 26.0f;
		Rect panel = this->GetPanelBounds();
		Rect clear = this->GetClearBounds(rightColumn, rowBounds);
		float m = this->shadowMargin;
		float x = clear.Right() - width;
		float y = rowBounds.Bottom() + 2.0f;
		if (y + height > panel.Bottom() - 4.0f)
			y = rowBounds.y - height - 2.0f;
		x = std::max(m + 8.0f, std::min(m + contentWidth - 8.0f - width, x));
		y = std::max(m + 8.0f, std::min(m + this->GetContentHeight() - 8.0f - height, y));

		const Palette& palette = this->GetPalette();
		Rect bubble(x, y, width, height);
		Color fill = palette.flyoutBackground;
		graphics.FillRoundedRectangle(fill, bubble, 4.0f);
		graphics.DrawRoundedRectangle(palette.flyoutStroke, bubble, 4.0f, 1.0f);
		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		format.vertical = VerticalAlignment::Center;
		graphics.DrawText(text, font, bubble, palette.textPrimary, fill, format);
	}

	void HotkeysDialog::OnPaint(Graphics& graphics)
	{
		Popup::OnPaint(graphics);

		const Palette& palette = this->GetPalette();
		Color surface = this->GetBackgroundColor();
		float m = this->shadowMargin;

		/* Title line and the close glyph. */
		TextFormat titleFormat;
		titleFormat.vertical = VerticalAlignment::Center;
		graphics.DrawText(Tr(L"Keyboard shortcuts"), Typography::GetFont(TextStyle::BodyStrong), Rect(m + panelSide, m + 8.0f, 400.0f, 28.0f), palette.textPrimary, surface, titleFormat);

		Rect close = this->GetCloseBounds();
		bool closeHot = this->hotPart == 3;
		bool closePressed = this->pressedPart == 3;
		if (closeHot || closePressed)
		{
			Color fill = closePressed ? palette.subtleFillTertiary : palette.subtleFillSecondary;
			graphics.FillRoundedRectangle(fill, close, 4.0f);
		}

		Color closeColor = Rendering::Compose(closeHot ? palette.textPrimary : palette.textSecondary, surface);
		Point closeCenter(close.x + close.width * 0.5f, close.y + close.height * 0.5f);
		graphics.DrawLine(closeColor, Point(closeCenter.x - 5.0f, closeCenter.y - 5.0f), Point(closeCenter.x + 5.0f, closeCenter.y + 5.0f), 1.4f);
		graphics.DrawLine(closeColor, Point(closeCenter.x + 5.0f, closeCenter.y - 5.0f), Point(closeCenter.x - 5.0f, closeCenter.y + 5.0f), 1.4f);

		/* Category tabs and the preset selector. */
		for (int i = 0; i < 4; i++)
		{
			bool selected = (int)this->activeCategory == i;
			bool hot = this->hotPart == 4 && this->hotCategory == i;
			bool pressed = this->pressedPart == 4 && this->pressedCategory == i;
			this->PaintTab(graphics, i, this->GetTabBounds(i), selected, hot, pressed, surface);
		}

		Rect preset = this->GetPresetBounds();
		bool presetHot = this->hotPart == 5 || this->pressedPart == 5 || this->presetOpen;
		Color presetFill = this->presetOpen ? palette.controlFillTertiary : (presetHot ? palette.controlFillSecondary : palette.controlFillDefault);
		Color presetBackground = Rendering::Compose(presetFill, surface);
		graphics.FillRoundedRectangle(presetFill, preset, 4.0f);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeDefault, presetBackground), preset, 4.0f, 1.0f);
		TextFormat presetFormat;
		presetFormat.vertical = VerticalAlignment::Center;
		graphics.DrawText(HotkeySettings::GetPresetName(this->working.GetPreset()), Typography::GetBodyFont(), Rect(preset.x + 12.0f, preset.y, preset.width - 40.0f, preset.height), Rendering::Compose(palette.textPrimary, presetBackground), presetBackground, presetFormat);
		Rendering::DrawChevron(graphics, Point(preset.Right() - 18.0f, preset.y + preset.height * 0.5f), 8.0f, Rendering::ChevronDirection::Down, Rendering::Compose(palette.textSecondary, presetBackground), 1.2f);

		/* Action list panel with the two columns. */
		Rect panel = this->GetPanelBounds();
		Color panelFill = palette.solidBackgroundSecondary;
		graphics.FillRoundedRectangle(panelFill, panel, 6.0f);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.dividerStroke, panelFill), panel, 6.0f, 1.0f);

		float totalHeight = 0.0f;
		std::vector<RowLayout> rows = this->BuildRows(this->activeCategory, totalHeight);
		Rect list = this->GetListBounds();
		graphics.PushClip(list);
		for (int i = 0; i < (int)rows.size(); i++)
		{
			Rect leftBounds = this->GetColumnRowBounds(false, rows[i]);
			if (leftBounds.Bottom() < list.y || leftBounds.y > list.Bottom())
				continue;

			bool leftHot = this->hotAction == rows[i].leftAction;
			bool leftCapture = this->captureAction == rows[i].leftAction;
			this->PaintRowContent(graphics, rows[i].leftAction, leftBounds, false, leftHot, leftCapture, panelFill);

			if (rows[i].rightAction >= 0)
			{
				Rect rightBounds = this->GetColumnRowBounds(true, rows[i]);
				bool rightHot = this->hotAction == rows[i].rightAction;
				bool rightCapture = this->captureAction == rows[i].rightAction;
				this->PaintRowContent(graphics, rows[i].rightAction, rightBounds, true, rightHot, rightCapture, panelFill);
			}
		}

		graphics.PopClip();

		float dividerX = this->GetDividerX();
		graphics.FillRectangle(Rendering::Compose(palette.dividerStroke, panelFill), Rect(dividerX, panel.y + 10.0f, 1.0f, panel.height - 20.0f));

		/* Scrollbar of the list. */
		if (totalHeight > list.height + 0.5f)
		{
			Rect track = this->GetScrollTrackBounds();
			Rect thumb = this->GetScrollThumbBounds();
			graphics.FillRoundedRectangle(Rendering::Compose(palette.controlFillTertiary, panelFill), track, 3.0f);
			Color thumbColor = (this->hotPart == 7 || this->isDraggingScroll) ? palette.textSecondary : palette.textTertiary;
			graphics.FillRoundedRectangle(Rendering::Compose(thumbColor, panelFill), thumb, 3.0f);
		}

		/* Footer buttons. */
		bool dirty = this->IsDirty();
		const wchar_t* footerTexts[3] = { L"Reset", L"Save", L"Cancel" };
		for (int i = 0; i < 3; i++)
		{
			bool accent = i == 1;
			bool enabled = i != 1 || dirty;
			bool hot = this->hotPart == 8 && this->hotFooter == i;
			bool pressed = this->pressedPart == 8 && this->pressedFooter == i;
			this->PaintFooterButton(graphics, this->GetFooterButtonBounds(i), Tr(footerTexts[i]), accent, enabled, hot, pressed, surface);
		}

		if (this->presetOpen)
			this->PaintPresetDropdown(graphics, surface);

		this->PaintTooltip(graphics, surface);
	}

	void HotkeysDialog::OnMouseMove(const MouseEventArgs& e)
	{
		if (this->isDraggingScroll)
		{
			Rect track = this->GetScrollTrackBounds();
			Rect thumb = this->GetScrollThumbBounds();
			float range = std::max(1.0f, track.height - thumb.height);
			float t = (e.location.y - this->dragGrabOffset - track.y) / range;
			this->SetScroll(t * this->GetMaxScroll());
			return;
		}

		int newPart = 0;
		int newAction = -1;
		int newCategory = -1;
		int newFooter = -1;
		int newPresetOption = -1;
		bool newClear = false;

		if (this->presetOpen)
		{
			for (int i = 0; i < HotkeySettings::GetPresetCount(); i++)
			{
				if (this->GetPresetOptionBounds(i).Contains(e.location))
				{
					newPart = 6;
					newPresetOption = i;
					break;
				}
			}
		}

		if (newPart == 0)
		{
			if (this->GetCloseBounds().Contains(e.location))
				newPart = 3;
			else if (this->GetPresetBounds().Contains(e.location))
				newPart = 5;
			else
			{
				int tab = this->GetTabAt(e.location);
				if (tab >= 0)
				{
					newPart = 4;
					newCategory = tab;
				}
				else
				{
					int footer = this->GetFooterButtonAt(e.location);
					if (footer >= 0)
					{
						newPart = 8;
						newFooter = footer;
					}
					else
					{
						Rect panel = this->GetPanelBounds();
						if (panel.Contains(e.location))
						{
							Rect track = this->GetScrollTrackBounds();
							if (track.Inflate(4.0f, 0.0f).Contains(e.location) && this->GetMaxScroll() > 0.0f)
								newPart = 7;
							else
							{
								Rect rowBounds;
								int action = this->RowActionAt(e.location, newClear, rowBounds);
								if (action >= 0)
								{
									newPart = newClear ? 2 : 1;
									newAction = action;
								}
							}
						}
					}
				}
			}
		}

		this->hotPart = newPart;
		this->hotAction = newAction;
		this->hotCategory = newCategory;
		this->hotFooter = newFooter;
		this->hotPresetOption = newPresetOption;
		this->hotClear = newClear;
		this->presetHot = newPresetOption;
		this->Invalidate();
	}

	void HotkeysDialog::OnMouseLeave()
	{
		if (this->isDraggingScroll)
			return;

		this->hotPart = 0;
		this->hotAction = -1;
		this->hotCategory = -1;
		this->hotFooter = -1;
		this->hotPresetOption = -1;
		this->hotClear = false;
		this->presetHot = -1;
		this->Invalidate();
	}

	bool HotkeysDialog::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return false;

		if (this->captureAction >= 0)
			this->captureAction = -1;

		if (this->presetOpen)
		{
			for (int i = 0; i < HotkeySettings::GetPresetCount(); i++)
			{
				if (this->GetPresetOptionBounds(i).Contains(e.location))
				{
					this->pressedPart = 6;
					this->pressedPresetOption = i;
					this->Invalidate();
					return true;
				}
			}

			this->presetOpen = false;
		}

		if (this->GetCloseBounds().Contains(e.location))
		{
			this->pressedPart = 3;
			this->Invalidate();
			return true;
		}

		int tab = this->GetTabAt(e.location);
		if (tab >= 0)
		{
			this->pressedPart = 4;
			this->pressedCategory = tab;
			this->Invalidate();
			return true;
		}

		if (this->GetPresetBounds().Contains(e.location))
		{
			this->pressedPart = 5;
			this->Invalidate();
			return true;
		}

		int footer = this->GetFooterButtonAt(e.location);
		if (footer >= 0)
		{
			this->pressedPart = 8;
			this->pressedFooter = footer;
			this->Invalidate();
			return true;
		}

		Rect panel = this->GetPanelBounds();
		if (panel.Contains(e.location))
		{
			Rect track = this->GetScrollTrackBounds();
			if (track.Inflate(4.0f, 0.0f).Contains(e.location) && this->GetMaxScroll() > 0.0f)
			{
				Rect thumb = this->GetScrollThumbBounds();
				if (thumb.Contains(e.location))
				{
					this->dragGrabOffset = e.location.y - thumb.y;
					this->isDraggingScroll = true;
				}
				else
				{
					this->dragGrabOffset = thumb.height * 0.5f;
					this->isDraggingScroll = true;
					this->OnMouseMove(e);
				}

				return true;
			}

			Rect rowBounds;
			bool onClear = false;
			int action = this->RowActionAt(e.location, onClear, rowBounds);
			if (action >= 0)
			{
				this->pressedPart = onClear ? 2 : 1;
				this->pressedAction = action;
				this->pressedClear = onClear;
				this->Invalidate();
				return true;
			}
		}

		return false;
	}

	void HotkeysDialog::OnMouseUp(const MouseEventArgs& e)
	{
		if (this->isDraggingScroll)
		{
			this->isDraggingScroll = false;
			return;
		}

		int part = this->pressedPart;
		int action = this->pressedAction;
		int category = this->pressedCategory;
		int footer = this->pressedFooter;
		int presetOption = this->pressedPresetOption;
		bool wasClear = this->pressedClear;
		this->pressedPart = 0;
		this->pressedAction = -1;
		this->pressedCategory = -1;
		this->pressedFooter = -1;
		this->pressedPresetOption = -1;
		this->pressedClear = false;

		if (part == 3)
		{
			if (this->GetCloseBounds().Contains(e.location))
			{
				this->PerformClose();
				return;
			}
		}
		else if (part == 4)
		{
			if (this->GetTabAt(e.location) == category)
			{
				this->SelectCategory((HotkeyCategory)category);
				return;
			}
		}
		else if (part == 5)
		{
			if (this->GetPresetBounds().Contains(e.location))
			{
				this->presetOpen = !this->presetOpen;
				this->presetHot = this->presetOpen ? this->working.GetPreset() : -1;
				this->Invalidate();
				return;
			}
		}
		else if (part == 6)
		{
			if (presetOption >= 0 && presetOption < HotkeySettings::GetPresetCount() && this->GetPresetOptionBounds(presetOption).Contains(e.location))
			{
				this->SelectPreset(presetOption);
				return;
			}
		}
		else if (part == 1 || part == 2)
		{
			Rect rowBounds;
			bool onClear = false;
			int hit = this->RowActionAt(e.location, onClear, rowBounds);
			if (hit == action && onClear == wasClear)
			{
				if (part == 2)
					this->ClearAction(action);
				else
					this->BeginCapture(action);
				return;
			}
		}
		else if (part == 8)
		{
			if (this->GetFooterButtonAt(e.location) == footer)
			{
				if (footer == 0)
				{
					this->working.ResetCategory(this->activeCategory);
					this->captureAction = -1;
					this->Invalidate();
				}
				else if (footer == 1)
				{
					if (this->IsDirty())
					{
						HotkeySettings result = this->working;
						if (this->onSave)
							this->onSave(result);
						this->PerformClose();
						return;
					}
				}
				else if (footer == 2)
				{
					this->PerformClose();
					return;
				}
			}
		}

		this->Invalidate();
	}

	bool HotkeysDialog::OnMouseWheel(const MouseEventArgs& e)
	{
		if (this->presetOpen)
			return true;

		this->SetScroll(this->scrollY - (e.wheelDelta > 0 ? 60.0f : -60.0f));
		return true;
	}

	bool HotkeysDialog::OnKeyDown(const KeyEventArgs& e)
	{
		if (this->captureAction >= 0)
		{
			if (e.virtualKey == VK_ESCAPE)
			{
				this->CancelCapture();
				return true;
			}

			if (e.virtualKey == VK_DELETE || e.virtualKey == VK_BACK)
			{
				this->ClearAction(this->captureAction);
				return true;
			}

			if (IsHotkeyModifierKey(e.virtualKey))
				return true;

			HotkeyBinding binding = HotkeyBindingFromKeyEvent(e);
			if (binding.IsAssigned())
				this->FinishCapture(binding);
			return true;
		}

		if (this->presetOpen)
		{
			if (e.virtualKey == VK_ESCAPE)
			{
				this->presetOpen = false;
				this->Invalidate();
				return true;
			}

			if (e.virtualKey == VK_DOWN || e.virtualKey == VK_UP)
			{
				int count = HotkeySettings::GetPresetCount();
				int direction = e.virtualKey == VK_DOWN ? 1 : -1;
				int next = (this->working.GetPreset() + direction + count) % count;
				this->SelectPreset(next);
				this->presetOpen = true;
				return true;
			}

			if (e.virtualKey == VK_RETURN)
			{
				this->presetOpen = false;
				this->Invalidate();
				return true;
			}
		}

		return this->NavigateParts(e);
	}

	bool HotkeysDialog::OnChar(wchar_t character)
	{
		return true;
	}
}

int QuickCut::HotkeysDialog::GetAccessiblePartCount() const
{
	return 6 + HotkeySettings::GetPresetCount() + (int)GetHotkeyActions().size() + 3;
}

void QuickCut::HotkeysDialog::DescribePart(int part, AccessibleElement& element) const
{
	int presets = HotkeySettings::GetPresetCount();
	int actions = (int)GetHotkeyActions().size();
	element.canClick = true;
	if (part == 0)
	{
		element.role = AccessibleRole::Button;
		element.name = Tr(L"Close");
		element.bounds = GetCloseBounds();
	}
	else if (part <= 4)
	{
		element.role = AccessibleRole::Tab;
		element.name = GetHotkeyCategoryName((HotkeyCategory)(part - 1));
		element.selectState = (int)activeCategory == part - 1 ? 1 : 0;
		element.bounds = GetTabBounds(part - 1);
	}
	else if (part == 5)
	{
		element.role = AccessibleRole::ComboBox;
		element.name = Tr(L"Preset");
		element.value = HotkeySettings::GetPresetName(working.GetPreset());
		element.expandState = presetOpen ? 1 : 0;
		element.bounds = GetPresetBounds();
	}
	else if (part < 6 + presets)
	{
		if (presetOpen == false)
			return;
		element.role = AccessibleRole::ListItem;
		element.name = HotkeySettings::GetPresetName(part - 6);
		element.selectState = part - 6 == working.GetPreset() ? 1 : 0;
		element.bounds = GetPresetOptionBounds(part - 6);
	}
	else if (part < 6 + presets + actions)
	{
		int action = part - 6 - presets;
		float totalHeight = 0.0f;
		std::vector<RowLayout> rows = BuildRows(activeCategory, totalHeight);
		int row = FindRowIndexForAction(rows, action);
		if (row < 0)
			return;
		bool isRight = rows[(size_t)row].rightAction == action;
		element.role = AccessibleRole::Button;
		element.name = GetHotkeyActions()[(size_t)action].GetLabel();
		element.value = captureAction == action ? L"..." : FormatHotkeyBinding(working.GetBindingAt(action));
		element.bounds = GetFieldBounds(isRight, GetColumnRowBounds(isRight, rows[(size_t)row]));
	}
	else
	{
		static const wchar_t* const names[3] = { L"Reset", L"Save", L"Cancel" };
		int button = part - 6 - presets - actions;
		element.role = AccessibleRole::Button;
		element.name = Tr(names[button]);
		element.isEnabled = button != 1 || IsDirty();
		element.bounds = GetFooterButtonBounds(button);
	}
}

/* The keys of an action are typed after a click on its field. */
void QuickCut::HotkeysDialog::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	int index = part - 6 - HotkeySettings::GetPresetCount();
	bool isAction = index >= 0 && index < (int)GetHotkeyActions().size();
	if (action == AccessibleAction::ScrollTo)
	{
		if (part >= 0 && part < GetAccessiblePartCount() && activePart != part)
		{
			activePart = part;
			OnActivePartChanged();
			Invalidate();
		}
		if (isAction == false)
			return;
	}
	else if (isAction == false)
	{
		Popup::UseAccessible(part, AccessibleAction::Click, text, number);
		return;
	}

	AccessibleElement element;
	DescribePart(part, element);
	Rect list = GetListBounds();
	if (element.bounds.y < list.y)
		SetScroll(scrollY + element.bounds.y - list.y);
	else if (element.bounds.Bottom() > list.Bottom())
		SetScroll(scrollY + element.bounds.Bottom() - list.Bottom());
	if (action != AccessibleAction::ScrollTo)
		BeginCapture(index);
}
