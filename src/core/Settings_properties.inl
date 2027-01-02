// Versions
PropString(Version, VPinball, "VPX Version"s, "VPX version that saved this file"s, string(VP_VERSION_STRING_DIGITS));

// Global settings
// Log settings
PropBool(Global, EnableLog, "Enable Log"s, "Enable general logging to the vpinball.log file"s, true);
PropBool(Global, LogScriptOutput, "Log Script Output"s, "Enable script logging output"s, true);
PropBool(Global, ResetLogOnPlay, "Reset Log on Play"s, "Reset the log file when a table is played"s, g_isMobile);
// Profile settings
PropString(Global, ProfileName, "Profile Name"s, "Profile name spliced into the table ini filename as '<table><profile>.ini' to select a profile specific override. Empty disables profiles"s, ""s);

// General Application settings
PropBool(Editor, DisableHash, "Disable File Validation"s, "Disable file integrity validation (risky; but slightly faster loading)"s, false);

// Audio settings
PropInt(Player, MusicVolume, "Backglass Volume"s, "Main volume for music and sound played from the backglass speakers"s, 0, 100, 100);
PropInt(Player, SoundVolume, "Playfield Volume"s, "Main volume for mechanical sounds coming from the playfield"s, 0, 100, 100);
PropInt(Player, HapticVolume, "Haptic Volume"s, "Main volume for haptic feedback output"s, 0, 100, 100);
PropStringDyn(Player, SoundDeviceBG, "Backglass Sound Device"s, "Select backglass sound device"s, ""s);
PropStringDyn(Player, SoundDevice, "Playfield Sound Device"s, "Select playfield sound device"s, ""s);
PropStringDyn(Player, SoundDeviceHaptic, "Haptic Sound Device"s, "Select haptic feedback sound device (output disabled when unset or the device is missing)"s, ""s);
PropEnum(Player, Sound3D, "Playfield Output Mode"s, "Select how playfield sound is output to a speaker configuration"s, int /* VPX::SoundConfigTypes*/,
   0 /* VPX::SoundConfigTypes::SNDCFG_SND3D2CH */, "2 Front channels"s, "2 Rear channels"s, "Up to 6 channels. Rear at lockbar"s, "Up to 6 channels. Front at lockbar"s,
   "6ch Side & Rear at lockbar. Legacy mixing"s, "6ch Side & Rear at lockbar. New mixing"s, "Front right channel only"s);
PropEnum(Player, Sound3DBackglass, "Backglass Output Mode"s, "Select how backglass sound is output to a speaker configuration"s, int /* VPX::BackglassConfigTypes*/,
   0 /* VPX::BackglassConfigTypes::SNDCFG_BG2CH */, "2 Front channels"s, "Front left channel only"s);
PropEnum(Player, Sound3DHaptic, "Haptic Output Mode"s, "Select how haptic sound is output to a speaker configuration"s, int /* VPX::SoundConfigTypes*/,
   0 /* VPX::SoundConfigTypes::SNDCFG_SND3D2CH */, "2 Front channels"s, "2 Rear channels"s, "Up to 6 channels. Rear at lockbar"s, "Up to 6 channels. Front at lockbar"s,
   "6ch Side & Rear at lockbar. Legacy mixing"s, "6ch Side & Rear at lockbar. New mixing"s, "Front right channel only"s);

// Output (windows) settings
// Main window (a.k.a. playfield)
PropStringDyn(Player, PlayfieldDisplay, "Display"s, "Display used for the main Playfield window"s, ""s);
#ifdef ENABLE_BGFX
PropEnumDyn(Player, PlayfieldFullScreen, "Display Mode"s, "Select between windowed or borderless fullscreen mode"s, int, 0, "Windowed"s, "Borderless Fullscreen"s);
#else
PropEnumDyn(Player, PlayfieldFullScreen, "Display Mode"s, "Select between windowed, borderless fullscreen or exclusive fullscreen mode (falls back to borderless fullscreen when the requested display mode is not available)"s, int, 0, "Windowed"s, "Borderless Fullscreen"s, "Exclusive Fullscreen"s);
#endif
PropIntDyn(Player, PlayfieldWndX, "X Position"s, "Horizontal position of the window on the selected display"s, 0, 16384, 0);
PropIntDyn(Player, PlayfieldWndY, "Y Position"s, "Vertical position of the window on the selected display"s, 0, 16384, 0);
PropIntDyn(Player, PlayfieldWidth, "Width"s, "Width of the window"s, 0, 16384, 16384);
PropIntDyn(Player, PlayfieldHeight, "Height"s, "Height of the window"s, 0, 16384, 16384);
PropIntDyn(Player, PlayfieldFSWidth, "Fullscreen Width"s, "Fullscreen display mode width"s, 0, 16384, 16384);
PropIntDyn(Player, PlayfieldFSHeight, "Fullscreen Height"s, "Fullscreen display mode height"s, 0, 16384, 16384);
PropFloatDyn(Player, PlayfieldRefreshRate, "Fullscreen Refresh Rate"s, "Fullscreen display mode refresh rate (0 = any)"s, 0.f, 1000.f, 0.f);
PropIntDyn(Player, PlayfieldColorDepth, "Fullscreen Color Depth"s, "Fullscreen display mode color depth (0 = any)"s, 0, 64, 32);
// Backglass Window
PropEnumDyn(Backglass, BackglassOutput, "Output Mode"s, "Select between disabled, floating, or embedded in another window mode"s, int /* OutputMode */, 0 /* OM_DISABLED */, "Disabled"s, "Floating"s, "Embedded in playfield"s);
PropStringDyn(Backglass, BackglassDisplay, "Display"s, "Display used for the Backglass window"s, ""s);
#ifdef ENABLE_BGFX
PropEnumDyn(Backglass, BackglassFullScreen, "Display Mode"s, "Select between windowed or borderless fullscreen mode"s, int, 0, "Windowed"s, "Borderless Fullscreen"s);
#else
PropEnumDyn(Backglass, BackglassFullScreen, "Display Mode"s, "Select between windowed, borderless fullscreen or exclusive fullscreen mode (falls back to borderless fullscreen when the requested display mode is not available)"s, int, 0, "Windowed"s, "Borderless Fullscreen"s, "Exclusive Fullscreen"s);
#endif
PropIntDyn(Backglass, BackglassWndX, "X Position"s, "Horizontal position of the window on the selected display"s, 0, 16384, 0);
PropIntDyn(Backglass, BackglassWndY, "Y Position"s, "Vertical position of the window on the selected display"s, 0, 16384, 0);
PropIntDyn(Backglass, BackglassWidth, "Width"s, "Width of the window"s, 0, 16384, 16384);
PropIntDyn(Backglass, BackglassHeight, "Height"s, "Height of the window"s, 0, 16384, 16384);
PropIntDyn(Backglass, BackglassFSWidth, "Fullscreen Width"s, "Fullscreen display mode width"s, 0, 16384, 16384);
PropIntDyn(Backglass, BackglassFSHeight, "Fullscreen Height"s, "Fullscreen display mode height"s, 0, 16384, 16384);
PropFloatDyn(Backglass, BackglassRefreshRate, "Fullscreen Refresh Rate"s, "Fullscreen display mode refresh rate (0 = any)"s, 0.f, 1000.f, 0.f);
PropIntDyn(Backglass, BackglassColorDepth, "Fullscreen Color Depth"s, "Fullscreen display mode color depth (0 = any)"s, 0, 64, 32);
PropEnumDyn(Backglass, BackglassRotation, "Rotation"s, "Rotate the rendered content clockwise inside the output, e.g. for screens that are physically mounted rotated without the OS being told about it. Outputs embedded in the playfield window also turn with the playfield"s, int, 0, "0"s, "90"s, "180"s, "270"s);
// ScoreView Window
PropEnumDyn(ScoreView, ScoreViewOutput, "Output Mode"s, "Select between disabled, floating, or embedded in another window mode"s, int /* OutputMode */, 0 /* OM_DISABLED */, "Disabled"s, "Floating"s, "Embedded in playfield"s);
PropStringDyn(ScoreView, ScoreViewDisplay, "Display"s, "Display used for the ScoreView window"s, ""s);
#ifdef ENABLE_BGFX
PropEnumDyn(ScoreView, ScoreViewFullScreen, "Display Mode"s, "Select between windowed or borderless fullscreen mode"s, int, 0, "Windowed"s, "Borderless Fullscreen"s);
#else
PropEnumDyn(ScoreView, ScoreViewFullScreen, "Display Mode"s, "Select between windowed, borderless fullscreen or exclusive fullscreen mode (falls back to borderless fullscreen when the requested display mode is not available)"s, int, 0, "Windowed"s, "Borderless Fullscreen"s, "Exclusive Fullscreen"s);
#endif
PropIntDyn(ScoreView, ScoreViewWndX, "X Position"s, "Horizontal position of the window on the selected display"s, 0, 16384, 0);
PropIntDyn(ScoreView, ScoreViewWndY, "Y Position"s, "Vertical position of the window on the selected display"s, 0, 16384, 0);
PropIntDyn(ScoreView, ScoreViewWidth, "Width"s, "Width of the window"s, 0, 16384, 16384);
PropIntDyn(ScoreView, ScoreViewHeight, "Height"s, "Height of the window"s, 0, 16384, 16384);
PropIntDyn(ScoreView, ScoreViewFSWidth, "Fullscreen Width"s, "Fullscreen display mode width"s, 0, 16384, 16384);
PropIntDyn(ScoreView, ScoreViewFSHeight, "Fullscreen Height"s, "Fullscreen display mode height"s, 0, 16384, 16384);
PropFloatDyn(ScoreView, ScoreViewRefreshRate, "Fullscreen Refresh Rate"s, "Fullscreen display mode refresh rate (0 = any)"s, 0.f, 1000.f, 0.f);
PropIntDyn(ScoreView, ScoreViewColorDepth, "Fullscreen Color Depth"s, "Fullscreen display mode color depth (0 = any)"s, 0, 64, 32);
PropEnumDyn(ScoreView, ScoreViewRotation, "Rotation"s, "Rotate the rendered content clockwise inside the output, e.g. for screens that are physically mounted rotated without the OS being told about it. Outputs embedded in the playfield window also turn with the playfield"s, int, 0, "0"s, "90"s, "180"s, "270"s);
// Topper Window
PropEnumDyn(Topper, TopperOutput, "Output Mode"s, "Select between disabled, floating, or embedded in another window mode"s, int /* OutputMode */, 0 /* OM_DISABLED */, "Disabled"s, "Floating"s,
   "Embedded in playfield"s);
PropStringDyn(Topper, TopperDisplay, "Display"s, "Display used for the Topper window"s, ""s);
#ifdef ENABLE_BGFX
PropEnumDyn(Topper, TopperFullScreen, "Display Mode"s, "Select between windowed or borderless fullscreen mode"s, int, 0, "Windowed"s, "Borderless Fullscreen"s);
#else
PropEnumDyn(Topper, TopperFullScreen, "Display Mode"s, "Select between windowed, borderless fullscreen or exclusive fullscreen mode (falls back to borderless fullscreen when the requested display mode is not available)"s, int, 0, "Windowed"s, "Borderless Fullscreen"s, "Exclusive Fullscreen"s);
#endif
PropIntDyn(Topper, TopperWndX, "X Position"s, "Horizontal position of the Topper window on the selected display"s, 0, 16384, 0);
PropIntDyn(Topper, TopperWndY, "Y Position"s, "Vertical position of the Topper window on the selected display"s, 0, 16384, 0);
PropIntDyn(Topper, TopperWidth, "Width"s, "Width of the Topper window"s, 0, 16384, 16384);
PropIntDyn(Topper, TopperHeight, "Height"s, "Height of the Topper window"s, 0, 16384, 16384);
PropIntDyn(Topper, TopperFSWidth, "Fullscreen Width"s, "Fullscreen display mode width for the Topper window"s, 0, 16384, 16384);
PropIntDyn(Topper, TopperFSHeight, "Fullscreen Height"s, "Fullscreen display mode height for the Topper window"s, 0, 16384, 16384);
PropFloatDyn(Topper, TopperRefreshRate, "Fullscreen Refresh Rate"s, "Fullscreen display mode refresh rate (0 = any)"s, 0.f, 1000.f, 0.f);
PropIntDyn(Topper, TopperColorDepth, "Fullscreen Color Depth"s, "Fullscreen display mode color depth (0 = any)"s, 0, 64, 32);
PropEnumDyn(Topper, TopperRotation, "Rotation"s, "Rotate the rendered content clockwise inside the output, e.g. for screens that are physically mounted rotated without the OS being told about it. Outputs embedded in the playfield window also turn with the playfield"s, int, 0, "0"s, "90"s, "180"s, "270"s);
// Array access (using VPXWindowId)
PropArray(Window, Mode, int, Enum, Int, m_propInvalid, m_propBackglass_BackglassOutput, m_propScoreView_ScoreViewOutput, m_propTopper_TopperOutput, m_propInvalid);
PropArray(Window, Display, string, String, String, m_propPlayer_PlayfieldDisplay, m_propBackglass_BackglassDisplay, m_propScoreView_ScoreViewDisplay, m_propTopper_TopperDisplay,
   m_propInvalid);
PropArray(Window, FullScreen, int, Enum, Int, m_propPlayer_PlayfieldFullScreen, m_propBackglass_BackglassFullScreen, m_propScoreView_ScoreViewFullScreen, m_propTopper_TopperFullScreen,
   m_propInvalid);
PropArray(Window, WndX, int, Int, Int, m_propPlayer_PlayfieldWndX, m_propBackglass_BackglassWndX, m_propScoreView_ScoreViewWndX, m_propTopper_TopperWndX, m_propInvalid);
PropArray(Window, WndY, int, Int, Int, m_propPlayer_PlayfieldWndY, m_propBackglass_BackglassWndY, m_propScoreView_ScoreViewWndY, m_propTopper_TopperWndY, m_propInvalid);
PropArray(Window, Width, int, Int, Int, m_propPlayer_PlayfieldWidth, m_propBackglass_BackglassWidth, m_propScoreView_ScoreViewWidth, m_propTopper_TopperWidth, m_propInvalid);
PropArray(Window, Height, int, Int, Int, m_propPlayer_PlayfieldHeight, m_propBackglass_BackglassHeight, m_propScoreView_ScoreViewHeight, m_propTopper_TopperHeight, m_propInvalid);
PropArray(Window, FSWidth, int, Int, Int, m_propPlayer_PlayfieldFSWidth, m_propBackglass_BackglassFSWidth, m_propScoreView_ScoreViewFSWidth, m_propTopper_TopperFSWidth, m_propInvalid);
PropArray(Window, FSHeight, int, Int, Int, m_propPlayer_PlayfieldFSHeight, m_propBackglass_BackglassFSHeight, m_propScoreView_ScoreViewFSHeight, m_propTopper_TopperFSHeight, m_propInvalid);
PropArray(Window, FSRefreshRate, float, Float, Float, m_propPlayer_PlayfieldRefreshRate, m_propBackglass_BackglassRefreshRate, m_propScoreView_ScoreViewRefreshRate, m_propTopper_TopperRefreshRate, m_propInvalid);
PropArray(Window, FSColorDepth, int, Int, Int, m_propPlayer_PlayfieldColorDepth, m_propBackglass_BackglassColorDepth, m_propScoreView_ScoreViewColorDepth, m_propTopper_TopperColorDepth, m_propInvalid);
// Only defined for the ancillary windows: the playfield has its own rotation, as part of its view setup
PropArray(Window, Rotation, int, Enum, Int, m_propInvalid, m_propBackglass_BackglassRotation, m_propScoreView_ScoreViewRotation, m_propTopper_TopperRotation, m_propInvalid);

// Graphics synchronisation and latency reduction
PropEnum(Player, SyncMode, "Synchronization"s,
   "None: No synchronization.\nVertical Sync: Synchronize on video sync, avoids video tearing at the price of high visual latency.\nAdaptive Sync: Synchronize on video sync, "
   "except for late frames (below target FPS), also features higher visual latency (DirectX 9/OpenGL only, BGFX uses Vertical Sync instead).\nFrame Pacing: pace the frame rendering to limit visual latency, comes with the risk of introducing more stutters if the computer is not powerful enough.\n"
   "Not used in VR (synchronized by the VR runtime)."s,
   int, 3, "No Sync"s, "Vertical Sync"s, "Adaptive Sync"s, "Frame Pacing"s);
PropFloat(Player, MaxFramerate, "Limit Framerate"s,
   "-1 limits the FPS to the display refresh rate\n0 does not limit the FPS\nOther values limit the FPS to it, at least 24 (energy saving/less heat, framerate stability).\n"
   "With a synchronization mode, the limit is rounded to an integer divider of the display refresh rate. Not used in VR."s, -1.f, 1000.f, -1.f);
PropInt(Player, MaxPrerenderedFrames, "Max. Prerendered Frames"s, "Maximum number of 'frames in flight' (frames pushed to the GPU queue waiting for rendering).\nHigher values may lead to higher FPS, but at higher input latency.\nRecommended to be adjusted to the lowest value that allows a stable framerate.\n(Not supported in OpenGL version)"s, 1, 3, 1);

// Graphics settings
#if defined(ENABLE_BGFX)
#ifdef __ANDROID__
/* PropEnum(Player, GfxBackend, "Graphics Backend"s, "Graphics API/backend used for rendering"s, int, bgfx::RendererType::OpenGLES, "Noop"s, "Agc"s, "Direct3D11"s, "Direct3D12"s, "Gnm"s,
   "Metal"s, "Nvn"s, "OpenGLES"s, "OpenGL"s, "Vulkan"s, "Default"s);*/
PropString(Player, GfxBackend, "Graphics Backend"s, "Graphics API/backend used for rendering"s, "OpenGLES"s);
#elif defined(__APPLE__)
/* PropEnum(Player, GfxBackend, "Graphics Backend"s, "Graphics API/backend used for rendering"s, int, bgfx::RendererType::Metal, "Noop"s, "Agc"s, "Direct3D11"s, "Direct3D12"s, "Gnm"s,
   "Metal"s,
   "Nvn"s, "OpenGLES"s, "OpenGL"s, "Vulkan"s, "Default"s);*/
PropString(Player, GfxBackend, "Graphics Backend"s, "Graphics API/backend used for rendering"s, "Metal"s);
#else
PropString(Player, GfxBackend, "Graphics Backend"s, "Graphics API/backend used for rendering"s, "Default"s);
/* PropEnum(Player, GfxBackend, "Graphics Backend"s, "Graphics API/backend used for rendering"s, int, bgfx::RendererType::Count, "Noop"s, "Agc"s, "Direct3D11"s, "Direct3D12"s, "Gnm"s,
   "Metal"s,
   "Nvn"s, "OpenGLES"s, "OpenGL"s, "Vulkan"s, "Default"s); */
#endif
#endif
PropEnum(Player, ShowFPS, "Show FPS"s, "Performance overlay display mode"s, int /* PerfUI::PerfMode */, 0, "Disable"s, "FPS"s, "Full"s);
PropBool(Player, SSRefl, "Additive Screen Space Reflection"s, "Add global screen space reflections to the entire scene (for tables that enable them)"s, !g_isMobile);
PropBool(Player, HDRDisableToneMapper, "Disable tonemapping on HDR display"s, "Do not perform tonemapping when rendering on a high dynamic range (HDR) capable monitor/gfxboard/OS"s, true);
PropFloat(Player, HDRGlobalExposure, "HDR Display Global Exposure"s, "Global exposure scale multiplier for high dynamic range (HDR) capable monitors"s, 0.f, 5.f, 1.f);

// Custom spline stays the default: BT.2390 is more linear (keeps the normal brightness range mostly 1:1), but the spline looked better in all
// comparisons so far, and the hue preserving variant only helps in rare cases (e.g. very bright saturated lights)
PropEnum(Player, HDRHighlightMapping, "HDR Highlight Mapping"s,
   "How the brightest parts of the image are fitted into the brightness range of a HDR display ('Disable tonemapping on HDR display' must be enabled).\n"
   "- Custom spline (default): smooth s-curve, but approaches linear with the display peak capability (towards 1000 nits+).\n"
   "- BT.2390: keeps normal brightness range mostly unchanged (1:1). Only compresses the brightest highlights smoothly "
   "(ITU-R BT.2390 EETF). Brighter highlights keep rising slowly instead of being "
   "clipped (as display peak reported by the system may be wrong), applied to each color component (very bright colored "
   "lights go toward white).\n"
   "- BT.2390, hue preserving: same curve, applied to the brightest color component and scaling the others accordingly "
   "(keeps very bright colored lights fully saturated, so more colorful).\n"
   "Applied immediately for comparisons."s,
   int, 0, "Custom spline (default)"s, "BT.2390"s, "BT.2390, hue preserving"s);

// Color output settings (read once when the render device is created, see RenderDevice::m_hdrOutputMode)
// TODO Revisit: partly experimental, so the defaults keep the previous behavior. Once tested on enough setups, candidates for new defaults:
//  . HDROutputColorSpace: 'scRGB first' on macOS (native EDR format, relative to the SDR white), maybe on Windows, too (native compositor format,
//    more precision, linear UI blending).
//  . ColorManagedSDR: always on (no effect outside Metal, correct colors on wide gamut Apple displays), then remove the setting.
//  . HDRAncillaryWindows: on, once their brightness (content at the SDR white) is confirmed to match the playfield and UI.
//  Then also reconsider the RGB10A2 note on the HDR postprocess buffers (RenderView::GetPostProcessRenderTarget1).
PropEnum(Player, HDROutputColorSpace, "HDR Output Format"s,
   "How the image is sent to a HDR display.\n"
   "- HDR10 first (default): 10 bit HDR10 output (PQ, BT.2020) when supported, otherwise scRGB, otherwise SDR.\n"
   "- scRGB first: 16 bit floating point scRGB output (linear, Rec.709/sRGB), native format of the Windows desktop "
   "compositor and of macOS EDR, which some drivers may offer without HDR10. Falls back to HDR10, then to SDR.\n"
   "Applied when the player is restarted (e.g. on next table launch)."s,
   int, 0, "HDR10 first, scRGB as fallback (default)"s, "scRGB first, HDR10 as fallback"s);
PropBool(Player, ColorManagedSDR, "Color Managed SDR Output (experimental)"s,
   "Tell macOS that SDR output (anything not sent as HDR) is in the sRGB color space, instead of leaving it unspecified.\n"
   "This lets the system adapt the colors to the display, avoiding oversaturated colors on wide gamut (Display P3) screens. "
   "Applied when the player is restarted (e.g. on next table launch)."s, false);
PropBool(Player, HDRAncillaryWindows, "HDR Ancillary Windows (experimental)"s,
   "When the backglass, score view or topper windows are on a HDR display, output them in the same HDR format as the playfield (HDR10 or scRGB), "
   "with their content (images, videos) placed at the display's SDR white level (brightness of regular desktop content), DMD and segment displays using the HDR headroom above it. "
   "Without, these are output as SDR and the operating system converts them. Needs the playfield to be running in HDR.\n"
   "Applied when the player is restarted (e.g. on next table launch)."s, false);

PropBool(Player, ForceBloomOff, "Disable Bloom"s, "Disable postprocessed bloom filter (always disabled for HDR)"s, false);
PropBool(Player, ForceMotionBlurOff, "Disable Motion Blur"s, "Disable ball motion blur.\nThis feature is BGFX only (and not supported in VR, stereo or headtracking)"s, false);
PropBool(Player, ForceAnisotropicFiltering, "Force Anisotropic Filtering"s, "Force anisotropic filtering for better rendering quality/texture clarity at the cost of a bit of performance"s, true);
PropBool(Player, CompressTextures, "Compress Textures"s, "Compress textures to GPU formats to reduce memory use (pre-processed on first load, cached afterwards). BGFX only"s, true);
PropBool(Player, UseNVidiaAPI, "Alternative Depth Buffer"s, "Use NVidia API to manage Depth Buffer on DirectX 9 only. May solve some rendering issues"s, false);
PropBool(Player, SoftwareVertexProcessing, "Software Vertex Processing"s, "Activate this on DirectX 9 only, if you have issues using an old Intel graphics chip"s, false);
PropBool(Player, DisableAO, "Disable Ambient Occlusion"s, ""s, false);
PropBool(Player, DynamicAO, "Dynamic Ambient Occlusion"s, ""s, true);
PropEnum(Player, PFReflection, "Reflection Quality"s,
   "Limit the quality of reflections for better performance.\n'Dynamic' is recommended and will give the best results, but may harm performance.\n'Static Only' has no performance cost (except for VR rendering).\nOther options feature different trade-offs between quality and performance."s,
   int, 5, "Disable Reflections"s, "Balls Only"s, "Static Only"s, "Static & Balls"s, "Static & Unsynced Dynamic"s, "Dynamic"s);
PropInt(Player, MaxTexDimension, "Maximum texture dimension"s, "Images sized above this limit will be automatically scaled down on load"s, 512, 16384, g_isMobile ? 3072 : 16384);
PropInt(Player, AlphaRampAccuracy, "Detail Level"s, "Level of detail of the ramp and rubber meshes"s, 1, 10, 10);
PropEnum(Player, BGSet, "View Mode"s, "Select the view setup of the table used for playing: 'Desktop / Full Single Screen' uses the Full Single Screen view for tables that enable it, the desktop view otherwise. 'Cabinet' uses the cabinet view. 'Desktop (no FSS)' always uses the desktop view"s, int, 0, "Desktop / Full Single Screen"s, "Cabinet"s, "Desktop (no FSS)"s);
PropEnum(Player, ShowCabinetOverride, "Show Cabinet Override"s, "Show the table's VR cabinet when playing without a headset. 'Default' shows what the view normally shows. 'Cabinet' shows the parts of the groups made for VR that belong to the table: cabinet, backbox, legs. 'Cabinet and Room' also shows the ones of the room. The camera is not changed"s, int, 0, "Default"s, "Cabinet"s, "Cabinet and Room"s);
PropEnumWithMin(Player, RenderingModeOverride, "Script Rendering Mode Override"s, "Rendering mode reported to table scripts (Table.RenderingMode), for tables that show their cabinet from their script when they run in VR. Does not change the actual rendering"s, int, -1, -1, "Default"s, "2D"s, "Stereo 3D"s, "VR"s);
PropInt(Player, StartupWizardVersion, "Startup Wizard Version"s, "Version of the startup wizard last completed on this system"s, 0, INT_MAX, 0);
PropEnum(Player, CabinetAutofitMode, "Cabinet Autofit Mode"s,
   "Select the fitting applied during table startup: manual setup, automatic fitting without visual stretch, or automatic fitting with table stretching. Changes are also applied once immediately. Manual setup disables future automatic fitting but does not undo a fit already applied."s,
   int, 0, "Manual"s, "Fit Table"s, "Fit Screen"s);
PropFloat(Player, CabinetAutofitPos, "Cabinet Autofit Pos"s, "Relative lower flipper bat position used by each automatic view fitting (0% for bottom of screen, 100% for top)"s, 0.f, 0.2f, 0.05f);

// Aliasing & sharpening
PropFloatStepped(Player, AAFactor, "Full Scene Anti Aliasing"s,
   "Enables brute-force Up/Downsampling (similar to DSR).\nThis delivers very good quality but has a significant impact on performance.\n200% means twice the resolution to be handled while rendering"s,
   0.5f, 2.f, 0.05f, 1.f);
PropEnum(Player, MSAASamples, "MSAA level"s,
   "Set the amount of MSAA samples.\nMSAA can help reduce geometry aliasing at the cost of performance and GPU memory.\nThis can improve image quality if not using supersampling.\nNot available with DirectX 9"s, int,
   0, "Disabled"s, "4 Samples"s, "6 Samples"s, "8 Samples"s);
PropEnum(Player, FXAA, "Post processed antialiasing"s, "Select between different antialiasing techniques that offer different quality vs performance balances"s, int, g_isMobile ? 0 : 7, "Disabled"s,
   "Fast FXAA"s, "Standard FXAA"s, "Quality FXAA"s, "Fast NFAA"s, "Standard DLAA"s, "Quality SMAA"s, "Quality FAAA"s);
PropEnum(Player, Sharpen, "Post processed sharpening"s, "Select between different sharpening techniques that offer different quality vs performance balances"s, int, 0, "Disabled"s, "CAS"s, "Bilateral CAS"s);

// Ball rendering
PropBool(Player, BallAntiStretch, "Unstretch Ball"s, "Compensate ball stretching"s, false);
PropBool(Player, DisableLightingForBalls, "Disable Ball Lighting"s, "Disable lighting and reflection effects on balls, e.g. to help the visually handicapped"s, false);
PropBool(Player, BallGlow, "Ball Glow"s, "Tint balls with a color and add a halo around them, e.g. to help the visually handicapped follow them"s, false);
PropEnum(Player, BallGlowColor, "Ball Glow Color"s, "Color of the ball glow"s, int, 0, "Green"s, "White"s, "Yellow"s, "Orange"s, "Red"s, "Magenta"s, "Hot Pink"s, "Blue"s, "Cyan"s);
PropFloatStepped(Player, BallGlowStrength, "Ball Glow Strength"s, "Strength of the ball glow"s, 0.f, 4.f, 0.05f, 1.f);
PropFloatStepped(Player, BallGlowSize, "Ball Glow Size"s, "Size of the halo around the ball, relative to the ball size (100% for no halo, only the tint)"s, 1.f, 3.f, 0.05f, 1.05f);
PropBool(Player, LegacyTableBallShadows, "Ball Shadows heuristic for pre-10.8 tables"s,
   "Heuristic to enable Ball Shadows for certain lights only (can lead to rendering quirks though).\n"
   "Note that an older table loaded with the setting enabled will save the shadow-enable flag for these selected lights, too.\n"
   "Applied when a table is loaded (so reload needed)"s, false);
PropBool(Player, BallTrail, "Ball Trail"s, "Legacy Ball Trails, use as a replacement for ball motion blur on DirectX 9 or GL"s, false);
PropFloat(Player, BallTrailStrength, "Ball Trail Strength"s, "Strength of the legacy Ball Trail"s, 0.f, 5.f, 0.5f);
PropBool(Player, OverwriteBallImage, "Overwrite ball image"s, "Allow to define images that will be used instead of the table's provided one"s, false);
PropString(Player, BallImage, "Ball image override"s, "Image file to use for the ball instead of the table's provided one"s, ""s);
PropString(Player, DecalImage, "Decal image override"s, "Image file to use for the ball's decal instead of the table's provided one"s, ""s);

// Misc player settings
PropEnum(Player, TouchLayout, "Touch Layout"s, "Arrangement of the touch regions.\nClassic: large regions, flippers low on the screen, Magna buttons at the top.\nExtended: adds Extra Ball and Lockbar, Magna buttons below the flippers"s, int /* TouchLayout */, 0, "Classic"s, "Extended"s);
PropBool(Player, TouchOverlay, "Touch Overlay"s, "Display an overlay showing touch regions"s, false);
PropEnum(Player, TouchOverlayStyle, "Overlay Style"s, "Look of the touch overlay"s, int /* TouchOverlayStyle */, 0, "Outlines"s, "Labeled"s);
PropInt(Player, TouchOverlayBrightness, "Overlay Brightness"s, "Brightness of the touch overlay"s, 10, 200, 100);
PropBool(Player, DetectHang, "Detect Script Hang"s, ""s, false);
PropInt(Player, SecurityLevel, "Security Level"s, ""s, 0, 4, DEFAULT_SECURITY_LEVEL);
PropInt(Player, NumberOfTimesToShowTouchMessage, "NumberOfTimesToShowTouchMessage"s, "Number of times to re-display the touch display message"s, 0, 100, 10);
PropBool(Player, Mirror, "Mirror"s, "Mirror the table (left <-> right)"s, false);
PropEnum(Player, CacheMode, "Cache Mode"s, "Use cache to limit stutters and speedup loading"s, int, 1, "Disabled"s, "Preload Textures"s);
PropEnum(Player, RumbleMode, "Rumble Mode"s, "Use rumble motor(s) in attached input devices"s, int, 3, "Off"s, "Table only (N/A yet)"s, "Generic only (N/A yet)"s, "Table with generic fallback"s);
PropFloat(Player, RumbleFlipperContact, "Flipper Contact Rumble"s, "Strength of the rumble played when a ball hits a flipper, scaled by the impact speed (0 disables it)"s, 0.f, 3.f, 1.f);
PropFloat(Player, RumbleBumper, "Bumper Rumble"s, "Strength of the rumble played when a bumper fires (0 disables it)"s, 0.f, 3.f, 1.f);
PropFloat(Player, RumbleSlingshot, "Slingshot Rumble"s, "Strength of the rumble played when a slingshot fires (0 disables it)"s, 0.f, 3.f, 1.f);
PropFloat(Player, RumblePlunger, "Plunger Rumble"s, "Strength of the rumble played when the plunger tip strikes the ball or the ball lands on the plunger, scaled by the impact (0 disables it)"s, 0.f, 3.f, 1.f);
PropFloat(Player, RumbleFlipperButton, "Flipper Button Rumble"s, "Strength of the pulse played when a flipper fires on its button, whether or not it hits a ball (0 disables it). Ball hits on the flipper are the Flipper Contact Rumble."s, 0.f, 3.f, 0.5f);
PropFloat(Player, RumbleNudge, "Nudge Rumble"s, "Strength of the rumble played when the cabinet is nudged, scaled by the cabinet acceleration (0 disables it)"s, 0.f, 3.f, 1.f);
PropFloat(Player, RumbleBallBall, "Ball Collision Rumble"s, "Strength of the rumble played when two balls collide, scaled by the impact speed (0 disables it)"s, 0.f, 3.f, 1.f);
PropInt(Player, MinPhysLoopTime, "MinPhysLoopTime"s, ""s, 0, 1000, 0); // Legacy lag reduction hack (e.g. if script execution or physics takes very long, comes at the price of "slower" gameplay). Not supported by BGFX variant (due to its multithreaded loop)
PropIntUnbounded(Player, PhysicsMaxLoops, "Physics Max Loops"s,
   "Default maximum number of physics iterations per frame, above which the physics engine skips time to stay playable. Only used for tables that do not define their own value.\n"
   "This is somewhat hacky, and may cause gameplay issues. This should not be used anymore."s,
   (int)0xFFFFFFFFu);
PropIntUnbounded(Player, Autostart, "Autostart"s, ""s, 0);
PropIntUnbounded(Player, AutostartRetry, "AutostartRetry"s, ""s, 0);
PropBool(Player, asenable, "AutostartEnable"s, ""s, false);

// Mini frontend settings
PropString(Frontend, TableFolders, "Table Folders"s, "Semicolon separated list of root folders which are recursively scanned for tables (relative to the application folder if not absolute)"s, ""s);
PropBool(Frontend, SetupDone, "Setup Done"s, "Set when the startup wizard is finished or dismissed with 'Don't ask again': it is not auto opened anymore"s, false);
PropString(Frontend, DisplaySignature, "Display Signature"s, "Reserved, currently unused"s, ""s);
PropString(Frontend, ThemeFolders, "Theme Folders"s, "Semicolon separated list of root folders which are scanned for frontend themes (relative to the application folder if not absolute)"s, ""s);
PropString(Frontend, Theme, "Theme"s, "Selected frontend theme (theme folder name), empty to use the base theme"s, ""s);
PropString(Frontend, LastTable, ""s, "Last selected frontend table, used to restore the wheel position across sessions"s, ""s);
PropBool(Frontend, CacheDiscardStale, "Discard Stale Cache"s, "Delete table cache folders whose table is no longer present in the scanned folders"s, true);
PropEnum(Frontend, TextureCacheLimit, "Texture Cache Limit"s, "Number of most recently played tables whose texture cache is kept"s, int, 7, "None"s, "1 table"s, "2 tables"s, "5 tables"s, "10 tables"s, "25 tables"s, "50 tables"s, "Unlimited"s);
PropInt(Frontend, JukeboxIdleDelay, "Jukebox Idle Delay"s, "Seconds without meaningful frontend input before jukebox mode starts (0 = never)"s, 0, 86400, 120);
PropInt(Frontend, JukeboxTablePeriod, "Jukebox Table Period"s, "Seconds each table is shown before jukebox mode advances to the next random table"s, 1, 86400, 10);
PropBool(Frontend, JukeboxHideOverlays, "Hide Overlays In Jukebox Mode"s, "Hide the theme overlay media and the bottom input hint bar while jukebox mode is active"s, true);
PropBool(Frontend, TableAudio, "Table Audio"s, "Play the (Audio) media of the selected table while browsing"s, true);
PropInt(Frontend, TableAudioVolume, "Table Audio Volume"s, "Volume of the table audio medias, relative to the backglass volume"s, 0, 100, 100);
PropBool(Frontend, LaunchAudio, "Launch Audio"s, "Play the (AudioLaunch) media of a table when it is launched"s, true);
PropEnum(Frontend, NavFilter, "Table Filter"s, "Filter applied to the tables displayed in the frontend"s, int, 0, "No filter"s, "Favorites only"s, "By tag"s, "By manufacturer"s, "By year"s);
PropString(Frontend, NavFilterValue, "Table Filter Value"s, "Value of the frontend table filter (tag, manufacturer or decade start year depending on the filter type)"s, ""s);
PropEnum(Frontend, NavSort, "Table Sort"s, "Sort key of the tables displayed in the frontend"s, int, 0, "Title"s, "Year"s, "Manufacturer"s, "Last played"s, "Play count"s);
PropBool(Frontend, NavSortAscending, "Table Sort Ascending"s, "Sort frontend tables in ascending order of the sort key"s, true);
PropBool(Frontend, NavSortIgnoreArticles, "Ignore Leading Articles"s, "Ignore a leading 'The', 'A' or 'An' when sorting frontend tables by title"s, false);
PropEnum(Frontend, CaptureMode, "Capture Mode"s, "Type of table media captured by the frontend"s, int, 0, "Video"s, "Still image"s);
PropInt(Frontend, CaptureStartupWait, "Capture Startup Wait"s, "Seconds of attract mode simulated before capture starts"s, 0, 300, 30);
PropInt(Frontend, CaptureVideoLength, "Capture Video Length"s, "Maximum target video length in seconds (attract loop detection may produce a shorter video)"s, 1, 300, 30);
PropInt(Frontend, CaptureVideoFPS, "Capture Video FPS"s, "Frames per second of captured videos"s, 1, 120, 30);
PropInt(Frontend, CaptureVideoCRF, "Capture Video CRF"s, "x264 constant rate factor (lower is higher quality/larger files)"s, 0, 51, 20);
PropEnum(Frontend, CaptureVideoPreset, "Capture Video Preset"s, "x264 compression preset (slower presets compress better)"s, int, 5, "ultrafast"s, "superfast"s, "veryfast"s, "faster"s, "fast"s, "medium"s, "slow"s, "slower"s, "veryslow"s);
PropEnum(Frontend, CapturePlayfieldViewMode, "Capture Playfield View"s, "Playfield view mode override used for captures"s, int, 2, "System play mode"s, "Desktop"s, "Cabinet"s, "Full single screen"s);
PropBool(Frontend, CapturePlayfieldEnabled, "Capture Playfield"s, "Include the playfield in table media captures"s, true);
PropInt(Frontend, CapturePlayfieldWidth, "Capture Playfield Width"s, "Playfield capture width in pixels (0 = automatic/current output size)"s, 0, 8192, 0);
PropInt(Frontend, CapturePlayfieldHeight, "Capture Playfield Height"s, "Playfield capture height in pixels (0 = automatic/current output size)"s, 0, 8192, 0);
PropBool(Frontend, CaptureBackglassEnabled, "Capture Backglass"s, "Include the backglass in table media captures"s, false);
PropInt(Frontend, CaptureBackglassWidth, "Capture Backglass Width"s, "Backglass capture width in pixels (0 = automatic/current output size)"s, 0, 8192, 0);
PropInt(Frontend, CaptureBackglassHeight, "Capture Backglass Height"s, "Backglass capture height in pixels (0 = automatic/current output size)"s, 0, 8192, 0);
PropBool(Frontend, CaptureScoreViewEnabled, "Capture Score View"s, "Include the score view in table media captures"s, false);
PropInt(Frontend, CaptureScoreViewWidth, "Capture Score View Width"s, "Score view capture width in pixels (0 = automatic/current output size)"s, 0, 8192, 0);
PropInt(Frontend, CaptureScoreViewHeight, "Capture Score View Height"s, "Score view capture height in pixels (0 = automatic/current output size)"s, 0, 8192, 0);
PropBool(Frontend, CaptureTopperEnabled, "Capture Topper"s, "Include the topper in table media captures"s, false);
PropInt(Frontend, CaptureTopperWidth, "Capture Topper Width"s, "Topper capture width in pixels (0 = automatic/current output size)"s, 0, 8192, 0);
PropInt(Frontend, CaptureTopperHeight, "Capture Topper Height"s, "Topper capture height in pixels (0 = automatic/current output size)"s, 0, 8192, 0);

// UI & input settings
PropString(Input, Devices, "Devices"s, "List of known devices"s, ""s);

// Plumb settings
PropBool(Player, SimulatedPlumb, "Plumb Simulation"s, "Enable/Disable mechanical Tilt plumb simulation"s, true);
PropBool(Player, PlumbOverlay, "Plumb Overlay"s, "Display the mechanical Tilt plumb position indicator"s, true);
PropFloat(Player, PlumbDamping, "Plumb Damping"s, "Adjust plumb damping (how fast the plumb gets back to rest)"s, 0.f, 2.f, 0.2f);
PropFloat(Player, PlumbThresholdAngle, "Plumb Threshold"s, "Define threshold angle at which a Tilt is triggered"s, 0.15f, 15.f, 4.f);

// Nudge settings
PropEnum(Player, KeyboardNudgeMode, "Keyboard Nudge Mode"s, "Select how nudge is simulated when triggered from the keyboard."s, int, 2, "VP9 (simple push/retract)"s, "VPX 10.8 (cabinet model)"s, "VPX 10.9 (improved cabinet)"s);
PropFloat(Player, KeyboardNudgeStrength, "Keyboard Nudge Strength"s, "Strength of the keyboard nudging mode"s, 0.f, 2.f, 1.f);
PropFloat(Player, NudgeStrength, "Visual Nudge Strength"s, "Changes the visual effect/screen shaking when nudging the table"s, 0.f, 2.f, 1.f);
PropInt(Input, NudgeSensorCount, "Nudge Sensor Count"s, "Number of hardware nudge sensors defined"s, 0, 100, 0);

// Plunger settings
PropBool(Player, PlungerRetract, "One Second Retract"s, "Enable retracting the plunger after a 1 second press when using the digital plunger emulation through keyboard or joystick button"s, false);
PropInt(Input, PlungerSensorCount, "Plunger Sensor Count"s, "Number of hardware plunger sensors defined"s, 0, 100, 0);

// VR settings
#if SDL_PLATFORM_ANDROID && defined(ENABLE_XR)
// Android with VR is native Quest build, so force VR mode
PropEnum(PlayerVR, AskToTurnOn, "Enable VR"s, "Enabled: always use VR (asks to retry when the headset is not found)\nAutodetect: use VR when a headset is detected\nDisabled: never use VR\nVR is always off when playing from the editor"s, int, 0, "Enabled"s, "Autodetect"s, "Disabled"s);
#else
PropEnum(PlayerVR, AskToTurnOn, "Enable VR"s, "Enabled: always use VR (asks to retry when the headset is not found)\nAutodetect: use VR when a headset is detected\nDisabled: never use VR\nVR is always off when playing from the editor"s, int, 2, "Enabled"s, "Autodetect"s, "Disabled"s);
#endif
PropEnum(PlayerVR, DisplayRefreshRate, "Headset Refresh Rate"s, "Refresh rate requested from the headset when supported. Lower rates give the renderer more time per frame and avoid reprojected frames on standalone headsets"s, int, 0, "Runtime default"s, "72 Hz"s, "80 Hz"s, "90 Hz"s, "120 Hz"s);
PropFloatDyn(PlayerVR, RoomYaw, "Room Yaw"s, "VR room orientation around the vertical axis (headset tracking calibration)"s, -180.f, 180.f, 0.f);
PropFloatDyn(PlayerVR, RoomOffsetX, "Room Offset X"s, "VR room X offset to correct imprecise headset room positioning"s, -1000.f, 1000.f, 0.f);
PropFloatDyn(PlayerVR, RoomOffsetY, "Room Offset Y"s, "VR room Y offset to correct imprecise headset room positioning"s, -1000.f, 1000.f, 0.f);
PropFloatDyn(PlayerVR, RoomOffsetZ, "Room Offset Z"s, "VR room Z offset to correct imprecise headset room positioning (e.g. miscalibrated floor height)"s, -1000.f, 1000.f, 0.f);
PropFloatDyn(PlayerVR, TableOffsetY, "Table Y Offset"s,
   "Per table VR view Y offset to account for a non standard distance between end of playfield and end of lockbar border"s, -100.f, 100.f, 0.f);
PropFloatDyn(
   PlayerVR, TableOffsetZ, "Table Z Offset"s, "Per table VR view Z offset to account for undefined or imprecise glass height definition"s, -100.f, 100.f, 0.f);
PropFloat(PlayerVR, SeatedTilt, "Seated Play Tilt"s,
   "Tilt the cabinet toward the player for seated or reclined play (only changes the view, physics are unchanged)"s,
   -90.f, 90.f, 0.f);
PropBool(
   PlayerVR, UsePassthroughColor, "Color Keyed Passthrough"s, "Replace VR background by full black to allow color keyed passthrough (for example using Virtual Desktop, setting passthrough to sharp full black). On headsets with native passthrough (Meta Quest), the native passthrough is used instead"s, false);
PropEnum(PlayerVR, DesktopDisplay, "Desktop display"s, "Select the content to show on the desktop display while playing in VR"s, int, 1, "Disabled"s,
   "Playfield and other displays"s, "Playfield only"s, "Left eye"s, "Right eye"s, "Both eyes"s);
PropBool(PlayerVR, ShrinkDesktopDisplay, "Shrink desktop display"s, "Shrink the mirrored eye view to fit inside the desktop display"s, false);
PropBool(PlayerVR, AddBackglass, "Add Backglass"s, "Add a default backglass display to the scene"s, false);
PropBool(PlayerVR, SpatialAudioBackglass, "Backglass Spatial Audio"s,
   "Render backglass sounds as spatially positioned sources, binauralized for the VR headset"s, true);
PropBool(PlayerVR, SpatialAudioPlayfield, "Playfield Spatial Audio"s,
   "Render playfield sounds as spatially positioned sources, binauralized for the VR headset, instead of the legacy static pan/fade channel mixing"s, true);
PropFloatDyn(PlayerVR, ControllerCabYOffset, "Cabinet Y Offset"s, "Y offset to apply when using controller view centering"s, -150.f, 50.f, 0.f);
PropFloatDyn(PlayerVR, ControllerCabZOffset, "Cabinet Z Offset"s, "Z offset to apply when using controller view centering"s, -50.f, 50.f, 0.f);
PropFloatDyn(PlayerVR, ControllerCabWidthOffset, "Cabinet Width Offset"s,
   "Width offset added to the distance between the controllers to define the lockbar width when using controller view centering (only applies when a custom lockbar width is defined)"s,
   -50.f, 50.f, 0.f);
PropBool(PlayerVR, OverrideLockbarWidth, "Custom Lockbar Width"s,
   "Scale the virtual cabinet so that its lockbar matches the user defined lockbar width. If disabled, the cabinet is rendered at its native (table defined) size."s, true);
PropBool(PlayerVR, OverrideLockbarHeight, "Custom Lockbar Height"s,
   "Position the virtual cabinet so that its lockbar matches the user defined lockbar height. If disabled, the cabinet stands at its native (table defined) height."s, true);

// Physics override profiles
PropFloatUnbounded(Player, FlipperPhysicsMass0, "FlipperPhysicsMass0"s, ""s, 1.f);
PropFloatUnbounded(Player, FlipperPhysicsStrength0, "FlipperPhysicsStrength0"s, ""s, 2200.f);
PropFloatUnbounded(Player, FlipperPhysicsElasticity0, "FlipperPhysicsElasticity0"s, ""s, 0.8f);
PropFloatUnbounded(Player, FlipperPhysicsScatter0, "FlipperPhysicsScatter0"s, ""s, 0.f);
PropFloatUnbounded(Player, FlipperPhysicsReturnStrength0, "FlipperPhysicsReturnStrength0"s, ""s, 0.058f);
PropFloatUnbounded(Player, FlipperPhysicsElasticityFalloff0, "FlipperPhysicsElasticityFalloff0"s, ""s, 0.43f);
PropFloatUnbounded(Player, FlipperPhysicsFriction0, "FlipperPhysicsFriction0"s, ""s, 0.6f);
PropFloatUnbounded(Player, FlipperPhysicsCoilRampUp0, "FlipperPhysicsCoilRampUp0"s, ""s, 3.f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorque0, "FlipperPhysicsEOSTorque0"s, ""s, 0.75f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorqueAngle0, "FlipperPhysicsEOSTorqueAngle0"s, ""s, 6.f);
PropFloatUnbounded(Player, TablePhysicsGravityConstant0, "TablePhysicsGravityConstant0"s, ""s, DEFAULT_TABLE_GRAVITY);
PropFloatUnbounded(Player, TablePhysicsContactFriction0, "TablePhysicsContactFriction0"s, ""s, DEFAULT_TABLE_CONTACTFRICTION);
PropFloatUnbounded(Player, TablePhysicsElasticity0, "TablePhysicsElasticity0"s, ""s, DEFAULT_TABLE_ELASTICITY);
PropFloatUnbounded(Player, TablePhysicsElasticityFalloff0, "TablePhysicsElasticityFalloff0"s, ""s, DEFAULT_TABLE_ELASTICITY_FALLOFF);
PropFloatUnbounded(Player, TablePhysicsScatterAngle0, "TablePhysicsScatterAngle0"s, ""s, DEFAULT_TABLE_PFSCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsContactScatterAngle0, "TablePhysicsContactScatterAngle0"s, ""s, DEFAULT_TABLE_SCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsMinSlope0, "TablePhysicsMinSlope0"s, ""s, DEFAULT_TABLE_MIN_SLOPE);
PropFloatUnbounded(Player, TablePhysicsMaxSlope0, "TablePhysicsMaxSlope0"s, ""s, DEFAULT_TABLE_MAX_SLOPE);
PropString(Player, PhysicsSetName0, "PhysicsSetName0"s, ""s, "Set 1"s);

PropFloatUnbounded(Player, FlipperPhysicsMass1, "FlipperPhysicsMass1"s, ""s, 1.f);
PropFloatUnbounded(Player, FlipperPhysicsStrength1, "FlipperPhysicsStrength1"s, ""s, 2200.f);
PropFloatUnbounded(Player, FlipperPhysicsElasticity1, "FlipperPhysicsElasticity1"s, ""s, 0.8f);
PropFloatUnbounded(Player, FlipperPhysicsScatter1, "FlipperPhysicsScatter1"s, ""s, 0.f);
PropFloatUnbounded(Player, FlipperPhysicsReturnStrength1, "FlipperPhysicsReturnStrength1"s, ""s, 0.058f);
PropFloatUnbounded(Player, FlipperPhysicsElasticityFalloff1, "FlipperPhysicsElasticityFalloff1"s, ""s, 0.43f);
PropFloatUnbounded(Player, FlipperPhysicsFriction1, "FlipperPhysicsFriction1"s, ""s, 0.6f);
PropFloatUnbounded(Player, FlipperPhysicsCoilRampUp1, "FlipperPhysicsCoilRampUp1"s, ""s, 3.f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorque1, "FlipperPhysicsEOSTorque1"s, ""s, 0.75f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorqueAngle1, "FlipperPhysicsEOSTorqueAngle1"s, ""s, 6.f);
PropFloatUnbounded(Player, TablePhysicsGravityConstant1, "TablePhysicsGravityConstant1"s, ""s, DEFAULT_TABLE_GRAVITY);
PropFloatUnbounded(Player, TablePhysicsContactFriction1, "TablePhysicsContactFriction1"s, ""s, DEFAULT_TABLE_CONTACTFRICTION);
PropFloatUnbounded(Player, TablePhysicsElasticity1, "TablePhysicsElasticity1"s, ""s, DEFAULT_TABLE_ELASTICITY);
PropFloatUnbounded(Player, TablePhysicsElasticityFalloff1, "TablePhysicsElasticityFalloff1"s, ""s, DEFAULT_TABLE_ELASTICITY_FALLOFF);
PropFloatUnbounded(Player, TablePhysicsScatterAngle1, "TablePhysicsScatterAngle1"s, ""s, DEFAULT_TABLE_PFSCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsContactScatterAngle1, "TablePhysicsContactScatterAngle1"s, ""s, DEFAULT_TABLE_SCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsMinSlope1, "TablePhysicsMinSlope1"s, ""s, DEFAULT_TABLE_MIN_SLOPE);
PropFloatUnbounded(Player, TablePhysicsMaxSlope1, "TablePhysicsMaxSlope1"s, ""s, DEFAULT_TABLE_MAX_SLOPE);
PropString(Player, PhysicsSetName1, "PhysicsSetName1"s, ""s, "Set 2"s);

PropFloatUnbounded(Player, FlipperPhysicsMass2, "FlipperPhysicsMass2"s, ""s, 1.f);
PropFloatUnbounded(Player, FlipperPhysicsStrength2, "FlipperPhysicsStrength2"s, ""s, 2200.f);
PropFloatUnbounded(Player, FlipperPhysicsElasticity2, "FlipperPhysicsElasticity2"s, ""s, 0.8f);
PropFloatUnbounded(Player, FlipperPhysicsScatter2, "FlipperPhysicsScatter2"s, ""s, 0.f);
PropFloatUnbounded(Player, FlipperPhysicsReturnStrength2, "FlipperPhysicsReturnStrength2"s, ""s, 0.058f);
PropFloatUnbounded(Player, FlipperPhysicsElasticityFalloff2, "FlipperPhysicsElasticityFalloff2"s, ""s, 0.43f);
PropFloatUnbounded(Player, FlipperPhysicsFriction2, "FlipperPhysicsFriction2"s, ""s, 0.6f);
PropFloatUnbounded(Player, FlipperPhysicsCoilRampUp2, "FlipperPhysicsCoilRampUp2"s, ""s, 3.f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorque2, "FlipperPhysicsEOSTorque2"s, ""s, 0.75f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorqueAngle2, "FlipperPhysicsEOSTorqueAngle2"s, ""s, 6.f);
PropFloatUnbounded(Player, TablePhysicsGravityConstant2, "TablePhysicsGravityConstant2"s, ""s, DEFAULT_TABLE_GRAVITY);
PropFloatUnbounded(Player, TablePhysicsContactFriction2, "TablePhysicsContactFriction2"s, ""s, DEFAULT_TABLE_CONTACTFRICTION);
PropFloatUnbounded(Player, TablePhysicsElasticity2, "TablePhysicsElasticity2"s, ""s, DEFAULT_TABLE_ELASTICITY);
PropFloatUnbounded(Player, TablePhysicsElasticityFalloff2, "TablePhysicsElasticityFalloff2"s, ""s, DEFAULT_TABLE_ELASTICITY_FALLOFF);
PropFloatUnbounded(Player, TablePhysicsScatterAngle2, "TablePhysicsScatterAngle2"s, ""s, DEFAULT_TABLE_PFSCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsContactScatterAngle2, "TablePhysicsContactScatterAngle2"s, ""s, DEFAULT_TABLE_SCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsMinSlope2, "TablePhysicsMinSlope2"s, ""s, DEFAULT_TABLE_MIN_SLOPE);
PropFloatUnbounded(Player, TablePhysicsMaxSlope2, "TablePhysicsMaxSlope2"s, ""s, DEFAULT_TABLE_MAX_SLOPE);
PropString(Player, PhysicsSetName2, "PhysicsSetName2"s, ""s, "Set 3"s);

PropFloatUnbounded(Player, FlipperPhysicsMass3, "FlipperPhysicsMass3"s, ""s, 1.f);
PropFloatUnbounded(Player, FlipperPhysicsStrength3, "FlipperPhysicsStrength3"s, ""s, 2200.f);
PropFloatUnbounded(Player, FlipperPhysicsElasticity3, "FlipperPhysicsElasticity3"s, ""s, 0.8f);
PropFloatUnbounded(Player, FlipperPhysicsScatter3, "FlipperPhysicsScatter3"s, ""s, 0.f);
PropFloatUnbounded(Player, FlipperPhysicsReturnStrength3, "FlipperPhysicsReturnStrength3"s, ""s, 0.058f);
PropFloatUnbounded(Player, FlipperPhysicsElasticityFalloff3, "FlipperPhysicsElasticityFalloff3"s, ""s, 0.43f);
PropFloatUnbounded(Player, FlipperPhysicsFriction3, "FlipperPhysicsFriction3"s, ""s, 0.6f);
PropFloatUnbounded(Player, FlipperPhysicsCoilRampUp3, "FlipperPhysicsCoilRampUp3"s, ""s, 3.f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorque3, "FlipperPhysicsEOSTorque3"s, ""s, 0.75f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorqueAngle3, "FlipperPhysicsEOSTorqueAngle3"s, ""s, 6.f);
PropFloatUnbounded(Player, TablePhysicsGravityConstant3, "TablePhysicsGravityConstant3"s, ""s, DEFAULT_TABLE_GRAVITY);
PropFloatUnbounded(Player, TablePhysicsContactFriction3, "TablePhysicsContactFriction3"s, ""s, DEFAULT_TABLE_CONTACTFRICTION);
PropFloatUnbounded(Player, TablePhysicsElasticity3, "TablePhysicsElasticity3"s, ""s, DEFAULT_TABLE_ELASTICITY);
PropFloatUnbounded(Player, TablePhysicsElasticityFalloff3, "TablePhysicsElasticityFalloff3"s, ""s, DEFAULT_TABLE_ELASTICITY_FALLOFF);
PropFloatUnbounded(Player, TablePhysicsScatterAngle3, "TablePhysicsScatterAngle3"s, ""s, DEFAULT_TABLE_PFSCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsContactScatterAngle3, "TablePhysicsContactScatterAngle3"s, ""s, DEFAULT_TABLE_SCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsMinSlope3, "TablePhysicsMinSlope3"s, ""s, DEFAULT_TABLE_MIN_SLOPE);
PropFloatUnbounded(Player, TablePhysicsMaxSlope3, "TablePhysicsMaxSlope3"s, ""s, DEFAULT_TABLE_MAX_SLOPE);
PropString(Player, PhysicsSetName3, "PhysicsSetName3"s, ""s, "Set 4"s);

PropFloatUnbounded(Player, FlipperPhysicsMass4, "FlipperPhysicsMass4"s, ""s, 1.f);
PropFloatUnbounded(Player, FlipperPhysicsStrength4, "FlipperPhysicsStrength4"s, ""s, 2200.f);
PropFloatUnbounded(Player, FlipperPhysicsElasticity4, "FlipperPhysicsElasticity4"s, ""s, 0.8f);
PropFloatUnbounded(Player, FlipperPhysicsScatter4, "FlipperPhysicsScatter4"s, ""s, 0.f);
PropFloatUnbounded(Player, FlipperPhysicsReturnStrength4, "FlipperPhysicsReturnStrength4"s, ""s, 0.058f);
PropFloatUnbounded(Player, FlipperPhysicsElasticityFalloff4, "FlipperPhysicsElasticityFalloff4"s, ""s, 0.43f);
PropFloatUnbounded(Player, FlipperPhysicsFriction4, "FlipperPhysicsFriction4"s, ""s, 0.6f);
PropFloatUnbounded(Player, FlipperPhysicsCoilRampUp4, "FlipperPhysicsCoilRampUp4"s, ""s, 3.f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorque4, "FlipperPhysicsEOSTorque4"s, ""s, 0.75f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorqueAngle4, "FlipperPhysicsEOSTorqueAngle4"s, ""s, 6.f);
PropFloatUnbounded(Player, TablePhysicsGravityConstant4, "TablePhysicsGravityConstant4"s, ""s, DEFAULT_TABLE_GRAVITY);
PropFloatUnbounded(Player, TablePhysicsContactFriction4, "TablePhysicsContactFriction4"s, ""s, DEFAULT_TABLE_CONTACTFRICTION);
PropFloatUnbounded(Player, TablePhysicsElasticity4, "TablePhysicsElasticity4"s, ""s, DEFAULT_TABLE_ELASTICITY);
PropFloatUnbounded(Player, TablePhysicsElasticityFalloff4, "TablePhysicsElasticityFalloff4"s, ""s, DEFAULT_TABLE_ELASTICITY_FALLOFF);
PropFloatUnbounded(Player, TablePhysicsScatterAngle4, "TablePhysicsScatterAngle4"s, ""s, DEFAULT_TABLE_PFSCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsContactScatterAngle4, "TablePhysicsContactScatterAngle4"s, ""s, DEFAULT_TABLE_SCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsMinSlope4, "TablePhysicsMinSlope4"s, ""s, DEFAULT_TABLE_MIN_SLOPE);
PropFloatUnbounded(Player, TablePhysicsMaxSlope4, "TablePhysicsMaxSlope4"s, ""s, DEFAULT_TABLE_MAX_SLOPE);
PropString(Player, PhysicsSetName4, "PhysicsSetName4"s, ""s, "Set 5"s);

PropFloatUnbounded(Player, FlipperPhysicsMass5, "FlipperPhysicsMass5"s, ""s, 1.f);
PropFloatUnbounded(Player, FlipperPhysicsStrength5, "FlipperPhysicsStrength5"s, ""s, 2200.f);
PropFloatUnbounded(Player, FlipperPhysicsElasticity5, "FlipperPhysicsElasticity5"s, ""s, 0.8f);
PropFloatUnbounded(Player, FlipperPhysicsScatter5, "FlipperPhysicsScatter5"s, ""s, 0.f);
PropFloatUnbounded(Player, FlipperPhysicsReturnStrength5, "FlipperPhysicsReturnStrength5"s, ""s, 0.058f);
PropFloatUnbounded(Player, FlipperPhysicsElasticityFalloff5, "FlipperPhysicsElasticityFalloff5"s, ""s, 0.43f);
PropFloatUnbounded(Player, FlipperPhysicsFriction5, "FlipperPhysicsFriction5"s, ""s, 0.6f);
PropFloatUnbounded(Player, FlipperPhysicsCoilRampUp5, "FlipperPhysicsCoilRampUp5"s, ""s, 3.f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorque5, "FlipperPhysicsEOSTorque5"s, ""s, 0.75f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorqueAngle5, "FlipperPhysicsEOSTorqueAngle5"s, ""s, 6.f);
PropFloatUnbounded(Player, TablePhysicsGravityConstant5, "TablePhysicsGravityConstant5"s, ""s, DEFAULT_TABLE_GRAVITY);
PropFloatUnbounded(Player, TablePhysicsContactFriction5, "TablePhysicsContactFriction5"s, ""s, DEFAULT_TABLE_CONTACTFRICTION);
PropFloatUnbounded(Player, TablePhysicsElasticity5, "TablePhysicsElasticity5"s, ""s, DEFAULT_TABLE_ELASTICITY);
PropFloatUnbounded(Player, TablePhysicsElasticityFalloff5, "TablePhysicsElasticityFalloff5"s, ""s, DEFAULT_TABLE_ELASTICITY_FALLOFF);
PropFloatUnbounded(Player, TablePhysicsScatterAngle5, "TablePhysicsScatterAngle5"s, ""s, DEFAULT_TABLE_PFSCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsContactScatterAngle5, "TablePhysicsContactScatterAngle5"s, ""s, DEFAULT_TABLE_SCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsMinSlope5, "TablePhysicsMinSlope5"s, ""s, DEFAULT_TABLE_MIN_SLOPE);
PropFloatUnbounded(Player, TablePhysicsMaxSlope5, "TablePhysicsMaxSlope5"s, ""s, DEFAULT_TABLE_MAX_SLOPE);
PropString(Player, PhysicsSetName5, "PhysicsSetName5"s, ""s, "Set 6"s);

PropFloatUnbounded(Player, FlipperPhysicsMass6, "FlipperPhysicsMass6"s, ""s, 1.f);
PropFloatUnbounded(Player, FlipperPhysicsStrength6, "FlipperPhysicsStrength6"s, ""s, 2200.f);
PropFloatUnbounded(Player, FlipperPhysicsElasticity6, "FlipperPhysicsElasticity6"s, ""s, 0.8f);
PropFloatUnbounded(Player, FlipperPhysicsScatter6, "FlipperPhysicsScatter6"s, ""s, 0.f);
PropFloatUnbounded(Player, FlipperPhysicsReturnStrength6, "FlipperPhysicsReturnStrength6"s, ""s, 0.058f);
PropFloatUnbounded(Player, FlipperPhysicsElasticityFalloff6, "FlipperPhysicsElasticityFalloff6"s, ""s, 0.43f);
PropFloatUnbounded(Player, FlipperPhysicsFriction6, "FlipperPhysicsFriction6"s, ""s, 0.6f);
PropFloatUnbounded(Player, FlipperPhysicsCoilRampUp6, "FlipperPhysicsCoilRampUp6"s, ""s, 3.f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorque6, "FlipperPhysicsEOSTorque6"s, ""s, 0.75f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorqueAngle6, "FlipperPhysicsEOSTorqueAngle6"s, ""s, 6.f);
PropFloatUnbounded(Player, TablePhysicsGravityConstant6, "TablePhysicsGravityConstant6"s, ""s, DEFAULT_TABLE_GRAVITY);
PropFloatUnbounded(Player, TablePhysicsContactFriction6, "TablePhysicsContactFriction6"s, ""s, DEFAULT_TABLE_CONTACTFRICTION);
PropFloatUnbounded(Player, TablePhysicsElasticity6, "TablePhysicsElasticity6"s, ""s, DEFAULT_TABLE_ELASTICITY);
PropFloatUnbounded(Player, TablePhysicsElasticityFalloff6, "TablePhysicsElasticityFalloff6"s, ""s, DEFAULT_TABLE_ELASTICITY_FALLOFF);
PropFloatUnbounded(Player, TablePhysicsScatterAngle6, "TablePhysicsScatterAngle6"s, ""s, DEFAULT_TABLE_PFSCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsContactScatterAngle6, "TablePhysicsContactScatterAngle6"s, ""s, DEFAULT_TABLE_SCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsMinSlope6, "TablePhysicsMinSlope6"s, ""s, DEFAULT_TABLE_MIN_SLOPE);
PropFloatUnbounded(Player, TablePhysicsMaxSlope6, "TablePhysicsMaxSlope6"s, ""s, DEFAULT_TABLE_MAX_SLOPE);
PropString(Player, PhysicsSetName6, "PhysicsSetName6"s, ""s, "Set 7"s);

PropFloatUnbounded(Player, FlipperPhysicsMass7, "FlipperPhysicsMass7"s, ""s, 1.f);
PropFloatUnbounded(Player, FlipperPhysicsStrength7, "FlipperPhysicsStrength7"s, ""s, 2200.f);
PropFloatUnbounded(Player, FlipperPhysicsElasticity7, "FlipperPhysicsElasticity7"s, ""s, 0.8f);
PropFloatUnbounded(Player, FlipperPhysicsScatter7, "FlipperPhysicsScatter7"s, ""s, 0.f);
PropFloatUnbounded(Player, FlipperPhysicsReturnStrength7, "FlipperPhysicsReturnStrength7"s, ""s, 0.058f);
PropFloatUnbounded(Player, FlipperPhysicsElasticityFalloff7, "FlipperPhysicsElasticityFalloff7"s, ""s, 0.43f);
PropFloatUnbounded(Player, FlipperPhysicsFriction7, "FlipperPhysicsFriction7"s, ""s, 0.6f);
PropFloatUnbounded(Player, FlipperPhysicsCoilRampUp7, "FlipperPhysicsCoilRampUp7"s, ""s, 3.f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorque7, "FlipperPhysicsEOSTorque7"s, ""s, 0.75f);
PropFloatUnbounded(Player, FlipperPhysicsEOSTorqueAngle7, "FlipperPhysicsEOSTorqueAngle7"s, ""s, 6.f);
PropFloatUnbounded(Player, TablePhysicsGravityConstant7, "TablePhysicsGravityConstant7"s, ""s, DEFAULT_TABLE_GRAVITY);
PropFloatUnbounded(Player, TablePhysicsContactFriction7, "TablePhysicsContactFriction7"s, ""s, DEFAULT_TABLE_CONTACTFRICTION);
PropFloatUnbounded(Player, TablePhysicsElasticity7, "TablePhysicsElasticity7"s, ""s, DEFAULT_TABLE_ELASTICITY);
PropFloatUnbounded(Player, TablePhysicsElasticityFalloff7, "TablePhysicsElasticityFalloff7"s, ""s, DEFAULT_TABLE_ELASTICITY_FALLOFF);
PropFloatUnbounded(Player, TablePhysicsScatterAngle7, "TablePhysicsScatterAngle7"s, ""s, DEFAULT_TABLE_PFSCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsContactScatterAngle7, "TablePhysicsContactScatterAngle7"s, ""s, DEFAULT_TABLE_SCATTERANGLE);
PropFloatUnbounded(Player, TablePhysicsMinSlope7, "TablePhysicsMinSlope7"s, ""s, DEFAULT_TABLE_MIN_SLOPE);
PropFloatUnbounded(Player, TablePhysicsMaxSlope7, "TablePhysicsMaxSlope7"s, ""s, DEFAULT_TABLE_MAX_SLOPE);
PropString(Player, PhysicsSetName7, "PhysicsSetName7"s, ""s, "Set 8"s);

PropArray(Player, FlipperPhysicsMass, float, Float, Float, m_propPlayer_FlipperPhysicsMass0, m_propPlayer_FlipperPhysicsMass1, m_propPlayer_FlipperPhysicsMass2,
   m_propPlayer_FlipperPhysicsMass3, m_propPlayer_FlipperPhysicsMass4, m_propPlayer_FlipperPhysicsMass5, m_propPlayer_FlipperPhysicsMass6, m_propPlayer_FlipperPhysicsMass7);
PropArray(Player, FlipperPhysicsStrength, float, Float, Float, m_propPlayer_FlipperPhysicsStrength0, m_propPlayer_FlipperPhysicsStrength1, m_propPlayer_FlipperPhysicsStrength2,
   m_propPlayer_FlipperPhysicsStrength3, m_propPlayer_FlipperPhysicsStrength4, m_propPlayer_FlipperPhysicsStrength5, m_propPlayer_FlipperPhysicsStrength6,
   m_propPlayer_FlipperPhysicsStrength7);
PropArray(Player, FlipperPhysicsElasticity, float, Float, Float, m_propPlayer_FlipperPhysicsElasticity0, m_propPlayer_FlipperPhysicsElasticity1, m_propPlayer_FlipperPhysicsElasticity2,
   m_propPlayer_FlipperPhysicsElasticity3, m_propPlayer_FlipperPhysicsElasticity4, m_propPlayer_FlipperPhysicsElasticity5, m_propPlayer_FlipperPhysicsElasticity6,
   m_propPlayer_FlipperPhysicsElasticity7);
PropArray(Player, FlipperPhysicsScatter, float, Float, Float, m_propPlayer_FlipperPhysicsScatter0, m_propPlayer_FlipperPhysicsScatter1, m_propPlayer_FlipperPhysicsScatter2,
   m_propPlayer_FlipperPhysicsScatter3, m_propPlayer_FlipperPhysicsScatter4, m_propPlayer_FlipperPhysicsScatter5, m_propPlayer_FlipperPhysicsScatter6, m_propPlayer_FlipperPhysicsScatter7);
PropArray(Player, FlipperPhysicsReturnStrength, float, Float, Float, m_propPlayer_FlipperPhysicsReturnStrength0, m_propPlayer_FlipperPhysicsReturnStrength1,
   m_propPlayer_FlipperPhysicsReturnStrength2, m_propPlayer_FlipperPhysicsReturnStrength3, m_propPlayer_FlipperPhysicsReturnStrength4, m_propPlayer_FlipperPhysicsReturnStrength5,
   m_propPlayer_FlipperPhysicsReturnStrength6, m_propPlayer_FlipperPhysicsReturnStrength7);
PropArray(Player, FlipperPhysicsElasticityFalloff, float, Float, Float, m_propPlayer_FlipperPhysicsElasticityFalloff0, m_propPlayer_FlipperPhysicsElasticityFalloff1,
   m_propPlayer_FlipperPhysicsElasticityFalloff2, m_propPlayer_FlipperPhysicsElasticityFalloff3, m_propPlayer_FlipperPhysicsElasticityFalloff4, m_propPlayer_FlipperPhysicsElasticityFalloff5,
   m_propPlayer_FlipperPhysicsElasticityFalloff6, m_propPlayer_FlipperPhysicsElasticityFalloff7);
PropArray(Player, FlipperPhysicsFriction, float, Float, Float, m_propPlayer_FlipperPhysicsFriction0, m_propPlayer_FlipperPhysicsFriction1, m_propPlayer_FlipperPhysicsFriction2,
   m_propPlayer_FlipperPhysicsFriction3, m_propPlayer_FlipperPhysicsFriction4, m_propPlayer_FlipperPhysicsFriction5, m_propPlayer_FlipperPhysicsFriction6,
   m_propPlayer_FlipperPhysicsFriction7);
PropArray(Player, FlipperPhysicsCoilRampUp, float, Float, Float, m_propPlayer_FlipperPhysicsCoilRampUp0, m_propPlayer_FlipperPhysicsCoilRampUp1, m_propPlayer_FlipperPhysicsCoilRampUp2,
   m_propPlayer_FlipperPhysicsCoilRampUp3, m_propPlayer_FlipperPhysicsCoilRampUp4, m_propPlayer_FlipperPhysicsCoilRampUp5, m_propPlayer_FlipperPhysicsCoilRampUp6,
   m_propPlayer_FlipperPhysicsCoilRampUp7);
PropArray(Player, FlipperPhysicsEOSTorque, float, Float, Float, m_propPlayer_FlipperPhysicsEOSTorque0, m_propPlayer_FlipperPhysicsEOSTorque1, m_propPlayer_FlipperPhysicsEOSTorque2,
   m_propPlayer_FlipperPhysicsEOSTorque3, m_propPlayer_FlipperPhysicsEOSTorque4, m_propPlayer_FlipperPhysicsEOSTorque5, m_propPlayer_FlipperPhysicsEOSTorque6,
   m_propPlayer_FlipperPhysicsEOSTorque7);
PropArray(Player, FlipperPhysicsEOSTorqueAngle, float, Float, Float, m_propPlayer_FlipperPhysicsEOSTorqueAngle0, m_propPlayer_FlipperPhysicsEOSTorqueAngle1,
   m_propPlayer_FlipperPhysicsEOSTorqueAngle2, m_propPlayer_FlipperPhysicsEOSTorqueAngle3, m_propPlayer_FlipperPhysicsEOSTorqueAngle4, m_propPlayer_FlipperPhysicsEOSTorqueAngle5,
   m_propPlayer_FlipperPhysicsEOSTorqueAngle6, m_propPlayer_FlipperPhysicsEOSTorqueAngle7);

PropArray(Player, TablePhysicsGravityConstant, float, Float, Float, m_propPlayer_TablePhysicsGravityConstant0, m_propPlayer_TablePhysicsGravityConstant1,
   m_propPlayer_TablePhysicsGravityConstant2, m_propPlayer_TablePhysicsGravityConstant3, m_propPlayer_TablePhysicsGravityConstant4, m_propPlayer_TablePhysicsGravityConstant5,
   m_propPlayer_TablePhysicsGravityConstant6, m_propPlayer_TablePhysicsGravityConstant7);
PropArray(Player, TablePhysicsContactFriction, float, Float, Float, m_propPlayer_TablePhysicsContactFriction0, m_propPlayer_TablePhysicsContactFriction1,
   m_propPlayer_TablePhysicsContactFriction2, m_propPlayer_TablePhysicsContactFriction3, m_propPlayer_TablePhysicsContactFriction4, m_propPlayer_TablePhysicsContactFriction5,
   m_propPlayer_TablePhysicsContactFriction6, m_propPlayer_TablePhysicsContactFriction7);
PropArray(Player, TablePhysicsElasticity, float, Float, Float, m_propPlayer_TablePhysicsElasticity0, m_propPlayer_TablePhysicsElasticity1, m_propPlayer_TablePhysicsElasticity2,
   m_propPlayer_TablePhysicsElasticity3, m_propPlayer_TablePhysicsElasticity4, m_propPlayer_TablePhysicsElasticity5, m_propPlayer_TablePhysicsElasticity6,
   m_propPlayer_TablePhysicsElasticity7);
PropArray(Player, TablePhysicsElasticityFalloff, float, Float, Float, m_propPlayer_TablePhysicsElasticityFalloff0, m_propPlayer_TablePhysicsElasticityFalloff1,
   m_propPlayer_TablePhysicsElasticityFalloff2, m_propPlayer_TablePhysicsElasticityFalloff3, m_propPlayer_TablePhysicsElasticityFalloff4, m_propPlayer_TablePhysicsElasticityFalloff5,
   m_propPlayer_TablePhysicsElasticityFalloff6, m_propPlayer_TablePhysicsElasticityFalloff7);
PropArray(Player, TablePhysicsScatterAngle, float, Float, Float, m_propPlayer_TablePhysicsScatterAngle0, m_propPlayer_TablePhysicsScatterAngle1, m_propPlayer_TablePhysicsScatterAngle2,
   m_propPlayer_TablePhysicsScatterAngle3, m_propPlayer_TablePhysicsScatterAngle4, m_propPlayer_TablePhysicsScatterAngle5, m_propPlayer_TablePhysicsScatterAngle6,
   m_propPlayer_TablePhysicsScatterAngle7);
PropArray(Player, TablePhysicsContactScatterAngle, float, Float, Float, m_propPlayer_TablePhysicsContactScatterAngle0, m_propPlayer_TablePhysicsContactScatterAngle1,
   m_propPlayer_TablePhysicsContactScatterAngle2, m_propPlayer_TablePhysicsContactScatterAngle3, m_propPlayer_TablePhysicsContactScatterAngle4, m_propPlayer_TablePhysicsContactScatterAngle5,
   m_propPlayer_TablePhysicsContactScatterAngle6, m_propPlayer_TablePhysicsContactScatterAngle7);
PropArray(Player, TablePhysicsMinSlope, float, Float, Float, m_propPlayer_TablePhysicsMinSlope0, m_propPlayer_TablePhysicsMinSlope1, m_propPlayer_TablePhysicsMinSlope2,
   m_propPlayer_TablePhysicsMinSlope3, m_propPlayer_TablePhysicsMinSlope4, m_propPlayer_TablePhysicsMinSlope5, m_propPlayer_TablePhysicsMinSlope6, m_propPlayer_TablePhysicsMinSlope7);
PropArray(Player, TablePhysicsMaxSlope, float, Float, Float, m_propPlayer_TablePhysicsMaxSlope0, m_propPlayer_TablePhysicsMaxSlope1, m_propPlayer_TablePhysicsMaxSlope2,
   m_propPlayer_TablePhysicsMaxSlope3, m_propPlayer_TablePhysicsMaxSlope4, m_propPlayer_TablePhysicsMaxSlope5, m_propPlayer_TablePhysicsMaxSlope6, m_propPlayer_TablePhysicsMaxSlope7);
PropArray(Player, PhysicsSetName, string, String, String, m_propPlayer_PhysicsSetName0, m_propPlayer_PhysicsSetName1, m_propPlayer_PhysicsSetName2, m_propPlayer_PhysicsSetName3,
   m_propPlayer_PhysicsSetName4, m_propPlayer_PhysicsSetName5, m_propPlayer_PhysicsSetName6, m_propPlayer_PhysicsSetName7);

// Stereo settings
PropBool(Player, Stereo3DEnabled, "Enable Stereo Rendering"s, "Allow to temporarily disable stereo rendering (currently unused: stereo starts enabled, and is toggled with the 'Select Stereo Mode' key while playing)"s, true);
PropEnum(Player, Stereo3D, "Stereo rendering"s, "Stereo rendering mode"s, StereoMode, 0, "Disabled"s, "Top / Bottom"s, "Interlaced (e.g. LG TVs)"s, "Flipped Interlaced (e.g. LG TVs)"s,
   "Side by Side"s, "Anaglyph Red/Cyan"s, "Anaglyph Green/Magenta"s, "Anaglyph Blue/Amber"s, "Anaglyph Cyan/Red"s, "Anaglyph Magenta/Green"s, "Anaglyph Amber/Blue"s, "Anaglyph Custom 1"s,
   "Anaglyph Custom 2"s, "Anaglyph Custom 3"s, "Anaglyph Custom 4"s);
PropFloat(Player, Stereo3DEyeSeparation, "Eye distance"s, "Physical distance (mm) between eyes"s, 5.f, 200.f, 63.f);
PropFloat(Player, Stereo3DBrightness, "Stereo Brightness"s, "Brightness adjustment applied to anaglyph stereo rendering"s, 0.f, 2.f, 1.f);
PropFloat(Player, Stereo3DSaturation, "Stereo Saturation"s, "Saturation adjustment applied to anaglyph stereo rendering"s, 0.f, 2.f, 1.f);
PropFloat(Player, Stereo3DDefocus, "Anaglyph Defocus"s, "Defocusing of the eye behind the darker filter of the glasses, applied to anaglyph stereo rendering.\nThis may help to keep the depth perception with less ghosting/retinal rivalry."s, 0.f, 1.f, 0.f);
PropFloat(Player, Stereo3DLeftContrast, "Anaglyph Left Contrast"s, "Left eye contrast adjustment applied to anaglyph stereo rendering"s, 0.f, 2.f, 1.f);
PropFloat(Player, Stereo3DRightContrast, "Anaglyph Right Contrast"s, "Right eye contrast adjustment applied to anaglyph stereo rendering"s, 0.f, 2.f, 1.f);
PropEnum(Player, Anaglyph1Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropEnum(Player, Anaglyph2Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropEnum(Player, Anaglyph3Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropEnum(Player, Anaglyph4Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropEnum(Player, Anaglyph5Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropEnum(Player, Anaglyph6Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropEnum(Player, Anaglyph7Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropEnum(Player, Anaglyph8Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropEnum(Player, Anaglyph9Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropEnum(Player, Anaglyph10Filter, "Anaglyph Filter"s, "Anaglyph filter"s, int, 2, "None"s, "Dubois"s, "Luminance"s, "Deghost"s);
PropArray(Player, AnaglyphFilter, int, Int, Int, m_propPlayer_Anaglyph1Filter, m_propPlayer_Anaglyph2Filter, m_propPlayer_Anaglyph3Filter, m_propPlayer_Anaglyph4Filter,
   m_propPlayer_Anaglyph5Filter, m_propPlayer_Anaglyph6Filter, m_propPlayer_Anaglyph7Filter, m_propPlayer_Anaglyph8Filter, m_propPlayer_Anaglyph9Filter, m_propPlayer_Anaglyph10Filter);
PropFloat(Player, Anaglyph1DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropFloat(Player, Anaglyph2DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropFloat(Player, Anaglyph3DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropFloat(Player, Anaglyph4DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropFloat(Player, Anaglyph5DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropFloat(Player, Anaglyph6DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropFloat(Player, Anaglyph7DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropFloat(Player, Anaglyph8DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropFloat(Player, Anaglyph9DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropFloat(Player, Anaglyph10DynDesat, "Anaglyph Dyn. Desat"s, "Dynamic desaturation selectively desaturates (turns to greyscale) colors that would otherwise cause retinal rivalry (when something is seen by one eye but not by the other). Not used with the 'Deghost' filter."s, 0.f, 1.f, 1.f);
PropArray(Player, AnaglyphDynDesat, float, Float, Float, m_propPlayer_Anaglyph1DynDesat, m_propPlayer_Anaglyph2DynDesat, m_propPlayer_Anaglyph3DynDesat, m_propPlayer_Anaglyph4DynDesat,
   m_propPlayer_Anaglyph5DynDesat, m_propPlayer_Anaglyph6DynDesat, m_propPlayer_Anaglyph7DynDesat, m_propPlayer_Anaglyph8DynDesat, m_propPlayer_Anaglyph9DynDesat, m_propPlayer_Anaglyph10DynDesat);
PropFloat(Player, Anaglyph1Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropFloat(Player, Anaglyph2Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropFloat(Player, Anaglyph3Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropFloat(Player, Anaglyph4Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropFloat(Player, Anaglyph5Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropFloat(Player, Anaglyph6Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropFloat(Player, Anaglyph7Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropFloat(Player, Anaglyph8Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropFloat(Player, Anaglyph9Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropFloat(Player, Anaglyph10Deghost, "Anaglyph Deghosting"s, "Adjust colors to avoid color clamping as color clamping always results in visible ghosting. The drawback is that it makes images brighter and less saturated."s, 0.f, 1.f, 0.f);
PropArray(Player, AnaglyphDeghost, float, Float, Float, m_propPlayer_Anaglyph1Deghost, m_propPlayer_Anaglyph2Deghost, m_propPlayer_Anaglyph3Deghost, m_propPlayer_Anaglyph4Deghost,
   m_propPlayer_Anaglyph5Deghost, m_propPlayer_Anaglyph6Deghost, m_propPlayer_Anaglyph7Deghost, m_propPlayer_Anaglyph8Deghost, m_propPlayer_Anaglyph9Deghost, m_propPlayer_Anaglyph10Deghost);
PropBool(Player, Anaglyph1sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropBool(Player, Anaglyph2sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropBool(Player, Anaglyph3sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropBool(Player, Anaglyph4sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropBool(Player, Anaglyph5sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropBool(Player, Anaglyph6sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropBool(Player, Anaglyph7sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropBool(Player, Anaglyph8sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropBool(Player, Anaglyph9sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropBool(Player, Anaglyph10sRGB, "Calibrated sRGB Display"s, "If enabled, bypass display gamma evaluation from calibration and use the standard sRGB gamma curve."s, true);
PropArray(Player, AnaglyphsRGB, bool, Int, Int, m_propPlayer_Anaglyph1sRGB, m_propPlayer_Anaglyph2sRGB, m_propPlayer_Anaglyph3sRGB, m_propPlayer_Anaglyph4sRGB, m_propPlayer_Anaglyph5sRGB,
   m_propPlayer_Anaglyph6sRGB, m_propPlayer_Anaglyph7sRGB, m_propPlayer_Anaglyph8sRGB, m_propPlayer_Anaglyph9sRGB, m_propPlayer_Anaglyph10sRGB);
// Red Cyan
PropFloat(Player, Anaglyph1LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.95f);
PropFloat(Player, Anaglyph1LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.19f);
PropFloat(Player, Anaglyph1LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.07f);
PropFloat(Player, Anaglyph1RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.06f);
PropFloat(Player, Anaglyph1RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.92f);
PropFloat(Player, Anaglyph1RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.28f);
// Green Magenta
PropFloat(Player, Anaglyph2LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.06f);
PropFloat(Player, Anaglyph2LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.96f);
PropFloat(Player, Anaglyph2LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.09f);
PropFloat(Player, Anaglyph2RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.61f);
PropFloat(Player, Anaglyph2RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.16f);
PropFloat(Player, Anaglyph2RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.66f);
// Blue Amber
PropFloat(Player, Anaglyph3LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.05f);
PropFloat(Player, Anaglyph3LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.16f);
PropFloat(Player, Anaglyph3LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.96f);
PropFloat(Player, Anaglyph3RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.61f);
PropFloat(Player, Anaglyph3RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.66f);
PropFloat(Player, Anaglyph3RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.09f);
// Cyan Red
PropFloat(Player, Anaglyph4LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.06f);
PropFloat(Player, Anaglyph4LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.92f);
PropFloat(Player, Anaglyph4LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.28f);
PropFloat(Player, Anaglyph4RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.95f);
PropFloat(Player, Anaglyph4RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.19f);
PropFloat(Player, Anaglyph4RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.07f);
// Magenta Green
PropFloat(Player, Anaglyph5LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.61f);
PropFloat(Player, Anaglyph5LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.16f);
PropFloat(Player, Anaglyph5LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.66f);
PropFloat(Player, Anaglyph5RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.06f);
PropFloat(Player, Anaglyph5RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.96f);
PropFloat(Player, Anaglyph5RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.09f);
// Amber Blue
PropFloat(Player, Anaglyph6LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.61f);
PropFloat(Player, Anaglyph6LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.66f);
PropFloat(Player, Anaglyph6LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.09f);
PropFloat(Player, Anaglyph6RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.05f);
PropFloat(Player, Anaglyph6RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.16f);
PropFloat(Player, Anaglyph6RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.96f);
// Red Cyan
PropFloat(Player, Anaglyph7LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.95f);
PropFloat(Player, Anaglyph7LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.19f);
PropFloat(Player, Anaglyph7LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.07f);
PropFloat(Player, Anaglyph7RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.06f);
PropFloat(Player, Anaglyph7RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.92f);
PropFloat(Player, Anaglyph7RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.28f);
// Red Cyan
PropFloat(Player, Anaglyph8LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.95f);
PropFloat(Player, Anaglyph8LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.19f);
PropFloat(Player, Anaglyph8LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.07f);
PropFloat(Player, Anaglyph8RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.06f);
PropFloat(Player, Anaglyph8RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.92f);
PropFloat(Player, Anaglyph8RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.28f);
// Red Cyan
PropFloat(Player, Anaglyph9LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.95f);
PropFloat(Player, Anaglyph9LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.19f);
PropFloat(Player, Anaglyph9LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.07f);
PropFloat(Player, Anaglyph9RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.06f);
PropFloat(Player, Anaglyph9RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.92f);
PropFloat(Player, Anaglyph9RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.28f);
// Red Cyan
PropFloat(Player, Anaglyph10LeftRed, "Anaglyph Left Red"s, "Anaglyph Left Eye Red Component"s, 0.f, 1.f, 0.95f);
PropFloat(Player, Anaglyph10LeftGreen, "Anaglyph Left Green"s, "Anaglyph Left Eye Green Component"s, 0.f, 1.f, 0.19f);
PropFloat(Player, Anaglyph10LeftBlue, "Anaglyph Left Blue"s, "Anaglyph Left Eye Blue Component"s, 0.f, 1.f, 0.07f);
PropFloat(Player, Anaglyph10RightRed, "Anaglyph Right Red"s, "Anaglyph Right Eye Red Component"s, 0.f, 1.f, 0.06f);
PropFloat(Player, Anaglyph10RightGreen, "Anaglyph Right Green"s, "Anaglyph Right Eye Green Component"s, 0.f, 1.f, 0.92f);
PropFloat(Player, Anaglyph10RightBlue, "Anaglyph Right Blue"s, "Anaglyph Right Eye Blue Component"s, 0.f, 1.f, 0.28f);

PropArray(Player, AnaglyphLeftRed, float, Float, Float, m_propPlayer_Anaglyph1LeftRed, m_propPlayer_Anaglyph2LeftRed, m_propPlayer_Anaglyph3LeftRed, m_propPlayer_Anaglyph4LeftRed,
   m_propPlayer_Anaglyph5LeftRed, m_propPlayer_Anaglyph6LeftRed, m_propPlayer_Anaglyph7LeftRed, m_propPlayer_Anaglyph8LeftRed, m_propPlayer_Anaglyph9LeftRed, m_propPlayer_Anaglyph10LeftRed);
PropArray(Player, AnaglyphLeftGreen, float, Float, Float, m_propPlayer_Anaglyph1LeftGreen, m_propPlayer_Anaglyph2LeftGreen, m_propPlayer_Anaglyph3LeftGreen, m_propPlayer_Anaglyph4LeftGreen,
   m_propPlayer_Anaglyph5LeftGreen, m_propPlayer_Anaglyph6LeftGreen, m_propPlayer_Anaglyph7LeftGreen, m_propPlayer_Anaglyph8LeftGreen, m_propPlayer_Anaglyph9LeftGreen,
   m_propPlayer_Anaglyph10LeftGreen);
PropArray(Player, AnaglyphLeftBlue, float, Float, Float, m_propPlayer_Anaglyph1LeftBlue, m_propPlayer_Anaglyph2LeftBlue, m_propPlayer_Anaglyph3LeftBlue, m_propPlayer_Anaglyph4LeftBlue,
   m_propPlayer_Anaglyph5LeftBlue, m_propPlayer_Anaglyph6LeftBlue, m_propPlayer_Anaglyph7LeftBlue, m_propPlayer_Anaglyph8LeftBlue, m_propPlayer_Anaglyph9LeftBlue,
   m_propPlayer_Anaglyph10LeftBlue);
PropArray(Player, AnaglyphRightRed, float, Float, Float, m_propPlayer_Anaglyph1RightRed, m_propPlayer_Anaglyph2RightRed, m_propPlayer_Anaglyph3RightRed, m_propPlayer_Anaglyph4RightRed,
   m_propPlayer_Anaglyph5RightRed, m_propPlayer_Anaglyph6RightRed, m_propPlayer_Anaglyph7RightRed, m_propPlayer_Anaglyph8RightRed, m_propPlayer_Anaglyph9RightRed,
   m_propPlayer_Anaglyph10RightRed);
PropArray(Player, AnaglyphRightGreen, float, Float, Float, m_propPlayer_Anaglyph1RightGreen, m_propPlayer_Anaglyph2RightGreen, m_propPlayer_Anaglyph3RightGreen,
   m_propPlayer_Anaglyph4RightGreen, m_propPlayer_Anaglyph5RightGreen, m_propPlayer_Anaglyph6RightGreen, m_propPlayer_Anaglyph7RightGreen, m_propPlayer_Anaglyph8RightGreen,
   m_propPlayer_Anaglyph9RightGreen, m_propPlayer_Anaglyph10RightGreen);
PropArray(Player, AnaglyphRightBlue, float, Float, Float, m_propPlayer_Anaglyph1RightBlue, m_propPlayer_Anaglyph2RightBlue, m_propPlayer_Anaglyph3RightBlue, m_propPlayer_Anaglyph4RightBlue,
   m_propPlayer_Anaglyph5RightBlue, m_propPlayer_Anaglyph6RightBlue, m_propPlayer_Anaglyph7RightBlue, m_propPlayer_Anaglyph8RightBlue, m_propPlayer_Anaglyph9RightBlue,
   m_propPlayer_Anaglyph10RightBlue)

// Real world cabinet & player settings
PropFloat(Player, ScreenWidth, "Screen Width"s, "Physical width (cm) of the display area of the playfield (main) screen (width > height)"s, 5.f, 200.f, 95.89f);
PropFloat(Player, ScreenHeight, "Screen Height"s, "Physical height (cm) of the display area of the playfield (main) screen (width > height)"s, 5.f, 200.f, 53.94f);
PropFloat(Player, ScreenInclination, "Screen Inclination"s, "Inclination (degree) of the playfield (main) screen, 0 is horizontal"s, -30.f, 30.f, 0.f);
PropFloat(Player, LockbarWidth, "Lockbar Width"s, "Lockbar width in centimeters (measured on the cabinet). Used in VR when 'Custom Lockbar Width' is enabled"s, 10.f, 150.f, 70.f);
PropFloat(Player, LockbarHeight, "Lockbar Height"s, "Lockbar height in centimeters (measured on the cabinet, from ground to top of lockbar). Used in VR when 'Custom Lockbar Height' is enabled"s, 0.f, 250.f, 85.f);
PropFloat(Player, ScreenPlayerX, "Player X"s, "Player X position in real world, relative to the bottom center of the playfield screen, in centimeters"s, -30.f, 30.f, 0.f);
PropFloat(Player, ScreenPlayerY, "Player Y"s, "Player Y position in real world, relative to the bottom center of the playfield screen, in centimeters"s, -70.f, 30.f, -10.f);
PropFloat(Player, ScreenPlayerZ, "Player Z"s, "Player Z position in real world, relative to the bottom center of the playfield screen, in centimeters"s, 30.f, 100.f, 70.f);

// Overall scene lighting settings
PropBool(Player, OverrideTableEmissionScale, "Override Table Light Level"s, "Replace default table light level by a fixed/custom one"s, false);
PropFloatDyn(Player, EmissionScale, "Day/Night"s, "Select a custom ambient lighting level, from night time (0%) to daylight (100%)"s, 0.f, 1.f, 1.f);
PropBool(Player, DynamicDayNight, "Use Automatic Light Level"s, "Automatically compute/match scene lighting based on geographic coordinates/localized sun position"s, false);
PropFloat(Player, Latitude, "Latitude"s, "Local geographic latitude used to derive the sun position for automatically computed/matching scene lighting"s, -90.f, 90.f, 52.52f);
PropFloat(Player, Longitude, "Longitude"s, "Local geographic longitude used to derive the sun position for automatically computed/matching scene lighting"s, -180.f, 180.f, 13.37f);

// Debugging & Live editing settings
PropBool(Editor, ThrowBallsAlwaysOn, "Throw Balls Always On"s, "Permanently enable 'throw ball' debugging mode"s, false);
PropBool(Editor, BallControlAlwaysOn, "Ball Control Always On"s, "Permanently enable 'ball control' debugging mode"s, false);

// Default camera setup
PropEnum(DefaultCamera, DesktopMode, "View mode"s,
   "Select between 'Legacy' (old rendering mode with visually incorrect stretches), 'Camera' (classic camera, for desktop) and 'Window' (custom projection designed for cabinet users) rendering mode"s,
   int, 1, "Legacy"s, "Camera"s, "Window"s);
PropFloat(DefaultCamera, DesktopLookAt, "Look at"s, "Camera mode: point of the playfield the camera looks at, in % of the playfield length. Legacy mode: camera inclination in degrees"s, 0.f, 100.f, 25.f);
PropFloat(DefaultCamera, DesktopFov, "Field Of View"s, "Vertical field of view of the camera, in degrees (Legacy and Camera modes)"s, 25.f, 90.f, 50.f);
PropFloat(DefaultCamera, DesktopScaleX, "Table X Scale"s, "Stretch the scene along the playfield width axis"s, 0.5f, 1.5f, 1.f);
PropFloat(DefaultCamera, DesktopScaleY, "Table Y Scale"s, "Stretch the scene along the playfield height axis"s, 0.5f, 1.5f, 1.f);
PropFloat(DefaultCamera, DesktopScaleZ, "Table Z Scale"s, "Stretch the scene along the vertical axis (perpendicular to playfield)"s, 0.5f, 1.5f, 1.f);
PropFloat(DefaultCamera, DesktopCamX, "Camera X"s, "View point width offset, in centimeters"s, -30.f, 30.f, 0.f);
PropFloat(DefaultCamera, DesktopCamY, "Camera Y"s, "View point height offset, in centimeters"s, -30.f, 100.f, 20.f);
PropFloat(DefaultCamera, DesktopCamZ, "Camera Z"s, "View point vertical offset, in centimeters"s, 10.f, 100.f, 70.f);
PropFloat(DefaultCamera, DesktopViewVOfs, "Vertical Offset"s, "Shifts the view vertically (Camera mode: lens shift. Window mode: offset of the virtual table behind the screen 'window', in centimeters)"s, -20.f, 50.f, 14.f);
PropEnum(DefaultCamera, FSSMode, "View mode"s,
   "Select between 'Legacy' (old rendering mode with visually incorrect stretches), 'Camera' (classic camera, for desktop) and 'Window' (custom projection designed for cabinet users) rendering mode"s,
   int, 1, "Legacy"s, "Camera"s, "Window"s);
PropFloat(DefaultCamera, FSSLookAt, "Look at"s, "Camera mode: point of the playfield the camera looks at, in % of the playfield length. Legacy mode: camera inclination in degrees"s, 0.f, 100.f, 50.f);
PropFloat(DefaultCamera, FSSFov, "Field Of View"s, "Vertical field of view of the camera, in degrees (Legacy and Camera modes)"s, 25.f, 90.f, 77.f);
PropFloat(DefaultCamera, FSSScaleX, "Table X Scale"s, "Stretch the scene along the playfield width axis"s, 0.5f, 1.5f, 1.f);
PropFloat(DefaultCamera, FSSScaleY, "Table Y Scale"s, "Stretch the scene along the playfield height axis"s, 0.5f, 1.5f, 1.f);
PropFloat(DefaultCamera, FSSScaleZ, "Table Z Scale"s, "Stretch the scene along the vertical axis (perpendicular to playfield)"s, 0.5f, 1.5f, 1.f);
PropFloat(DefaultCamera, FSSCamX, "Camera X"s, "View point width offset, in centimeters"s, -30.f, 30.f, 0.f);
PropFloat(DefaultCamera, FSSCamY, "Camera Y"s, "View point height offset, in centimeters"s, -30.f, 100.f, 20.f);
PropFloat(DefaultCamera, FSSCamZ, "Camera Z"s, "View point vertical offset, in centimeters"s, 10.f, 100.f, 70.f);
PropFloat(DefaultCamera, FSSViewVOfs, "Vertical Offset"s, "Shifts the view vertically (Camera mode: lens shift. Window mode: offset of the virtual table behind the screen 'window', in centimeters)"s, -20.f, 50.f, 22.f);

// Table override settings
// These properties are specials as they are meant to override table data at play time. They are not meant to be saved to the application setting file, but
// only to table override settings. Also, their defaults are redefined when a table is played, depending on the table data and UI options.
PropEnumDyn(TableOverride, ViewDTMode, "View mode"s,
   "Select between 'Legacy' (old rendering mode with visually incorrect stretches), 'Camera' (classic camera, for desktop) and 'Window' (custom projection designed for cabinet users) rendering mode"s,
   int, 1, "Legacy"s, "Camera"s, "Window"s);
PropFloatDyn(TableOverride, ViewDTLookAt, "Look at"s, "Camera mode: point of the playfield the camera looks at, in % of the playfield length. Legacy mode: camera inclination in degrees"s, 0.f, 100.f, 25.f);
PropFloatDyn(TableOverride, ViewDTFOV, "Field Of View"s, "Vertical field of view of the camera, in degrees (Legacy and Camera modes)"s, 25.f, 90.f, 50.f);
PropFloatDyn(TableOverride, ViewDTLayback, "Layback"s, "Fake visual stretch of the table to give more depth (Legacy mode only)"s, -90.f, 90.f, 0.f);
PropFloatDyn(TableOverride, ViewDTScaleX, "Table X Scale"s, "Stretch the scene along the playfield width axis"s, 0.5f, 1.5f, 1.f);
PropFloatDyn(TableOverride, ViewDTScaleY, "Table Y Scale"s, "Stretch the scene along the playfield height axis"s, 0.5f, 1.5f, 1.f);
PropFloatDyn(TableOverride, ViewDTScaleZ, "Table Z Scale"s, "Stretch the scene along the vertical axis (perpendicular to playfield)"s, 0.5f, 1.5f, 1.f);
PropFloatDyn(TableOverride, ViewDTPlayerX, "Camera X"s, "View point width offset"s, CMTOVPU(-30.f), CMTOVPU(30.f), CMTOVPU(0.f));
PropFloatDyn(TableOverride, ViewDTPlayerY, "Camera Y"s, "View point height offset"s, CMTOVPU(-100.f), CMTOVPU(100.f), CMTOVPU(20.f));
PropFloatDyn(TableOverride, ViewDTPlayerZ, "Camera Z"s, "View point vertical offset"s, CMTOVPU(-100.f), CMTOVPU(100.f), CMTOVPU(70.f));
PropFloatDyn(TableOverride, ViewDTHOfs, "Horizontal Offset"s, "Shifts the view horizontally (Camera mode: lens shift. Window mode: offset of the virtual table behind the screen 'window', in centimeters)"s, -30.f, 30.f, 0.f);
PropFloatDyn(TableOverride, ViewDTVOfs, "Vertical Offset"s, "Shifts the view vertically (Camera mode: lens shift. Window mode: offset of the virtual table behind the screen 'window', in centimeters)"s, -20.f, 50.f, 0.f);
PropFloatDyn(TableOverride, ViewDTWindowTop, "Window Top Z Ofs."s, "Height of the 'window' (i.e. the screen) above the top of the playfield (Window mode only)"s, CMTOVPU(0.f), CMTOVPU(50.f), CMTOVPU(0.f));
PropFloatDyn(
   TableOverride, ViewDTWindowBot, "Window Bottom Z Ofs."s, "Height of the 'window' (i.e. the screen) above the bottom of the playfield (Window mode only)"s, CMTOVPU(0.f), CMTOVPU(50.f), CMTOVPU(0.f));
PropFloatSteppedDyn(TableOverride, ViewDTRotation, "Viewport Rotation"s, "Rotation of the rendered view in degrees (snapped to multiples of 90 degrees)"s, 0.f, 360.f, 90.0f, 0.f);

PropEnumDyn(TableOverride, ViewFSSMode, "View mode"s,
   "Select between 'Legacy' (old rendering mode with visually incorrect stretches), 'Camera' (classic camera, for desktop) and 'Window' (custom projection designed for cabinet users) rendering mode"s,
   int, 1, "Legacy"s, "Camera"s, "Window"s);
PropFloatDyn(TableOverride, ViewFSSLookAt, "Look at"s, "Camera mode: point of the playfield the camera looks at, in % of the playfield length. Legacy mode: camera inclination in degrees"s, 0.f, 100.f, 0.f);
PropFloatDyn(TableOverride, ViewFSSFOV, "Field Of View"s, "Vertical field of view of the camera, in degrees (Legacy and Camera modes)"s, 25.f, 90.f, 25.f);
PropFloatDyn(TableOverride, ViewFSSLayback, "Layback"s, "Fake visual stretch of the table to give more depth (Legacy mode only)"s, -90.f, 90.f, 0.f);
PropFloatDyn(TableOverride, ViewFSSScaleX, "Table X Scale"s, "Stretch the scene along the playfield width axis"s, 0.5f, 1.5f, 1.f);
PropFloatDyn(TableOverride, ViewFSSScaleY, "Table Y Scale"s, "Stretch the scene along the playfield height axis"s, 0.5f, 1.5f, 1.f);
PropFloatDyn(TableOverride, ViewFSSScaleZ, "Table Z Scale"s, "Stretch the scene along the vertical axis (perpendicular to playfield)"s, 0.5f, 1.5f, 1.f);
PropFloatDyn(TableOverride, ViewFSSPlayerX, "Camera X"s, "View point width offset"s, CMTOVPU(-30.f), CMTOVPU(30.f), CMTOVPU(0.f));
PropFloatDyn(TableOverride, ViewFSSPlayerY, "Camera Y"s, "View point height offset"s, CMTOVPU(-100.f), CMTOVPU(100.f), CMTOVPU(0.f));
PropFloatDyn(TableOverride, ViewFSSPlayerZ, "Camera Z"s, "View point vertical offset"s, CMTOVPU(-100.f), CMTOVPU(100.f), CMTOVPU(70.f));
PropFloatDyn(TableOverride, ViewFSSHOfs, "Horizontal Offset"s, "Shifts the view horizontally (Camera mode: lens shift. Window mode: offset of the virtual table behind the screen 'window', in centimeters)"s, -30.f, 30.f, 0.f);
PropFloatDyn(TableOverride, ViewFSSVOfs, "Vertical Offset"s, "Shifts the view vertically (Camera mode: lens shift. Window mode: offset of the virtual table behind the screen 'window', in centimeters)"s, -20.f, 50.f, 0.f);
PropFloatDyn(TableOverride, ViewFSSWindowTop, "Window Top Z Ofs."s, "Height of the 'window' (i.e. the screen) above the top of the playfield (Window mode only)"s, CMTOVPU(0.f), CMTOVPU(50.f), CMTOVPU(0.f));
PropFloatDyn(TableOverride, ViewFSSWindowBot, "Window Bottom Z Ofs."s, "Height of the 'window' (i.e. the screen) above the bottom of the playfield (Window mode only)"s, CMTOVPU(0.f), CMTOVPU(50.f), CMTOVPU(0.f));
PropFloatSteppedDyn(TableOverride, ViewFSSRotation, "Viewport Rotation"s, "Rotation of the rendered view in degrees (snapped to multiples of 90 degrees)"s, 0.f, 360.f, 90.0f, 0.f);

PropEnumDyn(TableOverride, ViewCabMode, "View mode"s,
   "Select between 'Legacy' (old rendering mode with visually incorrect stretches), 'Camera' (classic camera, for desktop) and 'Window' (custom projection designed for cabinet users) rendering mode"s,
   int, 2, "Legacy"s, "Camera"s, "Window"s);
PropFloatDyn(TableOverride, ViewCabLookAt, "Look at"s, "Camera mode: point of the playfield the camera looks at, in % of the playfield length. Legacy mode: camera inclination in degrees"s, 0.f, 100.f, 0.f);
PropFloatDyn(TableOverride, ViewCabFOV, "Field Of View"s, "Vertical field of view of the camera, in degrees (Legacy and Camera modes)"s, 25.f, 90.f, 25.f);
PropFloatDyn(TableOverride, ViewCabLayback, "Layback"s, "Fake visual stretch of the table to give more depth (Legacy mode only)"s, -90.f, 90.f, 0.f);
PropFloatDyn(TableOverride, ViewCabScaleX, "Table X Scale"s, "Stretch the scene along the playfield width axis"s, 0.5f, 1.5f, 1.f);
PropFloatDyn(TableOverride, ViewCabScaleY, "Table Y Scale"s, "Stretch the scene along the playfield height axis"s, 0.5f, 1.5f, 1.f);
PropFloatDyn(TableOverride, ViewCabScaleZ, "Table Z Scale"s, "Stretch the scene along the vertical axis (perpendicular to playfield)"s, 0.5f, 1.5f, 1.f);
PropFloatDyn(TableOverride, ViewCabPlayerX, "Camera X"s, "View point width offset"s, CMTOVPU(-30.f), CMTOVPU(30.f), CMTOVPU(0.f));
PropFloatDyn(TableOverride, ViewCabPlayerY, "Camera Y"s, "View point height offset"s, CMTOVPU(-100.f), CMTOVPU(100.f), CMTOVPU(0.f));
PropFloatDyn(TableOverride, ViewCabPlayerZ, "Camera Z"s, "View point vertical offset"s, CMTOVPU(-100.f), CMTOVPU(100.f), CMTOVPU(70.f));
PropFloatDyn(TableOverride, ViewCabHOfs, "Horizontal Offset"s, "Shifts the view horizontally (Camera mode: lens shift. Window mode: offset of the virtual table behind the screen 'window', in centimeters)"s, -30.f, 30.f, 0.f);
PropFloatDyn(TableOverride, ViewCabVOfs, "Vertical Offset"s, "Shifts the view vertically (Camera mode: lens shift. Window mode: offset of the virtual table behind the screen 'window', in centimeters)"s, -20.f, 50.f, 0.f);
PropFloatDyn(TableOverride, ViewCabWindowTop, "Window Top Z Ofs."s, "Height of the 'window' (i.e. the screen) above the top of the playfield (Window mode only)"s, CMTOVPU(0.f), CMTOVPU(50.f), CMTOVPU(0.f));
PropFloatDyn(TableOverride, ViewCabWindowBot, "Window Bottom Z Ofs."s, "Height of the 'window' (i.e. the screen) above the bottom of the playfield (Window mode only)"s, CMTOVPU(0.f), CMTOVPU(50.f), CMTOVPU(0.f));
PropFloatSteppedDyn(TableOverride, ViewCabRotation, "Viewport Rotation"s, "Rotation of the rendered view in degrees (snapped to multiples of 90 degrees). In Legacy/Camera mode, 0 automatically follows the cabinet display orientation"s, 0.f, 360.f, 90.0f, 0.f);

PropFloatDyn(TableOverride, Difficulty, "Difficulty"s, "Overall difficulty (affects slope, flipper size, ball trajectories scattering,...)"s, 0.f, 1.f, 1.f);
PropFloatDyn(TableOverride, Exposure, "Camera Exposure"s, "Overall brightness scale for the rendered scene/table"s, 0.f, 2.f, 1.f);

PropEnumDyn(TableOverride, ToneMapper, "Tonemapper"s, "Colors too bright to be displayed by low dynamic range monitors need to be mapped into a normalized range. Different mappers come at different tradeoffs, depending on each table's setup/lighting."s, int, 0, "Reinhard"s, "AgX"s, "Filmic"s, "Neutral"s);

// DMD Display profiles

// Dot Brightness: luminance of a fully lit dot whatever its color (see Renderer.cpp GetEmitterColor), uniform over a dot of Dot Size diameter
// (relative to the dot pitch), calibrated like the scene (1.0 = SDR white, about 200 nits, which a HDR output maps to its SDR white level).
// From datasheets: 0.85 for plasma DMDs (Dale APD-128G032: 50 fL / 170 cd/m2), 2 for LED DMDs (Vishay LEE-128G032: 100 fL minimum). These are
// taken as the luminances of the lit elements, not averages over the display area, as plasma digits and DMDs then give the same discharge
// luminance for their multiplexing (Babcock 100 fL at 1/16 and 210 fL at 1/7, Dale 50 fL at 1/32: about 1500 fL while lit).
// Dot Size: the datasheet plasma dot is 1.27 mm on a 2.54 mm pitch (0.5), the LED one 1.6 x 0.8 mm (same area). The rendered dot, darkened at
// its border by Dot Sharpness, is raised to emit the light of the uniform dot (see Renderer.cpp GetDotEmission).
// Unlit dots: the room light reflected by the dots, a fixed level whatever the dot brightness. Plasma at 0x2E2E2E (0.0273 linear) gives at
// least the 30:1 lit/unlit contrast of the plasma DMD datasheet (31:1), LED at 0x141414 (0.0070, about a quarter) the less reflective black
// board and mask around the small LEDs.
// Diffuse Glow: rough glass (glass roughness or glass image alpha) spreads the light of the dots into a glow, which carries their light times
// this factor (1 = the glass only spreads it, otherwise energy loss or increase, see Renderer.cpp GetDotHaloGain).
// Color Fade: outside of the scene (desktop backdrop, embedded or dedicated window), saturated displays may not reach their brightness in their
// exact color (an orange neon plasma DMD reaches 0.28 of it on a SDR output): brightness above that is traded for saturation at this rate,
// the brightest shades fading toward white (see Renderer.cpp GetDisplayLevel). 0 keeps the exact color.
// Compensate Brightness: an output short of the dot luminance (a saturated color tops out below the SDR white, and the dot center is raised
// above it for the darkened border) shows less light than calibrated, so the dots are drawn larger and sharper to keep the light of the
// display (see Renderer.cpp GetCompensatedDot). Auto does it on SDR outputs only, On on HDR outputs short of headroom too.
// Dot Tint: sRGB (0x00BBGGRR). Datasheets only name the color ("neon orange", "bright red"), so the tints follow the emitter: its dominant
// wavelength (or CIE 1931 xy), brought into sRGB at constant hue. Saturated emitters lie outside sRGB: these are the closest sRGB colors.
// The legacy renderer, which only the Legacy profile can use, ignores these settings (its brightness is the part intensity)

// Legacy (Neon plasma tint, only used when the legacy renderer is disabled)
PropBool(DMD, Profile1Legacy, "Legacy Renderer"s, "Render like older VPX versions, as pre-10.9 tables expect. Only the color and intensity of the flasher or textbox are used, no other setting of this profile. Other backends than BGFX always force-use it"s, true);
PropInt(DMD, Profile1DotTint, "Dot Tint"s, "Color of lit dots"s, 0x000000, 0xFFFFFF, 0x2D52FF);
PropInt(DMD, Profile1UnlitDotColor, "Unlit Dot Tint"s, "Color of unlit dots"s, 0x000000, 0xFFFFFF, 0x2E2E2E);
PropFloat(DMD, Profile1DotBrightness, "Dot Brightness"s, "Dot brightness level (1 = SDR white)"s, 0.001f, 25.f, 0.85f);
PropFloat(DMD, Profile1DotSize, "Dot Size"s, "Dot size"s, 0.001f, 1.f, 0.5f); // As the Neon plasma one
PropFloat(DMD, Profile1DotSharpness, "Dot Sharpness"s, "Sharpness of the dot border (lower values darken the dot from its border inward)"s, 0.f, 1.f, 0.90f);
PropFloat(DMD, Profile1DiffuseGlow, "DMD Diffuse Glow"s, "Light of the glow around the dots, relative to the light of the dots (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(DMD, Profile1ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.5f);
PropEnum(DMD, Profile1BrightnessCompensation, "Compensate Brightness"s, "Draw the dots larger and sharper where the output can not show their brightness (SDR, or HDR short of headroom), keeping the light of the display. Auto: SDR outputs only"s, int, 0, "Auto"s, "On"s, "Off"s);
// Classic Neon plasma DMD: Dale/Vishay APD-128G032, DC discharge in a neon based gas mixture, "neon orange". No chromaticity is published: it is
// expected between pure neon red (lamps: xy 0.662,0.326, 613 nm) and amber (xy 0.572,0.418, 591 nm). 255,82,45 is 603 nm (xy 0.576,0.354),
// close to the PinMAME default (255,88,32, 600 nm)
PropInt(DMD, Profile2DotTint, "Dot Tint"s, "Color of lit dots"s, 0x000000, 0xFFFFFF, 0x2D52FF);
PropInt(DMD, Profile2UnlitDotColor, "Unlit Dot Tint"s, "Color of unlit dots"s, 0x000000, 0xFFFFFF, 0x2E2E2E);
PropFloat(DMD, Profile2DotBrightness, "Dot Brightness"s, "Dot brightness level (1 = SDR white)"s, 0.001f, 25.f, 0.85f);
PropFloat(DMD, Profile2DotSize, "Dot Size"s, "Dot size"s, 0.001f, 1.f, 0.5f); // Dot diameter relative to the pitch: 1.27 mm on 2.54 mm (APD-128G032)
PropFloat(DMD, Profile2DotSharpness, "Dot Sharpness"s, "Sharpness of the dot border (lower values darken the dot from its border inward)"s, 0.f, 1.f, 0.90f);
PropFloat(DMD, Profile2DiffuseGlow, "DMD Diffuse Glow"s, "Light of the glow around the dots, relative to the light of the dots (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(DMD, Profile2ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.5f);
PropEnum(DMD, Profile2BrightnessCompensation, "Compensate Brightness"s, "Draw the dots larger and sharper where the output can not show their brightness (SDR, or HDR short of headroom), keeping the light of the display. Auto: SDR outputs only"s, int, 0, "Auto"s, "On"s, "Off"s);
// Red Led DMD (used after RoHS regulation entry into force): AlInGaP red LEDs are 620-632 nm dominant, deeper than the sRGB red primary
// (612 nm). Constant hue gives the primary with some blue (255,0,41 for 625 nm), 255,0,16 stays nearer the primary (former 255,35,21: 610 nm)
PropInt(DMD, Profile3DotTint, "Dot Tint"s, "Color of lit dots"s, 0x000000, 0xFFFFFF, 0x1000FF);
PropInt(DMD, Profile3UnlitDotColor, "Unlit Dot Tint"s, "Color of unlit dots"s, 0x000000, 0xFFFFFF, 0x141414);
PropFloat(DMD, Profile3DotBrightness, "Dot Brightness"s, "Dot brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.f);
PropFloat(DMD, Profile3DotSize, "Dot Size"s, "Dot size"s, 0.001f, 1.f, 0.5f); // Same area as the 1.6 x 0.8 mm LEDs on 2.54 mm (Vishay LEE-128G032)
PropFloat(DMD, Profile3DotSharpness, "Dot Sharpness"s, "Sharpness of the dot border (lower values darken the dot from its border inward)"s, 0.f, 1.f, 0.90f);
PropFloat(DMD, Profile3DiffuseGlow, "DMD Diffuse Glow"s, "Light of the glow around the dots, relative to the light of the dots (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(DMD, Profile3ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.5f);
PropEnum(DMD, Profile3BrightnessCompensation, "Compensate Brightness"s, "Draw the dots larger and sharper where the output can not show their brightness (SDR, or HDR short of headroom), keeping the light of the display. Auto: SDR outputs only"s, int, 0, "Auto"s, "On"s, "Off"s);
// Green Led: InGaN green LEDs are 520-525 nm dominant (GaP ones 565-570 nm), outside sRGB: 21,255,35 is about the sRGB green primary (549 nm),
// which sRGB can not get much closer to
PropInt(DMD, Profile4DotTint, "Dot Tint"s, "Color of lit dots"s, 0x000000, 0xFFFFFF, 0x23FF15);
PropInt(DMD, Profile4UnlitDotColor, "Unlit Dot Tint"s, "Color of unlit dots"s, 0x000000, 0xFFFFFF, 0x141414);
PropFloat(DMD, Profile4DotBrightness, "Dot Brightness"s, "Dot brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.f);
PropFloat(DMD, Profile4DotSize, "Dot Size"s, "Dot size"s, 0.001f, 1.f, 0.5f); // Same area as the 1.6 x 0.8 mm LEDs on 2.54 mm (Vishay LEE-128G032)
PropFloat(DMD, Profile4DotSharpness, "Dot Sharpness"s, "Sharpness of the dot border (lower values darken the dot from its border inward)"s, 0.f, 1.f, 0.90f);
PropFloat(DMD, Profile4DiffuseGlow, "DMD Diffuse Glow"s, "Light of the glow around the dots, relative to the light of the dots (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(DMD, Profile4ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.5f);
PropEnum(DMD, Profile4BrightnessCompensation, "Compensate Brightness"s, "Draw the dots larger and sharper where the output can not show their brightness (SDR, or HDR short of headroom), keeping the light of the display. Auto: SDR outputs only"s, int, 0, "Auto"s, "On"s, "Off"s);
// Yellow Led: AlInGaP yellow LEDs are 585-592 nm dominant (255,158,0 to 255,132,0 in sRGB at constant hue): 255,170,0 is about 583 nm
// (former 255,255,35: 570 nm, the yellow green LED class)
PropInt(DMD, Profile5DotTint, "Dot Tint"s, "Color of lit dots"s, 0x000000, 0xFFFFFF, 0x00AAFF);
PropInt(DMD, Profile5UnlitDotColor, "Unlit Dot Tint"s, "Color of unlit dots"s, 0x000000, 0xFFFFFF, 0x141414);
PropFloat(DMD, Profile5DotBrightness, "Dot Brightness"s, "Dot brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.f);
PropFloat(DMD, Profile5DotSize, "Dot Size"s, "Dot size"s, 0.001f, 1.f, 0.5f); // Same area as the 1.6 x 0.8 mm LEDs on 2.54 mm (Vishay LEE-128G032)
PropFloat(DMD, Profile5DotSharpness, "Dot Sharpness"s, "Sharpness of the dot border (lower values darken the dot from its border inward)"s, 0.f, 1.f, 0.90f);
PropFloat(DMD, Profile5DiffuseGlow, "DMD Diffuse Glow"s, "Light of the glow around the dots, relative to the light of the dots (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(DMD, Profile5ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.5f);
PropEnum(DMD, Profile5BrightnessCompensation, "Compensate Brightness"s, "Draw the dots larger and sharper where the output can not show their brightness (SDR, or HDR short of headroom), keeping the light of the display. Auto: SDR outputs only"s, int, 0, "Auto"s, "On"s, "Off"s);
// Generic Plasma (white: the color comes from the part)
PropInt(DMD, Profile6DotTint, "Dot Tint"s, "Color of lit dots"s, 0x000000, 0xFFFFFF, 0xFFFFFF);
PropInt(DMD, Profile6UnlitDotColor, "Unlit Dot Tint"s, "Color of unlit dots"s, 0x000000, 0xFFFFFF, 0x2E2E2E);
PropFloat(DMD, Profile6DotBrightness, "Dot Brightness"s, "Dot brightness level (1 = SDR white)"s, 0.001f, 25.f, 0.85f);
PropFloat(DMD, Profile6DotSize, "Dot Size"s, "Dot size"s, 0.001f, 1.f, 0.5f); // Dot diameter relative to the pitch: 1.27 mm on 2.54 mm (APD-128G032)
PropFloat(DMD, Profile6DotSharpness, "Dot Sharpness"s, "Sharpness of the dot border (lower values darken the dot from its border inward)"s, 0.f, 1.f, 0.90f);
PropFloat(DMD, Profile6DiffuseGlow, "DMD Diffuse Glow"s, "Light of the glow around the dots, relative to the light of the dots (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(DMD, Profile6ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.5f);
PropEnum(DMD, Profile6BrightnessCompensation, "Compensate Brightness"s, "Draw the dots larger and sharper where the output can not show their brightness (SDR, or HDR short of headroom), keeping the light of the display. Auto: SDR outputs only"s, int, 0, "Auto"s, "On"s, "Off"s);
// Generic Led (white: the color comes from the part)
PropInt(DMD, Profile7DotTint, "Dot Tint"s, "Color of lit dots"s, 0x000000, 0xFFFFFF, 0xFFFFFF);
PropInt(DMD, Profile7UnlitDotColor, "Unlit Dot Tint"s, "Color of unlit dots"s, 0x000000, 0xFFFFFF, 0x141414);
PropFloat(DMD, Profile7DotBrightness, "Dot Brightness"s, "Dot brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.f);
PropFloat(DMD, Profile7DotSize, "Dot Size"s, "Dot size"s, 0.001f, 1.f, 0.5f); // Same area as the 1.6 x 0.8 mm LEDs on 2.54 mm (Vishay LEE-128G032)
PropFloat(DMD, Profile7DotSharpness, "Dot Sharpness"s, "Sharpness of the dot border (lower values darken the dot from its border inward)"s, 0.f, 1.f, 0.90f);
PropFloat(DMD, Profile7DiffuseGlow, "DMD Diffuse Glow"s, "Light of the glow around the dots, relative to the light of the dots (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(DMD, Profile7ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.5f);
PropEnum(DMD, Profile7BrightnessCompensation, "Compensate Brightness"s, "Draw the dots larger and sharper where the output can not show their brightness (SDR, or HDR short of headroom), keeping the light of the display. Auto: SDR outputs only"s, int, 0, "Auto"s, "On"s, "Off"s);
// Colorized: default profile of colorizations (Serum, VNI, see Renderer::GetDMDProfile), made for RGB LED panels (PIN2DMD, ZeDMD) and shown
// with round dots about as wide as the pitch (0.95 to 1 on Serum renders) and no visible unlit dots. Their frames are authored for SDR, so
// their white is at the brightness level. Dot Tint and Color Fade only apply to luminance frames
PropInt(DMD, Profile8DotTint, "Dot Tint"s, "Color of lit dots"s, 0x000000, 0xFFFFFF, 0xFFFFFF);
PropInt(DMD, Profile8UnlitDotColor, "Unlit Dot Tint"s, "Color of unlit dots"s, 0x000000, 0xFFFFFF, 0x000000);
PropFloat(DMD, Profile8DotBrightness, "Dot Brightness"s, "Dot brightness level (1 = SDR white)"s, 0.001f, 25.f, 1.f);
PropFloat(DMD, Profile8DotSize, "Dot Size"s, "Dot size"s, 0.001f, 1.f, 0.95f);
PropFloat(DMD, Profile8DotSharpness, "Dot Sharpness"s, "Sharpness of the dot border (lower values darken the dot from its border inward)"s, 0.f, 1.f, 0.90f);
PropFloat(DMD, Profile8DiffuseGlow, "DMD Diffuse Glow"s, "Light of the glow around the dots, relative to the light of the dots (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(DMD, Profile8ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.5f);
PropEnum(DMD, Profile8BrightnessCompensation, "Compensate Brightness"s, "Draw the dots larger and sharper where the output can not show their brightness (SDR, or HDR short of headroom), keeping the light of the display. Auto: SDR outputs only"s, int, 2, "Auto"s, "On"s, "Off"s);
// Array access
PropArray(DMD, ProfileDotTint, int, Int, Int, m_propDMD_Profile1DotTint, m_propDMD_Profile2DotTint, m_propDMD_Profile3DotTint, m_propDMD_Profile4DotTint, m_propDMD_Profile5DotTint,
   m_propDMD_Profile6DotTint, m_propDMD_Profile7DotTint, m_propDMD_Profile8DotTint);
PropArray(DMD, ProfileUnlitDotColor, int, Int, Int, m_propDMD_Profile1UnlitDotColor, m_propDMD_Profile2UnlitDotColor, m_propDMD_Profile3UnlitDotColor, m_propDMD_Profile4UnlitDotColor,
   m_propDMD_Profile5UnlitDotColor, m_propDMD_Profile6UnlitDotColor, m_propDMD_Profile7UnlitDotColor, m_propDMD_Profile8UnlitDotColor);
PropArray(DMD, ProfileDotBrightness, float, Float, Float, m_propDMD_Profile1DotBrightness, m_propDMD_Profile2DotBrightness, m_propDMD_Profile3DotBrightness, m_propDMD_Profile4DotBrightness,
   m_propDMD_Profile5DotBrightness, m_propDMD_Profile6DotBrightness, m_propDMD_Profile7DotBrightness, m_propDMD_Profile8DotBrightness);
PropArray(DMD, ProfileDotSize, float, Float, Float, m_propDMD_Profile1DotSize, m_propDMD_Profile2DotSize, m_propDMD_Profile3DotSize, m_propDMD_Profile4DotSize, m_propDMD_Profile5DotSize,
   m_propDMD_Profile6DotSize, m_propDMD_Profile7DotSize, m_propDMD_Profile8DotSize);
PropArray(DMD, ProfileDotSharpness, float, Float, Float, m_propDMD_Profile1DotSharpness, m_propDMD_Profile2DotSharpness, m_propDMD_Profile3DotSharpness, m_propDMD_Profile4DotSharpness,
   m_propDMD_Profile5DotSharpness, m_propDMD_Profile6DotSharpness, m_propDMD_Profile7DotSharpness, m_propDMD_Profile8DotSharpness);
PropArray(DMD, ProfileDiffuseGlow, float, Float, Float, m_propDMD_Profile1DiffuseGlow, m_propDMD_Profile2DiffuseGlow, m_propDMD_Profile3DiffuseGlow, m_propDMD_Profile4DiffuseGlow,
   m_propDMD_Profile5DiffuseGlow, m_propDMD_Profile6DiffuseGlow, m_propDMD_Profile7DiffuseGlow, m_propDMD_Profile8DiffuseGlow);
PropArray(DMD, ProfileColorFade, float, Float, Float, m_propDMD_Profile1ColorFade, m_propDMD_Profile2ColorFade, m_propDMD_Profile3ColorFade, m_propDMD_Profile4ColorFade,
   m_propDMD_Profile5ColorFade, m_propDMD_Profile6ColorFade, m_propDMD_Profile7ColorFade, m_propDMD_Profile8ColorFade);
PropArray(DMD, ProfileBrightnessCompensation, int, Enum, Int, m_propDMD_Profile1BrightnessCompensation, m_propDMD_Profile2BrightnessCompensation, m_propDMD_Profile3BrightnessCompensation, m_propDMD_Profile4BrightnessCompensation,
   m_propDMD_Profile5BrightnessCompensation, m_propDMD_Profile6BrightnessCompensation, m_propDMD_Profile7BrightnessCompensation, m_propDMD_Profile8BrightnessCompensation);

// Alphanumeric Segment Display profiles

// Brightness is the luminance of a fully lit segment, calibrated like the DMD ones. Multiplexed plasma digits (Babcock DI07700) give about 1.7
// at 1/16 duty (16 character alphanumeric displays, 100 fL / 340 cd/m2 typical) and 3.6 at 1/7 (6/7 digit numeric displays, 210 fL / 720 cd/m2):
// 2.5 is a compromise, as a profile covers both. No datasheet was found for VFD and LED segments, which use the same value
// Colors are chosen like the DMD tints, the LED ones being the same. Diffuse Glow and Color Fade as for the DMDs (see Renderer.cpp GetSegHaloGain)
// TODO The segment shapes (stroke widths and lengths of the SDF atlases, see tools/alphaseg) are not checked against the real displays
// (Babcock, Futaba, Gottlieb, Williams/Bally drawings): as the brightness is the luminance of a lit segment, the emitted light scales with the
// segment area, so a stroke 20% too wide makes the display about 20% too bright (and its glow too). Overlapping segments and their glows
// are combined with max instead of being added (see fs_display.sc), so joints and dense glows emit somewhat less than the sum
// Neon Plasma: Babcock displays, the same "neon orange" discharge as the plasma DMDs, so the same color (former 255,150,30: 587 nm amber)
PropInt(Alpha, Profile1Color, "Color"s, "Color of lit segments"s, 0x000000, 0xFFFFFF, 0x002D52FF);
PropInt(Alpha, Profile1Unlit, "Unlit Color"s, "Color of unlit segments"s, 0x000000, 0xFFFFFF, 0x404040);
PropFloat(Alpha, Profile1Brightness, "Brightness"s, "Brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.5f);
PropFloat(Alpha, Profile1DiffuseGlow, "Diffuse Glow"s, "Light of the glow around the segments, relative to the light of the segments (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(Alpha, Profile1ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.75f);
// VFD Blueish: 488 nm, bluer than the ZnO:Zn phosphor (see VFD Greenish): the look of a display behind a blue filter, not a phosphor color
PropInt(Alpha, Profile2Color, "Color"s, "Color of lit segments"s, 0x000000, 0xFFFFFF, 0x00FFEF3F);
PropInt(Alpha, Profile2Unlit, "Unlit Color"s, "Color of unlit segments"s, 0x000000, 0xFFFFFF, 0x404040);
PropFloat(Alpha, Profile2Brightness, "Brightness"s, "Brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.5f);
PropFloat(Alpha, Profile2DiffuseGlow, "Diffuse Glow"s, "Light of the glow around the segments, relative to the light of the segments (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(Alpha, Profile2ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.75f);
// VFD Greenish: ZnO:Zn phosphor, 505 nm peak, xy 0.24,0.41 (Futaba datasheets; 0.259,0.449 in a phosphor leaflet): 0,255,200 in sRGB at
// constant hue (former 72,255,236: a paler, more cyan 495 nm)
PropInt(Alpha, Profile3Color, "Color"s, "Color of lit segments"s, 0x000000, 0xFFFFFF, 0x00C8FF00);
PropInt(Alpha, Profile3Unlit, "Unlit Color"s, "Color of unlit segments"s, 0x000000, 0xFFFFFF, 0x404040);
PropFloat(Alpha, Profile3Brightness, "Brightness"s, "Brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.5f);
PropFloat(Alpha, Profile3DiffuseGlow, "Diffuse Glow"s, "Light of the glow around the segments, relative to the light of the segments (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(Alpha, Profile3ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.75f);
// Red Led
PropInt(Alpha, Profile4Color, "Color"s, "Color of lit segments"s, 0x000000, 0xFFFFFF, 0x001000FF);
PropInt(Alpha, Profile4Unlit, "Unlit Color"s, "Color of unlit segments"s, 0x000000, 0xFFFFFF, 0x404040);
PropFloat(Alpha, Profile4Brightness, "Brightness"s, "Brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.5f);
PropFloat(Alpha, Profile4DiffuseGlow, "Diffuse Glow"s, "Light of the glow around the segments, relative to the light of the segments (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(Alpha, Profile4ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.75f);
// Green Led
PropInt(Alpha, Profile5Color, "Color"s, "Color of lit segments"s, 0x000000, 0xFFFFFF, 0x0023FF15);
PropInt(Alpha, Profile5Unlit, "Unlit Color"s, "Color of unlit segments"s, 0x000000, 0xFFFFFF, 0x404040);
PropFloat(Alpha, Profile5Brightness, "Brightness"s, "Brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.5f);
PropFloat(Alpha, Profile5DiffuseGlow, "Diffuse Glow"s, "Light of the glow around the segments, relative to the light of the segments (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(Alpha, Profile5ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.75f);
// Yellow Led
PropInt(Alpha, Profile6Color, "Color"s, "Color of lit segments"s, 0x000000, 0xFFFFFF, 0x0000AAFF);
PropInt(Alpha, Profile6Unlit, "Unlit Color"s, "Color of unlit segments"s, 0x000000, 0xFFFFFF, 0x404040);
PropFloat(Alpha, Profile6Brightness, "Brightness"s, "Brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.5f);
PropFloat(Alpha, Profile6DiffuseGlow, "Diffuse Glow"s, "Light of the glow around the segments, relative to the light of the segments (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(Alpha, Profile6ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.75f);
// Generic Plasma (white: the color comes from the part)
PropInt(Alpha, Profile7Color, "Color"s, "Color of lit segments"s, 0x000000, 0xFFFFFF, 0x00FFFFFF);
PropInt(Alpha, Profile7Unlit, "Unlit Color"s, "Color of unlit segments"s, 0x000000, 0xFFFFFF, 0x404040);
PropFloat(Alpha, Profile7Brightness, "Brightness"s, "Brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.5f);
PropFloat(Alpha, Profile7DiffuseGlow, "Diffuse Glow"s, "Light of the glow around the segments, relative to the light of the segments (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(Alpha, Profile7ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.75f);
// Generic Led (white: the color comes from the part)
PropInt(Alpha, Profile8Color, "Color"s, "Color of lit segments"s, 0x000000, 0xFFFFFF, 0x00FFFFFF);
PropInt(Alpha, Profile8Unlit, "Unlit Color"s, "Color of unlit segments"s, 0x000000, 0xFFFFFF, 0x404040);
PropFloat(Alpha, Profile8Brightness, "Brightness"s, "Brightness level (1 = SDR white)"s, 0.001f, 25.f, 2.5f);
PropFloat(Alpha, Profile8DiffuseGlow, "Diffuse Glow"s, "Light of the glow around the segments, relative to the light of the segments (1 = the glass only spreads it, otherwise energy loss/increase). Only seen through rough glass (glass roughness or glass image of the display)"s, 0.f, 10.f, 1.f);
PropFloat(Alpha, Profile8ColorFade, "Color Fade"s, "Saturated colors can trade color for white if the output can not show the brightness of that color: 0 keeps exact colors (brightness above it has no effect), otherwise fade brightest shades toward white"s, 0.f, 1.f, 0.75f);
// Array access
PropArray(Alpha, ProfileColor, int, Int, Int, m_propAlpha_Profile1Color, m_propAlpha_Profile2Color, m_propAlpha_Profile3Color, m_propAlpha_Profile4Color, m_propAlpha_Profile5Color,
   m_propAlpha_Profile6Color, m_propAlpha_Profile7Color, m_propAlpha_Profile8Color);
PropArray(Alpha, ProfileUnlit, int, Int, Int, m_propAlpha_Profile1Unlit, m_propAlpha_Profile2Unlit, m_propAlpha_Profile3Unlit, m_propAlpha_Profile4Unlit, m_propAlpha_Profile5Unlit,
   m_propAlpha_Profile6Unlit, m_propAlpha_Profile7Unlit, m_propAlpha_Profile8Unlit);
PropArray(Alpha, ProfileBrightness, float, Float, Float, m_propAlpha_Profile1Brightness, m_propAlpha_Profile2Brightness, m_propAlpha_Profile3Brightness, m_propAlpha_Profile4Brightness,
   m_propAlpha_Profile5Brightness, m_propAlpha_Profile6Brightness, m_propAlpha_Profile7Brightness, m_propAlpha_Profile8Brightness);
PropArray(Alpha, ProfileDiffuseGlow, float, Float, Float, m_propAlpha_Profile1DiffuseGlow, m_propAlpha_Profile2DiffuseGlow, m_propAlpha_Profile3DiffuseGlow, m_propAlpha_Profile4DiffuseGlow,
   m_propAlpha_Profile5DiffuseGlow, m_propAlpha_Profile6DiffuseGlow, m_propAlpha_Profile7DiffuseGlow, m_propAlpha_Profile8DiffuseGlow);
PropArray(Alpha, ProfileColorFade, float, Float, Float, m_propAlpha_Profile1ColorFade, m_propAlpha_Profile2ColorFade, m_propAlpha_Profile3ColorFade, m_propAlpha_Profile4ColorFade,
   m_propAlpha_Profile5ColorFade, m_propAlpha_Profile6ColorFade, m_propAlpha_Profile7ColorFade, m_propAlpha_Profile8ColorFade);

// Recent directory
PropStringDyn(RecentDir, ImportDir, "Import directory"s, ""s, ""s);
PropStringDyn(RecentDir, LoadDir, "Table directory"s, ""s, ""s);
PropStringDyn(RecentDir, FontDir, "Font directory"s, ""s, ""s);
PropStringDyn(RecentDir, PhysicsDir, "Physics directory"s, ""s, ""s);
PropStringDyn(RecentDir, ImageDir, "Image directory"s, ""s, ""s);
PropStringDyn(RecentDir, MaterialDir, "Material directory"s, ""s, ""s);
PropStringDyn(RecentDir, SoundDir, "Sound directory"s, ""s, ""s);
PropStringDyn(RecentDir, POVDir, "POV directory"s, ""s, ""s);
PropString(RecentDir, TableFileName0, ""s, ""s, ""s);
PropString(RecentDir, TableFileName1, ""s, ""s, ""s);
PropString(RecentDir, TableFileName2, ""s, ""s, ""s);
PropString(RecentDir, TableFileName3, ""s, ""s, ""s);
PropString(RecentDir, TableFileName4, ""s, ""s, ""s);
PropString(RecentDir, TableFileName5, ""s, ""s, ""s);
PropString(RecentDir, TableFileName6, ""s, ""s, ""s);
PropString(RecentDir, TableFileName7, ""s, ""s, ""s);
PropArray(RecentDir, TableFileName, string, String, String, m_propRecentDir_TableFileName0, m_propRecentDir_TableFileName1, m_propRecentDir_TableFileName2, m_propRecentDir_TableFileName3,
   m_propRecentDir_TableFileName4, m_propRecentDir_TableFileName5, m_propRecentDir_TableFileName6, m_propRecentDir_TableFileName7);

// Controller: legacy VPinMAME B2S/DOF settings, exposed in VPX UI, then provided through Windows registry (replaced by plugin settings)
PropEnum(Controller, DOFContactors, "DOF Contactors"s, "Hints the table script on how to handle contactor events, between sounds and direct output framework"s, int, 2, "Sound FX"s, "DOF"s, "Both"s);
PropEnum(Controller, DOFKnocker, "DOF Knocker"s, "Hints the table script on how to handle knocker events, between sounds and direct output framework"s, int, 2, "Sound FX"s, "DOF"s, "Both"s);
PropEnum(Controller, DOFChimes, "DOF Chimes"s, "Hints the table script on how to handle chime events, between sounds and direct output framework"s, int, 2, "Sound FX"s, "DOF"s, "Both"s);
PropEnum(Controller, DOFBell, "DOF Bell"s, "Hints the table script on how to handle bell events, between sounds and direct output framework"s, int, 2, "Sound FX"s, "DOF"s, "Both"s);
PropEnum(Controller, DOFGear, "DOF Gear"s, "Hints the table script on how to handle gear events, between sounds and direct output framework"s, int, 2, "Sound FX"s, "DOF"s, "Both"s);
PropEnum(Controller, DOFShaker, "DOF Shaker"s, "Hints the table script on how to handle shaker events, between sounds and direct output framework"s, int, 2, "Sound FX"s, "DOF"s, "Both"s);
PropEnum(Controller, DOFFlippers, "DOF Flippers"s, "Hints the table script on how to handle flipper events, between sounds and direct output framework"s, int, 2, "Sound FX"s, "DOF"s, "Both"s);
PropEnum(Controller, DOFTargets, "DOF Targets"s, "Hints the table script on how to handle target events, between sounds and direct output framework"s, int, 2, "Sound FX"s, "DOF"s, "Both"s);
PropEnum(Controller, DOFDropTargets, "DOF Drop Targets"s, "Hints the table script on how to handle drop target events, between sounds and direct output framework"s, int, 2, "Sound FX"s, "DOF"s, "Both"s);
PropBool(Controller, ForceDisableB2S, "Disable B2S"s, "Legacy 'Disable B2S' hints script to avoid using B2S controller. Only works with tables using 'controller.vbs' and not using plugins for backglass rendering"s, false);

// Parts Defaults: Balls
PropFloatUnbounded(DefaultPropsBall, Mass, "Ball Mass"s, "Ball mass (1 = standard ball)"s, 1.f);
PropFloatUnbounded(DefaultPropsBall, Radius, "Ball Radius"s, "Ball radius in VP units (25 = standard ball)"s, 25.f);
PropBool(DefaultPropsBall, ForceReflection, "Force Reflection"s, ""s, false);
PropBool(DefaultPropsBall, DecalMode, "Decal Mode"s, ""s, false);
PropString(DefaultPropsBall, Image, "Ball Image"s, ""s, ""s);
PropString(DefaultPropsBall, DecalImage, "Decal Image"s, ""s, ""s);
PropFloat(DefaultPropsBall, BulbIntensityScale, "Bulb Reflection Intensity Scale"s, ""s, 0.f, 10.f, 1.f);
PropFloat(DefaultPropsBall, PFReflStrength, "Playfield Reflection Strength"s, ""s, 0.f, 10.f, 1.f);
PropInt(DefaultPropsBall, Color, "Color"s, ""s, 0x000000, 0xFFFFFF, 0xFFFFFF);
PropBool(DefaultPropsBall, SphereMap, "Use Sphere Mapping"s, "Use sphere mapped 3D texturing"s, true);
PropBool(DefaultPropsBall, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsBall, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsBall, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Bumper
PropFloatUnbounded(DefaultPropsBumper, Radius, "Radius"s, ""s, 45.f);
PropFloatUnbounded(DefaultPropsBumper, HeightScale, "HeightScale"s, ""s, 90.f);
PropFloatUnbounded(DefaultPropsBumper, RingSpeed, "RingSpeed"s, ""s, 0.5f);
PropFloatUnbounded(DefaultPropsBumper, Orientation, "Orientation"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsBumper, Threshold, "Hit Threshold"s, ""s, 1.f);
PropString(DefaultPropsBumper, Surface, "Surface"s, ""s, ""s);
PropBool(DefaultPropsBumper, CapVisible, "CapVisible"s, ""s, true);
PropBool(DefaultPropsBumper, BaseVisible, "BaseVisible"s, ""s, true);
PropBool(DefaultPropsBumper, RingVisible, "RingVisible"s, ""s, true);
PropBool(DefaultPropsBumper, SkirtVisible, "SkirtVisible"s, ""s, true);
PropBool(DefaultPropsBumper, HasHitEvent, "Has Hit Event"s, ""s, true);
PropBool(DefaultPropsBumper, Collidable, "Collidable"s, ""s, true);
PropFloatUnbounded(DefaultPropsBumper, Force, "Force"s, ""s, 15.f);
PropFloatUnbounded(DefaultPropsBumper, Scatter, "Scatter"s, ""s, 0.f);
PropBool(DefaultPropsBumper, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsBumper, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsBumper, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Decal
PropFloatUnbounded(DefaultPropsDecal, Width, "Width"s, ""s, 100.f);
PropFloatUnbounded(DefaultPropsDecal, Height, "Height"s, ""s, 100.f);
PropFloatUnbounded(DefaultPropsDecal, Rotation, "Rotation"s, ""s, 0.f);
PropString(DefaultPropsDecal, Image, "Image"s, ""s, ""s);
PropString(DefaultPropsDecal, Surface, "Surface"s, ""s, ""s);
PropEnum(DefaultPropsDecal, DecalType, "DecalType"s, ""s, DecalType, DecalImage, "DecalText"s, "DecalImage"s);
PropString(DefaultPropsDecal, Text, "Text"s, ""s, ""s);
PropEnum(DefaultPropsDecal, Sizing, "Sizing"s, ""s, SizingType, ManualSize, "AutoSize"s, "AutoWidth"s, "ManualSize"s);
PropIntUnbounded(DefaultPropsDecal, Color, "Color"s, ""s, 0x000000);
PropBool(DefaultPropsDecal, VerticalText, "VerticalText"s, ""s, false);
PropFloatUnbounded(DefaultPropsDecal, FontSize, "FontSize"s, ""s, 14.25f);
PropString(DefaultPropsDecal, FontName, "FontName"s, ""s, "Arial Black"s);
PropInt(DefaultPropsDecal, FontWeight, "FontWeight"s, ""s, 0, 1000, 400); // FW_NORMAL
PropIntUnbounded(DefaultPropsDecal, FontCharSet, "FontCharSet"s, ""s, 0);
PropBool(DefaultPropsDecal, FontItalic, "FontItalic"s, ""s, false);
PropBool(DefaultPropsDecal, FontUnderline, "FontUnderline"s, ""s, false);
PropBool(DefaultPropsDecal, FontStrikeThrough, "FontStrikeThrough"s, ""s, false);

// Parts Defaults: DispReel
PropString(DefaultPropsDispReel, Image, "Image"s, ""s, ""s);
PropString(DefaultPropsDispReel, Sound, "Sound"s, ""s, ""s);
PropBool(DefaultPropsDispReel, UseImageGrid, "UseImageGrid"s, ""s, false);
PropBool(DefaultPropsDispReel, Visible, "Visible"s, ""s, true);
PropIntUnbounded(DefaultPropsDispReel, ImagesPerRow, "ImagesPerRow"s, ""s, 1);
PropBool(DefaultPropsDispReel, Transparent, "Transparent"s, ""s, false);
PropIntUnbounded(DefaultPropsDispReel, ReelCount, "ReelCount"s, ""s, 5);
PropFloatUnbounded(DefaultPropsDispReel, Width, "Width"s, ""s, 30.f);
PropFloatUnbounded(DefaultPropsDispReel, Height, "Height"s, ""s, 40.f);
PropFloatUnbounded(DefaultPropsDispReel, ReelSpacing, "ReelSpacing"s, ""s, 4.f);
PropIntUnbounded(DefaultPropsDispReel, MotorSteps, "MotorSteps"s, ""s, 2);
PropIntUnbounded(DefaultPropsDispReel, DigitRange, "DigitRange"s, ""s, 9);
PropIntUnbounded(DefaultPropsDispReel, UpdateInterval, "UpdateInterval"s, ""s, 50);
PropInt(DefaultPropsDispReel, BackColor, "BackColor"s, ""s, 0x000000, 0xFFFFFF, RGB(64, 64, 64));
PropBool(DefaultPropsDispReel, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsDispReel, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Flasher
PropFloatUnbounded(DefaultPropsFlasher, Height, "Height"s, ""s, 50.f);
PropFloatUnbounded(DefaultPropsFlasher, RotX, "RotX"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsFlasher, RotY, "RotY"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsFlasher, RotZ, "RotZ"s, ""s, 0.f);
PropInt(DefaultPropsFlasher, Color, "Color"s, ""s, 0x000000, 0xFFFFFF, RGB(50, 200, 50));
PropString(DefaultPropsFlasher, ImageA, "ImageA"s, ""s, ""s);
PropString(DefaultPropsFlasher, ImageB, "ImageB"s, ""s, ""s);
PropIntUnbounded(DefaultPropsFlasher, Opacity, "Opacity"s, ""s, 100);
PropFloatUnbounded(DefaultPropsFlasher, ModulateVsAdd, "ModulateVsAdd"s, ""s, 0.9f);
PropIntUnbounded(DefaultPropsFlasher, FilterAmount, "FilterAmount"s, ""s, 100);
PropBool(DefaultPropsFlasher, Visible, "Visible"s, ""s, true);
PropEnum(DefaultPropsFlasher, AddBlend, "AddBlend"s, ""s, int, 0, "Off"s, "On, amplify"s, "On, absorb"s);
PropEnum(DefaultPropsFlasher, RenderMode, "RenderMode"s, ""s, int, 0, "FLASHER"s, "DMD"s, "DISPLAY"s, "ALPHASEG"s);
PropBool(DefaultPropsFlasher, DisplayTexture, "DisplayTexture"s, ""s, false);
PropEnum(DefaultPropsFlasher, ImageMode, "ImageMode"s, ""s, RampImageAlignment, ImageModeWrap, "ImageModeWorld"s, "ImageModeWrap"s);
PropEnum(DefaultPropsFlasher, Filter, "Filter"s, ""s, Filters, Filter_Overlay, "Filter_None"s, "Filter_Additive"s, "Filter_Overlay"s, "Filter_Multiply"s, "Filter_Screen"s);
PropBool(DefaultPropsFlasher, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsFlasher, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Flipper
PropFloatUnbounded(DefaultPropsFlipper, StartAngle, "StartAngle"s, ""s, 121.f);
PropFloatUnbounded(DefaultPropsFlipper, EndAngle, "EndAngle"s, ""s, 70.f);
// New flippers (loading falls back to the former values, see Flipper::SetDefaultPhysics): a 3" bat with its rubber, 147 VPU from the base to
// the tip (base radius + length + end radius), and the flipper physics of the VPW (nFozzy) setup (JP's agrees on size, mass and friction, with
// a bit lower elasticity, falloff and return). Mass 1.14: their
// mass 1 was tuned on the 10.8 rod inertia, the 10.9 inertia of this shape (k = 0.878) needs 1 / k for the same feel (see PhysicsProfileMigration)
PropFloatUnbounded(DefaultPropsFlipper, BaseRadius, "BaseRadius"s, ""s, 20.6f);
PropFloatUnbounded(DefaultPropsFlipper, EndRadius, "EndRadius"s, ""s, 11.8f);
PropFloatUnbounded(DefaultPropsFlipper, Length, "Length (min difficulty)"s, ""s, 114.6f);
PropFloatUnbounded(DefaultPropsFlipper, MaxDifLength, "Length (max difficulty)"s, "Flipper length at maximum difficulty (0 = same as Length)"s, 0.f);
PropIntUnbounded(DefaultPropsFlipper, Color, "Color"s, ""s, (int)RGB(255, 255, 255));
PropIntUnbounded(DefaultPropsFlipper, RubberColor, "RubberColor"s, ""s, (int)RGB(128, 50, 50));
PropString(DefaultPropsFlipper, Surface, "Surface"s, ""s, ""s);
PropFloatUnbounded(DefaultPropsFlipper, Height, "Height"s, ""s, 50.f);
PropFloatUnbounded(DefaultPropsFlipper, RubberThickness, "RubberThickness"s, ""s, 7.f);
PropFloatUnbounded(DefaultPropsFlipper, RubberHeight, "Rubber Offset"s, ""s, 19.f);
PropFloatUnbounded(DefaultPropsFlipper, RubberWidth, "RubberWidth"s, ""s, 24.f);
PropBool(DefaultPropsFlipper, Visible, "Visible"s, ""s, true);
PropBool(DefaultPropsFlipper, Enabled, "Enabled"s, ""s, true);
PropFloatUnbounded(DefaultPropsFlipper, Scatter, "Scatter"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsFlipper, Strength, "Strength"s, ""s, 2200.f);
PropFloatUnbounded(DefaultPropsFlipper, EOSTorque, "EOSTorque"s, ""s, 0.75f);
PropFloatUnbounded(DefaultPropsFlipper, EOSTorqueAngle, "EOSTorqueAngle"s, ""s, 6.f);
PropFloatUnbounded(DefaultPropsFlipper, ReturnStrength, "ReturnStrength"s, ""s, 0.055f);
PropFloatUnbounded(DefaultPropsFlipper, Mass, "Mass"s, ""s, 1.14f); // previously Mass was called Speed
PropFloatUnbounded(DefaultPropsFlipper, Elasticity, "Elasticity"s, ""s, 0.88f);
PropFloatUnbounded(DefaultPropsFlipper, ElasticityFalloff, "ElasticityFalloff"s, ""s, 0.15f);
PropFloatUnbounded(DefaultPropsFlipper, Friction, "Friction"s, ""s, 0.9f);
PropFloatUnbounded(DefaultPropsFlipper, RampUp, "RampUp"s, ""s, 3.0f);
PropBool(DefaultPropsFlipper, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsFlipper, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsFlipper, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Gate
PropFloatUnbounded(DefaultPropsGate, Length, "Length"s, ""s, 100.f);
PropFloatUnbounded(DefaultPropsGate, Height, "Height"s, ""s, 56.f); // Axle above the ball, so that the 10.9 bracket plates clear it (see PhysicsProfileMigration::GateClearanceHeight)
PropFloatUnbounded(DefaultPropsGate, Rotation, "Rotation"s, ""s, -90.f);
PropBool(DefaultPropsGate, ShowBracket, "ShowBracket"s, ""s, true);
PropEnum1(DefaultPropsGate, GateType, "GateType"s, ""s, GateType, GateWireW, "GateWireW"s, "GateWireRectangle"s, "GatePlate"s, "GateLongPlate"s);
PropBool(DefaultPropsGate, Collidable, "Collidable"s, ""s, true);
PropFloatUnbounded(DefaultPropsGate, AngleMin, "Close Angle"s, "Close angle, in radians"s, 0.f);
PropFloatUnbounded(DefaultPropsGate, AngleMax, "Open Angle"s, "Open angle, in radians"s, (float)(M_PI / 2.0));
PropBool(DefaultPropsGate, Visible, "Visible"s, ""s, true);
PropString(DefaultPropsGate, Surface, "Surface"s, ""s, ""s);
PropBool(DefaultPropsGate, TwoWay, "TwoWay"s, ""s, true);
PropFloatUnbounded(DefaultPropsGate, Elasticity, "Elasticity"s, ""s, 0.3f);
PropFloatUnbounded(DefaultPropsGate, Friction, "Friction"s, ""s, 0.02f);
PropFloatUnbounded(DefaultPropsGate, AntiFriction, "Damping"s, ""s, 0.975f);
PropFloatUnbounded(DefaultPropsGate, Scatter, "Scatter"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsGate, GravityFactor, "GravityFactor"s, ""s, 3.f);
PropBool(DefaultPropsGate, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsGate, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsGate, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: HitTarget
PropBool(DefaultPropsHitTarget, LegacyMode, "LegacyMode"s, ""s, false);
PropBool(DefaultPropsHitTarget, HitEvent, "HitEvent"s, ""s, true);
PropBool(DefaultPropsHitTarget, Visible, "Visible"s, ""s, true);
PropBool(DefaultPropsHitTarget, IsDropped, "IsDropped"s, ""s, false);
PropFloatUnbounded(DefaultPropsHitTarget, Position_Z, "Position_Z"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsHitTarget, ScaleX, "ScaleX"s, ""s, 32.f);
PropFloatUnbounded(DefaultPropsHitTarget, ScaleY, "ScaleY"s, ""s, 32.f);
PropFloatUnbounded(DefaultPropsHitTarget, ScaleZ, "ScaleZ"s, ""s, 32.f);
PropFloatUnbounded(DefaultPropsHitTarget, Orientation, "Orientation"s, ""s, 0.f);
PropString(DefaultPropsHitTarget, Image, "Image"s, ""s, ""s);
PropEnum1(DefaultPropsHitTarget, TargetType, "TargetType"s, ""s, TargetType, DropTargetSimple, "DropTargetBeveled"s, "DropTargetSimple"s, "HitTargetRound"s, "HitTargetRectangle"s,
   "HitFatTargetRectangle"s, "HitFatTargetSquare"s, "DropTargetFlatSimple"s, "HitFatTargetSlim"s, "HitTargetSlim"s);
PropFloatUnbounded(DefaultPropsHitTarget, HitThreshold, "HitThreshold"s, ""s, 2.f);
PropFloatUnbounded(DefaultPropsHitTarget, DropSpeed, "Drop Speed"s, "Speed of the drop/raise animation (negative: default of the target type, 0.5 for drop targets, 0.2 for hit targets)"s, -1.f);
PropBool(DefaultPropsHitTarget, Collidable, "Collidable"s, ""s, true);
PropFloatUnbounded(DefaultPropsHitTarget, DisableLighting, "DisableLighting"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsHitTarget, DisableLightingBelow, "DisableLightingBelow"s, ""s, 1.f);
PropIntUnbounded(DefaultPropsHitTarget, RaiseDelay, "RaiseDelay"s, ""s, 100);
PropFloatUnbounded(DefaultPropsHitTarget, Elasticity, "Elasticity"s, ""s, 0.35f);
PropFloatUnbounded(DefaultPropsHitTarget, ElasticityFalloff, "ElasticityFalloff"s, ""s, 0.5f);
PropFloatUnbounded(DefaultPropsHitTarget, Friction, "Friction"s, ""s, 0.2f);
PropFloatUnbounded(DefaultPropsHitTarget, Scatter, "Scatter"s, ""s, 5.f);
PropBool(DefaultPropsHitTarget, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsHitTarget, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsHitTarget, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Kicker
PropFloatUnbounded(DefaultPropsKicker, Radius, "Radius"s, ""s, 25.f);
PropBool(DefaultPropsKicker, Enabled, "Enabled"s, ""s, true);
PropFloatUnbounded(DefaultPropsKicker, HitAccuracy, "HitAccuracy"s, ""s, 0.5f);
PropFloatUnbounded(DefaultPropsKicker, HitHeight, "HitHeight"s, ""s, 35.f);
PropFloatUnbounded(DefaultPropsKicker, Orientation, "Orientation"s, ""s, 0.f);
PropString(DefaultPropsKicker, Surface, "Surface"s, ""s, ""s);
PropEnum(DefaultPropsKicker, KickerType, "KickerType"s, ""s, KickerType, KickerHole, "KickerInvisible"s, "KickerHole"s, "KickerCup"s, "KickerHoleSimple"s, "KickerWilliams"s,
   "KickerGottlieb"s, "KickerCup2"s);
PropBool(DefaultPropsKicker, FallThrough, "FallThrough"s, ""s, false);
PropBool(DefaultPropsKicker, Legacy, "Legacy"s, ""s, true);
PropFloatUnbounded(DefaultPropsKicker, Scatter, "Scatter"s, ""s, 0.f);
PropBool(DefaultPropsKicker, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsKicker, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Light
PropFloatUnbounded(DefaultPropsLight, Falloff, "Falloff"s, ""s, 50.f);
PropFloatUnbounded(DefaultPropsLight, FalloffPower, "FalloffPower"s, ""s, 2.f);
PropFloatUnbounded(DefaultPropsLight, LightState, "LightState"s, ""s, 0.f);
PropInt(DefaultPropsLight, Color, "Color"s, ""s, 0x000000, 0xFFFFFF, RGB(255, 169, 87)); // Default to 2700K incandescent bulb
PropInt(DefaultPropsLight, ColorFull, "ColorFull"s, ""s, 0x000000, 0xFFFFFF, RGB(255, 169, 87)); // Default to 2700K incandescent bulb (burst is useless since VPX is HDR)
PropString(DefaultPropsLight, OffImage, "OffImage"s, ""s, ""s);
PropString(DefaultPropsLight, BlinkPattern, "BlinkPattern"s, ""s, "10"s);
PropIntUnbounded(DefaultPropsLight, BlinkInterval, "BlinkInterval"s, ""s, 125);
PropFloatUnbounded(DefaultPropsLight, Intensity, "Intensity"s, ""s, 10.f);
PropFloatUnbounded(DefaultPropsLight, TransmissionScale, "TransmissionScale"s, ""s, 0.5f);
PropString(DefaultPropsLight, Surface, "Surface"s, ""s, ""s);
PropFloatUnbounded(DefaultPropsLight, FadeSpeedUp, "FadeSpeedUp"s, "Fade-in speed, in intensity per ms (fade time = Intensity / value)"s, 10.f * (float)(1.0 / 200.0)); // Default: 200ms up at intensity 10 (slow incandescent bulb)
PropFloatUnbounded(DefaultPropsLight, FadeSpeedDown, "FadeSpeedDown"s, "Fade-out speed, in intensity per ms (fade time = Intensity / value)"s, 10.f * (float)(1.0 / 500.0)); // Default: 500ms down at intensity 10 (slow incandescent bulb)
PropBool(DefaultPropsLight, Bulb, "Bulb"s, ""s, false);
PropBool(DefaultPropsLight, ImageMode, "ImageMode"s, ""s, false);
PropBool(DefaultPropsLight, ShowBulbMesh, "ShowBulbMesh"s, ""s, false);
PropBool(DefaultPropsLight, StaticBulbMesh, "StaticBulbMesh"s, ""s, true);
PropBool(DefaultPropsLight, ShowReflectionOnBall, "ShowReflectionOnBall"s, ""s, true);
PropFloatUnbounded(DefaultPropsLight, ScaleBulbMesh, "Bulb Mesh Radius"s, ""s, 20.f);
PropFloatUnbounded(DefaultPropsLight, BulbModulateVsAdd, "BulbModulateVsAdd"s, ""s, 0.9f);
PropFloatUnbounded(DefaultPropsLight, BulbHaloHeight, "BulbHaloHeight"s, ""s, 28.f);
PropBool(DefaultPropsLight, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsLight, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsLight, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: LightSeq
PropIntUnbounded(DefaultPropsLightSeq, UpdateInterval, "UpdateInterval"s, ""s, 25);
PropString(DefaultPropsLightSeq, Collection, "Collection"s, ""s, ""s);
PropFloatUnbounded(DefaultPropsLightSeq, CenterX, "CenterX"s, ""s, (float)(EDITOR_BG_WIDTH / 2));
PropFloatUnbounded(DefaultPropsLightSeq, CenterY, "CenterY"s, ""s, (float)((2 * EDITOR_BG_WIDTH) / 2));
PropBool(DefaultPropsLightSeq, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsLightSeq, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: PartGroup
PropBool(DefaultPropsPartGroup, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsPartGroup, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Plunger
PropFloatUnbounded(DefaultPropsPlunger, Height, "Bottom Margin"s, "Length of the plunger housing behind the tip"s, 20.f);
PropFloatUnbounded(DefaultPropsPlunger, Width, "Half Width"s, ""s, 25.f);
PropFloatUnbounded(DefaultPropsPlunger, ZAdjust, "ZAdjust"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsPlunger, Stroke, "Stroke"s, ""s, 141.f); // Typical mechanical plunger: 3 inch stroke (see ParkPosition)
PropFloatUnbounded(DefaultPropsPlunger, PullSpeed, "PullSpeed"s, ""s, 0.25f); // As in the template tables
PropEnum1(DefaultPropsPlunger, PlungerType, "PlungerType"s, ""s, PlungerType, PlungerTypeModern, "PlungerTypeModern"s, "PlungerTypeFlat"s, "PlungerTypeCustom"s);
PropString(DefaultPropsPlunger, Image, "Image"s, ""s, ""s);
PropIntUnbounded(DefaultPropsPlunger, AnimFrames, "AnimFrames"s, ""s, 1);
PropString(DefaultPropsPlunger, Surface, "Surface"s, ""s, ""s);
PropBool(DefaultPropsPlunger, MechPlunger, "MechPlunger"s, ""s, false); // plungers require selection for mechanical input
PropBool(DefaultPropsPlunger, AutoPlunger, "AutoPlunger"s, ""s, false);
PropBool(DefaultPropsPlunger, Visible, "Visible"s, ""s, true);
PropString(DefaultPropsPlunger, CustomTipShape, "CustomTipShape"s, ""s, "0 .34; 2 .6; 3 .64; 5 .7; 7 .84; 8 .88; 9 .9; 11 .92; 14 .92; 39 .84"s);
PropFloatUnbounded(DefaultPropsPlunger, CustomRodDiam, "CustomRodDiam"s, ""s, 0.60f);
PropFloatUnbounded(DefaultPropsPlunger, CustomRingGap, "CustomRingGap"s, ""s, 2.0f);
PropFloatUnbounded(DefaultPropsPlunger, CustomRingDiam, "CustomRingDiam"s, ""s, 0.94f);
PropFloatUnbounded(DefaultPropsPlunger, CustomRingWidth, "CustomRingWidth"s, ""s, 3.0f);
PropFloatUnbounded(DefaultPropsPlunger, CustomSpringDiam, "CustomSpringDiam"s, ""s, 0.77f);
PropFloatUnbounded(DefaultPropsPlunger, CustomSpringGauge, "CustomSpringGauge"s, ""s, 1.38f);
PropFloatUnbounded(DefaultPropsPlunger, CustomSpringLoops, "CustomSpringLoops"s, ""s, 8.0f);
PropFloatUnbounded(DefaultPropsPlunger, CustomSpringEndLoops, "CustomSpringEndLoops"s, ""s, 2.5f);
PropFloatUnbounded(DefaultPropsPlunger, ReleaseSpeed, "ReleaseSpeed"s, ""s, 100.f); // Nominal strength (percent), as in the template tables
PropFloatUnbounded(DefaultPropsPlunger, MechStrength, "Mech Strength"s, "Spring strength coupling the plunger to a mechanical (analog) plunger input"s, 85.f);
PropFloatUnbounded(DefaultPropsPlunger, ParkPosition, "Park Position"s, "Rest position, as a fraction of the stroke (0..1)"s,
   (float)(0.5 / 3.0)); // typical mechanical plunger has 3 inch stroke and 0.5 inch rest position //!! 0.01f better for some HW-plungers, but this seems to be rather a firmware/config issue
PropFloatUnbounded(DefaultPropsPlunger, ScatterVelocity, "ScatterVelocity"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsPlunger, MomentumXfer, "MomentumXfer"s, ""s, 1.f);
PropBool(DefaultPropsPlunger, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsPlunger, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsPlunger, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Primitive
PropInt(DefaultPropsPrimitive, Sides, "Sides"s, "Number of sides of the legacy (built-in) primitive mesh"s, 3, 100 /* Max_Primitive_Sides */, 4);
PropInt(DefaultPropsPrimitive, SideColor, "SideColor"s, ""s, 0x000000, 0xFFFFFF, RGB(150, 150, 150));
PropBool(DefaultPropsPrimitive, Visible, "Visible"s, ""s, true);
PropBool(DefaultPropsPrimitive, StaticRendering, "StaticRendering"s, ""s, true);
PropBool(DefaultPropsPrimitive, DrawTexturesInside, "DrawTexturesInside"s, ""s, false);
PropFloatUnbounded(DefaultPropsPrimitive, Position_Z, "Position_Z"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, Size_X, "Size_X"s, ""s, 100.f);
PropFloatUnbounded(DefaultPropsPrimitive, Size_Y, "Size_Y"s, ""s, 100.f);
PropFloatUnbounded(DefaultPropsPrimitive, Size_Z, "Size_Z"s, ""s, 100.f);
PropFloatUnbounded(DefaultPropsPrimitive, RotAndTra0, "Orientation X"s, "Orientation around X, in degrees"s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, RotAndTra1, "Orientation Y"s, "Orientation around Y, in degrees"s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, RotAndTra2, "Orientation Z"s, "Orientation around Z, in degrees"s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, RotAndTra3, "Translation X"s, "Additional X offset applied after the base transform"s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, RotAndTra4, "Translation Y"s, "Additional Y offset applied after the base transform"s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, RotAndTra5, "Translation Z"s, "Additional Z offset applied after the base transform"s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, RotAndTra6, "Rotation X"s, "Additional rotation around X, in degrees"s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, RotAndTra7, "Rotation Y"s, "Additional rotation around Y, in degrees"s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, RotAndTra8, "Rotation Z"s, "Additional rotation around Z, in degrees"s, 0.f);
PropString(DefaultPropsPrimitive, Image, "Image"s, ""s, ""s);
PropString(DefaultPropsPrimitive, NormalMap, "NormalMap"s, ""s, ""s);
PropBool(DefaultPropsPrimitive, HitEvent, "HitEvent"s, ""s, false);
PropFloatUnbounded(DefaultPropsPrimitive, HitThreshold, "HitThreshold"s, ""s, 2.f);
PropFloatUnbounded(DefaultPropsPrimitive, Opacity, "Opacity"s, ""s, 100.f);
PropBool(DefaultPropsPrimitive, AddBlend, "AddBlend"s, ""s, false);
PropBool(DefaultPropsPrimitive, DepthMask, "DepthMask"s, ""s, true);
PropInt(DefaultPropsPrimitive, Color, "Color"s, ""s, 0x000000, 0xFFFFFF, 0xFFFFFF);
PropFloatUnbounded(DefaultPropsPrimitive, EdgeFactorUI, "EdgeFactorUI"s, ""s, 0.25f);
PropFloatUnbounded(DefaultPropsPrimitive, CollisionReductionFactor, "CollisionReductionFactor"s, ""s, 0.f);
PropBool(DefaultPropsPrimitive, Collidable, "Collidable"s, ""s, true);
PropBool(DefaultPropsPrimitive, IsToy, "IsToy"s, ""s, false);
PropFloatUnbounded(DefaultPropsPrimitive, DisableLighting, "DisableLighting"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsPrimitive, DisableLightingBelow, "DisableLightingBelow"s, ""s, 1.f);
PropBool(DefaultPropsPrimitive, BackfacesEnabled, "BackfacesEnabled"s, ""s, false);
PropBool(DefaultPropsPrimitive, DisplayTexture, "DisplayTexture"s, ""s, false);
PropBool(DefaultPropsPrimitive, ObjectSpaceNormalMap, "ObjectSpaceNormalMap"s, ""s, false);
PropFloatUnbounded(DefaultPropsPrimitive, Elasticity, "Elasticity"s, ""s, 0.3f);
PropFloatUnbounded(DefaultPropsPrimitive, ElasticityFalloff, "ElasticityFalloff"s, ""s, 0.5f);
PropFloatUnbounded(DefaultPropsPrimitive, Friction, "Friction"s, ""s, 0.3f);
PropFloatUnbounded(DefaultPropsPrimitive, Scatter, "Scatter"s, ""s, 0.f);
PropBool(DefaultPropsPrimitive, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsPrimitive, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsPrimitive, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Ramp
PropFloatUnbounded(DefaultPropsRamp, Length, "Length"s, ""s, 400.f);
PropFloatUnbounded(DefaultPropsRamp, HeightBottom, "HeightBottom"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsRamp, HeightTop, "HeightTop"s, ""s, 50.f);
PropFloatUnbounded(DefaultPropsRamp, WidthBottom, "WidthBottom"s, ""s, 75.f);
PropFloatUnbounded(DefaultPropsRamp, WidthTop, "WidthTop"s, ""s, 60.f);
PropEnum(
   DefaultPropsRamp, RampType, "RampType"s, ""s, RampType, RampTypeFlat, "RampTypeFlat"s, "RampType4Wire"s, "RampType2Wire"s, "RampType3WireLeft"s, "RampType3WireRight"s, "RampType1Wire"s);
PropString(DefaultPropsRamp, Image, "Image"s, ""s, ""s);
PropEnum(DefaultPropsRamp, ImageMode, "ImageMode"s, ""s, RampImageAlignment, ImageModeWorld, "ImageModeWorld"s, "ImageModeWrap"s);
PropBool(DefaultPropsRamp, ImageWalls, "ImageWalls"s, ""s, true);
PropFloatUnbounded(DefaultPropsRamp, LeftWallHeight, "LeftWallHeight"s, ""s, 62.f);
PropFloatUnbounded(DefaultPropsRamp, RightWallHeight, "RightWallHeight"s, ""s, 62.f);
PropFloatUnbounded(DefaultPropsRamp, LeftWallHeightVisible, "LeftWallHeightVisible"s, ""s, 30.f);
PropFloatUnbounded(DefaultPropsRamp, RightWallHeightVisible, "RightWallHeightVisible"s, ""s, 30.f);
PropBool(DefaultPropsRamp, HitEvent, "HitEvent"s, ""s, false);
PropFloatUnbounded(DefaultPropsRamp, HitThreshold, "HitThreshold"s, ""s, 2.f);
PropBool(DefaultPropsRamp, Visible, "Visible"s, ""s, true);
PropBool(DefaultPropsRamp, Collidable, "Collidable"s, ""s, true);
PropFloatUnbounded(DefaultPropsRamp, WireDiameter, "WireDiameter"s, ""s, 8.f);
PropFloatUnbounded(DefaultPropsRamp, WireDistanceX, "WireDistanceX"s, ""s, 38.f);
PropFloatUnbounded(DefaultPropsRamp, WireDistanceY, "WireDistanceY"s, ""s, 88.f);
PropFloatUnbounded(DefaultPropsRamp, Elasticity, "Elasticity"s, ""s, 0.3f);
PropFloatUnbounded(DefaultPropsRamp, Friction, "Friction"s, ""s, 0.3f);
PropFloatUnbounded(DefaultPropsRamp, Scatter, "Scatter"s, ""s, 0.f);
PropBool(DefaultPropsRamp, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsRamp, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsRamp, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Rubber
PropFloatUnbounded(DefaultPropsRubber, HitHeight, "HitHeight"s, ""s, 25.f);
PropFloatUnbounded(DefaultPropsRubber, Height, "Height"s, ""s, 25.f);
PropIntUnbounded(DefaultPropsRubber, Thickness, "Thickness"s, ""s, 8);
PropString(DefaultPropsRubber, Image, "Image"s, ""s, ""s);
PropBool(DefaultPropsRubber, HitEvent, "HitEvent"s, ""s, false);
PropBool(DefaultPropsRubber, Visible, "Visible"s, ""s, true);
PropBool(DefaultPropsRubber, Collidable, "Collidable"s, ""s, true);
PropBool(DefaultPropsRubber, EnableStaticRendering, "EnableStaticRendering"s, ""s, true);
PropBool(DefaultPropsRubber, EnableShowInEditor, "EnableShowInEditor"s, ""s, false);
PropFloatUnbounded(DefaultPropsRubber, RotX, "RotX"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsRubber, RotY, "RotY"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsRubber, RotZ, "RotZ"s, ""s, 0.f);
PropBool(DefaultPropsRubber, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
// New rubbers (loading falls back to the former values, see Rubber::SetDefaultPhysics): the measured rubber bounce curve of the nFozzy/VPW
// scripts (Dampener: coefficient of restitution 0.97 at 3.77 VPU/VPT, 0.874 at 15.84, 0.64 at 56) fits elasticity 1.0 / falloff 0.17, JP's
// 2026 rubber materials use 0.9 / 0.15 (posts) to 0.45 (long bands), both friction 0.9
PropFloatUnbounded(DefaultPropsRubber, Elasticity, "Elasticity"s, ""s, 0.9f);
PropFloatUnbounded(DefaultPropsRubber, ElasticityFalloff, "ElasticityFalloff"s, ""s, 0.17f);
PropFloatUnbounded(DefaultPropsRubber, Friction, "Friction"s, ""s, 0.9f);
PropFloatUnbounded(DefaultPropsRubber, Scatter, "Scatter"s, ""s, 5.f);
PropBool(DefaultPropsRubber, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsRubber, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Spinner
PropFloatUnbounded(DefaultPropsSpinner, Length, "Length"s, ""s, 80.f);
PropFloatUnbounded(DefaultPropsSpinner, Rotation, "Rotation"s, ""s, 0.f);
PropBool(DefaultPropsSpinner, ShowBracket, "ShowBracket"s, ""s, true);
PropFloatUnbounded(DefaultPropsSpinner, Height, "Height"s, ""s, 60.f); // Note: this property used to be an int (scaled by 1000)
PropFloatUnbounded(DefaultPropsSpinner, AngleMax, "Angle Max"s, "Maximum angle, in degrees"s, 0.f);
PropFloatUnbounded(DefaultPropsSpinner, AngleMin, "Angle Min"s, "Minimum angle, in degrees"s, 0.f);
PropBool(DefaultPropsSpinner, Visible, "Visible"s, ""s, true);
PropString(DefaultPropsSpinner, Image, "Image"s, ""s, ""s);
PropString(DefaultPropsSpinner, Surface, "Surface"s, ""s, ""s);
PropFloatUnbounded(DefaultPropsSpinner, Elasticity, "Elasticity"s, ""s, 0.3f);
PropFloatUnbounded(DefaultPropsSpinner, AntiFriction, "Damping"s, ""s, 0.9879f);
PropBool(DefaultPropsSpinner, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsSpinner, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsSpinner, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Surface (Wall)
PropFloatUnbounded(DefaultPropsWall, Width, "Width"s, ""s, 50.f);
PropFloatUnbounded(DefaultPropsWall, Length, "Length"s, ""s, 50.f);
PropFloatUnbounded(DefaultPropsWall, Elasticity, "Elasticity"s, ""s, 0.3f);
PropFloatUnbounded(DefaultPropsWall, ElasticityFallOff, "Elasticity Falloff"s, ""s, 0.0f);
PropFloatUnbounded(DefaultPropsWall, Friction, "Friction"s, ""s, 0.3f);
PropFloatUnbounded(DefaultPropsWall, Scatter, "Scatter"s, ""s, 0.f);
PropBool(DefaultPropsWall, HitEvent, "HitEvent"s, ""s, false);
PropFloatUnbounded(DefaultPropsWall, HitThreshold, "HitThreshold"s, ""s, 2.0f);
PropFloatUnbounded(DefaultPropsWall, SlingshotThreshold, "SlingshotThreshold"s, ""s, 0.0f);
PropString(DefaultPropsWall, TopImage, "TopImage"s, ""s, ""s);
PropString(DefaultPropsWall, SideImage, "SideImage"s, ""s, ""s);
PropBool(DefaultPropsWall, Droppable, "Droppable"s, ""s, false);
PropBool(DefaultPropsWall, Flipbook, "Flipbook"s, ""s, false);
PropBool(DefaultPropsWall, IsBottomSolid, "IsBottomSolid"s, ""s, true);
PropFloatUnbounded(DefaultPropsWall, HeightBottom, "HeightBottom"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsWall, HeightTop, "HeightTop"s, ""s, 50.f);
PropBool(DefaultPropsWall, DisplayTexture, "DisplayTexture"s, ""s, false);
PropFloatUnbounded(DefaultPropsWall, SlingshotForce, "SlingshotForce"s, ""s, 80.f);
PropBool(DefaultPropsWall, SlingshotAnimation, "SlingshotAnimation"s, ""s, true);
PropBool(DefaultPropsWall, Visible, "Visible"s, ""s, true);
PropBool(DefaultPropsWall, SideVisible, "SideVisible"s, ""s, true);
PropBool(DefaultPropsWall, Collidable, "Collidable"s, ""s, true);
PropFloatUnbounded(DefaultPropsWall, DisableLighting, "DisableLighting"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsWall, DisableLightingBelow, "DisableLightingBelow"s, ""s, 1.f);
PropBool(DefaultPropsWall, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsWall, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsWall, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Textbox
PropFloatUnbounded(DefaultPropsTextbox, Width, "Width"s, ""s, 100.f);
PropFloatUnbounded(DefaultPropsTextbox, Height, "Height"s, ""s, 50.f);
PropIntUnbounded(DefaultPropsTextbox, BackColor, "BackColor"s, ""s, 0x000000);
PropIntUnbounded(DefaultPropsTextbox, FontColor, "FontColor"s, ""s, 0xFFFFFF);
PropFloatUnbounded(DefaultPropsTextbox, IntensityScale, "IntensityScale"s, ""s, 1.f);
PropEnum(DefaultPropsTextbox, TextAlignment, "TextAlignment"s, ""s, TextAlignment, TextAlignRight, "TextAlignLeft"s, "TextAlignCenter"s, "TextAlignRight"s);
PropBool(DefaultPropsTextbox, Transparent, "Transparent"s, ""s, false);
PropBool(DefaultPropsTextbox, DMD, "DMD"s, ""s, false);
PropString(DefaultPropsTextbox, Text, "Text"s, ""s, ""s);
PropFloatUnbounded(DefaultPropsTextbox, FontSize, "FontSize"s, ""s, 14.25f);
PropString(DefaultPropsTextbox, FontName, "FontName"s, ""s, "Arial Black"s);
PropInt(DefaultPropsTextbox, FontWeight, "FontWeight"s, ""s, 0, 1000, 400); // FW_NORMAL
PropIntUnbounded(DefaultPropsTextbox, FontCharSet, "FontCharSet"s, ""s, 0);
PropBool(DefaultPropsTextbox, FontItalic, "FontItalic"s, ""s, false);
PropBool(DefaultPropsTextbox, FontUnderline, "FontUnderline"s, ""s, false);
PropBool(DefaultPropsTextbox, FontStrikeThrough, "FontStrikeThrough"s, ""s, false);
PropBool(DefaultPropsTextbox, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsTextbox, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Timer
PropBool(DefaultPropsTimer, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsTimer, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Parts Defaults: Trigger
PropFloatUnbounded(DefaultPropsTrigger, Radius, "Radius"s, ""s, 25.f);
PropFloatUnbounded(DefaultPropsTrigger, Rotation, "Rotation"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsTrigger, WireThickness, "WireThickness"s, ""s, 0.f);
PropFloatUnbounded(DefaultPropsTrigger, ScaleX, "ScaleX"s, ""s, 1.f);
PropFloatUnbounded(DefaultPropsTrigger, ScaleY, "ScaleY"s, ""s, 1.f);
PropBool(DefaultPropsTrigger, Enabled, "Enabled"s, ""s, true);
PropBool(DefaultPropsTrigger, Visible, "Visible"s, ""s, true);
PropFloatUnbounded(DefaultPropsTrigger, HitHeight, "HitHeight"s, ""s, 50.f);
PropEnum(DefaultPropsTrigger, Shape, "Shape"s, ""s, TriggerShape, TriggerWireA, "None"s, "Wire A"s, "Star"s, "Wire B"s, "Button"s, "Wire C"s, "Wire D"s, "Inder"s);
PropString(DefaultPropsTrigger, Surface, "Surface"s, ""s, ""s);
PropFloatUnbounded(DefaultPropsTrigger, AnimSpeed, "AnimSpeed"s, ""s, 1.f);
PropBool(DefaultPropsTrigger, ReflectionEnabled, "Reflection Enabled"s, ""s, true);
PropBool(DefaultPropsTrigger, TimerEnabled, "Timer Enabled"s, ""s, false);
PropInt(DefaultPropsTrigger, TimerInterval, "Timer Interval"s, "Timer interval in milliseconds (-1 = once per frame, -2 = on each game logic update)"s, -2, 10000, 100);

// Default core plugins enable state
PropBoolDyn(PluginAltSound, Enable, "Enable"s, "Enable AltSound plugin"s, true);
PropBoolDyn(PluginB2S, Enable, "Enable"s, "Enable B2S plugin"s, true);
PropBoolDyn(PluginDMDUtil, Enable, "Enable"s, "Enable DMDUtil plugin"s, false);
PropBoolDyn(PluginFlexDMD, Enable, "Enable"s, "Enable FlexDMD plugin"s, true);
PropBoolDyn(PluginPinMAME, Enable, "Enable"s, "Enable PinMAME plugin"s, true);
PropBoolDyn(PluginPUP, Enable, "Enable"s, "Enable PinUp Player plugin"s, true);
PropBoolDyn(PluginNixie, Enable, "Enable"s, "Enable Nixie plugin"s, true);
PropBoolDyn(PluginSerum, Enable, "Enable"s, "Enable Serum plugin"s, true);
PropBoolDyn(PluginWMP, Enable, "Enable"s, "Enable WMP plugin"s, true);
PropBoolDyn(PluginVNI, Enable, "Enable"s, "Enable VNI plugin"s, true);

// Editor settings
PropIntUnbounded(Editor, WindowLeft, "WindowLeft"s, "Main window left"s, -1);
PropIntUnbounded(Editor, WindowTop, "WindowTop"s, "Main window top"s, -1);
PropIntUnbounded(Editor, WindowRight, "WindowRight"s, "Main window right"s, -1);
PropIntUnbounded(Editor, WindowBottom, "WindowBottom"s, "Main window bottom"s, -1);
PropBool(Editor, WindowMaximized, "WindowMaximized"s, "Main window maximized"s, false);
// Live editor navigation preferences
#ifdef __APPLE__
#define VPX_NAV_ALT_DEFAULT true
#else
#define VPX_NAV_ALT_DEFAULT false
#endif
PropBool(Editor, NavOrbitSelection, "Orbit Around Selection"s, "Orbit and zoom around the selected parts instead of the view center"s, true);
PropBool(Editor, NavZoomToMouse, "Zoom To Mouse Position"s, "Mouse wheel zooms toward the cursor instead of the view center"s, true);
PropBool(Editor, NavInvertZoom, "Invert Zoom"s, "Invert the direction of the mouse wheel zoom"s, false);
PropFloat(Editor, NavOrbitSensitivity, "Orbit Sensitivity"s, "Speed of the camera orbit when dragging"s, 0.1f, 5.f, 1.f);
PropFloat(Editor, NavFovY, "Field Of View"s, "Vertical field of view of the editor perspective camera, in degrees (39.6 is a 50 mm lens on a 24 mm sensor)"s, 15.f, 100.f, 39.6f);
PropInt(Editor, NavSelectionDisplay, "Selection Display"s, "How selected parts are shown: 0 = edges only (surface shading untouched), 1 = edges and tint, 2 = not shown"s, 0, 2, 0);
PropBool(Editor, NavAutoDepth, "Auto Depth"s, "With nothing selected, orbit around the 3D point under the cursor when the drag starts"s, true);
PropBool(Editor, NavAltMiddleButton, "Alt Acts As Middle Button"s, "Alt + left drag orbits / pans like the middle button (for trackpads and mice without a middle button)"s, VPX_NAV_ALT_DEFAULT);
PropBool(Editor, NavTrackpad, "Trackpad Scrolling"s, "Two finger scroll pans the view, Ctrl / Cmd + scroll zooms (instead of scroll zooming)"s, VPX_NAV_ALT_DEFAULT);
PropBool(Editor, NavEmulateNumpad, "Emulate Numpad"s, "Top row digits act as the numpad view keys (1 front, 3 side, 7 top, 5 perspective/orthographic, 2/4/6/8 orbit step); edit mode only, while the table is not playing"s, VPX_NAV_ALT_DEFAULT);
PropBool(Editor, NavBlenderTransform, "Blender Transform Keys"s, "G / R / S start a Blender style modal transform driven by the mouse instead of showing the gizmo"s, true);
PropBool(Editor, SnapEnabled, "Snapping"s, "Snap gizmo and G / R / S transforms to the increments below (Ctrl inverts the snapping while transforming)"s, false);
PropInt(Editor, SnapTarget, "Snap Target"s, "0 = increment (grid), 1 = points (drag points and centers of other parts, G only)"s, 0, 1, 0);
PropFloat(Editor, SnapMove, "Snap Move Increment"s, "Move snapping increment, in VP units"s, 0.01f, 1000.f, 10.f);
PropFloat(Editor, SnapRotate, "Snap Rotate Increment"s, "Rotation snapping increment, in degrees"s, 0.1f, 180.f, 15.f);
PropFloat(Editor, SnapScale, "Snap Scale Increment"s, "Scale snapping increment (scale factor)"s, 0.001f, 10.f, 0.1f);
PropBool(Editor, SnapAffectMove, "Snap Moves"s, "Snapping applies to moves"s, true);
PropBool(Editor, SnapAffectRotate, "Snap Rotations"s, "Snapping applies to rotations"s, true);
PropBool(Editor, SnapAffectScale, "Snap Scales"s, "Snapping applies to scales"s, true);
PropIntUnbounded(Editor, ImageMngPosX, "ImageMngPosX"s, "Image Manager window X position"s, 0);
PropIntUnbounded(Editor, ImageMngPosY, "ImageMngPosY"s, "Image Manager window Y position"s, 0);
PropIntUnbounded(Editor, ImageMngWidth, "ImageMngWidth"s, "Image Manager window width"s, 1000);
PropIntUnbounded(Editor, ImageMngHeight, "ImageMngHeight"s, "Image Manager window height"s, 800);
PropIntUnbounded(Editor, CodeViewPosX, "CodeViewPosX"s, "Script window X position"s, 0);
PropIntUnbounded(Editor, CodeViewPosY, "CodeViewPosY"s, "Script window Y position"s, 0);
PropIntUnbounded(Editor, CodeViewPosWidth, "CodeViewPosWidth"s, "Script window width"s, 640);
PropIntUnbounded(Editor, CodeViewPosHeight, "CodeViewPosHeight"s, "Script window height"s, 490);
PropIntDyn(Editor, DebuggerPosX, "DebuggerPosX"s, "Debugger window X position"s, INT_MIN, INT_MAX, 0);
PropIntDyn(Editor, DebuggerPosY, "DebuggerPosY"s, "Debugger window Y position"s, INT_MIN, INT_MAX, 0);
PropIntUnbounded(Editor, DebuggerWidth, "DebuggerWidth"s, "Debugger window width"s, 1000);
PropIntUnbounded(Editor, DebuggerHeight, "DebuggerHeight"s, "Debugger window height"s, 800);
PropIntUnbounded(Editor, MaterialMngPosX, "MaterialMngPosX"s, "Material Manager window X position"s, 0);
PropIntUnbounded(Editor, MaterialMngPosY, "MaterialMngPosY"s, "Material Manager window Y position"s, 0);
PropIntUnbounded(Editor, MaterialMngWidth, "MaterialMngWidth"s, "Material Manager window width"s, 1000);
PropIntUnbounded(Editor, MaterialMngHeight, "MaterialMngHeight"s, "Material Manager window height"s, 800);
PropIntUnbounded(Editor, RenderProbePosX, "RenderProbePosX"s, "Render Probe Manager window X position"s, 0);
PropIntUnbounded(Editor, RenderProbePosY, "RenderProbePosY"s, "Render Probe Manager window Y position"s, 0);
PropIntUnbounded(Editor, RenderProbeWidth, "RenderProbeWidth"s, "Render Probe Manager window width"s, 1000);
PropIntUnbounded(Editor, RenderProbeHeight, "RenderProbeHeight"s, "Render Probe Manager window height"s, 800);
PropIntUnbounded(Editor, SearchSelectPosX, "SearchSelectPosX"s, "Search/Select window X position"s, 0);
PropIntUnbounded(Editor, SearchSelectPosY, "SearchSelectPosY"s, "Search/Select window Y position"s, 0);
PropIntUnbounded(Editor, SearchSelectWidth, "SearchSelectWidth"s, "Search/Select window width"s, 640);
PropIntUnbounded(Editor, SearchSelectHeight, "SearchSelectHeight"s, "Search/Select window height"s, 400);
PropIntUnbounded(Editor, SoundMngPosX, "SoundMngPosX"s, "Sound Manager window X position"s, 0);
PropIntUnbounded(Editor, SoundMngPosY, "SoundMngPosY"s, "Sound Manager window Y position"s, 0);
PropIntUnbounded(Editor, SoundMngWidth, "SoundMngWidth"s, "Sound Manager window width"s, 1000);
PropIntUnbounded(Editor, SoundMngHeight, "SoundMngHeight"s, "Sound Manager window height"s, 800);
PropIntUnbounded(Editor, WhereUsedPosX, "WhereUsedPosX"s, "Where-used window X position"s, 0);
PropIntUnbounded(Editor, WhereUsedPosY, "WhereUsedPosY"s, "Where-used window Y position"s, 0);
PropIntUnbounded(Editor, WhereUsedWidth, "WhereUsedWidth"s, "Where-used window width"s, 1000);
PropIntUnbounded(Editor, WhereUsedHeight, "WhereUsedHeight"s, "Where-used window height"s, 800);
PropIntUnbounded(Editor, CollectionMngPosX, "CollectionMngPosX"s, "Collection Manager window X position"s, 0);
PropIntUnbounded(Editor, CollectionMngPosY, "CollectionMngPosY"s, "Collection Manager window Y position"s, 0);
PropBool(Editor, ShowDragPoints, "ShowDragPoints"s, "Show Drag points in viewport/editor"s, false);
PropBool(Editor, DrawLightCenters, "DrawLightCenters"s, "Show Light centers in viewport/editor"s, false);
PropBool(Editor, AutoSaveOn, "AutoSaveOn"s, "Enable Autosave for table(s)"s, true);
PropIntUnbounded(Editor, AutoSaveTime, "AutoSave Time"s, "Autosave interval in minutes"s, 10);
PropIntUnbounded(Editor, GridSize, "GridSize"s, "Grid size in viewport/editor"s, 50);
PropBool(Editor, GroupElementsInCollection, "GroupElementsInCollection"s, "Group Elements in a collection in viewport/editor"s, true);
PropInt(Editor, DefaultMaterialColor, "DefaultMaterialColor"s, "Default material color in viewport/editor"s, 0x000000, 0xFFFFFF, 0xB469FF);
PropInt(Editor, ElementSelectColor, "ElementSelectColor"s, "Element selection color in viewport/editor"s, 0x000000, 0xFFFFFF, 0x00FF0000);
PropInt(Editor, ElementSelectLockedColor, "ElementSelectLockedColor"s, "Locked Element selection color in viewport/editor"s, 0x000000, 0xFFFFFF, 0x00A7726D);
PropInt(Editor, BackGroundColor, "BackGroundColor"s, "Background color in viewport/editor"s, 0x000000, 0xFFFFFF, 0x008D8D8D);
PropInt(Editor, FillColor, "FillColor"s, "Fill color in viewport/editor"s, 0x000000, 0xFFFFFF, 0x00B1CFB3);
PropEnum(Editor, Units, "Units"s, "Unit used in viewport/editor"s, int, 0, "Inches"s, "Millimeters"s, "VP Units"s);
PropBool(Editor, AlwaysViewScript, "AlwaysViewScript"s, "Always view Script window"s, false);
PropString(Editor, PartLibraryFolders, "PartLibraryFolders"s, "List of part library folders (';' separated, relative to the application folder if not absolute)"s, ""s);
PropString(Editor, ExternalScriptEditor, "ExternalScriptEditor"s, "Command used to edit the table script in an external editor ('{file}' is replaced by the script file path, appended when absent)"s, ""s);
PropInt(Editor, ScriptEditorFontSize, "Script Editor Font Size"s, "Font size of the script code editor"s, 8, 32, 13);
PropInt(Editor, ScriptEditorTabSize, "Script Editor Tab Size"s, "Tabulation width of the script code editor"s, 1, 16, 4);
PropBool(Editor, ScriptEditorAutoIndent, "Script Editor Auto Indent"s, "Keep the indentation level when creating new lines in the script code editor"s, true);
PropBool(Editor, ScriptEditorWordWrap, "Script Editor Word Wrap"s, "Wrap long lines instead of horizontal scrolling in the script code editor"s, false);
PropBool(Editor, ScriptEditorShowMinimap, "Script Editor Minimap"s, "Show the document minimap in the script code editor"s, false);
PropBool(Editor, ScriptEditorShowWhitespace, "Script Editor Whitespace"s, "Show whitespace and tabulation glyphs in the script code editor"s, false);
PropFloatUnbounded(Editor, ThrowBallMass, "ThrowBallMass"s, "Mass of thrown ball in 'throw ball' debugging mode"s, 1.f);
PropIntUnbounded(Editor, ThrowBallSize, "ThrowBallSize"s, "Diameter of the thrown ball in 'throw ball' debugging mode (VP units)"s, 50);
PropBool(Editor, RenderSolid, "RenderSolid"s, "Render solid in viewport/editor"s, true);

// Live Editor (ImGui based live table editor)
PropString(LiveEditor, Layout1, "Layout1"s, "Editor area layout for layout slot 1 (JSON)"s, ""s);
PropString(LiveEditor, Layout2, "Layout2"s, "Editor area layout for layout slot 2 (JSON)"s, ""s);
PropString(LiveEditor, Layout3, "Layout3"s, "Editor area layout for layout slot 3 (JSON)"s, ""s);
PropString(LiveEditor, Layout4, "Layout4"s, "Editor area layout for layout slot 4 (JSON)"s, ""s);
PropString(LiveEditor, Layout5, "Layout5"s, "Editor area layout for layout slot 5 (JSON)"s, ""s);
PropInt(LiveEditor, LayoutActive, "LayoutActive"s, "Active editor area layout slot (1-based)"s, 1, 5, 1);
PropEnum(LiveEditor, Units, "Units"s, "Unit used to display lengths in the live editor"s, int, 0, "VP Units"s, "Metric"s, "Imperial"s);

// Code View settings
PropInt(CVEdit, BackGroundColor, "BackGroundColor"s, ""s, 0x000000, 0xFFFFFF, RGB(255, 255, 255));
PropInt(CVEdit, BackGroundSelectionColor, "BackGroundSelectionColor"s, ""s, 0x000000, 0xFFFFFF, RGB(192, 192, 192));
PropBool(CVEdit, DisplayAutoComplete, "DisplayAutoComplete"s, ""s, true);
PropIntUnbounded(CVEdit, DisplayAutoCompleteAfter, "DisplayAutoCompleteAfter"s, ""s, 1);
PropBool(CVEdit, DwellDisplay, "DwellDisplay"s, ""s, true);
PropBool(CVEdit, DwellHelp, "DwellHelp"s, ""s, true);
PropIntUnbounded(CVEdit, DwellDisplayTime, "DwellDisplayTime"s, ""s, 700);

PropBool(CVEdit, EverythingElse, "EverythingElse"s, ""s, true);
PropInt(CVEdit, EverythingElse_color, "EverythingElse_color"s, ""s, 0x000000, 0xFFFFFF, RGB(0, 0, 0));
PropIntUnbounded(CVEdit, EverythingElse_FontPointSize, "EverythingElse_FontPointSize"s, ""s, 10);
PropString(CVEdit, EverythingElse_Font, "EverythingElse_Font"s, ""s, "Consolas"s);
PropInt(CVEdit, EverythingElse_FontWeight, "EverythingElse_FontWeight"s, ""s, 0, 1000, 400);
PropBool(CVEdit, EverythingElse_FontItalic, "EverythingElse_FontItalic"s, ""s, false);
PropBool(CVEdit, EverythingElse_FontUnderline, "EverythingElse_FontUnderline"s, ""s, false);
PropBool(CVEdit, EverythingElse_FontStrike, "EverythingElse_FontStrike"s, ""s, false);

PropBool(CVEdit, Default, "Default"s, ""s, true);
PropInt(CVEdit, Default_color, "Default_color"s, ""s, 0x000000, 0xFFFFFF, RGB(0, 0, 0));
PropIntUnbounded(CVEdit, Default_FontPointSize, "Default_FontPointSize"s, ""s, 10);
PropString(CVEdit, Default_Font, "Default_Font"s, ""s, "Consolas"s);
PropInt(CVEdit, Default_FontWeight, "Default_FontWeight"s, ""s, 0, 1000, 400);
PropBool(CVEdit, Default_FontItalic, "Default_FontItalic"s, ""s, false);
PropBool(CVEdit, Default_FontUnderline, "Default_FontUnderline"s, ""s, false);
PropBool(CVEdit, Default_FontStrike, "Default_FontStrike"s, ""s, false);

PropBool(CVEdit, ShowVBS, "ShowVBS"s, ""s, true);
PropInt(CVEdit, ShowVBS_color, "ShowVBS_color"s, ""s, 0x000000, 0xFFFFFF, RGB(0, 0, 160));
PropIntUnbounded(CVEdit, ShowVBS_FontPointSize, "ShowVBS_FontPointSize"s, ""s, 10);
PropString(CVEdit, ShowVBS_Font, "ShowVBS_Font"s, ""s, "Consolas"s);
PropInt(CVEdit, ShowVBS_FontWeight, "ShowVBS_FontWeight"s, ""s, 0, 1000, 400);
PropBool(CVEdit, ShowVBS_FontItalic, "ShowVBS_FontItalic"s, ""s, false);
PropBool(CVEdit, ShowVBS_FontUnderline, "ShowVBS_FontUnderline"s, ""s, false);
PropBool(CVEdit, ShowVBS_FontStrike, "ShowVBS_FontStrike"s, ""s, false);

PropBool(CVEdit, ShowComponents, "ShowComponents"s, ""s, true);
PropInt(CVEdit, ShowComponents_color, "ShowComponents_color"s, ""s, 0x000000, 0xFFFFFF, RGB(120, 120, 0));
PropIntUnbounded(CVEdit, ShowComponents_FontPointSize, "ShowComponents_FontPointSize"s, ""s, 10);
PropString(CVEdit, ShowComponents_Font, "ShowComponents_Font"s, ""s, "Consolas"s);
PropInt(CVEdit, ShowComponents_FontWeight, "ShowComponents_FontWeight"s, ""s, 0, 1000, 400);
PropBool(CVEdit, ShowComponents_FontItalic, "ShowComponents_FontItalic"s, ""s, false);
PropBool(CVEdit, ShowComponents_FontUnderline, "ShowComponents_FontUnderline"s, ""s, false);
PropBool(CVEdit, ShowComponents_FontStrike, "ShowComponents_FontStrike"s, ""s, false);

PropBool(CVEdit, ShowSubs, "ShowSubs"s, ""s, true);
PropInt(CVEdit, ShowSubs_color, "ShowSubs_color"s, ""s, 0x000000, 0xFFFFFF, RGB(120, 0, 120));
PropIntUnbounded(CVEdit, ShowSubs_FontPointSize, "ShowSubs_FontPointSize"s, ""s, 10);
PropString(CVEdit, ShowSubs_Font, "ShowSubs_Font"s, ""s, "Consolas"s);
PropInt(CVEdit, ShowSubs_FontWeight, "ShowSubs_FontWeight"s, ""s, 0, 1000, 400);
PropBool(CVEdit, ShowSubs_FontItalic, "ShowSubs_FontItalic"s, ""s, false);
PropBool(CVEdit, ShowSubs_FontUnderline, "ShowSubs_FontUnderline"s, ""s, false);
PropBool(CVEdit, ShowSubs_FontStrike, "ShowSubs_FontStrike"s, ""s, false);

PropBool(CVEdit, ShowRemarks, "ShowRemarks"s, ""s, true);
PropInt(CVEdit, ShowRemarks_color, "ShowRemarks_color"s, ""s, 0x000000, 0xFFFFFF, RGB(0, 120, 0));
PropIntUnbounded(CVEdit, ShowRemarks_FontPointSize, "ShowRemarks_FontPointSize"s, ""s, 10);
PropString(CVEdit, ShowRemarks_Font, "ShowRemarks_Font"s, ""s, "Consolas"s);
PropInt(CVEdit, ShowRemarks_FontWeight, "ShowRemarks_FontWeight"s, ""s, 0, 1000, 400);
PropBool(CVEdit, ShowRemarks_FontItalic, "ShowRemarks_FontItalic"s, ""s, false);
PropBool(CVEdit, ShowRemarks_FontUnderline, "ShowRemarks_FontUnderline"s, ""s, false);
PropBool(CVEdit, ShowRemarks_FontStrike, "ShowRemarks_FontStrike"s, ""s, false);

PropBool(CVEdit, ShowLiterals, "ShowLiterals"s, ""s, true);
PropInt(CVEdit, ShowLiterals_color, "ShowLiterals_color"s, ""s, 0x000000, 0xFFFFFF, RGB(0, 120, 160));
PropIntUnbounded(CVEdit, ShowLiterals_FontPointSize, "ShowLiterals_FontPointSize"s, ""s, 10);
PropString(CVEdit, ShowLiterals_Font, "ShowLiterals_Font"s, ""s, "Consolas"s);
PropInt(CVEdit, ShowLiterals_FontWeight, "ShowLiterals_FontWeight"s, ""s, 0, 1000, 400);
PropBool(CVEdit, ShowLiterals_FontItalic, "ShowLiterals_FontItalic"s, ""s, false);
PropBool(CVEdit, ShowLiterals_FontUnderline, "ShowLiterals_FontUnderline"s, ""s, false);
PropBool(CVEdit, ShowLiterals_FontStrike, "ShowLiterals_FontStrike"s, ""s, false);

PropBool(CVEdit, ShowVPcore, "ShowVPcore"s, ""s, true);
PropInt(CVEdit, ShowVPcore_color, "ShowVPcore_color"s, ""s, 0x000000, 0xFFFFFF, RGB(200, 50, 60));
PropIntUnbounded(CVEdit, ShowVPcore_FontPointSize, "ShowVPcore_FontPointSize"s, ""s, 10);
PropString(CVEdit, ShowVPcore_Font, "ShowVPcore_Font"s, ""s, "Consolas"s);
PropInt(CVEdit, ShowVPcore_FontWeight, "ShowVPcore_FontWeight"s, ""s, 0, 1000, 400);
PropBool(CVEdit, ShowVPcore_FontItalic, "ShowVPcore_FontItalic"s, ""s, false);
PropBool(CVEdit, ShowVPcore_FontUnderline, "ShowVPcore_FontUnderline"s, ""s, false);
PropBool(CVEdit, ShowVPcore_FontStrike, "ShowVPcore_FontStrike"s, ""s, false);
