# QuickCut for AI agents

This file is for an AI agent, and for the person who connects it. QuickCut has an MCP server (Model Context Protocol). The server itself describes its 25 tools and their parameters. Thus this file contains only the data that you must have before you connect, and the best sequence of work.

## Connect

The server is a part of `QuickCut.exe`. It uses standard input and output. There is no network port.

```json
{
  "mcpServers": {
    "quickcut": {
      "command": "C:\\Path\\QuickCut.exe",
      "args": ["--mcp"]
    }
  }
}
```

For Claude Code:

```
claude mcp add quickcut -- "C:\Path\QuickCut.exe" --mcp
```

The user must allow the access one time: **Menu → AI agents... → Access to QuickCut → Allowed**. In QuickCut, **Copy the setup** puts the JSON above on the clipboard. If the access is not allowed, each tool gives an error that tells you this. Ask the user to change the setting. Do not try to change it yourself.

If QuickCut is not open, the first tool that you use starts it (`get_task` and `cancel_task` need it open). The user sees each change immediately and can undo it.

## Rules

- Use `get_project` first. It gives you the media files, the clips, the items and their ids.
- Items on other layers have the `kind` `text`, `subtitle`, `sticker`, `sound`, `video`, `picture` or `adjustment`.
- All times are seconds on the timeline, unless a parameter tells you that it is a time in the file.
- A project can have several timelines. The tools work on the timeline that is open in the editor; when there is more than one, `get_project` shows its `timeline` name and the number of `timelines`. Ask the user to switch timelines in the editor.
- When you cut, remove or move a clip, the times after it change if the magnet of the main track is on (`magnet` in `get_project`). Then use `get_project` again. Do not calculate the new times.
- If you must cut many parts, put all of them into one `cut_out`. Use the times from before the cut.
- Use full paths for files.
- Get the names of styles, effects, transitions and sounds from `list_presets`. It can take a `query`: only names that contain every word of it, in any case, come back. Do not guess names.
- Look at the result with `view_frames` before you tell the user that the work is complete.
- The user can change the project at the same time. If an id is not known, use `get_project` again.

## Transitions and effects

- A transition belongs to the clip or item at whose start the cut is. It plays half before the cut and half after it. `transition_seconds` is its full length; it can't be longer than 5 seconds or 95% of the clip, and the part before the cut is also limited by the clip before it. `None` removes the transition.
- A clip of the main track or a video or picture item on another layer can have a transition. The item needs a video or picture item right before it on the same layer; the first clip of the main track can't have one. When the clips no longer touch, the transition is removed.
- `effects` in `change_items` replaces all effects of a clip or item and their keyframes. Every effect has a `strength` from 0 to 100, 60 by default.
- `effect_keyframes` animates the strength of effects that are already applied and replaces the keyframes of the named effects. The times count from the start of the clip or item.
- `follow_music` turns on or off whether the effects on the beat follow the music on the timeline under the clip.
- The libraries hold 415 transitions and 88 effects; the Modern group has 20 transitions and 10 effects, including Liquid glass, Luma wipe, Glass ripple, Block glitch, Halftone and Star filter. The sound library holds 54 songs (including 40 added tracks in 20 styles) and 277 effects.
- A ready look (`look`) sets a filter and effects, and adds its entrance animation if the clip has none. `None` removes the look's filter, effects and the entrance animation it added. Single settings given in the same call change it afterwards.
- `add_adjustment` adds an adjustment layer above the main track. Its effects, filters and color changes apply to everything below it. Change it with `change_items`; it has no `source_start`, `speed` or transition.
- Clip animations have 1033 entries: `None`, 32 hand-made animations, and 1000 generated ones (20 motion families of 50 direction and timing variations each). `animation_in` and `animation_out` take the names from `clip_animations` (`in_and_out`). `animation_combo` sets both to the same animation from the `combo` list; the old `animation_loop` name is accepted for clips as the same thing. Texts still have their own `loop` animations.

## Tasks that take time

`find_moments`, `create_subtitles`, `translate_subtitles` and `export_video` give you a task id immediately. Only one editor task runs at a time, including tasks that the user starts in the editor (for example tracking or background removal). An export runs separately, and only one export can run at a time.

1. Use `get_task` with this id. With `wait` it waits up to 25 seconds for the end (20 by default).
2. If the task is not complete, wait. Then use `get_task` again.
3. To stop a task, use `cancel_task`.

## Examples

### Make a short video from many files

1. `import_media` with the paths.
2. `view_frames` for each file, to see its contents.
3. `add_clip` for each file, in the correct sequence. Use `source_start` and `duration` to select the best part.
4. `change_items` to set transitions and effects.
5. `add_text` for the title. `add_from_library` for music.
6. `view_frames` to do a check of the result.
7. `export_video`, if the user wants a file.

### Remove pauses from a recording

1. `find_moments` with the kind `pauses`.
2. `get_task` until the task is complete.
3. `cut_out` with the `parts` from the result in one call.

For frozen parts of a game recording, use the kind `stutters`.

### Cut a video by its words

1. `create_subtitles` with `only_transcript`.
2. `get_task` until the task is complete. The result has each sentence with its `start` and `end`.
3. Select the sentences that are not necessary.
4. `cut_out` with `parts` made from their start and end times.

### Translate the subtitles

1. `create_subtitles`, if the project has no subtitles.
2. `translate_subtitles` with the code of the language in `to`. For two languages in the picture, set `keep_original`.
3. `get_task` until the task is complete. The result has each sentence with its times.
4. Read all sentences. Use `get_project` to get the ids of the subtitles, then correct names and wrong words with `change_items`.

The translator is a small model on the computer of the user. If your translation is better, write the texts yourself with `change_items`.

### Make a vertical video

1. `set_project` with the aspect `9:16`.
2. `view_frames`. Examine if the important objects are in the picture.
3. `change_items` to correct the position and the scale.

## Limits

- The server cannot delete files.
- `export_video` does not replace a file, unless you set `overwrite`. Ask the user first.
- Only one export can run at a time. While it runs, its window blocks the editor and the main window can't be closed; Escape doesn't stop it, use `cancel_task` or its Cancel button. The window shows the frame that is being encoded right now. When the export is over, Escape closes the window and a short soft chime plays on success.
- `create_subtitles` needs the speech recognition. If it is not on the computer, the user must download it one time in the **Subtitles** tab, section **Automatic**. Without `only_transcript`, it replaces the subtitles that are already on the timeline.
- `undo` also removes the changes of the user. Undo only your own changes.

## Privacy

The MCP server sends nothing to the internet. Any download (such as speech recognition models) must be started by the user in the editor. But the pictures, texts and file names that a tool gives you go to the maker of your AI model. If a video is private, tell the user this before you use `view_frames` or `create_subtitles`.

## Protocol

The server supports the revision `2026-07-28` and the older revisions `2025-11-25`, `2025-06-18`, `2025-03-26` and `2024-11-05`. A modern request names the revision and client capabilities in `params._meta` (`io.modelcontextprotocol/protocolVersion` and `io.modelcontextprotocol/clientCapabilities`); older clients use `initialize` and `ping`.
