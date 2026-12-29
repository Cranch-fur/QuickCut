#pragma once
#include <string>
#include <utility>
#include <vector>

#include "Core/Graphics.h"






/*
	Everything a text on the timeline can look like: font, spacing, outline, background, glow, shadow, curve, bubble, effect and animations.
	The values are plain numbers in the units of the panel, TextRenderer turns them into pixels.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class LetterCase
	{
		AsTyped,
		Upper,
		Lower,
		Title,
		Count,
	};




	/* The last three write from top to bottom. */
	enum class TextAlignment
	{
		Left,
		Center,
		Right,
		VerticalTop,
		VerticalCenter,
		VerticalBottom,
		Count,
	};




	enum class TextAnimationKind
	{
		In,
		Out,
		Loop,
	};




	/* What happens to the words of a text while they're spoken. */
	enum class SpokenStyle
	{
		None,
		Current,   // The word that's just said has another color.
		UntilNow,  // Everything that was said has it, as in karaoke.
		Appearing, // A word is only there from the moment it's said.
		Count,
	};




	struct TextSettings
	{
		std::wstring font;                 // Empty = the font of the system.
		bool isBold = false;
		bool isItalic = false;
		bool isUnderlined = false;
		LetterCase letterCase = LetterCase::AsTyped;
		TextAlignment alignment = TextAlignment::Center;
		float letterSpacing = 0.0f;        // Percent of the height of the text.
		float lineSpacing = 0.0f;
		int preset = 0;                    // The tile that's marked, 0 = none.

		float scaleX = 100.0f;
		float scaleY = 100.0f;
		bool isScaleUniform = true;
		bool isBlended = true;             // Without it the opacity is ignored.

		bool hasStroke = false;
		Color strokeColor = Color::FromArgb(255, 0, 0, 0);
		float strokeWidth = 40.0f;

		bool hasBackground = false;
		int backgroundShape = 0;           // 0 = one box, 1 = every line has its own.
		Color backgroundColor = Color::FromArgb(255, 0, 0, 0);
		float backgroundOpacity = 100.0f;
		float backgroundRounding = 0.0f;
		float backgroundHeight = 14.0f;    // The room around the text.
		float backgroundWidth = 14.0f;
		float backgroundX = 50.0f;         // 50 = in the middle.
		float backgroundY = 50.0f;

		bool hasGlow = false;
		int glowShape = 1;                 // 0 = rays, 1 = soft.
		Color glowColor = Color::FromArgb(255, 255, 255, 255);
		float glowIntensity = 30.0f;
		float glowRange = 20.0f;
		float glowX = 0.0f;
		float glowY = 0.0f;

		bool hasShadow = false;
		Color shadowColor = Color::FromArgb(255, 0, 0, 0);
		float shadowOpacity = 90.0f;
		float shadowBlur = 15.0f;
		float shadowDistance = 5.0f;
		float shadowAngle = -45.0f;        // -45 = to the lower right.

		bool isCurved = false;
		float curve = 72.0f;               // Degrees of the circle the text covers.

		int bubble = 0;                    // 0 = none.
		Color bubbleColor = Color::FromArgb(255, 255, 255, 255);
		int effect = 0;

		SpokenStyle spokenStyle = SpokenStyle::None;
		Color spokenColor = Color::FromArgb(255, 255, 208, 40);

		int animations[3] = { 0, 0, 0 };   // With a TextAnimationKind, 0 = none.
		float animationSeconds[3] = { 0.8f, 0.8f, 1.2f };

		bool HasAnimation() const;
	};




	/* The styles below the settings, "Aa" on a tile. */
	struct TextPreset
	{
		unsigned int color;
		unsigned int stroke;     // 0 = none, the same for the others.
		unsigned int background;
		unsigned int shadow;
		bool isShadowHard;
		unsigned int glow;
		unsigned int tile;       // The color of the tile itself.
	};

	const std::vector<TextPreset>& GetTextPresets();
	Color ToColor(unsigned int argb);

	/* Changes the colors of a text and everything that belongs to a preset, but neither its font nor its place. */
	void ApplyTextPreset(int index, TextSettings& settings, Color& color);




	/* How the letters are filled by an effect, instead of the color and the outline of the text. */
	struct TextEffectInfo
	{
		const wchar_t* name;               // English, for Tr.
		std::vector<unsigned int> colors;  // From the top to the bottom, or along the angle. Empty = only the outline.
		float angle;                       // 90 = downwards.
		unsigned int outline;
		float outlineWidth;                // A part of the height of the text.
		unsigned int outerOutline;
		float outerWidth;
		unsigned int depthColor;           // Of the letters' sides.
		float depth;
		unsigned int glow;
		int pattern;                       // 1 = stripes, 2 = colors beside each other (glitch), 3 = two hard halves, 4 = light from above.
	};

	const std::vector<TextEffectInfo>& GetTextEffects();


	struct TextBubbleInfo
	{
		const wchar_t* name;
		unsigned int color;
		unsigned int textColor;
		float width;                       // The room for the bubble beside the text, in heights of the text.
		float height;
	};

	const std::vector<TextBubbleInfo>& GetTextBubbles();




	enum class TextUnit
	{
		Whole,
		Line,
		Word,
		Letter,
	};




	struct TextAnimationInfo
	{
		const wchar_t* name;
		TextUnit unit;
	};

	/* In and out share their animations, the way out goes on in the direction of the way in. */
	const std::vector<TextAnimationInfo>& GetTextAnimations(TextAnimationKind kind);




	/* What an animation does with one unit of the text at a moment. Distances are heights of the text. */
	struct TextUnitState
	{
		float x = 0.0f;
		float y = 0.0f;
		float scaleX = 1.0f;
		float scaleY = 1.0f;
		float rotation = 0.0f;
		float opacity = 1.0f;
		float blur = 0.0f;        // Only of the whole text.
		float glow = 0.0f;
		float white = 0.0f;       // How much of the color is white.
		float hue = 0.0f;         // Degrees, together with isColored.
		float shift = 0.0f;       // Red and blue beside the letters.
		bool isColored = false;
		bool isCursor = false;    // A line is shown behind this letter.
		bool isSpoken = false;    // It has the color for spoken words.
		int swap = 0;             // Not 0 = another letter is shown.
	};

	/* The part goes from 0 to 1, of a loop for one round. For the way out it goes from 1 to 0. */
	TextUnitState GetTextUnitState(TextAnimationKind kind, int animation, float part, int unit, int unitCount);
}
