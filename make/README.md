# How to build

## Quickstart Windows / Visual Studio 2019 (and newer) variant: dependencies are downloaded, no CMake needed

For a pre-compiled download of all external/third-party dependencies:

Download `VPinballX-10.9.0-(revision)-(SHA1)-dev-third-party-windows-(x86/x64)-(Debug/Release).zip` from [Actions](https://github.com/vpinball/vpinball/actions) of a `vpinball` run,
and extract the content to the `third-party` folder in the top directory, overwriting all existing files.

Run the `create_vs_solution.bat` from this folder here and select the Visual Studio version that will be used. This will create `.sln`/`.proj` files in the `.build/vsproject` directory.

If DirectX9 rendering / compilation is wanted, you may need to install the Microsoft DirectX SDK from 2021 (currently at [DX SDK](https://www.microsoft.com/en-us/download/details.aspx?id=6812)),
but it should also work without it.


Otherwise, using the full build system via [CMake](https://cmake.org/):

## Build tools and libraries

Depending on the platform you are on you will need to install additional build tools and libraries.

### Windows

* install Bash (e.g. [git-bash](https://gitforwindows.org/))
* install [CMake](https://cmake.org/)
* install [build tools v145 for Visual Studio](https://aka.ms/vs/stable/vs_BuildTools.exe) or the full Visual Studio 2026 package ([Community](https://visualstudio.microsoft.com/de/vs/community/) version is enough, note that VS 2019 and 2022 are also still supported)
* install [MSYS2](https://www.msys2.org/)
* optionally install the Microsoft DirectX SDK from 2021 (currently at [DX SDK](https://www.microsoft.com/en-us/download/details.aspx?id=6812)) for DirectX9 rendering / compilation support, should not be necessary.

## External dependencies

Some external dependencies are required to build Visual Pinball. To fetch and build these, we have provided a script for each platform. This script must be run from the root of project.

```bash
platforms/[platform]/external.sh
```

Note that you may need to point bash to the tools folder via `PATH`, e.g. `/c/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/MSBuild/Current/Bin`.

## Building via CMake

By default the build targets the BGFX renderer for the current host platform and architecture, so from the project root a plain configure just works:

```bash
cmake -DCMAKE_BUILD_TYPE=Release -B build
```

To build a different backend, platform or architecture, override `-DRENDERER`, `-DPLATFORM` and/or `-DARCH`:

```bash
cmake -DRENDERER=GL -DCMAKE_BUILD_TYPE=Release -B build
cmake -DPLATFORM=windows -DARCH=x86 -B build
```

* `RENDERER` is the renderer backend:
  * `BGFX` (recommended) - uses [bgfx](https://github.com/bkaradzic/bgfx) to support multiple rendering backends
  * `GL` - OpenGL
  * `DX9` - DirectX 9
* `PLATFORM` defaults to the host (`linux`, `macos`, `windows`, ...) and should match the one you used to build the external dependencies.
* `ARCH` defaults to the host (`x64`, `arm64`, ...).

All combinations — including the iOS/Android shared-library builds and the web build — are handled by the single root `CMakeLists.txt`; an unsupported combination prints the list of supported ones. The source manifests live in `make/CMakeLists_sources.txt` and the plugins in `make/CMakeLists_plugins.txt`.

### Building only the plugins

Set `-DBUILD_APP=OFF` to build the plugins without the application. Each plugin is written to `<build>/plugins/<name>/`, or to `-DPLUGINS_DIR` if set:

```bash
cmake -DBUILD_APP=OFF -DPLUGINS_DIR=/path/to/plugins -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build
```

To build specific plugins, name their targets:

```bash
cmake --build build --target PinMAMEPlugin SerumPlugin
```

### Building and running the tests

The `vpx-test` target (a doctest runner sharing the application sources, equivalent of the
MSVC `vpx-test` project) is excluded from the default build and available on windows,
windows-mingw, macos and linux:

```bash
cmake --build build --target vpx-test
```

The content of `tests/assets` is copied to a `test-assets` folder next to the executable.
Run it from there; tests tagged `[render]` need a GPU/display, the rest are headless:

```bash
./build/vpx-test --test-case-exclude="*[render]*"
```

* A relative `PLUGINS_DIR` is resolved against the build directory.
* `PLUGINS_DIR` is ignored when the application is built, and on iOS, Android and the web, where the plugins are static libraries linked into the application.

#### Supported Platforms

<details open>
<summary>windows-x64</summary>

```
pacman -S --noconfirm make diffutils nasm mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-zlib mingw-w64-ucrt-x86_64-libwinpthread mingw-w64-ucrt-x86_64-libiconv mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-tools
platforms/windows-x64/external.sh
cmake -G "Visual Studio 18 2026" -A x64 -B build
cmake --build build --config Release
```
</details>

<details open>
<summary>windows-x86</summary>

```
pacman -S --noconfirm make diffutils nasm mingw-w64-i686-gcc mingw-w64-i686-zlib mingw-w64-i686-libwinpthread mingw-w64-i686-libiconv mingw-w64-i686-ninja mingw-w64-i686-cmake
platforms/windows-x86/external.sh
cmake -G "Visual Studio 18 2026" -A Win32 -DARCH=x86 -B build
cmake --build build --config Release
```
</details>

<details>
<summary>macos-arm64</summary>

```
sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer
brew install autoconf automake libtool cmake bison curl pkgconf
export PATH="$(brew --prefix bison)/bin:$PATH"
platforms/macos-arm64/external.sh
cmake -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build -- -j$(sysctl -n hw.ncpu)

build/VPinballX_BGFX.app/Contents/MacOS/VPinballX_BGFX -play src/assets/exampleTable.vpz
```
</details>

<details>
<summary>macos-x64</summary>

```
sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer
brew install autoconf automake libtool cmake nasm bison curl pkgconf
export PATH="$(brew --prefix bison)/bin:$PATH"
platforms/macos-x64/external.sh
cmake -DARCH=x64 -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build -- -j$(sysctl -n hw.ncpu)

build/VPinballX_BGFX.app/Contents/MacOS/VPinballX_BGFX -play src/assets/exampleTable.vpz
```
</details>

<details>
<summary>linux-x64 (Ubuntu)</summary>

```
sudo apt-get update
sudo apt install git build-essential pkg-config autoconf automake libtool cmake nasm bison curl python3 python3-jinja2 zlib1g-dev libdrm-dev libgbm-dev libglu1-mesa-dev libegl-dev libgl1-mesa-dev libwayland-dev libwayland-egl-backend-dev libudev-dev libx11-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libxrandr-dev libasound2-dev libpipewire-0.3-dev
platforms/linux-x64/external.sh
cmake -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build -- -j$(nproc)

build/VPinballX_BGFX -play src/assets/exampleTable.vpz
```
</details>

<details>
<summary>ios-arm64 (and ios-simulator-arm64)</summary>

```
sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer
brew install cmake bison curl pkgconf
export PATH="$(brew --prefix bison)/bin:$PATH"
platforms/ios-arm64/external.sh
#platforms/ios-simulator-arm64/external.sh
cmake -DPLATFORM=ios -DARCH=arm64 -DCMAKE_BUILD_TYPE=Release -B build/ios-arm64
cmake --build build/ios-arm64 -- -j$(sysctl -n hw.ncpu)
#cmake -DPLATFORM=ios-simulator -DARCH=arm64 -DCMAKE_BUILD_TYPE=Release -B build/ios-simulator-arm64
#cmake --build build/ios-simulator-arm64 -- -j$(sysctl -n hw.ncpu)

open apps/ios/VPinball.xcodeproj
```
</details>

<details>
<summary>android-arm64-v8a (Mobile)</summary>

> Minimum supported version: Android 13 (API level 33). Targets Android 16 (API level 36) and compiles against API level 37, so the `android-37` platform must be installed in the Android SDK.

```
brew install cmake bison curl pkgconf
export PATH="$(brew --prefix bison)/bin:$PATH"
export JAVA_HOME=$(/usr/libexec/java_home -v 21)
export ANDROID_HOME=$HOME/Library/Android/sdk
export ANDROID_NDK=$HOME/Library/Android/sdk/ndk/29.0.14206865
export ANDROID_NDK_HOME=$HOME/Library/Android/sdk/ndk/29.0.14206865
platforms/android-arm64-v8a/external.sh
cmake -DPLATFORM=android -DARCH=arm64-v8a -DCMAKE_BUILD_TYPE=Release -B build/android-arm64-v8a
cmake --build build/android-arm64-v8a -- -j$(sysctl -n hw.ncpu)
cd apps/android
./gradlew assembleMobileDebug
```
</details>

<details>
<summary>android-arm64-v8a (Quest)</summary>

> Same SDK requirements as the mobile build: minimum Android 13 (API level 33), targets API level 36, compiles against API level 37.

```
brew install cmake bison curl pkgconf
export PATH="$(brew --prefix bison)/bin:$PATH"
export JAVA_HOME=$(/usr/libexec/java_home -v 21)
export ANDROID_HOME=$HOME/Library/Android/sdk
export ANDROID_NDK=$HOME/Library/Android/sdk/ndk/29.0.14206865
export ANDROID_NDK_HOME=$HOME/Library/Android/sdk/ndk/29.0.14206865
platforms/android-arm64-v8a/external.sh
cmake -DPLATFORM=android -DARCH=arm64-v8a -DENABLE_XR=ON -DCMAKE_BUILD_TYPE=Release -B build/android-arm64-v8a
cmake --build build/android-arm64-v8a -- -j$(sysctl -n hw.ncpu)
cd apps/android
./gradlew assembleQuestDebug
```
</details>

<details>
<summary>wasm-wasm64 (Web)</summary>

> Built with [Emscripten](https://emscripten.org/) 7.0.5 as 64-bit WebAssembly (Memory64), which needs Chrome 133 or Firefox 134 and later. The output is `vpinball.html` plus its `.js`, `.wasm` and `.data` files in the build folder.

```
brew install cmake bison curl pkgconf
export PATH="$(brew --prefix bison)/bin:$PATH"
git clone https://github.com/emscripten-core/emsdk.git
emsdk/emsdk install 7.0.5
emsdk/emsdk activate 7.0.5
source emsdk/emsdk_env.sh
platforms/wasm-wasm64/external.sh
emcmake cmake -DPLATFORM=wasm -DARCH=wasm64 -DCMAKE_BUILD_TYPE=Release -B build/wasm-wasm64
cmake --build build/wasm-wasm64 -- -j$(sysctl -n hw.ncpu)

python3 -m http.server -d build/wasm-wasm64
```
</details>

#### Unsupported Platforms

<details>
<summary>windows-x64-mingw</summary>

```
pacman -S --noconfirm make diffutils nasm bison git autoconf automake libtool mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-zlib mingw-w64-ucrt-x86_64-libwinpthread mingw-w64-ucrt-x86_64-libiconv mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-tools
```

Build (entire build runs inside the MSYS2 UCRT64 shell):

```
MSYSTEM=UCRT64 /c/msys64/usr/bin/bash.exe -l -c "
  cd \"$(pwd)\" &&
  ./platforms/windows-mingw-x64/external.sh &&
  cmake -DPLATFORM=windows-mingw -DCMAKE_BUILD_TYPE=Release -B build &&
  cmake --build build -- -j\$(nproc)
"
```
</details>

<details>
<summary>linux-x64 (Fedora)</summary>

```
sudo dnf install @development-tools
sudo dnf install gcc-c++ pkg-config autoconf automake libtool cmake nasm bison curl systemd-devel mesa-libGL-devel libX11-devel libXext-devel libXcursor-devel libXi-devel libXScrnSaver-devel libXtst-devel libxkbcommon-devel libxkbcommon-x11-devel libXrandr-devel zlib-ng-compat-static zlib-ng-compat-devel wayland-devel alsa-lib-devel pipewire-devel libgpiod-devel 
platforms/linux-x64/external.sh
cmake -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build -- -j$(nproc)

build/VPinballX_BGFX -play src/assets/exampleTable.vpz
```
</details>

<details>
<summary>linux-x64 (CachyOS)</summary>

```
sudo pacman -Sy cmake nasm git
platforms/linux-x64/external.sh
cmake -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build -- -j$(nproc)

build/VPinballX_BGFX -play src/assets/exampleTable.vpz
```
</details>

<details>
<summary>linux-aarch64 (Fedora Asahi Remix 41 - Apple silicon)</summary>

```
sudo dnf install @development-tools
sudo dnf install gcc-c++ pkg-config autoconf automake libtool cmake nasm bison curl systemd-devel mesa-libGL-devel libX11-devel libXext-devel ibXcursor-devel libXi-devel libXScrnSaver-devel libXtst-devel libxkbcommon-devel libxkbcommon-x11-devel zlib-ng-compat-static zlib-ng-compat-devel wayland-devel
platforms/linux-aarch64/external.sh
cmake -DBUILD_RK3588=ON -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build -- -j$(nproc)

build/VPinballX_BGFX -play src/assets/exampleTable.vpz
```
</details>

<details>
<summary>linux-aarch64 (RPI)</summary>

> Last version of Raspberry Pi OS (Trixie) is needed to be able to compile

> [!NOTE]
> Instructions for unsupported platforms are provided as-is and are not officially maintained by the team. Community contributions to improve and update them are welcome.

```
sudo apt-get update
sudo apt install git pkg-config autoconf automake libtool cmake bison zlib1g-dev libdrm-dev libgbm-dev libgles2-mesa-dev libudev-dev libx11-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libxrandr-dev libasound2-dev libpipewire-0.3-dev libwayland-dev autotools-dev libdrm-etnaviv1 libegl-dev libglvnd-core-dev libltdl-dev libspa-0.2-dev libxrender-dev cmake-data libdrm-freedreno1 libffi-dev libglvnd-dev libpciaccess-dev libwayland-bin m4 libcap-dev libdrm-tegra0 libgles-dev libjsoncpp26 librhash1 libxfixes-dev libgpiod-dev
platforms/linux-aarch64/external.sh
cmake -DBUILD_RPI=ON -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build -- -j$(nproc)

build/VPinballX_BGFX -play src/assets/exampleTable.vpz
```
</details>

<details>
<summary>linux-aarch64 (RK3588)</summary>

```
sudo apt-get update
sudo apt install git pkg-config autoconf automake libtool cmake bison zlib1g-dev libdrm-dev libgbm-dev libgles2-mesa-dev libgles2-mesa libudev-dev libx11-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libxrandr-dev libasound2-dev libpipewire-0.3-dev
platforms/linux-aarch64/external.sh
cmake -DBUILD_RK3588=ON -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build -- -j$(nproc)

build/VPinballX_BGFX -play src/assets/exampleTable.vpz
```
</details>

> [!NOTE]
> Instructions for unsupported platforms are provided as-is and are not officially maintained by the team. Community contributions to improve and update them are welcome.

## Running and debugging

After building, run a table from the build folder:

**macOS:**
```
build/VPinballX_BGFX.app/Contents/MacOS/VPinballX_BGFX -play src/assets/exampleTable.vpz
```

**Linux:**
```
build/VPinballX_BGFX -play src/assets/exampleTable.vpz
```

Use `-h` to list all options, or see [Command Line](<../docs/Command Line.md>).

### Visual Studio Code (macOS, Linux)

- Install the [C/C++ Extension Pack](https://marketplace.visualstudio.com/items?itemName=ms-vscode.cpptools-extension-pack) extension.
- Open the `vpinball` folder.
- If prompted, select the latest clang (macOS) or gcc (Linux) kit.
- Go to `Settings` -> `CMake: Debug Config` and click `Edit in settings.json`.
- Update `settings.json` with:
  ```
  "cmake.debugConfig": {
     "args": [ "-play", "${workspaceFolder}/src/assets/exampleTable.vpz" ]
  }
  ```
- Click the bug button (to the left of the play button) in the bottom bar.

### iOS and Android

- iOS: build `libvpinball` as described above, then open `apps/ios/VPinball.xcodeproj` in Xcode and run on a device or simulator.
- Android: build `libvpinball` as described above, then open `apps/android` in Android Studio and select the `mobile` or `quest` build variant.

### Web

Serve the build folder with any static web server and open `vpinball.html` in a WebGPU capable browser. The page registers a service worker that provides the cross-origin isolation needed for threads, so no special server headers are required:

```
python3 -m http.server -d build/wasm-wasm64
```

### Table script patches

Some older tables need their scripts patched to run with the Wine VBScript engine. A patched script named after the table and placed next to it is used instead of the embedded one (see [File Layout](../docs/FileLayout.md)). Community patches are collected in the [vpx-standalone-scripts](https://github.com/jsm174/vpx-standalone-scripts) repository.

## Adding a plugin from outside this repository on iOS, Android and the web

On desktop a plugin is a folder dropped into `plugins`, found and loaded when VPX starts. On iOS, Android and the web
VPX loads nothing at run time: every plugin is part of the application. A plugin that lives in another repository is
therefore added when VPX itself is built, with one option:

```bash
cmake -DPLATFORM=android -DARCH=arm64-v8a -DCMAKE_BUILD_TYPE=Release \
      -DVPX_EXTRA_STATIC_PLUGIN_DIRS=/path/to/myplugin \
      -B build/android-arm64-v8a
```

Several folders are separated by `;`. The rest of the build, and the Gradle and Xcode steps after it, are unchanged.

### What the plugin's folder holds

The folder is what the plugin's own build produces for that platform:

| | |
|---|---|
| The plugin's library | It defines `<Id>PluginLoad` and `<Id>PluginUnload`, as on desktop. Either a static library, which becomes part of VPX's library, or a shared library (`.so` on Android, a `.framework` on iOS), which VPX's library links against and the application packages |
| Assets (optional) | Folders of files the plugin reads when it runs |
| `vpx-static-plugin.cmake` | Written by the plugin. It tells VPX's build what to do with the above |

`vpx-static-plugin.cmake` is included by VPX's build and appends to four lists. `PLATFORM` and `ARCH` are set, and
`CMAKE_CURRENT_LIST_DIR` is the plugin's folder:

```cmake
list(APPEND VPX_EXTRA_STATIC_PLUGINS MyPlugin)
list(APPEND VPX_EXTRA_STATIC_PLUGIN_LIBS "${CMAKE_CURRENT_LIST_DIR}/libMyPlugin.a")
list(APPEND VPX_EXTRA_STATIC_PLUGIN_ASSETS "myplugin=${CMAKE_CURRENT_LIST_DIR}/assets")
```

A plugin that is a shared library names it in two lists, to link it and to package it:

```cmake
list(APPEND VPX_EXTRA_STATIC_PLUGINS MyPlugin)
if(PLATFORM STREQUAL "android")
   list(APPEND VPX_EXTRA_STATIC_PLUGIN_LIBS "${CMAKE_CURRENT_LIST_DIR}/libMyPlugin.so")
   list(APPEND VPX_EXTRA_STATIC_PLUGIN_RUNTIME_FILES "${CMAKE_CURRENT_LIST_DIR}/libMyPlugin.so")
else()
   list(APPEND VPX_EXTRA_STATIC_PLUGIN_LIBS "${CMAKE_CURRENT_LIST_DIR}/MyPlugin.framework/MyPlugin")
   list(APPEND VPX_EXTRA_STATIC_PLUGIN_RUNTIME_FILES "${CMAKE_CURRENT_LIST_DIR}/MyPlugin.framework")
endif()
```

### What VPX's build does with it

| List | Effect |
|---|---|
| `VPX_EXTRA_STATIC_PLUGINS` | Plugin ids. Each is registered after VPX's own plugins, under that id, and is enabled like them with `[Plugin.<Id>] Enable` |
| `VPX_EXTRA_STATIC_PLUGIN_LIBS` | Linked into VPX's library (`libvpinball` on iOS and Android, the executable on the web) |
| `VPX_EXTRA_STATIC_PLUGIN_LINK_OPTIONS` | Further link options, such as `--preload-file` on the web |
| `VPX_EXTRA_STATIC_PLUGIN_RUNTIME_FILES` | Copied next to `libvpinball` in the build folder. Gradle packages every `.so` it finds there, and Xcode's *Copy Frameworks* phase embeds and signs every `.framework` |
| `VPX_EXTRA_STATIC_PLUGIN_ASSETS` | Each `<plugin>=<folder>` is copied to `plugins/<plugin>/<folder name>` in the build folder. The applications package that `plugins` folder with the assets of VPX's own plugins, and the web build preloads it |

The lists can also be given on the command line without a plugin folder.

### What the plugin has to take care of

* **Built for the same target.** Same platform, architecture and toolchain as VPX: the Android NDK version of
  `platforms/android-arm64-v8a`, and an iOS deployment target no higher than the application's.
* **Position independent code.** A static plugin ends up inside the shared `libvpinball` on iOS and Android.
* **Libraries VPX already has.** A static plugin shares VPX's copies of SDL, FreeType, zlib and the others. If it
  brings its own copy of one of them, the link fails or mixes two versions. Such a plugin has to be a shared library
  that exports only its two entry points and keeps everything else hidden.
* **Shared library names.** On Android the file name is the library's soname. On iOS the framework's install name is
  `@rpath/<Name>.framework/<Name>`; the application's run path already covers its `Frameworks` folder.
* **Where its assets are.** Not next to the plugin as on desktop: under `plugins/<plugin>` of the application path
  that `GetVpxInfo` reports, where VPX's own plugins find theirs on these platforms.
* **No `plugin.cfg`.** It is only read where plugins are loaded from a folder.

## Continuous Integration

Inspecting the [CI workflows](../.github/workflows) is also a good way to understand how everything is built.
