# Command Line

When no command is given, VPX starts in the frontend mode (see [Frontend.md](Frontend.md)).

VPX supports the following command line options:

| Command | Description |
| --- | - |
| -h, -help, -? | Displays the following info |
| -v                     | Displays the version |
| -UnregServer   | Unregister VP functions (Windows editor build only) |
| -RegServer     | Register VP functions (Windows editor build only) |
| | |
| -Minimized               | Deprecated. With -Play: debugger disabled |
| -ExtMinimized            | Deprecated, no effect: silently ignored |
| | |
| -LessCPUthreads          | Limit the amount of parallel execution |
| -PrefPath [path]         | Use a custom preferences path instead of default |
| | |
| -Edit [opt filename]     | Start the table editor (the Win32 editor on Windows editor builds, the live editor elsewhere), optionally loading the given file. If loading fails, the editor starts as if no file was given |
| -WinEdit [opt filename]  | Start the Win32 editor, optionally loading the given file (Windows editor build only) |
| -LiveEdit [opt filename] | Start in live editor mode. If a filename is provided, loads it as the table to edit |
| -Play [filename]         | Load and play file |
| | |
| -PovEdit [filename]      | Load and run file in live editing mode, then export new pov on exit |
| -Pov [filename]          | Load, export pov and close |
| | |
| -Audit [filename]        | Audit the table |
| | |
| -ExtractVBS [filename]   | Load, export table script and close |
| | |
| -Convert [source path] [target path] | Convert a table between the .vpx and VPZ pack formats and close (a folder target selects folder pack mode) |
| | |
| -Ini [filename]          | Use a custom settings file instead of loading it from the default location |
| -TableIni [filename]     | Use a custom table settings file. This option is only available in conjunction with a command which specifies a table filename like Play, Edit,... |
| | |
| -CaptureAttract [n frames] [framerate] [filename] [noloop] | Capture n attract frames of the given table into a 'Capture' folder, skipping startup, at the given framerate, with loop pattern detection and truncation (unless 'noloop' is specified) |
| -CaptureAttract [spec.json] | Capture the attract medias described by a JSON capture specification (see below) |
| -HeadlessSim [spec.json] | Run a display-less simulation session from a JSON specification and emit `VPXSIM {json}` protocol lines (see [HeadlessSim.md](HeadlessSim.md)) |
| | |
| -TournamentFile [table filename] [tournament filename] | Load a table and tournament file and convert to .png |
| | |
| -c1 [customparam] .. -c9 [customparam]   | Custom user parameters that can be accessed in the script via GetCustomParam(X) |

## Capture specification

`-CaptureAttract spec.json` runs a capture described by a JSON file (comments allowed). Relative paths are
relative to the specification file. This is what the frontend media capture uses.

```json
{
  "version": 1,
  "table": "Tables/MyTable.vpx",
  "mode": "video",
  "startupWaitSeconds": 30,
  "playfieldViewMode": "cabinet",
  "video": { "fps": 30, "maxFrames": 900, "trimToLoop": true, "output": "f4v", "crf": 20, "preset": "medium" },
  "displays": [
    { "id": "playfield", "width": 1080, "height": 1920, "file": "medias/(Playfield) MyTable.f4v" },
    { "id": "backglass", "file": "medias/(Backglass) MyTable.f4v" }
  ]
}
```

| Key | Description |
| --- | --- |
| version | Must be 1 |
| table | Table file to capture |
| mode | `video` (default) or `still` |
| startupWaitSeconds | Seconds of attract mode simulated before the capture starts, 0 to 300 (default 30) |
| playfieldViewMode | `system` (system play mode, default), `desktop`, `cabinet` or `fullSingleScreen` |
| hide | Render the captured outputs in hidden windows (default false) |
| skipEmptyAncillaryDisplays | Skip the backglass, score view and topper when the table renders nothing on them (default false) |
| progressEvents | Write the progress and the result as `VPXCAPTURE {json}` lines on the standard output: `progress` (phase, frame, total), then `done` (outputs with display, path and size) or `error` (message) |
| workDir | Folder for the intermediate frames of video encoding, deleted afterwards (default: the folder of the output file) |
| video.fps | Frames per second, 1 to 120 (default 30) |
| video.maxFrames | Maximum number of frames, 1 to 36000 (default 900) |
| video.trimToLoop | Cut the video at the first detected loop of the attract mode (default true) |
| video.output | `f4v` (H.264 video in the display's `file`) or `qoi-sequence` (default: QOI images named after the display's `sequencePrefix`) |
| video.crf, video.preset | x264 constant rate factor (0 to 51, default 20) and preset (`ultrafast` to `veryslow`, default `medium`) |
| displays | Captured displays, each at most once: `id` (`playfield`, `backglass`, `scoreview` or `topper`), `width` and `height` (both or none, 0 = output size), and the output: `file` (`.webp` for stills, `.f4v` for f4v videos) or `sequencePrefix` (qoi-sequence). Displays that are not listed are disabled |

The legacy form `-CaptureAttract [n frames] [framerate] [filename] [noloop]` captures the playfield, and the backglass when it is
shown, as QOI image sequences into a 'Capture' folder next to the table.

## Headless simulation specification

Run `-HeadlessSim spec.json` to simulate a table without opening the player window. The JSON
specification selects a table and can schedule inputs, create balls, run scripts and request
snapshots. Relative paths are resolved from the specification's directory.

VPX writes `VPXSIM` event lines to standard output and optionally to a file. See
[Headless simulation](HeadlessSim.md) for an example, the specification format, the
`VPXSim` script bridge, output fields and exit codes.
