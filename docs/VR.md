# Virtual Reality

Visual Pinball X can render tables to a VR headset through OpenXR. This document describes how the
virtual world is fitted to your real world space, and which settings adjust it. It also explains
how to use VPX for augmented reality play.

## Table of Contents
1. [Getting started](#Getting-started)
2. [Space references](#Space-references)
3. [Augmented Reality](#Augmented-Reality)


## Getting started

VPX works with any OpenXR runtime. Pick the section for your computer and follow its steps. Always
connect the headset before starting a table.

### Windows

Use the runtime that comes with your headset: Meta Quest Link, Virtual Desktop or SteamVR. Make sure
it is set as the active OpenXR runtime (for Quest Link: Meta Horizon Link app > Settings > General >
OpenXR Runtime). Then, in VPX, set the **VR** combo of the editor toolbar to *Enabled*
(`PlayerVR.AskToTurnOn = 0`, default *Disabled*) and start a table.

### Linux

Use [WiVRn](https://github.com/WiVRn/WiVRn) to stream to a Meta Quest (or Pico) headset.

1. Install the WiVRn server, from your distribution's packages or from Flathub
   (`io.github.wivrn.wivrn`), and start it.
2. Install the WiVRn app on the headset from the Meta Store. It must be the same version as the server.
3. In the headset, open WiVRn and connect to your computer. While a headset is connected, WiVRn is
   the active OpenXR runtime, so VPX finds it automatically.
4. In VPinballX.ini, set `AskToTurnOn = 0` in the `[PlayerVR]` section and start a table.

WiVRn streams over WiFi. For a wired connection over USB, see the WiVRn documentation.

### macOS

Use [OXRSys](https://github.com/demonixis/oxrsys) to stream to a Meta Quest headset over USB. You
need macOS 14 or later and a USB-C cable.

1. Download the `OXRSys-Home+Runtime` zip and the `oxrsys-metaquest` APK from the
   [OXRSys releases](https://github.com/demonixis/oxrsys/releases).
2. On the Mac, unzip OXRSys and open **OXRSys Home**. Accept **Enable OpenXR Registration**.
3. On the headset, enable developer mode (Meta Horizon phone app), install the APK (SideQuest, or
   `adb install`), plug the headset into the Mac and accept **Allow USB debugging**.
4. In OXRSys Home, select **USB** as the transport (see below).
5. In the headset, launch OXRSys from **Library > Unknown Sources**.
6. In VPinballX.ini, set `AskToTurnOn = 0` in the `[PlayerVR]` section and start a table.

#### Making sure OXRSys uses USB

OXRSys can also stream over WiFi, where the game stutters several times per second. To make sure it
uses the cable:
- Select **USB** in OXRSys Home's transport selector. OXRSys then never falls back to WiFi.
- Each time the cable is unplugged or the Mac restarts, select **USB** again in OXRSys Home so it
  reconnects the headset over the cable.
- When it works, OXRSys Home shows **Streaming (USB)**.

For the smoothest result, also set the refresh rate to 90 Hz and turn adaptive bitrate off with a
20 Mbps bitrate in OXRSys Home.

### User interface in VR

The in-game UI ([F12]) is a panel fixed in space, operated by pointing a controller at it and clicking.
While at least one controller points at an interactive UI panel, the controllers are reserved for pointing,
clicking, and dragging on that UI; their Input Manager mappings are suspended. The mappings are used again
when no controller points at the panel. Non-interactive overlays (performance, notifications, plumb) are
rendered on the table glass.

While an interactive UI panel is shown, the VR view-positioning actions adjust the panel instead of the table:

- **Align VR view** places it upright in front of your head again and restores its default size.
- **View move keys** nudge it relative to its own orientation: left/right along the panel, up/down vertically,
  and front/back along its normal (front moves toward the viewer).
- **Align VR view using controllers** continuously positions the panel from both controller grip positions while
  the mode is enabled. The horizontal spacing of the controllers exactly defines the panel width, its height keeps
  a 16:9 ratio, and the panel stays upright. Its bottom edge floats 5 cm above the average controller height and
  30 cm away from you along the direction defined by the controller span. Disabling the mode freezes the last
  position and size.

The panel placement is not saved: hiding the UI or recentering it restores the default placement and size. Close
the interactive UI to use the same controls for table positioning again. If controller positioning is still enabled
when the UI closes, it resumes continuously positioning the table.


## Space references

The scene is rendered in 2 nested space references (used by table parts and groups, see
`PartGroupData::SpaceReference`):

- **Room**: the real world room, unscaled, matching your physical space. Room space parts (e.g. a VR
  room environment model) must be modeled at real world scale.
- **Playfield**: the simulation space: the whole anchored assembly (cabinet included), uniformly
  scaled so its lockbar matches the target lockbar width, positioned so its lockbar lands at the
  target lockbar height, and inclined by the playfield slope. This is the only space that supports
  physics; everything on it (balls, flippers, ...) is simulated in table coordinates.

![Space References](img/Space-references.svg)

### Parameter model

The transforms are computed from the *headset room positioning* (which may be imprecise) and the
*target lockbar dimensions*. All distances are in centimeters, angles in degrees.

#### Room positioning (global, auto-saved)

The room positioning corrects an imprecise headset tracking setup (tracking origin drift, wrong
floor height, or simply choosing where to stand). It shifts the whole anchored assembly — room and
cabinet together — so the feet always stay on the corrected ground plane.

- `PlayerVR.RoomYaw` — room orientation around the vertical axis.
- `PlayerVR.RoomOffsetX` / `PlayerVR.RoomOffsetY` / `PlayerVR.RoomOffsetZ` — room offset
  (lateral / front-back / up-down). `RoomOffsetZ` corrects a miscalibrated floor or lets you
  virtually stand higher or lower.

These settings are session state (they depend on the current headset calibration) and are saved back
to the application settings when a game exits.

#### Lockbar dimensions (global)

The cabinet is scaled and positioned so that its lockbar matches a *target* width and height. Each
dimension is either taken from the table file (its authored cabinet model) or overridden by your own
measurement — typically the lockbar of a real cabinet you play on:

- `PlayerVR.OverrideLockbarWidth` — when enabled, scale the cabinet so its lockbar matches
  `Player.LockbarWidth`. When disabled, the cabinet keeps its native (table authored) width, derived
  from the playfield width plus a fixed margin.
- `PlayerVR.OverrideLockbarHeight` — when enabled, position the cabinet so its lockbar stands at
  `Player.LockbarHeight` above the ground. When disabled, the cabinet stands at the table authored
  lockbar height (scaled by the cabinet scale).
- `Player.LockbarWidth` / `Player.LockbarHeight` — the custom lockbar dimensions, measured on your
  real world cabinet. These settings are also used by the (non-VR) cabinet layout preview.

### Per-table offsets (table settings)

Cabinet models may be imprecise about where the lockbar ends relative to the playfield:

- `PlayerVR.TableOffsetY` — correction for the distance between the playfield end and the lockbar
  border.
- `PlayerVR.TableOffsetZ` — correction for the glass height definition (raises or lowers the
  playfield inside the cabinet; the feet stretch to keep touching the ground).

These are saved per table, never globally.

### Adjusting while playing

When no interactive UI panel is shown, the positioning controls adjust the table and room:

- **View move keys** (numpad 8/2 for up/down by default, plus bindable front/back/left/right): nudge
  the room offset. Use them to fix small tracking drifts without leaving the table.
- **Align VR view** (numpad 5): recenters the room on your current head pose — resets room offset
  X/Y and yaw so you stand at the position defined by `Player.ScreenPlayerX` / `Player.ScreenPlayerY`
  (the desired standing position relative to the lockbar). The room offset Z is left untouched.
- **Align VR view using controllers**: hold both controllers on your physical lockbar (or where you
  want it) and enable the action. The controllers physically define the lockbar position: the room
  offset and yaw are adjusted so the virtual lockbar lands on the real one. When a custom lockbar
  width is enabled (`PlayerVR.OverrideLockbarWidth`), the horizontal distance between the two
  controllers also measures the lockbar width: `Player.LockbarWidth` is set to the measured distance
  plus `PlayerVR.ControllerCabWidthOffset`, which compensates where the controllers rest relative to
  the lockbar ends. Additional `PlayerVR.ControllerCabYOffset` / `PlayerVR.ControllerCabZOffset`
  settings let you correct the front/back and up/down placement (e.g. the distance between a
  controller stand and the lockbar, or the height of the controller tracking origin above the
  physical lockbar surface). Controller recentering never writes the lockbar height nor the override
  toggles.

### Other setup settings

- `PlayerVR.SeatedTilt` — tilts the whole cabinet toward the player for seated or reclined play
  (view only; physics are unchanged).

### Settings reference

| Setting                        | Scope   | Content                                              |
| ------------------------------ | ------- | ---------------------------------------------------- |
| `PlayerVR.RoomYaw`             | App     | Room orientation (deg)                               |
| `PlayerVR.RoomOffsetX/Y/Z`     | App     | Room offset (cm), session calibration                |
| `PlayerVR.OverrideLockbarWidth`| App     | Use custom instead of table authored lockbar width   |
| `PlayerVR.OverrideLockbarHeight`| App    | Use custom instead of table authored lockbar height  |
| `Player.LockbarWidth`          | App     | Custom lockbar width (cm)                            |
| `Player.LockbarHeight`         | App     | Custom lockbar height (cm)                           |
| `PlayerVR.TableOffsetY`        | Table   | Playfield end to lockbar distance correction (cm)    |
| `PlayerVR.TableOffsetZ`        | Table   | Glass height correction (cm)                         |
| `PlayerVR.SeatedTilt`          | App     | Seated play cabinet tilt (deg)                       |
| `PlayerVR.ControllerCabYOffset`| App     | Front/back offset for controller recenter (cm)       |
| `PlayerVR.ControllerCabZOffset`| App     | Up/down offset for controller recenter (cm)          |
| `PlayerVR.ControllerCabWidthOffset`| App | Offset added to the measured controller distance (cm)|
| `Player.ScreenPlayerX/Y`       | App     | Standing position used when recentering the view     |


## Augmented Reality

Using PCVR, VPX supports augmented reality (passthrough mode) through colorkeyed renderting. To use
it, you need a VR streamer that supports colorkeyed passthrough (for example Virtual Desktop).

To enable augmented reality:
- enable colorkeyed passthrough mode in your VR streamer application,
- define the keyed color to be full black (all channels at 0) with the lowest tolerance possible,
- in VPX's in-game UI ('VR Settings'), enable 'Color Keyed Passthrough' (`PlayerVR.UsePassthroughColor`),
- play with a table that does not cover the entire environment with a virtual room.

On headsets with native passthrough (Meta Quest, `XR_FB_passthrough`), the same setting uses the native
passthrough instead; no streamer color key is needed.


<sub><sup>[Information applicable to version 10.9.0 Beta]</sup></sub>
