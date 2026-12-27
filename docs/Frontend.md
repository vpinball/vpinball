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
`(ScoreView)`, `(Topper)`, `(GameInfo)` media files).

## Media

Media types are open-ended: every `(Type) name.ext` file found in a `medias` folder defines a
media slot, looked up case-insensitively. Each non-audio `medias` slot accepts a still image
(`.png`, `.jpg`, `.webp`, ...), an animated image (`.apng`,
or a `.png` carrying APNG animation chunks) or a video (`.mp4`, `.mkv`, `.webm`, `.avi`, `.mov`,
`.mpg`, `.mpeg`, `.m4v`, `.f4v`, `.wmv`, `.flv`). Videos and animated images are decoded through the
shared media service (FFmpeg runtime libraries, lazily loaded on Windows) and play muted on a loop:
a `(Wheel) table.mp4` animates its wheel cell, and a `(Backglass)` or `(ScoreView)` video plays
wherever the active theme references that media type (preview pane, ancillary window, and so on).
When a media type has both a still image and an animated media, the animated one is
selected. Decoding starts when the media becomes visible and is
paused when it scrolls out of view; sessions that stay unused are closed.

Ancillary outputs configured as embedded in the playfield are not composited while browsing the
frontend, since the frontend owns the playfield window. They can still be configured from the display
settings, where a test card previews their area, and become active when playing a table. Separate
ancillary windows render the elements assigned to them by the active theme while browsing.

Media types whose names begin with `Audio` are sound medias and accept an audio file (`.mp3`,
`.ogg`, `.opus`, `.wav`, `.flac`), played on the backglass sound device at the backglass volume
scaled by `Frontend.TableAudioVolume`. With `Frontend.TableAudio` enabled, the selected table's
`(Audio)` media loops once the selection has been still for a moment; it stops when the selection changes, while a menu
is open and when a table is launched. With `Frontend.LaunchAudio` enabled, the `(AudioLaunch)` media
plays once when a table is launched.

## Media capture

The frontend can capture the medias of a table by running it in attract mode:

- 'Capture media' in the table menu or in the media manager captures the selected table
- 'Capture all missing medias' in the 'Media capture' section of the frontend settings captures, for every
  table of the catalog, the enabled displays that do not have a media of their type yet (any format). The
  entry shows the number of captures and an estimated duration (startup wait and capture length, table
  loading and encoding come on top)

Each enabled display (playfield, backglass, score view, topper) gives a video (H.264, `.f4v`) or a still
image (`.webp`), depending on `Frontend.CaptureMode`, written to the table's `medias` folder (created if
needed) as `(Playfield) table.f4v`, `(Backglass) table.f4v`, `(ScoreView) table.f4v` and `(Topper) table.f4v`
(`.webp` for stills), replacing an existing file of the same name. A display on which the table renders nothing (e.g. no
backglass) is skipped.

The table is loaded and runs its attract mode without sound, VR or stereo, with its outputs rendered in
hidden windows (desktop) or offscreen (mobile and single screen platforms), while a progress screen is
shown. Recording starts after `Frontend.CaptureStartupWait` seconds of simulated attract mode, and videos
end after `Frontend.CaptureVideoLength` seconds, or earlier when a loop of the attract mode is detected.
The 'Exit Game' action cancels the capture (and the rest of a batch). The frontend then shows the new medias.

## Settings

| Setting | Description |
| --- | --- |
| Frontend.TableFolders | Semicolon separated list of root folders recursively scanned for tables |
| Frontend.SetupDone | Set when the startup wizard is finished or dismissed with 'Don't ask again': it is not auto opened anymore |
| Frontend.DisplaySignature | Reserved, currently unused |
| Frontend.Theme | Name of the theme used to lay out the frontend (empty = the `base` theme) |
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
| Frontend.CaptureMode | Type of captured medias: 0 = video (default), 1 = still image |
| Frontend.CaptureStartupWait | Seconds of attract mode simulated before the capture starts, 0 to 300 (default 30) |
| Frontend.CaptureVideoLength | Maximum video length in seconds, 1 to 300 (default 30); attract loop detection may make it shorter |
| Frontend.CaptureVideoFPS | Frames per second of captured videos, 1 to 120 (default 30) |
| Frontend.CaptureVideoCRF | x264 constant rate factor, 0 to 51 (default 20): lower is higher quality and larger files |
| Frontend.CaptureVideoPreset | x264 preset, from 0 = ultrafast to 8 = veryslow (default 5 = medium): slower presets compress better |
| Frontend.CapturePlayfieldViewMode | Playfield view mode of the captures: 0 = system play mode, 1 = desktop, 2 = cabinet (default), 3 = full single screen |
| Frontend.CapturePlayfieldEnabled | Capture the playfield (default enabled) |
| Frontend.CaptureBackglassEnabled, Frontend.CaptureScoreViewEnabled, Frontend.CaptureTopperEnabled | Capture the backglass, the score view, the topper (default disabled) |
| Frontend.Capture[Display]Width, Frontend.Capture[Display]Height | Capture size in pixels of each display (Playfield, Backglass, ScoreView, Topper), 0 = the current output size (default) |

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
when the mode exits. While the mode is active, the theme layout is filtered through its explicit
`attract` annotations: only elements authored with `attract: true` are drawn. The bundled themes show
the table medias but hide their table informations, filename, wheel and wheel-guide overlay, so no wheel
art is decoded or prefetched; a theme may keep its wheel visible by authoring `attract: true` on it.

The first meaningful input while jukebox mode is active only exits the mode and does not perform its
normal action. If `Frontend.JukeboxHideOverlays` is enabled, the theme overlay media and the bottom
input hint bar are hidden while the mode is active; notifications and performance overlays are not
affected.

## Presentations

The layout is chosen automatically from the `Player.BGSet` setting and the display:

- **Cabinet** (`Player.BGSet` = cabinet): the playfield window shows the frontend, and the other
  displays (backglass, score view, topper) are rendered from the elements the theme assigns to them.
  The bundled themes reproduce the cabinet default by filling each ancillary display with the
  selected table's media of the matching type.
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

The frontend layout can be themed. A theme is a folder containing a `layout.yaml` description
file (with per aspect ratio variants like `layout-21x9.yaml` for a 21:9 display or
`layout-9x16.yaml` for a portrait one) plus the media and font files it references.

The layout is a simple YAML document listing the elements to draw, in order (later elements
draw on top). There is no implicit backdrop: a blurred background is authored as a media element
like the other graphics, usually as the first element. Elements are positioned on a normalized
design canvas: coordinates are fractions of the canvas with a top left origin. On the playfield
output, the canvas aspect ratio is the one encoded in the layout file name suffix (the exact
display aspect for the unsuffixed `layout.yaml` fallback), and the canvas is fit on the display
height and center cropped on width.

Every element belongs to one output through its optional `display` field: `Playfield` (the default),
`Backglass`, `ScoreView` or `Topper`. Each output has its own normalized coordinate system and
selects the aspect-ratio layout variant matching its own dimensions. Outputs with different aspect
ratios therefore read their elements from different variant files, so a theme using variants authors
the ancillary elements in each file whose output must show them. Since ancillary outputs have highly
variable shapes (backglass screens, wide DMDs, toppers), their coordinate system always uses the exact
output aspect: the variant chooses the arrangement, but `[0, 0, 1, 1]` always covers the whole output
without letterboxing or canvas cropping. Elements assigned to the
backglass, score view or topper are rendered on these ancillary outputs without input interaction:
their table information, media playback and navigation state follow the frontend, but they do not
capture keyboard, mouse or touch input. A valid layout whose elements are all assigned elsewhere
leaves the playfield empty, and an ancillary output without any assigned element stays empty.

The document looks like:

```yaml
elements:
  - type: media
    rect: [0.0, 0.0, 1.0, 1.0]
    attract: true
    source: table-type:Backglass
    fit: cover
    blur: true
  - type: media
    rect: [0.382, 0.0, 0.236, 1.0]
    attract: true
    source: table-type:Playfield
    rotation: auto
    start-trigger: show
    stop-trigger: none
  - type: text
    rect: [0.628, 0.081, 0.235, 0.631]
    attract: false
    font: { file: myfont.ttf, size: 0.022 }
    color: [0.667, 0.667, 0.745, 0.902]
    background: [0.0, 0.0, 0.0, 0.45]
    padding: 0.009
    h1: { file: builtin:bold, scale: 1.65, color: [1, 1, 1, 1], separator: true }
    markdown: "# {title}\n{manufacturer}{#year}{#manufacturer} {/manufacturer}({year}){/year}"
  - type: wheel
    rect: [0.0, 0.642, 1.0, 0.283]
    attract: false
    band:
      - [0.0, 0.1, 0.9]
      - [0.5, 0.0, 1.0]
      - [1.0, 0.1, 0.9]
  - type: list
    rect: [0.3, 0.2, 0.4, 0.5]
    attract: false
    font: 0.03
  - type: media
    display: Backglass
    rect: [0.0, 0.0, 1.0, 1.0]
    attract: true
    source: table-type:Backglass
    fit: stretch
  - type: hint-bar
    attract: true
```

All element types accept the optional boolean `attract` field and the optional `display` output
assignment described above (`Playfield` when omitted). When jukebox attract mode is
active, only elements authored with `attract: true` are drawn; elements omitting the field or setting
it to `false` are hidden. Attract visibility is therefore explicit in the theme rather than implied by
the element type: in particular, a wheel is hidden unless it opts in with `attract: true`. Themes without
attract annotations draw no layout elements in jukebox mode.

The element types are:

- `media`: a still image, animated image, video or sound. Visual medias are drawn in the element
  rectangle; audio medias have no visual representation and may omit it. Its fields are:
  - `rect` (required for visual medias): `[x, y, width, height]` in canvas fractions
  - `source` (required): `theme-file:filename` for a file of the theme folder, or
    `table-type:typename` for a media of the selected table. Any media type discovered by the
    table catalog may be referenced (`Playfield`, `Backglass`, `ScoreView`, `GameHelp`, `Wheel`,
    `Logo`, or a custom type); table audio files are cataloged under types whose names begin with
    `Audio`. The playfield media falls back to the backglass when the table has none
  - `fit` (optional): `contain` (default) keeps the whole media visible, letterboxed and centered;
    `cover` fills the rectangle instead, cropping the overflow; `stretch` fills the rectangle without
    preserving the media aspect (matching the legacy ancillary media behavior)
  - `blur` (optional): `true` draws a GPU-blurred variant of the media, for backdrop effects
    (default `false`). A blurred `Backglass` media falls back to the playfield when the table has
    no backglass, matching the frontend backdrop behavior
  - `rotation` (optional): a clockwise rotation in degrees, or `auto` to turn landscape
    playfield media 90 degrees when shown in a portrait rectangle
  - `start-trigger` / `stop-trigger` (optional): the events driving the visibility and playback
    of the element, a single value or a `[a, b]` list out of `show` (when the theme starts
    being displayed), `none`, `nav-left`, `nav-right` (wheel navigation steps) and
    `nav-cat-left`, `nav-cat-right` (category jumps). Hidden until a start trigger fires,
    hidden again on a stop trigger; animated medias restart playing from their beginning when
    a start trigger fires and freeze while hidden. Audio medias likewise restart from their
    beginning on each start trigger, pause while hidden, and play once rather than looping.
    The default is `show` / `none`. A navigation sound effect is for example:

    ```yaml
    - type: media
      source: theme-file:nav.ogg
      start-trigger: [nav-left, nav-right]
    ```

- `text`: markdown text drawn in its rectangle, with `{placeholder}` substitution of table
  informations: `{title}`, `{manufacturer}`, `{year}`, `{description}`, `{authors}`, `{playcount}`, `{runtime}`,
  `{last-played}`, `{rating}` and `{table-filename}`. Strings holding blanks or `#` are double
  quoted, `\n` encoding line breaks. Its fields are:
  - `rect` (required) and `markdown` (required)
  - `font` (optional): the normal text font and size, either a size shorthand or a
    `{ file: font.ttf, size: 0.03 }` mapping. The file is a `.ttf`/`.otf` file of the theme
    folder, `builtin:regular` or `builtin:bold`; sizes are fractions of the canvas height
  - `color` (optional): the normal text color as normalized `[r, g, b]` or `[r, g, b, a]` floats
  - `background` (optional): a plain rectangle drawn behind the text, as a normalized RGBA color.
    When omitted, the text pane is fully transparent
  - `padding` (optional): space between the element rectangle and the text, in fractions of the
    canvas height (like font sizes). It is either a scalar applied to all sides, `[x, y]`, or
    `[left, top, right, bottom]`
  - `emphasis`, `strong`, `h1`, `h2`, `h3` and `link` (optional): style overrides of the
    corresponding markdown roles, written as flow mappings. Their properties are `file` (a theme
    font file, `builtin:regular` or `builtin:bold`), `scale` (relative to the element font size),
    `color`, plus `separator` for headings and `underline` for links. For example:
    `h1: { file: builtin:bold, scale: 1.65, color: [1, 1, 1, 1], separator: true }`

  Missing optional data can be hidden with conditional blocks: `{#year} ({year}){/year}` emits its
  contents only when `year` has a value. Blocks may be nested, and putting the trailing `\n` inside
  a block removes the whole line when the value is missing. For this purpose, `year`, `playcount`
  and `rating` have no value when they are zero, and `runtime` has none when no play time was
  recorded. Media availability may also drive conditional blocks: `{#media:Logo}...{/media:Logo}`
  is emitted when the selected table has a `Logo` media, `{#no-media:Logo}...{/no-media:Logo}` when
  it does not. Unknown normal placeholders are left unchanged, unknown conditional keys are treated
  as having no value, and malformed conditional blocks are left unchanged. No automatic punctuation
  or whitespace cleanup is performed

  Markdown images may reference theme or table media with `![label](theme-file:filename)` and
  `![label](table-type:typename)`. They are scaled to the available text width, preserving their
  aspect ratio: their height is part of the markdown flow and pushes the following lines down. For
  example, `{#media:Logo}![Logo](table-type:Logo)\n{/media:Logo}` inserts the table logo only when
  it exists
- `wheel`: the table wheel, unframed media cells sliding along a band. The `band` is a sequence
  of `[x, y1, y2]` control points relative to the element rectangle with a bottom left origin
  (y up): for a cell at horizontal position x, y1/y2 are the lower/upper edges its height is
  scaled to fit, linearly interpolated between the control points (which also define the cell
  elevation, curved bands raising the centered cell). Seven cells span the band by default; the band is
  written either inline (`band: [[0, 0.1, 0.9], ...]`) or as a block of `- [x, y1, y2]` lines.
  Its optional fields are:
  - `orientation`: `horizontal` (default) or `vertical`. A vertical wheel slides its cells from
    top to bottom, and its control points are `[y, x1, x2]` with a top left origin: for a cell
    at vertical position y, x1/x2 are the left/right edges its width is scaled to fit (which
    also define its horizontal position). The cell height is bounded by the cell spacing,
    scaled up where the band is wider than its narrowest control point
  - `rotation` and `pivot` (vertical wheels): lay the cells out like the spokes of a wheel.
    Each cell is turned by `rotation` degrees per step away from the selection, around a hub
    located at the horizontal position `pivot` (relative to the element rectangle, negative
    values placing it left of the rectangle) and at the height of the band center. The
    selected cell stays level at the band center, the others follow the circle around the hub
  - `cells`: the number of cells spanning the band, from 1 to 31 (default 7)
  - `unselected-alpha`: opacity of the cells away from the selection, from 0 to 1 (default 1)

  When a table has no wheel media, the `wheel-empty-AR.<img|video>` placeholder (if any) is
  drawn instead with the table name overlaid
- `list`: a vertical scrolling list of the table titles, the selection highlighted and kept
  visible, rows clickable for selection. Its fields are `rect` and `font`
- `hint-bar`: the standard bottom input hint bar, drawn full width at the display's bottom edge
  when the draw sequence reaches the item. It has no `rect`; omitting the item hides the bar

The `font` of text and list elements is either a size or a `{ file: name.ttf, size: 0.03 }`
mapping, the file being a ttf/otf font of the theme folder (the built-in UI font when empty)
and the size a fraction of the canvas height. Text elements additionally accept the reserved font
names `builtin:regular` and `builtin:bold` in their main font and markdown role styles.

Markdown role properties that are omitted use the frontend defaults: emphasis/strong/link scale 1,
H1/H2/H3 scales approximately 20/13, 18/13 and 15/13, H1/H2 separators enabled, H3 separator
disabled, and link underlines enabled. Strong text and headings use `builtin:bold` unless a role
font is authored; emphasis and links inherit the element font unless overridden. Colors are normalized
RGBA floats, so `[1, 1, 1, 0.5]` is translucent white. Text currently always aligns to the top left
of its padded rectangle; backgrounds are plain rectangles without rounding or borders.

Media files accept the still image formats plus animated medias (videos like `.mp4`, animated
images like `.apng`), which play on a loop like the table medias. Audio files (`.mp3`, `.ogg`,
`.opus`, `.wav` and `.flac`) are played through the backglass output at the configured table audio
volume; playback starts when an active element resolves to a sound and restarts on each start
trigger, without looping. The dedicated `(Audio)` and `(AudioLaunch)` table medias also keep their
independent frontend playback behavior. When several aspect ratio variants exist, the frontend
picks the nearest one, preferring the wider variant on ties.

Themes are discovered as subfolders of:

- the application's `assets/frontend` folder, which ships the bundled `base` and
  `vertical-carousel` themes;
- each root folder listed in `Frontend.ThemeFolders`.

The active theme is selected by its folder name in `Frontend.Theme`; an empty or unknown
value picks the `base` theme, or the first theme found when there is no `base` theme. Both can be managed from the frontend's *Settings > Frontend Settings* page, which lists
the discovered themes and lets the user edit the list of theme folders. When no usable theme is found,
a default layout matching the presentation (desktop, cabinet or FSS) is generated, so the frontend
always renders through the theme code path. Its playfield matches the presentation, while each
ancillary output contains one full-screen media element for the matching table media type
(`table-type:Backglass`, `table-type:ScoreView` or `table-type:Topper`).

## Command line

See [Command Line.md](Command%20Line.md). In short: the frontend is started when no command is
given, `-LiveEdit` starts the live editor and `-Edit` starts the table editor (the Windows editor
on Windows editor builds, the live editor elsewhere).
