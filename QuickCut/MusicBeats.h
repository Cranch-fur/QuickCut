#pragma once
#include <atomic>
#include <memory>
#include <vector>

#include "Scene.h"






/*
	Lets the effects on the beat follow the music of the project. The beats of a song are found once in a thread of its own,
	and every clip with such an effect gets the tempo that's heard while it's shown.
*/
namespace QuickCut
{
	namespace MusicBeats
	{
		/* Never waits: the first question starts the search. Null as long as nobody knows, empty when the sound has no clear rhythm. */
		std::shared_ptr<const std::vector<float>> Get(const MediaInfo& info);

		/* A number that changes with every new answer. */
		int GetAnswerCount();

		/* For the export: until everything is known, but not longer than this. */
		void Wait(double seconds);

		/* When the program ends. */
		void Stop();
	}




	/* The rhythm on the timeline between two times. False when there's no music at that time. */
	bool FindRhythm(const std::vector<double>& beats, double from, double to, double& firstBeat, double& distance);

	/* Fits the looks of all clips to the music. With isAsking the beats of new songs are looked for. True when something has changed. */
	bool FollowMusic(Scene& scene, bool isAsking);
}
