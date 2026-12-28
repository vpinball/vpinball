// license:GPLv3+

#include "core/stdafx.h"
#include "Window.h"

#include "core/VPApp.h"
#include "parts/Collection.h"
#include "renderer/Renderer.h"

#include <SDL3/SDL_video.h>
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
#ifdef __EMSCRIPTEN__
   m_windowMode = WindowMode::Windowed;
#else
   m_windowMode = g_isMobile ? WindowMode::BorderlessFullscreen : forceWindowed ? WindowMode::Windowed : static_cast<WindowMode>(settings.GetWindow_FullScreen(m_windowId));
#endif
   
   // Both fullscreen and windowed modes are anchored to a user selected display
   const string configuredDisplay = settings.GetWindow_Display((int)m_windowId);
   const DisplayConfig selectedDisplay = GetDisplayConfig(configuredDisplay);
   if (configuredDisplay.empty())
   {
      PLOGI << "No display configured. Using display \"" << selectedDisplay.displayId << "\".";
   }
   else if (selectedDisplay.displayId != configuredDisplay)
   {
      PLOGW << "The selected display \"" << configuredDisplay << "\" is not available. Using display \"" << selectedDisplay.displayId << "\" instead.";
   }
   int wnd_x = selectedDisplay.left;
   int wnd_y = selectedDisplay.top;

   // Search for the request fullscreen exclusive display mode, eventually falling back to windowed mode
   const SDL_DisplayMode* fullscreenDisplayMode = nullptr;
   if (m_windowMode == WindowMode::ExclusiveFullscreen)
   {
      int nDisplayModes;
      SDL_DisplayMode** displayModes = SDL_GetFullscreenDisplayModes(selectedDisplay.display, &nDisplayModes);
      const int requestedW = settings.GetWindow_FSWidth(m_windowId); // Pixel size
      const int requestedH = settings.GetWindow_FSHeight(m_windowId);
      const float requestedHz = settings.GetWindow_FSRefreshRate(m_windowId);
      const int requestedDepth = settings.GetWindow_FSColorDepth(m_windowId);
      for (int mode = 0; mode < nDisplayModes; mode++)
      {
         const SDL_DisplayMode* const sdlMode = displayModes[mode];
         const VideoMode videomode = SDLtoVPXVideoMode(sdlMode);
         if ((videomode.GetPixelWidth() == requestedW) && (videomode.GetPixelHeight() == requestedH) //
            && ((requestedHz == 0.f) || (videomode.refreshrate == requestedHz)) //
            && ((requestedDepth == 0) || (videomode.depth == requestedDepth)))
         {
            fullscreenDisplayMode = sdlMode;
            m_screenwidth = videomode.GetPixelWidth();
            m_screenheight = videomode.GetPixelHeight();
            m_refreshrate = videomode.refreshrate;
            m_bitdepth = videomode.depth;
            m_width = videomode.width;
            m_height = videomode.height;
            break;
         }
      }
      if (fullscreenDisplayMode == nullptr)
      {
         PLOGE << std::format("Requested fullscreen mode {}x{} at {}Hz, Bit depth: {} is not available. Switching to windowed mode.", requestedW, requestedH, requestedHz, requestedDepth);
         m_windowMode = WindowMode::BorderlessFullscreen;
      }
      SDL_free(displayModes);
   }

   // Setup windowed mode
   if (m_windowMode != WindowMode::ExclusiveFullscreen)
   {
      m_screenwidth = selectedDisplay.videomode.GetPixelWidth();
      m_screenheight = selectedDisplay.videomode.GetPixelHeight();
      m_refreshrate = selectedDisplay.videomode.refreshrate;
      m_bitdepth = selectedDisplay.videomode.depth;
      if (m_windowMode == WindowMode::BorderlessFullscreen)
      {
         m_width = selectedDisplay.videomode.width;
         m_height = selectedDisplay.videomode.height;
      }
      else
      {
         const int requestedWidth = overridePixelWidth > 0 ? overridePixelWidth : settings.GetWindow_Width(m_windowId);
         const int requestedHeight = overridePixelHeight > 0 ? overridePixelHeight : settings.GetWindow_Height(m_windowId);
         m_width = static_cast<int>(roundf(static_cast<float>(requestedWidth) / selectedDisplay.videomode.pixelDensity));
         m_height = static_cast<int>(roundf(static_cast<float>(requestedHeight) / selectedDisplay.videomode.pixelDensity));
      }

      // Constrain window to screen, except for offscreen capture surfaces
      if (!allowOversized)
      {
         if (m_width > selectedDisplay.videomode.width)
         {
            m_height = (m_height * selectedDisplay.videomode.width) / m_width;
            m_width = selectedDisplay.videomode.width;
         }
         if (m_height > selectedDisplay.videomode.height)
         {
            m_width = (m_width * selectedDisplay.videomode.height) / m_height;
            m_height = selectedDisplay.videomode.height;
         }
      }
      wnd_x += (selectedDisplay.videomode.width - m_width) / 2;
      wnd_y += (selectedDisplay.videomode.height - m_height) / 2;

      // Restore saved position of non fullscreen windows (saved as a relative position inside the selected display)
      if ((m_height != selectedDisplay.videomode.height) || (m_width != selectedDisplay.videomode.width))
      {
         Settings::GetRegistry().Register(Settings::GetWindow_WndX_Property(m_windowId)
               ->WithDefault(static_cast<int>(roundf(static_cast<float>((wnd_x - selectedDisplay.left) * selectedDisplay.videomode.pixelDensity)))));
         Settings::GetRegistry().Register(
            Settings::GetWindow_WndY_Property(m_windowId)->WithDefault(static_cast<int>(roundf(static_cast<float>((wnd_y - selectedDisplay.top) * selectedDisplay.videomode.pixelDensity)))));
         const int xn = static_cast<int>(roundf(static_cast<float>(settings.GetWindow_WndX(m_windowId)) / selectedDisplay.videomode.pixelDensity));
         const int yn = static_cast<int>(roundf(static_cast<float>(settings.GetWindow_WndY(m_windowId)) / selectedDisplay.videomode.pixelDensity));
         if (0 <= xn && xn + m_width <= selectedDisplay.videomode.width)
            wnd_x = selectedDisplay.left + xn;
         if (0 <= yn && yn + m_height <= selectedDisplay.videomode.height)
            wnd_y = selectedDisplay.top + yn;
      }
   }

   if (m_refreshrate <= 0)
   {
      PLOGE << "Failed to get display refresh rate. VPX will use a 60Hz default which may be wrong and cause bad video synchronization.";
      m_refreshrate = 60;
   }

   // Create the window
   assert(allowOversized || selectedDisplay.left <= wnd_x);
   assert(allowOversized || selectedDisplay.top <= wnd_y);
   assert(fullscreenDisplayMode || allowOversized || (m_width > 0 && m_width <= selectedDisplay.videomode.width));
   assert(fullscreenDisplayMode || allowOversized || (m_height > 0 && m_height <= selectedDisplay.videomode.height));
   assert(fullscreenDisplayMode || allowOversized || (wnd_x + m_width) <= (selectedDisplay.left + selectedDisplay.videomode.width));
   assert(fullscreenDisplayMode || allowOversized || (wnd_y + m_height) <= (selectedDisplay.top + selectedDisplay.videomode.height));
   SDL_PropertiesID props;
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
         if (m_windowId == VPXWindowId::VPXWINDOW_Playfield && m_windowMode == WindowMode::Windowed)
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
         // On X11, we need ancillary windows to be non focusable but non focusable windows are only resizable if they are utility windows
         if (m_windowId != VPXWindowId::VPXWINDOW_Playfield && m_windowMode == Windowed)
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
         if (m_windowId != VPXWindowId::VPXWINDOW_Playfield && m_windowMode == Windowed)
            wnd_flags |= SDL_WINDOW_NOT_FOCUSABLE;
      }

      // Request forced raising (standard behavior except on Windows)
      SDL_SetHint(SDL_HINT_FORCE_RAISEWINDOW, "1");

      // Prevent full screen window from minimizing when re-arranging external windows
      SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");

      props = SDL_CreateProperties();
      SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title.c_str());
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, wnd_x);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, wnd_y);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, m_width);
      SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, m_height);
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

   // On Wayland applications may not position windows themselves, so the drag support of
   // the display settings UI (see Player::ProcessOSMessages) cannot work; declaring the
   // undecorated floating ancillary windows draggable lets the window manager move them
   // when dragged anywhere instead. Other platforms keep the settings UI drag (a full
   // surface hit test would swallow the mouse events it relies on, and make the windows
   // movable outside of the settings UI, e.g. by stray touches on a cabinet).
   if (m_windowId != VPXWindowId::VPXWINDOW_Playfield && m_windowMode == Windowed && SDL_GetCurrentVideoDriver() == "wayland"sv)
      SDL_SetWindowHitTest(m_nwnd, [](SDL_Window*, const SDL_Point*, void*) -> SDL_HitTestResult { return SDL_HITTEST_DRAGGABLE; }, nullptr);

   // Define exclusive fullscreen mode if any, then switch to fullscreen
   SDL_SetWindowFullscreenMode(m_nwnd, fullscreenDisplayMode);
   if (m_windowMode != WindowMode::Windowed)
      SDL_SetWindowFullscreen(m_nwnd, true);
   if (m_windowMode != WindowMode::ExclusiveFullscreen)
      SDL_SyncWindow(m_nwnd); // Wait for mode switch before gathering the window pixel size

   RaiseAboveMenuBar();

   SDL_GetWindowSizeInPixels(m_nwnd, &m_pixelWidth, &m_pixelHeight);
   UpdateDisplayScanoutRotation();
   m_pixelDensity = SDL_GetWindowPixelDensity(m_nwnd);
   if (m_pixelDensity == 0.f)
   {
      PLOGE << "Failed to get pixel density, defaulting to 1";
      m_pixelDensity = 1.f;
   }

   // Needs to happen after the fullscreen switch: SDL derives all three from the display the window is on, and a window that has not
   // been placed yet, may report HDR as disabled. The HDR mode is kept (switching it would need to recreate the swapchains, so needs a
   // restart), while the SDR white point and HDR headroom are kept up to date (see UpdateHDRProperties)
   props = SDL_GetWindowProperties(m_nwnd);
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

   if (const SDL_DisplayMode* const displayMode = SDL_GetDesktopDisplayMode(selectedDisplay.display); displayMode)
   {
      PLOGI << std::format("Window #{} ({}x{}) was created on display {} [{}x{} {}Hz {}]", (int)m_windowId, m_pixelWidth, m_pixelHeight, selectedDisplay.displayId.c_str(),
         selectedDisplay.videomode.GetPixelWidth(), selectedDisplay.videomode.GetPixelHeight(), selectedDisplay.videomode.refreshrate, SDL_GetPixelFormatName(displayMode->format));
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

void Window::RaiseAboveMenuBar()
{
#ifdef VPX_MACOS_EDR
   // A windowed window placed over a whole display would otherwise sit under that display's menu bar
   if (m_windowMode != WindowMode::Windowed)
      return;
   SDL_Rect bounds, rect;
   if (!SDL_GetDisplayBounds(SDL_GetDisplayForWindow(m_nwnd), &bounds) || !SDL_GetWindowPosition(m_nwnd, &rect.x, &rect.y) || !SDL_GetWindowSize(m_nwnd, &rect.w, &rect.h))
      return;
   if (rect.x > bounds.x || rect.y > bounds.y || rect.x + rect.w < bounds.x + bounds.w || rect.y + rect.h < bounds.y + bounds.h)
      return;
   void* const nsWindow = SDL_GetPointerProperty(SDL_GetWindowProperties(m_nwnd), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
   if (nsWindow != nullptr)
      reinterpret_cast<void (*)(void*, void*, long)>(objc_msgSend)(nsWindow, sel_registerName("setLevel:"), 25L); // NSStatusWindowLevel, above NSMainMenuWindowLevel (24)
#endif
}

void Window::Show(const bool show)
{
   if (m_isVR)
      return;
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
      const bool noActivate = (m_windowId != VPXWindowId::VPXWINDOW_Playfield) && !(flags & SDL_WINDOW_NOT_FOCUSABLE);
      if (noActivate)
         SDL_SetWindowFocusable(m_nwnd, false); // SDL shows non focusable windows without activating them
      SDL_ShowWindow(m_nwnd);
      if (noActivate)
         SDL_SetWindowFocusable(m_nwnd, true);
      RaiseAboveMenuBar(); // SDL resets the level when it shows the window
   }
   else
      SDL_HideWindow(m_nwnd);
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
   // The HDR mode stays the one evaluated at creation (IsWCGDisplay), matching the swapchains which are not recreated: only report a change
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

RenderOutput::OutputMode RenderOutput::GetMode() const { return m_mode; }

void RenderOutput::SetMode(const Settings& settings, OutputMode mode, bool allowOversizedWindow, bool forceWindowed)
{
#if defined(ENABLE_BGFX) && !defined(__EMSCRIPTEN__)
   constexpr bool isSingleView = g_isMobile;
#else
   constexpr bool isSingleView = true;
#endif
   std::unique_ptr<Window> prevWindow;
   m_mode = (mode == OM_WINDOW && isSingleView) ? OM_EMBEDDED : mode;
   // Ancillary outputs are playtime media: the editor renders the table being edited in the
   // playfield window, without the media of a running game (they come back with playtests)
   if (g_pplayer != nullptr && g_pplayer->m_playMode == Player::PlayMode::FullEdit)
      m_mode = OM_DISABLED;
   switch (m_mode)
   {
   case OM_DISABLED:
      m_embeddedWindow = nullptr;
      prevWindow = std::move(m_window);
      m_window = nullptr;
      break;

   case OM_EMBEDDED:
      prevWindow = std::move(m_window);
      m_window = nullptr;
      if (m_embeddedWindow == nullptr)
      {
         int x = settings.GetWindow_WndX(m_windowId);
         int y = settings.GetWindow_WndY(m_windowId);
         int width = settings.GetWindow_Width(m_windowId);
         int height = settings.GetWindow_Height(m_windowId);
         width = min(width, g_pplayer->m_playfieldWnd->GetWidth());
         height = min(height, g_pplayer->m_playfieldWnd->GetHeight());
         x = min(x, g_pplayer->m_playfieldWnd->GetWidth() - width);
         y = min(y, g_pplayer->m_playfieldWnd->GetHeight() - height);
         m_embeddedWindow = std::make_unique<EmbeddedWindow>(x, y, width, height);
      }
      break;

   case OM_WINDOW:
      m_embeddedWindow = nullptr;
      if (m_mode == OM_WINDOW && m_window == nullptr)
      {
         m_window = std::make_unique<Window>(m_windowId == VPXWindowId::VPXWINDOW_Playfield ? "Visual Pinball Player"s
               : m_windowId == VPXWindowId::VPXWINDOW_Backglass                             ? "Visual Pinball Backglass"s
               : m_windowId == VPXWindowId::VPXWINDOW_ScoreView                             ? "Visual Pinball Score View"s
               : m_windowId == VPXWindowId::VPXWINDOW_Topper                                ? "Visual Pinball Topper"s
                                                                                            : "Visual Pinball"s,
            settings, m_windowId, allowOversizedWindow, 0, 0, forceWindowed);
      }
      break;

   case OM_CAPTURE:
      m_embeddedWindow = nullptr;
      prevWindow = std::move(m_window);
      m_window = nullptr;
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
   if (prevWindow && g_pplayer)
   {
      // Delete window's backbuffer and window at the end of the frame to avoid issues if they are still in use
      g_pplayer->m_renderer->m_renderDevice->AddEndOfFrameCmd(
         [wnd = prevWindow.release()]() mutable
         {
            delete wnd->GetBackBuffer();
            delete wnd;
         });
   }
}

Window* RenderOutput::GetWindow() const { return m_window.get(); }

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
