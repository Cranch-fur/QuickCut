#include "Keyframes.h"

#include <algorithm>
#include <cmath>






const wchar_t* QuickCut::GetKeyframeEasingName(KeyframeEasing easing)
{
	static const wchar_t* const names[(int)KeyframeEasing::Count] = { L"Linear", L"Ease in", L"Ease out", L"Ease in and out", L"Hold", L"Own curve" };
	return names[(int)easing];
}

bool QuickCut::EasingCurve::operator==(const EasingCurve& other) const
{
	return x1 == other.x1 && y1 == other.y1 && x2 == other.x2 && y2 == other.y2;
}

namespace QuickCut
{
	/* One coordinate of the curve, at a place between its ends. */
	static float GetBezier(float first, float second, float place)
	{
		float rest = 1.0f - place;
		return 3.0f * rest * rest * place * first + 3.0f * rest * place * place * second + place * place * place;
	}

	/* The way along the curve isn't the time. It always grows with the time, so it's found by halving. */
	static float FindPlace(const EasingCurve& curve, float part)
	{
		float low = 0.0f;
		float high = 1.0f;
		for (int i = 0; i < 24; i++)
		{
			float middle = (low + high) * 0.5f;
			(GetBezier(curve.x1, curve.x2, middle) < part ? low : high) = middle;
		}
		return (low + high) * 0.5f;
	}
}

float QuickCut::EasingCurve::GetValue(float part) const
{
	if (part <= 0.0f || part >= 1.0f)
		return part <= 0.0f ? 0.0f : 1.0f;
	return GetBezier(y1, y2, FindPlace(*this, part));
}

void QuickCut::EasingCurve::Split(float part, EasingCurve& first, EasingCurve& second) const
{
	EasingCurve whole = *this;
	float place = FindPlace(whole, std::max(0.0f, std::min(1.0f, part)));
	auto mix = [place](float a, float b) { return a + (b - a) * place; };
	auto cut = [&](float a, float b, float& firstNear, float& firstFar, float& secondNear, float& secondFar)
	{
		float left = mix(0.0f, a);
		float middle = mix(a, b);
		float right = mix(b, 1.0f);
		float leftMiddle = mix(left, middle);
		float rightMiddle = mix(middle, right);
		float point = mix(leftMiddle, rightMiddle);

		/* Without a difference between the two values their height can't be seen. */
		float before = std::fabs(point) < 0.0001f ? 1.0f : point;
		float behind = std::fabs(1.0f - point) < 0.0001f ? 1.0f : 1.0f - point;
		firstNear = left / before;
		firstFar = leftMiddle / before;
		secondNear = (rightMiddle - point) / behind;
		secondFar = (right - point) / behind;
	};
	cut(whole.x1, whole.x2, first.x1, first.x2, second.x1, second.x2);
	cut(whole.y1, whole.y2, first.y1, first.y2, second.y1, second.y2);
}

QuickCut::EasingCurve QuickCut::GetEasingCurve(const Keyframe& keyframe)
{
	switch (keyframe.easing)
	{
		case KeyframeEasing::Custom: return keyframe.curve;
		case KeyframeEasing::EaseIn: return { 1.0f / 3.0f, 0.0f, 2.0f / 3.0f, 0.0f };
		case KeyframeEasing::EaseOut: return { 1.0f / 3.0f, 1.0f, 2.0f / 3.0f, 1.0f };
		case KeyframeEasing::EaseInOut: return { 0.65f, 0.0f, 0.35f, 1.0f };
		default: return { 1.0f / 3.0f, 1.0f / 3.0f, 2.0f / 3.0f, 2.0f / 3.0f };
	}
}

float QuickCut::ApplyEasing(KeyframeEasing easing, float part, const EasingCurve& curve)
{
	part = std::max(0.0f, std::min(1.0f, part));
	switch (easing)
	{
		case KeyframeEasing::EaseIn: return part * part * part;
		case KeyframeEasing::EaseOut: return 1.0f - (1.0f - part) * (1.0f - part) * (1.0f - part);
		case KeyframeEasing::EaseInOut: return part < 0.5f ? 4.0f * part * part * part : 1.0f - 4.0f * (1.0f - part) * (1.0f - part) * (1.0f - part);
		case KeyframeEasing::Hold: return part < 1.0f ? 0.0f : 1.0f;
		case KeyframeEasing::Custom: return curve.GetValue(part);
		default: return part;
	}
}




std::vector<QuickCut::Keyframe>::iterator QuickCut::KeyframeTracks::Find(std::vector<Keyframe>& track, double seconds)
{
	return std::find_if(track.begin(), track.end(), [seconds](const Keyframe& keyframe) { return std::fabs(keyframe.seconds - seconds) < tolerance; });
}

bool QuickCut::KeyframeTracks::IsEmpty() const
{
	return tracks.empty();
}

bool QuickCut::KeyframeTracks::HasTrack(int property) const
{
	return tracks.find(property) != tracks.end();
}

const std::vector<QuickCut::Keyframe>* QuickCut::KeyframeTracks::GetTrack(int property) const
{
	auto found = tracks.find(property);
	return found != tracks.end() ? &found->second : nullptr;
}

bool QuickCut::KeyframeTracks::HasKeyframe(int property, double seconds) const
{
	const std::vector<Keyframe>* track = GetTrack(property);
	return track != nullptr && std::any_of(track->begin(), track->end(), [seconds](const Keyframe& keyframe) { return std::fabs(keyframe.seconds - seconds) < tolerance; });
}

float QuickCut::KeyframeTracks::GetValue(int property, double seconds, float fallback) const
{
	const std::vector<Keyframe>* track = GetTrack(property);
	if (track == nullptr)
		return fallback;
	if (seconds <= track->front().seconds)
		return track->front().value;

	for (size_t i = 0; i + 1 < track->size(); i++)
	{
		const Keyframe& from = (*track)[i];
		const Keyframe& to = (*track)[i + 1];
		if (seconds >= to.seconds)
			continue;

		float part = (float)((seconds - from.seconds) / std::max(0.0001, to.seconds - from.seconds));
		return from.value + (to.value - from.value) * ApplyEasing(from.easing, part, from.curve);
	}

	return track->back().value;
}

float QuickCut::KeyframeTracks::GetLimitedValue(int property, double seconds, float fallback, float minimum, float maximum) const
{
	const std::vector<Keyframe>* track = GetTrack(property);
	if (track == nullptr)
		return fallback;

	for (const Keyframe& keyframe : *track)
	{
		minimum = std::min(minimum, keyframe.value);
		maximum = std::max(maximum, keyframe.value);
	}
	return std::max(minimum, std::min(maximum, GetValue(property, seconds, fallback)));
}

const QuickCut::Keyframe* QuickCut::KeyframeTracks::FindKeyframe(int property, double seconds) const
{
	const std::vector<Keyframe>* track = GetTrack(property);
	for (size_t i = 0; track != nullptr && i < track->size(); i++)
	{
		if (std::fabs((*track)[i].seconds - seconds) < tolerance)
			return &(*track)[i];
	}
	return nullptr;
}

std::vector<int> QuickCut::KeyframeTracks::GetMovingProperties(double seconds) const
{
	std::vector<int> properties;
	for (const auto& track : tracks)
	{
		const Keyframe* keyframe = FindKeyframe(track.first, seconds);
		if (keyframe != nullptr && keyframe != &track.second.back())
			properties.push_back(track.first);
	}
	return properties;
}

void QuickCut::KeyframeTracks::Set(int property, double seconds, float value)
{
	std::vector<Keyframe>& track = tracks[property];
	auto found = Find(track, seconds);
	if (found != track.end())
	{
		found->value = value;
		return;
	}

	/* A new keyframe between two others goes on with the movement it's in. */
	Keyframe keyframe{ seconds, value, KeyframeEasing::Linear };
	auto next = std::find_if(track.begin(), track.end(), [seconds](const Keyframe& other) { return other.seconds > seconds; });
	if (next != track.begin())
	{
		keyframe.easing = std::prev(next)->easing;
		keyframe.curve = std::prev(next)->curve;
	}
	track.insert(next, keyframe);
}

void QuickCut::KeyframeTracks::Remove(int property, double seconds)
{
	auto track = tracks.find(property);
	if (track == tracks.end())
		return;

	auto found = Find(track->second, seconds);
	if (found != track->second.end())
		track->second.erase(found);
	if (track->second.empty())
		tracks.erase(track);
}

void QuickCut::KeyframeTracks::RemoveTrack(int property)
{
	tracks.erase(property);
}

void QuickCut::KeyframeTracks::Clear()
{
	tracks.clear();
}

std::vector<double> QuickCut::KeyframeTracks::GetTimes() const
{
	std::vector<double> times;
	for (const auto& track : tracks)
	{
		for (const Keyframe& keyframe : track.second)
			times.push_back(keyframe.seconds);
	}

	std::sort(times.begin(), times.end());
	times.erase(std::unique(times.begin(), times.end(), [](double a, double b) { return b - a < tolerance; }), times.end());
	return times;
}

QuickCut::KeyframeEasing QuickCut::KeyframeTracks::GetEasingAt(double seconds) const
{
	for (const auto& track : tracks)
	{
		for (const Keyframe& keyframe : track.second)
		{
			if (std::fabs(keyframe.seconds - seconds) < tolerance)
				return keyframe.easing;
		}
	}

	return KeyframeEasing::Linear;
}

void QuickCut::KeyframeTracks::SetEasingAt(double seconds, KeyframeEasing easing, const EasingCurve& curve)
{
	for (auto& track : tracks)
	{
		auto found = Find(track.second, seconds);
		if (found != track.second.end())
		{
			found->easing = easing;
			found->curve = curve;
		}
	}
}

void QuickCut::KeyframeTracks::SetEasing(int property, double seconds, KeyframeEasing easing, const EasingCurve& curve)
{
	auto track = tracks.find(property);
	if (track == tracks.end())
		return;

	auto found = Find(track->second, seconds);
	if (found != track->second.end())
	{
		found->easing = easing;
		found->curve = curve;
	}
}

void QuickCut::KeyframeTracks::RemoveAt(double seconds)
{
	std::vector<int> properties;
	for (const auto& track : tracks)
		properties.push_back(track.first);
	for (int property : properties)
		Remove(property, seconds);
}

/* Keyframes that are already at the new time are replaced. */
void QuickCut::KeyframeTracks::Move(double from, double to)
{
	if (std::fabs(from - to) < 0.0001)
		return;

	for (auto& entry : tracks)
	{
		std::vector<Keyframe>& track = entry.second;
		auto found = Find(track, from);
		if (found == track.end())
			continue;

		Keyframe moved = *found;
		track.erase(found);
		found = Find(track, to);
		if (found != track.end())
			track.erase(found);
		moved.seconds = to;
		track.insert(std::find_if(track.begin(), track.end(), [to](const Keyframe& other) { return other.seconds > to; }), moved);
	}
}

void QuickCut::KeyframeTracks::Shift(double seconds)
{
	ChangeTimes([seconds](double time) { return time + seconds; });
}

double QuickCut::KeyframeTracks::FindNeighbor(const std::vector<int>& properties, double seconds, int direction) const
{
	double best = -1.0;
	for (int property : properties)
	{
		const std::vector<Keyframe>* track = GetTrack(property);
		if (track == nullptr)
			continue;

		for (const Keyframe& keyframe : *track)
		{
			if (direction < 0 && keyframe.seconds < seconds - tolerance)
				best = std::max(best, keyframe.seconds);
			else if (direction > 0 && keyframe.seconds > seconds + tolerance && (best < 0.0 || keyframe.seconds < best))
				best = keyframe.seconds;
		}
	}

	return best;
}
