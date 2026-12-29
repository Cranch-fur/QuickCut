#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Scene.h"






/*
	Projects on the disk: a text file with the media, everything on the timeline and all settings, and a small picture for the start screen.
	They're in the documents of the user, in the folder "QuickCut". Values that are the default aren't written, unknown ones are skipped,
	so older and newer versions of the program can read each other's files.
*/
namespace QuickCut
{
	/* Another timeline of the same project. */
	struct ProjectTimeline
	{
		std::wstring name;
		double playheadSeconds = 0.0;
		Scene scene;
		int id = 0;
	};




	/* The picture that stands for the video. The finished one is in a file beside the project, this is what it's made of. */
	struct ProjectCover
	{
		bool isChosen = false;
		bool isFromFile = false;
		double seconds = 0.0;            // The time of the picture in the video.
		std::wstring file;               // The picture from outside.
		std::vector<TimelineItem> texts;
		bool isExported = true;          // It's saved beside the exported video.
	};




	struct ProjectData
	{
		std::wstring name;
		int aspect = 0;
		double playheadSeconds = 0.0;
		std::vector<std::shared_ptr<MediaAsset>> media; // What's in the media list.
		Scene scene;                                    // The timeline that was open.
		std::wstring timelineName;
		int timelineIndex = 0;                          // Its place between the others.
		int timelineId = 0;
		std::vector<ProjectTimeline> otherTimelines;
		std::vector<std::wstring> missingFiles;         // Only after loading.
		ProjectCover cover;
		std::wstring sourcePath;                        // Where it's open, a packed copy takes the cover from there.
	};




	struct ProjectInfo
	{
		std::wstring path;
		std::wstring name;
		std::wstring date;
		double durationSeconds = 0.0;
		unsigned long long changed = 0; // For sorting.
		std::shared_ptr<Gdiplus::Bitmap> picture;
	};




	/* How the project was at an earlier time. */
	struct ProjectVersion
	{
		std::wstring path;
		std::wstring date;
		double durationSeconds = 0.0;
		unsigned long long changed = 0;
	};




	class ProjectFile
	{
	public:
		static std::wstring GetFolder(); // The one of the settings.
		static std::vector<std::wstring> GetProjectPaths(const std::wstring& folder);
		static bool IsProject(const std::wstring& path); // By its extension.

		/* What the start screen shows of a project. */
		static bool ReadInfo(const std::wstring& path, ProjectInfo& project);

		/* The newest first. */
		static std::vector<ProjectInfo> GetProjects();

		/* An unused path for a project with this name. */
		static std::wstring CreatePath(const std::wstring& name, const std::wstring& folder = L"");
		static std::wstring CreateName(); // "Untitled project" or the next number of it.

		static bool Save(const std::wstring& path, const ProjectData& project);

		/* A short text that's only the same for two scenes when they look and sound the same. */
		static std::wstring GetSceneKey(const Scene& scene);

		/* A short text that's only the same for two scenes when their pictures are the same. Sound is left out. */
		static std::wstring GetVisualSceneKey(const Scene& scene);

		/* Files that aren't at their place any more are looked for in "Media" next to the project and in the folder with everything below it. */
		static bool Load(const std::wstring& path, ProjectData& project, const std::wstring& searchFolder = L"");
		static void SavePicture(const std::wstring& path, const MediaDecodedFrame& frame);
		static bool HasPicture(const std::wstring& path);

		/* The cover in its full size. */
		static void SaveCover(const std::wstring& path, const MediaDecodedFrame& frame);
		static std::shared_ptr<Gdiplus::Bitmap> LoadCover(const std::wstring& path);
		static void DeleteCover(const std::wstring& path);

		/* Renames, copies and deletes the picture too. They return the new path, or nothing when it didn't work. */
		static std::wstring Rename(const std::wstring& path, const std::wstring& name);
		static std::wstring Duplicate(const std::wstring& path);
		static bool Delete(const std::wstring& path); // Into the recycle bin.
		static bool Move(const std::wstring& path, const std::wstring& folder); // With everything that belongs to it.

		/* Earlier versions are in "Backups" next to the project, the newest first. The file as it is now becomes one of them. */
		static bool KeepVersion(const std::wstring& path);
		static std::vector<ProjectVersion> GetVersions(const std::wstring& path);
		static bool RestoreVersion(const std::wstring& path, const std::wstring& version);

		/* What isn't in the project's file yet, for the case that the program is ended by a crash. */
		static std::wstring GetRecoveryPath(const std::wstring& path);
		static bool HasRecovery(const std::wstring& path);

		/* A new folder with the project and copies of all of its files. Returns the path of the new project. */
		static std::wstring Pack(const ProjectData& project, const std::wstring& folder, const std::atomic<bool>& isCanceled, const std::function<void(float)>& onProgress);

		/* The looks of texts the user has kept, small files in the same format. Saving returns the name, or nothing when it didn't work. */
		static std::vector<std::wstring> GetTextPresets();
		static std::wstring SaveTextPreset(const TimelineItem& item);
		static bool LoadTextPreset(const std::wstring& name, TimelineItem& item);
		static bool DeleteTextPreset(const std::wstring& name);
	};
}
