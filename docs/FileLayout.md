# File Layout

Visual Pinball X started in the 2000's as a Windows only all-in-one application with a simple file layout scheme: put everything in a global folder mixing all types of assets together. The growth of the ecosystem over the years adding lots of new components and optional features, multiple front ends, cross-platform support rendered this file layout scheme obsolete, needing a bit of organization between components for smoother cooperation.


Note: for the ease of transition of existing installations, the legacy file layout is still supported but discouraged, and support will likely be dropped at some point.


## Visual Pinball X installation

Visual Pinball X installation is made of 3 parts: the application, its preferences, and the data. Each host platform defines where these parts are located:
- The main application
  - Windows: `C:\Program Files\...`
  - MacOS: `/Applications/VPinballX_BGFX.app/`
  - iOS, Android & Meta Quest: system application folder (not directly accessible)
- The settings
  - Windows: `C:\Users\xxx\AppData\Roaming\...`
  - MacOS: `/Users/xxx/Library/Application Support/VPinballX`
  - Linux: `/home/xxx/.local/share/VPinballX`
  - Android & Meta Quest: `/data/data/org.vpinball.vpinball_bgfx/files/`
  - iOS: preferences are stored in the app's Documents directory
  - Web: the browser's site storage (IndexedDB)
- The 'Tables' folder to store all table datas
  - Windows: in a user created folder inside `C:\Users\xxx\Documents\...`
  - MacOS: in a user created folder inside `/Users/xxx/Documents`
  - Android & Meta Quest: `/data/data/org.vpinball.vpinball_bgfx/files/`
  - iOS: Tables are stored in the app's Documents directory
  - Web: a table folder or file opened from the page is copied into browser memory for the session; Chrome and Edge write changes back to the opened folder when the table closes

Mobile platform notes:
- To simplify file management, VPX includes a **built-in web server** on all mobile platforms. Enable it in settings to upload tables and transfer files from any browser on the same network.
- On Android, on first launch, VPX copies required assets from the APK to the app's internal storage, typically: `/data/data/org.vpinball.vpinball_bgfx/files/assets/`
- On iOS, to provide additional user-friendly file access:
  - The Documents folder is accessible via the **Files app** on the device
  - When connected to a Mac, files can be transferred through **Finder**

Starting with VPX 10.9.0, settings are stored in a subfolder per minor version, that is to say 10.9, 10.10,... . This allows to have multiple minor versions installed on the same computer, without facing setting conflicts.

### Settings along the application (portable installation)

To keep the settings with the application instead (for example to have a whole installation on one drive), place a file named `VPinballX.ini` in the application folder: an empty file is enough. It is used as long as the preference folder has no `VPinballX.ini` (on Windows, `%AppData%\VPinballX\10.9\VPinballX.ini`): if VPX was already started before, delete that file. A settings file given on the command line (`-Ini <file>`) is always used first.

Folders in the settings (table and theme folders, part library folders, and the folder settings of the plugins like the PinMAME, PinUp Player, AltSound, Serum or DOF folders) may be given relative to the application folder, for example `TableFolders = tables` for a 'tables' folder next to the application. This keeps such an installation working when it is moved, for example on a removable drive that gets another drive letter.

## Global Settings and table overrides

Visual Pinball X is a very flexible game engine with thousands of settings allowing it to be used in a wide variety of usecases ranging from desktop computer, virtual reality, pinball cabinets, mobile phones, minipinball devices based on single chip computers,...


The settings system is based on 2 files:
- the global settings file, named 'VPinballX.ini',
- an optional table override file which is loaded and applied when playing a table, named against the table filename or containing folder (see below).

The table override file allows to tweak a few settings for playing a given table by overriding the settings defined in the global settings.

If a profile name is set (`Global/ProfileName`), `<table name><profile>.ini` (then `<folder name><profile>.ini`) takes priority over the default override file.

All the settings can be adjusted using the in-game UI, available when playing. When clicking the save button, the user is asked whether the modifications should be saved as global preferences, or as table overrides. Settings that have been overridden for the played table can be identified by a circle & dot icon in the in-game UI.

For advanced uses, it is possible to specify the global and table override ini files on the command line.


## Table's folder organization

A Visual Pinball X table may come as a single 'vpx' file, but it will usually benefit from additional companion files: table override ini file, backglass file, pupvideo folder, DMD colorization, musics,... Therefore, it is preferred to store **each table in its own folder** along its companion files.


Moreover, to simplify and unify the way things are managed between the VPX application, the core plugins and third-party components, a common file search scheme is defined, based on a **folder per table** logic. Companion files are searched following these 3 steps:
- first search along the table file, with a name matching the played table file,
- then search along the table file, with a name matching the name of the folder containing the played table file,
- finally, eventually search in a custom legacy folder (custom behavior is defined by each component).

Game-driven content (DMD colorizations, pinup videos, ...) is bound to a controller, which advertises the game it emulates with a unique id of the form `namespace::gameId` (for example `pinmame::afm_113`). To keep several controllers for the same game id from colliding, each content plugin searches its base folder under an optional intermediate namespace folder first (`base/namespace/gameId/...`), then directly (`base/gameId/...`). This applies to the `serum`, `vni` and `pupvideos` plugins: for example a `pinmame::afm_113` controller would be served by `serum/pinmame/afm_113/` before `serum/afm_113/`. The legacy `pinmame/altcolor` folder is inherently pinmame-scoped, so it is only searched for `pinmame::` games, directly as `pinmame/altcolor/gameId/...`.



The following tree is an example of this file organization:
```
Table Name (Manufacturer Year)/              <= We created a dedicated folder to hold all the files for this table
├── Table file v1.1.vpx                      <= This is the main VPX file
├── Table file v1.1.ini                      <= This file holds the table setting overrides
├── Table file v1.1.vbs                      <= For some reason, we decided to override the table script by a custom script
├── Table file v1.1.nix                      <= Nixie plugin will use this layout file if present (otherwise defaulting to its bundled layouts folder)
├── Table file v1.0.vpx                      <= For example, we decided to keep an older version for reference
├── Table Name (Manufacturer Year).directb2s <= We chose to name the backglass after the folder name, as it is shared between all table versions
├── Table Name (Manufacturer Year).info      <= This is an information file to store frontend datas, we decided to name after the folder name (not directly linked to VPX, see below)
├── Installation.txt                         <= Additional file the table authors decided to include
├── Rulesheet.pdf                            <= Additional file the table authors decided to include
├── altsound/                                <= AltSound plugin will look here for altsound files
│   └── xxx/
│       └── ...
├── autosave/                                <= Windows editor autosaves of the table
│   └── ...
├── cache/                                   <= VPX cache some informations for smoother play, in a subfolder per table file
│   │                                        (including compressed textures, used_textures.xml and the last_played usage stamp)
│   └── Table file v1.1/
│       └── ...
├── medias/                                  <= This is a common folder to store frontend files (not directly linked to VPX, see below)
│   ├── (Backglass) Table Name (Manufacturer Year).mp4
│   ├── (Playfield) Table Name (Manufacturer Year).mp4
│   ├── (Wheel) Table Name (Manufacturer Year).apng
│   └── ...
├── music/                                   <= Folder from which music are loaded when script use the PlayMusic command
│   ├── Multiball Theme.ogg
│   └── ...
├── pinmame/                                 <= PinMAME plugin will look here for rom, nvram, config, alias files, memory maps and game definitions
│   ├── roms/
│   │   ├── xxx.zip
│   │   └── yyy.zip
│   ├── nvram/
│   │   ├── xxx.nv
│   │   └── yyy.nv
│   ├── cfg/
│   │   ├── default.cfg
│   │   ├── xxx.cfg
│   │   └── yyy.cfg
│   ├── memmaps/                             <= Optional memory maps, used instead of the ones bundled with the PinMAME plugin
│   │   └── ...
│   ├── gamedefs/                            <= Optional game definitions, used instead of the ones bundled with the PinMAME plugin
│   │   └── ...
│   └── alias.txt
├── pupvideos/                               <= PinUp Player plugin will look here for pinup videos
│   └── xxx/
│       └── ...
├── scripts/                                 <= When a table loads additional script, they are searched here as well as in core script folder
│   └── ...
├── serum/                                   <= Serum plugin will look here for colorization files
│   └── xxx/
│       └── xxx.cROMc
├── Table Name.UltraDMD/                     <= Folder with FlexDMD or UltraDMD content (name is directly defined in the table script)
│   └── ...
├── user/                                    <= VPX stores values saved from script in this folder
│   └── VPReg.ini                            <= a legacy VPReg.stg is still read if present
└── vni/                                     <= VNI plugin will look here for colorization files
    └── xxx/
        ├── xxx.pal
        └── xxx.vni
```


## Zero install table deployment guidelines

When a table is added to an existing install, it may require a few steps to get it up and running. To simplify this process, the following guidelines are proposed. These are not directly linked to VPX implementation and are just guidelines for frontends that would want to use them as a reference:
- Store frontend medias in a `medias` folder, following the same naming scheme as VPX and plugins does, prepended by the media type in braces: `(Type) name.ext`. Media types are open-ended: any non-empty type name defines a media slot, looked up case-insensitively. Common media type conventions include:
  - `(Playfield)`, `(Backglass)`, `(ScoreView)`, `(Topper)`, `(Other)`, `(RealDMD)`, `(RealColorDMD)`: medias for the corresponding displays
  - `(Wheel)`, `(GameHelp)`, `(GameInfo)`, `(Loading)`, `(Logo)`: wheel image, rule card, game flyer, loading video, title logo
  - Type names beginning with `Audio`, conventionally `(Audio)` and `(AudioLaunch)`: audio when showing/loading

  Frontends may use additional custom types for their own purposes. Types beginning with `Audio` are treated as audio medias; all other types use image or video files.
- Have a common information file distributed with the table file, following the same naming scheme with a `.info` extension. This file is meant to be used by frontends as a distributed database, allowing to avoid additional installation steps when a new table is added, also allowing multiple frontends to share the same datas (for example, setup with 2 frontends with one for VR and one for desktop). The json file is read and written by frontends with a set of predefined or custom frontends fields:
  - the 'Info' field contains main static informations relating to the file/folder they apply.
  - The 'User' field contains user related informations at user/frontend discretion.
  - The 'VPX' field is written and maintained by Visual Pinball X when a table is played, and should be treated as read only by frontends. VPX only updates this field in an existing information file (named after the table file or its containing folder): it never creates the file.


The following is an example of the proposed information file format (fields could be freely added/removed):
```
{
	"Info": {
		"Title": "...",                    <= Display title
		"Description": "...",              <= Additional short description
		"Authors": ["xxx", "yyy"],         <= List of the authors
		"Manufacturer": "...",             <= Reference to the manufacturer of the real table that inspired this file, or name that the authors chose to 'brand' themselves
		"Year": 2026,                      <= Year of production of the first real table that inspired this file, or year of first sharing of this file
		"VPSId": "...",                    <= [Virtual Pinball Datasheet](https://github.com/xantari/VPS.Database/) Id if this file is referenced in this database
		"IPDBId": "...",                   <= [IPDB](https://www.ipdb.org/) Id, which gives a reference to a real table that this virtual table is linked to (recreation, inspired by, ...)
	},
	"User": {
		"Rating": 8,                       <= number between 0 (unrated) to 10
		"Favorite": 0,                     <= flag between '1' and '0'
		"LastRun": "2023-11-18T23:00:00Z", <= date of last start or undefined
		"StartCount": 58,                  <= number of start
		"RunTime": 11530,                  <= cumulated duration of running (seconds)
		"Tags": ["xx", "yy"]               <= list of user defined tags
	},
	"VPX": {
		"Version": "1.2",                  <= version of the table file that was last played
		"LastRun": "2023-11-18T23:00:00Z", <= date of last game start
		"RunCount": 58,                    <= number of game starts
		"RunTime": 11530                   <= cumulated duration of play (seconds)
	}
}
```


<sub><sup>[Information applicable to version 10.9.0 Beta]</sup></sub>
