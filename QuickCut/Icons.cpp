#include "Icons.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <memory>






namespace QuickCut
{
	/* The lines and the filled areas of an icon, written like the paths of an SVG file. */
	struct GlyphShape
	{
		const wchar_t* lines;
		const wchar_t* areas;
	};

	/* In the order of EditorGlyph, without the first one. */
	static const GlyphShape glyphShapes[(int)EditorGlyph::Count - 1] =
	{
		{ L"", L"M5 10.4a1.6 1.6 0 1 0 0.001 0zM12 10.4a1.6 1.6 0 1 0 0.001 0zM19 10.4a1.6 1.6 0 1 0 0.001 0z" }, // More
		{ L"M8 5.6V18.4L18.5 12z", L"M8 5.6V18.4L18.5 12z" }, // Play
		{ L"", L"M7 5h2.6a.9 .9 0 0 1 .9 .9v12.2a.9 .9 0 0 1 -.9 .9H7a.9 .9 0 0 1 -.9 -.9V5.9A.9 .9 0 0 1 7 5zM14.4 5H17a.9 .9 0 0 1 .9 .9v12.2a.9 .9 0 0 1 -.9 .9h-2.6a.9 .9 0 0 1 -.9 -.9V5.9a.9 .9 0 0 1 .9 -.9z" }, // Pause
		{ L"", L"M7 5.5H17A1.5 1.5 0 0 1 18.5 7V17A1.5 1.5 0 0 1 17 18.5H7A1.5 1.5 0 0 1 5.5 17V7A1.5 1.5 0 0 1 7 5.5z" }, // Stop
		{ L"M12 15V4M7.8 8.2L12 4L16.2 8.2M4.5 13.5V17.5A2 2 0 0 0 6.5 19.5H17.5A2 2 0 0 0 19.5 17.5V13.5", L"" }, // Export
		{ L"M12 4V15M7.8 10.8L12 15L16.2 10.8M4.5 13.5V17.5A2 2 0 0 0 6.5 19.5H17.5A2 2 0 0 0 19.5 17.5V13.5", L"" }, // Import
		{ L"M5.5 4.5H18.5A2 2 0 0 1 20.5 6.5V17.5A2 2 0 0 1 18.5 19.5H5.5A2 2 0 0 1 3.5 17.5V6.5A2 2 0 0 1 5.5 4.5zM3.5 14H20.5M10 4.5V14", L"" }, // Layout
		{ L"M9 4.5H6.5A2 2 0 0 0 4.5 6.5V9M15 4.5H17.5A2 2 0 0 1 19.5 6.5V9M9 19.5H6.5A2 2 0 0 1 4.5 17.5V15M15 19.5H17.5A2 2 0 0 0 19.5 17.5V15", L"" }, // Fullscreen
		{ L"M8 3.5H5.5A2 2 0 0 0 3.5 5.5V8M16 3.5H18.5A2 2 0 0 1 20.5 5.5V8M8 20.5H5.5A2 2 0 0 1 3.5 18.5V16M16 20.5H18.5A2 2 0 0 0 20.5 18.5V16M11.3 7.7A3.6 3.6 0 1 0 11.301 7.7zM14 14L16.4 16.4", L"" }, // Fit
		{ L"M12 4A8 8 0 1 0 12.001 4z", L"M12 8.2A3.8 3.8 0 1 0 12.001 8.2z" }, // Record
		{ L"M5.5 4.5H9A1 1 0 0 1 10 5.5V9A1 1 0 0 1 9 10H5.5A1 1 0 0 1 4.5 9V5.5A1 1 0 0 1 5.5 4.5zM15 4.5H18.5A1 1 0 0 1 19.5 5.5V9A1 1 0 0 1 18.5 10H15A1 1 0 0 1 14 9V5.5A1 1 0 0 1 15 4.5zM5.5 14H9A1 1 0 0 1 10 15V18.5A1 1 0 0 1 9 19.5H5.5A1 1 0 0 1 4.5 18.5V15A1 1 0 0 1 5.5 14zM15 14H18.5A1 1 0 0 1 19.5 15V18.5A1 1 0 0 1 18.5 19.5H15A1 1 0 0 1 14 18.5V15A1 1 0 0 1 15 14z", L"" }, // Grid
		{ L"M5 5H19A1 1 0 0 1 20 6V9.2A1 1 0 0 1 19 10.2H5A1 1 0 0 1 4 9.2V6A1 1 0 0 1 5 5zM5 13.8H19A1 1 0 0 1 20 14.8V18A1 1 0 0 1 19 19H5A1 1 0 0 1 4 18V14.8A1 1 0 0 1 5 13.8z", L"" }, // List
		{ L"M4 6.5H13M4 12H11M4 17.5H9M17.5 5V18.5M14.3 15.5L17.5 18.7L20.7 15.5", L"" }, // Sort
		{ L"M4 5.5H20L14 12.5V18.8L10 16.8V12.5z", L"" }, // Filter
		{ L"M8.5 4.5L4.5 8.5L8.5 12.5M4.5 8.5H14.5A5.2 5.2 0 0 1 14.5 18.9H9", L"" }, // Undo
		{ L"M15.5 4.5L19.5 8.5L15.5 12.5M19.5 8.5H9.5A5.2 5.2 0 0 0 9.5 18.9H15", L"" }, // Redo
		{ L"M12 5V19M5 12H19", L"" }, // Add
		{ L"M6 6L18 18M18 6L6 18", L"" }, // Close
		{ L"M4.5 7H19.5M4.5 12H19.5M4.5 17H19.5", L"" }, // Menu
		{ L"M6 4L18.6 10.2L13 12.4L10.4 18.2z", L"" }, // Cursor
		{ L"M12 3.5V20.5M4 7H20V11H4zM7.5 14V17M16.5 14V17", L"" }, // SplitTool
		{ L"M4 5V19M20 5V19M7.5 12H16.5M10.3 9.2L7.5 12L10.3 14.8M13.7 9.2L16.5 12L13.7 14.8", L"" }, // SlipTool
		{ L"M9.2 6H14.8A1 1 0 0 1 15.8 7V17A1 1 0 0 1 14.8 18H9.2A1 1 0 0 1 8.2 17V7A1 1 0 0 1 9.2 6zM5.6 9L2.8 12L5.6 15M18.4 9L21.2 12L18.4 15", L"" }, // SlideTool
		{ L"M11 7.5L6.5 12L11 16.5M6.5 12H13M17 5V19", L"" }, // SelectLeft
		{ L"M13 7.5L17.5 12L13 16.5M17.5 12H11M7 5V19", L"" }, // SelectRight
		{ L"M8.5 5H6.5A1.5 1.5 0 0 0 5 6.5V17.5A1.5 1.5 0 0 0 6.5 19H8.5M15.5 5H17.5A1.5 1.5 0 0 1 19 6.5V17.5A1.5 1.5 0 0 1 17.5 19H15.5M12 3.5V20.5", L"" }, // Split
		{ L"M15.5 5H17.5A1.5 1.5 0 0 1 19 6.5V17.5A1.5 1.5 0 0 1 17.5 19H15.5M12 3.5V20.5M8.4 5H7.6M5 7.6V8.4M5 11.6V12.4M5 15.6V16.4M7.6 19H8.4", L"" }, // TrimLeft
		{ L"M8.5 5H6.5A1.5 1.5 0 0 0 5 6.5V17.5A1.5 1.5 0 0 0 6.5 19H8.5M12 3.5V20.5M15.6 5H16.4M19 7.6V8.4M19 11.6V12.4M19 15.6V16.4M15.6 19H16.4", L"" }, // TrimRight
		{ L"M4.5 6.8H19.5M9 6.8V5A1.2 1.2 0 0 1 10.2 3.8H13.8A1.2 1.2 0 0 1 15 5V6.8M6.3 6.8L7.1 18.6A1.7 1.7 0 0 0 8.8 20.2H15.2A1.7 1.7 0 0 0 16.9 18.6L17.7 6.8M10 10.8V16.2M14 10.8V16.2", L"" }, // Trash
		{ L"M10 8.5H18A1.8 1.8 0 0 1 19.8 10.3V18.2A1.8 1.8 0 0 1 18 20H10A1.8 1.8 0 0 1 8.2 18.2V10.3A1.8 1.8 0 0 1 10 8.5zM15.5 8.5V5.8A1.8 1.8 0 0 0 13.7 4H6A1.8 1.8 0 0 0 4.2 5.8V13.7A1.8 1.8 0 0 0 6 15.5H8.2", L"" }, // Copy
		{ L"M7.5 4.5H16.5A1.6 1.6 0 0 1 18.1 6.1V14L12 19.8L5.9 14V6.1A1.6 1.6 0 0 1 7.5 4.5z", L"" }, // Marker
		{ L"M7 3V15.4A1.6 1.6 0 0 0 8.6 17H21M3 7H15.4A1.6 1.6 0 0 1 17 8.6V21", L"" }, // Crop
		{ L"M10 7V20H3.5zM14 7V20H20.5zM8 4.6A6 6 0 0 1 16 4.6M16.4 2.2V4.9H13.7", L"" }, // Edit
		{ L"M9 6H15A1 1 0 0 1 16 7V17A1 1 0 0 1 15 18H9A1 1 0 0 1 8 17V7A1 1 0 0 1 9 6zM4.5 6V18M19.5 6V18", L"" }, // Freeze
		{ L"M5.2 8.2A8 8 0 1 1 4.2 13.4M4.6 4.2V8.6H9", L"M10.2 8.8V15.2L15.4 12z" }, // Reverse
		{ L"M10 5V19H3.5zM14 5V19H20.5z", L"" }, // Mirror
		{ L"M19.2 10A7.6 7.6 0 0 0 5.6 7.6M5.2 3.8V7.9H9.3M4.8 14A7.6 7.6 0 0 0 18.4 16.4M18.8 20.2V16.1H14.7", L"" }, // Rotate
		{ L"M5.5 5H18.5A2 2 0 0 1 20.5 7V17A2 2 0 0 1 18.5 19H5.5A2 2 0 0 1 3.5 17V7A2 2 0 0 1 5.5 5zM7 11.5H9.5M12.5 11.5H17M7 15H12M15 15H17", L"" }, // Captions
		{ L"M10 5H6A2 2 0 0 0 4 7V17A2 2 0 0 0 6 19H10zM14 5V19M17.3 5.6A2 2 0 0 1 20 7.4M20 10.8V13.2M20 16.6A2 2 0 0 1 17.3 18.4", L"" }, // Scenes
		{ L"M4.5 19.5L14.2 9.8M12.4 8L16 11.6M18 3.5V7.5M16 5.5H20M8 4.5V7.5M6.5 6H9.5M19 14.5V17.5M17.5 16H20.5", L"" }, // AutoAdjust
		{ L"M5.5 5H18.5A2 2 0 0 1 20.5 7V17A2 2 0 0 1 18.5 19H5.5A2 2 0 0 1 3.5 17V7A2 2 0 0 1 5.5 5zM7 9V15M10.6 9V15M7 12H10.6M13.6 9V15H14.8A2.4 2.4 0 0 0 17.2 12.6V11.4A2.4 2.4 0 0 0 14.8 9z", L"" }, // Enhance
		{ L"M13 5H5.5A2 2 0 0 0 3.5 7V17A2 2 0 0 0 5.5 19H18.5A2 2 0 0 0 20.5 17V13M16.5 4.5V9.5M19 3V11M21.5 5.5V8.5", L"M9.5 9V15L14.5 12z" }, // ExtractSound
		{ L"M4 10.5V13.5M7.2 7.5V16.5M10.4 4.5V19.5M13.6 8.5V15.5M16.8 11V18M20 12.5V15.5M18.5 3.5V7.5M16.5 5.5H20.5", L"" }, // EnhanceSound
		{ L"M12 3.5A3 3 0 0 1 15 6.5V11.5A3 3 0 0 1 9 11.5V6.5A3 3 0 0 1 12 3.5zM6 11.2A6 6 0 0 0 18 11.2M12 17.2V20.5M9 20.5H15", L"" }, // Mic
		{ L"M9 9V11.5A3 3 0 0 0 14 13.7M15 10.5V6.5A3 3 0 0 0 9.4 5M6 11.2A6 6 0 0 0 15.8 15.8M17.6 13.2A6 6 0 0 0 18 11.2M12 17.2V20.5M9 20.5H15M4.5 3.5L19.5 19.5", L"" }, // MicOff
		{ L"M5 6.5H13.5A1.8 1.8 0 0 1 15.3 8.3V15.7A1.8 1.8 0 0 1 13.5 17.5H5A1.8 1.8 0 0 1 3.2 15.7V8.3A1.8 1.8 0 0 1 5 6.5zM15.3 10.8L20.8 7.6V16.4L15.3 13.2", L"" }, // Camera
		{ L"M9.5 6.5H13.5A1.8 1.8 0 0 1 15.3 8.3V12.2M15.3 10.8L20.8 7.6V16.4L17.8 14.6M14.6 17.1A1.8 1.8 0 0 1 13.5 17.5H5A1.8 1.8 0 0 1 3.2 15.7V8.3A1.8 1.8 0 0 1 5 6.5H5.6M3.8 4.2L18.8 19.8", L"" }, // CameraOff
		{ L"M9 7.5H5.5A1.5 1.5 0 0 0 4 9V15A1.5 1.5 0 0 0 5.5 16.5H9M15 7.5H18.5A1.5 1.5 0 0 1 20 9V15A1.5 1.5 0 0 1 18.5 16.5H15M7 12H17M9.5 9.8L7.2 12L9.5 14.2M14.5 9.8L16.8 12L14.5 14.2", L"" }, // Magnet
		{ L"M9.4 8H6A1.5 1.5 0 0 0 4.5 9.5V14.5A1.5 1.5 0 0 0 6 16H9.4M14.6 8H18A1.5 1.5 0 0 1 19.5 9.5V14.5A1.5 1.5 0 0 1 18 16H14.6M12 7.5V16.5M12 2.8V4.4M12 19.6V21.2M8 3.6L8.7 4.9M16 3.6L15.3 4.9M8 20.4L8.7 19.1M16 20.4L15.3 19.1", L"" }, // Snap
		{ L"M10 7.5H7.5A4.5 4.5 0 0 0 7.5 16.5H10M14 7.5H16.5A4.5 4.5 0 0 1 16.5 16.5H14M8.5 12H15.5", L"" }, // Link
		{ L"M9 6.5H5A1.3 1.3 0 0 0 3.7 7.8V16.2A1.3 1.3 0 0 0 5 17.5H9M12 3.5V20.5M15 6.5H19A1.3 1.3 0 0 1 20.3 7.8V9.5", L"M14.6 11.6L21.4 14.6L18.4 15.8L17 18.9z" }, // PreviewAxis
		{ L"M10.5 4.5A6 6 0 1 0 10.501 4.5zM15 15L19.8 19.8M8 10.5H13", L"" }, // ZoomOut
		{ L"M10.5 4.5A6 6 0 1 0 10.501 4.5zM15 15L19.8 19.8M8 10.5H13M10.5 8V13", L"" }, // ZoomIn
		{ L"M10.5 4.5A6 6 0 1 0 10.501 4.5zM15 15L19.8 19.8", L"" }, // Search
		{ L"M7.5 15.5H5.5A1.5 1.5 0 0 1 4 14V6.5A1.5 1.5 0 0 1 5.5 5H18.5A1.5 1.5 0 0 1 20 6.5V9M8 5V8M12 5V8.8M16 5V8M14.6 11.2A3.2 3.2 0 1 0 14.601 11.2zM17 16.8L19.8 19.6", L"" }, // FitWidth
		{ L"M2.8 12C5 8 8.3 5.8 12 5.8C15.7 5.8 19 8 21.2 12C19 16 15.7 18.2 12 18.2C8.3 18.2 5 16 2.8 12zM12 9A3 3 0 1 0 12.001 9z", L"" }, // Eye
		{ L"M9.6 6.2A9 9 0 0 1 12 5.8C15.7 5.8 19 8 21.2 12A14 14 0 0 1 18.6 15.3M14.8 17.7A9 9 0 0 1 12 18.2C8.3 18.2 5 16 2.8 12A14 14 0 0 1 6.6 7.7M9.9 9.9A3 3 0 0 0 14.1 14.1M4 4L20 20", L"" }, // EyeOff
		{ L"M7 10.5H17A1.6 1.6 0 0 1 18.6 12.1V18.4A1.6 1.6 0 0 1 17 20H7A1.6 1.6 0 0 1 5.4 18.4V12.1A1.6 1.6 0 0 1 7 10.5zM8.2 10.5V7.6A3.8 3.8 0 0 1 15.8 7.6V10.5M12 14V16.4", L"" }, // Lock
		{ L"M7 10.5H17A1.6 1.6 0 0 1 18.6 12.1V18.4A1.6 1.6 0 0 1 17 20H7A1.6 1.6 0 0 1 5.4 18.4V12.1A1.6 1.6 0 0 1 7 10.5zM8.2 10.5V7.2A3.8 3.8 0 0 1 15.4 5.8M12 14V16.4", L"" }, // Unlock
		{ L"M4 9.6V14.4H7.2L12 18.6V5.4L7.2 9.6zM15.2 9A4.2 4.2 0 0 1 15.2 15M17.8 6.4A7.9 7.9 0 0 1 17.8 17.6", L"" }, // Volume
		{ L"M4 9.6V14.4H7.2L12 18.6V5.4L7.2 9.6zM15.8 9.6L20.6 14.4M20.6 9.6L15.8 14.4", L"" }, // VolumeMute
		{ L"M8.5 3H15.5A2 2 0 0 1 17.5 5V19A2 2 0 0 1 15.5 21H8.5A2 2 0 0 1 6.5 19V5A2 2 0 0 1 8.5 3zM10.8 18.2H13.2", L"M10.4 8.2V13.4L14.6 10.8z" }, // Platform
		{ L"M5 6H19A2 2 0 0 1 21 8V16A2 2 0 0 1 19 18H5A2 2 0 0 1 3 16V8A2 2 0 0 1 5 6zM6.8 10H7M10.2 10H10.4M13.6 10H13.8M17 10H17.2M8 14H16", L"" }, // Keyboard
		{ L"M12 3.8A8.2 8.2 0 1 0 12.001 3.8zM8.3 12.2L10.9 14.8L15.8 9.6", L"" }, // Saved
		{ L"M9 4H15M10 4V9.5L7 13H17L14 9.5V4M12 13V20", L"" }, // Pin
		{ L"M5.5 5H18.5A2 2 0 0 1 20.5 7V17A2 2 0 0 1 18.5 19H5.5A2 2 0 0 1 3.5 17V7A2 2 0 0 1 5.5 5zM10 8.8V15.2L15.4 12z", L"" }, // Media
		{ L"M9 17.5V6L18.5 4V15.5M6.5 15A2.5 2.5 0 1 0 6.501 15zM16 13A2.5 2.5 0 1 0 16.001 13z", L"" }, // Sound
		{ L"M5 7.5V5H19V7.5M12 5V19M9.2 19H14.8", L"" }, // Text
		{ L"M13.5 20H8A4 4 0 0 1 4 16V8A4 4 0 0 1 8 4H16A4 4 0 0 1 20 8V13.5zM13.5 20V16.5A3 3 0 0 1 16.5 13.5H20M8.6 9.4V9.8M14 9.4V9.8M8.2 13.2A4 4 0 0 0 11.4 14.8", L"" }, // Sticker
		{ L"M12 3.6L14.5 9L20.4 9.7L16 13.7L17.2 19.5L12 16.6L6.8 19.5L8 13.7L3.6 9.7L9.5 9z", L"" }, // Effects
		{ L"M4 6V18L12 12zM20 6V18L12 12z", L"" }, // Transition
		{ L"M5.5 5H18.5A2 2 0 0 1 20.5 7V17A2 2 0 0 1 18.5 19H5.5A2 2 0 0 1 3.5 17V7A2 2 0 0 1 5.5 5zM7 15H10.5M13.5 15H17M7 11.5H17", L"" }, // Subtitles
		{ L"M12 4A4.9 4.9 0 1 0 12.001 4zM8.4 10.2A4.9 4.9 0 1 0 8.401 10.2zM15.6 10.2A4.9 4.9 0 1 0 15.601 10.2z", L"" }, // Filters
		{ L"M4 7H9M14 7H20M4 17H12M17 17H20M11.5 4.5A2.5 2.5 0 1 0 11.501 4.5zM14.5 14.5A2.5 2.5 0 1 0 14.501 14.5z", L"" }, // Adjust
		{ L"M4 7A1.8 1.8 0 0 1 5.8 5.2H9.4L11.4 7.6H18.2A1.8 1.8 0 0 1 20 9.4V17A1.8 1.8 0 0 1 18.2 18.8H5.8A1.8 1.8 0 0 1 4 17z", L"" }, // Folder
		{ L"M4.5 19.5L5.5 15.3L15.8 5A1.8 1.8 0 0 1 18.4 5L19 5.6A1.8 1.8 0 0 1 19 8.2L8.7 18.5zM13.8 7L17 10.2", L"" }, // Pencil
		{ L"M5 4.5H19A2 2 0 0 1 21 6.5V14.5A2 2 0 0 1 19 16.5H5A2 2 0 0 1 3 14.5V6.5A2 2 0 0 1 5 4.5zM12 16.5V20M8.5 20H15.5", L"M12 8A2.6 2.6 0 1 0 12.001 8z" }, // Screen
		{ L"M12 3.8A8.2 8.2 0 1 0 12.001 3.8zM12 11V16M12 7.8V8", L"" }, // Info
		{ L"M4 7H20M4 17H20", L"M9 4.4A2.6 2.6 0 1 0 9.001 4.4zM15 14.4A2.6 2.6 0 1 0 15.001 14.4z" }, // Settings
		{ L"M12 3.8A8.2 8.2 0 1 0 12.001 3.8zM3.8 12H20.2M12 3.8C14.4 6 15.6 9 15.6 12C15.6 15 14.4 18 12 20.2C9.6 18 8.4 15 8.4 12C8.4 9 9.6 6 12 3.8z", L"" }, // Globe
		{ L"M5.5 5H18.5A2 2 0 0 1 20.5 7V17A2 2 0 0 1 18.5 19H5.5A2 2 0 0 1 3.5 17V7A2 2 0 0 1 5.5 5zM3.8 16.5L8.6 11.8L12.6 15.6L15 13.4L20.2 18M15.4 8.4A1.2 1.2 0 1 0 15.401 8.4z", L"" }, // Picture
		{ L"M5.6 8.4A7.6 7.6 0 1 1 4.6 13.4M5 4.4V8.8H9.4", L"" }, // Reset
		{ L"M4.5 19.5L5.2 16.4L12.2 9.4L14.6 11.8L7.6 18.8zM11 8.2L15.8 13M13.4 10.6L17.2 6.8", L"M15 7.4L17.2 5.2A1.7 1.7 0 0 1 19.6 7.6L17.4 9.8z" }, // Pipette
		{ L"M5.5 5H18.5A2 2 0 0 1 20.5 7V17A2 2 0 0 1 18.5 19H5.5A2 2 0 0 1 3.5 17V7A2 2 0 0 1 5.5 5z", L"M10 9V15L15 12z" }, // VideoTrack
		{ L"M4 5H20V19H4zM8 5V19M16 5V19M4 9.7H8M4 14.3H8M16 9.7H20M16 14.3H20M8 12H16", L"" }, // Film
		{ L"M7 18.5A8.5 8.5 0 1 1 17 18.5M12 13.5L16 8.5", L"" }, // Speed
		{ L"M5 5.5H19A1.5 1.5 0 0 1 20.5 7V17A1.5 1.5 0 0 1 19 18.5H5A1.5 1.5 0 0 1 3.5 17V7A1.5 1.5 0 0 1 5 5.5zM4.2 14.2H19.8M6.2 17.6L9.2 15.1M9.8 17.6L12.8 15.1M13.4 17.6L16.4 15.1M17 17.6L19.3 15.6", L"" }, // EmptyAreas
	};




	/* Reads the commands M, L, H, V, A, C and Z. Small letters count from the last point. */
	class GlyphPathReader
	{
	private:
		const wchar_t* text;
		Gdiplus::GraphicsPath& path;
		float x = 0.0f;
		float y = 0.0f;
		float startX = 0.0f;
		float startY = 0.0f;


		bool HasNumber()
		{
			while (*text == L' ' || *text == L',')
				text++;
			return *text == L'-' || *text == L'.' || std::iswdigit(*text) != 0;
		}

		float ReadNumber()
		{
			while (*text == L' ' || *text == L',')
				text++;
			wchar_t* end = nullptr;
			float value = std::wcstof(text, &end);
			text = end > text ? end : text + 1;
			return value;
		}

		void LineTo(float toX, float toY)
		{
			path.AddLine(x, y, toX, toY);
			x = toX;
			y = toY;
		}

		/* An arc of an ellipse as SVG describes it, turned into the angles GDI+ wants. */
		void ArcTo(float radiusX, float radiusY, bool isLarge, bool isClockwise, float toX, float toY)
		{
			double halfX = (x - toX) * 0.5;
			double halfY = (y - toY) * 0.5;
			double wide = radiusX;
			double high = radiusY;
			double size = halfX * halfX / (wide * wide) + halfY * halfY / (high * high);
			if (size > 1.0)
			{
				wide *= std::sqrt(size);
				high *= std::sqrt(size);
			}
			double rest = wide * wide * high * high - wide * wide * halfY * halfY - high * high * halfX * halfX;
			double factor = std::sqrt(std::max(0.0, rest / std::max(1e-12, wide * wide * halfY * halfY + high * high * halfX * halfX))) * (isLarge == isClockwise ? -1.0 : 1.0);
			double middleX = factor * wide * halfY / high;
			double middleY = -factor * high * halfX / wide;
			double centerX = middleX + (x + toX) * 0.5;
			double centerY = middleY + (y + toY) * 0.5;
			double from = std::atan2((halfY - middleY) / high, (halfX - middleX) / wide);
			double to = std::atan2((-halfY - middleY) / high, (-halfX - middleX) / wide);
			double sweep = to - from;
			const double circle = 6.283185307179586;
			if (isClockwise && sweep < 0.0)
				sweep += circle;
			if (isClockwise == false && sweep > 0.0)
				sweep -= circle;

			/* Two points at nearly the same place with a large arc are a whole circle. */
			path.AddArc((Gdiplus::REAL)(centerX - wide), (Gdiplus::REAL)(centerY - high), (Gdiplus::REAL)(wide * 2.0), (Gdiplus::REAL)(high * 2.0), (Gdiplus::REAL)(from * 360.0 / circle), (Gdiplus::REAL)(sweep * 360.0 / circle));
			x = toX;
			y = toY;
		}


	public:
		GlyphPathReader(const wchar_t* text, Gdiplus::GraphicsPath& path) : text(text), path(path)
		{
		}

		void Read()
		{
			wchar_t command = 0;
			while (*text != 0)
			{
				if (HasNumber() == false)
				{
					if (*text == 0)
						break;
					command = *text++;
					if (command == L'z' || command == L'Z')
					{
						path.CloseFigure();
						x = startX;
						y = startY;
						continue;
					}
				}

				bool isRelative = std::iswlower(command) != 0;
				float baseX = isRelative ? x : 0.0f;
				float baseY = isRelative ? y : 0.0f;
				switch (std::towupper(command))
				{
					case L'M':
						x = baseX + ReadNumber();
						y = baseY + ReadNumber();
						startX = x;
						startY = y;
						path.StartFigure();
						command = isRelative ? L'l' : L'L';
						break;

					case L'L':
					{
						float toX = baseX + ReadNumber();
						LineTo(toX, baseY + ReadNumber());
						break;
					}

					case L'H': LineTo(baseX + ReadNumber(), y); break;
					case L'V': LineTo(x, baseY + ReadNumber()); break;

					case L'A':
					{
						float radiusX = ReadNumber();
						float radiusY = ReadNumber();
						ReadNumber(); // None of the icons has a turned ellipse.
						bool isLarge = ReadNumber() > 0.5f;
						bool isClockwise = ReadNumber() > 0.5f;
						float toX = baseX + ReadNumber();
						ArcTo(radiusX, radiusY, isLarge, isClockwise, toX, baseY + ReadNumber());
						break;
					}

					case L'C':
					{
						float points[6] = {};
						for (int i = 0; i < 6; i++)
							points[i] = (i % 2 == 0 ? baseX : baseY) + ReadNumber();
						path.AddBezier(x, y, points[0], points[1], points[2], points[3], points[4], points[5]);
						x = points[4];
						y = points[5];
						break;
					}

					default:
						return;
				}
			}
		}
	};
}




void QuickCut::PaintEditorGlyph(Graphics& graphics, EditorGlyph glyph, Point center, float size, Color color, float stroke)
{
	if (glyph == EditorGlyph::None || color.A() == 0)
		return;

	const GlyphShape& shape = glyphShapes[(int)glyph - 1];
	Gdiplus::Graphics& native = *graphics.Native();
	Gdiplus::GraphicsState saved = native.Save();
	native.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	native.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
	native.TranslateTransform(center.x - size * 0.5f, center.y - size * 0.5f);
	if (graphics.IsMirrored())
	{
		/* An icon isn't text: play points to the right in every language. */
		native.TranslateTransform(size, 0.0f);
		native.ScaleTransform(-1.0f, 1.0f);
	}
	native.ScaleTransform(size / 24.0f, size / 24.0f);
	Gdiplus::Color paint((BYTE)color.A(), (BYTE)color.R(), (BYTE)color.G(), (BYTE)color.B());
	if (shape.areas[0] != 0)
	{
		Gdiplus::GraphicsPath path(Gdiplus::FillModeWinding);
		GlyphPathReader(shape.areas, path).Read();
		Gdiplus::SolidBrush brush(paint);
		native.FillPath(&brush, &path);
	}
	if (shape.lines[0] != 0)
	{
		/* Large icons don't get thicker as fast as they grow. */
		Gdiplus::GraphicsPath path;
		GlyphPathReader(shape.lines, path).Read();
		float width = stroke * std::sqrt(std::max(1.0f, size / 16.0f)) * 24.0f / std::max(1.0f, size);
		Gdiplus::Pen pen(paint, width);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		pen.SetLineJoin(Gdiplus::LineJoinRound);
		native.DrawPath(&pen, &path);
	}
	native.Restore(saved);
}
