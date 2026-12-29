#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <thread>






/*
	Newer versions of the program. They're published as releases on GitHub: a release is called like its version, for example "v1.5.0",
	and has the installer as a file whose name ends with "Setup.exe". Nothing is asked for while there's no repository below.
*/
namespace QuickCut
{
	/* The same as in QuickCut.rc and in the script of the installer. */
	static constexpr const wchar_t* programVersion = L"1.0.0";

	/* Where the releases are, "owner/name". Fill this in to turn the updates on. */
	/* The repository: https://github.com/Cranch-fur/QuickCut (it will be published soon). */
	static constexpr const wchar_t* updateRepository = L"Cranch-fur/QuickCut";




	struct UpdateInfo
	{
		std::wstring version;
		std::wstring notes;
		std::wstring address;  // Of the installer.
		std::string checksum;  // SHA-256.
	};

	/* Negative when the first version is older. */
	int CompareVersions(const std::wstring& first, const std::wstring& second);

	/* Reads what GitHub says about a release. False when it isn't one with an installer. */
	bool ParseRelease(const std::string& text, UpdateInfo& update);




	/* Looks for a newer version and fetches its installer, both without holding up the window. */
	class UpdateCheck
	{
	public:
		enum class State
		{
			Idle,
			Looking,
			Newest,      // There's nothing newer.
			Found,
			Downloading,
			Downloaded,
			Failed,
		};


	private:
		struct Work
		{
			std::atomic<int> state{ (int)State::Idle };
			std::atomic<float> progress{ 0.0f };
			std::atomic<bool> isCanceled{ false };
			UpdateInfo update;
			std::wstring installer;
		};

		std::shared_ptr<Work> work = std::make_shared<Work>(); // Shared with the thread, which may still wait for an answer when nobody is interested anymore.


	public:
		~UpdateCheck();

		static bool IsPossible();
		static UpdateInfo GetKnown();            // What was found the last time, if it's still newer than this program.
		static void LookInBackground();          // Once a day. The next start of the program tells about it.

		void Look();
		void Download();
		State GetState() const;
		float GetProgress() const;
		const UpdateInfo& GetUpdate() const;     // When something was found.
		bool Install() const;                    // Starts the installer. The program has to end then.
	};
}
