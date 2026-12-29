#pragma once
#include <memory>
#include <string>
#include <vector>

#include "Core/Graphics.h"
#include "Media.h"
#include "TextSettings.h"






/*
	What lies on the timeline above and below the clips: texts, stickers, subtitles and sounds.
	Texts and stickers are painted by the same code in the player and in the exported video. Their positions and sizes are parts of the picture, so they're the same at every resolution.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class TimelineItemKind
	{
		Text,
		Sticker,
		Subtitle,
		Sound,
		Clip, // A video or picture on a layer of its own.
		Adjustment, // Changes everything below it, its look and its colors are in the settings.
	};




	/* What keyframes can change of a text, sticker or subtitle. The numbers are saved in projects, new ones are added at the end. */
	enum class ItemProperty
	{
		Size,
		Horizontal,
		Vertical,
		Rotation,
		Opacity,

		ScaleX,
		ScaleY,
		LetterSpacing,
		LineSpacing,
		StrokeWidth,
		BackgroundOpacity,
		BackgroundRounding,
		BackgroundHeight,
		BackgroundWidth,
		BackgroundX,
		BackgroundY,
		GlowIntensity,
		GlowRange,
		GlowX,
		GlowY,
		ShadowOpacity,
		ShadowBlur,
		ShadowDistance,
		ShadowAngle,
		Curve,

		/* Colors have three values each: red, green and blue. */
		TextColor,
		StrokeColor = TextColor + 3,
		BackgroundColor = StrokeColor + 3,
		GlowColor = BackgroundColor + 3,
		ShadowColor = GlowColor + 3,
		Count = ShadowColor + 3,
	};




	/* How a value is shown in the settings: shown = saved * factor + offset. */
	struct ItemPropertyInfo
	{
		const wchar_t* key;   // In project files.
		const wchar_t* name;  // English, for Tr.
		float minimum;
		float maximum;
		float defaultValue;
		float step;
		int decimalPlaces;
		const wchar_t* unit;
		float factor;
		float offset;
	};

	const ItemPropertyInfo& GetItemPropertyInfo(ItemProperty property);




	struct TimelineItem
	{
		int id = 0;
		TimelineItemKind kind = TimelineItemKind::Text;
		double startSeconds = 0.0;
		double durationSeconds = 3.0;
		int group = 0;                      // What has the same number is selected together, 0 = it stands alone.
		int layer = 1;                      // Above the main track, or behind it when it's negative. Sounds count from 0.

		std::vector<std::pair<float, float>> wordTimes; // When each word is spoken, from the start of the item. Empty = nobody knows.
		bool hasOwnLook = false;            // A subtitle that doesn't look like the others.
		std::wstring text;                  // The name of a sticker or a sound.
		TextSettings textSettings;          // Stickers use the scale and the animations.
		Color color = Color::FromArgb(255, 255, 255, 255);
		int stickerIndex = -1;              // -1 = the picture.
		std::shared_ptr<Gdiplus::Bitmap> picture;
		std::wstring picturePath;           // The file it was loaded from.

		float centerX = 0.5f;               // Parts of the width and the height of the picture.
		float centerY = 0.5f;
		float size = 0.09f;                 // The height of a line of text or of a sticker.
		float rotation = 0.0f;
		float opacity = 1.0f;

		bool isTracked = false;             // It follows something in the picture.
		float trackX = 0.5f;                // The middle and the size of the frame around the object.
		float trackY = 0.5f;
		float trackSize = 0.2f;
		std::shared_ptr<const MotionTrack> track; // Places on the canvas, the time counts from the start of the item.
		double trackStart = 0.0;            // Where the item starts in the track, not 0 after it was cut.
		float shownX = 0.0f;                // How far the track moves it at the moment, only At fills them.
		float shownY = 0.0f;

		std::shared_ptr<MediaAsset> asset;  // Of a sound or clip.
		ClipSettings settings;
		ClipLook look;
		double sourceStart = 0.0;           // Where it starts in the file.

		KeyframeTracks keyframes;           // With an ItemProperty. Those of sounds and clips are in their settings.

		double GetEndSeconds() const;
		bool IsVisual() const;
		bool HasSound() const;
		bool HasSettings() const;           // A sound or a clip, the panel for clips is for them.
		double GetLongestDuration() const;  // As long as the rest of its file lasts.
		bool IsActiveAt(double seconds) const;
		float GetValue(ItemProperty property) const;
		void SetValue(ItemProperty property, float value);
		bool HasChangingLook() const;       // Animations, keyframes or a track: it's not the same all the time.

		/* The item with the values its keyframes give it at a time of the timeline. */
		TimelineItem At(double seconds) const;

		/* Takes the values of an item that was changed at this time. Those with keyframes get one there. */
		void SetValuesAt(const TimelineItem& changed, double seconds);
		KeyframeTracks& GetKeyframes();

		/* After the start was moved by this many seconds while everything stays at its time of the timeline. */
		void ShiftContents(double seconds);

		/* For changing several texts at once: takes what's different between two states of another one, but neither its words nor its place. */
		void TakeChanges(const TimelineItem& before, const TimelineItem& after, double seconds);
		const KeyframeTracks& GetKeyframes() const;
	};




	struct TextStyleInfo
	{
		const wchar_t* name;       // English, for Tr.
		const wchar_t* fontFamily; // Arial is used where it's not installed.
		bool isBold;
		bool isItalic;
		Color color;
		Color outlineColor;
		float outlineWidth;        // A part of the height of the text.
		Color shadowColor;
		float shadowDistance;
		Color boxColor;
		float boxRounding;         // 0 = sharp corners, 1 = round ends.
		Color glowColor;
	};

	/* The templates of the text tab. */
	const std::vector<TextStyleInfo>& GetTextStyles();

	/* Gives a text the font, the colors and the decoration of a template. */
	void ApplyTextStyle(TimelineItem& item, int index);

	/* Looks for subtitles, some of them move. */
	struct SubtitleStyleInfo
	{
		const wchar_t* name;
		void (*apply)(TimelineItem& item);
	};

	const std::vector<SubtitleStyleInfo>& GetSubtitleStyles();

	/* Takes the font, colors, decoration and animations of another text, but neither its words nor its place. */
	void CopyTextLook(const TimelineItem& source, TimelineItem& target);

	int GetStickerCount();
	const wchar_t* GetStickerName(int index);
	Color GetStickerColor(int index);

	/* Paints the sticker into a square. */
	void PaintSticker(Gdiplus::Graphics& graphics, int index, const Gdiplus::RectF& bounds, Color color, float opacity);

	/* The part of the canvas the item covers, before its rotation. */
	Rect GetTimelineItemBounds(const TimelineItem& item, const Rect& canvas);

	/* The time counts from the start of the item, a negative one leaves its animations out. */
	void PaintTimelineItem(Gdiplus::Graphics& graphics, const TimelineItem& item, const Rect& canvas, double localSeconds = -1.0);

	/* The texts and stickers of the items cut into pieces of time in which nothing changes, for the export. */
	std::vector<MediaExportOverlay> CreateExportOverlays(const std::vector<TimelineItem>& items, double totalSeconds);


	/* SubRip files, the usual format of subtitles. */
	std::vector<TimelineItem> ParseSubtitles(const std::wstring& text);
	std::wstring FormatSubtitles(const std::vector<TimelineItem>& items);
}
