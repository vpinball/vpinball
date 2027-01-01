// license:GPLv3+

#include "core/stdafx.h"
#include "Window.h"

#include "core/VPApp.h"
#include "parts/Collection.h"
#include "renderer/Renderer.h"

#include <SDL3/SDL_video.h>
#include <array>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#ifdef _MSC_VER
#include <dxgi1_2.h>
#pragma comment(lib, "dxgi.lib")
#endif

#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_OSX && !defined(__LIBVPINBALL__)
#define VPX_MACOS_EDR
// Objective-C runtime, called from C++ like in XRMetalBackend.h
extern "C" void objc_msgSend(void);
extern "C" void* sel_registerName(const char* str);

// Current EDR headroom of the screen showing the window ([[nsWindow screen] maximumExtendedDynamicRangeColorComponentValue]), 0 if not
// available. AppKit: main thread only. objc_msgSend also returns double values on arm64 and x86_64 (objc_msgSend_fpret is i386 only).
static float GetCurrentEDRHeadroom(SDL_Window* const wnd)
{
   void* const nsWindow = SDL_GetPointerProperty(SDL_GetWindowProperties(wnd), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
   if (nsWindow == nullptr)
      return 0.f;
   void* const screen = reinterpret_cast<void* (*)(void*, void*)>(objc_msgSend)(nsWindow, sel_registerName("screen"));
   if (screen == nullptr)
      return 0.f;
   return static_cast<float>(reinterpret_cast<double (*)(void*, void*)>(objc_msgSend)(screen, sel_registerName("maximumExtendedDynamicRangeColorComponentValue")));
}
#endif
#endif

#ifdef __LIBVPINBALL__
#include "lib/src/VPinballLib.h"
#endif

namespace VPX
{

static int GetPixelFormatDepth(SDL_PixelFormat format)
{
   switch (format)
   {
   case SDL_PIXELFORMAT_RGB24:
   case SDL_PIXELFORMAT_BGR24:
   case SDL_PIXELFORMAT_XRGB8888:
   case SDL_PIXELFORMAT_RGBX8888:
   case SDL_PIXELFORMAT_XBGR8888:
   case SDL_PIXELFORMAT_BGRX8888:
   case SDL_PIXELFORMAT_ARGB8888:
   case SDL_PIXELFORMAT_RGBA8888:
   case SDL_PIXELFORMAT_ABGR8888:
   case SDL_PIXELFORMAT_BGRA8888: return 32;
   case SDL_PIXELFORMAT_RGB565:
   case SDL_PIXELFORMAT_BGR565:
   case SDL_PIXELFORMAT_ABGR1555:
   case SDL_PIXELFORMAT_BGRA5551:
   case SDL_PIXELFORMAT_ARGB1555:
   case SDL_PIXELFORMAT_RGBA5551: return 16;
   case SDL_PIXELFORMAT_ARGB2101010: return 30;
   default: return 0;
   }
}

#ifdef _WIN32
// Disables the visual feedback Windows draws for touch and pen contacts, saving a frame of latency on touch displays (lost with the
// move to SDL windows, which only disable palm rejection and system gestures). Loaded dynamically (Windows 8+), winuser.h FEEDBACK_TYPE values
static void DisableTouchFeedback(HWND hwnd)
{
   using SetWindowFeedbackSettingFn = BOOL(WINAPI*)(HWND, int, DWORD, UINT32, const VOID*);
   static const auto setFeedback = reinterpret_cast<SetWindowFeedbackSettingFn>(GetProcAddress(GetModuleHandle(TEXT("user32.dll")), "SetWindowFeedbackSetting"));
   if (setFeedback == nullptr || hwnd == nullptr)
      return;
   constexpr BOOL enabled = FALSE;
   // FEEDBACK_TOUCH_CONTACTVISUALIZATION (1) to FEEDBACK_GESTURE_PRESSANDTAP (11): touch, pen and gesture feedbacks
   for (int feedback = 1; feedback <= 11; feedback++)
      setFeedback(hwnd, feedback, 0, sizeof(enabled), &enabled);
}
#endif


namespace
{
   std::array<std::unique_ptr<Window>, VPXWINDOW_Topper + 1> s_sharedWindows;
   bool s_sharedWindowsRetainVideo = false;

   SDL_HitTestResult SDLCALL DraggableHitTest(SDL_Window*, const SDL_Point*, void*) { return SDL_HITTEST_DRAGGABLE; }

   // Platform window-manager behavior which depends on the windowed/fullscreen mode.
   void UpdateWindowManagerBehavior(SDL_Window* const wnd, const VPXWindowId windowId, const Window::WindowMode windowMode)
   {
      if (wnd == nullptr)
         return;
      // On Wayland applications may not position windows themselves, so the drag support of
      // the display settings UI (see Player::ProcessOSMessages) cannot work; declaring the
      // undecorated floating ancillary windows draggable lets the window manager move them
      // when dragged anywhere instead. Other platforms keep the settings UI drag (a full
      // surface hit test would swallow the mouse events it relies on, and make the windows
      // movable outside of the settings UI, e.g. by stray touches on a cabinet).
      if (windowId != VPXWindowId::VPXWINDOW_Playfield && SDL_GetCurrentVideoDriver() == "wayland"sv)
         SDL_SetWindowHitTest(wnd, windowMode == Window::WindowMode::Windowed ? DraggableHitTest : nullptr, nullptr);
      // Ancillary windowed outputs must not take focus on platforms without another focus management
      // solution (see the creation flags). Unlike the creation flag, this can follow mode switches.
      if (windowId != VPXWindowId::VPXWINDOW_Playfield && SDL_GetCurrentVideoDriver() != "x11"sv && SDL_GetCurrentVideoDriver() != "windows"sv)
         SDL_SetWindowFocusable(wnd, windowMode != Window::WindowMode::Windowed);
   }
}

struct Window::Layout
{
   DisplayConfig display;
   WindowMode windowMode = Windowed;
   SDL_DisplayMode fullscreenMode {};
   bool hasFullscreenMode = false;
   int x = 0;
   int y = 0;
   int width = 0;
   int height = 0;
   int screenWidth = 0;
   int screenHeight = 0;
   float refreshRate = 0.f;
   int bitDepth = 0;
};

Window* Window::GetOrCreate(
   const string& title, const Settings& settings, VPXWindowId windowId, bool allowOversized, int overridePixelWidth, int overridePixelHeight, bool forceWindowed, bool reapplyLayout)
{
   const size_t index = static_cast<size_t>(windowId);
   assert(index < s_sharedWindows.size());
   std::unique_ptr<Window>& slot = s_sharedWindows[index];
   if (slot == nullptr)
   {
      // The player balances its own SDL video initialization. Keep one additional reference while shared
      // windows exist so their SDL display identifiers and native objects survive player session switches.
      if (!s_sharedWindowsRetainVideo)
      {
         if (SDL_InitSubSystem(SDL_INIT_VIDEO))
            s_sharedWindowsRetainVideo = true;
         else
            PLOGE << "Failed to retain SDL video subsystem for shared windows: " << SDL_GetError();
      }
      slot = std::make_unique<Window>(title, settings, windowId, allowOversized, overridePixelWidth, overridePixelHeight, forceWindowed);
   }
   else
   {
      slot->SetTitle(title);
      slot->Configure(settings, allowOversized, overridePixelWidth, overridePixelHeight, forceWindowed, reapplyLayout);
   }
   return slot.get();
}

Window* Window::GetShared(VPXWindowId windowId)
{
   const size_t index = static_cast<size_t>(windowId);
   return index < s_sharedWindows.size() ? s_sharedWindows[index].get() : nullptr;
}

void Window::ShutdownSharedWindows()
{
   for (std::unique_ptr<Window>& window : s_sharedWindows)
      window.reset();
   if (s_sharedWindowsRetainVideo)
   {
      SDL_QuitSubSystem(SDL_INIT_VIDEO);
      s_sharedWindowsRetainVideo = false;
   }
}

Window::Configuration Window::ReadConfiguration(const Settings& settings, VPXWindowId windowId, bool allowOversized, int overridePixelWidth, int overridePixelHeight, bool forceWindowed)
{
   Configuration configuration;
   configuration.display = settings.GetWindow_Display((int)windowId);
   configuration.fullScreen = settings.GetWindow_FullScreen(windowId);
   configuration.width = settings.GetWindow_Width(windowId);
   configuration.height = settings.GetWindow_Height(windowId);
   configuration.fsWidth = settings.GetWindow_FSWidth(windowId);
   configuration.fsHeight = settings.GetWindow_FSHeight(windowId);
   configuration.fsRefreshRate = settings.GetWindow_FSRefreshRate(windowId);
   configuration.fsColorDepth = settings.GetWindow_FSColorDepth(windowId);
   configuration.wndX = settings.GetWindow_WndX(windowId);
   configuration.wndY = settings.GetWindow_WndY(windowId);
   configuration.allowOversized = allowOversized;
   configuration.overridePixelWidth = overridePixelWidth;
   configuration.overridePixelHeight = overridePixelHeight;
   configuration.forceWindowed = forceWindowed;
   return configuration;
}

Window::Layout Window::ResolveLayout(Configuration& configuration, const Settings& settings, VPXWindowId windowId)
{
   Layout layout;
#ifdef __EMSCRIPTEN__
   layout.windowMode = WindowMode::Windowed;
#else
   layout.windowMode = g_isMobile ? WindowMode::BorderlessFullscreen : configuration.forceWindowed ? WindowMode::Windowed : static_cast<WindowMode>(configuration.fullScreen);
#endif

   // Both fullscreen and windowed modes are anchored to a user selected display
   const string& configuredDisplay = configuration.display;
   layout.display = GetDisplayConfig(configuredDisplay);
   if (configuredDisplay.empty())
   {
      PLOGI << "No display configured. Using display \"" << layout.display.displayId << "\".";
   }
   else if (layout.display.displayId != configuredDisplay)
   {
      PLOGW << "The selected display \"" << configuredDisplay << "\" is not available. Using display \"" << layout.display.displayId << "\" instead.";
   }
   layout.x = layout.display.left;
   layout.y = layout.display.top;
   configuration.resolvedDisplay = layout.display.displayId;
   configuration.resolvedDisplayLeft = layout.display.left;
   configuration.resolvedDisplayTop = layout.display.top;
   configuration.resolvedDisplayWidth = layout.display.videomode.width;
   configuration.resolvedDisplayHeight = layout.display.videomode.height;
   configuration.resolvedDisplayPixelDensity = layout.display.videomode.pixelDensity;
   configuration.resolvedDisplayRefreshRate = layout.display.videomode.refreshrate;
   configuration.resolvedDisplayBitDepth = layout.display.videomode.depth;
   configuration.resolvedDisplayHDREnabled = SDL_GetBooleanProperty(SDL_GetDisplayProperties(layout.display.display), SDL_PROP_DISPLAY_HDR_ENABLED_BOOLEAN, false);

   // Search for the requested fullscreen exclusive display mode, eventually falling back to borderless fullscreen
   if (layout.windowMode == WindowMode::ExclusiveFullscreen)
   {
      int nDisplayModes;
      SDL_DisplayMode** displayModes = SDL_GetFullscreenDisplayModes(layout.display.display, &nDisplayModes);
      for (int modeIndex = 0; modeIndex < nDisplayModes; modeIndex++)
      {
         const SDL_DisplayMode* const sdlMode = displayModes[modeIndex];
         const VideoMode videomode = SDLtoVPXVideoMode(sdlMode);
         if ((videomode.GetPixelWidth() == configuration.fsWidth) && (videomode.GetPixelHeight() == configuration.fsHeight) //
            && ((configuration.fsRefreshRate == 0.f) || (videomode.refreshrate == configuration.fsRefreshRate)) //
            && ((configuration.fsColorDepth == 0) || (videomode.depth == configuration.fsColorDepth)))
         {
            // SDL_GetFullscreenDisplayModes returns pointers into the memory block freed below, and
            // SDL_SetWindowFullscreenMode copies the mode: keep our own copy for initial and later use.
            layout.fullscreenMode = *sdlMode;
            layout.hasFullscreenMode = true;
            layout.screenWidth = videomode.GetPixelWidth();
            layout.screenHeight = videomode.GetPixelHeight();
            layout.refreshRate = videomode.refreshrate;
            layout.bitDepth = videomode.depth;
            layout.width = videomode.width;
            layout.height = videomode.height;
            break;
         }
      }
      if (!layout.hasFullscreenMode)
      {
         PLOGE << std::format("Requested fullscreen mode {}x{} at {}Hz, Bit depth: {} is not available. Switching to windowed mode.", configuration.fsWidth, configuration.fsHeight,
            configuration.fsRefreshRate, configuration.fsColorDepth);
         layout.windowMode = WindowMode::BorderlessFullscreen;
      }
      SDL_free(displayModes);
   }

   // Setup windowed and borderless fullscreen modes
   if (layout.windowMode != WindowMode::ExclusiveFullscreen)
   {
      layout.screenWidth = layout.display.videomode.GetPixelWidth();
      layout.screenHeight = layout.display.videomode.GetPixelHeight();
      layout.refreshRate = layout.display.videomode.refreshrate;
      layout.bitDepth = layout.display.videomode.depth;
      if (layout.windowMode == WindowMode::BorderlessFullscreen)
      {
         layout.width = layout.display.videomode.width;
         layout.height = layout.display.videomode.height;
      }
      else
      {
         const int requestedWidth = configuration.overridePixelWidth > 0 ? configuration.overridePixelWidth : configuration.width;
         const int requestedHeight = configuration.overridePixelHeight > 0 ? configuration.overridePixelHeight : configuration.height;
         layout.width = static_cast<int>(roundf(static_cast<float>(requestedWidth) / layout.display.videomode.pixelDensity));
         layout.height = static_cast<int>(roundf(static_cast<float>(requestedHeight) / layout.display.videomode.pixelDensity));
      }

      // Constrain window to screen, except for offscreen capture surfaces
      if (!configuration.allowOversized)
      {
         if (layout.width > layout.display.videomode.width)
         {
            layout.height = (layout.height * layout.display.videomode.width) / layout.width;
            layout.width = layout.display.videomode.width;
         }
         if (layout.height > layout.display.videomode.height)
         {
            layout.width = (layout.width * layout.display.videomode.height) / layout.height;
            layout.height = layout.display.videomode.height;
         }
      }
      layout.x += (layout.display.videomode.width - layout.width) / 2;
      layout.y += (layout.display.videomode.height - layout.height) / 2;

      // Restore saved position of non fullscreen windows (saved as a relative position inside the selected display)
      if ((layout.height != layout.display.videomode.height) || (layout.width != layout.display.videomode.width))
      {
         Settings::GetRegistry().Register(
            Settings::GetWindow_WndX_Property(windowId)->WithDefault(static_cast<int>(roundf(static_cast<float>((layout.x - layout.display.left) * layout.display.videomode.pixelDensity)))));
         Settings::GetRegistry().Register(
            Settings::GetWindow_WndY_Property(windowId)->WithDefault(static_cast<int>(roundf(static_cast<float>((layout.y - layout.display.top) * layout.display.videomode.pixelDensity)))));
         configuration.wndX = settings.GetWindow_WndX(windowId);
         configuration.wndY = settings.GetWindow_WndY(windowId);
         const int xn = static_cast<int>(roundf(static_cast<float>(configuration.wndX) / layout.display.videomode.pixelDensity));
         const int yn = static_cast<int>(roundf(static_cast<float>(configuration.wndY) / layout.display.videomode.pixelDensity));
         if (0 <= xn && xn + layout.width <= layout.display.videomode.width)
            layout.x = layout.display.left + xn;
         if (0 <= yn && yn + layout.height <= layout.display.videomode.height)
            layout.y = layout.display.top + yn;
      }
   }

   if (layout.refreshRate <= 0)
   {
      PLOGE << "Failed to get display refresh rate. VPX will use a 60Hz default which may be wrong and cause bad video synchronization.";
      layout.refreshRate = 60;
   }

   assert(configuration.allowOversized || layout.display.left <= layout.x);
   assert(configuration.allowOversized || layout.display.top <= layout.y);
   assert(layout.hasFullscreenMode || configuration.allowOversized || (layout.width > 0 && layout.width <= layout.display.videomode.width));
   assert(layout.hasFullscreenMode || configuration.allowOversized || (layout.height > 0 && layout.height <= layout.display.videomode.height));
   assert(layout.hasFullscreenMode || configuration.allowOversized || (layout.x + layout.width) <= (layout.display.left + layout.display.videomode.width));
   assert(layout.hasFullscreenMode || configuration.allowOversized || (layout.y + layout.height) <= (layout.display.top + layout.display.videomode.height));
   return layout;
}

void Window::UpdateWindowMetrics()
{
   SDL_GetWindowSize(m_nwnd, &m_width, &m_height);
   SDL_GetWindowSizeInPixels(m_nwnd, &m_pixelWidth, &m_pixelHeight);
   UpdateDisplayScanoutRotation();
   m_pixelDensity = SDL_GetWindowPixelDensity(m_nwnd);
   if (m_pixelDensity == 0.f)
   {
      PLOGE << "Failed to get pixel density, defaulting to 1";
      m_pixelDensity = 1.f;
   }
}

void Window::UpdateDisplayColorState()
{
   // Needs to happen after the fullscreen switch: SDL derives all three values from the display the window is on,
   // and a window that has not been placed yet may report HDR as disabled. The SDR white point and HDR headroom are then kept up to date (see UpdateHDRProperties).
   SDL_PropertiesID props = SDL_GetWindowProperties(m_nwnd);
   m_wcgDisplay = SDL_GetBooleanProperty(props, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false);
   m_sdrWhitePoint = SDL_GetFloatProperty(props, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 1.0f);
   m_hdrHeadRoom = SDL_GetFloatProperty(props, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 1.0f);
   // Wayland: SDL takes the HDR state of a window from the compositor's preferred image description for its surface, which sway and KWin
   // only report as HDR once the window is shown, so after the swapchain format and colorspace were selected. The HDR state of the display
   // is known since SDL init, so use it instead. SDL does not expose the display headroom: until the window values arrive
   // (SDL_EVENT_WINDOW_HDR_STATE_CHANGED, see UpdateHDRProperties), use the ones SDL then reports (PQ reference levels: 203 nits white, 10000 nits peak).
   // Note: SDL does not update this display state if the HDR mode is switched after SDL init.
   // TODO SDL (3.4.22) derives the Wayland headroom from the nominal range of the transfer function (PQ: 10000 / 203 = 49.26), ignoring the
   //      display peak sent by the compositor (target_luminance of wp_image_description_info_v1): the tonemapping then targets 10000 nits,
   //      leaving the highlight compression (or clipping) to the display. Needs a fix within SDL
   if (!m_wcgDisplay && SDL_GetCurrentVideoDriver() == "wayland"sv)
   {
      if (const SDL_DisplayID display = SDL_GetDisplayForWindow(m_nwnd);
         display != 0 && SDL_GetBooleanProperty(SDL_GetDisplayProperties(display), SDL_PROP_DISPLAY_HDR_ENABLED_BOOLEAN, false))
      {
         m_wcgDisplay = true;
         if (m_hdrHeadRoom <= 1.f)
         {
            m_sdrWhitePoint = (float)(203. / 80.);
            m_hdrHeadRoom = (float)(10000. / 203.);
         }
         PLOGI << "Window #" << static_cast<int>(m_windowId) << ": HDR state not yet reported for the window by the Wayland compositor, using the one of its display (HDR on)";
      }
   }
   m_reportedHDREnabled = m_wcgDisplay;
}

void Window::ApplyLayout(const Layout& layout)
{
   if (m_isVR || m_nwnd == nullptr)
      return;

   m_windowMode = layout.windowMode;
   m_refreshrate = layout.refreshRate;
   m_bitdepth = layout.bitDepth;
   m_screenwidth = layout.screenWidth;
   m_screenheight = layout.screenHeight;

   const bool applyGeometry = !(g_isMobile && g_isIOS);
   // Leave fullscreen before moving/resizing so the window manager applies the new display and geometry,
   // then re-enter it with the requested mode. SDL copies the fullscreen mode in SDL_SetWindowFullscreenMode.
   if (applyGeometry && (SDL_GetWindowFlags(m_nwnd) & SDL_WINDOW_FULLSCREEN) != 0)
      SDL_SetWindowFullscreen(m_nwnd, false);
   // Define the exclusive fullscreen mode if any, then switch to fullscreen after applying the windowed geometry
   SDL_SetWindowFullscreenMode(m_nwnd, layout.hasFullscreenMode ? &layout.fullscreenMode : nullptr);
   if (applyGeometry)
   {
      SDL_RestoreWindow(m_nwnd); // Clear minimized/maximized states: a new layout is a normally sized window
      SDL_SetWindowSize(m_nwnd, layout.width, layout.height);
      SDL_SetWindowPosition(m_nwnd, layout.x, layout.y);
   }
   if (m_windowMode != WindowMode::Windowed)
      SDL_SetWindowFullscreen(m_nwnd, true);
   if (m_windowMode != WindowMode::ExclusiveFullscreen)
      SDL_SyncWindow(m_nwnd); // Wait for mode switch before gathering the window pixel size

   UpdateWindowMetrics();
   UpdateDisplayColorState();
}

bool Window::IsLayoutCurrent(const Layout& layout) const
{
   if (m_isVR || m_nwnd == nullptr)
      return true;
   int x, y, width, height;
   SDL_GetWindowPosition(m_nwnd, &x, &y);
   SDL_GetWindowSize(m_nwnd, &width, &height);
   const SDL_WindowFlags flags = SDL_GetWindowFlags(m_nwnd);
   const bool isHidden = (flags & SDL_WINDOW_HIDDEN) != 0;
   const bool isFullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
   const bool isNormallySized = (flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED)) == 0;
   const bool positionMatches = !m_isPositioningSupported || (x == layout.x && y == layout.y);
   bool fullscreenModeMatches = true;
   if (layout.hasFullscreenMode)
   {
      const SDL_DisplayMode* const currentMode = SDL_GetWindowFullscreenMode(m_nwnd);
      fullscreenModeMatches = currentMode != nullptr && currentMode->displayID == layout.fullscreenMode.displayID && currentMode->format == layout.fullscreenMode.format
         && currentMode->w == layout.fullscreenMode.w && currentMode->h == layout.fullscreenMode.h && currentMode->pixel_density == layout.fullscreenMode.pixel_density
         && currentMode->refresh_rate == layout.fullscreenMode.refresh_rate;
   }
   // Hidden shared windows deliberately leave fullscreen to stay reconfigurable, and restore it when shown.
   if (!isHidden && isFullscreen != (layout.windowMode != WindowMode::Windowed))
      return false;
   return width == layout.width && height == layout.height && positionMatches && isNormallySized && fullscreenModeMatches;
}

bool Window::Configure(const Settings& settings, bool allowOversized, int overridePixelWidth, int overridePixelHeight, bool forceWindowed, bool reapplyLayout)
{
   if (m_isVR)
      return false;
   Configuration configuration = ReadConfiguration(settings, m_windowId, allowOversized, overridePixelWidth, overridePixelHeight, forceWindowed);
   const Layout layout = ResolveLayout(configuration, settings, m_windowId);
   // Without window positioning (Wayland), the compositor owns the placement: a mismatch with our layout is not an error to correct
   if (configuration == m_configuration && (!reapplyLayout || !m_isPositioningSupported || IsLayoutCurrent(layout)))
      return false;

   // Live geometry edits applied through the display settings are persisted back to the same settings.
   // When they are reloaded (table switch, new session), the window already is in the requested state:
   // adopt them as the new construction baseline without reapplying the layout or invalidating the swapchain.
   const auto withoutWindowGeometry = [](Configuration config)
   {
      config.width = config.height = config.wndX = config.wndY = 0;
      return config;
   };
   if (withoutWindowGeometry(configuration) == withoutWindowGeometry(m_configuration) && IsLayoutCurrent(layout))
   {
      m_configuration = configuration;
      return false;
   }

   // Without window positioning (Wayland), the compositor only places a window when it is shown: hide ancillary windows
   // so that they are placed again with their new layout (they are shown again when rendered to)
   if (!m_isPositioningSupported && m_windowId != VPXWindowId::VPXWINDOW_Playfield && IsVisible())
      Show(false);
   ApplyLayout(layout);
   UpdateWindowManagerBehavior(m_nwnd, m_windowId, m_windowMode);
   m_configuration = configuration;
   m_configurationRevision.fetch_add(1, std::memory_order_relaxed);
   PLOGI << std::format("Window #{} was reconfigured on display {} ({}x{}, mode {})", (int)m_windowId, layout.display.displayId.c_str(), m_pixelWidth, m_pixelHeight, (int)m_windowMode);
   return true;
}

Window::Window(const int width, const int height)
   : m_windowId(VPXWindowId::VPXWINDOW_Playfield)
   , m_isVR(true)
{
   m_width = width;
   m_height = height;
   m_pixelWidth = width;
   m_pixelHeight = height;
   m_screenwidth = width;
   m_screenheight = height;
   m_windowMode = WindowMode::BorderlessFullscreen;
   m_refreshrate = 90.f;
   m_bitdepth = 32;
   m_sdrWhitePoint = 1.f;
   m_hdrHeadRoom = 1.f;
   m_wcgDisplay = false;
   m_backBufferColorSpace = BackBufferColorSpace::SRGB;
   m_backBuffer = nullptr;
}


Window::Window(const string& title, const Settings& settings, VPXWindowId windowId, bool allowOversized, int overridePixelWidth, int overridePixelHeight, bool forceWindowed)
   : m_windowId(windowId)
   , m_isVR(false)
{
   m_title = title;
   m_configuration = ReadConfiguration(settings, m_windowId, allowOversized, overridePixelWidth, overridePixelHeight, forceWindowed);
   const Layout layout = ResolveLayout(m_configuration, settings, m_windowId);

   // Create the window
   if (g_isMobile && g_isIOS) // Window is already externally created
   {
      #ifdef __LIBVPINBALL__
         m_nwnd = VPinballLib::VPinballLib::Instance().GetWindow();
      #endif
   }
   else
   {
      uint32_t wnd_flags = SDL_WINDOW_BORDERLESS | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
      #ifdef __EMSCRIPTEN__
      if (m_windowId == VPXWindowId::VPXWINDOW_Playfield && layout.windowMode == WindowMode::Windowed)
            wnd_flags |= SDL_WINDOW_RESIZABLE;
      #endif

      #if defined(ENABLE_OPENGL)
         wnd_flags |= SDL_WINDOW_OPENGL; // Leads to read OpenGL context hint (swapchain backbuffer format, ...)
         // SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, true); // Leads SDL_CreateWindowFrom to add SDL_WINDOW_OPENGL flag
      #elif defined(ENABLE_BGFX)
         // BGFX does not need the SDL window to have the SDL_WINDOW_OPENGL / SDL_WINDOW_VULKAN / SDL_WINDOW_METAL flag (see BGFX SDL example)
         // Using these flags would lead SDL to create the swapchain while we want BGFX to do it for us
      #elif defined(ENABLE_DX9)
         // DX9 does not need any special flag either
      #endif

      // Sadly, we haven't found a way to deal with focus management, window movability, decoration removal and taskbar behavior uniformly across platforms.
      if (SDL_GetCurrentVideoDriver() == "x11"sv)
      {
         // On X11, we need ancillary windows to be non focusable but non focusable windows are only resizable if they are utility windows.
         // The window type cannot be changed after creation, so ancillary windows are always utility windows to support mode switching.
         if (m_windowId != VPXWindowId::VPXWINDOW_Playfield)
            wnd_flags |= SDL_WINDOW_UTILITY;
      }
      else if (SDL_GetCurrentVideoDriver() == "windows"sv)
      {
         // On Windows, non focusable windows are not proposed in the taskbar leading to situations where ancillary windows are behind the main window and cannot be raised.
         // As Windows allows direct focus management of owned windows, we just perform direct focus management and let ancillary windows be focusable on user request.
      }
      else
      {
         // For other platforms, the only way to get a clean focus management with fullscreen/windowed mode
         // is to make ancillary windows (backglass, score view, topper) output only. They must never grab input
         // focus, otherwise showing them (eventually lazily, when the script starts feeding them content) would
         // steal focus from the playfield and pause the table.
         if (m_windowId != VPXWindowId::VPXWINDOW_Playfield && layout.windowMode == Windowed)
            wnd_flags |= SDL_WINDOW_NOT_FOCUSABLE;
      }

      // Request forced raising (standard behavior except on Windows)
      SDL_SetHint(SDL_HINT_FORCE_RAISEWINDOW, "1");

      // Prevent full screen window from minimizing when re-arranging external windows
      SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");

      SDL_PropertiesID props = SDL_CreateProperties();
      SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title.c_str());
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, layout.x);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, layout.y);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, layout.width);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, layout.height);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, wnd_flags);
      if (g_isAndroid)
         SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_EXTERNAL_GRAPHICS_CONTEXT_BOOLEAN, true);
      m_nwnd = SDL_CreateWindowWithProperties(props);
      SDL_DestroyProperties(props);
   }

   #ifdef _WIN32
      if (m_nwnd != nullptr)
         DisableTouchFeedback(GetNativeHWND());
   #endif

      UpdateWindowManagerBehavior(m_nwnd, m_windowId, layout.windowMode);

      ApplyLayout(layout);

      if (auto icon = BaseTexture::CreateFromFile(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, "vpinball.webp")); icon)
      {
         SDL_Surface* pSurface = icon->ToSDLSurface();
         if (pSurface)
         {
            SDL_SetWindowIcon(m_nwnd, pSurface);
            SDL_DestroySurface(pSurface);
         }
   }
   else {
      PLOGE << "Failed to load window icon: " << SDL_GetError();
   }

   // Check if the platform allows positioning windows (as Wayland forbids it...)
   {
      int x, y;
      m_isPositioningSupported = true;
      m_isPositioningSupported &= SDL_GetWindowPosition(m_nwnd, &x, &y);
      m_isPositioningSupported &= SDL_SetWindowPosition(m_nwnd, x, y);
   }

   if (const SDL_DisplayMode* const displayMode = SDL_GetDesktopDisplayMode(layout.display.display); displayMode)
   {
      PLOGI << std::format("Window #{} ({}x{}) was created on display {} [{}x{} {}Hz {}]", (int)m_windowId, m_pixelWidth, m_pixelHeight, layout.display.displayId.c_str(),
         layout.display.videomode.GetPixelWidth(), layout.display.videomode.GetPixelHeight(), layout.display.videomode.refreshrate, SDL_GetPixelFormatName(displayMode->format));
   }
}

Window::~Window()
{
   if (!m_isVR && !(g_isMobile && g_isIOS))
      SDL_RunOnMainThread([](void* userdata) { SDL_DestroyWindow(static_cast<SDL_Window*>(userdata)); }, m_nwnd, true);
#ifdef __EMSCRIPTEN__
   if (m_windowId == VPXWindowId::VPXWINDOW_Playfield)
      MAIN_THREAD_EM_ASM({
         Module.canvas.style.removeProperty('width');
         Module.canvas.style.removeProperty('height');
      });
#endif
}

void Window::Show(const bool show)
{
   if (m_isVR)
      return;
   if (!show && g_isMobile && g_isIOS)
      return; // The iOS window is owned and shown by the host application
   if (show)
   {
      const SDL_WindowFlags flags = SDL_GetWindowFlags(m_nwnd);
      if (flags & SDL_WINDOW_MINIMIZED)
      {
#if defined(_WIN32)
         // Restore ancillary windows without activating them: they are output only and must
         // never steal the input focus from the playfield (which pauses the game)
         if (m_windowId != VPXWindowId::VPXWINDOW_Playfield)
            ::ShowWindow(GetNativeHWND(), SW_SHOWNOACTIVATE);
         else
#endif
            SDL_RestoreWindow(m_nwnd);
         return;
      }
      // Ancillary windows are lazily shown once content is rendered to them. They are output only,
      // so showing them must never activate them: an activating show steals the input focus from the
      // playfield, and the window manager can demote a window that was activated before the playfield's
      // own show & raise (see https://github.com/vpinball/vpinball/issues/4202)
      // Shared fullscreen windows leave fullscreen before being hidden so they can be reconfigured while
      // hidden: restore their configured mode when they are shown again.
      if (m_windowMode != WindowMode::Windowed && (flags & SDL_WINDOW_FULLSCREEN) == 0)
         SDL_SetWindowFullscreen(m_nwnd, true);
      const bool noActivate = (m_windowId != VPXWindowId::VPXWINDOW_Playfield) && !(flags & SDL_WINDOW_NOT_FOCUSABLE);
      if (noActivate)
         SDL_SetWindowFocusable(m_nwnd, false); // SDL shows non focusable windows without activating them
      SDL_ShowWindow(m_nwnd);
      if (noActivate)
         SDL_SetWindowFocusable(m_nwnd, true);
   }
   else
   {
      // SDL keeps the fullscreen bit as logical state while a fullscreen window is hidden. Leaving fullscreen
      // first keeps hidden shared windows normally positioned/sized, so they can be reconfigured without
      // re-entering fullscreen (and switching the display mode) before their next use.
      if ((SDL_GetWindowFlags(m_nwnd) & SDL_WINDOW_FULLSCREEN) != 0)
      {
         SDL_SetWindowFullscreen(m_nwnd, false);
         SDL_SyncWindow(m_nwnd);
      }
      SDL_HideWindow(m_nwnd);
   }
}

void Window::Minimize()
{
   if (m_isVR)
      return;
   SDL_MinimizeWindow(m_nwnd);
}

bool Window::IsVisible() const
{
   if (m_isVR)
      return true;
   return (SDL_GetWindowFlags(m_nwnd) & SDL_WINDOW_HIDDEN) == 0;
}

bool Window::IsMinimized() const
{
   if (m_isVR)
      return false;
   return (SDL_GetWindowFlags(m_nwnd) & SDL_WINDOW_MINIMIZED) != 0;
}

void Window::RaiseAndFocus()
{
   if (m_isVR)
      return;
   SDL_RaiseWindow(m_nwnd);
   if (m_windowMode != WindowMode::Windowed) // When window loose focus, it may loose its fullscreen state, so restore it
      SDL_SetWindowFullscreen(m_nwnd, true);
}

bool Window::IsFocused() const {
   if (m_isVR)
      return true;
#if defined(_WIN32)
   // A window may hold keyboard input without being the foreground window, for example when the
   // application loses the foreground status during startup while the window keeps input focus.
   // SDL only tracks foreground focus and reports the window as unfocused (its keyboard events are
   // then emitted with a null windowID, see https://github.com/libsdl-org/SDL/issues/13777), so
   // evaluate the actual input focus when called on the window's thread (GetFocus only reports the
   // focus of the calling thread's input queue).
   if (m_nwnd != nullptr && GetWindowThreadProcessId(GetNativeHWND(), nullptr) == GetCurrentThreadId())
      return GetFocus() == GetNativeHWND();
#endif
   return m_nwnd == SDL_GetKeyboardFocus();
}

void Window::SetFocusable(const bool focusable)
{
   if (m_isVR)
      return;
   SDL_SetWindowFocusable(m_nwnd, focusable);
}

void Window::SetTitle(const string& title)
{
   if (m_title == title)
      return;
   m_title = title;
   if (!m_isVR && m_nwnd != nullptr)
      SDL_SetWindowTitle(m_nwnd, title.c_str());
}

void Window::GetPos(int& x, int& y)const
{
   if (m_isVR)
   {
      x = 0;
      y = 0;
      return;
   }
   SDL_GetWindowPosition(m_nwnd, &x, &y);
}

void Window::GetPixelPos(int& x, int& y) const
{
   GetPos(x, y);
   x = LogicalToPixel(x);
   y = LogicalToPixel(y);
}

void Window::SetPos(const int x, const int y)
{
   if (m_isVR)
      return;
   SDL_SetWindowPosition(m_nwnd, x, y);
}

void Window::SetPixelPos(const int x, const int y) { SetPos(PixelToLogical(x), PixelToLogical(y)); }

void Window::SetSize(const int x, const int y)
{
   if (m_isVR)
      return;
   if (x == GetWidth() && y == GetHeight())
      return;
   SDL_SetWindowSize(m_nwnd, x, y);
}

void Window::SetPixelSize(const int w, const int h) { SetSize(PixelToLogical(w), PixelToLogical(h)); }

void Window::UpdateDisplayScanoutRotation()
{
   if (m_isVR || m_nwnd == nullptr)
      return;
   const SDL_DisplayID display = SDL_GetDisplayForWindow(m_nwnd);
   if (display == 0)
      return;
   const SDL_DisplayOrientation natural = SDL_GetNaturalDisplayOrientation(display);
   const SDL_DisplayOrientation current = SDL_GetCurrentDisplayOrientation(display);
   const auto isPortrait = [](const SDL_DisplayOrientation orientation) { return orientation == SDL_ORIENTATION_PORTRAIT || orientation == SDL_ORIENTATION_PORTRAIT_FLIPPED; };
   bool rotated;
   if (natural != SDL_ORIENTATION_UNKNOWN && current != SDL_ORIENTATION_UNKNOWN)
      rotated = isPortrait(natural) != isPortrait(current);
   else if (const SDL_DisplayMode* const mode = SDL_GetCurrentDisplayMode(display); mode != nullptr)
      rotated = mode->w < mode->h;
   else
      rotated = m_pixelWidth < m_pixelHeight;
   m_displayScanoutRotated.store(rotated, std::memory_order_relaxed);
}

void Window::OnResized()
{
   if (m_isVR)
      return;
   SDL_GetWindowSize(m_nwnd, &m_width, &m_height);
   SDL_GetWindowSizeInPixels(m_nwnd, &m_pixelWidth, &m_pixelHeight);
}

VPX::Window::VideoMode Window::SDLtoVPXVideoMode(const SDL_DisplayMode* mode)
{
   VPX::Window::VideoMode videomode;
   videomode.pixelDensity = mode->pixel_density;
   videomode.width = mode->w;
   videomode.height = mode->h;
   videomode.depth = GetPixelFormatDepth(mode->format);
   videomode.refreshrate = mode->refresh_rate;
   return videomode;
}

vector<Window::DisplayConfig> Window::GetDisplays()
{
   vector<Window::DisplayConfig> displays;
   const SDL_DisplayID primaryID = SDL_GetPrimaryDisplay();

   int displayCount = 0;
   SDL_DisplayID* displayIDs = SDL_GetDisplays(&displayCount);
   for (int i = 0; i < displayCount; ++i)
   {
      SDL_Rect displayBounds;
      if (const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(displayIDs[i]); SDL_GetDisplayBounds(displayIDs[i], &displayBounds) && mode != nullptr)
      {
         DisplayConfig displayConf {};
         displayConf.display = displayIDs[i];
         displayConf.displayName = SDL_GetDisplayName(displayIDs[i]);
         displayConf.displayId = std::format("{} [{}, {}]", displayConf.displayName, displayBounds.x, displayBounds.y);
         displayConf.left = displayBounds.x; // Logical position
         displayConf.top = displayBounds.y;
         displayConf.isPrimary = primaryID != 0 ? displayIDs[i] == primaryID : (displayBounds.x == 0) && (displayBounds.y == 0);
         displayConf.videomode = SDLtoVPXVideoMode(mode);
         displays.push_back(displayConf);
      }
   }
   SDL_free(displayIDs);

   return displays;
}

vector<Window::VideoMode> Window::GetDisplayModes(const DisplayConfig& display)
{
   vector<Window::VideoMode> modes;
   int count;
   SDL_DisplayMode** displayModes = SDL_GetFullscreenDisplayModes(display.display, &count);
   for (int mode = 0; mode < count; ++mode)
      modes.push_back(SDLtoVPXVideoMode(displayModes[mode]));
   SDL_free(displayModes);
   return modes;
}

Window::DisplayConfig Window::GetDisplayConfig(const string& display)
{
   DisplayConfig selectedDisplay {};
   vector<DisplayConfig> displays = GetDisplays();
   for (const DisplayConfig& dispConf : displays)
   {
      if (dispConf.displayId == display) // Defaults to the display selected in the settings
      {
         selectedDisplay = dispConf;
         break;
      }
      if (dispConf.isPrimary) // Otherwise, try to default to the primary display
         selectedDisplay = dispConf;
   }
   assert(selectedDisplay.videomode.width > 0); // We should at least have selected the default display
   return selectedDisplay;
}

void Window::UpdateHDRProperties()
{
   if (m_nwnd == nullptr)
      return;
   const SDL_PropertiesID props = SDL_GetWindowProperties(m_nwnd);
   const float sdrWhitePoint = SDL_GetFloatProperty(props, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 1.0f);
   float hdrHeadRoom = SDL_GetFloatProperty(props, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 1.0f);
#ifdef VPX_MACOS_EDR
   // SDL reports the potential EDR headroom (up to 16 on XDR displays) while the current one is 1.0, which is the case until EDR content
   // is shown, and only updates it on screen configuration changes. Once our backbuffer is HDR (BGFX enables EDR on its layer), use the
   // current headroom: what the display can show now, depending on its brightness (down to 1.0, highlights then being clipped at the SDR
   // white). SDL always reports a SDR white level of 1.0 under macOS
   if (IsWCGBackBuffer())
   {
      if (const float edrHeadroom = GetCurrentEDRHeadroom(m_nwnd); edrHeadroom >= 1.f)
         hdrHeadRoom = edrHeadroom;
   }
#endif
   // The HDR mode stays the one evaluated when the window layout was last applied (IsWCGDisplay), matching the swapchains: only report a change
   if (const bool hdrEnabled = SDL_GetBooleanProperty(props, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false); hdrEnabled != m_reportedHDREnabled)
   {
      m_reportedHDREnabled = hdrEnabled;
      PLOGW << "Display HDR mode of window '" << SDL_GetWindowTitle(m_nwnd) << "' changed to " << (hdrEnabled ? "on" : "off")
            << (hdrEnabled != m_wcgDisplay ? ", restart to apply it" : " (back to the mode in use)");
   }
   const float prevSdrWhitePoint = m_sdrWhitePoint.exchange(sdrWhitePoint, std::memory_order_relaxed);
   const float prevHdrHeadRoom = m_hdrHeadRoom.exchange(hdrHeadRoom, std::memory_order_relaxed);
   if (prevSdrWhitePoint != sdrWhitePoint || prevHdrHeadRoom != hdrHeadRoom)
   {
      PLOGD << "HDR properties of window '" << SDL_GetWindowTitle(m_nwnd) << "' updated: SDR white " << GetSDRWhitePoint() * 80.f << " nits, headroom " << hdrHeadRoom;
   }
}

float Window::GetSDRWhitePoint() const
{
   const float sdrWhitePoint = m_sdrWhitePoint.load(std::memory_order_relaxed);
#ifdef VPX_MACOS_EDR
   // macOS EDR is relative: 1.0 is the SDR white at the current brightness, and SDL reports a SDR white level of 1.0 (80 nits in our
   // units, see the Windows note below). scRGB output (linear, 1.0 is the SDR white) is therefore placed right. HDR10 (PQ, absolute) is
   // mapped to EDR by macOS: Apple's documented convention for PQ content is a 100 nits reference white mapped to EDR 1.0 (WWDC21 10161
   // 'Explore HDR rendering with EDR', also HDR10 opticalOutputScale), so the SDR white is placed at 100 nits for a HDR10 backbuffer.
   // Caveats: Apple documents this for apps converting PQ to EDR themselves, not explicitly for the compositor handling a PQ tagged layer
   // (to be checked on a Mac: UI white against desktop white). Newer PQ specs use a 203 nits reference white (ITU-R BT.2408). The display
   // peak derived for the tonemapping is then headroom x 100 nits for HDR10 (headroom x 80 nits for scRGB), not the physical one, which no
   // public API reports (e.g. Pro Display XDR: 1600 nits peak, SDR white from 4 to 500 nits depending on the brightness).
   // Windows note: SDL reports the SDR content brightness slider (DISPLAYCONFIG_SDR_WHITE_LEVEL) in multiples of 80 nits, and the headroom
   // from the display peak luminance (DXGI_OUTPUT_DESC1), physical values which apply to HDR10 and scRGB alike
   if (GetBackBufferColorSpace() == BackBufferColorSpace::HDR10_PQ)
      return sdrWhitePoint * (100.f / 80.f);
#endif
   return sdrWhitePoint;
}

void Window::PollHDRProperties()
{
#ifdef VPX_MACOS_EDR
   if (IsWCGBackBuffer())
      UpdateHDRProperties();
#endif
}

void Window::SetBackBuffer(RenderTarget* rt, const BackBufferColorSpace colorSpace)
{
   assert(rt == nullptr || (rt->GetWidth() == m_pixelWidth && rt->GetHeight() == m_pixelHeight));
   m_backBuffer = rt;
   m_backBufferColorSpace = colorSpace;
}

#if defined(_WIN32)
HWND Window::GetNativeHWND() const
{
   return (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(GetCore()), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
}
#endif



RenderOutput::RenderOutput(VPXWindowId windowId)
   : m_windowId(windowId)
   , m_mode(OM_DISABLED)
{
}

RenderOutput::~RenderOutput()
{
   ++(*m_registrationSerial); // Invalidate deferred swapchain creation commands
}

RenderOutput::OutputMode RenderOutput::GetMode() const { return m_mode; }

void RenderOutput::SetMode(const Settings& settings, OutputMode mode, bool allowOversizedWindow, bool forceWindowed, bool reapplyWindowLayout)
{
#if defined(ENABLE_BGFX) && !defined(__EMSCRIPTEN__)
   constexpr bool isSingleView = g_isMobile;
#else
   constexpr bool isSingleView = true;
#endif
   m_mode = (mode == OM_WINDOW && isSingleView) ? OM_EMBEDDED : mode;
   // Ancillary outputs are playtime media: the editor renders the table being edited in the
   // playfield window, without the media of a running game (they come back with playtests)
   if (g_pplayer != nullptr && g_pplayer->m_playMode == Player::PlayMode::FullEdit)
      m_mode = OM_DISABLED;
   // An output that does not use its window hides it, including a window still showing the last frame of a previous session
   // (this session's output has not taken it over: m_window is null)
   if (m_mode != OM_WINDOW)
   {
      if (Window* const window = m_window != nullptr ? m_window : Window::GetShared(m_windowId); window != nullptr)
         window->Show(false);
   }
   switch (m_mode)
   {
   case OM_DISABLED:
      m_embeddedWindow = nullptr;
      break;

   case OM_EMBEDDED:
   {
      int x = settings.GetWindow_WndX(m_windowId);
      int y = settings.GetWindow_WndY(m_windowId);
      int width = settings.GetWindow_Width(m_windowId);
      int height = settings.GetWindow_Height(m_windowId);
      width = min(width, g_pplayer->m_playfieldWnd->GetWidth());
      height = min(height, g_pplayer->m_playfieldWnd->GetHeight());
      x = min(x, g_pplayer->m_playfieldWnd->GetWidth() - width);
      y = min(y, g_pplayer->m_playfieldWnd->GetHeight() - height);
      if (m_embeddedWindow == nullptr)
      {
         m_embeddedWindow = std::make_unique<EmbeddedWindow>(x, y, width, height);
      }
      else if (m_embeddedX != x || m_embeddedY != y || m_embeddedWidth != width || m_embeddedHeight != height)
      {
         // Reconfigure in place, preserving the live state of every property whose table setting did not change
         int liveX, liveY;
         m_embeddedWindow->GetPos(liveX, liveY);
         if (m_embeddedX != x || m_embeddedY != y)
            m_embeddedWindow->SetPos(m_embeddedX != x ? x : liveX, m_embeddedY != y ? y : liveY);
         if (m_embeddedWidth != width)
            m_embeddedWindow->SetWidth(width);
         if (m_embeddedHeight != height)
            m_embeddedWindow->SetHeight(height);
      }
      m_embeddedX = x;
      m_embeddedY = y;
      m_embeddedWidth = width;
      m_embeddedHeight = height;
      break;
   }

   case OM_WINDOW:
      m_embeddedWindow = nullptr;
      m_window = Window::GetOrCreate(m_windowId == VPXWindowId::VPXWINDOW_Playfield ? "Visual Pinball Player"s
            : m_windowId == VPXWindowId::VPXWINDOW_Backglass                        ? "Visual Pinball Backglass"s
            : m_windowId == VPXWindowId::VPXWINDOW_ScoreView                        ? "Visual Pinball Score View"s
            : m_windowId == VPXWindowId::VPXWINDOW_Topper                           ? "Visual Pinball Topper"s
                                                                                    : "Visual Pinball"s,
         settings, m_windowId, allowOversizedWindow, 0, 0, forceWindowed, reapplyWindowLayout);
      break;

   case OM_CAPTURE:
      m_embeddedWindow = nullptr;
      m_captureWidth = settings.GetWindow_Width(m_windowId);
      m_captureHeight = settings.GetWindow_Height(m_windowId);
      if ((m_captureWidth <= 0 || m_captureWidth >= 16384 || m_captureHeight <= 0 || m_captureHeight >= 16384) && g_pplayer != nullptr && g_pplayer->m_playfieldWnd != nullptr)
      {
         // Mobile single-view sessions do not have meaningful ancillary output defaults: derive them like embedded outputs
         const int pfWidth = max(1, g_pplayer->m_playfieldWnd->GetPixelWidth());
         const int pfHeight = max(1, g_pplayer->m_playfieldWnd->GetPixelHeight());
         if (m_captureWidth <= 0 || m_captureWidth >= 16384)
            m_captureWidth = max(1, pfWidth / 4);
         if (m_captureHeight <= 0 || m_captureHeight >= 16384)
            m_captureHeight = max(1, min(pfWidth * 4 / 9, pfHeight));
      }
      m_captureWidth = clamp(m_captureWidth, 1, 8192);
      m_captureHeight = clamp(m_captureHeight, 1, 8192);
      break;
   }
   UpdateWindowRegistration();
}

void RenderOutput::UpdateWindowRegistration()
{
   if (m_window == nullptr || g_pplayer == nullptr || g_pplayer->m_renderer == nullptr || g_pplayer->m_renderer->m_renderDevice == nullptr)
      return;

   RenderDevice* const renderDevice = g_pplayer->m_renderer->m_renderDevice;
   const bool shouldRegister = m_mode == OM_WINDOW;
   const uint64_t revision = m_window->GetConfigurationRevision();
   if ((m_windowRegistered == shouldRegister) && (!shouldRegister || m_registeredWindowRevision == revision))
      return;

   const unsigned int serial = ++(*m_registrationSerial);
   const bool releasePreviousBackbuffer = m_windowRegistered;
   if (releasePreviousBackbuffer)
   {
      renderDevice->ReleaseWindow(m_window);
      m_windowSwapchainReleaseDeferred = true;
   }

   m_windowRegistered = shouldRegister;
   m_registeredWindowRevision = shouldRegister ? revision : 0;
   if (!shouldRegister)
      return;

   if (m_windowSwapchainReleaseDeferred)
   {
      // Deleting the previous swapchain is deferred to the end of the frame. Serialize the creation of
      // its replacement after it: some graphics APIs do not support overlapping swapchains on one window.
      std::weak_ptr<std::atomic<unsigned int>> registrationSerial = m_registrationSerial;
      renderDevice->AddEndOfFrameCmd(
         [renderDevice, wnd = m_window, serial, revision, registrationSerial]()
         {
            const std::shared_ptr<std::atomic<unsigned int>> serialState = registrationSerial.lock();
            if (serialState != nullptr && serial == serialState->load(std::memory_order_relaxed) && wnd->GetConfigurationRevision() == revision)
               renderDevice->AddWindow(wnd);
         });
   }
   else
   {
      renderDevice->AddWindow(m_window);
   }
}

Window* RenderOutput::GetWindow() const { return m_mode == OM_WINDOW ? m_window : nullptr; }

EmbeddedWindow* RenderOutput::GetEmbeddedWindow() const { return m_embeddedWindow.get(); }

int RenderOutput::GetWidth() const
{
   if (m_mode == OM_EMBEDDED)
      return m_embeddedWindow->GetWidth();
   else if (m_mode == OM_CAPTURE)
      return m_captureWidth;
   else if (m_mode == OM_WINDOW)
      return m_window->GetPixelWidth();
   else
      return 0;
}

void RenderOutput::SetWidth(int v) const
{
   if (m_mode == OM_EMBEDDED)
      m_embeddedWindow->SetWidth(v);
   else if (m_mode == OM_CAPTURE)
      m_captureWidth = v;
   else
      assert(false);
}

int RenderOutput::GetHeight() const
{
   if (m_mode == OM_EMBEDDED)
      return m_embeddedWindow->GetHeight();
   else if (m_mode == OM_CAPTURE)
      return m_captureHeight;
   else if (m_mode == OM_WINDOW)
      return m_window->GetPixelHeight();
   else
      return 0;
}

void RenderOutput::SetHeight(int v) const
{
   if (m_mode == OM_EMBEDDED)
      m_embeddedWindow->SetHeight(v);
   else if (m_mode == OM_CAPTURE)
      m_captureHeight = v;
   else
      assert(false);
}

void RenderOutput::GetPos(int& x, int& y) const
{
   if (m_mode == OM_EMBEDDED)
      m_embeddedWindow->GetPos(x, y);
   else if (m_mode == OM_WINDOW)
      m_window->GetPos(x, y);
   else
   {
      x = 0;
      y = 0;
   }
}

void RenderOutput::SetPos(int x, int y) const
{
   if (m_mode == OM_EMBEDDED)
      m_embeddedWindow->SetPos(x, y);
   else if (m_mode == OM_WINDOW)
      m_window->SetPos(x, y);
}

} // namespace VPX
