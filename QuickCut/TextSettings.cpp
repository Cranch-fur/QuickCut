#include "TextSettings.h"

#include <algorithm>
#include <cmath>






bool QuickCut::TextSettings::HasAnimation() const
{
	return animations[0] > 0 || animations[1] > 0 || animations[2] > 0;
}

LightWinUI3::Color QuickCut::ToColor(unsigned int argb)
{
	return Color::FromArgb((BYTE)(argb >> 24), (BYTE)(argb >> 16), (BYTE)(argb >> 8), (BYTE)argb);
}

const std::vector<QuickCut::TextPreset>& QuickCut::GetTextPresets()
{
	static const std::vector<TextPreset> presets =
	{
		{ 0xFFFFFFFF, 0, 0, 0, false, 0, 0 },
		{ 0xFFFFFFFF, 0xFF000000, 0, 0, false, 0, 0 },
		{ 0xFF000000, 0xFFFFFFFF, 0, 0, false, 0, 0 },
		{ 0xFFFFFFFF, 0, 0, 0xFF000000, true, 0, 0 },
		{ 0xFFFFFFFF, 0, 0, 0xFF000000, false, 0, 0 },
		{ 0xFFFFF000, 0xFF000000, 0, 0, false, 0, 0 },
		{ 0xFFFFFFFF, 0xFFE62020, 0, 0, false, 0, 0 },
		{ 0xFFFFFFFF, 0xFFFF7A00, 0, 0, false, 0, 0 },
		{ 0xFFFFFFFF, 0xFF0A84FF, 0, 0, false, 0, 0 },
		{ 0xFF00F020, 0xFF000000, 0, 0, false, 0, 0 },
		{ 0xFF000000, 0, 0xFF9A9A9A, 0, false, 0, 0xFF9A9A9A },
		{ 0xFFFFFFFF, 0, 0xFF9A9A9A, 0, false, 0, 0xFF9A9A9A },
		{ 0xFF000000, 0, 0xFFFFDC00, 0, false, 0, 0xFFFFDC00 },
		{ 0xFFFFFFFF, 0, 0xFF7B00FF, 0, false, 0, 0xFF7B00FF },
		{ 0xFF7B00FF, 0, 0xFFFFFFFF, 0, false, 0, 0xFFFFFFFF },
		{ 0xFF000000, 0, 0xFFFFFFFF, 0, false, 0, 0xFFFFFFFF },
		{ 0xFFFFFFFF, 0, 0xFF000000, 0, false, 0, 0xFF000000 },
		{ 0xFF00F020, 0, 0xFF000000, 0, false, 0, 0xFF000000 },
		{ 0xFF000000, 0, 0, 0xFF00F020, true, 0, 0 },
		{ 0xFFFFC400, 0xFFC0281C, 0, 0, false, 0, 0 },
		{ 0xFFFFFFFF, 0, 0, 0, false, 0xFFFF2E7E, 0 },
		{ 0xFFFFFFFF, 0, 0, 0, false, 0xFFFFC400, 0 },
		{ 0xFFFFFFFF, 0, 0, 0, false, 0xFF20E040, 0 },
	};

	return presets;
}

void QuickCut::ApplyTextPreset(int index, TextSettings& settings, Color& color)
{
	const TextPreset& preset = GetTextPresets()[(size_t)std::max(0, std::min((int)GetTextPresets().size() - 1, index))];
	const TextSettings plain;
	settings.preset = index;
	settings.effect = 0;
	color = ToColor(preset.color);
	settings.hasStroke = preset.stroke != 0;
	settings.strokeWidth = plain.strokeWidth;
	if (settings.hasStroke)
		settings.strokeColor = ToColor(preset.stroke);

	settings.hasBackground = preset.background != 0;
	if (settings.hasBackground)
		settings.backgroundColor = ToColor(preset.background);

	settings.hasShadow = preset.shadow != 0;
	settings.shadowOpacity = plain.shadowOpacity;
	settings.shadowAngle = plain.shadowAngle;
	settings.shadowBlur = preset.isShadowHard ? 0.0f : 30.0f;
	settings.shadowDistance = preset.isShadowHard ? 7.0f : 4.0f;
	if (settings.hasShadow)
		settings.shadowColor = ToColor(preset.shadow);

	settings.hasGlow = preset.glow != 0;
	settings.glowShape = 1;
	settings.glowIntensity = settings.hasGlow ? 60.0f : plain.glowIntensity;
	settings.glowRange = settings.hasGlow ? 26.0f : plain.glowRange;
	if (settings.hasGlow)
		settings.glowColor = ToColor(preset.glow);
}




const std::vector<QuickCut::TextEffectInfo>& QuickCut::GetTextEffects()
{
	static const std::vector<TextEffectInfo> effects =
	{
		{ L"None", {}, 90.0f, 0, 0.0f, 0, 0.0f, 0, 0.0f, 0, 0 },
		{ L"Gold", { 0xFFFFF6C2, 0xFFF2C14A, 0xFF9C6212, 0xFFFFE08A, 0xFFC48A22 }, 90.0f, 0xFF5A3608, 0.05f, 0, 0.0f, 0xFF3D2405, 0.05f, 0, 0 },
		{ L"Silver", { 0xFFFFFFFF, 0xFFC4CBD6, 0xFF6F7886, 0xFFF1F4F8, 0xFF9AA4B2 }, 90.0f, 0xFF39404B, 0.05f, 0, 0.0f, 0xFF22272F, 0.05f, 0, 0 },
		{ L"Rose gold", { 0xFFFFE9E0, 0xFFF0B3A0, 0xFFB56A5A, 0xFFFFD9CC }, 90.0f, 0xFF6E3A30, 0.04f, 0, 0.0f, 0, 0.0f, 0, 0 },
		{ L"Fire", { 0xFFFFF27A, 0xFFFF9A1F, 0xFFE0260C }, 90.0f, 0xFF5E0B00, 0.05f, 0, 0.0f, 0, 0.0f, 0xFFFF6A00, 0 },
		{ L"Frost", { 0xFFFFFFFF, 0xFFBDEBFF, 0xFF4CA8E8 }, 90.0f, 0xFF1D5C94, 0.06f, 0, 0.0f, 0, 0.0f, 0xFF7CD0FF, 4 },
		{ L"Ocean", { 0xFF3FE0D0, 0xFF1E78E6, 0xFF3A2BC0 }, 45.0f, 0, 0.0f, 0, 0.0f, 0, 0.0f, 0, 0 },
		{ L"Sunset", { 0xFFFFD36B, 0xFFFF6F61, 0xFF9B3FBF }, 90.0f, 0, 0.0f, 0, 0.0f, 0, 0.0f, 0, 0 },
		{ L"Candy", { 0xFFFF9AE0, 0xFFFF4FA8 }, 90.0f, 0xFFFFFFFF, 0.12f, 0xFFFF2E92, 0.2f, 0, 0.0f, 0, 4 },
		{ L"Rainbow", { 0xFFFF3B3B, 0xFFFFB02E, 0xFFFFF04A, 0xFF3BD65A, 0xFF35A7FF, 0xFFB04BFF }, 0.0f, 0, 0.0f, 0, 0.0f, 0, 0.0f, 0, 0 },
		{ L"Lime", { 0xFFF4FF6B, 0xFF6BE01F }, 90.0f, 0xFF163D05, 0.12f, 0, 0.0f, 0, 0.0f, 0, 4 },
		{ L"Violet", { 0xFFE9B8FF, 0xFF7A35FF }, 90.0f, 0xFF2B0E66, 0.1f, 0, 0.0f, 0xFF2B0E66, 0.09f, 0, 0 },
		{ L"Hollow", {}, 90.0f, 0xFFFFFFFF, 0.05f, 0, 0.0f, 0, 0.0f, 0, 0 },
		{ L"Neon tube", {}, 90.0f, 0xFFFFD6F4, 0.045f, 0, 0.0f, 0, 0.0f, 0xFFFF2BD6, 0 },
		{ L"Blue neon", {}, 90.0f, 0xFFD6FBFF, 0.045f, 0, 0.0f, 0, 0.0f, 0xFF12B8FF, 0 },
		{ L"Block white", { 0xFFFFFFFF, 0xFFE4E7EE }, 90.0f, 0, 0.0f, 0, 0.0f, 0xFF7B8498, 0.16f, 0, 0 },
		{ L"Block red", { 0xFFFF6B5E, 0xFFF23A2F }, 90.0f, 0, 0.0f, 0, 0.0f, 0xFF7C100B, 0.16f, 0, 0 },
		{ L"Comic", { 0xFFFFF04A, 0xFFFFB81F }, 90.0f, 0xFF000000, 0.13f, 0xFFFFFFFF, 0.22f, 0xFF000000, 0.08f, 0, 0 },
		{ L"Sticker", { 0xFF222633, 0xFF222633 }, 90.0f, 0xFFFFFFFF, 0.24f, 0xFFB9BECB, 0.27f, 0, 0.0f, 0, 0 },
		{ L"Glitch", { 0xFFFFFFFF, 0xFFFFFFFF }, 90.0f, 0, 0.0f, 0, 0.0f, 0, 0.0f, 0, 2 },
		{ L"Stripes", { 0xFFFF5470, 0xFFFFFFFF }, 45.0f, 0xFF9E1430, 0.06f, 0, 0.0f, 0, 0.0f, 0, 1 },
		{ L"Two halves", { 0xFFFFFFFF, 0xFFFFC928 }, 90.0f, 0xFF1B1E27, 0.1f, 0, 0.0f, 0, 0.0f, 0, 3 },
		{ L"Poison", { 0xFFD8FF3E, 0xFF23B26D }, 90.0f, 0xFF07301C, 0.08f, 0, 0.0f, 0, 0.0f, 0xFF7BFF4A, 0 },
		{ L"Chocolate", { 0xFFC98A5B, 0xFF6B3A1E }, 90.0f, 0xFFFFF0DC, 0.09f, 0xFF4A2411, 0.16f, 0, 0.0f, 0, 4 },
	};

	return effects;
}

const std::vector<QuickCut::TextBubbleInfo>& QuickCut::GetTextBubbles()
{
	static const std::vector<TextBubbleInfo> bubbles =
	{
		{ L"None", 0, 0, 0.0f, 0.0f },
		{ L"Speech bubble", 0xFFFFFFFF, 0xFF16181D, 0.55f, 0.4f },
		{ L"Oval bubble", 0xFFFFFFFF, 0xFF16181D, 0.9f, 0.65f },
		{ L"Thought bubble", 0xFFFFFFFF, 0xFF16181D, 0.8f, 0.6f },
		{ L"Shout", 0xFFFFE03A, 0xFF16181D, 1.1f, 0.9f },
		{ L"Message", 0xFF2F9BFF, 0xFFFFFFFF, 0.5f, 0.32f },
		{ L"Box", 0xFF20232B, 0xFFFFFFFF, 0.45f, 0.28f },
		{ L"Frame", 0xFFFFFFFF, 0xFFFFFFFF, 0.5f, 0.35f },
		{ L"Double frame", 0xFFFFFFFF, 0xFFFFFFFF, 0.6f, 0.45f },
		{ L"Corners", 0xFFFFFFFF, 0xFFFFFFFF, 0.55f, 0.4f },
		{ L"Ribbon", 0xFFE23A52, 0xFFFFFFFF, 0.9f, 0.22f },
		{ L"Banner", 0xFF7A5CFF, 0xFFFFFFFF, 0.8f, 0.22f },
		{ L"Label", 0xFFFFC928, 0xFF16181D, 0.7f, 0.25f },
		{ L"Ticket", 0xFFFF7A45, 0xFFFFFFFF, 0.6f, 0.32f },
		{ L"Brush", 0xFFE8364F, 0xFFFFFFFF, 0.7f, 0.18f },
		{ L"Highlighter", 0xFFFFE94A, 0xFF16181D, 0.3f, 0.0f },
		{ L"Underline", 0xFFFF4D6D, 0xFFFFFFFF, 0.2f, 0.12f },
		{ L"Circle", 0xFF1FC8A8, 0xFFFFFFFF, 0.5f, 0.5f },
		{ L"Heart", 0xFFFF3B5C, 0xFFFFFFFF, 1.0f, 0.9f },
		{ L"Cloud", 0xFFEAF4FF, 0xFF1E4E79, 0.8f, 0.55f },
		{ L"Note", 0xFFFFF3A3, 0xFF4A4020, 0.45f, 0.4f },
		{ L"Arrow", 0xFF2EBD59, 0xFFFFFFFF, 0.75f, 0.3f },
		{ L"Film", 0xFF15171C, 0xFFFFFFFF, 0.45f, 0.5f },
	};

	return bubbles;
}




const std::vector<QuickCut::TextAnimationInfo>& QuickCut::GetTextAnimations(TextAnimationKind kind)
{
	static const std::vector<TextAnimationInfo> steps =
	{
		{ L"None", TextUnit::Whole }, { L"Fade", TextUnit::Whole }, { L"Typewriter", TextUnit::Letter }, { L"Typewriter with cursor", TextUnit::Letter },
		{ L"Letters fade", TextUnit::Letter }, { L"Word by word", TextUnit::Word }, { L"Line by line", TextUnit::Line }, { L"Blur", TextUnit::Whole },
		{ L"Slide up", TextUnit::Whole }, { L"Slide down", TextUnit::Whole }, { L"Slide left", TextUnit::Whole }, { L"Slide right", TextUnit::Whole },
		{ L"Letters rise", TextUnit::Letter }, { L"Letters fall", TextUnit::Letter }, { L"Zoom in", TextUnit::Whole }, { L"Zoom out", TextUnit::Whole },
		{ L"Pop up", TextUnit::Whole }, { L"Letters pop", TextUnit::Letter }, { L"Bounce", TextUnit::Letter }, { L"Slingshot", TextUnit::Whole },
		{ L"Squeeze", TextUnit::Letter }, { L"Stretch", TextUnit::Whole }, { L"Flip", TextUnit::Letter }, { L"Unfold", TextUnit::Line },
		{ L"Spin", TextUnit::Whole }, { L"Letters spin", TextUnit::Letter }, { L"Swing", TextUnit::Whole }, { L"Roll in", TextUnit::Letter },
		{ L"Wave", TextUnit::Letter }, { L"Random letters", TextUnit::Letter }, { L"Scramble", TextUnit::Letter }, { L"Words jump", TextUnit::Word },
		{ L"Flash", TextUnit::Whole }, { L"Neon start", TextUnit::Whole }, { L"Glitch", TextUnit::Whole }, { L"Shake", TextUnit::Whole },
		{ L"Scatter", TextUnit::Letter }, { L"Slam", TextUnit::Whole }, { L"Words slam", TextUnit::Word }, { L"Whip", TextUnit::Whole }, { L"Punch", TextUnit::Whole },
	};
	static const std::vector<TextAnimationInfo> loops =
	{
		{ L"None", TextUnit::Whole }, { L"Pulse", TextUnit::Whole }, { L"Heartbeat", TextUnit::Whole }, { L"Float", TextUnit::Whole },
		{ L"Swing", TextUnit::Whole }, { L"Shake", TextUnit::Whole }, { L"Wave", TextUnit::Letter }, { L"Jumping letters", TextUnit::Letter },
		{ L"Jelly", TextUnit::Whole }, { L"Dancing letters", TextUnit::Letter }, { L"Blink", TextUnit::Whole }, { L"Flicker", TextUnit::Whole },
		{ L"Rainbow", TextUnit::Whole }, { L"Colorful letters", TextUnit::Letter }, { L"Light run", TextUnit::Letter }, { L"Breathing glow", TextUnit::Whole },
		{ L"Glitch", TextUnit::Whole }, { L"Spin", TextUnit::Whole }, { L"Turning letters", TextUnit::Letter }, { L"Words pulse", TextUnit::Word },
		{ L"Typewriter", TextUnit::Letter }, { L"On the beat", TextUnit::Whole }, { L"Bass shake", TextUnit::Whole }, { L"Aura", TextUnit::Whole }, { L"Words on the beat", TextUnit::Word },
	};

	return kind == TextAnimationKind::Loop ? loops : steps;
}

namespace QuickCut
{
	static constexpr float pi = 3.14159265f;

	/* Always the same number between 0 and 1 for the same seed. */
	static float GetNoise(int seed)
	{
		unsigned int value = (unsigned int)seed * 2654435761u;
		value ^= value >> 15;
		value *= 2246822519u;
		value ^= value >> 13;
		return (value & 0xFFFFFF) / 16777215.0f;
	}

	static float EaseOut(float part)
	{
		float rest = 1.0f - part;
		return 1.0f - rest * rest * rest;
	}

	/* Goes a little too far and comes back. */
	static float EaseBack(float part)
	{
		float rest = part - 1.0f;
		return 1.0f + 2.7f * rest * rest * rest + 1.7f * rest * rest;
	}

	static float EaseBounce(float part)
	{
		if (part < 0.3636f)
			return 7.5625f * part * part;
		if (part < 0.7273f)
			return 7.5625f * (part - 0.5455f) * (part - 0.5455f) + 0.75f;
		if (part < 0.9091f)
			return 7.5625f * (part - 0.8182f) * (part - 0.8182f) + 0.9375f;
		return 7.5625f * (part - 0.9545f) * (part - 0.9545f) + 0.984375f;
	}

	/* The part of one unit when they start one after the other. The overlap is how much of the time a single one takes. */
	static float GetUnitPart(float part, int unit, int count, float overlap)
	{
		float start = count > 1 ? (1.0f - overlap) * unit / (count - 1) : 0.0f;
		return std::max(0.0f, std::min(1.0f, (part - start) / overlap));
	}
}

QuickCut::TextUnitState QuickCut::GetTextUnitState(TextAnimationKind kind, int animation, float part, int unit, int unitCount)
{
	TextUnitState state;
	if (animation <= 0)
		return state;

	if (kind == TextAnimationKind::Loop)
	{
		float turn = part * 2.0f * pi;
		float wave = std::sin(turn - unit * 0.7f);
		switch (animation)
		{
			case 1: state.scaleX = state.scaleY = 1.0f + 0.07f * std::sin(turn); break;

			case 2:
			{
				float beat = std::max(0.0f, std::sin(part * 4.0f * pi)) * (part < 0.25f ? 1.0f : part < 0.75f && part > 0.5f ? 0.6f : 0.0f);
				state.scaleX = state.scaleY = 1.0f + 0.16f * beat;
				break;
			}

			case 3: state.y = 0.14f * std::sin(turn); break;
			case 4: state.rotation = 6.0f * std::sin(turn); break;

			case 5:
			{
				int step = (int)(part * 16.0f);
				state.x = (GetNoise(step * 7 + 1) - 0.5f) * 0.12f;
				state.y = (GetNoise(step * 7 + 2) - 0.5f) * 0.12f;
				state.rotation = (GetNoise(step * 7 + 3) - 0.5f) * 3.0f;
				break;
			}

			case 6: state.y = 0.16f * wave; break;

			case 7:
			{
				float jump = std::fmod(part - (float)unit / std::max(1, unitCount) + 1.0f, 1.0f);
				state.y = jump < 0.3f ? -0.45f * std::sin(jump / 0.3f * pi) : 0.0f;
				break;
			}

			case 8:
				state.scaleX = 1.0f + 0.09f * std::sin(turn);
				state.scaleY = 1.0f - 0.09f * std::sin(turn);
				break;

			case 9:
				state.rotation = (unit % 2 == 0 ? 9.0f : -9.0f) * std::sin(turn);
				state.y = (unit % 2 == 0 ? 0.05f : -0.05f) * std::sin(turn);
				break;

			case 10: state.opacity = part < 0.55f ? 1.0f : 0.0f; break;

			case 11:
			{
				float noise = GetNoise((int)(part * 24.0f) * 5 + 3);
				state.opacity = noise < 0.22f ? 0.35f : 1.0f;
				state.glow = noise < 0.22f ? 0.0f : 0.35f;
				break;
			}

			case 12:
				state.isColored = true;
				state.hue = part * 360.0f;
				break;

			case 13:
				state.isColored = true;
				state.hue = part * 360.0f + unit * 38.0f;
				break;

			case 14:
			{
				float place = part * 1.5f - 0.25f - (float)unit / std::max(1, unitCount - 1);
				float light = std::exp(-place * place * 60.0f);
				state.opacity = 0.55f + 0.45f * light;
				state.white = light;
				break;
			}

			case 15: state.glow = 0.5f + 0.5f * std::sin(turn); break;

			case 16:
			{
				float noise = GetNoise((int)(part * 14.0f) * 3 + 11);
				if (noise > 0.55f)
				{
					state.shift = 0.03f + 0.08f * GetNoise((int)(part * 14.0f) * 3 + 12);
					state.x = (GetNoise((int)(part * 14.0f) * 3 + 13) - 0.5f) * 0.14f;
				}
				break;
			}

			case 17: state.rotation = part * 360.0f; break;

			case 18:
				state.scaleX = std::cos(turn - unit * 0.35f);
				if (std::fabs(state.scaleX) < 0.03f)
					state.scaleX = 0.03f;
				break;

			case 19:
			{
				float pulse = std::fmod(part - (float)unit / std::max(1, unitCount) + 1.0f, 1.0f);
				state.scaleX = state.scaleY = pulse < 0.35f ? 1.0f + 0.2f * std::sin(pulse / 0.35f * pi) : 1.0f;
				break;
			}

			case 21:
			{
				float beat = std::fmod(part * 2.0f, 1.0f);
				state.scaleX = state.scaleY = 1.0f + 0.22f * std::exp(-5.0f * beat) * (1.0f - beat);
				break;
			}

			case 22:
			{
				float beat = std::fmod(part * 2.0f, 1.0f);
				float hit = std::exp(-4.0f * beat) * (1.0f - beat);
				state.x = std::sin(part * 34.0f * pi) * 0.16f * hit;
				state.y = std::cos(part * 42.0f * pi) * 0.16f * hit;
				state.rotation = std::sin(part * 26.0f * pi) * 4.0f * hit;
				state.shift = 0.07f * hit;
				break;
			}

			case 23:
				state.glow = 0.55f + 0.45f * std::sin(turn);
				state.y = 0.07f * std::sin(turn);
				state.scaleX = state.scaleY = 1.0f + 0.03f * std::sin(turn);
				break;

			case 24:
			{
				float beat = std::fmod(part * 2.0f + (unit % 2) * 0.5f, 1.0f);
				state.scaleX = state.scaleY = 1.0f + 0.25f * std::exp(-5.0f * beat) * (1.0f - beat);
				state.rotation = (unit % 2 == 0 ? -5.0f : 5.0f) * std::exp(-5.0f * beat) * (1.0f - beat);
				break;
			}

			default:
			{
				/* The text is written, stays for a while and disappears again. */
				float written = part < 0.45f ? part / 0.45f : part < 0.85f ? 1.0f : 1.0f - (part - 0.85f) / 0.15f;
				int visible = (int)std::floor(written * unitCount + 0.001f);
				state.opacity = unit < visible ? 1.0f : 0.0f;
				state.isCursor = unit == visible - 1 && std::fmod(part * 8.0f, 1.0f) < 0.6f;
				break;
			}
		}

		return state;
	}


	/* The way out is the way in played backwards, but it goes on in the same direction instead of turning around. */
	part = std::max(0.0f, std::min(1.0f, part));
	bool isOut = kind == TextAnimationKind::Out;
	float side = isOut ? -1.0f : 1.0f;
	int order = isOut ? unitCount - 1 - unit : unit;
	float eased = EaseOut(part);
	switch (animation)
	{
		case 1: state.opacity = part; break;

		case 2:
		case 3:
		{
			int visible = (int)std::floor(part * unitCount + 0.001f);
			state.opacity = unit < visible ? 1.0f : 0.0f;
			state.isCursor = animation == 3 && (unit == visible - 1 || (visible == 0 && unit == 0)) && part < 1.0f;
			break;
		}

		case 4: state.opacity = GetUnitPart(part, order, unitCount, 0.35f); break;

		case 5:
		{
			float own = GetUnitPart(part, order, unitCount, 0.35f);
			state.opacity = own;
			state.y = side * 0.35f * (1.0f - EaseOut(own));
			break;
		}

		case 6:
		{
			float own = GetUnitPart(part, order, unitCount, 0.6f);
			state.opacity = own;
			state.x = side * -0.8f * (1.0f - EaseOut(own));
			break;
		}

		case 7:
			state.opacity = std::min(1.0f, part * 1.6f);
			state.blur = 1.0f - part;
			break;

		case 8:
		case 9:
			state.opacity = std::min(1.0f, part * 2.0f);
			state.y = side * (animation == 8 ? 1.6f : -1.6f) * (1.0f - eased);
			break;

		case 10:
		case 11:
			state.opacity = std::min(1.0f, part * 2.0f);
			state.x = side * (animation == 10 ? 3.0f : -3.0f) * (1.0f - eased);
			break;

		case 12:
		case 13:
		{
			float own = GetUnitPart(part, order, unitCount, 0.45f);
			state.opacity = std::min(1.0f, own * 2.0f);
			state.y = side * (animation == 12 ? 1.0f : -1.0f) * (1.0f - EaseBack(own));
			break;
		}

		case 14:
			state.scaleX = state.scaleY = std::max(0.02f, eased);
			state.opacity = std::min(1.0f, part * 2.0f);
			break;

		case 15:
			state.scaleX = state.scaleY = 1.0f + 1.6f * (1.0f - eased);
			state.opacity = part;
			break;

		case 16: state.scaleX = state.scaleY = std::max(0.02f, EaseBack(part)); break;
		case 17: state.scaleX = state.scaleY = std::max(0.02f, EaseBack(GetUnitPart(part, order, unitCount, 0.4f))); break;

		case 18:
		{
			float own = GetUnitPart(part, order, unitCount, 0.6f);
			state.opacity = own > 0.0f ? 1.0f : 0.0f;
			state.y = -1.5f * (1.0f - EaseBounce(own));
			break;
		}

		case 19:
			state.x = side * -5.0f * (1.0f - EaseBack(part));
			state.opacity = std::min(1.0f, part * 3.0f);
			break;

		case 20:
			state.x = (unit - (unitCount - 1) * 0.5f) * 0.5f * (1.0f - eased);
			state.opacity = part;
			break;

		case 21:
			state.scaleX = 1.0f + 1.4f * (1.0f - eased);
			state.scaleY = std::max(0.03f, eased);
			state.opacity = std::min(1.0f, part * 2.0f);
			break;

		case 22:
		{
			float own = GetUnitPart(part, order, unitCount, 0.45f);
			state.scaleX = std::max(0.03f, std::sin(own * pi * 0.5f));
			state.opacity = std::min(1.0f, own * 3.0f);
			break;
		}

		case 23: state.scaleY = std::max(0.02f, EaseOut(GetUnitPart(part, order, unitCount, 0.6f))); state.opacity = state.scaleY > 0.03f ? 1.0f : 0.0f; break;

		case 24:
			state.rotation = side * -300.0f * (1.0f - eased);
			state.scaleX = state.scaleY = std::max(0.02f, eased);
			state.opacity = std::min(1.0f, part * 2.0f);
			break;

		case 25:
		{
			float own = GetUnitPart(part, order, unitCount, 0.5f);
			state.rotation = side * -180.0f * (1.0f - EaseOut(own));
			state.scaleX = state.scaleY = std::max(0.02f, EaseOut(own));
			state.opacity = std::min(1.0f, own * 2.0f);
			break;
		}

		case 26:
			state.rotation = 28.0f * std::cos(part * 3.0f * pi) * (1.0f - part);
			state.opacity = std::min(1.0f, part * 3.0f);
			break;

		case 27:
		{
			float own = GetUnitPart(part, order, unitCount, 0.5f);
			state.x = side * 2.2f * (1.0f - EaseOut(own));
			state.rotation = side * 260.0f * (1.0f - EaseOut(own));
			state.opacity = std::min(1.0f, own * 2.0f);
			break;
		}

		case 28:
		{
			float own = GetUnitPart(part, order, unitCount, 0.6f);
			state.y = std::sin(own * 2.5f * pi) * 0.45f * (1.0f - own);
			state.opacity = std::min(1.0f, own * 2.5f);
			break;
		}

		case 29:
		{
			float start = GetNoise(unit * 13 + 5) * 0.7f;
			state.opacity = std::max(0.0f, std::min(1.0f, (part - start) / 0.3f));
			break;
		}

		case 30:
			state.opacity = part * unitCount * 1.6f > unit * 0.6f ? 1.0f : 0.0f;
			state.swap = GetUnitPart(part, order, unitCount, 0.5f) < 1.0f ? 1 + (int)(GetNoise((int)(part * 24.0f) * 31 + unit) * 25.0f) : 0;
			break;

		case 31:
		{
			float own = GetUnitPart(part, order, unitCount, 0.4f);
			state.scaleX = state.scaleY = 1.0f + 1.4f * (1.0f - EaseOut(own));
			state.opacity = std::min(1.0f, own * 2.5f);
			break;
		}

		case 32:
			state.white = 1.0f - part;
			state.glow = 1.0f - part;
			state.opacity = std::min(1.0f, part * 5.0f);
			break;

		case 33:
		{
			bool isLit = part > 0.75f || (part > 0.08f && part < 0.16f) || (part > 0.3f && part < 0.36f) || (part > 0.48f && part < 0.62f);
			state.opacity = isLit ? 1.0f : 0.12f;
			state.glow = isLit ? 0.6f * (1.0f - part) + 0.1f : 0.0f;
			break;
		}

		case 34:
		{
			int step = (int)(part * 14.0f);
			float strength = 1.0f - part;
			state.shift = 0.16f * strength * GetNoise(step * 3 + 1);
			state.x = (GetNoise(step * 3 + 2) - 0.5f) * 0.8f * strength;
			state.opacity = part < 0.98f && GetNoise(step * 3 + 3) < 0.25f ? 0.2f : 1.0f;
			break;
		}

		case 35:
		{
			int step = (int)(part * 20.0f);
			state.x = (GetNoise(step * 5 + 1) - 0.5f) * 0.5f * (1.0f - part);
			state.y = (GetNoise(step * 5 + 2) - 0.5f) * 0.4f * (1.0f - part);
			state.rotation = (GetNoise(step * 5 + 3) - 0.5f) * 14.0f * (1.0f - part);
			state.opacity = std::min(1.0f, part * 4.0f);
			break;
		}

		case 37:
		case 38:
		{
			/* Comes from the viewer and hits. */
			float own = animation == 37 ? part : GetUnitPart(part, order, unitCount, 0.45f);
			float rest = 1.0f - own;
			state.scaleX = state.scaleY = 1.0f + 2.6f * rest * rest * rest * rest;
			state.opacity = std::min(1.0f, own * 5.0f);
			state.x = std::sin(own * 40.0f) * 0.22f * rest * rest;
			state.white = rest * rest * rest;
			break;
		}

		case 39:
		{
			float rest = 1.0f - part;
			state.x = side * 9.0f * rest * rest * rest * rest;
			state.scaleX = 1.0f + 1.2f * rest * rest * rest;
			state.opacity = std::min(1.0f, part * 4.0f);
			break;
		}

		case 40: state.scaleX = state.scaleY = std::max(0.02f, 1.0f - std::exp(-5.0f * part) * std::cos(part * 16.0f) * (1.0f - part)); break;

		default:
		{
			float angle = GetNoise(unit * 17 + 3) * 2.0f * pi;
			float distance = (1.0f - eased) * (1.5f + 2.0f * GetNoise(unit * 17 + 4));
			state.x = std::cos(angle) * distance;
			state.y = std::sin(angle) * distance;
			state.rotation = (GetNoise(unit * 17 + 5) - 0.5f) * 360.0f * (1.0f - eased);
			state.opacity = std::min(1.0f, part * 1.8f);
			break;
		}
	}

	return state;
}
