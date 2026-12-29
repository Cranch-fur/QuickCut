#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Controls/Popup.h"
#include "ProjectFile.h"






/*
	The cover of a video: a picture from the video or from a file, with texts on it. It's shown on the start screen and in front of the main track,
	and it's saved beside the exported video, because websites ask for it when the video is uploaded.
*/
namespace LightWinUI3
{
	class Button;
	class CheckBox;
	class Label;
	class Slider;
	class TextBox;
}

namespace QuickCut
{
	using namespace LightWinUI3;

	/* What the dialog needs from the editor. */
	struct CoverSource
	{
		double durationSeconds = 0.0; // 0 = there's no video yet.
		int width = 1920;             // Of the cover.
		int height = 1080;
		std::function<std::shared_ptr<Gdiplus::Bitmap>(double, int, int)> render;    // The real picture at a time, not larger than this. Takes a moment.
		std::function<std::shared_ptr<Gdiplus::Bitmap>(double)> getQuickPicture;     // One that's there already, null when there's none.
	};




	/* The picture with the texts on it. The texts can be moved while they're edited. */
	class CoverCanvas : public Control
	{
	private:
		std::shared_ptr<Gdiplus::Bitmap> picture;
		float aspect = 1.0f;
		bool isDragging = false;
		Point grabbed; // From the pointer to the middle of the text.

		Rect GetPictureArea() const;
		int TextAt(Point point) const;


	public:
		std::vector<TimelineItem> texts;
		int selected = -1;
		bool isEditing = false;
		std::function<void()> onSelected;


		explicit CoverCanvas(float aspect);

		void SetPicture(std::shared_ptr<Gdiplus::Bitmap> newPicture);
		const std::shared_ptr<Gdiplus::Bitmap>& GetPicture() const;

		/* The picture fills the whole area, what doesn't fit is cut off evenly. */
		static void Paint(Gdiplus::Graphics& graphics, Gdiplus::Bitmap* picture, const std::vector<TimelineItem>& texts, const Rect& area);

		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnCaptureLost() override;
		bool OnKeyDown(const KeyEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
		int GetActivePart() const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};




	/* The whole video as a row of pictures with a mark at the chosen time. */
	class CoverStrip : public Control
	{
	private:
		const CoverSource& source;
		double seconds = 0.0;
		bool isDragging = false;

		void MoveTo(float x);


	public:
		std::function<void(double)> onMoved;


		CoverStrip(const CoverSource& source, double seconds);

		double GetSeconds() const;

		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		void OnCaptureLost() override;
		bool OnKeyDown(const KeyEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		void UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number) override;
	};




	/* The ready styles for a text, a row of tiles that can be moved with the wheel. */
	class CoverStyles : public Control
	{
	private:
		static constexpr float tileSize = 42.0f;
		static constexpr float gap = 6.0f;

		float scroll = 0.0f;
		int hotIndex = -1;

		Rect GetTileBounds(int index) const;
		int TileAt(Point point) const;


	public:
		std::function<void(int)> onChosen;


		CoverStyles();

		void OnPaint(Graphics& graphics) override;
		void OnMouseMove(const MouseEventArgs& e) override;
		void OnMouseLeave() override;
		bool OnMouseDown(const MouseEventArgs& e) override;
		void OnMouseUp(const MouseEventArgs& e) override;
		bool OnMouseWheel(const MouseEventArgs& e) override;

		void Describe(AccessibleElement& element) const override;
		int GetAccessiblePartCount() const override;
		void DescribePart(int part, AccessibleElement& element) const override;
	};




	class CoverDialog : public Popup
	{
	private:
		ProjectCover cover;
		CoverSource source;
		float contentWidth = 700.0f;
		bool isEditing = false;
		bool isUpdating = false;
		bool isWaiting = false;            // The real picture of the chosen time is still missing.
		unsigned long long movedTime = 0;  // When the mark was moved the last time.

		CoverCanvas* canvas = nullptr;
		CoverStrip* strip = nullptr;
		CoverStyles* styles = nullptr;
		Button* fromVideoButton = nullptr;
		Button* fromFileButton = nullptr;
		Button* fileButton = nullptr;
		Label* fileLabel = nullptr;
		CheckBox* exportBox = nullptr;
		TextBox* textBox = nullptr;
		Slider* sizeSlider = nullptr;
		Label* sizeLabel = nullptr;
		Button* addButton = nullptr;
		Button* deleteButton = nullptr;
		Button* editButton = nullptr;
		Button* removeButton = nullptr;
		Button* saveButton = nullptr;

		void ShowControls();
		void ShowText(); // Of the selected text in the controls.
		void SetFromFile(bool isFromFile);
		void ChooseFile();
		void LoadPicture();
		void RenderPicture();
		void AddText();
		void Save();


	public:
		std::function<void(const ProjectCover&, std::shared_ptr<Gdiplus::Bitmap>)> onSaved;
		std::function<void()> onRemoved;


		CoverDialog(const ProjectCover& cover, const CoverSource& source, Size client);
		~CoverDialog() override;
	};
}
