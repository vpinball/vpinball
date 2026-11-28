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
| -Minimized               | Start the windows editor in the 'invisible' minimized window mode (Windows editor build only) |
| -ExtMinimized            | Start the windows editor in the 'invisible' minimized window mode, but with enabled Pause Menu (Windows editor build only) |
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
| | |
| -TournamentFile [table filename] [tournament filename] | Load a table and tournament file and convert to .png |
| | |
| -c1 [customparam] .. -c9 [customparam]   | Custom user parameters that can be accessed in the script via GetCustomParam(X) |
