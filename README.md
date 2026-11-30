# Visual Pinball

*An open source pinball table editor and simulator.*

This project was started by Randy Davis, open sourced in 2010 and continued by the Visual Pinball development team. This is the official repository.

## Features

- Simulates pinball table physics and renders the table via [bgfx](https://bkaradzic.github.io/bgfx/overview.html) (Vulkan, Metal, DirectX 11/12, OpenGL/ES, WebGPU) (legacy DirectX 9 and OpenGL builds are working, but deprecated)
- Editor to (re-)create any kind of pinball table: old Windows UI editor, or new realtime live editor within the rendered viewport itself (via imgui)
- Built-in frontend to browse and launch tables (table wheel, medias, filters, jukebox mode, themes) for cabinet, desktop, touch and VR setups
- Table logic (and game rules) can be controlled via Visual Basic Script
- Over 1100 real/unique pinball machines from ~100 manufacturers, plus over 700 original creations were rebuilt/designed using the Visual Pinball X editor (over 3500 if one counts all released tables, incl. MODs and different variants), and even more when including its predecessor versions (Visual Pinball 9.X)
- Emulation of real pinball machines via [PinMAME](https://github.com/vpinball/pinmame) is possible via Visual Basic Script (Visual PinMAME), or via the libPinMAME-API/plugin
- Supports configurable camera views (e.g. to allow for correct display in virtual pinball cabinets)
- Support for Tablet/Touch input, Joypads, or specialized pinball controllers
- Support for Stereo3D output
- Support for Head tracking via the BAM plugin
- Support for VR/XR HMD rendering (including [PUP](https://www.nailbuster.com/wikipinup), [B2S](https://github.com/vpinball/b2s-backglass) backglass and DMD output support)
- Support for WCG/HDR rendering (for now only via the BGFX (D3D11/12) build)
- Multithreaded engine that decouples rendering from gameplay for low and stable input latency (incl. Variable Refresh Rate display support)
- Support for Windows (x64/x86 and experimental arm64), Linux (x64/arm, incl. RaspberryPi and RK3588), macOS, iOS/iPadOS, Android, Meta Quest and web browsers (WebAssembly) (the iOS and Android builds are also available via the respective app stores for free)
- Plugin system to drive/fuel all kinds of displays (DMD, backglass, etc), add custom/dynamically-changed content (PUP, Serum, FlexDMD, etc), direct output framework (DOF), alternative sound packages (altSound), sensors, and much more

## Download

All releases are available on the [releases page](https://github.com/vpinball/vpinball/releases).

## Documentation

Guides and references are listed in the [documentation index](docs/README.md).

An [unofficial wiki](https://github.com/dekay/vpinball-wiki) is currently being developed. Community contributions, suggestions, and help are welcome to improve the resource for all users.

## How to build

Build instructions are available in the [make directory README](make/README.md).

## Participate

Read through our [contribution](CONTRIBUTING.md) rules carefully before opening PRs, please.
