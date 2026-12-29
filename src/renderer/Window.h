// license:GPLv3+

#pragma once

#include <SDL3/SDL.h>

#include <atomic>

#include "core/Settings.h"
#include "plugins/VPXPlugin.h"

class RenderTarget;

namespace VPX
{

class EmbeddedWindow final
{
public:
   EmbeddedWindow(int x, int y, int w, int h)
      : m_x(x)
      , m_y(y)
      , m_width(w)
      , m_height(h)
   {
   }

   void GetPos(int& x, int& y) const
   {
      x = m_x;
      y = m_y;
   }
   int GetWidth() const { return m_width; }
   int GetHeight() const { return m_height; }
   void SetPos(int x, int y)
   {
      m_x = x;
      m_y = y;
   }
   void SetWidth(int v) { m_width = v; }
   void SetHeight(int v) { m_height = v; }
   void SetSize(int width, int height)
   {
      m_width = width;
      m_height = height;
   }

private:
   int m_x, m_y;
   int m_width, m_height;
};

// Encoding of the values written to a window backbuffer
enum class BackBufferColorSpace
{
   SRGB,     // SDR: Rec.709 primaries, sRGB transfer function (or the platform default colorspace)
   HDR10_PQ, // HDR10/BT.2100: BT.2020 primaries, SMPTE ST.2084 (PQ) transfer function, 1.0 is 10000 nits (RGB10A2 backbuffer)
   SCRGB,    // scRGB: Rec.709 primaries, linear, 1.0 is 80 nits (the SDR white under macOS EDR), above 1.0 are HDR highlights (RGBA16F backbuffer)
};

// All coordinates are given in pixels, not logical units.
class Window final
{
public:
   Window(const string& title, const Settings& settings, VPXWindowId windowId, bool allowOversized = false, int overridePixelWidth = 0, int overridePixelHeight = 0,
      bool forceWindowed = false); // OS Window
   Window(const int width, const int height); // VR Output
   ~Window();

   // OS windows are shared for the lifetime of the application. GetOrCreate creates the window on first use,
   // then only reconfigures it (position, size, fullscreen mode) on later uses.
   static Window* GetOrCreate(const string& title, const Settings& settings, VPXWindowId windowId, bool allowOversized = false, int overridePixelWidth = 0, int overridePixelHeight = 0,
      bool forceWindowed = false, bool reapplyLayout = false);
   static void ShutdownSharedWindows();
   static Window* GetShared(VPXWindowId windowId); // The shared window of an output, or nullptr if not created
   bool Configure(const Settings& settings, bool allowOversized = false, int overridePixelWidth = 0, int overridePixelHeight = 0, bool forceWindowed = false, bool reapplyLayout = false);

   enum WindowMode
   {
      Windowed,
      BorderlessFullscreen, // Broderless window, covering the entire display, including operating system decorations
      ExclusiveFullscreen // Not supported on all systems
   };

   float GetAspectRatio() const { return static_cast<float>(m_width) / static_cast<float>(m_height); }
   float GetRefreshRate() const { return m_refreshrate; } // Refresh rate of the device displaying the window. Window spread over multiple devices are not supported.
   void SetRefreshRate(const float refreshRate) { m_refreshrate = refreshRate; }
   WindowMode GetWindowMode() const { return m_windowMode; }
   int GetBitDepth() const { return m_bitdepth; }
   bool IsWCGDisplay() const { return m_wcgDisplay; } // Whether this window is on a display in HDR mode, as evaluated when its layout was last applied
   // SDR white point and HDR headroom follow the display (see UpdateHDRProperties), and may be read from any thread
   float GetSDRWhitePoint() const; // Selected SDR White Point of display in multiple of 80nits (so 3 gives 240nits for SDR white), see the macOS note in Window.cpp
   float GetHDRHeadRoom() const { return m_hdrHeadRoom.load(std::memory_order_relaxed); } // Maximum luminance of display expressed in multiple of SDRWhitePoint (so 6 means 6 times the SDR whitepoint)
   // Refresh the SDR white point and HDR headroom. To be called from the OS thread on SDL_EVENT_WINDOW_HDR_STATE_CHANGED
   void UpdateHDRProperties();
   // To be called periodically from the OS thread. Under macOS, refreshes the HDR properties of a HDR window, as the current EDR headroom
   // follows the display brightness without SDL reporting it. Does nothing on other platforms
   void PollHDRProperties();
   // Logical units
   void GetPos(int& x, int& y) const;
   int GetWidth() const { return m_width; }
   int GetHeight() const { return m_height; }
   // Pixel units
   void GetPixelPos(int& x, int& y) const;
   int GetPixelWidth() const { return m_pixelWidth; }
   int GetPixelHeight() const { return m_pixelHeight; }
   float GetPixelDensity() const { return m_pixelDensity; } // Logical size to pixels (e.g. a 1920x1080 logical size with 2.0 pixel density would have 3840x2160 pixels)
   int LogicalToPixel(int v) const { return static_cast<int>(roundf(static_cast<float>(v) * m_pixelDensity)); }
   int PixelToLogical(int v) const { return static_cast<int>(roundf(static_cast<float>(v) / m_pixelDensity)); }

   void SetPos(const int x, const int y);
   void SetPixelPos(const int x, const int y); // Position will be rounded
   void SetSize(const int w, const int h); // performed asynchronously
   void SetPixelSize(const int w, const int h); // Performed asynchronously, size will be rounded
   void OnResized(); // To be called when the window manager resized the window
   void Show(const bool show = true);
   void Minimize();
   bool IsVisible() const;
   bool IsMinimized() const;
   void RaiseAndFocus();
   bool IsFocused() const;
   void SetFocusable(const bool focusable);
   void SetTitle(const string& title);

   bool IsPositioningSupported() const { return m_isPositioningSupported; } // If false, GetPos/GetPixelPos/SetPos/SetPixelPos will all fail, thanks Wayland

   // Whether the window framebuffer is rotated by an odd quarter turn before reaching the display panel (for example portrait desktop on a landscape panel)
   bool IsDisplayScanoutRotated() const { return m_displayScanoutRotated.load(std::memory_order_relaxed); }
   void UpdateDisplayScanoutRotation(); // To be called from the OS thread when the display orientation may have changed

   void SetBackBuffer(RenderTarget* rt, const BackBufferColorSpace colorSpace = BackBufferColorSpace::SRGB);
   RenderTarget* GetBackBuffer() const { return m_backBuffer; }
   BackBufferColorSpace GetBackBufferColorSpace() const { return m_backBufferColorSpace.load(std::memory_order_relaxed); } // May be read from any thread
   bool IsWCGBackBuffer() const { return GetBackBufferColorSpace() != BackBufferColorSpace::SRGB; } // HDR backbuffer (HDR10 or scRGB)

   SDL_Window* GetCore() const { return m_nwnd; }
   bool IsVROutput() const { return m_isVR; }

   // Incremented when the window is reconfigured in a way that can affect its backbuffer (display, mode, size, color depth, ...)
   uint64_t GetConfigurationRevision() const { return m_configurationRevision.load(std::memory_order_relaxed); }

#ifdef _WIN32
   HWND GetNativeHWND() const;
#endif

   struct VideoMode
   {
      int width; // Logical units
      int height; // Logical units
      float pixelDensity; // Scale converting logical size to pixels (e.g. a 1920x1080 mode with 2.0 scale would have 3840x2160 pixels)
      int depth;
      float refreshrate;

      bool operator==(const VideoMode& o) { return o.width == width && o.height == height && o.depth == depth && o.refreshrate == refreshrate; }
      int GetPixelWidth() const { return static_cast<int>(roundf(static_cast<float>(width) * pixelDensity)); }
      int GetPixelHeight() const { return static_cast<int>(roundf(static_cast<float>(height) * pixelDensity)); }
   };

   struct DisplayConfig
   {
      SDL_DisplayID display; // SDL display identifier (only valid for the lifetime of the SDL session)
      string displayId; // Id string designed to be stable across runs and unique
      string displayName; // User friendly display name, stable across runs but conflicts when there are 2 identical displays onthe same name
      bool isPrimary; // Default display (used when no display is selected in the settings)
      VideoMode videomode;
      int top; // Logical position
      int left; // Logical position
   };

   static vector<DisplayConfig> GetDisplays();
   static vector<VideoMode> GetDisplayModes(const DisplayConfig& display);
   static DisplayConfig GetDisplayConfig(const string& displayName);

private:
   struct Configuration
   {
      string display;
      int fullScreen = 0;
      int width = 0;
      int height = 0;
      int fsWidth = 0;
      int fsHeight = 0;
      float fsRefreshRate = 0.f;
      int fsColorDepth = 0;
      int wndX = 0;
      int wndY = 0;
      // Resolved display state, so windows are laid out again if the display setup changes between sessions
      string resolvedDisplay;
      int resolvedDisplayLeft = 0;
      int resolvedDisplayTop = 0;
      int resolvedDisplayWidth = 0;
      int resolvedDisplayHeight = 0;
      float resolvedDisplayPixelDensity = 0.f;
      float resolvedDisplayRefreshRate = 0.f;
      int resolvedDisplayBitDepth = 0;
      bool resolvedDisplayHDREnabled = false;
      bool allowOversized = false;
      int overridePixelWidth = 0;
      int overridePixelHeight = 0;
      bool forceWindowed = false;

      bool operator==(const Configuration&) const = default;
   };
   struct Layout;

   static VideoMode SDLtoVPXVideoMode(const SDL_DisplayMode* mode);
   static Configuration ReadConfiguration(const Settings& settings, VPXWindowId windowId, bool allowOversized, int overridePixelWidth, int overridePixelHeight, bool forceWindowed);
   static Layout ResolveLayout(Configuration& configuration, const Settings& settings, VPXWindowId windowId);
   void ApplyLayout(const Layout& layout);
   bool IsLayoutCurrent(const Layout& layout) const;
   void UpdateWindowMetrics();
   void UpdateDisplayColorState();

   Configuration m_configuration;
   std::atomic<uint64_t> m_configurationRevision { 1 };

   int m_width, m_height; // Logical units
   float m_pixelDensity; // Scale converting logical size to pixels (e.g. a 1920x1080 mode with 2.0 scale would have 3840x2160 pixels)
   int m_pixelWidth, m_pixelHeight; // Pixels
   int m_screenwidth, m_screenheight; // Pixels
   WindowMode m_windowMode;
   float m_refreshrate;
   int m_bitdepth;
   const VPXWindowId m_windowId;
   std::atomic<float> m_sdrWhitePoint { 1.f };
   std::atomic<float> m_hdrHeadRoom { 1.f };
   bool m_wcgDisplay = false;
   bool m_reportedHDREnabled = false; // Last HDR mode seen by UpdateHDRProperties, to report a change once (m_wcgDisplay keeps the initial one)
   std::atomic<BackBufferColorSpace> m_backBufferColorSpace { BackBufferColorSpace::SRGB };
   std::atomic<bool> m_displayScanoutRotated { false };
   bool m_isPositioningSupported = true;
   const bool m_isVR;

   class RenderTarget* m_backBuffer = nullptr;

   SDL_Window* m_nwnd = nullptr;
   string m_title;
};

class RenderOutput final
{
public:
   RenderOutput(VPXWindowId windowId);
   ~RenderOutput();

   enum OutputMode
   {
      OM_DISABLED, // Output is disabled
      OM_WINDOW, // Output is a native system window (maybe a window, exclusive fullscreen, VR headset,...)
      OM_EMBEDDED, // Output is embedded in the playfield window
      OM_CAPTURE, // Output is an offscreen render target (media capture only, never persisted)
   };
   OutputMode GetMode() const;
   void SetMode(const Settings& settings, OutputMode mode, bool allowOversizedWindow = false, bool forceWindowed = false, bool reapplyWindowLayout = false);

   Window* GetWindow() const;
   EmbeddedWindow* GetEmbeddedWindow() const;

   // Unit depends on output type: logical for floating window, pixel for embedded
   int GetWidth() const;
   void SetWidth(int v) const;
   int GetHeight() const;
   void SetHeight(int v) const;

   void GetPos(int& x, int& y) const;
   void SetPos(int x, int y) const;

private:
   void UpdateWindowRegistration();

   const VPXWindowId m_windowId;
   OutputMode m_mode = OutputMode::OM_DISABLED;
   Window* m_window = nullptr; // Shared application window (owned by Window::GetOrCreate)
   std::unique_ptr<EmbeddedWindow> m_embeddedWindow = nullptr;
   int m_embeddedX = 0; // Construction geometry, kept apart from the live embedded window state
   int m_embeddedY = 0;
   int m_embeddedWidth = 0;
   int m_embeddedHeight = 0;
   bool m_windowRegistered = false;
   bool m_windowSwapchainReleaseDeferred = false; // Sticky once queued: later swapchain creations stay ordered after releases in the frame command stream
   uint64_t m_registeredWindowRevision = 0;
   // Shared with deferred registration commands, letting output destruction invalidate them without a use-after-free
   std::shared_ptr<std::atomic<unsigned int>> m_registrationSerial = std::make_shared<std::atomic<unsigned int>>(0);
   mutable int m_captureWidth = 0;
   mutable int m_captureHeight = 0;
};

}
