#pragma once
#include "Core/Graphics.h"






/*
	All icons of the editor. They're drawn on a grid of 24 by 24 with round lines of the same width, so they belong together and are sharp in every size.
*/
namespace QuickCut
{
	using namespace LightWinUI3;

	enum class EditorGlyph
	{
		None,
		More,
		Play,
		Pause,
		Stop,
		Export,
		Import,
		Layout,
		Fullscreen,
		Fit,
		Record,
		Grid,
		List,
		Sort,
		Filter,
		Undo,
		Redo,
		Add,
		Close,
		Menu,
		Cursor,
		SplitTool,
		SlipTool,
		SlideTool,
		SelectLeft,
		SelectRight,
		Split,
		TrimLeft,
		TrimRight,
		Trash,
		Copy,
		Marker,
		Crop,
		Edit,
		Freeze,
		Reverse,
		Mirror,
		Rotate,
		Captions,
		Scenes,
		AutoAdjust,
		Enhance,
		ExtractSound,
		EnhanceSound,
		Mic,
		MicOff,
		Camera,
		CameraOff,
		Magnet,
		Snap,
		Link,
		PreviewAxis,
		ZoomOut,
		ZoomIn,
		Search,
		FitWidth,
		Eye,
		EyeOff,
		Lock,
		Unlock,
		Volume,
		VolumeMute,
		Platform,
		Keyboard,
		Saved,
		Pin,
		Media,
		Sound,
		Text,
		Sticker,
		Effects,
		Transition,
		Subtitles,
		Filters,
		Adjust,
		Folder,
		Pencil,
		Screen,
		Info,
		Settings,
		Globe,
		Picture,
		Reset,
		Pipette,
		VideoTrack,
		Film,
		Speed,
		EmptyAreas,
		Count,
	};

	/* Inside of a square of this size around the center. The width of the lines is meant for a size of 16. */
	void PaintEditorGlyph(Graphics& graphics, EditorGlyph glyph, Point center, float size, Color color, float stroke = 1.3f);
}
