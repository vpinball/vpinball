// license:GPLv3+

#pragma once

#if defined(ENABLE_XR)
   #if defined(__STANDALONE__) && !defined(_MSC_VER) // wine's headers (non MSVC standalone builds) define _WIN64 on any 64 bit target
   #pragma push_macro("_WIN64")
   #undef _WIN64
   #endif
   #include "bx/platform.h"
   #if defined(__STANDALONE__) && !defined(_MSC_VER)
   #pragma pop_macro("_WIN64")
   #endif

   #if BX_PLATFORM_WINDOWS
      #define XR_USE_PLATFORM_WIN32
      #define XR_USE_GRAPHICS_API_VULKAN
      #define XR_USE_GRAPHICS_API_OPENGL
      #define XR_USE_GRAPHICS_API_OPENGL_ES
      #define XR_USE_GRAPHICS_API_D3D11
      #define XR_USE_GRAPHICS_API_D3D12
      #define VK_USE_PLATFORM_WIN32_KHR
   #elif BX_PLATFORM_ANDROID
      #define XR_USE_TIMESPEC
      #define XR_USE_PLATFORM_ANDROID
      #define XR_USE_GRAPHICS_API_VULKAN
      //#define XR_USE_GRAPHICS_API_OPENGL_ES
   #elif BX_PLATFORM_LINUX
      #define XR_USE_TIMESPEC
      #define XR_USE_GRAPHICS_API_VULKAN
   #elif BX_PLATFORM_OSX
      #define XR_USE_TIMESPEC
      #define XR_USE_GRAPHICS_API_METAL
   #endif


   // OpenXR Dependencies

   #ifdef XR_USE_PLATFORM_ANDROID
   #include <android/native_window.h>
   #include <android/window.h>
   #include <android/native_window_jni.h>
   #endif  // XR_USE_PLATFORM_ANDROID

   #ifdef XR_USE_PLATFORM_WIN32

   #include <winapifamily.h>
   #if !(WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_DESKTOP | WINAPI_PARTITION_SYSTEM))
   // Enable desktop partition APIs, such as RegOpenKeyEx, LoadLibraryEx, PathFileExists etc.
   #undef WINAPI_PARTITION_DESKTOP
   #define WINAPI_PARTITION_DESKTOP 1
   #endif

   #ifndef NOMINMAX
   #define NOMINMAX
   #endif  // !NOMINMAX

   #ifndef WIN32_LEAN_AND_MEAN
   #define WIN32_LEAN_AND_MEAN
   #endif  // !WIN32_LEAN_AND_MEAN

   #include <windows.h>
   #include <unknwn.h>

   #endif  // XR_USE_PLATFORM_WIN32

   #ifdef XR_USE_GRAPHICS_API_D3D11
   #include <d3d11.h>
   #endif  // XR_USE_GRAPHICS_API_D3D11

   #ifdef XR_USE_GRAPHICS_API_D3D12
   #include <d3d12.h>
   #endif  // XR_USE_GRAPHICS_API_D3D12

   #ifdef XR_USE_PLATFORM_XLIB
   #include <X11/Xlib.h>
   #include <X11/Xutil.h>
   #endif  // XR_USE_PLATFORM_XLIB

   #ifdef XR_USE_PLATFORM_XCB
   #include <xcb/xcb.h>
   #endif  // XR_USE_PLATFORM_XCB

   #ifdef XR_USE_GRAPHICS_API_OPENGL
   #if defined(XR_USE_PLATFORM_XLIB) || defined(XR_USE_PLATFORM_XCB)
   #include <GL/glx.h>
   #endif  // (XR_USE_PLATFORM_XLIB || XR_USE_PLATFORM_XCB)
   #ifdef XR_USE_PLATFORM_XCB
   #include <xcb/glx.h>
   #endif  // XR_USE_PLATFORM_XCB
   #ifdef XR_USE_PLATFORM_MACOS
   #include <OpenCL/cl_gl_ext.h>
   #endif  // XR_USE_PLATFORM_MACOS
   #endif  // XR_USE_GRAPHICS_API_OPENGL

   #ifdef XR_USE_GRAPHICS_API_OPENGL_ES
   #include <SDL3/SDL_egl.h>
   #endif  // XR_USE_GRAPHICS_API_OPENGL_ES

   #ifdef XR_USE_GRAPHICS_API_VULKAN
   #include <vulkan/vulkan.h>
   #ifdef XR_USE_PLATFORM_ANDROID
   #include <vulkan/vulkan_android.h>
   #endif  // XR_USE_PLATFORM_ANDROID
   #endif  // XR_USE_GRAPHICS_API_VULKAN

   #ifdef XR_USE_PLATFORM_WAYLAND
   #include "wayland-client.h"
   #endif  // XR_USE_PLATFORM_WAYLAND

   #ifdef XR_USE_PLATFORM_EGL
   #include <EGL/egl.h>
   #endif  // XR_USE_PLATFORM_EGL

   #if defined(XR_USE_PLATFORM_XLIB) || defined(XR_USE_PLATFORM_XCB)
   #ifdef Success
   #undef Success
   #endif  // Success

   #ifdef Always
   #undef Always
   #endif  // Always

   #ifdef None
   #undef None
   #endif  // None
   #endif // defined(XR_USE_PLATFORM_XLIB) || defined(XR_USE_PLATFORM_XCB)

   #include <openxr/openxr.h>
   #include <openxr/openxr_platform.h>

   #include "input/XRInputHandler.h"
#endif

#include <atomic>
#include <mutex>

#include "math/matrix.h"
#include "renderer/XRHMDMonitor.h"

class MeshBuffer;
class RenderTarget;

class VRDevice final
{
public:
   VRDevice(const Settings& settings);
   ~VRDevice();

   unsigned int GetEyeWidth() const { return m_eyeWidth; }
   unsigned int GetEyeHeight() const { return m_eyeHeight; }

   struct SwapchainImageSize
   {
      uint32_t width;
      uint32_t height;
      bool isScaleApplied;
   };
   static constexpr SwapchainImageSize SelectSwapchainImageSize(uint32_t recommendedWidth, uint32_t recommendedHeight, uint32_t maxWidth, uint32_t maxHeight, float scale)
   {
      const uint32_t width = static_cast<uint32_t>(static_cast<float>(recommendedWidth) * scale);
      const uint32_t height = static_cast<uint32_t>(static_cast<float>(recommendedHeight) * scale);
      return width == 0 || height == 0 || width > maxWidth || height > maxHeight ? SwapchainImageSize { recommendedWidth, recommendedHeight, false }
                                                                                 : SwapchainImageSize { width, height, true };
   }
   bool IsFullSceneAAAppliedToSwapchain() const { return m_fullSceneAAAppliedToSwapchain; }

   bool IsOverridingLockbarWidth() const { return m_overrideLockbarWidth; }
   // While controller view centering is active with a custom lockbar width, the width is measured from the controllers every frame
#ifdef ENABLE_XR
   bool IsMeasuringLockbarWidth() const { return m_controllerRecenterEnabled.load() && !m_uiLayerInteractive.load() && m_overrideLockbarWidth; }
#else
   bool IsMeasuringLockbarWidth() const { return false; }
#endif
   void SetOverrideLockbarWidth(bool overrideWidth)
   {
      m_overrideLockbarWidth = overrideWidth;
      m_worldDirty = true;
   }
   float GetCustomLockbarWidth() const { return m_customLockbarWidth; }
   void SetCustomLockbarWidth(float width)
   {
      m_customLockbarWidth = width;
      m_worldDirty = true;
   }
   bool IsOverridingLockbarHeight() const { return m_overrideLockbarHeight; }
   void SetOverrideLockbarHeight(bool overrideHeight)
   {
      m_overrideLockbarHeight = overrideHeight;
      m_worldDirty = true;
   }
   float GetCustomLockbarHeight() const { return m_customLockbarHeight; }
   void SetCustomLockbarHeight(float height)
   {
      m_customLockbarHeight = height;
      m_worldDirty = true;
   }
   float GetControllerCabYOffset() const { return m_controllerCabYOffset; }
   void SetControllerCabYOffset(float offset) { m_controllerCabYOffset = offset; }
   float GetControllerCabZOffset() const { return m_controllerCabZOffset; }
   void SetControllerCabZOffset(float offset) { m_controllerCabZOffset = offset; }
   float GetControllerCabWidthOffset() const { return m_controllerCabWidthOffset; }
   void SetControllerCabWidthOffset(float offset) { m_controllerCabWidthOffset = offset; }
   float GetSeatedTilt() const { return m_seatedTilt; }
   void SetSeatedTilt(float tilt)
   {
      m_seatedTilt = tilt;
      m_worldDirty = true;
   }

   void OffsetRoom(float dx, float dy, float dz);
   void RecenterRoom();
   // UI panel positioning correction in centimeters, in the panel frame: x is the panel's right as seen
   // by the viewer, y is along the panel normal toward the viewer, z is vertical up
   void OffsetUILayer(float rightCm, float frontCm, float upCm);
   void RecenterUILayer();
   float GetRoomYaw() const { return m_roomYaw; }
   const Vertex3Ds& GetRoomOffset() const { return m_roomOffset; }
   const Vertex3Ds& GetTableOffset() const { return m_tableOffset; }
   void SetRoomYaw(float yaw)
   {
      m_roomYaw = yaw;
      m_worldDirty = true;
   }
   void SetRoomOffset(const Vertex3Ds& pos)
   {
      m_roomOffset = pos;
      m_worldDirty = true;
   }
   void SetTableOffset(const Vertex3Ds& pos)
   {
      m_tableOffset = pos;
      m_worldDirty = true;
   }
   void SaveVRSettings(Settings& settings) const;

   // Per-eye camera state of the latest located head pose: the reference spaces fold their scene
   // layout transform into it when composing each space's view (see SceneLayout::ComposeView)
   const Matrix3D& GetEyeView(unsigned int eye) const { return m_eyeView[eye]; }
   const Matrix3D& GetEyeProj(unsigned int eye) const { return m_eyeProj[eye]; }

   int64_t GetPredictedDisplayTimestampNs() const { return m_predictedDisplayTimestampNs; } // SDL_GetTicksNS() time base

   // False when the OpenXR runtime ended the session (headset removed, runtime exit) - always true without XR support
#ifdef ENABLE_XR
   bool IsApplicationRunning() const { return m_applicationRunning; }
#else
   bool IsApplicationRunning() const { return true; }
#endif

   // The UI quad is head locked while it only shows overlays (performance, notifications), and room locked while
   // interactive (InGame UI opened, pointed at with the controllers): anchored in front of the headset when it becomes
   // interactive, then fixed except for explicit user repositioning. Called on the logic thread, consumed on the render thread
   void SetShowUILayer(bool show, bool interactive)
   {
      if (show && interactive && !m_uiLayerInteractive)
         m_uiLayerReanchor = true;
      m_uiLayerInteractive = show && interactive;
      m_showUILayer = show;
   }
   bool IsUILayerInteractive() const { return m_uiLayerInteractive; }

private:
   // The OpenXR loader only supports one instance per process: acquiring the instance slot before
   // construction tears down the HMD monitor's probe instance, and releasing it after destruction
   // (member declared first, so destructed last) lets the frontend probe resume
   std::unique_ptr<VPX::XR::HMDMonitor::ExclusiveInstance> m_instanceExclusivity = VPX::XR::HMDMonitor::Get().AcquireExclusiveInstance();

   unsigned int m_eyeWidth = 1080;
   unsigned int m_eyeHeight = 1020;
   float m_fullSceneAAFactor = 1.f;
   bool m_fullSceneAAAppliedToSwapchain = false;

   bool m_overrideLockbarWidth = true; // Scale virtual cabinet so that its lockbar matches the user defined lockbar width
   float m_customLockbarWidth = 57.0f; // User defined width of the (real world cabinet) lockbar in cm
   bool m_overrideLockbarHeight = true; // Position virtual cabinet so that its lockbar matches the user defined lockbar height
   float m_customLockbarHeight = 85.0f; // User defined height (from ground) of the (real world cabinet) lockbar in cm
   float m_controllerCabYOffset = 0.0f; // Y offset applied when using controller view centering in cm
   float m_controllerCabZOffset = 0.0f; // Z offset applied when using controller view centering in cm
   float m_controllerCabWidthOffset = 0.0f; // Width offset added to the measured controller distance when using controller view centering in cm
   bool m_lockbarWidthMeasured = false; // The lockbar width was measured from the controllers this session (then persisted on exit)
   float m_seatedTilt = 0.0f; // Cabinet tilt toward the player for seated/reclined play, in degrees
   float m_roomYaw = 0.0f;
   Vertex3Ds m_roomOffset { 0.f, 0.f, 0.f }; // Room positioning correction in cm, to account for imprecise headset tracking calibration
   Vertex3Ds m_tableOffset { 0.f, 0.f, 0.f }; // Per-table adjustment in cm (y: playfield to lockbar end distance, z: glass height)
   float m_slope = 0.0f;

   int64_t m_predictedDisplayTimestampNs = 0;

   bool m_worldDirty = true;
   Matrix3D m_eyeView[2]; // Per-eye head pose in VPU (from the latest located views)
   Matrix3D m_eyeProj[2]; // Per-eye base projection, converting VPU view space to meters before projecting

   std::atomic<bool> m_showUILayer { false };
   std::atomic<bool> m_uiLayerInteractive { false };
   std::atomic<bool> m_uiLayerReanchor { true }; // Set by the logic thread, consumed by the render thread
   // Logic-thread requested panel movements in centimeters (right/front/up), consumed by the render thread
   std::mutex m_uiLayerAdjustmentMutex;
   float m_pendingUILayerOffsetRightCm = 0.f;
   float m_pendingUILayerOffsetFrontCm = 0.f;
   float m_pendingUILayerOffsetUpCm = 0.f;
   // Room-locked pose of the interactive UI quad in the tracking reference space (render thread only)
#ifdef ENABLE_XR
   XrPosef m_uiLayerPose {};
#endif
   bool m_uiLayerPoseValid = false;
   bool m_uiPointerTriggerDown = false; // Pointer click state of the last frame (analog trigger hysteresis, render thread only)

#ifdef ENABLE_XR
public:
   int GetDisplayRefreshRateMode() const { return m_displayRefreshRateMode; }
   void SetDisplayRefreshRateMode(int mode);
   bool IsOpenXRReady() const { return m_xrInstance != XR_NULL_HANDLE; }
   void SetupHMD();
   bool IsOpenXRHMDReady() const { return m_systemID != XR_NULL_SYSTEM_ID; }
   void CreateSession();
   void ReleaseSession();
   void SetTable(const Settings& settings);
   void* GetGraphicContext() const;
   void* GetGraphicPlatformQueue() const;
   bgfx::RendererType::Enum GetGraphicContextType() const;
   void PollEvents();
   void RenderFrame(class RenderDevice* rd, const std::function<void(RenderTarget* vrRenderTarget)>& submitFrame);
   unsigned int GetUISurfaceWidth() const { return m_uiSurfaceWidth; }
   unsigned int GetUISurfaceHeight() const { return m_uiSurfaceHeight; }
   // Copies the UI quad corners (scene VPU coordinates) published by the render thread; false when the UI is not shown
   bool GetUIQuadScene(Vertex3Ds corners[4]) const
   {
      const std::lock_guard lock(m_uiPointerMutex);
      if (!m_uiQuadSceneValid)
         return false;
      for (int i = 0; i < 4; i++)
         corners[i] = m_uiQuadScene[i];
      return true;
   }
   // Geometry of the UI quad (meters, in XR tracking space): shared between the
   // in-scene draw list placement and the controller pointer raycast
   static constexpr float kUILayerBottomDistance = 0.8f; // Bottom edge distance in front of the viewer
   static constexpr float kUILayerWidth = 0.90f;
   static constexpr float kUILayerHeight = kUILayerWidth * 9.f / 16.f; // 16:9, matching the desktop UI layout
   static constexpr float kUILayerBottomDrop = kUILayerHeight - 0.15f; // Bottom edge below eye level, with the top edge slightly above eye level
   static constexpr float kUILayerExtraTiltDeg = 0.f; // Optional backward tilt around the bottom edge (zero keeps the quad upright)
   static constexpr float kUILayerControllerBottomLift = 0.05f; // Bottom edge height above the average controller height
   static constexpr float kUILayerControllerAwayDistance = 0.30f; // Bottom edge distance away from the viewer along the controller-span orientation

   struct UILayerGeometry
   {
      XrPosef pose {};
      float width = kUILayerWidth;
      float height = kUILayerHeight;
   };

   // Pose of the UI panel for a head pose in the same reference space. Only head yaw is used so that the
   // panel stays upright, with its horizontal edges parallel to the gravity-aligned ground plane of the OpenXR tracking space.
   static XrPosef ComputeUILayerPose(const XrPosef& headPose);
   // Upright UI panel geometry whose bottom edge direction and width are defined by the two controller positions.
   // The bottom edge is placed slightly above the controllers and away from the viewer; the height keeps the 16:9 ratio.
   static bool ComputeUILayerGeometryFromControllers(const XrVector3f& leftControllerPos, const XrVector3f& rightControllerPos, UILayerGeometry& geometry);
   // Translates a UI panel pose along its own horizontal/right, normal/front and vertical/up axes
   static XrPosef TranslateUILayerPose(const XrPosef& pose, float rightMeters, float frontMeters, float upMeters);
   // Controller pointer raycast against the UI quad: computed per frame on
   // the render thread, read on the logic thread (same write/read split as
   // m_uiQuadScene - a frame of staleness is fine for a pointer)
   struct UIPointer
   {
      float origin[3] { 0.f, 0.f, 0.f }; // Ray origin in XR tracking reference space (meters)
      float hit[3] { 0.f, 0.f, 0.f }; // Ray/quad-plane intersection in XR tracking reference space (meters)
      float sceneOrigin[3] { 0.f, 0.f, 0.f }; // Same endpoints in scene coordinates (VPU) for world-space rendering
      float sceneHit[3] { 0.f, 0.f, 0.f };
      float headScene[3] { 0.f, 0.f, 0.f }; // Head position in scene coordinates (the pointer ribbon billboards toward it)
      float u = 0.f; // Hit position on the UI surface [0..1] (u: left to right, v: top to bottom)
      float v = 0.f;
      bool valid = false; // A controller aim pose is tracked and its ray meets the quad plane
      bool onQuad = false; // The intersection lies inside the quad rect
      bool click = false; // Front trigger state of the pointing hand
      int hand = -1; // Pointing hand (0: right, 1: left), or -1 when invalid
   };
   UIPointer GetUIPointer() const { const std::lock_guard lock(m_uiPointerMutex); return m_uiPointer; } // Copy: written on the render thread
   void UpdateVisibilityMask(class RenderDevice* rd);
   bool UseDepthBuffer() const { return m_depthExtensionSupported; }
   bgfx::TextureFormat::Enum GetDepthFormat() const { return m_depthSwapchainInfo.format; }

   void DiscardVisibilityMask() { m_visibilityMask = nullptr; }
   std::shared_ptr<MeshBuffer> GetVisibilityMask() const { return m_visibilityMask; }

   Matrix3D* GetVisibilityMaskProjs() { return &m_nextProj[0]; }

   void EnableControllerRecenter(bool enable) { m_controllerRecenterEnabled = enable; }
   bool IsControllerRecenterEnabled() const { return m_controllerRecenterEnabled.load(); }

   enum class SwapchainType : uint8_t
   {
      COLOR,
      DEPTH
   };

   struct SwapchainInfo
   {
      XrSwapchain swapchain = XR_NULL_HANDLE;
      uint32_t width = 0;
      uint32_t height = 0;
      uint32_t arraySize = 0;
      bool isDepth = false;
      int64_t backendFormat = 0;
      bgfx::TextureFormat::Enum format;
      std::vector<bgfx::TextureHandle> imageViews;
   };

private:
   XrInstance m_xrInstance = XR_NULL_HANDLE;
   std::vector<const char*> m_activeAPILayers;
   std::vector<const char*> m_activeInstanceExtensions;
   std::vector<std::string> m_apiLayers;

   XrFormFactor m_formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
   XrSystemId m_systemID = {};
   XrSystemProperties m_systemProperties = { XR_TYPE_SYSTEM_PROPERTIES };

   XrSession m_session = {};
   XrSessionState m_sessionState = XR_SESSION_STATE_UNKNOWN;
   std::atomic<bool> m_applicationRunning { true };
   bool m_sessionRunning = false;

   std::vector<XrViewConfigurationType> m_applicationViewConfigurations = { XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_MONO };
   std::vector<XrViewConfigurationType> m_viewConfigurations;
   XrViewConfigurationType m_viewConfiguration = XR_VIEW_CONFIGURATION_TYPE_MAX_ENUM;
   std::vector<XrViewConfigurationView> m_viewConfigurationViews;

   SwapchainInfo m_colorSwapchainInfo = {};
   SwapchainInfo m_depthSwapchainInfo = {};
   std::vector<std::unique_ptr<RenderTarget>> m_swapchainRenderTargets;
   unsigned int m_uiSurfaceWidth = 0; // Virtual resolution of the UI panel (16:9): the layout space of the world-space UI quad
   unsigned int m_uiSurfaceHeight = 0;
   float m_uiLayerWidth = kUILayerWidth; // Physical size of the interactive UI panel in meters (render thread only)
   float m_uiLayerHeight = kUILayerHeight;
   // UI quad corners in scene coordinates (VPU): staged on the render thread, published under m_uiPointerMutex, copied out by GetUIQuadScene
   Vertex3Ds m_uiQuadScene[4];
   bool m_uiQuadSceneValid = false;
   std::vector<XrEnvironmentBlendMode> m_applicationEnvironmentBlendModes = { XR_ENVIRONMENT_BLEND_MODE_OPAQUE, XR_ENVIRONMENT_BLEND_MODE_ADDITIVE };
   std::vector<XrEnvironmentBlendMode> m_environmentBlendModes = {};
   XrEnvironmentBlendMode m_environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_MAX_ENUM;

   XrSpace m_referenceSpace = XR_NULL_HANDLE;
   XrSpace m_viewSpace = XR_NULL_HANDLE; // Head-locked space for the UI quad

   std::atomic<bool> m_headsetRecenterPending { false };
   std::atomic<bool> m_controllerRecenterEnabled { false };
   XrSpace m_leftControllerSpace = XR_NULL_HANDLE;
   XrSpace m_rightControllerSpace = XR_NULL_HANDLE;
   XrSpace m_leftAimSpace = XR_NULL_HANDLE;
   XrSpace m_rightAimSpace = XR_NULL_HANDLE;
   UIPointer m_uiPointer = {}; // Published by UpdateUIPointer (render thread) under m_uiPointerMutex
   mutable std::mutex m_uiPointerMutex;

   struct RenderLayerInfo
   {
      XrTime predictedDisplayTime = 0;
      std::vector<XrCompositionLayerBaseHeader*> layers;
      XrCompositionLayerProjection layerProjection = { XR_TYPE_COMPOSITION_LAYER_PROJECTION };
      std::vector<XrCompositionLayerProjectionView> layerProjectionViews;
      std::vector<XrCompositionLayerDepthInfoKHR> depthInfoViews;
      XrCompositionLayerPassthroughFB layerPassthrough = { XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB };
   };

   bool m_depthExtensionSupported = false;
   bool m_colorSpaceExtensionSupported = false;
   #if BX_PLATFORM_WINDOWS
   bool m_win32PerfCounterExtensionSupported = false;
   PFN_xrConvertTimeToWin32PerformanceCounterKHR m_xrConvertTimeToWin32PerformanceCounterKHR = nullptr;
   #elif BX_PLATFORM_ANDROID || BX_PLATFORM_LINUX || BX_PLATFORM_OSX
   bool m_convertTimespecTimeExtensionSupported = false;
   PFN_xrConvertTimeToTimespecTimeKHR m_xrConvertTimeToTimespecTimeKHR = nullptr;
   #endif
   bool m_displayRefreshRateExtensionSupported = false;
   PFN_xrGetDisplayRefreshRateFB m_xrGetDisplayRefreshRateFB = nullptr;
   PFN_xrRequestDisplayRefreshRateFB m_xrRequestDisplayRefreshRateFB = nullptr;
   int m_displayRefreshRateMode = 0;
   void ApplyDisplayRefreshRate();
   // Resolves the UI quad pose (anchored when interactive, head locked otherwise)
   // into scene-space corners, and raycasts the active controller aim poses
   // against it, filling m_uiPointer (view-space endpoints, UV, trigger state
   // and the same endpoints converted to scene coordinates for world-space rendering)
   void UpdateUIPointer(XrTime predictedDisplayTime, float vpuToWorldScale);

   Matrix3D m_nextProj[2];

   bool m_debugUtilsExtensionSupported = false;
   XrDebugUtilsMessengerEXT m_debugUtilsMessenger = XR_NULL_HANDLE;
   static XrBool32 OpenXRMessageCallbackFunction(XrDebugUtilsMessageSeverityFlagsEXT messageSeverity, XrDebugUtilsMessageTypeFlagsEXT messageType, const XrDebugUtilsMessengerCallbackDataEXT* pCallbackData, void* pUserData);

   bool m_visibilityMaskExtensionSupported = false;
   PFN_xrGetVisibilityMaskKHR xrGetVisibilityMaskKHR = nullptr;
   bool m_visibilityMaskDirty = true;
   std::shared_ptr<MeshBuffer> m_visibilityMask;

   bool m_passthroughExtensionSupported = false;
   XrPassthroughFB m_passthrough = XR_NULL_HANDLE;
   XrPassthroughLayerFB m_passthroughLayer = XR_NULL_HANDLE;
   bool m_passthroughEnabled = false;

   bgfx::RendererType::Enum m_rendererType;
   std::unique_ptr<class XRGraphicBackend> m_backend;

   float m_sceneSize = 0.f;
   void UpdateSceneSize();

   XRInputHandler* m_xrInputHandler = nullptr;
#endif
};
