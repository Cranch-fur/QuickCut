#pragma once
#include <array>
#include <atomic>
#include <functional>
#include <utility>
#include <vector>

#include "Media.h"






/*
	Finds the moments in which a recording got stuck: the same picture several times in a row, as when a game stutters.
	Everything is compared with the first picture of such a row, so a slow movement isn't taken for a standstill.
*/
namespace QuickCut
{
	/* What has to stand still for it. */
	enum class StutterArea
	{
		Everything,
		NearlyEverything, // A mouse pointer or a small number may change.
		MostOfIt,         // A camera picture or a chat in the corner goes on.
		Count,
	};




	struct StutterSettings
	{
		double shortest = 0.15; // Seconds. Games often show a picture two or three times, nobody sees that.
		double longest = 5.0;   // What stands still for longer is a menu or a still picture, not a stutter.
		StutterArea area = StutterArea::NearlyEverything;
	};




	/* The rows of repeated pictures in a part of a file, for every area. The times are those of the file, without the first picture of each row. */
	struct StutterReport
	{
		std::array<std::vector<std::pair<double, double>>, (size_t)StutterArea::Count> parts;

		std::vector<std::pair<double, double>> Get(const StutterSettings& settings) const;
	};




	/* Gets the gray pictures one after the other. */
	class StutterFinder
	{
	private:
		static constexpr int blockSize = 8;

		struct Row
		{
			std::vector<BYTE> first; // The picture that's repeated.
			int count = 0;
		};

		int width = 0;
		int height = 0;
		double start = 0.0;
		double frameRate = 30.0;
		long long frame = 0;
		std::array<Row, (size_t)StutterArea::Count> rows;
		StutterReport report;

		double GetChangedPart(const std::vector<BYTE>& first, const std::vector<BYTE>& second) const; // From 0 to 1.
		void FinishRow(size_t area);


	public:
		StutterFinder(int width, int height, double start, double frameRate);

		void Add(const std::vector<BYTE>& picture);
		StutterReport Finish();
	};




	/* Reads this part of the file, so it runs in a thread of its own. */
	bool FindStutters(const MediaInfo& info, double start, double seconds, StutterReport& report, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress);
}
