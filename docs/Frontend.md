# Mini Frontend

VPX can start into a lightweight, gamepad/cabinet/touch friendly frontend instead of the editors. It
runs inside the player (a session on an empty table), so it benefits from the same renderer, input
and plugin infrastructure as playing a table.

The frontend is the default command: starting VPX without any command line option launches it.

The frontend scans the folders listed in the `Frontend.TableFolders` setting for `.vpx` tables, `.vpz`
packs and VPZ folder packs, then presents them as a table wheel. Large collections stay responsive through
a private scan cache (`table-catalog.cache` in the preferences folder): startup first shows the previous
scan snapshot, then an asynchronous scan publishes newly discovered tables in batches, reuses unchanged
sidecar/media details using filesystem stamps, and reconciles the catalog at the end so deleted or moved
tables disappear. Table folders are watched while the frontend runs (with a low-frequency fallback where
OS notifications are unavailable), debounced, and rescanned incrementally after user changes. Completed
scans also maintain the per-table texture caches below the scanned folders: stale cache folders can be
discarded, and retention can be limited to the most recently played tables. Only folders holding
nothing but VPX cache files (`used_textures.xml`, `last_played`, `textures/`) are removed. The cached
catalog is therefore never treated as authoritative: launch/edit actions validate that the table
still exists, stale media fail gracefully, and metadata is reread before being written back (see
[FileLayout.md](FileLayout.md) for the conventions, e.g. `(Wheel)`, `(Playfield)`, `(Backglass)`,
`(Topper)`, `(GameInfo)` media files).

## Media

Each `medias` slot accepts a still image (`.png`, `.jpg`, `.webp`, ...), an animated image (`.apng`,
or a `.png` carrying APNG animation chunks) or a video (`.mp4`, `.mkv`, `.webm`, `.avi`, `.mov`,
`.mpg`, `.mpeg`, `.m4v`, `.f4v`, `.wmv`, `.flv`). Videos and animated images are decoded through the
shared media service (FFmpeg runtime libraries, lazily loaded on Windows) and play muted on a loop:
a `(Wheel) table.mp4` animates its wheel cell, a `(Backglass)` video plays on the preview pane and
on the cabinet's backglass window, and so on. When a media type has both a still image and an
animated media, the animated one is selected. Decoding starts when the media becomes visible and is
paused when it scrolls out of view; sessions that stay unused are closed.

The `(Audio)` and `(AudioLaunch)` slots accept an audio file (`.mp3`, `.ogg`, `.opus`, `.wav`,
`.flac`), played on the backglass sound device at the backglass volume scaled by
`Frontend.TableAudioVolume`. With `Frontend.TableAudio` enabled, the selected table's `(Audio)` media
loops once the selection has been still for a moment; it stops when the selection changes, while a menu
is open and when a table is launched. With `Frontend.LaunchAudio` enabled, the `(AudioLaunch)` media
plays once when a table is launched.

## Settings

| Setting | Description |
| --- | --- |
| Frontend.TableFolders | Semicolon separated list of root folders recursively scanned for tables |
| Frontend.SetupDone | Set when the startup wizard is finished or dismissed with 'Don't ask again': it is not auto opened anymore |
| Frontend.DisplaySignature | Reserved, currently unused |
| Frontend.Theme | Name of the theme used to lay out the frontend (empty = first theme found) |
| Frontend.ThemeFolders | Semicolon separated list of root folders scanned for theme subfolders |
| Frontend.CacheDiscardStale | Delete per-table cache folders whose table no longer exists in the scanned folders (default enabled) |
| Frontend.TextureCacheLimit | Number of most recently played tables whose texture cache is kept: None, 1, 2, 5, 10, 25, 50 or Unlimited (default) |
| Frontend.JukeboxIdleDelay | Seconds without meaningful frontend input before jukebox mode starts; 0 disables it (default 120) |
| Frontend.JukeboxTablePeriod | Seconds each table is shown before jukebox mode advances to the next random table (default 10) |
| Frontend.JukeboxHideOverlays | Hide the theme overlay media and the bottom input hint bar while jukebox mode is active (default enabled) |
| Frontend.TableAudio | Play the selected table's `(Audio)` media while browsing (default enabled) |
| Frontend.TableAudioVolume | Volume of the table audio medias in percent of the backglass volume (default 100) |
| Frontend.LaunchAudio | Play a table's `(AudioLaunch)` media when it is launched (default enabled) |
| Frontend.NavFilter | Filter applied to the displayed tables: 0 = none (default), 1 = favorites only, 2 = by tag, 3 = by manufacturer, 4 = by year |
| Frontend.NavFilterValue | Value of the table filter: the tag, the manufacturer, or the decade start year (e.g. `1990`) depending on the filter type |
| Frontend.NavSort | Sort key of the displayed tables: 0 = title (default), 1 = year, 2 = manufacturer, 3 = last played, 4 = play count |
| Frontend.NavSortAscending | Sort tables in ascending order of the sort key (default enabled) |

## Navigation

The table catalog (media panes and wheel) is the frontend's base view: the wheel is navigated with
the flipper buttons, the UI navigation actions, the arrow keys or by dragging/tapping on touch
devices — holding a navigation direction scrolls continuously, the speed ramping up over time. The
selected wheel position is stored in `Frontend.LastTable`, so quitting and restarting the frontend
or the application returns to the same table when it is still present in the scanned folders. The
in-game UI desktop chrome opens on top of it — with the same top tab bar, category rail and bottom
hint bar as the pause menu of a play session — through the in-game UI toggle action or Confirm
(Start button, Enter/Space) on the wheel. It lands on the **Table** view, the page proposing the
actions on the selected table; selecting **Games** closes it back to the wheel. Escape (the exit
button) first steps back out of the frontend's own modals, then quits the application like the
chrome's **Quit** tab. The launch ball button plays the selected table directly.

The chrome's top bar offers:

- **Games**: back to the table catalog (the base view).
- **Table**: the actions on the selected catalog entry (see below).
- **Settings**: the engine settings pages (display, audio, input, ..., including the frontend themes
  page).
- **Plugins**: the plugin settings.
- **About**: the system information page.
- **Quit**: terminates the application.

The Table view offers:

- **Play**: launches the selected table. Leaving the table comes back to the frontend.
- **Edit in live editor**: opens the table in the live editor.
- **Table Info**: a page editing the table's `.info` metadata (title, description, manufacturer,
  year, authors) and its user fields (rating, favorite, tags).
- **Manage Media**: a page listing the discovered media of the table, with deletion (confirmed by a
  second press; a file shared by the loose tables of a folder is flagged as such).
- **Rescan tables**: scans the table folders again.
- **Enter VR** / **Exit VR**: only on XR builds, when a headset is detected / a VR frontend session is
  running.

## Filtering and sorting

The **Table Navigation** page (at the end of the Table section, after Manage Media) controls which tables the
wheel displays and in which order; both settings are applied live and persist across sessions.

The filter (`Frontend.NavFilter`) is one of: no filter (default), favorites only, tables carrying a
chosen tag, tables of a chosen manufacturer, or tables of a chosen decade. The tag, manufacturer and
decade values are picked from the ones actually present in the catalog, deduplicated case
insensitively; the chosen value is stored in `Frontend.NavFilterValue` (the decade start year for
the year filter, e.g. `1990`). A filter value that matches nothing shows an empty wheel — the filter
is applied as configured and can be changed back from the same page. Since metadata loads
progressively during the scan, newly scanned or updated tables may appear in a filtered view a
moment after startup, once their details arrive.

The sort (`Frontend.NavSort`) is by title (default), year, manufacturer, last played or play count,
ascending or descending (`Frontend.NavSortAscending`, default ascending). Last played and play count
use the engine-maintained play statistics; never-played tables order as the lowest value (first
ascending, last descending). Ties always fall back to the title. Filtering and sorting apply to
everything built on the table list: the wheel, the letter jump and jukebox mode. The magna button
jump generalizes to the active sort key: with the title sort it keeps jumping between letter
groups, with the other sorts it jumps between the groups sharing the same key value (same year,
same manufacturer, same play date or same play count).

## Jukebox mode

Jukebox mode is an attract mode for the base table wheel. When `Frontend.JukeboxIdleDelay` is nonzero
and at least two tables carry displayable media in the filtered view, the frontend enters it after
the configured number of seconds without meaningful input. Meaningful input includes buttons and keys, cabinet actions,
clicks/taps, drags and wheel or touch scrolling; merely moving the mouse or a VR pointer does not
count. The mode does not start while a menu is open or a table is loading.

Entering jukebox mode immediately selects another table, then advances once every
`Frontend.JukeboxTablePeriod` seconds. Rotation only changes the wheel selection: it never launches or
edits a table. Only tables with at least one of the medias shown in the theme regions (playfield,
backglass or instruction card) are visited; media-less tables are skipped since they would leave the
screen empty. Tables are visited through a shuffled order, so no table repeats before the others have
been shown. The order is kept in memory across jukebox entry/exit during one frontend session and is
rebuilt when the catalog size changes; when re-entering after manual navigation, rotation continues
after the currently selected table. The final jukebox selection is written back to `Frontend.LastTable`
when the mode exits. The wheel cells are not rendered while the mode is active: no table wheel art,
wheel-empty placeholder or title text is drawn, and wheel art is neither decoded nor prefetched.

The first meaningful input while jukebox mode is active only exits the mode and does not perform its
normal action. If `Frontend.JukeboxHideOverlays` is enabled, the theme overlay media and the bottom
input hint bar are hidden while the mode is active; notifications and performance overlays are not
affected.

## Presentations

The layout is chosen automatically from the `Player.BGSet` setting and the display:

- **Cabinet** (`Player.BGSet` = cabinet): the playfield window shows the frontend, the other displays
  (backglass, score view, topper) receive the selected table's media through the ancillary renderer
  broadcast used by plugins.
- **Desktop**: playfield media in the center, backglass media on the top left, table informations on
  the top right, the wheel at the bottom.
- **Full Single Screen / mobile** (`Player.BGSet` = FSS, or a portrait display): backglass media above
  the projected playfield media, wheel at the bottom, touch drag navigation.
- **XR** (builds with OpenXR support): when a VR session can run, a VR toggle button is shown at the
  center of the wheel screen; pressing it, selecting *Enter VR*, or pressing the stereo selection
  action restarts the frontend inside the headset. The frontend is submitted as a head locked quad
  layer, so the whole UI (media, wheel, menus) is available in VR. Playing a table from the XR
  frontend stays in VR, and leaving the table returns to the XR frontend. *Exit VR* or the stereo
  selection action returns to the desktop frontend.

## Themes

The frontend layout can be themed. A theme is a folder containing media files named after the
aspect ratio they target, for example `layout-21x9.webp` for a 21:9 display or `layout-9x16.webp`
for a portrait one:

- `layout-AR.<img>` (required): a color keyed **still image** map that defines where each UI part
  is rendered. The image is read on load and each colored shape is turned into a zone:
  - RGB 0,255,0 (green): playfield preview (min/max rectangle)
  - RGB 0,0,255 (blue): backglass preview (min/max rectangle)
  - RGB 0,255,255 (cyan): instruction card preview (min/max rectangle)
  - RGB 255,0,255 (magenta) and RGB 255,255,255 (white): reserved zones (the top and bottom chrome
    bars are drawn at the display's edges and do not use theme zones)
  - RGB 255,0,0 (red): table wheel lower and upper bounds, scanned from left to right by column
    (missing columns are interpolated from their neighbours)
  - RGB 255,255,0 (yellow): table information pane (title, manufacturer, year, play statistics)
  - the zone colors are the vertices of the RGB cube (except black): they stay correctly
    identified even on lossy formats like webp; transparent pixels and any other color are
    ignored, so theme creators can use them as layout helpers

  Zones that are absent from the map simply hide the corresponding UI part.
- `underlay-AR.<img|video>` (optional): drawn under the media and UI parts.
- `overlay-AR.<img|video>` (optional): drawn over everything.
- `wheel-empty-AR.<img|video>` (optional): placeholder drawn in wheel cells for tables without
  wheel or playfield media, with the table name overlaid on several lines.

Files without an aspect ratio suffix (`layout.webp`, ...) are accepted as a universal fallback.
Underlay, overlay and wheel-empty accept the same still image formats as `layout` plus animated
medias (videos like `.mp4`, animated images like `.apng`), which play on a loop like the table
medias.
When several aspect ratio variants exist, the frontend picks the closest one that is at least as
wide as the display (the closest bigger match); if none fits, the widest available variant is used.
The selected images are fit on the display height and centered, cropping the sides as needed.

Themes are discovered as subfolders of:

- the application's `assets/frontend` folder, which ships the bundled `base` theme;
- each root folder listed in `Frontend.ThemeFolders`.

The active theme is selected by its folder name in `Frontend.Theme`; an empty value picks the first
theme found. Both can be managed from the frontend's *Settings > Frontend Settings* page, which lists
the discovered themes and lets the user edit the list of theme folders. When no usable theme is found,
a default layout matching the presentation (desktop, cabinet or FSS) is generated, so the frontend
always renders through the theme code path.

## Command line

See [Command Line.md](Command%20Line.md). In short: the frontend is started when no command is
given, `-LiveEdit` starts the live editor and `-Edit` starts the table editor (the Windows editor
on Windows editor builds, the live editor elsewhere).
