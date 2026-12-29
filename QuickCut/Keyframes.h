#pragma once
#include <map>
#include <vector>






/*
	Values that change over time. Every animated value has a track of keyframes, between two of them it moves from one to the other.
	The times are seconds from the start of the clip or item the values belong to.
*/
namespace QuickCut
{
	/* How a value moves from a keyframe to the next one. */
	enum class KeyframeEasing
	{
		Linear,
		EaseIn,
		EaseOut,
		EaseInOut,
		Hold,
		Custom, // Along an EasingCurve.
		Count,
	};




	/* The two handles of a curve from 0, 0 to 1, 1. The heights may leave this area, then the value goes beyond its goal and comes back. */
	struct EasingCurve
	{
		float x1 = 0.42f;
		float y1 = 0.0f;
		float x2 = 0.58f;
		float y2 = 1.0f;

		bool operator==(const EasingCurve& other) const;
		float GetValue(float part) const;

		/* The two parts of the curve before and behind a place, each as a whole curve. */
		void Split(float part, EasingCurve& first, EasingCurve& second) const;
	};




	struct Keyframe
	{
		double seconds = 0.0;
		float value = 0.0f;
		KeyframeEasing easing = KeyframeEasing::Linear;
		EasingCurve curve;
	};




	const wchar_t* GetKeyframeEasingName(KeyframeEasing easing); // English, for Tr.
	float ApplyEasing(KeyframeEasing easing, float part, const EasingCurve& curve = EasingCurve());
	EasingCurve GetEasingCurve(const Keyframe& keyframe); // The one that comes closest to a ready-made movement.




	class KeyframeTracks
	{
	private:
		std::map<int, std::vector<Keyframe>> tracks; // Sorted by time, there are no empty tracks.

		std::vector<Keyframe>::iterator Find(std::vector<Keyframe>& track, double seconds);


	public:
		/* Keyframes closer to each other than this are the same one. */
		static constexpr double tolerance = 0.02;

		bool IsEmpty() const;
		bool HasTrack(int property) const;
		const std::vector<Keyframe>* GetTrack(int property) const;
		bool HasKeyframe(int property, double seconds) const;
		float GetValue(int property, double seconds, float fallback) const;

		/* A curve may go beyond the values of the keyframes, but not beyond what the property can have. */
		float GetLimitedValue(int property, double seconds, float fallback, float minimum, float maximum) const;

		void Set(int property, double seconds, float value);
		void Remove(int property, double seconds);
		void RemoveTrack(int property);
		void Clear();

		/* All properties at once, for the marks on the timeline. */
		std::vector<double> GetTimes() const;
		KeyframeEasing GetEasingAt(double seconds) const;
		void SetEasingAt(double seconds, KeyframeEasing easing, const EasingCurve& curve = EasingCurve());
		void SetEasing(int property, double seconds, KeyframeEasing easing, const EasingCurve& curve = EasingCurve());

		/* The properties that move from this time on to another keyframe. */
		std::vector<int> GetMovingProperties(double seconds) const;
		const Keyframe* FindKeyframe(int property, double seconds) const;
		void RemoveAt(double seconds);
		void Move(double from, double to);
		void Shift(double seconds);

		template<typename Function>
		void ChangeTimes(Function change)
		{
			for (auto& track : tracks)
			{
				for (Keyframe& keyframe : track.second)
					keyframe.seconds = change(keyframe.seconds);
			}
		}

		template<typename Function>
		void ChangeValues(int property, Function change)
		{
			auto found = tracks.find(property);
			if (found == tracks.end())
				return;
			for (Keyframe& keyframe : found->second)
				keyframe.value = change(keyframe.value);
		}

		/* The keyframe before (-1) or behind (1) the time, a negative result means there's none. */
		double FindNeighbor(const std::vector<int>& properties, double seconds, int direction) const;
	};
}
