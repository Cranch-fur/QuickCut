#include "ReadyLooks.h"

#include <algorithm>
#include <cmath>






namespace QuickCut
{
	static int FindAnimation(ClipAnimationKind kind, const std::wstring& name)
	{
		const std::vector<ClipAnimationInfo>& animations = GetClipAnimations(kind);
		for (int i = 0; i < (int)animations.size(); i++)
		{
			if (name == animations[(size_t)i].name)
				return i;
		}
		return 0;
	}

	static int FindFilter(const std::wstring& name)
	{
		for (int i = 0; i < GetLookFilterCount(); i++)
		{
			if (name == GetLookFilterName(i))
				return i;
		}
		return 0;
	}
}




const std::vector<QuickCut::ReadyLook>& QuickCut::GetReadyLooks()
{
	static const std::vector<ReadyLook> looks =
	{
		{ L"Mogg", L"Mogger", 1.0f, { { LookEffect::Crisp, 0.25f }, { LookEffect::Vignette, 0.45f } }, L"Slam", 0.5f },
		{ L"Phonk", L"No filter", 1.0f, { { LookEffect::Phonk, 0.7f }, { LookEffect::BassShake, 0.5f }, { LookEffect::ColorPulse, 0.5f } }, L"None", 0.5f },
		{ L"Hype", L"Hype", 0.8f, { { LookEffect::BeatZoom, 0.5f }, { LookEffect::BeatFlash, 0.25f } }, L"Whip", 0.4f },
		{ L"Aura", L"Dark aura", 1.0f, { { LookEffect::Glow, 0.6f }, { LookEffect::Vignette, 0.5f } }, L"Stare", 1.2f },
		{ L"Main character", L"Golden hour", 0.7f, { { LookEffect::AngelGlow, 0.25f }, { LookEffect::Letterbox, 0.35f } }, L"Stare", 2.0f },
		{ L"Meme", L"No filter", 1.0f, { { LookEffect::DeepFried, 0.7f }, { LookEffect::Shake, 0.35f } }, L"Punch", 0.6f },
		{ L"Rage", L"Vivid", 1.0f, { { LookEffect::GlitchJumps, 0.7f }, { LookEffect::BassShake, 0.7f }, { LookEffect::NegativeFlash, 0.8f } }, L"Slam", 0.4f },
		{ L"Old money", L"Old money", 1.0f, { { LookEffect::FilmGrain, 0.12f }, { LookEffect::Vignette, 0.3f } }, L"Fade", 0.6f },
		{ L"Home video", L"Vintage", 0.8f, { { LookEffect::Vhs, 0.4f }, { LookEffect::Vignette, 0.25f } }, L"None", 0.5f },
		{ L"Dreamcore", L"Pastel", 0.7f, { { LookEffect::Dream, 0.6f }, { LookEffect::Dizzy, 0.35f } }, L"Blur", 0.8f },
		{ L"Comic hero", L"No filter", 1.0f, { { LookEffect::Comic, 0.6f }, { LookEffect::BeatZoom, 0.35f } }, L"Punch", 0.6f },
		{ L"Neon night", L"Cyberpunk", 1.0f, { { LookEffect::Glow, 0.5f }, { LookEffect::ColorShift, 0.15f } }, L"Glitch", 0.5f },
		{ L"Blockbuster", L"Orange and teal", 0.9f, { { LookEffect::FilmGrain, 0.08f }, { LookEffect::Letterbox, 0.45f } }, L"Fade", 0.6f },
		{ L"Found footage", L"No filter", 1.0f, { { LookEffect::NightVision, 0.5f }, { LookEffect::GlitchJumps, 0.6f }, { LookEffect::ScanLines, 0.2f } }, L"None", 0.5f },
	};

	return looks;
}

QuickCut::ClipLook QuickCut::GetReadyClipLook(int index)
{
	const ReadyLook& ready = GetReadyLooks()[(size_t)std::max(0, std::min((int)GetReadyLooks().size() - 1, index))];
	ClipLook look;
	look.filterIndex = FindFilter(ready.filter);
	look.filterStrength = ready.filterStrength;
	for (const std::pair<LookEffect, float>& effect : ready.effects)
	{
		look.effects.push_back(effect.first);
		look.effectStrengths[(size_t)effect.first] = effect.second;
	}
	return look;
}

int QuickCut::FindReadyLook(const ClipLook& look)
{
	for (int i = 0; i < (int)GetReadyLooks().size(); i++)
	{
		ClipLook ready = GetReadyClipLook(i);
		if (ready.filterIndex == look.filterIndex && ready.effects == look.effects)
			return i;
	}
	return -1;
}

void QuickCut::ApplyReadyLook(int index, ClipLook& look, ClipSettings& settings)
{
	if (index < 0 || index >= (int)GetReadyLooks().size())
		return;

	RemoveReadyLook(look, settings);
	const ReadyLook& ready = GetReadyLooks()[(size_t)index];
	ClipLook source = GetReadyClipLook(index);
	look.filterIndex = source.filterIndex;
	look.filterStrength = source.filterStrength;
	look.effects = source.effects;
	look.effectStrengths = source.effectStrengths;
	look.effectKeys.Clear();

	int in = FindAnimation(ClipAnimationKind::In, ready.animationIn);
	if (in > 0 && settings.animations[0] == 0)
	{
		settings.animations[0] = in;
		settings.animationSeconds[0] = ready.inSeconds;
	}
}

void QuickCut::RemoveReadyLook(ClipLook& look, ClipSettings& settings)
{
	int index = FindReadyLook(look);
	if (index < 0)
		return;

	const ReadyLook& ready = GetReadyLooks()[(size_t)index];
	if (settings.animations[0] == FindAnimation(ClipAnimationKind::In, ready.animationIn))
		settings.animations[0] = 0;
	look.filterIndex = 0;
	look.filterStrength = 1.0f;
	look.effects.clear();
	look.effectKeys.Clear();
}
