#include "MusicBeats.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

#include "SoundAnalysis.h"






namespace QuickCut
{
	using Beats = std::shared_ptr<const std::vector<float>>;

	/* Lives as long as the program, so its thread never meets something that's already gone. */
	struct BeatSearch
	{
		std::mutex mutex;
		std::condition_variable signal;
		std::map<std::wstring, Beats> known;
		std::deque<MediaInfo> wanted;
		std::thread thread;
		bool isWorking = false;
		std::atomic<bool> isStopped{ false };
		std::atomic<int> answers{ 0 };
	};

	static BeatSearch& GetSearch()
	{
		static BeatSearch& search = *new BeatSearch();
		return search;
	}

	static void RunSearch()
	{
		BeatSearch& search = GetSearch();
		while (true)
		{
			MediaInfo info;
			{
				std::unique_lock<std::mutex> lock(search.mutex);
				search.isWorking = false;
				search.signal.notify_all();
				search.signal.wait(lock, [&search]() { return search.isStopped || search.wanted.empty() == false; });
				if (search.isStopped)
					return;

				info = search.wanted.front();
				search.wanted.pop_front();
				search.isWorking = true;
			}

			Beats beats = std::make_shared<std::vector<float>>(FindBeats(info, search.isStopped));
			std::lock_guard<std::mutex> lock(search.mutex);
			search.known[info.path] = beats;
			search.answers++;
		}
	}
}




QuickCut::Beats QuickCut::MusicBeats::Get(const MediaInfo& info)
{
	BeatSearch& search = GetSearch();
	std::lock_guard<std::mutex> lock(search.mutex);
	auto found = search.known.find(info.path);
	if (found != search.known.end())
		return found->second;

	search.known[info.path] = nullptr;
	search.wanted.push_back(info);
	if (search.thread.joinable() == false)
	{
		search.isStopped = false;
		search.isWorking = true;
		search.thread = std::thread(RunSearch);
	}
	search.signal.notify_all();
	return nullptr;
}

int QuickCut::MusicBeats::GetAnswerCount()
{
	return GetSearch().answers;
}

void QuickCut::MusicBeats::Wait(double seconds)
{
	BeatSearch& search = GetSearch();
	std::unique_lock<std::mutex> lock(search.mutex);
	search.signal.wait_for(lock, std::chrono::milliseconds((int)(seconds * 1000.0)), [&search]() { return search.isStopped || (search.isWorking == false && search.wanted.empty()); });
}

void QuickCut::MusicBeats::Stop()
{
	BeatSearch& search = GetSearch();
	search.isStopped = true;
	search.signal.notify_all();
	if (search.thread.joinable())
		search.thread.join();
}




/* A straight line through the beats around the clip. A single one that was missed or found too much hardly moves it. */
bool QuickCut::FindRhythm(const std::vector<double>& beats, double from, double to, double& firstBeat, double& distance)
{
	if (beats.size() < 4 || beats.front() > to || beats.back() < from)
		return false;

	int first = (int)(std::lower_bound(beats.begin(), beats.end(), from) - beats.begin());
	int last = (int)(std::upper_bound(beats.begin(), beats.end(), to) - beats.begin());
	while (last - first < 8 && (first > 0 || last < (int)beats.size()))
	{
		first = std::max(0, first - 1);
		last = std::min((int)beats.size(), last + 1);
	}

	std::vector<double> gaps;
	for (int i = first + 1; i < last; i++)
		gaps.push_back(beats[(size_t)i] - beats[(size_t)i - 1]);
	std::nth_element(gaps.begin(), gaps.begin() + (std::ptrdiff_t)gaps.size() / 2, gaps.end());
	double usual = gaps[gaps.size() / 2];
	if (usual < 0.15 || usual > 3.0)
		return false;

	double number = 0.0;
	double count = 0.0;
	double sumX = 0.0;
	double sumY = 0.0;
	double sumXX = 0.0;
	double sumXY = 0.0;
	for (int i = first; i < last; i++)
	{
		if (i > first)
			number += std::max(1.0, std::round((beats[(size_t)i] - beats[(size_t)i - 1]) / usual));
		double y = beats[(size_t)i] - beats[(size_t)first];
		count++;
		sumX += number;
		sumY += y;
		sumXX += number * number;
		sumXY += number * y;
	}
	double divisor = count * sumXX - sumX * sumX;
	if (divisor <= 0.0)
		return false;

	distance = (count * sumXY - sumX * sumY) / divisor;
	firstBeat = beats[(size_t)first] + (sumY - distance * sumX) / count;
	return distance > 0.1;
}

bool QuickCut::FollowMusic(Scene& scene, bool isAsking)
{
	auto isFollowing = [](const ClipLook& look)
	{
		return look.isOnMusic && std::any_of(look.effects.begin(), look.effects.end(), [](LookEffect effect) { return IsBeatEffect(effect); });
	};
	bool isNeeded = std::any_of(scene.clips.begin(), scene.clips.end(), [&](const EditorTimelineClip& clip) { return isFollowing(clip.look); }) ||
		std::any_of(scene.items.begin(), scene.items.end(), [&](const TimelineItem& item) { return isFollowing(item.look); });

	/* Everything that has a rhythm, as times of the timeline. Beats the user has asked for go before those that were found on the way. */
	struct Song
	{
		double start = 0.0;
		double end = 0.0;
		bool isChosen = false;
		std::vector<double> beats;
	};
	std::vector<Song> songs;
	auto addSong = [&songs](const Beats& beats, bool isChosen, double start, double duration, double sourceStart, double sourceSeconds)
	{
		if (beats == nullptr || beats->size() < 4 || duration < 0.5 || sourceSeconds <= 0.0)
			return;

		Song song;
		song.start = start;
		song.end = start + duration;
		song.isChosen = isChosen;
		for (float beat : *beats)
			song.beats.push_back(start + (beat - sourceStart) * duration / sourceSeconds);
		songs.push_back(std::move(song));
	};
	if (isNeeded)
	{
		const double shortestSong = 8.0; // Everything shorter is a noise.
		for (const EditorTimelineClip& clip : scene.clips)
			addSong(clip.settings.isDisabled ? nullptr : clip.settings.beats, true, clip.startSeconds, clip.durationSeconds, clip.sourceStart, clip.sourceSeconds);
		for (const TimelineItem& item : scene.items)
		{
			if (item.asset == nullptr || item.settings.isDisabled)
				continue;

			double seconds = item.durationSeconds * item.settings.speed;
			if (item.settings.beats != nullptr)
				addSong(item.settings.beats, true, item.startSeconds, item.durationSeconds, item.sourceStart, seconds);
			else if (isAsking && item.kind == TimelineItemKind::Sound && item.asset->info.durationSeconds >= shortestSong && scene.GetLane(Scene::GetLaneOf(item)).isMuted == false)
				addSong(MusicBeats::Get(item.asset->info), false, item.startSeconds, item.durationSeconds, item.sourceStart, seconds);
		}
	}

	bool isChanged = false;
	auto follow = [&](ClipLook& look, double start, double duration)
	{
		float speed = 1.0f;
		float begin = 0.0f;
		const Song* best = nullptr;
		double bestLength = 0.2;
		for (const Song& song : songs)
		{
			double length = std::min(song.end, start + duration) - std::max(song.start, start);
			if (length > 0.2 && (best == nullptr || (song.isChosen && best->isChosen == false) || (song.isChosen == best->isChosen && length > bestLength)))
			{
				best = &song;
				bestLength = length;
			}
		}
		double firstBeat = 0.0;
		double distance = 0.0;
		if (isFollowing(look) && best != nullptr && FindRhythm(best->beats, start, start + duration, firstBeat, distance))
		{
			/* The effects count in half seconds. They have rounds of one or two beats, so it's enough to know where the round of two begins. */
			speed = (float)(beatSeconds / distance);
			double part = std::fmod((start - firstBeat) / distance * beatSeconds, beatSeconds * 2.0);
			begin = (float)(part < 0.0 ? part + beatSeconds * 2.0 : part);
		}
		if (std::fabs(look.musicSpeed - speed) < 0.00001f && std::fabs(look.musicStart - begin) < 0.0005f)
			return;

		look.musicSpeed = speed;
		look.musicStart = begin;
		isChanged = true;
	};
	for (EditorTimelineClip& clip : scene.clips)
		follow(clip.look, clip.startSeconds, clip.durationSeconds);
	for (TimelineItem& item : scene.items)
		follow(item.look, item.startSeconds, item.durationSeconds);
	return isChanged;
}
