![QuickCut](Banner.png)

# QuickCut

Tired of CapCut's network dependency, usage-data collection and a ton of ads? Meet QuickCut: my free, open-source, independent answer to that.

QuickCut is a video editor for Windows. It is small, it starts fast, and it works without the internet. You can use it to cut videos, add effects and texts, and export the result.

![QuickCut editor](Screenshot.png)

## Requirements

- Windows 10 or Windows 11, 64-bit.
- A graphics card is not mandatory. A card with Direct3D 11 or Direct3D 12 makes the work faster.

## Make your first video

1. Start `QuickCut.exe`.
2. Click **Create project**. A short tour starts. To stop the tour, click **Skip**.
3. Drag your videos, pictures and music into the window.
4. Drag a file from the list to the timeline.
5. Move the edges of a clip to make the clip shorter or longer.
6. Press `Space` to play the video. Press `Space` again to stop it.
7. Click **Export**. Select the format and the folder. Then start the export. If a file with that name exists already, QuickCut keeps it and adds `(2)`, `(3)` and so on to the new file.

QuickCut saves your project automatically. When you close the editor, QuickCut goes back to the list of projects.

## Screen readers

QuickCut works with Narrator, NVDA and other screen readers through Windows UI Automation. Each control has a name, a role and its state, so a screen reader can tell what a button, slider, tab, list, timeline clip or property row does and what it shows. Library tiles, search fields, dialogs, the export window and its progress are described in the same way.

You can operate the window without a mouse. Press `Ctrl+Tab` to move from the player into the controls. `Tab` and `Shift+Tab` go to the next or previous part of the window, the arrow keys move between items or change a slider, `Page Up` and `Page Down` change a slider in large steps, and `Enter` or `Space` uses the item. When a screen reader is running, `Tab` always goes to the next part of the window. A click with the mouse returns the keys to the player.

Editing controls and property rows can be operated from the keyboard and through UI Automation, so dragging is not the only way to change a clip. The keys of the main actions are in **Menu → Keyboard shortcuts**.

## Translate subtitles

QuickCut contains the translator of Firefox. The translator does not use the internet.

1. Make subtitles, or import a subtitle file.
2. Open **Subtitles → Translate**.
3. Select the language, and click **Translate the subtitles**.

| Direction | Languages |
| --- | --- |
| From | Arabic, Chinese, English, French, German, Italian, Japanese, Korean, Portuguese, Russian, Spanish |
| To | All 18 languages of QuickCut |

If English is not one of the two languages, QuickCut first translates into English. This makes the result less accurate. Always read the result before you publish the video.

## HDR

Set **Color space** to HDR10 or HLG in the export window. Then you can select how bright the lights are:

| Lights in HDR | Result | Necessary hardware |
| --- | --- | --- |
| As recorded | White stays white. HDR files keep their lights. | None |
| Brighter lights | Lamps, sparks and reflections become brighter than white. | None |
| RTX HDR | The same, but the NVIDIA driver calculates it. | GeForce RTX and a new driver |

The player in QuickCut always shows a usual picture. To see the lights, open the exported video on an HDR screen.

## Upscaling

Select a clip. Then open **Video → Basic → Upscaling and sharpening**.

| Method | Necessary hardware |
| --- | --- |
| Nearest, bilinear, bicubic, Lanczos, FSR 1 | None |
| FSR 2, FSR 3.1, XeSS, frame generation | A card with Direct3D 12 |
| FSR 4 | Radeon RX 6000 or newer |
| DLSS, RTX Video Super Resolution | GeForce RTX |
| Intel Video Super Resolution | An Intel graphics unit with this function |

If your card cannot use a method, QuickCut uses Lanczos. The panel tells you the reason.

HDR clips stay HDR when you upscale or sharpen them, if these two conditions are true:

- You export the video in HDR.
- The project has no other changes that QuickCut must draw, for example moves, color changes or masks.

## Use an AI agent

QuickCut has an MCP server (Model Context Protocol). AI programs with this function can read your project, change the timeline, look at pictures of your files, and export the video. You see each change in the editor, and you can undo it.

> [!IMPORTANT]
> The AI program gets the data that it asks for, for example pictures of your videos, file names and subtitles. The maker of this program can receive this data. QuickCut itself sends nothing.

1. Open **Menu → AI agents...**. Set **Access to QuickCut** to **Allowed**.
2. Click **Copy the setup**.
3. Paste the text into the MCP settings of the AI program. If there are other servers in these settings, add only the `quickcut` part.
4. Start the AI program again.

For Claude Code, use this command as an alternative to steps 2 and 3:

```
claude mcp add quickcut -- "C:\Path\QuickCut.exe" --mcp
```

If QuickCut is not open, it starts when the agent uses it for the first time. The agent cannot delete files. It replaces a file only if the agent sends this request explicitly. To stop the access, set **Access to QuickCut** to **Not allowed**.

An agent can find examples and rules in [README_AI.md](README_AI.md).

## Build QuickCut

You must have Visual Studio 2022 with the C++ tools and a Windows SDK. Get [LightWinUI3CPP](https://github.com/Cranch-fur/LightWinUI3CPP) and put its folder next to `QuickCut`: the folders `QuickCut` and `LightWinUI3CPP` must be next to each other.

1. Run `QuickCut\libraries\Get.cmd`. This step gets the libraries that are not in the folder.
2. Open `LightWinUI3CPP.sln` in the folder `LightWinUI3CPP`. Select **Release** and **x64**. Build the solution.
3. Open `QuickCut.sln`. Select **Release** and **x64**. Build the solution.

Use the same configuration and platform for the two solutions. If you change LightWinUI3CPP, build `LightWinUI3CPP.sln` again before you build `QuickCut.sln`.

The build copies `ffmpeg` and `libraries` to the folder of the program. Keep these folders next to `QuickCut.exe`.

| Folder | Contents |
| --- | --- |
| `QuickCut` | The source code of the program |
| `QuickCut\Languages` | The texts of the program in each language |
| `QuickCut\ffmpeg` | FFmpeg, and the script `Build.sh` that makes it |
| `QuickCut\libraries` | The libraries for upscaling, subtitles, translation and background removal |
| `QuickCut\libraries\Translate` | The translator, its languages (1 GB), and the script `Build.sh` that makes `Translator.exe` |
| `Tests` | The automatic tests. Start `Tests.exe` to run them. |
| `Installer` | The scripts for the installer |

### Make the installer

1. Install [NSIS 3](https://nsis.sourceforge.io).
2. Run `Installer\Build.cmd`.

To make a small installer without the large libraries, run `Build.cmd small`. The program then gets a library when you use it for the first time.

### Change the version

Write the new version in these four files:

- `QuickCut\Updates.h`
- `QuickCut\QuickCut.rc`
- `QuickCut\QuickCut.manifest`
- `Installer\QuickCut.nsi`

`updateRepository` in `Updates.h` is already set to `Cranch-fur/QuickCut`. If you publish QuickCut in another repository, change it there. Then add the installer to each GitHub release.

## Launch from the command line

```
QuickCut.exe [options] [project.qcproj]
```

Put these options before the project or the command. They only change this run of QuickCut and do not change your saved settings.

| Option | Result |
| --- | --- |
| `--language <code>` | Uses this language until QuickCut is closed. The code is `en`, `ru`, `de` and so on, or `auto` for the language of Windows. |
| `--list-languages` | Shows all language codes that QuickCut can use, including files in the `Languages` folder. |
| `--theme <name>` | Uses the theme `light`, `dark`, `black` or `system` until QuickCut is closed. |
| `--no-gpu` | Uses only the processor: no hardware video decoding, encoding or drawing. `--no-hwaccel` and `--software` do the same. |
| `--maximized` | Starts the main window maximized. |
| `--help`, `-h` | Shows all commands and options. |
| `--version` | Shows the version of QuickCut. |

| Command | Result |
| --- | --- |
| `project.qcproj` | Opens the project. |
| `--editor [files...]` | Opens the editor with a new project and imports the listed video, audio and picture files. |
| `--mcp` | Starts the MCP server for AI agents. Refer to **Use an AI agent**. |
| `--language-template <file>` | Writes all texts of QuickCut to a file for a new language. |
| `--export-video ...` | Exports files to a video without a window. Refer to **Export from the command line**. |
| `--probe <file> [report]` | Writes the format of a video, audio or image file. |
| `--hwcaps [report]` | Tests the graphics card and the hardware acceleration of FFmpeg. |

For example, this command opens a project in Russian, with the light theme and without the graphics card:

```
QuickCut.exe --language ru --theme light --no-gpu "C:\Videos\My project.qcproj"
```

## Export from the command line

```
QuickCut.exe --export-video result.mp4 --codec h264 --quality high first.mp4 second.mp4
```

This command joins the files in the given sequence. It does not open a window. Put `--no-gpu` before `--export-video` to use the processor only.

## License

You can use, change and share QuickCut for free. You must not sell it. You can earn money with the videos that you make. Read [LICENSE.txt](LICENSE.txt).

The user interface library [LightWinUI3CPP](https://github.com/Cranch-fur/LightWinUI3CPP) has the GNU General Public License 3.0. A special permission lets QuickCut and its modified versions use it. If you publish a version of QuickCut, also supply the source code of this library, with your changes.

The parts from other companies have their own licenses. Read [THIRD-PARTY.txt](THIRD-PARTY.txt). Obey the NVIDIA license before you publish a version that contains DLSS.
