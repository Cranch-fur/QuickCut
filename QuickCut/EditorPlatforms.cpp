#include "Editor.h"
#include "EditorParts.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Core/Animator.h"






/* How the video looks in the apps it's made for: their buttons and texts above the picture. */
namespace QuickCut
{
	using namespace LightWinUI3;
	using namespace EditorParts;

	static const wchar_t* const kPlatformNames[4] = { L"None", L"TikTok", L"YouTube Shorts", L"Instagram Reels" };

	static void PaintHeartIcon(Graphics& graphics, Point center, float size, Color color)
	{
		graphics.FillCircle(color, Point(center.x - size * 0.24f, center.y - size * 0.12f), size * 0.30f);
		graphics.FillCircle(color, Point(center.x + size * 0.24f, center.y - size * 0.12f), size * 0.30f);
		graphics.FillPolygon(color, { Point(center.x - size * 0.50f, center.y + size * 0.02f), Point(center.x + size * 0.50f, center.y + size * 0.02f), Point(center.x, center.y + size * 0.55f) });
	}

	static void PaintCommentIcon(Graphics& graphics, Point center, float size, Color color)
	{
		float stroke = std::max(1.1f, size * 0.10f);
		graphics.DrawRoundedRectangle(color, Rect(center.x - size * 0.50f, center.y - size * 0.42f, size, size * 0.78f), size * 0.24f, stroke);
		graphics.FillPolygon(color, { Point(center.x - size * 0.26f, center.y + size * 0.34f), Point(center.x - size * 0.04f, center.y + size * 0.34f), Point(center.x - size * 0.34f, center.y + size * 0.58f) });
	}

	static void PaintBookmarkIcon(Graphics& graphics, Point center, float size, Color color)
	{
		graphics.FillPolygon(color, { Point(center.x - size * 0.34f, center.y - size * 0.48f), Point(center.x + size * 0.34f, center.y - size * 0.48f), Point(center.x + size * 0.34f, center.y + size * 0.50f), Point(center.x, center.y + size * 0.26f), Point(center.x - size * 0.34f, center.y + size * 0.50f) });
	}

	static void PaintShareIcon(Graphics& graphics, Point center, float size, Color color)
	{
		graphics.FillPolygon(color, { Point(center.x - size * 0.46f, center.y + size * 0.36f), Point(center.x - size * 0.32f, center.y - size * 0.04f), Point(center.x + size * 0.06f, center.y - size * 0.28f), Point(center.x + size * 0.06f, center.y - size * 0.50f), Point(center.x + size * 0.52f, center.y - size * 0.06f), Point(center.x + size * 0.06f, center.y + size * 0.40f), Point(center.x + size * 0.06f, center.y + size * 0.18f), Point(center.x - size * 0.18f, center.y + size * 0.28f) });
	}

	static void PaintProfileIcon(Graphics& graphics, Point center, float radius)
	{
		graphics.FillCircle(Color::FromArgb(255, 255, 255, 255), center, radius);
		Color dark = Color::FromArgb(255, 26, 26, 28);
		graphics.FillCircle(dark, Point(center.x, center.y - radius * 0.20f), radius * 0.30f);
		graphics.FillEllipse(dark, Point(center.x, center.y + radius * 0.56f), radius * 0.52f, radius * 0.36f);
	}

	static void PaintMusicNoteIcon(Graphics& graphics, Point center, float size, Color color)
	{
		float stroke = std::max(1.1f, size * 0.11f);
		graphics.FillCircle(color, Point(center.x - size * 0.20f, center.y + size * 0.28f), size * 0.20f);
		graphics.FillCircle(color, Point(center.x + size * 0.24f, center.y + size * 0.14f), size * 0.20f);
		graphics.DrawLine(color, Point(center.x - size * 0.02f, center.y + size * 0.26f), Point(center.x - size * 0.02f, center.y - size * 0.42f), stroke, true);
		graphics.DrawLine(color, Point(center.x + size * 0.42f, center.y + size * 0.12f), Point(center.x + size * 0.42f, center.y - size * 0.56f), stroke, true);
		graphics.DrawLine(color, Point(center.x - size * 0.02f, center.y - size * 0.42f), Point(center.x + size * 0.42f, center.y - size * 0.56f), stroke, true);
	}

	static void PaintSearchIcon(Graphics& graphics, Point center, float size, Color color)
	{
		float stroke = std::max(1.1f, size * 0.11f);
		graphics.DrawCircle(color, Point(center.x - size * 0.10f, center.y - size * 0.10f), size * 0.30f, stroke);
		graphics.DrawLine(color, Point(center.x + size * 0.12f, center.y + size * 0.12f), Point(center.x + size * 0.40f, center.y + size * 0.40f), stroke, true);
	}

	static void PaintThumbIcon(Graphics& graphics, Point center, float size, Color color, bool up)
	{
		float direction = up ? 1.0f : -1.0f;
		float stroke = std::max(1.1f, size * 0.10f);
		Rect hand(center.x - size * 0.44f, center.y - size * 0.06f, size * 0.88f, size * 0.46f);
		graphics.DrawRoundedRectangle(color, hand, size * 0.14f, stroke);
		float tipY = center.y - direction * size * 0.50f;
		graphics.DrawLine(color, Point(center.x - size * 0.16f, center.y - direction * size * 0.06f), Point(center.x - size * 0.06f, tipY), stroke, true);
		graphics.DrawLine(color, Point(center.x - size * 0.06f, tipY), Point(center.x + size * 0.16f, center.y - direction * size * 0.06f), stroke, true);
	}

	static void PaintThreeDotsIcon(Graphics& graphics, Point center, float size, Color color)
	{
		for (int i = -1; i <= 1; i++)
			graphics.FillCircle(color, Point(center.x + i * size * 0.34f, center.y), size * 0.11f);
	}

	static void PaintCameraIcon(Graphics& graphics, Point center, float size, Color color)
	{
		float stroke = std::max(1.1f, size * 0.10f);
		graphics.DrawRoundedRectangle(color, Rect(center.x - size * 0.48f, center.y - size * 0.32f, size * 0.96f, size * 0.68f), size * 0.16f, stroke);
		graphics.DrawCircle(color, Point(center.x, center.y + size * 0.02f), size * 0.22f, stroke);
		graphics.FillRoundedRectangle(color, Rect(center.x - size * 0.16f, center.y - size * 0.44f, size * 0.32f, size * 0.14f), size * 0.04f);
	}

	static void PaintRemixIcon(Graphics& graphics, Point center, float size, Color color)
	{
		float stroke = std::max(1.1f, size * 0.11f);
		graphics.DrawArc(color, Rect(center.x - size * 0.42f, center.y - size * 0.42f, size * 0.84f, size * 0.84f), 40.0f, 260.0f, stroke, true);
		graphics.FillPolygon(color, { Point(center.x + size * 0.14f, center.y - size * 0.50f), Point(center.x + size * 0.50f, center.y - size * 0.26f), Point(center.x + size * 0.10f, center.y - size * 0.12f) });
		graphics.FillPolygon(color, { Point(center.x - size * 0.10f, center.y + size * 0.12f), Point(center.x - size * 0.46f, center.y + size * 0.02f), Point(center.x - size * 0.18f, center.y + size * 0.34f) });
	}

	static void PaintYouTubeIcon(Graphics& graphics, Point center, float size, Color color)
	{
		graphics.FillRoundedRectangle(color, Rect(center.x - size * 0.5f, center.y - size * 0.36f, size, size * 0.72f), size * 0.20f);
		Color cut = Color::FromArgb(255, 22, 22, 24);
		graphics.FillPolygon(cut, { Point(center.x - size * 0.14f, center.y - size * 0.18f), Point(center.x + size * 0.22f, center.y), Point(center.x - size * 0.14f, center.y + size * 0.18f) });
	}

	static void PaintInstagramIcon(Graphics& graphics, Point center, float size, Color color)
	{
		float stroke = std::max(1.1f, size * 0.10f);
		graphics.DrawRoundedRectangle(color, Rect(center.x - size * 0.44f, center.y - size * 0.44f, size * 0.88f, size * 0.88f), size * 0.26f, stroke);
		graphics.DrawCircle(color, center, size * 0.22f, stroke);
		graphics.FillCircle(color, Point(center.x + size * 0.24f, center.y - size * 0.24f), size * 0.07f);
	}

	/* Draws the phone status bar and the platform specific UI mock-up inside a 9:16 preview stage. */
	static void PaintPlatformOverlay(Graphics& graphics, const Rect& bounds, int platform)
	{
		if (platform <= 0 || bounds.width < 24.0f || bounds.height < 40.0f)
			return;

		float k = std::max(0.65f, std::min(1.8f, bounds.width / 290.0f));
		float x = bounds.x;
		float y = bounds.y;
		float w = bounds.width;
		float h = bounds.height;
		Color white = Color::FromArgb(255, 255, 255, 255);
		Color soft = Color::FromArgb(230, 255, 255, 255);
		Font statusFont(8.5f * k, true);
		Font smallFont(8.0f * k, false);
		Font textFont(9.0f * k, false);
		Font boldFont(9.5f * k, true);
		Font titleFont(13.0f * k, true);
		TextFormat left;
		left.vertical = VerticalAlignment::Center;
		left.singleLine = true;
		left.ellipsis = true;
		TextFormat centered = left;
		centered.horizontal = TextHorizontalAlignment::Center;

		graphics.PushClip(bounds);

		/* Status bar: 9:41, signal bars, Wi-Fi and battery. */
		graphics.DrawText(L"9:41", statusFont, Rect(x + 16.0f * k, y + 9.0f * k, 60.0f * k, 16.0f * k), white, left);
		float statusBase = y + 23.0f * k;
		for (int i = 0; i < 4; i++)
			graphics.FillRoundedRectangle(white, Rect(x + w - 76.0f * k + i * 3.6f * k, statusBase - (3.0f + i * 1.7f) * k, 2.4f * k, (3.0f + i * 1.7f) * k), 0.6f * k);
		graphics.DrawArc(white, Rect(x + w - 58.0f * k, statusBase - 11.0f * k, 14.0f * k, 12.0f * k), 215.0f, 110.0f, 1.4f * k, true);
		graphics.DrawArc(white, Rect(x + w - 55.0f * k, statusBase - 8.0f * k, 8.0f * k, 8.0f * k), 215.0f, 110.0f, 1.4f * k, true);
		graphics.FillCircle(white, Point(x + w - 51.0f * k, statusBase - 1.5f * k), 1.2f * k);
		graphics.DrawRoundedRectangle(white, Rect(x + w - 38.0f * k, y + 12.0f * k, 22.0f * k, 10.0f * k), 2.4f * k, 1.2f * k);
		graphics.FillRoundedRectangle(white, Rect(x + w - 36.0f * k, y + 14.0f * k, 15.0f * k, 6.0f * k), 1.2f * k);
		graphics.FillRoundedRectangle(white, Rect(x + w - 15.0f * k, y + 15.0f * k, 1.8f * k, 4.0f * k), 0.6f * k);

		if (platform == 1)
		{
			/* TikTok: top tabs, right action rail, caption and music disc. */
			float tabY = y + 48.0f * k;
			graphics.DrawText(L"Explore", textFont, Rect(x + 32.0f * k, tabY, 58.0f * k, 20.0f * k), soft, left);
			graphics.DrawText(L"Following", textFont, Rect(x + 96.0f * k, tabY, 64.0f * k, 20.0f * k), soft, left);
			graphics.DrawText(L"For You", boldFont, Rect(x + 170.0f * k, tabY, 62.0f * k, 20.0f * k), white, left);
			graphics.FillRoundedRectangle(white, Rect(x + 185.0f * k, tabY + 20.0f * k, 30.0f * k, 1.6f * k), 0.8f * k);
			PaintSearchIcon(graphics, Point(x + w - 26.0f * k, tabY + 10.0f * k), 20.0f * k, white);

			float railX = x + w - 30.0f * k;
			float step = 50.0f * k;
			float railY = y + h * 0.33f;
			PaintProfileIcon(graphics, Point(railX, railY), 13.0f * k);
			struct TikTokAction { int type; const wchar_t* label; };
			static const TikTokAction actions[4] = { { 0, L"2.8M" }, { 1, L"2.8M" }, { 2, L"2.8M" }, { 3, L"2.8M" } };
			for (int i = 0; i < 4; i++)
			{
				float cy = railY + step * (float)(i + 1) * 1.15f;
				Point center(railX, cy);
				float size = 24.0f * k;
				if (actions[i].type == 0)
					PaintHeartIcon(graphics, center, size, white);
				else if (actions[i].type == 1)
					PaintCommentIcon(graphics, center, size, white);
				else if (actions[i].type == 2)
					PaintBookmarkIcon(graphics, center, size, white);
				else
					PaintShareIcon(graphics, center, size, white);
				graphics.DrawText(actions[i].label, smallFont, Rect(railX - 30.0f * k, cy + 13.0f * k, 60.0f * k, 14.0f * k), white, centered);
			}

			float discY = y + h * 0.86f;
			graphics.DrawCircle(Color::FromArgb(255, 24, 24, 26), Point(railX, discY), 15.0f * k, 1.0f);
			graphics.FillCircle(Color::FromArgb(255, 24, 24, 26), Point(railX, discY), 15.0f * k);
			graphics.DrawCircle(white, Point(railX, discY), 15.0f * k, 1.2f * k);
			PaintMusicNoteIcon(graphics, Point(railX, discY), 15.0f * k, white);

			float textX = x + 16.0f * k;
			float textW = w - 46.0f * k;
			graphics.DrawText(L"Your name", titleFont, Rect(textX, y + h - 88.0f * k, textW, 22.0f * k), white, left);
			graphics.DrawText(L"Here are some descriptions about videos", textFont, Rect(textX, y + h - 64.0f * k, textW, 16.0f * k), soft, left);
			graphics.DrawText(L"See original", smallFont, Rect(textX, y + h - 44.0f * k, textW, 14.0f * k), soft, left);
		}
		else if (platform == 2)
		{
			/* YouTube Shorts: search and menu, like/dislike rail, YouTube badge, channel line. */
			PaintSearchIcon(graphics, Point(x + w - 46.0f * k, y + 34.0f * k), 20.0f * k, white);
			PaintThreeDotsIcon(graphics, Point(x + w - 22.0f * k, y + 34.0f * k), 18.0f * k, white);

			float railX = x + w - 30.0f * k;
			float step = 46.0f * k;
			float railY = y + h * 0.30f;
			PaintThumbIcon(graphics, Point(railX, railY), 24.0f * k, white, true);
			graphics.DrawText(L"2.8M", smallFont, Rect(railX - 30.0f * k, railY + 14.0f * k, 60.0f * k, 14.0f * k), white, centered);
			PaintThumbIcon(graphics, Point(railX, railY + step), 24.0f * k, white, false);
			graphics.DrawText(L"Dislike", smallFont, Rect(railX - 30.0f * k, railY + step + 14.0f * k, 60.0f * k, 14.0f * k), white, centered);
			PaintCommentIcon(graphics, Point(railX, railY + step * 2.0f), 24.0f * k, white);
			graphics.DrawText(L"2.8M", smallFont, Rect(railX - 30.0f * k, railY + step * 2.0f + 14.0f * k, 60.0f * k, 14.0f * k), white, centered);
			PaintShareIcon(graphics, Point(railX, railY + step * 3.0f), 24.0f * k, white);
			graphics.DrawText(L"2.8M", smallFont, Rect(railX - 30.0f * k, railY + step * 3.0f + 14.0f * k, 60.0f * k, 14.0f * k), white, centered);
			PaintRemixIcon(graphics, Point(railX, railY + step * 4.0f), 24.0f * k, white);
			graphics.DrawText(L"2.8M", smallFont, Rect(railX - 30.0f * k, railY + step * 4.0f + 14.0f * k, 60.0f * k, 14.0f * k), white, centered);
			PaintYouTubeIcon(graphics, Point(railX, railY + step * 5.0f + 2.0f * k), 24.0f * k, white);

			float textX = x + 14.0f * k;
			float textW = w - 44.0f * k;
			PaintProfileIcon(graphics, Point(textX + 11.0f * k, y + h - 82.0f * k), 11.0f * k);
			graphics.DrawText(L"@Your name", boldFont, Rect(textX + 28.0f * k, y + h - 94.0f * k, textW - 28.0f * k, 22.0f * k), white, left);
			graphics.DrawText(L"Here are some descriptions about videos", textFont, Rect(textX, y + h - 64.0f * k, textW, 16.0f * k), soft, left);
		}
		else if (platform == 3)
		{
			/* Instagram Reels: search and camera, action rail, channel line and audio. */
			PaintSearchIcon(graphics, Point(x + 26.0f * k, y + 34.0f * k), 20.0f * k, white);
			PaintCameraIcon(graphics, Point(x + w - 26.0f * k, y + 34.0f * k), 20.0f * k, white);

			float railX = x + w - 30.0f * k;
			float step = 50.0f * k;
			float railY = y + h * 0.37f;
			PaintHeartIcon(graphics, Point(railX, railY), 24.0f * k, white);
			graphics.DrawText(L"2.8M", smallFont, Rect(railX - 30.0f * k, railY + 14.0f * k, 60.0f * k, 14.0f * k), white, centered);
			PaintCommentIcon(graphics, Point(railX, railY + step), 24.0f * k, white);
			graphics.DrawText(L"2.8M", smallFont, Rect(railX - 30.0f * k, railY + step + 14.0f * k, 60.0f * k, 14.0f * k), white, centered);
			PaintShareIcon(graphics, Point(railX, railY + step * 2.0f), 24.0f * k, white);
			graphics.DrawText(L"2.8M", smallFont, Rect(railX - 30.0f * k, railY + step * 2.0f + 14.0f * k, 60.0f * k, 14.0f * k), white, centered);
			PaintThreeDotsIcon(graphics, Point(railX, railY + step * 3.0f + 4.0f * k), 20.0f * k, white);

			float textX = x + 14.0f * k;
			float textW = w - 46.0f * k;
			PaintProfileIcon(graphics, Point(textX + 11.0f * k, y + h - 88.0f * k), 11.0f * k);
			graphics.DrawText(L"@Your name", boldFont, Rect(textX + 28.0f * k, y + h - 100.0f * k, textW - 28.0f * k, 22.0f * k), white, left);
			graphics.DrawText(L"Here are some descriptions about videos", textFont, Rect(textX, y + h - 68.0f * k, textW, 16.0f * k), soft, left);
			PaintMusicNoteIcon(graphics, Point(textX + 9.0f * k, y + h - 40.0f * k), 15.0f * k, soft);
			graphics.DrawText(L"Music name", textFont, Rect(textX + 24.0f * k, y + h - 48.0f * k, textW - 24.0f * k, 16.0f * k), soft, left);
			graphics.FillRoundedRectangle(Color::FromArgb(255, 32, 32, 34), Rect(x + w - 44.0f * k, y + h - 50.0f * k, 28.0f * k, 28.0f * k), 7.0f * k);
			PaintCameraIcon(graphics, Point(x + w - 30.0f * k, y + h - 36.0f * k), 17.0f * k, white);
		}

		graphics.PopClip();
	}




	EditorPlatformPopup::EditorPlatformPopup(int selected) : selectedIndex(std::max(0, std::min(3, selected)))
	{
		navigatesParts = true;
		this->shadowMargin = 12.0f;
		this->padding = 4.0f;
		this->cornerRadius = 8.0f;
		this->surfaceColor = this->GetPalette().flyoutBackground;
		this->UpdateSize();
	}

	Rect EditorPlatformPopup::GetHeaderBounds() const
	{
		return Rect(this->shadowMargin + this->padding, this->shadowMargin + this->padding, this->contentWidth - this->padding * 2.0f, 54.0f);
	}

	Rect EditorPlatformPopup::GetRowBounds(int index) const
	{
		float y = this->shadowMargin + this->padding + 54.0f + index * 34.0f + (index >= 3 ? 9.0f : 0.0f);
		return Rect(this->shadowMargin + this->padding, y, this->contentWidth - this->padding * 2.0f, 34.0f);
	}

	int EditorPlatformPopup::RowAt(Point point) const
	{
		for (int i = 0; i < 4; i++)
		{
			if (this->GetRowBounds(i).Contains(point))
				return i;
		}

		return -1;
	}

	void EditorPlatformPopup::UpdateSize()
	{
		this->bounds.width = this->contentWidth + this->shadowMargin * 2.0f;
		this->bounds.height = this->padding * 2.0f + 54.0f + 4.0f * 34.0f + 9.0f + this->shadowMargin * 2.0f;
	}

	void EditorPlatformPopup::Choose(int index)
	{
		/* Rows are shown as TikTok, YouTube Shorts, Reels для Instagram, then "Нет"; values are 0 = none, 1..3 = platform. */
		if (index < 0 || index >= 4)
			return;

		int platform = index < 3 ? index + 1 : 0;
		std::function<void(int)> callback = this->onChosen;
		if (this->window != nullptr)
			this->window->ClosePopup();
		if (callback)
			callback(platform);
	}

	void EditorPlatformPopup::ShowAt(Window* window, Point contentWindowPoint)
	{
		if (window == nullptr)
			return;

		this->bounds.x = contentWindowPoint.x - this->shadowMargin;
		this->bounds.y = contentWindowPoint.y - this->shadowMargin;
		window->OpenPopup(std::unique_ptr<Control>(this), Point(this->bounds.x, this->bounds.y));
	}

	void EditorPlatformPopup::OnPaint(Graphics& graphics)
	{
		Popup::OnPaint(graphics);
		const Palette& palette = this->GetPalette();
		Color base = this->GetBackgroundColor();
		Rect header = this->GetHeaderBounds();
		Font titleFont = Typography::GetFont(TextStyle::Body);
		Font subtitleFont = Typography::GetFont(TextStyle::Caption);
		TextFormat format;
		format.vertical = VerticalAlignment::Center;
		format.singleLine = true;
		format.ellipsis = true;

		graphics.DrawText(Tr(L"See how the video will look on ..."), titleFont, Rect(header.x + 10.0f, header.y + 4.0f, header.width - 20.0f, 24.0f), Rendering::Compose(palette.textPrimary, base), base, format);
		graphics.DrawText(Tr(L"It can look different on other devices"), subtitleFont, Rect(header.x + 10.0f, header.y + 28.0f, header.width - 20.0f, 18.0f), Rendering::Compose(palette.textSecondary, base), base, format);

		Rect separator = this->GetRowBounds(3);
		graphics.FillRectangle(Rendering::Compose(palette.dividerStroke, base), Rect(separator.x + 8.0f, separator.y - 5.0f, separator.width - 16.0f, 1.0f));

		for (int i = 0; i < 4; i++)
		{
			Rect row = this->GetRowBounds(i);
			bool hot = i == this->hotIndex;
			bool pressed = hot && i == this->pressedIndex;
			if (hot)
				graphics.FillRoundedRectangle(pressed ? palette.subtleFillTertiary : palette.subtleFillSecondary, row, 5.0f);

			int platform = i < 3 ? i + 1 : 0;
			Color iconColor = Rendering::Compose(palette.textPrimary, base);
			float textX = row.x + 12.0f;
			if (i < 3)
			{
				Point iconCenter(row.x + 24.0f, row.y + row.height * 0.5f);
				if (platform == 1)
					PaintMusicNoteIcon(graphics, iconCenter, 17.0f, iconColor);
				else if (platform == 2)
					PaintYouTubeIcon(graphics, iconCenter, 18.0f, iconColor);
				else
					PaintInstagramIcon(graphics, iconCenter, 18.0f, iconColor);
				textX = row.x + 46.0f;
			}

			graphics.DrawText(Tr(kPlatformNames[platform]), Typography::GetFont(TextStyle::Body), Rect(textX, row.y, row.width - (textX - row.x) - 40.0f, row.height), Rendering::Compose(palette.textPrimary, base), base, format);
			if (platform == this->selectedIndex)
				Rendering::DrawCheckMark(graphics, Rect(row.Right() - 30.0f, row.y + 9.5f, 15.0f, 15.0f), Rendering::Compose(palette.accentDefault, base), 1.8f);
		}
	}

	void EditorPlatformPopup::OnMouseMove(const MouseEventArgs& e)
	{
		int row = this->RowAt(e.location);
		if (row != this->hotIndex)
		{
			this->hotIndex = row;
			this->Invalidate();
		}
	}

	void EditorPlatformPopup::OnMouseLeave()
	{
		if (this->hotIndex != -1)
		{
			this->hotIndex = -1;
			this->Invalidate();
		}
	}

	bool EditorPlatformPopup::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return false;

		int row = this->RowAt(e.location);
		if (row < 0)
			return false;
		this->hotIndex = row;
		this->pressedIndex = row;
		this->Invalidate();
		return true;
	}

	void EditorPlatformPopup::OnMouseUp(const MouseEventArgs& e)
	{
		int pressed = this->pressedIndex;
		this->pressedIndex = -1;
		if (pressed >= 0 && pressed == this->RowAt(e.location))
			this->Choose(pressed);
		else
			this->Invalidate();
	}




	EditorPreviewOverlay::EditorPreviewOverlay()
	{
		this->showsHover = false;
		this->visible = false;
		this->isMirroredByFlow = false; // The apps look the same everywhere.
	}

	void EditorPreviewOverlay::SetPlatform(int value)
	{
		if (this->platform == value)
			return;
		this->platform = value;
		this->Invalidate();
	}

	int EditorPreviewOverlay::GetPlatform() const
	{
		return this->platform;
	}

	void EditorPreviewOverlay::SetCanvasRect(const Rect& value)
	{
		if (this->canvas.x == value.x && this->canvas.y == value.y && this->canvas.width == value.width && this->canvas.height == value.height)
			return;
		this->canvas = value;
		this->Invalidate();
	}

	void EditorPreviewOverlay::OnPaint(Graphics& graphics)
	{
		if (this->platform <= 0)
			return;
		Rect area = this->canvas.IsEmpty() ? Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height) : this->canvas;
		PaintPlatformOverlay(graphics, area, this->platform);
	}




	EditorEmptyAreasOverlay::EditorEmptyAreasOverlay()
	{
		this->showsHover = false;
		this->visible = false;
		this->isMirroredByFlow = false;
	}

	void EditorEmptyAreasOverlay::SetMask(int width, int height, const std::vector<BYTE>& coverage)
	{
		if (width <= 0 || height <= 0 || coverage.size() < (size_t)width * height)
		{
			this->ClearMask();
			return;
		}
		this->maskWidth = width;
		this->maskHeight = height;
		this->mask.assign(coverage.begin(), coverage.begin() + (std::ptrdiff_t)((size_t)width * height));
		this->Invalidate();
	}

	void EditorEmptyAreasOverlay::ClearMask()
	{
		if (this->mask.empty() && this->maskWidth == 0)
			return;
		this->mask.clear();
		this->maskWidth = 0;
		this->maskHeight = 0;
		this->Invalidate();
	}

	bool EditorEmptyAreasOverlay::HasMask() const
	{
		return this->maskWidth > 0 && this->maskHeight > 0 && this->mask.empty() == false;
	}

	void EditorEmptyAreasOverlay::SetCanvasRect(const Rect& value)
	{
		if (this->canvas.x == value.x && this->canvas.y == value.y && this->canvas.width == value.width && this->canvas.height == value.height)
			return;
		this->canvas = value;
		this->Invalidate();
	}

	/* The empty pixels get the black and pink checkerboard of a missing picture, the rest stays transparent. */
	void EditorEmptyAreasOverlay::OnPaint(Graphics& graphics)
	{
		if (this->HasMask() == false || this->canvas.width <= 0.0f || this->canvas.height <= 0.0f)
			return;
		Gdiplus::Graphics* native = graphics.Native();
		if (native == nullptr)
			return;

		const int w = this->maskWidth;
		const int h = this->maskHeight;
		const float cell = 16.0f;   // Logical pixels of a square on the screen.
		const float speed = 40.0f;  // Logical pixels a second along each axis.
		float shownPerMask = this->canvas.width / (float)w;
		if (shownPerMask <= 0.0001f)
			return;
		int cellPixels = std::max(2, (int)std::lround(cell / shownPerMask));
		int period = cellPixels * 2;
		double seconds = Animator::PreciseClock() / 1000.0;
		long long moved = (long long)std::floor(seconds * speed / shownPerMask);
		int shift = (int)(moved % period);
		if (shift < 0)
			shift += period;

		static const BYTE pink[4] = { 255, 0, 255, 255 }; // Blue, green, red and alpha, as GDI+ keeps them.
		static const BYTE black[4] = { 0, 0, 0, 255 };
		this->pattern.resize((size_t)w * 2 * 4);
		BYTE* evenRow = this->pattern.data();
		BYTE* oddRow = evenRow + (size_t)w * 4;
		for (int x = 0; x < w; x++)
		{
			bool isEven = (((x + shift) / cellPixels) & 1) == 0;
			std::memcpy(evenRow + (size_t)x * 4, isEven ? pink : black, 4);
			std::memcpy(oddRow + (size_t)x * 4, isEven ? black : pink, 4);
		}

		this->pixels.resize((size_t)w * h * 4);
		for (int y = 0; y < h; y++)
		{
			const BYTE* cover = this->mask.data() + (size_t)y * w;
			const BYTE* source = ((((y + shift) / cellPixels) & 1) == 0) ? evenRow : oddRow;
			BYTE* target = this->pixels.data() + (size_t)y * w * 4;
			int x = 0;
			while (x < w)
			{
				int start = x;
				if (cover[x] == 0)
				{
					while (x < w && cover[x] == 0)
						x++;
					std::memcpy(target + (size_t)start * 4, source + (size_t)start * 4, (size_t)(x - start) * 4);
				}
				else
				{
					while (x < w && cover[x] != 0)
						x++;
					std::memset(target + (size_t)start * 4, 0, (size_t)(x - start) * 4);
				}
			}
		}

		Gdiplus::Bitmap bitmap(w, h, w * 4, PixelFormat32bppPARGB, this->pixels.data());
		Gdiplus::InterpolationMode oldInterpolation = native->GetInterpolationMode();
		Gdiplus::PixelOffsetMode oldPixelOffset = native->GetPixelOffsetMode();
		native->SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
		native->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
		graphics.PushClip(this->GetLocalBounds());
		native->DrawImage(&bitmap, Gdiplus::RectF(this->canvas.x, this->canvas.y, this->canvas.width, this->canvas.height));
		graphics.PopClip();
		native->SetInterpolationMode(oldInterpolation);
		native->SetPixelOffsetMode(oldPixelOffset);
	}
}

int QuickCut::EditorPlatformPopup::GetAccessiblePartCount() const
{
	return 4;
}

void QuickCut::EditorPlatformPopup::DescribePart(int part, AccessibleElement& element) const
{
	element.role = AccessibleRole::ListItem;
	element.canClick = true;
	element.name = Tr(kPlatformNames[part]);
	element.selectState = part == selectedIndex ? 1 : 0;
	element.bounds = GetRowBounds(part);
}
