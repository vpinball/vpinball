// license:GPLv3+

#include "core/stdafx.h"
#include "VRDevice.h"

#include "audio/AudioPlayer.h"
#include "core/VPApp.h"
#include "core/vpversion.h"
#include "math/matrix.h"
#include "parts/primitive.h"
#include "renderer/MeshBuffer.h"
#include "renderer/IndexBuffer.h"
#include "renderer/Renderer.h"
#include "renderer/RenderTarget.h"
#include "renderer/Sampler.h"
#include "renderer/VertexBuffer.h"

// MSVC Concurrency Viewer support
// This requires to add the MSVC Concurrency SDK to the project
//#define MSVC_CONCURRENCY_VIEWER
#ifdef MSVC_CONCURRENCY_VIEWER
#include <cvmarkersobj.h>
using namespace Concurrency::diagnostic;
extern marker_series series;
#endif

#if defined(ENABLE_XR) && defined(ENABLE_BGFX)
   #include "bgfx/bgfx.h"
   #ifdef _far
      #undef _far
   #endif
   #ifdef _near
      #undef _near
   #endif
   #include "bx/math.h"
#include <cmath>
#include <map>
#include <vector>
#include <time.h>

static inline const char* GetXRErrorString(XrInstance xrInstance, XrResult result)
{
   static char string[XR_MAX_RESULT_STRING_SIZE];
   xrResultToString(xrInstance, result, string);
   return string;
}

#define OPENXR_CHECK(x, y)                                                                                                                                                                   \
   {                                                                                                                                                                                         \
      if (const XrResult res = (x); !XR_SUCCEEDED(res))                                                                                                                                      \
      {                                                                                                                                                                                      \
         PLOGE << "ERROR: OPENXR: " << int(res) << " (" << (m_xrInstance ? GetXRErrorString(m_xrInstance, res) : "") << ") " << (y);                                                         \
      }                                                                                                                                                                                      \
   }

inline static float XrRcpSqrt(const float x)
{
   constexpr float SMALLEST_NON_DENORMAL = FLT_MIN; // ( 1U << 23 )
   const float rcp = (x >= SMALLEST_NON_DENORMAL) ? 1.0f / sqrtf(x) : 1.0f;
   return rcp;
}

inline static void XrVector3f_Lerp(XrVector3f* const result, const XrVector3f* const a, const XrVector3f* const b, const float fraction) {
   result->x = a->x + fraction * (b->x - a->x);
   result->y = a->y + fraction * (b->y - a->y);
   result->z = a->z + fraction * (b->z - a->z);
}

inline static void XrVector3f_Scale(XrVector3f* const result, const XrVector3f* const a, const float scaleFactor) {
   result->x = a->x * scaleFactor;
   result->y = a->y * scaleFactor;
   result->z = a->z * scaleFactor;
}

inline static void XrQuaternionf_Lerp(XrQuaternionf* const result, const XrQuaternionf* const a, const XrQuaternionf* const b, const float fraction) {
   const float s = a->x * b->x + a->y * b->y + a->z * b->z + a->w * b->w;
   const float fa = 1.0f - fraction;
   const float fb = (s < 0.0f) ? -fraction : fraction;
   const float x = a->x * fa + b->x * fb;
   const float y = a->y * fa + b->y * fb;
   const float z = a->z * fa + b->z * fb;
   const float w = a->w * fa + b->w * fb;
   const float lengthRcp = XrRcpSqrt(x * x + y * y + z * z + w * w);
   result->x = x * lengthRcp;
   result->y = y * lengthRcp;
   result->z = z * lengthRcp;
   result->w = w * lengthRcp;
}

inline static void XrPosef_ToMatrix3D(Matrix3D* result, const XrPosef* pose)
{
   const bx::Quaternion orientation(pose->orientation.x, pose->orientation.y, pose->orientation.z, pose->orientation.w);
   const bx::Quaternion invertOrientation = bx::conjugate(orientation);
   bx::mtxFromQuaternion(&result->m[0][0], invertOrientation);
   result->Transpose();
   const bx::Quaternion position(pose->position.x, pose->position.y, pose->position.z, 0.f);
   bx::Quaternion invertPosition = bx::conjugate(position);
   invertPosition = bx::mul(invertPosition, orientation);
   invertPosition = bx::mul(invertOrientation, invertPosition);
   result->m[3][0] += invertPosition.x;
   result->m[3][1] += invertPosition.y;
   result->m[3][2] += invertPosition.z;
}


#ifdef XR_USE_GRAPHICS_API_D3D11
#include "XRD3D11Backend.h"
#endif

#ifdef XR_USE_GRAPHICS_API_D3D12
#include "XRD3D12Backend.h"
#endif

#ifdef XR_USE_GRAPHICS_API_VULKAN
#include "XRVulkanBackend.h"
#endif

#ifdef XR_USE_GRAPHICS_API_METAL
#include "XRMetalBackend.h"
#endif

static XrApplicationInfo GetOpenXRApplicationInfo()
{
   XrApplicationInfo applicationInfo;
   strncpy_s(applicationInfo.applicationName, XR_MAX_APPLICATION_NAME_SIZE, "Visual Pinball X");
   constexpr uint32_t ver = (VP_VERSION_MAJOR / 10) << 12 | (VP_VERSION_MAJOR % 10) << 8 | (VP_VERSION_MINOR) << 4 | VP_VERSION_REV; // e.g. 0x1090 for 10.9.0
   applicationInfo.applicationVersion = ver;
   strncpy_s(applicationInfo.engineName, XR_MAX_ENGINE_NAME_SIZE, "");
   applicationInfo.engineVersion = 0;
   applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0); //XR_CURRENT_API_VERSION;
   return applicationInfo;
}

// VRDevice is created before bgfx initialization (since it creates the graphic context expected by OpenXR), so bgfx::getRendererType() is not defined at this point.
// Renderer is determined at compile time based on platform: D3D11 for Windows, Vulkan for Android.
static bgfx::RendererType::Enum SelectOpenXRRendererType(const bool logVulkanFallback)
{
#if BX_PLATFORM_WINDOWS
   const string gfxBackend = g_settingsService.GetActiveSettings().GetPlayer_GfxBackend();
   if (gfxBackend == "Vulkan"sv)
   {
#ifdef _DEBUG
      return bgfx::RendererType::Enum::Vulkan;
#else
      if (logVulkanFallback)
         PLOGI << "Renderer backend enforced to Direct3D11 as Vulkan is still experimental and not enabled in release builds";
      return bgfx::RendererType::Enum::Direct3D11;
#endif
   }
   if (gfxBackend == "Direct3D12"sv)
      return bgfx::RendererType::Enum::Direct3D12;
   return bgfx::RendererType::Enum::Direct3D11; // Default to Direct3D 11
#elif BX_PLATFORM_ANDROID || BX_PLATFORM_LINUX
   return bgfx::RendererType::Enum::Vulkan;
#elif BX_PLATFORM_OSX
   return bgfx::RendererType::Enum::Metal;
#else
#error "Unsupported platform for OpenXR"
#endif
}

static const char* GetOpenXRGraphicsExtension(const bgfx::RendererType::Enum rendererType)
{
   switch (rendererType)
   {
#ifdef XR_USE_GRAPHICS_API_VULKAN
   // According to https://github.khronos.org/OpenXR-Inventory/runtime_extension_support.html all runtimes that support XR_KHR_VULKAN_ENABLE_EXTENSION_NAME do support XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME
   case bgfx::RendererType::Enum::Vulkan: return XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME;
#endif
#ifdef XR_USE_GRAPHICS_API_D3D11
   case bgfx::RendererType::Enum::Direct3D11: return XR_KHR_D3D11_ENABLE_EXTENSION_NAME;
#endif
#ifdef XR_USE_GRAPHICS_API_D3D12
   case bgfx::RendererType::Enum::Direct3D12: return XR_KHR_D3D12_ENABLE_EXTENSION_NAME;
#endif
#ifdef XR_USE_GRAPHICS_API_METAL
   case bgfx::RendererType::Enum::Metal: return XR_KHR_METAL_ENABLE_EXTENSION_NAME;
#endif
   default: return nullptr;
   }
}

#endif



VRDevice::VRDevice(const Settings& settings)
{
   m_fullSceneAAFactor = Settings::GetPlayer_AAFactor_Property()->GetValid(settings.GetPlayer_AAFactor());

   // Room positioning (yaw and offset), part of the real world player setup to account for imprecise headset tracking calibration (global only)
   const Settings& appSettings = g_settingsService.GetAppSettings();
   m_roomYaw = appSettings.GetPlayerVR_RoomYaw();
   m_roomOffset.x = appSettings.GetPlayerVR_RoomOffsetX();
   m_roomOffset.y = appSettings.GetPlayerVR_RoomOffsetY();
   m_roomOffset.z = appSettings.GetPlayerVR_RoomOffsetZ();
   // Per-table adjustment of the playfield to account for table specific cabinet geometry (glass height, lockbar distance)
   m_tableOffset.y = settings.GetPlayerVR_TableOffsetY();
   m_tableOffset.z = settings.GetPlayerVR_TableOffsetZ();

   #if defined(ENABLE_XR)
      // Relative scale factor and positioning
   m_overrideLockbarWidth = appSettings.GetPlayerVR_OverrideLockbarWidth();
   m_customLockbarWidth = appSettings.GetPlayer_LockbarWidth();
   m_overrideLockbarHeight = appSettings.GetPlayerVR_OverrideLockbarHeight();
   m_customLockbarHeight = appSettings.GetPlayer_LockbarHeight();
   m_controllerCabYOffset = appSettings.GetPlayerVR_ControllerCabYOffset();
   m_controllerCabZOffset = appSettings.GetPlayerVR_ControllerCabZOffset();
   m_controllerCabWidthOffset = appSettings.GetPlayerVR_ControllerCabWidthOffset();
   m_seatedTilt = appSettings.GetPlayerVR_SeatedTilt();

   // Fill out an XrApplicationInfo structure detailing the names and OpenXR version.
   // The application/engine name and version are user-defined. These may help IHVs or runtimes.
   const XrApplicationInfo AI = GetOpenXRApplicationInfo();

   // Get all the API Layers from the OpenXR runtime.
   uint32_t apiLayerCount = 0;
   std::vector<XrApiLayerProperties> apiLayerProperties;
   OPENXR_CHECK(xrEnumerateApiLayerProperties(0, &apiLayerCount, nullptr), "Failed to enumerate ApiLayerProperties.");
   apiLayerProperties.resize(apiLayerCount, { XR_TYPE_API_LAYER_PROPERTIES });
   OPENXR_CHECK(xrEnumerateApiLayerProperties(apiLayerCount, &apiLayerCount, apiLayerProperties.data()), "Failed to enumerate ApiLayerProperties.");

   // Check the requested API layers against the ones from the OpenXR. If found add it to the Active API Layers.
   m_activeAPILayers.clear();
   for (const auto& requestLayer : m_apiLayers)
   {
      for (const auto& layerProperty : apiLayerProperties)
      {
         if (requestLayer == layerProperty.layerName)
         {
            m_activeAPILayers.push_back(requestLayer.c_str());
            break;
         }
      }
   }

      // Get all the Instance Extensions from the OpenXR instance.
      uint32_t extensionCount = 0;
      std::vector<XrExtensionProperties> extensionProperties;
      OPENXR_CHECK(xrEnumerateInstanceExtensionProperties(nullptr, 0, &extensionCount, nullptr), "Failed to enumerate InstanceExtensionProperties.");
      extensionProperties.resize(extensionCount, { XR_TYPE_EXTENSION_PROPERTIES });
      OPENXR_CHECK(xrEnumerateInstanceExtensionProperties(nullptr, extensionCount, &extensionCount, extensionProperties.data()), "Failed to enumerate InstanceExtensionProperties.");
      #ifdef DEBUG
         for (const auto& extensionProperty : extensionProperties)
         {
            PLOGD << "OpenXR supported extension: " << extensionProperty.extensionName << ", version " << extensionProperty.extensionVersion;
         }
      #endif
      m_activeInstanceExtensions.clear();
      // Add a specific extension to the list of extensions to be enabled, if it is supported.
      auto EnableExtensionIfSupported = [&](const char* extensionName)
      {
         for (uint32_t i = 0; i < extensionCount; i++)
         {
            if (strcmp(extensionProperties[i].extensionName, extensionName) == 0)
            {
               m_activeInstanceExtensions.push_back(extensionName);
               return true;
            }
         }
         return false;
      };
      m_rendererType = SelectOpenXRRendererType(true);
      const char* const graphicExtension = GetOpenXRGraphicsExtension(m_rendererType);
      const bool hasGraphicBackend = graphicExtension != nullptr && EnableExtensionIfSupported(graphicExtension);
      assert(hasGraphicBackend);
      if (!hasGraphicBackend)
         return;

      m_depthExtensionSupported = EnableExtensionIfSupported(XR_KHR_COMPOSITION_LAYER_DEPTH_EXTENSION_NAME);
      m_colorSpaceExtensionSupported = EnableExtensionIfSupported(XR_FB_COLOR_SPACE_EXTENSION_NAME);
      m_visibilityMaskExtensionSupported = EnableExtensionIfSupported(XR_KHR_VISIBILITY_MASK_EXTENSION_NAME);
      #if BX_PLATFORM_WINDOWS
         m_win32PerfCounterExtensionSupported = EnableExtensionIfSupported(XR_KHR_WIN32_CONVERT_PERFORMANCE_COUNTER_TIME_EXTENSION_NAME);
      #elif BX_PLATFORM_ANDROID || BX_PLATFORM_LINUX || BX_PLATFORM_OSX
         m_convertTimespecTimeExtensionSupported = EnableExtensionIfSupported(XR_KHR_CONVERT_TIMESPEC_TIME_EXTENSION_NAME);
      #endif
      m_passthroughExtensionSupported = EnableExtensionIfSupported(XR_FB_PASSTHROUGH_EXTENSION_NAME);
      m_displayRefreshRateExtensionSupported = EnableExtensionIfSupported(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
      m_displayRefreshRateMode = settings.GetPlayerVR_DisplayRefreshRate();
      #ifdef DEBUG
         m_debugUtilsExtensionSupported = EnableExtensionIfSupported(XR_EXT_DEBUG_UTILS_EXTENSION_NAME);
      #endif

      // Fill out an XrInstanceCreateInfo structure and create an XrInstance.
      XrInstanceCreateInfo instanceCI { XR_TYPE_INSTANCE_CREATE_INFO };
      instanceCI.createFlags = 0;
      instanceCI.applicationInfo = AI;
      instanceCI.enabledApiLayerCount = static_cast<uint32_t>(m_activeAPILayers.size());
      instanceCI.enabledApiLayerNames = m_activeAPILayers.data();
      instanceCI.enabledExtensionCount = static_cast<uint32_t>(m_activeInstanceExtensions.size());
      instanceCI.enabledExtensionNames = m_activeInstanceExtensions.data();
      OPENXR_CHECK(xrCreateInstance(&instanceCI, &m_xrInstance), "Failed to create Instance.");
      if (m_xrInstance == XR_NULL_HANDLE)
      {
         assert(false);
         return;
      }

      #if BX_PLATFORM_WINDOWS
      if (m_win32PerfCounterExtensionSupported)
      {
         OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrConvertTimeToWin32PerformanceCounterKHR", (PFN_xrVoidFunction*)&m_xrConvertTimeToWin32PerformanceCounterKHR),
            "Failed to get xrConvertTimeToWin32PerformanceCounterKHR.");
      }
      #elif BX_PLATFORM_ANDROID || BX_PLATFORM_LINUX || BX_PLATFORM_OSX
      if (m_convertTimespecTimeExtensionSupported)
      {
         OPENXR_CHECK(
            xrGetInstanceProcAddr(m_xrInstance, "xrConvertTimeToTimespecTimeKHR", (PFN_xrVoidFunction*)&m_xrConvertTimeToTimespecTimeKHR),
            "Failed to get xrConvertTimeToTimespecTimeKHR.");
      }
      #endif
      if (m_displayRefreshRateExtensionSupported)
      {
         OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrGetDisplayRefreshRateFB", (PFN_xrVoidFunction*)&m_xrGetDisplayRefreshRateFB), "Failed to get xrGetDisplayRefreshRateFB.");
         OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrRequestDisplayRefreshRateFB", (PFN_xrVoidFunction*)&m_xrRequestDisplayRefreshRateFB), "Failed to get xrRequestDisplayRefreshRateFB.");
      }
      if (m_visibilityMaskExtensionSupported)
      {
         OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrGetVisibilityMaskKHR", (PFN_xrVoidFunction*)&xrGetVisibilityMaskKHR), "Failed to get xrGetVisibilityMaskKHR.");
      }
      if (m_debugUtilsExtensionSupported)
      {
         // Fill out a XrDebugUtilsMessengerCreateInfoEXT structure specifying all severities and types.
         // Set the userCallback to OpenXRMessageCallbackFunction().
         XrDebugUtilsMessengerCreateInfoEXT debugUtilsMessengerCI { XR_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
         debugUtilsMessengerCI.messageSeverities = XR_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT | XR_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT | XR_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | XR_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
         debugUtilsMessengerCI.messageTypes = XR_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | XR_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | XR_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT | XR_DEBUG_UTILS_MESSAGE_TYPE_CONFORMANCE_BIT_EXT;
         debugUtilsMessengerCI.userCallback = (PFN_xrDebugUtilsMessengerCallbackEXT)OpenXRMessageCallbackFunction;
         debugUtilsMessengerCI.userData = nullptr;

         // Load xrCreateDebugUtilsMessengerEXT() function pointer as it is not default loaded by the OpenXR loader.
         PFN_xrCreateDebugUtilsMessengerEXT xrCreateDebugUtilsMessengerEXT;
         OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrCreateDebugUtilsMessengerEXT", (PFN_xrVoidFunction*)&xrCreateDebugUtilsMessengerEXT), "Failed to get InstanceProcAddr.");

         // Finally create and return the XrDebugUtilsMessengerEXT.
         OPENXR_CHECK(xrCreateDebugUtilsMessengerEXT(m_xrInstance, &debugUtilsMessengerCI, &m_debugUtilsMessenger), "Failed to create DebugUtilsMessenger.");
      }

      // Get the instance's properties and log the runtime name and version.
      XrInstanceProperties instanceProperties{XR_TYPE_INSTANCE_PROPERTIES};
      OPENXR_CHECK(xrGetInstanceProperties(m_xrInstance, &instanceProperties), "Failed to get InstanceProperties.");
      PLOGI << "OpenXR Runtime: " << instanceProperties.runtimeName << " - "
                                 << XR_VERSION_MAJOR(instanceProperties.runtimeVersion) << '.'
                                 << XR_VERSION_MINOR(instanceProperties.runtimeVersion) << '.'
                                 << XR_VERSION_PATCH(instanceProperties.runtimeVersion);
   #endif
}

VRDevice::~VRDevice()
{
   #if defined(ENABLE_XR)
      if (m_xrInstance == XR_NULL_HANDLE)
         return;

      if (m_leftControllerSpace != XR_NULL_HANDLE)
         OPENXR_CHECK(xrDestroySpace(m_leftControllerSpace), "Failed to destroy Left Controller Space.")
      if (m_rightControllerSpace != XR_NULL_HANDLE)
         OPENXR_CHECK(xrDestroySpace(m_rightControllerSpace), "Failed to destroy Right Controller Space.")
      if (m_leftAimSpace != XR_NULL_HANDLE)
         OPENXR_CHECK(xrDestroySpace(m_leftAimSpace), "Failed to destroy Left Aim Space.")
      if (m_rightAimSpace != XR_NULL_HANDLE)
         OPENXR_CHECK(xrDestroySpace(m_rightAimSpace), "Failed to destroy Right Aim Space.")
      // Destroy the reference XrSpace.
      if (m_referenceSpace != XR_NULL_HANDLE)
         OPENXR_CHECK(xrDestroySpace(m_referenceSpace), "Failed to destroy Space.")
      if (m_viewSpace != XR_NULL_HANDLE)
         OPENXR_CHECK(xrDestroySpace(m_viewSpace), "Failed to destroy View Space.")

      if (m_passthroughLayer != XR_NULL_HANDLE)
      {
         PFN_xrDestroyPassthroughLayerFB xrDestroyPassthroughLayerFB = nullptr;
         OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrDestroyPassthroughLayerFB", (PFN_xrVoidFunction*)&xrDestroyPassthroughLayerFB), "Failed to get xrDestroyPassthroughLayerFB.");
         if (xrDestroyPassthroughLayerFB != nullptr)
            OPENXR_CHECK(xrDestroyPassthroughLayerFB(m_passthroughLayer), "Failed to destroy passthrough layer.");
         m_passthroughLayer = XR_NULL_HANDLE;
      }

      if (m_passthrough != XR_NULL_HANDLE)
      {
         PFN_xrDestroyPassthroughFB xrDestroyPassthroughFB = nullptr;
         OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrDestroyPassthroughFB", (PFN_xrVoidFunction*)&xrDestroyPassthroughFB), "Failed to get xrDestroyPassthroughFB.");
         if (xrDestroyPassthroughFB != nullptr)
            OPENXR_CHECK(xrDestroyPassthroughFB(m_passthrough), "Failed to destroy passthrough.");
         m_passthrough = XR_NULL_HANDLE;
      }

      // Destroy the XrSession.
      if (m_session != XR_NULL_HANDLE)
         OPENXR_CHECK(xrDestroySession(m_session), "Failed to destroy Session.");

      if (m_debugUtilsExtensionSupported && m_debugUtilsMessenger != XR_NULL_HANDLE)
      {
         PFN_xrDestroyDebugUtilsMessengerEXT xrDestroyDebugUtilsMessengerEXT = nullptr;
         OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrDestroyDebugUtilsMessengerEXT", (PFN_xrVoidFunction*)&xrDestroyDebugUtilsMessengerEXT), "Failed to get InstanceProcAddr.");
         if (xrDestroyDebugUtilsMessengerEXT != nullptr)
            OPENXR_CHECK(xrDestroyDebugUtilsMessengerEXT(m_debugUtilsMessenger), "Failed to destroy DebugUtilsMessenger.");
      }

      // Destroy the XrInstance.
      OPENXR_CHECK(xrDestroyInstance(m_xrInstance), "Failed to destroy Instance.");

      // Release the graphic backend once the runtime has fully released the session and instance
      // (the runtime may still reference it until the instance is destroyed). Note that the
      // backend keeps the native graphics device alive for the process lifetime (see backend).
      m_backend = nullptr;
   #endif
}

#ifdef ENABLE_XR

XrBool32 VRDevice::OpenXRMessageCallbackFunction(XrDebugUtilsMessageSeverityFlagsEXT messageSeverity, XrDebugUtilsMessageTypeFlagsEXT messageType, const XrDebugUtilsMessengerCallbackDataEXT* pCallbackData, void* pUserData)
{
   // Lambda to covert an XrDebugUtilsMessageSeverityFlagsEXT to std::string. Bitwise check to concatenate multiple severities to the output string.
   auto GetMessageSeverityString = [](XrDebugUtilsMessageSeverityFlagsEXT messageSeverity) -> std::string
   {
      bool separator = false;

      std::string msgFlags;
      if (messageSeverity & XR_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT)
      {
         msgFlags += "VERBOSE"sv;
         separator = true;
      }
      if (messageSeverity & XR_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT)
      {
         if (separator)
            msgFlags += ',';
         msgFlags += "INFO"sv;
         separator = true;
      }
      if (messageSeverity & XR_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
      {
         if (separator)
            msgFlags += ',';
         msgFlags += "WARN"sv;
         separator = true;
      }
      if (messageSeverity & XR_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
      {
         if (separator)
            msgFlags += ',';
         msgFlags += "ERROR"sv;
      }
      return msgFlags;
   };
   // Lambda to covert an XrDebugUtilsMessageTypeFlagsEXT to std::string. Bitwise check to concatenate multiple types to the output string.
   auto GetMessageTypeString = [](XrDebugUtilsMessageTypeFlagsEXT messageType) -> std::string
   {
      bool separator = false;

      std::string msgFlags;
      if (messageType & XR_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT)
      {
         msgFlags += "GEN"sv;
         separator = true;
      }
      if (messageType & XR_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT)
      {
         if (separator)
            msgFlags += ',';
         msgFlags += "SPEC"sv;
         separator = true;
      }
      if (messageType & XR_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT)
      {
         if (separator)
            msgFlags += ',';
         msgFlags += "PERF"sv;
      }
      return msgFlags;
   };

   std::string functionName = (pCallbackData->functionName) ? pCallbackData->functionName : "";
   std::string messageSeverityStr = GetMessageSeverityString(messageSeverity);
   std::string messageTypeStr = GetMessageTypeString(messageType);
   std::string messageId = (pCallbackData->messageId) ? pCallbackData->messageId : "";
   std::string message = (pCallbackData->message) ? pCallbackData->message : "";
   std::stringstream errorMessage;
   errorMessage << functionName << '(' << messageSeverityStr << " / " << messageTypeStr << "): msgNum: " << messageId << " - " << message;
   if (messageSeverity & XR_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
   {
      PLOGE << errorMessage.str();
      // assert(false);
   }
   else
   {
      PLOGI << errorMessage.str();
   }
   return XrBool32();
}

void* VRDevice::GetGraphicContext() const { return m_backend->GetGraphicContext(); }

void* VRDevice::GetGraphicPlatformQueue() const { return m_backend->GetGraphicPlatformQueue(); }

bgfx::RendererType::Enum VRDevice::GetGraphicContextType() const { return m_backend->GetRendererType(); }

void VRDevice::SetupHMD()
{
   assert(m_backend == nullptr);
   assert(m_xrInstance != XR_NULL_HANDLE);

   // Get the XrSystemId from the instance and the supplied XrFormFactor.
   XrSystemGetInfo systemGI{XR_TYPE_SYSTEM_GET_INFO};
   systemGI.formFactor = m_formFactor;
   OPENXR_CHECK(xrGetSystem(m_xrInstance, &systemGI, &m_systemID), "Failed to get SystemID.");
   // if failed with XR_ERROR_FORM_FACTOR_UNAVAILABLE, then the headset is just not detected, we delay/retry
   // FIXME handle other error return codes
   if (m_systemID == XR_NULL_SYSTEM_ID)
      return;

   // Get the System's properties for some general information about the hardware and the vendor.
   XrSystemColorSpacePropertiesFB colorSpaceProperties { XR_TYPE_SYSTEM_COLOR_SPACE_PROPERTIES_FB };
   if (m_colorSpaceExtensionSupported)
      m_systemProperties.next = &colorSpaceProperties;
   OPENXR_CHECK(xrGetSystemProperties(m_xrInstance, m_systemID, &m_systemProperties), "Failed to get SystemProperties.");
   if (m_colorSpaceExtensionSupported)
   {
      PLOGI << "Native XR device colorspace: " << colorSpaceProperties.colorSpace;

      // Set color space to get the same rendering on all HMD and usual desktop play
      PFN_xrEnumerateColorSpacesFB xrEnumerateColorSpacesFB;
      OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrEnumerateColorSpacesFB", (PFN_xrVoidFunction*)&xrEnumerateColorSpacesFB), "Failed to get xrEnumerateColorSpacesFB.");
      PFN_xrSetColorSpaceFB xrSetColorSpaceFB;
      OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrSetColorSpaceFB", (PFN_xrVoidFunction*)&xrSetColorSpaceFB), "Failed to get xrSetColorSpaceFB.");
      uint32_t colorSpaceCount;
      xrEnumerateColorSpacesFB(m_session, 0, &colorSpaceCount, nullptr);
      XrColorSpaceFB* colorSpaces = new XrColorSpaceFB[colorSpaceCount];
      xrEnumerateColorSpacesFB(m_session, colorSpaceCount, &colorSpaceCount, colorSpaces);
      for (uint32_t i = 0; i < colorSpaceCount; i++)
      {
         if (colorSpaces[i] == XR_COLOR_SPACE_REC709_FB)
         {
            xrSetColorSpaceFB(m_session, XR_COLOR_SPACE_REC709_FB);
            break;
         }
      }
   }

   // Gets the View Configuration Types. The first call gets the count of the array that will be returned. The next call fills out the array.
   uint32_t viewConfigurationCount = 0;
   OPENXR_CHECK(xrEnumerateViewConfigurations(m_xrInstance, m_systemID, 0, &viewConfigurationCount, nullptr), "Failed to enumerate View Configurations.");
   m_viewConfigurations.resize(viewConfigurationCount);
   OPENXR_CHECK(xrEnumerateViewConfigurations(m_xrInstance, m_systemID, viewConfigurationCount, &viewConfigurationCount, m_viewConfigurations.data()), "Failed to enumerate View Configurations.");

   // Pick the first application supported View Configuration Type con supported by the hardware.
   for (const XrViewConfigurationType& viewConfiguration : m_applicationViewConfigurations)
   {
      if (std::ranges::find(m_viewConfigurations.begin(), m_viewConfigurations.end(), viewConfiguration) != m_viewConfigurations.end())
      {
         m_viewConfiguration = viewConfiguration;
         break;
      }
   }
   if (m_viewConfiguration == XR_VIEW_CONFIGURATION_TYPE_MAX_ENUM)
   {
      PLOGE << "Failed to find a view configuration type. Defaulting to XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO.";
      m_viewConfiguration = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
   }

   // Gets the View Configuration Views. The first call gets the count of the array that will be returned. The next call fills out the array.
   uint32_t viewConfigurationViewCount = 0;
   OPENXR_CHECK(xrEnumerateViewConfigurationViews(m_xrInstance, m_systemID, m_viewConfiguration, 0, &viewConfigurationViewCount, nullptr), "Failed to enumerate ViewConfiguration Views.");
   m_viewConfigurationViews.resize(viewConfigurationViewCount, { XR_TYPE_VIEW_CONFIGURATION_VIEW });
   OPENXR_CHECK(xrEnumerateViewConfigurationViews(m_xrInstance, m_systemID, m_viewConfiguration, viewConfigurationViewCount, &viewConfigurationViewCount, m_viewConfigurationViews.data()), "Failed to enumerate ViewConfiguration Views.");

   // Retrieves the available blend modes. The first call gets the count of the array that will be returned. The next call fills out the array.
   uint32_t environmentBlendModeCount = 0;
   OPENXR_CHECK(xrEnumerateEnvironmentBlendModes(m_xrInstance, m_systemID, m_viewConfiguration, 0, &environmentBlendModeCount, nullptr), "Failed to enumerate EnvironmentBlend Modes.");
   m_environmentBlendModes.resize(environmentBlendModeCount);
   OPENXR_CHECK(xrEnumerateEnvironmentBlendModes(m_xrInstance, m_systemID, m_viewConfiguration, environmentBlendModeCount, &environmentBlendModeCount, m_environmentBlendModes.data()), "Failed to enumerate EnvironmentBlend Modes.");
   #ifdef DEBUG
      for (const auto environmentBlendMode : m_environmentBlendModes)
      {
         static const char* blendModeNames[] = { "Opaque", "Additive", "Alpha" };
         PLOGD << "OpenXR supported blend mode: " << (1 <= environmentBlendMode && environmentBlendMode < 4 ? blendModeNames[environmentBlendMode - 1] : std::to_string(environmentBlendMode).c_str());
      }
   #endif
   // Pick the first application supported blend mode supported by the hardware.
   for (const XrEnvironmentBlendMode& environmentBlendMode : m_applicationEnvironmentBlendModes)
   {
      if (std::ranges::find(m_environmentBlendModes.begin(), m_environmentBlendModes.end(), environmentBlendMode) != m_environmentBlendModes.end())
      {
         m_environmentBlendMode = environmentBlendMode;
         break;
      }
   }
   if (m_environmentBlendMode == XR_ENVIRONMENT_BLEND_MODE_MAX_ENUM)
   {
      PLOGE << "Failed to find a compatible blend mode. Defaulting to XR_ENVIRONMENT_BLEND_MODE_OPAQUE.";
      m_environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
   }

   // Since we are using texture array rendering, we need target to be stereo views with the same setup
   assert(m_viewConfigurationViews.size() == 2);
   assert(m_viewConfigurationViews[0].recommendedImageRectWidth == m_viewConfigurationViews[1].recommendedImageRectWidth);
   assert(m_viewConfigurationViews[0].recommendedImageRectHeight == m_viewConfigurationViews[1].recommendedImageRectHeight);
   assert(m_viewConfigurationViews[0].recommendedSwapchainSampleCount == m_viewConfigurationViews[1].recommendedSwapchainSampleCount);

   // On PCVR, the swapchain is created at the runtime recommended resolution: super/down sampling is performed
   // internally through the full scene anti aliasing factor (scaling the render buffers), with the final image
   // resolved to the swapchain under VPX control. On standalone headsets, the compositor resamples the projection
   // layer every frame anyway, so apply the factor to the swapchain instead and avoid VPX's resample pass. Their
   // recommended size is also below the panel's (Steam Frame: 1728 for a 2160 panel), so the swapchain size bounds
   // the delivered detail. On Android, only the quest flavor initializes the OpenXR loader, so an Android XR session
   // is the embedded Quest player. On Linux ARM64, the XR headset VPX runs on is the Steam Frame (SteamVR on the headset).
#if defined(__linux__) && defined(__aarch64__)
   constexpr bool isStandaloneHeadset = true;
#else
   constexpr bool isStandaloneHeadset = g_isAndroid;
#endif
   const float swapchainScale = isStandaloneHeadset ? m_fullSceneAAFactor : 1.f;

   // Limit to OpenXR declared limits
   const uint32_t maxWidth = std::min(m_viewConfigurationViews[0].maxImageRectWidth, m_systemProperties.graphicsProperties.maxSwapchainImageWidth);
   const uint32_t maxHeight = std::min(m_viewConfigurationViews[0].maxImageRectHeight, m_systemProperties.graphicsProperties.maxSwapchainImageHeight);
   const SwapchainImageSize swapchainSize
      = SelectSwapchainImageSize(m_viewConfigurationViews[0].recommendedImageRectWidth, m_viewConfigurationViews[0].recommendedImageRectHeight, maxWidth, maxHeight, swapchainScale);
   m_eyeWidth = swapchainSize.width;
   m_eyeHeight = swapchainSize.height;
   m_fullSceneAAAppliedToSwapchain = isStandaloneHeadset && swapchainSize.isScaleApplied;
   if (!swapchainSize.isScaleApplied)
   {
      PLOGI << "Requested resolution exceeds OpenXR swapchain limits, defaulting to headset recommended resolution";
   }

   PLOGI << "Headset recommended resolution: " << m_viewConfigurationViews[0].recommendedImageRectWidth << 'x' << m_viewConfigurationViews[0].recommendedImageRectHeight;
   PLOGI << "Headset maximum resolution: " << m_viewConfigurationViews[0].maxImageRectWidth << 'x' << m_viewConfigurationViews[0].maxImageRectHeight;
   PLOGI << "Selected resolution: " << m_eyeWidth << 'x' << m_eyeHeight;

   // Create graphics backend early so GetGraphicContext() can provide Vulkan handles to BGFX
   #if BX_PLATFORM_WINDOWS || BX_PLATFORM_ANDROID || BX_PLATFORM_LINUX
   if (m_rendererType == bgfx::RendererType::Vulkan)
   {
      PLOGI << "Creating Vulkan backend for OpenXR (before BGFX initialization)";
      m_backend = std::make_unique<XRVulkanBackend>(m_xrInstance, m_systemID);
   }
   #endif
   #if BX_PLATFORM_OSX
   if (m_rendererType == bgfx::RendererType::Metal)
   {
      PLOGI << "Creating Metal backend for OpenXR (before BGFX initialization)";
      m_backend = std::make_unique<XRMetalBackend>(m_xrInstance, m_systemID);
   }
   #endif
   #if BX_PLATFORM_WINDOWS
   if (m_rendererType == bgfx::RendererType::Direct3D11)
   {
      PLOGI << "Creating DX11 backend for OpenXR (before BGFX initialization)";
      m_backend = std::make_unique<XRD3D11Backend>(m_xrInstance, m_systemID);
   }
   if (m_rendererType == bgfx::RendererType::Direct3D12)
   {
      PLOGI << "Creating DX12 backend for OpenXR (before BGFX initialization)";
      m_backend = std::make_unique<XRD3D12Backend>(m_xrInstance, m_systemID);
   }
   #endif

   assert(m_backend != nullptr);
}

void VRDevice::SetDisplayRefreshRateMode(int mode)
{
   m_displayRefreshRateMode = mode;
   if (m_sessionRunning)
      ApplyDisplayRefreshRate();
}

void VRDevice::ApplyDisplayRefreshRate()
{
   if (!m_displayRefreshRateExtensionSupported)
      return;
   static constexpr float rates[] = { 0.f, 72.f, 80.f, 90.f, 120.f };
   const float requested = rates[clamp(m_displayRefreshRateMode, 0, static_cast<int>(std::size(rates)) - 1)];
   float rate = 0.f;
   if (m_xrGetDisplayRefreshRateFB(m_session, &rate) == XR_SUCCESS && rate > 0.f && g_pplayer && g_pplayer->m_playfieldWnd)
      g_pplayer->m_playfieldWnd->SetRefreshRate(rate);
   if (requested > 0.f && requested != rate)
   {
      const XrResult result = m_xrRequestDisplayRefreshRateFB(m_session, requested);
      if (result != XR_SUCCESS)
      {
         PLOGW << "Headset refused refresh rate " << requested << " Hz (result: " << result << ')';
      }
   }
}

void VRDevice::UpdateSceneSize()
{
   // Evaluate scene size to be able to define a good far plane
   // Adjust near/far plane for each projected bounding box
   vector<Vertex3Ds> bounds;
   bounds.reserve(16);
   Vertex3Ds sceneMin(FLT_MAX, FLT_MAX, FLT_MAX);
   Vertex3Ds sceneMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
   bool hasBounds = false;
   for (IEditable* editable : g_pplayer->m_ptable->GetParts())
   {
      bool prevVisibility;
      Primitive* prim = editable->GetItemType() == ItemTypeEnum::eItemPrimitive ? static_cast<Primitive*>(editable) : nullptr;
      if (prim)
      {
         prevVisibility = prim->m_d.m_visible;
         prim->m_d.m_visible = true;
      }
      editable->GetBoundingVertices(bounds, nullptr);
      if (prim)
         prim->m_d.m_visible = prevVisibility;
      for (const auto& v : bounds)
      {
         sceneMin.x = min(sceneMin.x, v.x);
         sceneMin.y = min(sceneMin.y, v.y);
         sceneMin.z = min(sceneMin.z, v.z);
         sceneMax.x = max(sceneMax.x, v.x);
         sceneMax.y = max(sceneMax.y, v.y);
         sceneMax.z = max(sceneMax.z, v.z);
      }
      hasBounds |= !bounds.empty();
      bounds.clear();
   }
   m_sceneSize = hasBounds ? (sceneMax - sceneMin).Length() : 0.f;
}

void VRDevice::SetTable(const Settings& settings)
{
   m_tableOffset.y = settings.GetPlayerVR_TableOffsetY();
   m_tableOffset.z = settings.GetPlayerVR_TableOffsetZ();
   UpdateSceneSize();
   m_worldDirty = true;
}

void VRDevice::CreateSession()
{
   assert(m_xrInstance != XR_NULL_HANDLE);
   assert(m_systemID != XR_NULL_SYSTEM_ID);
   assert(m_session == XR_NULL_HANDLE);
   assert(m_backend != nullptr);

   m_visibilityMaskDirty = true;

   UpdateSceneSize();

   // Create an XrSessionCreateInfo structure.
   XrSessionCreateInfo sessionCI { XR_TYPE_SESSION_CREATE_INFO };
   sessionCI.next = m_backend->GetGraphicsBinding();
   sessionCI.createFlags = 0;
   sessionCI.systemId = m_systemID;
   OPENXR_CHECK(xrCreateSession(m_xrInstance, &sessionCI, &m_session), "Failed to create Session.");
   assert(m_session);

   // Initialize passthrough if supported (Meta Quest MR feature)
   if (m_passthroughExtensionSupported && g_pplayer && g_settingsService.GetActiveSettings().GetPlayerVR_UsePassthroughColor())
   {
      PFN_xrCreatePassthroughFB xrCreatePassthroughFB;
      OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrCreatePassthroughFB", (PFN_xrVoidFunction*)&xrCreatePassthroughFB), "Failed to get xrCreatePassthroughFB.");

      XrPassthroughCreateInfoFB passthroughCI { XR_TYPE_PASSTHROUGH_CREATE_INFO_FB };
      passthroughCI.flags = XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB;
      OPENXR_CHECK(xrCreatePassthroughFB(m_session, &passthroughCI, &m_passthrough), "Failed to create passthrough.");

      PFN_xrCreatePassthroughLayerFB xrCreatePassthroughLayerFB;
      OPENXR_CHECK(xrGetInstanceProcAddr(m_xrInstance, "xrCreatePassthroughLayerFB", (PFN_xrVoidFunction*)&xrCreatePassthroughLayerFB), "Failed to get xrCreatePassthroughLayerFB.");

      XrPassthroughLayerCreateInfoFB passthroughLayerCI { XR_TYPE_PASSTHROUGH_LAYER_CREATE_INFO_FB };
      passthroughLayerCI.passthrough = m_passthrough;
      passthroughLayerCI.purpose = XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB;
      passthroughLayerCI.flags = XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB;
      OPENXR_CHECK(xrCreatePassthroughLayerFB(m_session, &passthroughLayerCI, &m_passthroughLayer), "Failed to create passthrough layer.");

      m_passthroughEnabled = true;
      PLOGI << "Meta Quest passthrough initialized successfully";
   }

   // Fill out an XrReferenceSpaceCreateInfo structure and create a reference XrSpace, specifying an identity pose as the origin and a stage space, defaulting to a local space.
   uint32_t referenceSpaceCount;
   xrEnumerateReferenceSpaces(m_session, 0, &referenceSpaceCount, nullptr);
   XrReferenceSpaceType* referenceSpaces = new XrReferenceSpaceType[referenceSpaceCount];
   xrEnumerateReferenceSpaces(m_session, referenceSpaceCount, &referenceSpaceCount, referenceSpaces);
   XrReferenceSpaceCreateInfo referenceSpaceCI { XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
   bool viewSpaceSupported = false;
   for (uint32_t i = 0; i < referenceSpaceCount; i++)
      if (referenceSpaces[i] == XR_REFERENCE_SPACE_TYPE_STAGE)
         referenceSpaceCI.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE;
      else if ((referenceSpaces[i] == XR_REFERENCE_SPACE_TYPE_LOCAL) && (referenceSpaceCI.referenceSpaceType != XR_REFERENCE_SPACE_TYPE_STAGE))
         referenceSpaceCI.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
      else if (referenceSpaces[i] == XR_REFERENCE_SPACE_TYPE_VIEW)
         viewSpaceSupported = true;
   referenceSpaceCI.poseInReferenceSpace = { { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
   OPENXR_CHECK(xrCreateReferenceSpace(m_session, &referenceSpaceCI, &m_referenceSpace), "Failed to create ReferenceSpace.");
   delete[] referenceSpaces;
   if (viewSpaceSupported)
   {
      referenceSpaceCI.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
      OPENXR_CHECK(xrCreateReferenceSpace(m_session, &referenceSpaceCI, &m_viewSpace), "Failed to create View Space.");
   }

   // Get the supported swapchain formats as an array of int64_t and ordered by runtime preference.
   uint32_t formatCount = 0;
   OPENXR_CHECK(xrEnumerateSwapchainFormats(m_session, 0, &formatCount, nullptr), "Failed to enumerate Swapchain Formats");
   std::vector<int64_t> formats(formatCount);
   OPENXR_CHECK(xrEnumerateSwapchainFormats(m_session, formatCount, &formatCount, formats.data()), "Failed to enumerate Swapchain Formats");
   if (m_backend->SelectDepthSwapchainFormat(formats) == 0)
   {
      PLOGE << "Failed to find depth format for Swapchain." ;
      assert(false);
   }

   for (int i = 0; i < 2; i++)
   {
      SwapchainInfo& swapchain = i == 0 ? m_colorSwapchainInfo : m_depthSwapchainInfo;
      swapchain.backendFormat = i == 0 ? m_backend->SelectColorSwapchainFormat(formats) : m_backend->SelectDepthSwapchainFormat(formats);
      swapchain.width = m_eyeWidth;
      swapchain.height = m_eyeHeight;
      swapchain.arraySize = static_cast<uint32_t>(m_viewConfigurationViews.size());

      XrSwapchainCreateInfo swapchainCreateInfo { XR_TYPE_SWAPCHAIN_CREATE_INFO };
      swapchainCreateInfo.arraySize = swapchain.arraySize;
      swapchainCreateInfo.format = swapchain.backendFormat;
      swapchainCreateInfo.width = swapchain.width;
      swapchainCreateInfo.height = swapchain.height;
      swapchainCreateInfo.mipCount = 1;
      swapchainCreateInfo.faceCount = 1;
      swapchainCreateInfo.sampleCount = m_viewConfigurationViews[0].recommendedSwapchainSampleCount;
      swapchainCreateInfo.createFlags = 0;
      swapchainCreateInfo.usageFlags = XR_SWAPCHAIN_USAGE_SAMPLED_BIT
         | (i == 0 ? (XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT) : (XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT));
      #if BX_PLATFORM_OSX
      swapchainCreateInfo.usageFlags &= ~XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT;
      #endif
      OPENXR_CHECK(xrCreateSwapchain(m_session, &swapchainCreateInfo, &swapchain.swapchain), "Failed to create Swapchain");
      if (i == 0)
      {
         // The first runtime format we support is used: a non sRGB one stores the linear output as is in 8 bits, losing most dark shades
         string runtimeFormats;
         for (const int64_t format : formats)
            runtimeFormats += (runtimeFormats.empty() ? "" : ", ") + std::to_string(format);
         PLOGI << "OpenXR color swapchain format: " << swapchain.backendFormat << (m_backend->IsSRGBColorSwapchainFormat(swapchain.backendFormat) ? " (sRGB)" : " (linear, not sRGB)")
               << ", runtime formats in preference order: " << runtimeFormats;
      }

      uint32_t swapchainImageCount;
      OPENXR_CHECK(xrEnumerateSwapchainImages(swapchain.swapchain, 0, &swapchainImageCount, nullptr), "Failed to enumerate Swapchain Images.");
      XrSwapchainImageBaseHeader* swapchainImages = m_backend->AllocateSwapchainImageData(swapchain.swapchain, i == 0 ? SwapchainType::COLOR : SwapchainType::DEPTH, swapchainImageCount);
      OPENXR_CHECK(xrEnumerateSwapchainImages(swapchain.swapchain, swapchainImageCount, &swapchainImageCount, swapchainImages), "Failed to enumerate Swapchain Images.");
      m_backend->CreateImageViews(swapchain);
   }
   m_swapchainRenderTargets.resize(m_colorSwapchainInfo.imageViews.size() * m_depthSwapchainInfo.imageViews.size());

   // The LiveUI renders to a dedicated offscreen surface, drawn inside the scene as a world-space quad (created lazily
   // in RenderFrame). 16:9 surface matching the desktop UI layout (the quad keeps the same ratio), sized from the eye
   // resolution for text sharpness
   m_uiSurfaceWidth = std::max(m_eyeWidth, 1280u);
   m_uiSurfaceHeight = m_uiSurfaceWidth * 9u / 16u;

   auto inputHandler = std::make_unique<XRInputHandler>(g_pplayer->m_pininput, m_xrInstance, m_session);
   XrAction leftPoseAction = inputHandler->GetAction("/user/hand/left/input/grip/pose");
   if (leftPoseAction != XR_NULL_HANDLE)
   {
      XrActionSpaceCreateInfo actionSpaceInfo { XR_TYPE_ACTION_SPACE_CREATE_INFO };
      actionSpaceInfo.action = leftPoseAction;
      actionSpaceInfo.poseInActionSpace = { { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
      OPENXR_CHECK(xrCreateActionSpace(m_session, &actionSpaceInfo, &m_leftControllerSpace), "Failed to create Left Controller Action Space.");
   }
   XrAction rightPoseAction = inputHandler->GetAction("/user/hand/right/input/grip/pose");
   if (rightPoseAction != XR_NULL_HANDLE)
   {
      XrActionSpaceCreateInfo actionSpaceInfo { XR_TYPE_ACTION_SPACE_CREATE_INFO };
      actionSpaceInfo.action = rightPoseAction;
      actionSpaceInfo.poseInActionSpace = { { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
      OPENXR_CHECK(xrCreateActionSpace(m_session, &actionSpaceInfo, &m_rightControllerSpace), "Failed to create Right Controller Action Space.");
   }
   // Aim poses drive the controller pointer against the view-locked UI quad layer
   XrAction leftAimAction = inputHandler->GetAction("/user/hand/left/input/aim/pose");
   if (leftAimAction != XR_NULL_HANDLE)
   {
      XrActionSpaceCreateInfo actionSpaceInfo { XR_TYPE_ACTION_SPACE_CREATE_INFO };
      actionSpaceInfo.action = leftAimAction;
      actionSpaceInfo.poseInActionSpace = { { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
      OPENXR_CHECK(xrCreateActionSpace(m_session, &actionSpaceInfo, &m_leftAimSpace), "Failed to create Left Controller Aim Space.");
   }
   XrAction rightAimAction = inputHandler->GetAction("/user/hand/right/input/aim/pose");
   if (rightAimAction != XR_NULL_HANDLE)
   {
      XrActionSpaceCreateInfo actionSpaceInfo { XR_TYPE_ACTION_SPACE_CREATE_INFO };
      actionSpaceInfo.action = rightAimAction;
      actionSpaceInfo.poseInActionSpace = { { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
      OPENXR_CHECK(xrCreateActionSpace(m_session, &actionSpaceInfo, &m_rightAimSpace), "Failed to create Right Controller Aim Space.");
   }
   m_xrInputHandler = inputHandler.get();
   g_pplayer->m_pininput.AddInputHandler(std::move(inputHandler));
}

void VRDevice::ReleaseSession()
{
   assert(m_session);

   g_pplayer->m_pininput.RemoveInputHandler(m_xrInputHandler);
   m_xrInputHandler = nullptr;

   // Destroy the swapchian render targets, and color/depth image views
   m_swapchainRenderTargets.clear();
   for (const auto& imageView : m_colorSwapchainInfo.imageViews)
      bgfx::destroy(imageView);
   for (const auto& imageView : m_depthSwapchainInfo.imageViews)
      bgfx::destroy(imageView);

   // Process BGFX resource destruction before XR resource destruction
   bgfx::frame(BGFX_FRAME_FLUSH);
   if (g_pplayer->m_renderer && g_pplayer->m_renderer->m_renderDevice)
      g_pplayer->m_renderer->m_renderDevice->InvalidateUniformCache();

   // Free the Swapchain Image Data.
   if (m_colorSwapchainInfo.swapchain)
      m_backend->FreeSwapchainImageData(m_colorSwapchainInfo.swapchain);
   if (m_depthSwapchainInfo.swapchain)
      m_backend->FreeSwapchainImageData(m_depthSwapchainInfo.swapchain);

   // Destroy the swapchains.
   if (m_colorSwapchainInfo.swapchain)
      OPENXR_CHECK(xrDestroySwapchain(m_colorSwapchainInfo.swapchain), "Failed to destroy Color Swapchain");
   if (m_depthSwapchainInfo.swapchain)
      OPENXR_CHECK(xrDestroySwapchain(m_depthSwapchainInfo.swapchain), "Failed to destroy Depth Swapchain");
   m_colorSwapchainInfo.swapchain = XR_NULL_HANDLE;
   m_colorSwapchainInfo.imageViews.clear();
   m_depthSwapchainInfo.swapchain = XR_NULL_HANDLE;
   m_depthSwapchainInfo.imageViews.clear();

   DiscardVisibilityMask();
}

void VRDevice::PollEvents()
{
   assert(m_session);

   // Poll OpenXR for a new event.
   XrEventDataBuffer eventData { XR_TYPE_EVENT_DATA_BUFFER };
   auto XrPollEvents = [&]() -> bool
   {
      eventData = { XR_TYPE_EVENT_DATA_BUFFER };
      return xrPollEvent(m_xrInstance, &eventData) == XR_SUCCESS;
   };

   while (XrPollEvents())
   {
      switch (eventData.type)
      {
      // Log the number of lost events from the runtime.
      case XR_TYPE_EVENT_DATA_EVENTS_LOST:
      {
         XrEventDataEventsLost* eventsLost = reinterpret_cast<XrEventDataEventsLost*>(&eventData);
         PLOGI << "OPENXR: Events Lost: " << eventsLost->lostEventCount;
         break;
      }
      // Log that an instance loss is pending and shutdown the application.
      case XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING:
      {
         XrEventDataInstanceLossPending* instanceLossPending = reinterpret_cast<XrEventDataInstanceLossPending*>(&eventData);
         PLOGI << "OPENXR: Instance Loss Pending at: " << instanceLossPending->lossTime;
         m_sessionRunning = false;
         m_applicationRunning = false;
         break;
      }
      // Log that the interaction profile has changed.
      case XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED:
      {
         XrEventDataInteractionProfileChanged* interactionProfileChanged = reinterpret_cast<XrEventDataInteractionProfileChanged*>(&eventData);
         PLOGI << "OPENXR: Interaction Profile changed for Session: " << interactionProfileChanged->session;
         if (interactionProfileChanged->session != m_session)
         {
            PLOGI << "XrEventDataInteractionProfileChanged for unknown Session";
            break;
         }
         break;
      }
      // Log that there's a reference space change pending.
      case XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING:
      {
         XrEventDataReferenceSpaceChangePending* referenceSpaceChangePending = reinterpret_cast<XrEventDataReferenceSpaceChangePending*>(&eventData);
         PLOGI << "OPENXR: Reference Space Change pending for Session: " << referenceSpaceChangePending->session;
         if (referenceSpaceChangePending->session != m_session)
         {
            PLOGI << "XrEventDataReferenceSpaceChangePending for unknown Session";
            break;
         }
         break;
      }
      case XR_TYPE_EVENT_DATA_DISPLAY_REFRESH_RATE_CHANGED_FB:
      {
         const XrEventDataDisplayRefreshRateChangedFB* refreshRateChanged = reinterpret_cast<XrEventDataDisplayRefreshRateChangedFB*>(&eventData);
         PLOGI << "OPENXR: Headset refresh rate changed from " << refreshRateChanged->fromDisplayRefreshRate << " Hz to " << refreshRateChanged->toDisplayRefreshRate << " Hz";
         if (g_pplayer && g_pplayer->m_playfieldWnd)
            g_pplayer->m_playfieldWnd->SetRefreshRate(refreshRateChanged->toDisplayRefreshRate);
         break;
      }
      // Session State changes:
      case XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED:
      {
         XrEventDataSessionStateChanged* sessionStateChanged = reinterpret_cast<XrEventDataSessionStateChanged*>(&eventData);
         if (sessionStateChanged->session != m_session)
         {
            PLOGI << "XrEventDataSessionStateChanged for unknown Session";
            break;
         }

         if (sessionStateChanged->state == XR_SESSION_STATE_READY)
         {
            // SessionState is ready. Begin the XrSession using the XrViewConfigurationType.
            XrSessionBeginInfo sessionBeginInfo { XR_TYPE_SESSION_BEGIN_INFO };
            sessionBeginInfo.primaryViewConfigurationType = m_viewConfiguration;
            OPENXR_CHECK(xrBeginSession(m_session, &sessionBeginInfo), "Failed to begin Session.");
            m_sessionRunning = true;
            ApplyDisplayRefreshRate();
         }
         if (sessionStateChanged->state == XR_SESSION_STATE_STOPPING)
         {
            // SessionState is stopping. End the XrSession.
            OPENXR_CHECK(xrEndSession(m_session), "Failed to end Session.");
            m_sessionRunning = false;
         }
         if (sessionStateChanged->state == XR_SESSION_STATE_EXITING)
         {
            // SessionState is exiting. Exit the application.
            m_sessionRunning = false;
            m_applicationRunning = false;
         }
         if (sessionStateChanged->state == XR_SESSION_STATE_LOSS_PENDING)
         {
            // SessionState is loss pending. Exit the application.
            // It's possible to try a reestablish an XrInstance and XrSession, but we will simply exit here.
            m_sessionRunning = false;
            m_applicationRunning = false;
         }
         // Store state for reference across the application.
         m_sessionState = sessionStateChanged->state;
         break;
      }
      // Visibility mask changed
      case XR_TYPE_EVENT_DATA_VISIBILITY_MASK_CHANGED_KHR:
      {
         m_visibilityMaskDirty = true;
         break;
      }
      default:
      {
         break;
      }
      }
   }
}

void VRDevice::UpdateVisibilityMask(RenderDevice* rd)
{
   assert(m_session);

   if (m_visibilityMaskExtensionSupported && m_visibilityMaskDirty)
   {
      DiscardVisibilityMask();
      uint32_t indexCount = 0, vertexCount = 0, maxVertexCount = 0;
      for (size_t view = 0; view < m_viewConfigurationViews.size(); view++)
      {
         XrVisibilityMaskKHR visibilityMask { XR_TYPE_VISIBILITY_MASK_KHR };
         xrGetVisibilityMaskKHR(m_session, m_viewConfiguration, (uint32_t)view, XR_VISIBILITY_MASK_TYPE_HIDDEN_TRIANGLE_MESH_KHR, &visibilityMask);
         indexCount += visibilityMask.indexCountOutput;
         vertexCount += visibilityMask.vertexCountOutput;
         maxVertexCount = max(maxVertexCount, visibilityMask.vertexCountOutput);
      }
      if ((indexCount > 0) && (vertexCount > 0))
      {
         std::shared_ptr<IndexBuffer> indexBuffer = std::make_shared<IndexBuffer>(rd, indexCount, false, IndexBuffer::FMT_INDEX32);
         std::shared_ptr<VertexBuffer> vertexBuffer = std::make_shared<VertexBuffer>(rd, vertexCount);
         XrVector2f* const vert2d = new XrVector2f[maxVertexCount];
         uint32_t* indices;
         indexBuffer->Lock(indices);
         Vertex3D_NoTex2* vertices;
         vertexBuffer->Lock(vertices);
         uint32_t vertexOffset = 0;
         for (size_t view = 0; view < m_viewConfigurationViews.size(); view++)
         {
            XrVisibilityMaskKHR visibilityMask { XR_TYPE_VISIBILITY_MASK_KHR };
            xrGetVisibilityMaskKHR(m_session, m_viewConfiguration, (uint32_t)view, XR_VISIBILITY_MASK_TYPE_HIDDEN_TRIANGLE_MESH_KHR, &visibilityMask);
            visibilityMask.indexCapacityInput = visibilityMask.indexCountOutput;
            visibilityMask.vertexCapacityInput = visibilityMask.vertexCountOutput;
            visibilityMask.vertices = vert2d;
            visibilityMask.indices = indices;
            xrGetVisibilityMaskKHR(m_session, m_viewConfiguration, (uint32_t)view, XR_VISIBILITY_MASK_TYPE_HIDDEN_TRIANGLE_MESH_KHR, &visibilityMask);
            for (uint32_t i = 0; i < visibilityMask.vertexCountOutput; i++)
            {
               vertices->x = vert2d[i].x;
               vertices->y = vert2d[i].y;
               vertices->z = -1.f;
               vertices->nx = static_cast<float>(view);
               vertices->ny = 0.f;
               vertices->nz = 0.f;
               vertices->tu = 0.f;
               vertices->tv = 0.f;
               vertices++;
            }
            for (uint32_t i = 0; i < visibilityMask.indexCountOutput; i++)
            {
               (*indices) += vertexOffset;
               indices++;
            }
            vertexOffset += visibilityMask.vertexCountOutput;
         }
         indexBuffer->Unlock();
         vertexBuffer->Unlock();
         delete[] vert2d;
         m_visibilityMask = std::make_shared<MeshBuffer>("VisibilityMask"s, vertexBuffer, indexBuffer, true);
         m_visibilityMaskDirty = false;
         PLOGI << "Headset visibility mask acquired";
      }
      else
      {
         m_visibilityMask = nullptr; 
         m_visibilityMaskDirty = false;
         PLOGI << "Headset visibility mask defined to none (empty mask returned by headset)";
      }
   }
}

XrPosef VRDevice::ComputeUILayerPose(const XrPosef& headPose)
{
   const bx::Quaternion measuredHeadRot = bx::normalize(bx::Quaternion { headPose.orientation.x, headPose.orientation.y, headPose.orientation.z, headPose.orientation.w });
   const bx::Vec3 forward = bx::normalize(bx::mul(bx::Vec3 { 0.f, 0.f, -1.f }, measuredHeadRot));
   const float horizontalLength = sqrtf(forward.x * forward.x + forward.z * forward.z);
   const float yaw = horizontalLength > 1e-6f ? atan2f(-forward.x, -forward.z) : 0.f;
   const bx::Quaternion headRot = bx::rotateY(yaw);
   const bx::Vec3 headPos { headPose.position.x, headPose.position.y, headPose.position.z };
   const float halfHeight = 0.5f * kUILayerHeight;
   const bx::Quaternion tiltRot = bx::rotateX(-bx::toRad(kUILayerExtraTiltDeg));
   const bx::Vec3 centerOffset = bx::add(bx::Vec3 { 0.f, -kUILayerBottomDrop, -kUILayerBottomDistance }, bx::mul(bx::Vec3 { 0.f, halfHeight, 0.f }, tiltRot));
   const bx::Vec3 quadOffset = bx::mul(centerOffset, headRot);
   const bx::Quaternion quadRot = bx::mul(headRot, tiltRot);
   XrPosef pose;
   pose.position = { headPos.x + quadOffset.x, headPos.y + quadOffset.y, headPos.z + quadOffset.z };
   pose.orientation = { quadRot.x, quadRot.y, quadRot.z, quadRot.w };
   return pose;
}

bool VRDevice::ComputeUILayerGeometryFromControllers(const XrVector3f& leftControllerPos, const XrVector3f& rightControllerPos, UILayerGeometry& geometry)
{
   const auto isFinite = [](const XrVector3f& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
   if (!isFinite(leftControllerPos) || !isFinite(rightControllerPos))
      return false;

   const float dx = rightControllerPos.x - leftControllerPos.x;
   const float dz = rightControllerPos.z - leftControllerPos.z;
   const float widthSq = dx * dx + dz * dz;
   constexpr float minHorizontalSpanSquared = 1e-4f; // Reject degenerate geometry below roughly 1cm without imposing a user-visible size clamp
   if (widthSq < minHorizontalSpanSquared)
      return false;

   UILayerGeometry result;
   result.width = sqrtf(widthSq);
   result.height = result.width * (kUILayerHeight / kUILayerWidth);
   const float axisX = dx / result.width;
   const float axisZ = dz / result.width;
   const float yaw = atan2f(-axisZ, axisX);
   const bx::Quaternion orientation = bx::rotateY(yaw);
   result.pose.orientation = { orientation.x, orientation.y, orientation.z, orientation.w };

   // The controller span defines the bottom edge direction and width. Place that edge slightly above the
   // controllers and away from the viewer (the panel normal points back toward the viewer) so that the panel
   // floats in front of the hands instead of intersecting them.
   const bx::Vec3 panelNormal = bx::mul(bx::Vec3 { 0.f, 0.f, 1.f }, orientation);
   const bx::Vec3 bottomCenter = bx::mad(panelNormal, -kUILayerControllerAwayDistance,
      bx::Vec3 { 0.5f * (leftControllerPos.x + rightControllerPos.x), 0.5f * (leftControllerPos.y + rightControllerPos.y) + kUILayerControllerBottomLift,
         0.5f * (leftControllerPos.z + rightControllerPos.z) });
   result.pose.position = { bottomCenter.x, bottomCenter.y + 0.5f * result.height, bottomCenter.z };
   geometry = result;
   return true;
}

XrPosef VRDevice::TranslateUILayerPose(const XrPosef& pose, float rightMeters, float frontMeters, float upMeters)
{
   const bx::Quaternion rotation { pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w };
   const bx::Vec3 xAxis = bx::mul(bx::Vec3 { 1.f, 0.f, 0.f }, rotation);
   const bx::Vec3 yAxis = bx::mul(bx::Vec3 { 0.f, 1.f, 0.f }, rotation);
   const bx::Vec3 normal = bx::mul(bx::Vec3 { 0.f, 0.f, 1.f }, rotation);
   XrPosef translated = pose;
   translated.position.x += xAxis.x * rightMeters + normal.x * frontMeters + yAxis.x * upMeters;
   translated.position.y += xAxis.y * rightMeters + normal.y * frontMeters + yAxis.y * upMeters;
   translated.position.z += xAxis.z * rightMeters + normal.z * frontMeters + yAxis.z * upMeters;
   return translated;
}

// Resolves the pose of the UI quad (anchored in the tracking space while
// interactive, head locked otherwise), converts its corners to scene
// coordinates for in-scene rendering, and raycasts the controller aim poses
// against it, filling m_uiPointer. Called on the render thread once the head
// pose is located; the result is consumed on the logic thread for mouse
// emulation and for rendering the pointer ray in the scene.
void VRDevice::UpdateUIPointer(XrTime predictedDisplayTime, float vpuToWorldScale)
{
   // Filled locally then published at once on every exit path: the logic thread reads them concurrently (GetUIPointer, GetUIQuadScene)
   UIPointer pointer;
   Vertex3Ds quadScene[4] {};
   bool quadSceneValid = false;
   struct Publish
   {
      VRDevice* device;
      UIPointer& pointer;
      const Vertex3Ds (&quadScene)[4];
      const bool& quadSceneValid;
      ~Publish()
      {
         const std::lock_guard lock(device->m_uiPointerMutex);
         device->m_uiPointer = pointer;
         for (int i = 0; i < 4; i++)
            device->m_uiQuadScene[i] = quadScene[i];
         device->m_uiQuadSceneValid = quadSceneValid;
      }
   } publish { this, pointer, quadScene, quadSceneValid };

   // Consume input-thread adjustment requests on every frame, including early-out frames, so that
   // movements requested while the UI is being hidden do not leak into its next appearance
   float pendingRightCm;
   float pendingFrontCm;
   float pendingUpCm;
   {
      const std::lock_guard lock(m_uiLayerAdjustmentMutex);
      pendingRightCm = m_pendingUILayerOffsetRightCm;
      pendingFrontCm = m_pendingUILayerOffsetFrontCm;
      pendingUpCm = m_pendingUILayerOffsetUpCm;
      m_pendingUILayerOffsetRightCm = 0.f;
      m_pendingUILayerOffsetFrontCm = 0.f;
      m_pendingUILayerOffsetUpCm = 0.f;
   }
   const bool uiLayerInteractive = m_uiLayerInteractive.load();
   if (!m_showUILayer || m_viewSpace == XR_NULL_HANDLE || m_referenceSpace == XR_NULL_HANDLE)
      return;

   // Resolve where the quad would be if it followed the head yaw only: bottom edge in front of and below the viewer,
   // upright with its horizontal edges parallel to the ground, without following the view pitch or roll.
   const auto locateHeadLockedQuadPose = [this, predictedDisplayTime](XrPosef& pose)
   {
      XrSpaceLocation headLocation { XR_TYPE_SPACE_LOCATION };
      if (xrLocateSpace(m_viewSpace, m_referenceSpace, predictedDisplayTime, &headLocation) != XR_SUCCESS
         || (headLocation.locationFlags & (XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
            != (XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
         return false;
      pose = ComputeUILayerPose(headLocation.pose);
      return true;
   };

   if (!uiLayerInteractive)
   {
      m_uiLayerPoseValid = false;
      m_uiLayerWidth = kUILayerWidth;
      m_uiLayerHeight = kUILayerHeight;
   }

   // The UI quad is anchored in the tracking space when it becomes interactive: placed in
   // front of the user's head on first show or recenter, then room locked except for explicit
   // user repositioning (a fixed surface is far easier to point at than a head-locked one)
   if (uiLayerInteractive && (m_uiLayerReanchor.exchange(false) || !m_uiLayerPoseValid))
   {
      m_uiLayerPoseValid = locateHeadLockedQuadPose(m_uiLayerPose);
      if (m_uiLayerPoseValid)
      {
         m_uiLayerWidth = kUILayerWidth;
         m_uiLayerHeight = kUILayerHeight;
      }
   }

   // While controller positioning is active, it continuously owns the interactive panel geometry:
   // the controller grip positions horizontally define its bottom edge direction and width, placed slightly
   // above the controllers and away from the viewer, and it stays upright. Manual nudges are discarded in this mode, as they are for table positioning.
   if (uiLayerInteractive && m_controllerRecenterEnabled.load())
   {
      const auto locateControllerPosition = [this, predictedDisplayTime](XrSpace space, XrVector3f& position)
      {
         if (space == XR_NULL_HANDLE)
            return false;
         XrSpaceLocation location { XR_TYPE_SPACE_LOCATION };
         if (xrLocateSpace(space, m_referenceSpace, predictedDisplayTime, &location) != XR_SUCCESS || !(location.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT))
            return false;
         position = location.pose.position;
         return true;
      };
      XrVector3f leftControllerPos {};
      XrVector3f rightControllerPos {};
      UILayerGeometry controllerGeometry;
      if (locateControllerPosition(m_leftControllerSpace, leftControllerPos) && locateControllerPosition(m_rightControllerSpace, rightControllerPos)
         && ComputeUILayerGeometryFromControllers(leftControllerPos, rightControllerPos, controllerGeometry))
      {
         m_uiLayerPose = controllerGeometry.pose;
         m_uiLayerWidth = controllerGeometry.width;
         m_uiLayerHeight = controllerGeometry.height;
         m_uiLayerPoseValid = true;
      }
   }
   else if (uiLayerInteractive && m_uiLayerPoseValid && (pendingRightCm != 0.f || pendingFrontCm != 0.f || pendingUpCm != 0.f))
   {
      m_uiLayerPose = TranslateUILayerPose(m_uiLayerPose, pendingRightCm / 100.f, pendingFrontCm / 100.f, pendingUpCm / 100.f);
   }

   // Resolve the quad pose in reference space: room locked from the anchored pose while
   // interactive, head locked (a fixed offset in front of the view) otherwise
   XrPosef quadPose;
   float quadWidth = kUILayerWidth;
   float quadHeight = kUILayerHeight;
   if (uiLayerInteractive && m_uiLayerPoseValid)
   {
      quadPose = m_uiLayerPose;
      quadWidth = m_uiLayerWidth;
      quadHeight = m_uiLayerHeight;
   }
   else if (!locateHeadLockedQuadPose(quadPose))
   {
      return;
   }

   // Quad frame in reference space (meters)
   const bx::Quaternion quadRot { quadPose.orientation.x, quadPose.orientation.y, quadPose.orientation.z, quadPose.orientation.w };
   const bx::Vec3 quadCenter { quadPose.position.x, quadPose.position.y, quadPose.position.z };
   const bx::Vec3 quadXAxis = bx::mul(bx::Vec3 { 1.f, 0.f, 0.f }, quadRot);
   const bx::Vec3 quadYAxis = bx::mul(bx::Vec3 { 0.f, 1.f, 0.f }, quadRot);
   const bx::Vec3 quadNormal = bx::mul(bx::Vec3 { 0.f, 0.f, 1.f }, quadRot);

   // Quad corners in scene coordinates (VPU) for drawing the UI draw list inside
   // the stereo projection: reference-space meters to scene units through the
   // playfield space transform inverse (same mapping as the pointer ray below)
   const SceneLayout::SpaceTransform& space = g_pplayer->m_ptable->GetSceneLayout().GetSpaceTransform(VPX::SpaceReference::Playfield);
   const Matrix3D refToScene = Matrix3D::MatrixScale(1.f / vpuToWorldScale) * Matrix3D::MatrixInverse(space.m_transform);
   const bx::Vec3 corners[4] = { //
      bx::mad(quadXAxis, -0.5f * quadWidth, bx::mad(quadYAxis, 0.5f * quadHeight, quadCenter)), // Top left
      bx::mad(quadXAxis, 0.5f * quadWidth, bx::mad(quadYAxis, 0.5f * quadHeight, quadCenter)), // Top right
      bx::mad(quadXAxis, -0.5f * quadWidth, bx::mad(quadYAxis, -0.5f * quadHeight, quadCenter)), // Bottom left
      bx::mad(quadXAxis, 0.5f * quadWidth, bx::mad(quadYAxis, -0.5f * quadHeight, quadCenter))
   }; // Bottom right
   for (int i = 0; i < 4; i++)
      quadScene[i] = refToScene * Vertex3Ds(corners[i].x, corners[i].y, corners[i].z);
   quadSceneValid = true;

   // The pointer raycast only runs while the UI is interactive (InGame UI opened and anchored)
   if (!uiLayerInteractive || !m_uiLayerPoseValid)
      return;

   struct HandPointer
   {
      XrPosef pose {};
      float hit[3] { 0.f, 0.f, 0.f };
      float u = 0.f, v = 0.f;
      bool valid = false;
      bool onQuad = false;
   };
   const auto locateHand = [this, predictedDisplayTime, &quadCenter, &quadXAxis, &quadYAxis, &quadNormal, &quadWidth, &quadHeight](XrSpace space)
   {
      HandPointer hand;
      if (space == XR_NULL_HANDLE)
         return hand;
      XrSpaceLocation location { XR_TYPE_SPACE_LOCATION };
      if (xrLocateSpace(space, m_referenceSpace, predictedDisplayTime, &location) != XR_SUCCESS)
         return hand;
      if ((location.locationFlags & (XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
         != (XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
         return hand;
      hand.pose = location.pose;
      // The aim forward axis is -Z in the aim pose's local space
      const bx::Vec3 dir
         = bx::mul(bx::Vec3 { 0.f, 0.f, -1.f }, bx::Quaternion { location.pose.orientation.x, location.pose.orientation.y, location.pose.orientation.z, location.pose.orientation.w });
      const float denom = bx::dot(dir, quadNormal);
      if (denom >= -1e-5f)
         return hand; // The ray does not head toward the quad plane (parallel or away)
      const bx::Vec3 origin { location.pose.position.x, location.pose.position.y, location.pose.position.z };
      const float t = bx::dot(bx::sub(quadCenter, origin), quadNormal) / denom;
      if (t <= 0.f)
         return hand; // The quad plane is behind the controller
      const bx::Vec3 hit = bx::mad(dir, t, origin);
      hand.hit[0] = hit.x;
      hand.hit[1] = hit.y;
      hand.hit[2] = hit.z;
      const bx::Vec3 rel = bx::sub(hit, quadCenter);
      hand.u = bx::dot(rel, quadXAxis) / quadWidth + 0.5f;
      hand.v = 0.5f - bx::dot(rel, quadYAxis) / quadHeight;
      hand.valid = true;
      hand.onQuad = hand.u >= 0.f && hand.u <= 1.f && hand.v >= 0.f && hand.v <= 1.f;
      return hand;
   };

   // Prefer a hand actually pointing at the quad, the right hand first otherwise
   const HandPointer hands[2] = { locateHand(m_rightAimSpace), locateHand(m_leftAimSpace) };
   const int hand = hands[0].onQuad ? 0 : hands[1].onQuad ? 1 : hands[0].valid ? 0 : hands[1].valid ? 1 : -1;
   if (hand < 0)
      return;

   const HandPointer& p = hands[hand];
   pointer.valid = true;
   pointer.onQuad = p.onQuad;
   pointer.origin[0] = p.pose.position.x;
   pointer.origin[1] = p.pose.position.y;
   pointer.origin[2] = p.pose.position.z;
   memcpy(pointer.hit, p.hit, sizeof(p.hit));
   pointer.u = p.u;
   pointer.v = p.v;
   pointer.hand = hand;

   // Click: the trigger click where the runtime binds it, else the analog trigger value (e.g. Oculus Touch has no
   // trigger/click), else the select click (khr/simple_controller)
   if (m_xrInputHandler != nullptr)
   {
      const string handPath = hand == 0 ? "/user/hand/right/input/"s : "/user/hand/left/input/"s;
      const auto getBool = [this, &handPath](const char* input, bool& value)
      {
         const XrAction action = m_xrInputHandler->GetAction(handPath + input);
         if (action == XR_NULL_HANDLE)
            return false;
         const XrActionStateGetInfo getInfo { XR_TYPE_ACTION_STATE_GET_INFO, nullptr, action };
         XrActionStateBoolean state { XR_TYPE_ACTION_STATE_BOOLEAN };
         if (xrGetActionStateBoolean(m_session, &getInfo, &state) != XR_SUCCESS || !state.isActive)
            return false;
         value = state.currentState;
         return true;
      };
      bool click = false;
      if (!getBool("trigger/click", click))
      {
         const XrAction valueAction = m_xrInputHandler->GetAction(handPath + "trigger/value");
         const XrActionStateGetInfo getInfo { XR_TYPE_ACTION_STATE_GET_INFO, nullptr, valueAction };
         XrActionStateFloat state { XR_TYPE_ACTION_STATE_FLOAT };
         if (valueAction != XR_NULL_HANDLE && xrGetActionStateFloat(m_session, &getInfo, &state) == XR_SUCCESS && state.isActive)
            click = state.currentState > (m_uiPointerTriggerDown ? 0.35f : 0.55f); // Hysteresis against a flickering click
         else
            getBool("select/click", click);
      }
      pointer.click = click;
   }
   m_uiPointerTriggerDown = pointer.click;

   // Convert the ray endpoints from reference-space meters to scene coordinates
   // (VPU) for world-space rendering: reference VPU -> camera view units -> scene
   // through the composed view inverse. The head pose cancels out (the pointer is
   // anchored in the same tracking space as the eye views), leaving the inverse
   // space transform applied to reference coordinates in VPU:
   //   refToScene = scale(1/vpuToWorldScale) * eyeView * scale(1/spaceScale) * inv(composeView)
   //            = scale(1/vpuToWorldScale) * inv(spaceTransform)
   const Vertex3Ds sceneOrigin = refToScene * Vertex3Ds(p.pose.position.x, p.pose.position.y, p.pose.position.z);
   const Vertex3Ds sceneHit = refToScene * Vertex3Ds(p.hit[0], p.hit[1], p.hit[2]);
   // Head position in scene coordinates: midpoint of the two eyes' camera origins
   float projScale;
   const Matrix3D viewToScene = Matrix3D::MatrixInverse(SceneLayout::ComposeView(space, m_eyeView[0], projScale));
   const Matrix3D viewToSceneRight = Matrix3D::MatrixInverse(SceneLayout::ComposeView(space, m_eyeView[1], projScale));
   const Vertex3Ds headScene = (viewToScene * Vertex3Ds(0.f, 0.f, 0.f) + viewToSceneRight * Vertex3Ds(0.f, 0.f, 0.f)) * 0.5f;
   pointer.sceneOrigin[0] = sceneOrigin.x;
   pointer.sceneOrigin[1] = sceneOrigin.y;
   pointer.sceneOrigin[2] = sceneOrigin.z;
   pointer.sceneHit[0] = sceneHit.x;
   pointer.sceneHit[1] = sceneHit.y;
   pointer.sceneHit[2] = sceneHit.z;
   pointer.headScene[0] = headScene.x;
   pointer.headScene[1] = headScene.y;
   pointer.headScene[2] = headScene.z;
}

void VRDevice::RenderFrame(RenderDevice* rd, const std::function<void(RenderTarget* vrRenderTarget)>& submitFrame)
{
   assert(m_session);

   bool rendered = true;
   if (!m_sessionRunning)
   {
      // FIXME we should perform desktop display rendering here
      submitFrame(nullptr);
      return;
   }

   // Let OpenXR throttle frame submission and get the XrFrameState for timing and rendering info.
   #ifdef MSVC_CONCURRENCY_VIEWER
   span *tagSpanFF = new span(series, 1, _T("xrWaitFrame"));
   #endif
   g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_FLIP);
   XrFrameState frameState { XR_TYPE_FRAME_STATE };
   constexpr XrFrameWaitInfo frameWaitInfo { XR_TYPE_FRAME_WAIT_INFO, nullptr };
   OPENXR_CHECK(xrWaitFrame(m_session, &frameWaitInfo, &frameState), "Failed to wait for XR Frame.");
   g_pplayer->m_renderProfiler->ExitProfileSection();
   #ifdef MSVC_CONCURRENCY_VIEWER
   delete tagSpanFF;
   #endif

   // Tell the OpenXR compositor that the application is beginning the frame.
   constexpr XrFrameBeginInfo frameBeginInfo { XR_TYPE_FRAME_BEGIN_INFO, nullptr };
   OPENXR_CHECK(xrBeginFrame(m_session, &frameBeginInfo), "Failed to begin the XR Frame.");

   // Variables for rendering and layer composition.
   RenderLayerInfo renderLayerInfo;
   renderLayerInfo.predictedDisplayTime = frameState.predictedDisplayTime;

   // Predicted display time (SDL_GetTicksNS time base): now, plus its distance measured on the clock the runtime converts it to
   m_predictedDisplayTimestampNs = static_cast<int64_t>(SDL_GetTicksNS());
   #if BX_PLATFORM_WINDOWS
   if (m_xrConvertTimeToWin32PerformanceCounterKHR)
   {
      LARGE_INTEGER displayTime;
      m_xrConvertTimeToWin32PerformanceCounterKHR(m_xrInstance, frameState.predictedDisplayTime, &displayTime);
      LARGE_INTEGER now;
      QueryPerformanceCounter(&now);
      LARGE_INTEGER TimerFreq;
      QueryPerformanceFrequency(&TimerFreq);
      m_predictedDisplayTimestampNs += static_cast<int64_t>(static_cast<double>(displayTime.QuadPart - now.QuadPart) * 1000000000. / static_cast<double>(TimerFreq.QuadPart));
   }
   #elif BX_PLATFORM_ANDROID || BX_PLATFORM_LINUX || BX_PLATFORM_OSX
   if (m_xrConvertTimeToTimespecTimeKHR)
   {
      timespec displayTime;
      m_xrConvertTimeToTimespecTimeKHR(m_xrInstance, frameState.predictedDisplayTime, &displayTime);
      timespec now;
      clock_gettime(CLOCK_MONOTONIC, &now);
      time_t sec_diff = displayTime.tv_sec - now.tv_sec;
      long long nsec_diff = displayTime.tv_nsec - now.tv_nsec;
      int64_t total_nsec = sec_diff * 1000000000LL + nsec_diff;
      m_predictedDisplayTimestampNs += total_nsec;
   }
   #endif

   // Check that the session is active and that we should render.
   const bool sessionActive = (m_sessionState == XR_SESSION_STATE_SYNCHRONIZED || m_sessionState == XR_SESSION_STATE_VISIBLE || m_sessionState == XR_SESSION_STATE_FOCUSED);
   if (!sessionActive || !frameState.shouldRender)
      rendered = false;

   if (rendered)
   {
      // Locate the views from the view configuration within the (reference) space at the predicted display time.
      std::vector<XrView> views(m_viewConfigurationViews.size(), { XR_TYPE_VIEW });

      XrViewState viewState { XR_TYPE_VIEW_STATE }; // Will contain information on whether the position and/or orientation is valid and/or tracked.
      XrViewLocateInfo viewLocateInfo { XR_TYPE_VIEW_LOCATE_INFO };
      viewLocateInfo.viewConfigurationType = m_viewConfiguration;
      viewLocateInfo.displayTime = renderLayerInfo.predictedDisplayTime;
      viewLocateInfo.space = m_referenceSpace;
      uint32_t viewCount = 0;
      const XrResult result = xrLocateViews(m_session, &viewLocateInfo, &viewState, static_cast<uint32_t>(views.size()), &viewCount, views.data());
      if (result != XR_SUCCESS)
      {
         PLOGE << "Failed to locate Views.";
         rendered = false;
      }
      if (rendered)
      {
         // Each reference space's view/projection pair is composed in RenderView::SetupSpaceViews
         // from this frame's head pose and the scene layout's space transforms (see SceneLayout):
         // the space transform is folded into the view with its uniform scale compensated into the
         // projection so that the view stays orthonormal for shading:
         //   view = spaceToScene * eyeView * inv(spaceScale), proj = spaceScale * eyeProj
         // We only keep here the camera part: the per-eye head pose (in VPU) and the base projection
         // (which converts VPU view space to meters before projecting).
         constexpr float vpuToWorldScale = static_cast<float>(0.0254 * 1.0625 / 50.); // VPU to meters
         constexpr float zNear = 0.1f; // 10cm in front of player
         const float zFar = max(5.f, m_sceneSize * vpuToWorldScale); // This could be fairly optimized for better accuracy (as well as use an optimized depth buffer for rendering)

         // Continuous table positioning based on controller pose (for setup where controllers can be placed along a VR cabinet and used for XR play)
         // The controllers physically define the lockbar: they adjust the room positioning (offset and yaw), and when a
         // custom lockbar width is defined, the distance between them also sets the lockbar width. The lockbar height
         // stays a user setting or table authored data. While an interactive UI panel is shown, the same mode positions
         // the panel instead (see UpdateUIPointer) and must not move the room.
         if (m_controllerRecenterEnabled.load() && !m_uiLayerInteractive.load())
         {
            bool leftControllerActive = false;
            XrSpaceLocation leftSpaceLocation { XR_TYPE_SPACE_LOCATION };
            if (m_leftControllerSpace != XR_NULL_HANDLE && xrLocateSpace(m_leftControllerSpace, m_referenceSpace, renderLayerInfo.predictedDisplayTime, &leftSpaceLocation) == XR_SUCCESS)
               leftControllerActive = leftSpaceLocation.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT;

            bool rightControllerActive = false;
            XrSpaceLocation rightSpaceLocation { XR_TYPE_SPACE_LOCATION };
            if (m_rightControllerSpace != XR_NULL_HANDLE && xrLocateSpace(m_rightControllerSpace, m_referenceSpace, renderLayerInfo.predictedDisplayTime, &rightSpaceLocation) == XR_SUCCESS)
               rightControllerActive = rightSpaceLocation.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT;

            if (leftControllerActive && rightControllerActive)
            {
               const PinTable* const table = g_pplayer->m_ptable;

               const vec3 rightPos = vec3(rightSpaceLocation.pose.position.x, rightSpaceLocation.pose.position.y, rightSpaceLocation.pose.position.z);
               const vec3 leftPos = vec3(leftSpaceLocation.pose.position.x, leftSpaceLocation.pose.position.y, leftSpaceLocation.pose.position.z);
               const vec3 centerPos = -(rightPos + leftPos) * (float)(0.5 * 100.);
               const vec3 lockbarAxis = rightPos - leftPos;
               const float lockbarAngle = atan2f(-lockbarAxis.z, lockbarAxis.x);
               m_headsetRecenterPending = false;

               // When scaling to a custom lockbar, the horizontal distance between the controllers measures the physical
               // lockbar width, plus a user offset to compensate where the controllers rest relative to its ends
               if (m_overrideLockbarWidth)
               {
                  m_customLockbarWidth = sqrtf(lockbarAxis.x * lockbarAxis.x + lockbarAxis.z * lockbarAxis.z) * 100.f + m_controllerCabWidthOffset;
                  m_lockbarWidthMeasured = true;
               }

               // Compute the effective lockbar scale here rather than relying on the scene layout's
               // cabinet scale, which is only updated when the layout is recomputed later in the frame
               const float tableWidth = VPUTOCM(table->m_right - table->m_left) + 2.25f * 2.54f;
               const float cabinetScale = m_overrideLockbarWidth ? clamp(m_customLockbarWidth / tableWidth, 0.1f, 2.0f) : 1.f;
               const float c = cosf(lockbarAngle);
               const float s = sinf(lockbarAngle);
               const float dx = centerPos.x;
               const float dy = centerPos.z;
               m_roomYaw = RADTOANG(lockbarAngle);
               m_roomOffset.x = dx * c - dy * s;
               m_roomOffset.y = dx * s + dy * c + m_controllerCabYOffset + kVRLockbarToPlayfield * cabinetScale;
               // Shift the room ground plane so that the virtual lockbar lands on the physical one
               const float targetLockbarHeight = m_overrideLockbarHeight ? m_customLockbarHeight : cabinetScale * VPUTOCM(table->m_groundToLockbarHeight);
               m_roomOffset.z = -centerPos.y - targetLockbarHeight - m_tableOffset.z + m_controllerCabZOffset;
               m_worldDirty = true;
            }
         }

         // Space positioning based on head pose (not continuous)
         if (m_headsetRecenterPending)
         {
            // Compute the eye median pose in VPU coordinates
            Matrix3D medianView;
            XrPosef medianPoseInVPU;
            XrVector3f_Lerp(&medianPoseInVPU.position, &views[0].pose.position, &views[1].pose.position, 0.5f);
            XrQuaternionf_Lerp(&medianPoseInVPU.orientation, &views[0].pose.orientation, &views[1].pose.orientation, 0.5f);
            XrVector3f_Scale(&medianPoseInVPU.position, &medianPoseInVPU.position, 1.f / vpuToWorldScale); // Convert position from meters to VPU
            XrPosef_ToMatrix3D(&medianView, &medianPoseInVPU);

            m_headsetRecenterPending = false;
            const float angle = atan2f(medianView.m[0][2], medianView.m[0][0]);
            const float c = cosf(angle);
            const float s = sinf(angle);
            const float dx = -VPUTOCM(medianPoseInVPU.position.x);
            const float dy = -VPUTOCM(medianPoseInVPU.position.z);
            const Settings& settings = g_settingsService.GetAppSettings();

            // Rotate the tracking-space translation into the table's yaw frame, just as
            // controller centering does. Player X/Y is the desired standing position
            // relative to the lockbar, so add it after transforming the headset pose.
            // The per-table offsets are left untouched as they adjust to the table geometry.
            m_roomYaw = RADTOANG(angle);
            m_roomOffset.x = dx * c - dy * s + settings.GetPlayer_ScreenPlayerX();
            m_roomOffset.y = dx * s + dy * c + settings.GetPlayer_ScreenPlayerY();
            m_worldDirty = true;
         }

         // Prepare the view/projection matrices for the 2 space references we use:
         // - Room is the VR room, offseted and rotated to the table orientation (rotation around vertical axis)
         // - Playfield is the main space reference where the simulation happens (only one to support physics):
         //   the whole anchored assembly (cabinet and feet included) with scaling, height adjustment, inclination and table coordinate system

         // playfield is inclined at a fixed slope that should be defined with the table (it corresponds to the cabinet design),
         // then player adjust the play angle by adjusting the feet casters, so the whole cab rotates.
         PinTable* const table = g_pplayer->m_ptable;
         if (const float liveSlope = table->GetPlayfieldSlope(); m_worldDirty || m_slope != liveSlope)
         {
            m_worldDirty = false;
            m_slope = liveSlope;

            SceneLayout::TableGeometry geometry;
            geometry.playfieldWidth = table->m_right - table->m_left;
            geometry.playfieldDepth = table->m_bottom - table->m_top;
            geometry.groundToLockbarHeight = table->m_groundToLockbarHeight;
            geometry.glassBottomHeight = table->m_glassBottomHeight;

            SceneLayout::Setup setup;
            setup.roomOffset = m_roomOffset;
            setup.roomYaw = m_roomYaw;
            setup.tableOffset = m_tableOffset;
            setup.overrideLockbarWidth = m_overrideLockbarWidth;
            setup.overrideLockbarHeight = m_overrideLockbarHeight;
            setup.customLockbarWidth = m_customLockbarWidth;
            setup.customLockbarHeight = m_customLockbarHeight;
            setup.seatedTilt = m_seatedTilt;
            setup.liveSlope = liveSlope;

            table->GetSceneLayout().Update(geometry, setup);
         }

         // The per-eye head pose is expressed in VPU (the units the scene layout transforms use),
         // the base projection is fed VPU coordinates so it converts them to meters before projecting

         const Matrix3D vpuScale = Matrix3D::MatrixScale(vpuToWorldScale);
         const Matrix3D invVpuScale = Matrix3D::MatrixScale(1.f / vpuToWorldScale);

         for (unsigned int eye = 0; eye < 2; eye++)
         {
            Matrix3D view;
            XrPosef_ToMatrix3D(&view, &views[eye].pose);
            m_eyeView[eye] = vpuScale * view * invVpuScale;
            m_nextProj[eye].SetPerspectiveFovRH(views[eye].fov.angleLeft, views[eye].fov.angleRight, views[eye].fov.angleDown, views[eye].fov.angleUp, zNear, zFar);
            m_eyeProj[eye] = vpuScale * m_nextProj[eye];
         }

         // Controller pointer raycast against the view-locked UI quad layer (for LiveUI mouse emulation)
         UpdateUIPointer(renderLayerInfo.predictedDisplayTime, vpuToWorldScale);

         // Feed the head tracked pose to the spatial audio listener (in table space, VPU),
         // only when the located views carry a valid pose (tracking loss would feed garbage)
         const bool headPoseValid = (viewState.viewStateFlags & (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT))
            == (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT);
         if (headPoseValid && g_pplayer->m_audioPlayer)
         {
            // The playfield view maps table space to view space: its inverse maps the camera pose to table space
            float projScale;
            const SceneLayout::SpaceTransform& playfieldSpace = table->GetSceneLayout().GetSpaceTransform(VPX::SpaceReference::Playfield);
            const Matrix3D headPose = Matrix3D::MatrixInverse(SceneLayout::ComposeView(playfieldSpace, m_eyeView[0], projScale));
            const Matrix3D rightEyePose = m_viewConfigurationViews.size() > 1 ? Matrix3D::MatrixInverse(SceneLayout::ComposeView(playfieldSpace, m_eyeView[1], projScale)) : headPose;
            const float posX = 0.5f * (headPose.m[3][0] + rightEyePose.m[3][0]);
            const float posY = 0.5f * (headPose.m[3][1] + rightEyePose.m[3][1]);
            const float posZ = 0.5f * (headPose.m[3][2] + rightEyePose.m[3][2]);
            // Head basis vectors in table space (rows of the inverse view matrix, renormalized
            // as the view matrix chain contains scaling): up = row 1, forward = -row 2
            const float uLen = sqrtf(headPose.m[1][0] * headPose.m[1][0] + headPose.m[1][1] * headPose.m[1][1] + headPose.m[1][2] * headPose.m[1][2]);
            const float ux = uLen > 0.f ? headPose.m[1][0] / uLen : 0.f;
            const float uy = uLen > 0.f ? headPose.m[1][1] / uLen : 0.f;
            const float uz = uLen > 0.f ? headPose.m[1][2] / uLen : 1.f;
            const float fLen = sqrtf(headPose.m[2][0] * headPose.m[2][0] + headPose.m[2][1] * headPose.m[2][1] + headPose.m[2][2] * headPose.m[2][2]);
            const float fx = fLen > 0.f ? -headPose.m[2][0] / fLen : 0.f;
            const float fy = fLen > 0.f ? -headPose.m[2][1] / fLen : -1.f;
            const float fz = fLen > 0.f ? -headPose.m[2][2] / fLen : 0.f;
            const float yaw = atan2f(-fx, -fy); // Positive = looking toward the player's left
            const float pitch = atan2f(fz, sqrtf(fx * fx + fy * fy)); // Positive = looking up
            // Roll = tilt of the head up vector against the up vector expected for an untilted head
            // (world up projected on the plane normal to the forward vector), measured around the
            // forward axis against the right vector expected for an untilted head (eu x f in this
            // left-handed table frame)
            const float upDot = fz; // world up (0,0,1) dot forward
            float euX = -upDot * fx, euY = -upDot * fy, euZ = 1.f - upDot * fz;
            const float euLen = sqrtf(euX * euX + euY * euY + euZ * euZ);
            float roll = 0.f;
            if (euLen > 1e-6f)
            {
               euX /= euLen;
               euY /= euLen;
               euZ /= euLen;
               const float erX = euY * fz - euZ * fy;
               const float erY = euZ * fx - euX * fz;
               const float erZ = euX * fy - euY * fx;
               const float erLen = sqrtf(erX * erX + erY * erY + erZ * erZ);
               if (erLen > 1e-6f)
                  roll = atan2f((ux * erX + uy * erY + uz * erZ) / erLen, ux * euX + uy * euY + uz * euZ); // Positive = tilting head to the right
            }
            g_pplayer->m_audioPlayer->SetListenerPose(posX, posY, posZ, yaw, pitch, roll);
         }

         // Swapchain is acquired, rendered to, and released together for all views as a texture array

         // Resize the layer projection views to match the view count. The layer projection views are used in the layer projection.
         renderLayerInfo.layerProjectionViews.resize(viewCount, { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW });
         if (m_depthExtensionSupported)
            renderLayerInfo.depthInfoViews.resize(viewCount, { XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR });

         // Acquire and wait for an image from the swapchains (the timeout is infinite)
         uint32_t colorImageIndex = 0;
         uint32_t depthImageIndex = 0;
         constexpr XrSwapchainImageAcquireInfo acquireInfo { XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO, nullptr };
         OPENXR_CHECK(xrAcquireSwapchainImage(m_colorSwapchainInfo.swapchain, &acquireInfo, &colorImageIndex), "Failed to acquire Image from the Color Swapchian");
         OPENXR_CHECK(xrAcquireSwapchainImage(m_depthSwapchainInfo.swapchain, &acquireInfo, &depthImageIndex), "Failed to acquire Image from the Depth Swapchian");

         XrSwapchainImageWaitInfo waitInfo = { XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
         waitInfo.timeout = XR_INFINITE_DURATION;
         OPENXR_CHECK(xrWaitSwapchainImage(m_colorSwapchainInfo.swapchain, &waitInfo), "Failed to wait for Image from the Color Swapchain");
         OPENXR_CHECK(xrWaitSwapchainImage(m_depthSwapchainInfo.swapchain, &waitInfo), "Failed to wait for Image from the Depth Swapchain");

         // Use the full range of recommended image size to achieve optimum resolution
         const XrRect2Di imageRect = { { 0, 0 }, { (int32_t)m_colorSwapchainInfo.width, (int32_t)m_colorSwapchainInfo.height } };
         assert(m_colorSwapchainInfo.width == m_depthSwapchainInfo.width);
         assert(m_colorSwapchainInfo.height == m_depthSwapchainInfo.height);

         // Fill out the XrCompositionLayerProjectionView structure specifying the pose and fov from the view.
         for (uint32_t i = 0; i < viewCount; i++)
         {
            renderLayerInfo.layerProjectionViews[i] = { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW };
            renderLayerInfo.layerProjectionViews[i].pose = views[i].pose;
            renderLayerInfo.layerProjectionViews[i].fov = views[i].fov;
            renderLayerInfo.layerProjectionViews[i].subImage.swapchain = m_colorSwapchainInfo.swapchain;
            renderLayerInfo.layerProjectionViews[i].subImage.imageRect = imageRect;
            renderLayerInfo.layerProjectionViews[i].subImage.imageArrayIndex = i;
            if (m_depthExtensionSupported)
            {
               renderLayerInfo.depthInfoViews[i] = { XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR };
               renderLayerInfo.depthInfoViews[i].minDepth = 0;
               renderLayerInfo.depthInfoViews[i].maxDepth = 1;
               renderLayerInfo.depthInfoViews[i].nearZ = zNear;
               renderLayerInfo.depthInfoViews[i].farZ = zFar;
               renderLayerInfo.depthInfoViews[i].subImage.swapchain = m_depthSwapchainInfo.swapchain;
               renderLayerInfo.depthInfoViews[i].subImage.imageRect = imageRect;
               renderLayerInfo.depthInfoViews[i].subImage.imageArrayIndex = i;
               renderLayerInfo.layerProjectionViews[i].next = &renderLayerInfo.depthInfoViews[i];
            }
         }

         // Prepare frame with the acquired views to limit position-visual latency (limit motion sickness)
         // This can't be done earlier since view acquisition is done for the predicted frame display time (which we have only after xrWaitFrame) 
         // and we also need OpenXR to selected color/depth render target from xrAcquireSwapchainImage
         RenderTarget* vrRenderTarget = m_swapchainRenderTargets[colorImageIndex + depthImageIndex * m_colorSwapchainInfo.imageViews.size()].get();
         if (vrRenderTarget == nullptr)
         {
            const uint16_t nViews = static_cast<uint16_t>(m_viewConfigurationViews.size());
            bgfx::Attachment colorAttachment, depthAttachment;
            colorAttachment.init(m_colorSwapchainInfo.imageViews[colorImageIndex], bgfx::Access::Write, 0, nViews, 0, BGFX_ATTACHMENT_NONE);
            depthAttachment.init(m_depthSwapchainInfo.imageViews[depthImageIndex], bgfx::Access::Write, 0, nViews, 0, BGFX_ATTACHMENT_NONE);
            const bgfx::Attachment attachments[] = { colorAttachment, depthAttachment };
            const bgfx::FrameBufferHandle fbh = bgfx::createFrameBuffer(2, attachments);
            m_swapchainRenderTargets[colorImageIndex + depthImageIndex * m_colorSwapchainInfo.imageViews.size()]
               = std::make_unique<RenderTarget>(rd, SurfaceType::RT_STEREO, fbh, colorAttachment.handle, m_colorSwapchainInfo.format, depthAttachment.handle, m_depthSwapchainInfo.format,
                  std::format("VRSwapchain [{}/{}]", colorImageIndex, depthImageIndex), m_colorSwapchainInfo.width, m_colorSwapchainInfo.height, colorFormat::RGBA);
            vrRenderTarget = m_swapchainRenderTargets[colorImageIndex + depthImageIndex * m_colorSwapchainInfo.imageViews.size()].get();
         }

         submitFrame(vrRenderTarget);

         // Fill out the XrCompositionLayerProjection structure for usage with xrEndFrame().
         renderLayerInfo.layerProjection.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT | XR_COMPOSITION_LAYER_CORRECT_CHROMATIC_ABERRATION_BIT;
         renderLayerInfo.layerProjection.space = m_referenceSpace;
         renderLayerInfo.layerProjection.viewCount = static_cast<uint32_t>(renderLayerInfo.layerProjectionViews.size());
         renderLayerInfo.layerProjection.views = renderLayerInfo.layerProjectionViews.data();

         // Give the swapchain image back to OpenXR, allowing the compositor to use the image.
         constexpr XrSwapchainImageReleaseInfo releaseInfo { XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO, nullptr };
         OPENXR_CHECK(xrReleaseSwapchainImage(m_colorSwapchainInfo.swapchain, &releaseInfo), "Failed to release Image back to the Color Swapchain");
         OPENXR_CHECK(xrReleaseSwapchainImage(m_depthSwapchainInfo.swapchain, &releaseInfo), "Failed to release Image back to the Depth Swapchain");

         // Add passthrough layer first (background)
         if (m_passthroughEnabled && m_passthroughLayer != XR_NULL_HANDLE)
         {
            renderLayerInfo.layerPassthrough.layerHandle = m_passthroughLayer;
            renderLayerInfo.layerPassthrough.flags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
            renderLayerInfo.layerPassthrough.space = XR_NULL_HANDLE;
            renderLayerInfo.layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&renderLayerInfo.layerPassthrough));
         }

         renderLayerInfo.layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&renderLayerInfo.layerProjection));

         // The LiveUI draw list is executed inside the projection layer as world-space geometry on the quad
         // whose scene-space corners UpdateUIPointer computes (see RenderView / RenderUIScene). This goes
         // through the same color keying as the scene (mixed reality keying does not apply to composited
         // layers) and avoids the anchoring/sRGB issues of a dedicated composition layer.
      }
   }

   // Tell OpenXR that we are finished with this frame; specifying its display time, environment blending and layers.
   XrFrameEndInfo frameEndInfo { XR_TYPE_FRAME_END_INFO };
   frameEndInfo.displayTime = frameState.predictedDisplayTime;
   frameEndInfo.environmentBlendMode = m_environmentBlendMode;
   frameEndInfo.layerCount = static_cast<uint32_t>(renderLayerInfo.layers.size());
   frameEndInfo.layers = renderLayerInfo.layers.data();
   OPENXR_CHECK(xrEndFrame(m_session, &frameEndInfo), "Failed to end the XR Frame.");

   // Perform desktop display rendering only
   if (!rendered)
      submitFrame(nullptr);
}
#endif

void VRDevice::OffsetRoom(float dx, float dy, float dz)
{
   m_roomOffset.x = Settings::GetPlayerVR_RoomOffsetX_Property()->GetClamped(m_roomOffset.x + dx);
   m_roomOffset.y = Settings::GetPlayerVR_RoomOffsetY_Property()->GetClamped(m_roomOffset.y + dy);
   m_roomOffset.z = Settings::GetPlayerVR_RoomOffsetZ_Property()->GetClamped(m_roomOffset.z + dz);
   m_worldDirty = true;
}


void VRDevice::RecenterRoom()
{
#if defined(ENABLE_XR)
   m_headsetRecenterPending = true;
   m_controllerRecenterEnabled = false;
#endif
}

void VRDevice::OffsetUILayer(float rightCm, float frontCm, float upCm)
{
#if defined(ENABLE_XR)
   const std::lock_guard lock(m_uiLayerAdjustmentMutex);
   m_pendingUILayerOffsetRightCm += rightCm;
   m_pendingUILayerOffsetFrontCm += frontCm;
   m_pendingUILayerOffsetUpCm += upCm;
#endif
}

void VRDevice::RecenterUILayer()
{
#if defined(ENABLE_XR)
   // As for room recentering, cancel continuous controller positioning so that it does not immediately override the recenter
   m_controllerRecenterEnabled = false;
   {
      const std::lock_guard lock(m_uiLayerAdjustmentMutex);
      m_pendingUILayerOffsetRightCm = 0.f;
      m_pendingUILayerOffsetFrontCm = 0.f;
      m_pendingUILayerOffsetUpCm = 0.f;
   }
   m_uiLayerReanchor = true;
#endif
}

void VRDevice::SaveVRSettings(Settings& settings) const
{
   // Room positioning is systematically persisted between sessions (it compensates headset tracking calibration)
   settings.SetPlayerVR_RoomYaw(m_roomYaw, false);
   settings.SetPlayerVR_RoomOffsetX(m_roomOffset.x, false);
   settings.SetPlayerVR_RoomOffsetY(m_roomOffset.y, false);
   settings.SetPlayerVR_RoomOffsetZ(m_roomOffset.z, false);

   // So is a lockbar width measured from the controllers. One only edited in the in-game UI is saved (or not) from there
   if (m_lockbarWidthMeasured)
      settings.SetPlayer_LockbarWidth(m_customLockbarWidth, false);
}
