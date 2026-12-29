#include "AgentProtocol.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "Updates.h"






static const char* const modernVersion = "2026-07-28";
static const std::array<const char*, 4> greetingVersions = { "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05" };

static const char* const instructions =
	"QuickCut is a video editor. The user sees every change at once and can undo it. "
	"Start with get_project. All times are seconds on the timeline, and they change when something before them is cut or moved, so read them again afterwards. "
	"Look at the pictures with view_frames before you decide about them. "
	"find_moments, create_subtitles, translate_subtitles and export_video return a task: ask for it with get_task until it is done.";

const std::vector<QuickCut::AgentTool>& QuickCut::GetAgentTools()
{
	static const std::vector<AgentTool> tools =
	{
		{
			"get_project", "Read the project",
			"Returns the open project as JSON: its media files, everything on the timeline with ids, times in seconds and settings, markers, and running tasks. Call it first, and again after the user may have changed something. Clips are on the main track, one after another; items are texts, subtitles, stickers, sounds, videos, pictures and adjustments on other layers. A higher layer lies in front.",
			R"json({"type":"object","additionalProperties":false})json",
			true,
		},
		{
			"list_projects", "List the projects",
			"Returns the names, paths and dates of the saved projects, the newest first.",
			R"json({"type":"object","additionalProperties":false})json",
			true,
		},
		{
			"create_project", "Create a project",
			"Creates an empty project and opens it. The project that is open now is saved and closed.",
			R"json({"type":"object","properties":{"name":{"type":"string"},"aspect":{"type":"string","enum":["original","custom","16:9","4:3","2.35:1","2:1","1.85:1","9:16","3:4","phone","1:1"],"description":"Shape of the video. original = like the first clip, custom = 16:10, phone = 9:19.5."}},"additionalProperties":false})json",
			false,
		},
		{
			"open_project", "Open a project",
			"Opens a saved project by its name or its path. The project that is open now is saved and closed.",
			R"json({"type":"object","properties":{"project":{"type":"string"}},"required":["project"],"additionalProperties":false})json",
			false,
		},
		{
			"save_project", "Save the project",
			"Writes the project to its file. QuickCut usually does this by itself.",
			R"json({"type":"object","additionalProperties":false})json",
			false,
		},
		{
			"import_media", "Import files",
			"Adds video, picture and sound files of this computer to the media list. They are not on the timeline yet, use add_clip for that.",
			R"json({"type":"object","properties":{"paths":{"type":"array","items":{"type":"string"},"minItems":1,"maxItems":100,"description":"Full paths."}},"required":["paths"],"additionalProperties":false})json",
			false,
		},
		{
			"add_clip", "Put a file on the timeline",
			"Puts a file of the media list on the timeline. While the magnet of the main track is on (see magnet in get_project), clips there follow each other without gaps, so start only decides between which clips it is inserted; without start it goes to the end. Sounds always get a sound track.",
			R"json({"type":"object","properties":{"media":{"type":"string","description":"Name or path from the media list."},"track":{"type":"string","enum":["main","overlay"],"description":"overlay = a layer above the main track, for picture in picture. Default: main."},"start":{"type":"number","minimum":0,"description":"Seconds on the timeline."},"source_start":{"type":"number","minimum":0,"description":"Second of the file to begin with."},"duration":{"type":"number","exclusiveMinimum":0,"description":"Seconds to use. Default: the rest of the file."}},"required":["media"],"additionalProperties":false})json",
			false,
		},
		{
			"add_text", "Add a text",
			"Adds a title or a subtitle. Positions are percent of the picture from its middle.",
			R"json({"type":"object","properties":{"kind":{"type":"string","enum":["text","subtitle"],"description":"Default: text."},"start":{"type":"number","minimum":0},"duration":{"type":"number","exclusiveMinimum":0,"description":"Default: 3 seconds."},"text":{"type":"string"},"style":{"type":"string","description":"A text style of list_presets."},"font":{"type":"string"},"size":{"type":"number","minimum":1,"maximum":60,"description":"Height of a line of text or of a sticker, percent of the picture height."},"color":{"type":"string","description":"#RRGGBB"},"bold":{"type":"boolean"},"italic":{"type":"boolean"},"x":{"type":"number","description":"Percent of the picture width from the middle, positive = right."},"y":{"type":"number","description":"Percent of the picture height from the middle, positive = down."},"rotation":{"type":"number"},"opacity":{"type":"number","minimum":0,"maximum":100},"animation_in":{"type":"string"},"animation_in_seconds":{"type":"number","minimum":0.1},"animation_out":{"type":"string"},"animation_out_seconds":{"type":"number","minimum":0.1},"animation_loop":{"type":"string","description":"Animations are in list_presets, None removes one."},"keyframes":{"type":"array","description":"Animates values. Replaces the keyframes of the named properties.","items":{"type":"object","properties":{"property":{"type":"string","enum":["x","y","size","rotation","opacity"],"description":"size for texts and stickers."},"time":{"type":"number","minimum":0,"description":"Seconds from the start."},"value":{"type":"number"},"easing":{"type":"string","enum":["linear","ease_in","ease_out","ease_in_out","hold"],"description":"custom appears in get_project for a curve of one's own and can't be set here."}},"required":["property","time","value"]}}},"required":["text","start"],"additionalProperties":false})json",
			false,
		},
		{
			"add_from_library", "Add a sound or a sticker",
			"Adds one of the sounds, music pieces or stickers that come with QuickCut. The names are in list_presets.",
			R"json({"type":"object","properties":{"kind":{"type":"string","enum":["sound","sticker"]},"name":{"type":"string"},"start":{"type":"number","minimum":0},"duration":{"type":"number","exclusiveMinimum":0},"x":{"type":"number"},"y":{"type":"number"},"size":{"type":"number","minimum":1,"maximum":300}},"required":["kind","name","start"],"additionalProperties":false})json",
			false,
		},
		{
			"add_adjustment", "Add an adjustment layer",
			"Adds an empty adjustment layer above the main track. Its effects, filters and color changes apply to everything below it. Change them with change_items.",
			R"json({"type":"object","properties":{"start":{"type":"number","minimum":0,"description":"Seconds on the timeline. Default: 0."},"duration":{"type":"number","exclusiveMinimum":0,"description":"Seconds. Default: 5."}},"additionalProperties":false})json",
			false,
		},
		{
			"change_items", "Change clips and items",
			"Changes only the given settings of all listed clips or items. Nothing is changed when one of them does not fit. To move a clip of the main track, give the start at which it should be inserted; start works with one id only.",
			R"json({"type":"object","properties":{"ids":{"type":"array","items":{"type":"integer"},"minItems":1},"start":{"type":"number","minimum":0},"duration":{"type":"number","exclusiveMinimum":0,"description":"Trims the end."},"source_start":{"type":"number","minimum":0,"description":"Second of the file to begin with."},"layer":{"type":"integer","minimum":1,"description":"Of items with a picture."},"hidden":{"type":"boolean","description":"Neither seen nor heard."},"scale":{"type":"number","minimum":1,"maximum":500,"description":"Percent, for videos and pictures."},"x":{"type":"number","description":"Percent of the picture width from the middle, positive = right."},"y":{"type":"number","description":"Percent of the picture height from the middle, positive = down."},"rotation":{"type":"number"},"opacity":{"type":"number","minimum":0,"maximum":100},"mirrored":{"type":"boolean"},"crop":{"type":"array","items":{"type":"number","minimum":0,"maximum":90},"minItems":4,"maxItems":4,"description":"Percent cut off at the left, top, right and bottom."},"blurred_background":{"type":"boolean","description":"Fills empty edges with a blurred copy."},"speed":{"type":"number","minimum":0.1,"maximum":10},"volume_db":{"type":"number","minimum":-60,"maximum":20,"description":"0 = as recorded, -60 = silent."},"fade_in":{"type":"number","minimum":0},"fade_out":{"type":"number","minimum":0},"reduce_noise":{"type":"boolean"},"duck":{"type":"boolean","description":"Music gets quieter while someone speaks in another clip."},"adjust":{"type":"object","description":"Colors, 0 = unchanged. Most are from -100 to 100; clarity, grain and fade are from 0 to 100.","properties":{"temperature":{"type":"number","minimum":-100,"maximum":100},"tint":{"type":"number","minimum":-100,"maximum":100},"saturation":{"type":"number","minimum":-100,"maximum":100},"exposure":{"type":"number","minimum":-100,"maximum":100},"contrast":{"type":"number","minimum":-100,"maximum":100},"highlights":{"type":"number","minimum":-100,"maximum":100},"shadows":{"type":"number","minimum":-100,"maximum":100},"whites":{"type":"number","minimum":-100,"maximum":100},"blacks":{"type":"number","minimum":-100,"maximum":100},"brilliance":{"type":"number","minimum":-100,"maximum":100},"sharpness":{"type":"number","minimum":-100,"maximum":100},"clarity":{"type":"number","minimum":0,"maximum":100},"grain":{"type":"number","minimum":0,"maximum":100},"fade":{"type":"number","minimum":0,"maximum":100},"vignette":{"type":"number","minimum":-100,"maximum":100}},"additionalProperties":false},"filter":{"type":"string","description":"None removes it."},"filter_strength":{"type":"number","minimum":0,"maximum":100},"effects":{"type":"array","description":"Replaces all effects and their keyframes.","items":{"type":"object","properties":{"name":{"type":"string"},"strength":{"type":"number","minimum":0,"maximum":100,"description":"Default: 60."}},"required":["name"]}},"effect_keyframes":{"type":"array","description":"Animates the strengths of applied effects. Replaces the keyframes of the named effects.","items":{"type":"object","properties":{"name":{"type":"string","description":"An effect of the clip."},"time":{"type":"number","minimum":0,"description":"Seconds from the start of the clip."},"value":{"type":"number","minimum":0,"maximum":100,"description":"Strength from 0 to 100."},"easing":{"type":"string","enum":["linear","ease_in","ease_out","ease_in_out","hold"],"description":"custom appears in get_project for a curve of one's own and can't be set here."}},"required":["name","time","value"]}},"follow_music":{"type":"boolean","description":"Effects on the beat follow the music of the clip. Default: true."},"look":{"type":"string","description":"A ready look: filter, effects and animations together. None removes it."},"transition":{"type":"string","description":"At the start of a clip of the main track or of a video or picture item on another layer. None removes it."},"transition_seconds":{"type":"number","minimum":0.1,"description":"Length of the transition, half before and half after the cut. At most 5 seconds and 95% of the clip."},"text":{"type":"string"},"style":{"type":"string","description":"A text style of list_presets."},"font":{"type":"string"},"size":{"type":"number","minimum":1,"maximum":60,"description":"Height of a line of text or of a sticker, percent of the picture height."},"color":{"type":"string","description":"#RRGGBB"},"bold":{"type":"boolean"},"italic":{"type":"boolean"},"animation_in":{"type":"string"},"animation_in_seconds":{"type":"number","minimum":0.1},"animation_out":{"type":"string"},"animation_out_seconds":{"type":"number","minimum":0.1},"animation_combo":{"type":"string","description":"For clips: one animation for both entrance and exit. Animations are in list_presets, None removes them."},"animation_loop":{"type":"string","description":"Animations are in list_presets, None removes one."},"keyframes":{"type":"array","description":"Animates values. Replaces the keyframes of the named properties.","items":{"type":"object","properties":{"property":{"type":"string","enum":["x","y","scale","size","rotation","opacity","volume_db"],"description":"scale for videos and pictures, size for texts and stickers."},"time":{"type":"number","minimum":0,"description":"Seconds from the start of the clip."},"value":{"type":"number"},"easing":{"type":"string","enum":["linear","ease_in","ease_out","ease_in_out","hold"],"description":"custom appears in get_project for a curve of one's own and can't be set here."}},"required":["property","time","value"]}}},"required":["ids"],"additionalProperties":false})json",
			false,
		},
		{
			"split", "Split",
			"Cuts clips and items in two at the given times. Without ids everything at these times is cut. The first part keeps its id.",
			R"json({"type":"object","properties":{"times":{"type":"array","items":{"type":"number","minimum":0},"minItems":1},"ids":{"type":"array","items":{"type":"integer"}}},"required":["times"],"additionalProperties":false})json",
			false,
		},
		{
			"remove_items", "Remove clips and items",
			"Takes clips and items off the timeline. The files stay on the computer.",
			R"json({"type":"object","properties":{"ids":{"type":"array","items":{"type":"integer"},"minItems":1}},"required":["ids"],"additionalProperties":false})json",
			false,
		},
		{
			"cut_out", "Cut out pieces of time",
			"Removes pieces of time from the whole video and closes the gaps, for example pauses, stutters or bad takes. Give all pieces in one call, with their times before the cut. Music on other tracks goes on.",
			R"json({"type":"object","properties":{"parts":{"type":"array","minItems":1,"items":{"type":"array","items":{"type":"number","minimum":0},"minItems":2,"maxItems":2},"description":"[[from, to], ...] in seconds."}},"required":["parts"],"additionalProperties":false})json",
			false,
		},
		{
			"list_presets", "List the presets",
			"Returns the names of the presets of one kind. Most kinds give a list of names. sounds gives objects with name, kind (music or effect) and duration. clip_animations and text_animations give an object with the lists in_and_out and combo; text_animations uses loop instead of combo. With query only names that contain every word of it come back.",
			R"json({"type":"object","properties":{"kind":{"type":"string","enum":["filters","effects","transitions","looks","text_styles","stickers","sounds","clip_animations","text_animations"]},"query":{"type":"string","description":"Only names that contain every word of it, in any case. Optional."}},"required":["kind"],"additionalProperties":false})json",
			true,
		},
		{
			"view_frames", "Look at the video",
			"Returns pictures of the finished video at the given times, or of a file in the media list. Use it to see what is in the files, and to check your changes.",
			R"json({"type":"object","properties":{"times":{"type":"array","items":{"type":"number","minimum":0},"minItems":1,"maxItems":9},"media":{"type":"string","description":"Name or path of a file. Without it the timeline is shown."},"width":{"type":"integer","minimum":160,"maximum":1280,"description":"Default: 640."}},"required":["times"],"additionalProperties":false})json",
			true,
		},
		{
			"find_moments", "Find moments",
			"Starts a search and returns its task, see get_task. pauses: quiet parts between speech. stutters: parts where a game recording is frozen. scenes: cuts inside of videos. beats: beats of the music. The result has parts ([from, to]) for pauses and stutters, and times for scenes and beats. They are times on the timeline; nothing is changed. Use cut_out or split with them.",
			R"json({"type":"object","properties":{"kind":{"type":"string","enum":["pauses","stutters","scenes","beats"]},"ids":{"type":"array","items":{"type":"integer"},"description":"Default: all clips of the main track, for beats all sounds."},"shortest":{"type":"number","minimum":0.03,"description":"Seconds, for pauses and stutters."},"longest":{"type":"number","description":"Seconds, for stutters. Longer ones are menus."}},"required":["kind"],"additionalProperties":false})json",
			true,
		},
		{
			"create_subtitles", "Write down the speech",
			"Listens to the video on this computer and returns a task, see get_task. Its result has sentences with start, end and text; with words each has the time of every word. The subtitles replace those that are already on the timeline. Use only_transcript to read what is said without adding subtitles, for example to decide what to cut.",
			R"json({"type":"object","properties":{"language":{"type":"string","description":"Code such as en or ru. Default: auto."},"only_transcript":{"type":"boolean"},"words":{"type":"boolean","description":"Also returns the time of every word."}},"additionalProperties":false})json",
			false,
		},
		{
			"translate_subtitles", "Translate the subtitles",
			"Translates all subtitles of the timeline on this computer and returns a task, see get_task. Languages: en, ar, bn, de, es, fr, hi, id, it, ja, ko, pl, pt, ru, tr, ur, vi, zh; not all of them can be translated from. Read the result, and correct names or terms with change_items.",
			R"json({"type":"object","properties":{"to":{"type":"string","description":"Code such as de."},"from":{"type":"string","description":"Default: it is found out."},"keep_original":{"type":"boolean","description":"Shows both languages below each other."}},"required":["to"],"additionalProperties":false})json",
			false,
		},
		{
			"get_task", "Look after a task",
			"Returns the state of a task (running, done or failed), percent while it runs, and the result or problem once it is done.",
			R"json({"type":"object","properties":{"task":{"type":"integer"},"wait":{"type":"number","minimum":0,"maximum":25,"description":"Seconds to wait for the end. Default: 20."}},"required":["task"],"additionalProperties":false})json",
			true,
		},
		{
			"cancel_task", "Stop a task",
			"Stops a running task.",
			R"json({"type":"object","properties":{"task":{"type":"integer"}},"required":["task"],"additionalProperties":false})json",
			false,
		},
		{
			"set_project", "Set up the project",
			"Sets the shape of the video, its markers, or what the user sees in the editor.",
			R"json({"type":"object","properties":{"aspect":{"type":"string","enum":["original","custom","16:9","4:3","2.35:1","2:1","1.85:1","9:16","3:4","phone","1:1"]},"markers":{"type":"array","description":"Replaces all markers. Named markers are chapters.","items":{"type":"object","properties":{"time":{"type":"number","minimum":0},"name":{"type":"string"},"color":{"type":"string","enum":["turquoise","red","orange","green","violet","pink"],"description":"Default: turquoise."}},"required":["time"]}},"playhead":{"type":"number","minimum":0},"select":{"type":"array","items":{"type":"integer"}}},"additionalProperties":false})json",
			false,
		},
		{
			"export_video", "Export the video",
			"Writes the video to a file and returns a task, see get_task. The kind of file follows from its extension: mp4, mov, mkv, webm, gif or apng. GIF and APNG have no sound and use the closest of their own sizes and frame rates.",
			R"json({"type":"object","properties":{"path":{"type":"string","description":"Full path of the new file."},"height":{"type":"integer","enum":[480,720,1080,1440,2160,4320],"description":"The short side of the picture. Default: 1080. GIF and APNG use the closest size they have."},"fps":{"type":"number","description":"Default: 60. GIF and APNG use the closest frame rate they have."},"quality":{"type":"string","enum":["small","normal","high"],"description":"Bitrate of the video. Default: normal."},"overwrite":{"type":"boolean","description":"Only when the user wants the file at this path to be replaced."}},"required":["path"],"additionalProperties":false})json",
			false,
		},
		{
			"undo", "Undo",
			"Takes back the last changes, also those of the user.",
			R"json({"type":"object","properties":{"steps":{"type":"integer","minimum":1,"maximum":50}},"additionalProperties":false})json",
			false,
		},
		{
			"redo", "Redo",
			"Repeats what was undone.",
			R"json({"type":"object","properties":{"steps":{"type":"integer","minimum":1,"maximum":50}},"additionalProperties":false})json",
			false,
		},
	};
	return tools;
}

const QuickCut::AgentTool* QuickCut::FindAgentTool(const std::string& name)
{
	for (const AgentTool& tool : GetAgentTools())
	{
		if (name == tool.name)
			return &tool;
	}
	return nullptr;
}




/* The few words of JSON schema the tools use. */
static std::string CheckValue(const QuickCut::JsonValue& schema, const QuickCut::JsonValue& value, const std::string& name)
{
	using namespace QuickCut;
	using Type = JsonValue::Type;
	std::string type = JsonString(&schema, "type");
	bool isFitting = (type == "object" && value.type == Type::Object) || (type == "array" && value.type == Type::Array) || (type == "string" && value.type == Type::String) || (type == "boolean" && value.type == Type::Bool)
		|| (type == "number" && value.type == Type::Number) || (type == "integer" && value.type == Type::Number && value.number == std::floor(value.number) && std::fabs(value.number) < 1.0e9);
	if (isFitting == false)
		return name + " has to be of the type " + type + ".";

	if (value.type == Type::Number)
	{
		if (std::isfinite(value.number) == false || std::fabs(value.number) > 1.0e9)
			return name + " is out of range.";
		const JsonValue* minimum = schema.Find("minimum");
		const JsonValue* above = schema.Find("exclusiveMinimum");
		const JsonValue* maximum = schema.Find("maximum");
		if (minimum != nullptr && value.number < minimum->number)
			return name + " has to be at least " + WriteJson(*minimum) + ".";
		if (above != nullptr && value.number <= above->number)
			return name + " has to be more than " + WriteJson(*above) + ".";
		if (maximum != nullptr && value.number > maximum->number)
			return name + " has to be at most " + WriteJson(*maximum) + ".";
	}

	const JsonValue* options = schema.Find("enum");
	if (options != nullptr)
	{
		bool isKnown = false;
		for (const JsonValue& option : options->array)
			isKnown = isKnown || (option.type == value.type && option.string == value.string && option.number == value.number);
		if (isKnown == false)
			return name + " has to be one of " + WriteJson(*options) + ".";
	}

	if (value.type == Type::Array)
	{
		if ((double)value.array.size() < JsonNumber(&schema, "minItems", 0.0) || (double)value.array.size() > JsonNumber(&schema, "maxItems", 10000.0))
			return name + " has the wrong number of entries.";
		const JsonValue* items = schema.Find("items");
		for (size_t i = 0; items != nullptr && i < value.array.size(); i++)
		{
			std::string problem = CheckValue(*items, value.array[i], name + "[" + std::to_string(i) + "]");
			if (problem.empty() == false)
				return problem;
		}
	}

	if (value.type == Type::Object)
	{
		const JsonValue* required = schema.Find("required");
		for (size_t i = 0; required != nullptr && i < required->array.size(); i++)
		{
			if (value.Find(required->array[i].string.c_str()) == nullptr)
				return name + " needs \"" + required->array[i].string + "\".";
		}
		const JsonValue* properties = schema.Find("properties");
		for (const auto& entry : value.object)
		{
			const JsonValue* property = properties != nullptr ? properties->Find(entry.first.c_str()) : nullptr;
			if (property == nullptr)
				return name + " has no \"" + entry.first + "\".";
			std::string problem = CheckValue(*property, entry.second, entry.first);
			if (problem.empty() == false)
				return problem;
		}
	}
	return "";
}

std::string QuickCut::CheckAgentArguments(const AgentTool& tool, const JsonValue& arguments)
{
	std::string text = tool.schema;
	JsonValue schema;
	if (JsonReader(text).Parse(schema) == false)
		return "The tool is damaged.";
	return CheckValue(schema, arguments, tool.name);
}




void QuickCut::AgentAnswer::AddText(const std::string& text)
{
	JsonValue entry;
	entry.Set("type", JsonText(std::string("text"))).Set("text", JsonText(text));
	content.Add(entry);
}

void QuickCut::AgentAnswer::AddPicture(const std::vector<unsigned char>& bytes, const char* mimeType)
{
	static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string data;
	data.reserve(bytes.size() / 3 * 4 + 4);
	for (size_t i = 0; i < bytes.size(); i += 3)
	{
		size_t count = std::min((size_t)3, bytes.size() - i);
		unsigned int part = (unsigned int)bytes[i] << 16 | (count > 1 ? (unsigned int)bytes[i + 1] << 8 : 0u) | (count > 2 ? (unsigned int)bytes[i + 2] : 0u);
		data += letters[part >> 18 & 63];
		data += letters[part >> 12 & 63];
		data += count > 1 ? letters[part >> 6 & 63] : '=';
		data += count > 2 ? letters[part & 63] : '=';
	}
	JsonValue entry;
	entry.Set("type", JsonText(std::string("image"))).Set("data", JsonText(data)).Set("mimeType", JsonText(std::string(mimeType)));
	content.Add(entry);
}

QuickCut::AgentAnswer QuickCut::AgentAnswer::Problem(const std::string& text)
{
	AgentAnswer answer;
	answer.isError = true;
	answer.AddText(text);
	return answer;
}

std::string QuickCut::AgentAnswer::ToText() const
{
	JsonValue value;
	value.Set("content", content).Set("isError", JsonBool(isError)).Set("isRunning", JsonBool(isRunning));
	return WriteJson(value);
}

bool QuickCut::AgentAnswer::FromText(const std::string& text, AgentAnswer& answer)
{
	JsonValue value;
	if (JsonReader(text).Parse(value) == false)
		return false;

	const JsonValue* content = value.Find("content");
	const JsonValue* error = value.Find("isError");
	const JsonValue* running = value.Find("isRunning");
	if (content == nullptr || content->type != JsonValue::Type::Array || error == nullptr)
		return false;
	answer.content = *content;
	answer.isError = error->boolean;
	answer.isRunning = running != nullptr && running->boolean;
	return true;
}




static std::string WriteError(const QuickCut::JsonValue& id, int code, const std::string& message, const QuickCut::JsonValue* data = nullptr)
{
	using namespace QuickCut;
	JsonValue error;
	error.Set("code", JsonNumber(code)).Set("message", JsonText(message));
	if (data != nullptr)
		error.Set("data", *data);
	JsonValue reply;
	reply.Set("jsonrpc", JsonText(std::string("2.0")));
	if (id.type != JsonValue::Type::Null)
		reply.Set("id", id);
	reply.Set("error", error);
	return WriteJson(reply);
}

static QuickCut::JsonValue GetServerInfo()
{
	using namespace QuickCut;
	JsonValue info;
	info.Set("name", JsonText(std::string("quickcut"))).Set("title", JsonText(std::string("QuickCut"))).Set("version", JsonText(std::wstring(programVersion)));
	return info;
}

static QuickCut::JsonValue GetToolList()
{
	using namespace QuickCut;
	JsonValue list = JsonArray();
	for (const AgentTool& tool : GetAgentTools())
	{
		std::string text = tool.schema;
		JsonValue schema;
		JsonReader(text).Parse(schema);
		std::string name = tool.name;
		JsonValue hints;
		hints.Set("readOnlyHint", JsonBool(tool.isReadOnly));
		if (tool.isReadOnly == false)
			hints.Set("destructiveHint", JsonBool(name == "export_video" || name == "remove_items" || name == "cut_out"));
		hints.Set("openWorldHint", JsonBool(false));
		JsonValue entry;
		entry.Set("name", JsonText(name)).Set("title", JsonText(std::string(tool.title))).Set("description", JsonText(std::string(tool.description))).Set("inputSchema", schema).Set("annotations", hints);
		list.Add(entry);
	}
	return list;
}

std::string QuickCut::AgentProtocol::GetMethodResult(const std::string& method, const JsonValue* params, const JsonValue& id, bool isModern)
{
	JsonValue result = JsonObject();
	bool isKept = false; // The agent may remember the answer.
	JsonValue abilities;
	abilities.Set("tools", JsonObject());
	if (method == "tools/list")
	{
		result.Set("tools", GetToolList());
		isKept = true;
	}
	else if (method == "tools/call")
	{
		const AgentTool* tool = FindAgentTool(JsonString(params, "name"));
		if (tool == nullptr)
			return WriteError(id, -32602, "Unknown tool: " + JsonString(params, "name"));

		const JsonValue* given = params->Find("arguments");
		JsonValue arguments = given != nullptr && given->type != JsonValue::Type::Null ? *given : JsonObject();
		std::string problem = CheckAgentArguments(*tool, arguments);
		AgentAnswer answer = problem.empty() ? onCall(tool->name, arguments, WriteJson(id)) : AgentAnswer::Problem(problem);
		result.Set("content", answer.content).Set("isError", JsonBool(answer.isError));
	}
	else if (method == "server/discover" && isModern)
	{
		JsonValue versions = JsonArray();
		versions.Add(JsonText(std::string(modernVersion)));
		result.Set("supportedVersions", versions).Set("capabilities", abilities).Set("instructions", JsonText(std::string(instructions)));
		isKept = true;
	}
	else if (method == "initialize" && isModern == false)
	{
		std::string wanted = JsonString(params, "protocolVersion");
		bool isKnown = std::any_of(greetingVersions.begin(), greetingVersions.end(), [&](const char* version) { return wanted == version; });
		result.Set("protocolVersion", JsonText(isKnown ? wanted : std::string(greetingVersions.front()))).Set("capabilities", abilities).Set("serverInfo", GetServerInfo()).Set("instructions", JsonText(std::string(instructions)));
	}
	else if (method == "ping" && isModern == false)
		result = JsonObject();
	else
		return WriteError(id, -32601, "Method not found: " + method);

	if (isModern)
	{
		result.Set("resultType", JsonText(std::string("complete")));
		if (isKept)
			result.Set("ttlMs", JsonNumber(3600000)).Set("cacheScope", JsonText(std::string("public")));
		JsonValue meta;
		meta.Set("io.modelcontextprotocol/serverInfo", GetServerInfo());
		result.Set("_meta", meta);
	}
	JsonValue reply;
	reply.Set("jsonrpc", JsonText(std::string("2.0"))).Set("id", id).Set("result", result);
	return WriteJson(reply);
}

std::string QuickCut::AgentProtocol::Answer(const std::string& line)
{
	JsonValue message;
	if (JsonReader(line).Parse(message) == false)
		return WriteError(JsonValue(), -32700, "Parse error");

	const JsonValue* id = message.Find("id");
	const JsonValue* params = message.Find("params");
	std::string method = JsonString(&message, "method");
	if (id == nullptr)
	{
		/* Notes don't get an answer. */
		const JsonValue* canceled = params != nullptr ? params->Find("requestId") : nullptr;
		if (method == "notifications/cancelled" && canceled != nullptr && onCanceled)
			onCanceled(WriteJson(*canceled));
		return message.type == JsonValue::Type::Object ? "" : WriteError(JsonValue(), -32600, "Invalid request");
	}
	if (method.empty() || (id->type != JsonValue::Type::String && id->type != JsonValue::Type::Number))
		return WriteError(JsonValue(), -32600, "Invalid request");

	/* Since 2026 every request says for itself which revision it's written in. */
	const JsonValue* meta = params != nullptr ? params->Find("_meta") : nullptr;
	const JsonValue* version = meta != nullptr ? meta->Find("io.modelcontextprotocol/protocolVersion") : nullptr;
	if (version != nullptr && version->string != modernVersion)
	{
		JsonValue data;
		JsonValue supported = JsonArray();
		supported.Add(JsonText(std::string(modernVersion)));
		data.Set("supported", supported).Set("requested", *version);
		return WriteError(*id, -32022, "Unsupported protocol version", &data);
	}
	if (version != nullptr && meta->Find("io.modelcontextprotocol/clientCapabilities") == nullptr)
		return WriteError(*id, -32602, "The capabilities of the client are missing");
	return GetMethodResult(method, params, *id, version != nullptr);
}

bool QuickCut::AgentProtocol::IsCall(const std::string& line)
{
	JsonValue message;
	return JsonReader(line).Parse(message) && message.Find("id") != nullptr && JsonString(&message, "method") == "tools/call";
}
