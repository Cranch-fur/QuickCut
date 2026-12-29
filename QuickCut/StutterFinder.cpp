#include "StutterFinder.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "MediaParts.h"






std::vector<std::pair<double, double>> QuickCut::StutterReport::Get(const StutterSettings& settings) const
{
	std::vector<std::pair<double, double>> found;
	for (const std::pair<double, double>& part : parts[(size_t)settings.area])
	{
		double seconds = part.second - part.first;
		if (seconds >= settings.shortest - 0.001 && seconds <= settings.longest)
			found.push_back(part);
	}
	return found;
}




QuickCut::StutterFinder::StutterFinder(int width, int height, double start, double frameRate) : width(width), height(height), start(start), frameRate(frameRate)
{
}

/* Block by block: something small that moves would vanish in the average of the whole picture. */
double QuickCut::StutterFinder::GetChangedPart(const std::vector<BYTE>& first, const std::vector<BYTE>& second) const
{
	/* The average difference of a block. Below it's the noise that a video codec adds to a still picture. */
	const int noise = blockSize * blockSize * 5 / 2;
	int changed = 0;
	int blocks = 0;
	for (int top = 0; top + blockSize <= height; top += blockSize)
	{
		for (int left = 0; left + blockSize <= width; left += blockSize)
		{
			int sum = 0;
			for (int y = top; y < top + blockSize; y++)
			{
				const BYTE* a = &first[(size_t)y * width + left];
				const BYTE* b = &second[(size_t)y * width + left];
				for (int x = 0; x < blockSize; x++)
					sum += std::abs(a[x] - b[x]);
			}
			changed += sum > noise ? 1 : 0;
			blocks++;
		}
	}
	return blocks > 0 ? (double)changed / blocks : 1.0;
}

void QuickCut::StutterFinder::FinishRow(size_t area)
{
	Row& row = rows[area];
	if (row.count > 1)
	{
		/* A quarter of a picture earlier, so rounding never shows the last repeated one. */
		double from = start + (frame - row.count + 1 - 0.25) / frameRate;
		report.parts[area].push_back({ from, from + (row.count - 1) / frameRate });
	}
	row.count = 0;
}

void QuickCut::StutterFinder::Add(const std::vector<BYTE>& picture)
{
	static const double allowed[(size_t)StutterArea::Count] = { 0.0, 0.006, 0.15 };
	for (size_t area = 0; area < rows.size(); area++)
	{
		Row& row = rows[area];
		if (row.count > 0 && GetChangedPart(row.first, picture) <= allowed[area])
		{
			row.count++;
			continue;
		}
		FinishRow(area);
		row.first = picture;
		row.count = 1;
	}
	frame++;
}

QuickCut::StutterReport QuickCut::StutterFinder::Finish()
{
	for (size_t area = 0; area < rows.size(); area++)
		FinishRow(area);
	return report;
}




bool QuickCut::FindStutters(const MediaInfo& info, double start, double seconds, StutterReport& report, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress)
{
	int width = 0;
	int height = 0;
	MediaParts::FitMediaFrameSize(info, 320, 320, width, height);
	double frameRate = info.frameRate >= 1.0 ? std::min(240.0, info.frameRate) : 30.0;

	/* With a steady rate a gap between two pictures of the file becomes repeated ones. That's how some programs record a stutter. */
	MediaPipeReader reader;
	std::wstring input = L" -ss " + std::to_wstring(std::max(0.0, start)) + L" -t " + std::to_wstring(seconds) + L" -i \"" + info.path + L"\"";
	if (reader.StartFFmpeg(input + L" -an -sn -dn -vf fps=" + std::to_wstring(frameRate) + L",scale=" + std::to_wstring(width) + L":" + std::to_wstring(height) + L":flags=area,format=gray -f rawvideo -pix_fmt gray pipe:1") == false)
		return false;

	StutterFinder finder(width, height, start, frameRate);
	std::vector<BYTE> picture((size_t)width * height);
	long long count = 0;
	while (isCanceled == false && reader.Read(picture.data(), picture.size()))
	{
		finder.Add(picture);
		count++;
		if (onProgress)
			onProgress((float)std::min(1.0, count / frameRate / std::max(0.1, seconds)));
	}
	report = finder.Finish();
	return isCanceled == false && count > 1;
}
