#pragma once
#include <memory>
#include <vector>

#include "Core/Graphics.h"






/*
	Draws the clips on the graphics card (Direct3D 11). It does the same as the slowest parts of ClipRenderer, which stays in charge:
	it's asked for every picture and does the work itself when the card can't. The export can use it too, with a device of its own.
	Before the card is used for the first time its picture and its speed are compared with those of the processor.
*/
namespace QuickCut
{
	/* What to do with one picture. Sizes and distances are pixels of the source, colors go from 0 to 255 unless it's said otherwise. */
	struct CardTask
	{
		const BYTE* source = nullptr;
		int sourceWidth = 0;
		int sourceHeight = 0;
		bool isMirrored = false;

		bool isKeyed = false;
		float key[8] = {};       // Cb, Cr and brightness of the color, inner and outer distance, shadow, strongest channel (0 = red), 1 when it's colorful.

		const float* grid = nullptr; // Null when the colors stay as they are.
		int gridSize = 0;
		int softRadius = 0;      // Less sharpness.
		int clarityRadius = 0;
		float clarity = 0.0f;
		int sharpRadius = 0;
		float sharpness = 0.0f;
		float vignette = 0.0f;
		float grain = 0.0f;
		int grainSize = 1;
		unsigned int seed = 0;
		float lookVignette = 0.0f; // Angle of the vignette of a look, drawn as cos^4 like FFmpeg does it.
		float lookGrain = 0.0f;    // Strength of the grain of a look, 0 to 1.
		const BYTE* colorMask = nullptr;

		const BYTE* mask = nullptr;
		int crop[4] = {};        // Left, top, right, bottom.

		float centerX = 0.0f;    // On the canvas, in its pixels.
		float centerY = 0.0f;
		float width = 0.0f;
		float height = 0.0f;
		float rotation = 0.0f;
		float opacity = 1.0f;
		int blendMode = 0;       // As in BlendMode.
		bool coversCanvas = false; // The opaque picture fills the whole canvas at full opacity, so the canvas below isn't needed.
	};




	class GraphicsCard
	{
	private:
		struct Device;

		std::unique_ptr<Device> device;


	public:
		GraphicsCard();
		~GraphicsCard();
		GraphicsCard(const GraphicsCard&) = delete;
		GraphicsCard& operator=(const GraphicsCard&) = delete;

		/* Finds the card and compiles what it needs, which takes a moment. */
		bool Open();

		/* Paints onto the canvas. False when something went wrong, the canvas is as before then. */
		bool Paint(const CardTask& task, int canvasWidth, int canvasHeight, std::vector<BYTE>& canvas);


		/* The one of the program. Null while it's still tested, when it's turned off or not good enough. */
		static GraphicsCard* Get();
		static int GetUse();                // 0 = never, 1 = for the player and the export, 2 = only for the player.
		static void SetUse(int use);
		static void SetDisabledForRun(bool disabled); // --no-gpu: the processor draws everything until the program ends; the saved setting stays.
		static void Prepare();              // Tests the card in the background when it's wanted.
		static void GiveUp();               // After an error, for the rest of the time the program runs.
		static std::shared_ptr<GraphicsCard> GetForExport(); // Null when the processor has to do it. Waits for the test.
		static bool IsReadyForExport(); // Whether GetForExport would return a card, without taking it.
		static std::wstring GetState();     // For the settings, in the language of the program.
	};
}
