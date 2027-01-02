# Headless simulation (`-HeadlessSim`)

Run a table's physics, timers and scripts on a virtual clock without opening a window or starting
the renderer or audio devices. Use this mode to test table logic, replay inputs and inspect how
balls, flippers and lights change over time. For screenshots, use `-CaptureAttract`.

## Run a simulation

Save the following as `sim.json` next to your table. Replace `table.vpx` with the table's filename,
then run the VPX executable with `-HeadlessSim sim.json`.

```json
{
  "version": 1,
  "table": "table.vpx",
  "simulation": {
    "durationMs": 2000,
    "frameMs": 10,
    "seed": 1
  },
  "actions": [
    { "atMs": 500, "type": "input", "action": "LeftFlipper", "state": true },
    { "atMs": 600, "type": "input", "action": "LeftFlipper", "state": false },
    { "atMs": 650, "type": "snapshot", "full": true }
  ],
  "sampling": {
    "everyMs": 100,
    "include": ["balls", "flippers", "lights", "script"]
  },
  "output": "sim.jsonl"
}
```

This example holds the left flipper for 100 ms and requests a full snapshot 50 ms after release.
The table script determines how the flipper responds to the input.

## Files and settings

The specification requires `version` (currently `1`) and `table`. JSON comments are allowed.
VPX resolves relative paths from the directory containing the specification.

| Optional field | Purpose |
| --- | --- |
| `ini` | Application settings file. An explicit `-Ini` command line argument takes precedence. |
| `tableIni` | Overrides the table settings file. |
| `scripts` | Array of script files to append to the table script in the order listed. |
| `output` | Writes a copy of the protocol lines to this file, replacing any previous contents. Use a separate file from the specification, table, settings and scripts. |

## Timing and limits

| Field in `simulation` | Default | Behavior |
| --- | --- | --- |
| `durationMs` | `10000` | Run length in milliseconds, up to one hour. |
| `frameMs` | `16.6667` | Time between frame callbacks, up to 1000 ms. |
| `physicsStepMs` | `1` | Physics uses a fixed 1 ms step. Other values are rejected. |
| `seed` | `1` | Seed for the engine's random number generator. |
| `scriptTimeoutMs` | `1000` | Watchdog timeout for a synchronous script call. |
| `stopOnScriptError` | `true` | Set to `false` to keep running after ordinary script errors. Timeouts still stop the run. |
| `plugins` | `[]` | Only an empty list is supported. Tables that require controller or plugin services may fail to run. |

Avoid modal prompts such as `MsgBox` in table and driver scripts. Headless mode does not dismiss them.

Actions and samples between frame boundaries advance physics without firing extra frame timers.
A partial frame at the end of the run counts once. The `frame` field in a snapshot and the
`frames` field in the final summary both count completed frames.

## Actions

Each entry in `actions` has a `type` and an `atMs` time between zero and `durationMs`, inclusive.
VPX runs actions in time order and preserves their order in the array when times match.
Actions at zero run before the initial snapshot. Actions at the end run before the final snapshot.

| Type | Fields |
| --- | --- |
| `input` | Set `action` to an input name such as `LeftFlipper`. Use `state: true` to press and `state: false` to release. |
| `ball.create` | Set position with `x`, `y`, `z`, velocity with `vx`, `vy`, `vz`, and ball properties with `radius` and `mass`. |
| `script.call` | Call a script procedure by `name`. The optional `args` array accepts strings, numbers, booleans and null. |
| `script.eval` | Execute VBScript supplied in `code`. |
| `snapshot` | Request an extra state record. Use `"full": true` to include all selected state. |

## Script bridge

Table scripts and additional scripts can use the `VPXSim` object during a headless run.

```vbscript
VPXSim.SetState "score", 42
VPXSim.Emit "target_hit", 1
```

`SetState` stores a key and value for subsequent snapshots in the `script` group.
`Emit` produces a `marker` event. Both methods convert values to strings.
Use `VPXSim.Abort "reason"` to stop the simulation and report the reason in the final summary.

## Sampling and output

Set `sampling.everyMs` to the interval between periodic snapshots (default 100 ms).
Omit `sampling.include` or supply an empty array to select all four state groups.
To select a subset, list each desired group once.

- `balls` includes ball IDs, positions and velocities.
- `flippers` includes angles and coil state.
- `lights` includes runtime state, intensity and filament temperature.
- `script` includes values recorded with `VPXSim.SetState`.

Add `collisions` to the list to receive separate `collision` and `contact` events.
Unknown and duplicate entries are rejected.

VPX writes one line per event to standard output and optionally to `output`.
Read lines beginning with `VPXSIM ` and parse the rest of each line as JSON.
For example, a script marker can appear as follows.

```text
VPXSIM {"protocol":"vpxsim/1","seq":4,"tMs":160,"event":"marker","name":"target_hit","value":"1"}
```

Use `seq` to order events and `tMs` for simulated time in milliseconds.
A successful run begins with `start` and `ready`. The initial and final `state` records are full
snapshots. Periodic snapshots report changed flippers and lights under `changed` and include
the current ball and script state when selected. Actions produce `action` records, and script
calls can also produce an `action_result`. Script errors produce `script_error` records.

The final `done` record reports the completion reason and exit code. Runs are limited to
10,000,000 frames and 200,000 regular events.

| Exit code | Meaning |
| --- | --- |
| `0` | Simulation completed. |
| `1` | Runtime or action failure, stopping script error, or explicit abort. |
| `2` | Invalid specification, table or configuration. |
| `3` | Frame limit, event limit or script timeout. |
