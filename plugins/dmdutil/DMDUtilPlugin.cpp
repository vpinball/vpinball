// license:GPLv3+

#include <cstdlib>
#include <atomic>
#include <chrono>
#include <cstring>
#include <charconv>
#include <format>
#include <algorithm>
#include <vector>

#include "plugins/VPXPlugin.h"
#include "plugins/ColorSpace.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/LoggingPlugin.h"
#include "plugins/PluginStrings.h"
#include "pinmame/PinMAMEPlugin.h"

#pragma warning(push)
#pragma warning(disable : 4251) // xxx needs dll-interface
#include "DMDUtil/DMDUtil.h"
#pragma warning(pop)

#define DMDUTIL_TINT_R 255
#define DMDUTIL_TINT_G 140
#define DMDUTIL_TINT_B 0

using namespace std;

namespace DMDUtilPlugin {

using namespace PinballPlugin::Controller;

static const MsgPluginAPI* msgApi = nullptr;
static uint32_t endpointId;
static VPXPluginAPI* vpxApi = nullptr;
static std::string prefPath;

static std::unique_ptr<CtrlItemConsumer<DisplaySrcId>> dmdSource;
static std::unique_ptr<CtrlItemConsumer<ControllerDef>> controllers;
static std::string romName;
static std::unique_ptr<class DMDUtilDispatcher> dmdDispatcher;

MSGPI_BOOL_VAL_SETTING(zeDMDProp, "ZeDMD", "Enable ZeDMD", "Send the DMD to a ZeDMD display (USB serial, Wi-Fi or SPI)", true, false);
MSGPI_STRING_VAL_SETTING(zeDMDDeviceFolderProp, "ZeDMDDevice", "ZeDMD Serial Port", "Serial port of the ZeDMD (empty = autodetect)", true, "", 1024);
MSGPI_BOOL_VAL_SETTING(zeDMDDebugFolderProp, "ZeDMDDebug", "ZeDMD Debug Mode", "Enable the debug mode of the ZeDMD", true, false);
MSGPI_INT_VAL_SETTING(zeDMDBrightnessFolderProp, "ZeDMDBrightness", "ZeDMD Brightness", "LED panel brightness, from 0 to 15 (-1 = keep the device setting)", true, -1, 15, -1);
MSGPI_BOOL_VAL_SETTING(zeDMDWiFiEnabledProp, "ZeDMDWiFiEnabled", "ZeDMD over Wi-Fi", "Connect to the ZeDMD over Wi-Fi instead of USB", true, false);
MSGPI_STRING_VAL_SETTING(zeDMDWiFiAddrFolderProp, "ZeDMDWiFiAddr", "ZeDMD Wi-Fi Address", "Network address of the Wi-Fi ZeDMD", true, "zedmd-wifi.local", 1024);
MSGPI_BOOL_VAL_SETTING(zeDMDSPIEnabledProp, "ZeDMDSPIEnabled", "ZeDMD over SPI", "Connect to the ZeDMD over SPI instead of USB (e.g. Raspberry Pi)", true, false);
MSGPI_INT_VAL_SETTING(zeDMDSPISpeedProp, "ZeDMDSPISpeed", "ZeDMD SPI Speed", "SPI clock speed, in Hz", true, 0, 100000000, 72000000);
MSGPI_INT_VAL_SETTING(zeDMDSPIFramePauseProp, "ZeDMDSPIFramePause", "ZeDMD SPI Frame Pause", "Pause between two frames sent over SPI, in milliseconds", true, 0, 255, 2);
MSGPI_INT_VAL_SETTING(zeDMDSPIWidthProp, "ZeDMDSPIWidth", "ZeDMD SPI Width", "Width of the ZeDMD panel connected over SPI, in pixels", true, 0, 1000, 128);
MSGPI_INT_VAL_SETTING(zeDMDSPIHeightProp, "ZeDMDSPIHeight", "ZeDMD SPI Height", "Height of the ZeDMD panel connected over SPI, in pixels", true, 0, 1000, 32);
MSGPI_BOOL_VAL_SETTING(pixelcadeProp, "Pixelcade", "Enable Pixelcade", "Send the DMD to a Pixelcade display", true, false);
MSGPI_STRING_VAL_SETTING(pixelcadeDeviceProp, "PixelcadeDevice", "Pixelcade Serial Port", "Serial port of the Pixelcade (empty = autodetect)", true, "", 1024);
MSGPI_BOOL_VAL_SETTING(pin2dmdProp, "PIN2DMD", "Enable PIN2DMD", "Send the DMD to a PIN2DMD display (USB)", true, false);
MSGPI_BOOL_VAL_SETTING(pinDMD2Prop, "PinDMD2", "Enable PinDMD2", "Send the DMD to a PinDMD2 display (USB)", true, false);
MSGPI_BOOL_VAL_SETTING(pinDMD3Prop, "PinDMD3", "Enable PinDMD3", "Send the DMD to a PinDMD3 display", true, false);
MSGPI_STRING_VAL_SETTING(pinDMD3DeviceProp, "PinDMD3Device", "PinDMD3 Serial Port", "Serial port of the PinDMD3 (empty = autodetect)", true, "", 1024);
MSGPI_BOOL_VAL_SETTING(dmdExtStreamProp, "DMDExtStream", "Enable DMDExt Stream", "Stream the DMD to a WebSocket server", true, false);
MSGPI_STRING_VAL_SETTING(dmdExtStreamUrlProp, "DMDExtStreamUrl", "DMDExt Stream URL", "WebSocket URL to stream the DMD to", true, "ws://127.0.0.1/dmd", 1024);
MSGPI_BOOL_VAL_SETTING(dmdExtStreamRetryProp, "DMDExtStreamRetry", "DMDExt Stream Retry", "Keep retrying to connect to the stream when it is not available", true, false);
MSGPI_INT_VAL_SETTING(dmdExtStreamRetryIntervalProp, "DMDExtStreamRetryInterval", "DMDExt Stream Retry Interval", "Delay between two connection attempts, in seconds", true, 1, 3600, 5);
MSGPI_BOOL_VAL_SETTING(dmdServerFolderProp, "DMDServer", "Enable DMD Server", "Send the DMD to a DMD server (dmdserver from libdmdutil) instead of local displays", true, false);
MSGPI_STRING_VAL_SETTING(dmdServerAddrFolderProp, "DMDServerAddr", "DMD Server Address", "Network address of the DMD server", true, "localhost", 1024);
MSGPI_INT_VAL_SETTING(dmdServerPortFolderProp, "DMDServerPort", "DMD Server Port", "Network port of the DMD server", true, 0, 65535, 6789);

MSGPI_BOOL_VAL_SETTING(findDisplaysProp, "FindDisplays", "Search Displays", "Search for the enabled displays when the plugin starts", true, true);
MSGPI_INT_VAL_SETTING(lumTintRProp, "LumTintR", "Mono DMD Tint Red", "Red component of the color used for monochrome DMDs (0-255); colorized frames are not tinted", true, 0, 255, DMDUTIL_TINT_R);
MSGPI_INT_VAL_SETTING(lumTintGProp, "LumTintG", "Mono DMD Tint Green", "Green component of the color used for monochrome DMDs (0-255); colorized frames are not tinted", true, 0, 255, DMDUTIL_TINT_G);
MSGPI_INT_VAL_SETTING(lumTintBProp, "LumTintB", "Mono DMD Tint Blue", "Blue component of the color used for monochrome DMDs (0-255); colorized frames are not tinted", true, 0, 255, DMDUTIL_TINT_B);
MSGPI_BOOL_VAL_SETTING(dumpDMDTxtProp, "DumpDMDTxt", "Dump DMD as Text", "Write the original 2/4-bit PinMAME frames to a <rom>-<id>.txt file", true, false);
MSGPI_BOOL_VAL_SETTING(dumpDMDLumProp, "DumpDMDLum", "Dump DMD Luminance", "Write the 8-bit luminance PinMAME frames to a <rom>-<id>.lum.txt file", true, false);
MSGPI_BOOL_VAL_SETTING(dumpDMDRgb888Prop, "DumpDMDRgb888", "Dump DMD as RGB888", "Write the frames sent to the DMD devices (colorized if available) to a <rom>-<id>.888.txt file", true, false);
MSGPI_BOOL_VAL_SETTING(dumpDMDRawProp, "DumpDMDRaw", "Dump DMD as Raw", "Write the frames sent to the DMD devices to a <rom>-<id>.raw file", true, false);
MSGPI_FOLDER_VAL_SETTING(dumpPathProp, "DumpPath", "DMD Dump Folder", "Folder where DMD dumps are written (empty = preferences folder)", true, "", 1024);


LPI_USE_CPP();
#define LOGD DMDUtilPlugin::LPI_LOGD_CPP
#define LOGI DMDUtilPlugin::LPI_LOGI_CPP
#define LOGW DMDUtilPlugin::LPI_LOGW_CPP
#define LOGE DMDUtilPlugin::LPI_LOGE_CPP

LPI_IMPLEMENT_CPP // Implement shared log support

class DMDUtilDispatcher
{
public:
   DMDUtilDispatcher()
   {
      DMDUtil::Config* pConfig = DMDUtil::Config::GetInstance();
      pConfig->SetLogCallback(OnDMDUtilLog);
      pConfig->SetZeDMD(zeDMDProp_Val);
      pConfig->SetZeDMDDevice(zeDMDDeviceFolderProp_Get());
      pConfig->SetZeDMDDebug(zeDMDDebugFolderProp_Get());
      pConfig->SetZeDMDBrightness(zeDMDBrightnessFolderProp_Val);
      pConfig->SetZeDMDWiFiEnabled(zeDMDWiFiEnabledProp_Val);
      pConfig->SetZeDMDWiFiAddr(zeDMDWiFiAddrFolderProp_Get());
      pConfig->SetZeDMDSpiEnabled(zeDMDSPIEnabledProp_Val);
      pConfig->SetZeDMDSpiSpeed(zeDMDSPISpeedProp_Val);
      pConfig->SetZeDMDSpiFramePause(zeDMDSPIFramePauseProp_Val);
      pConfig->SetZeDMDWidth(zeDMDSPIWidthProp_Val);
      pConfig->SetZeDMDHeight(zeDMDSPIHeightProp_Val);
      pConfig->SetPixelcade(pixelcadeProp_Val);
      pConfig->SetPixelcadeDevice(pixelcadeDeviceProp_Get());
      pConfig->SetPIN2DMD(pin2dmdProp_Val);
      pConfig->SetPinDMD2(pinDMD2Prop_Val);
      pConfig->SetPinDMD3(pinDMD3Prop_Val);
      pConfig->SetPinDMD3Device(pinDMD3DeviceProp_Get());
      pConfig->SetDMDExtStream(dmdExtStreamProp_Val);
      pConfig->SetDMDExtStreamUrl(dmdExtStreamUrlProp_Get());
      pConfig->SetDMDExtStreamRetry(dmdExtStreamRetryProp_Val);
      pConfig->SetDMDExtStreamRetryInterval(dmdExtStreamRetryIntervalProp_Val);
      pConfig->SetDMDServer(dmdServerFolderProp_Val);
      pConfig->SetDMDServerAddr(dmdServerAddrFolderProp_Get());
      pConfig->SetDMDServerPort(dmdServerPortFolderProp_Val);
      const std::filesystem::path dumpPath = PluginStrings::PathFromUTF8OrNative(dumpPathProp_Get());
      pConfig->SetDumpPath(dumpPath.empty() ? prefPath.c_str() : PluginStrings::PathToNative(dumpPath).c_str());

      m_pDmd = std::make_unique<DMDUtil::DMD>();

      if (findDisplaysProp_Val)
         m_pDmd->FindDisplays();

      if (dumpDMDRgb888Prop_Val)
         m_pDmd->DumpDMDRgb888();

      if (dumpDMDRawProp_Val)
         m_pDmd->DumpDMDRaw();

      if (dumpDMDTxtProp_Val || dumpDMDLumProp_Val)
      {
         m_pDumpDmd = std::make_unique<DMDUtil::DMD>();
         if (dumpDMDTxtProp_Val)
            m_pDumpDmd->DumpDMDTxt();
         if (dumpDMDLumProp_Val)
            m_pDumpDmd->DumpDMDLum();
      }

      SetRomName(romName);

      m_updateThread = std::thread(&DMDUtilDispatcher::UpdateThread, this);
      if (m_pDumpDmd)
         m_dumpThread = std::thread(&DMDUtilDispatcher::DumpThread, this);
   }

   ~DMDUtilDispatcher()
   {
      m_isRunning = false;
      if (m_updateThread.joinable())
         m_updateThread.join();
      if (m_dumpThread.joinable())
         m_dumpThread.join();
   }

   void SetRomName(const std::string& name)
   {
      m_pDmd->SetRomName(name.c_str());
      if (m_pDumpDmd)
         m_pDumpDmd->SetRomName(name.c_str());
   }

private:
   void UpdateThread()
   {
      m_lastFrameID = 0;
      while (m_isRunning)
      {
         // Fixed update at 60 FPS
         // TODO the dispatch should be done at the refesh rate of the target display
         std::this_thread::sleep_for(std::chrono::microseconds(16666));

         dmdSource->With([this](const std::vector<DisplaySrcId>& items) { if (!items.empty()) ProcessFrame(items.front()); });
      }
   }

   void DumpThread()
   {
      unsigned int lastIdentifyFrameID = 0;
      unsigned int lastLumFrameID = 0;
      std::vector<uint8_t> lum8;
      while (m_isRunning)
      {
         std::this_thread::sleep_for(std::chrono::milliseconds(1));

         dmdSource->With([&](const std::vector<DisplaySrcId>& items)
         {
            if (items.empty())
               return;
            const DisplaySrcId& src = items.back();

            if (dumpDMDTxtProp_Val && src.GetIdentifyFrame)
            {
               const DisplayFrame frame = src.GetIdentifyFrame(src.callContext);
               if (frame.frame && frame.frameId != lastIdentifyFrameID)
               {
                  lastIdentifyFrameID = frame.frameId;
                  const int depth = src.identifyFormat == CTLPI_DISPLAY_ID_FORMAT_BITPLANE4 ? 4 : 2;
                  m_pDumpDmd->UpdateData(static_cast<const uint8_t*>(frame.frame), depth, src.width, src.height, 255, 255, 255);
               }
            }

            if (dumpDMDLumProp_Val && src.frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F)
            {
               const DisplayFrame frame = src.GetRenderFrame(src.callContext);
               if (frame.frame && frame.frameId != lastLumFrameID)
               {
                  lastLumFrameID = frame.frameId;
                  const float* const luminanceData = static_cast<const float*>(frame.frame);
                  const unsigned int wh = src.width * src.height;
                  lum8.resize(wh);
                  for (unsigned int i = 0; i < wh; ++i)
                     lum8[i] = (uint8_t)(std::clamp(luminanceData[i], 0.f, 1.f) * 255.f + 0.5f);
                  m_pDumpDmd->UpdateData(lum8.data(), 8, src.width, src.height, 255, 255, 255);
               }
            }
         });
      }
   }

   void ProcessFrame(const DisplaySrcId& dmdSource)
   {
      const DisplayFrame frame = dmdSource.GetRenderFrame(dmdSource.callContext);
      if (m_lastFrameID == frame.frameId)
         return;
      m_lastFrameID = frame.frameId;

      switch (dmdSource.frameFormat)
      {
      case CTLPI_DISPLAY_FORMAT_LUM32F:
      {
         const float* const __restrict luminanceData = static_cast<const float*>(frame.frame);
         m_rgb24Data.resize(dmdSource.width * dmdSource.height * 3);
         uint8_t* const __restrict rgb24Data = m_rgb24Data.data();

         const uint32_t tintR = (uint32_t)lumTintRProp_Val;
         const uint32_t tintG = (uint32_t)lumTintGProp_Val;
         const uint32_t tintB = (uint32_t)lumTintBProp_Val;

         // LUM32F is a linear luminance while UpdateRGB24Data seems to take gamma encoded components,
         // at least the SRGB888 case below shows this by handing it a frame unconverted. So encode once
         // per dot, then apply the (also gamma encoded) tint
         // FIXME to be verified if the SRGB888 is really the reference, or if now both cases are wrong
         // A source overriding something else than a display (segments, see AlphaDMD) draws its unlit segments at 1%, up to 3 of them per dot.
         // This suits virtual displays, but it is clearly visible on real ones, once gamma encoded
         const float black = (dmdSource.overrideId.resId == 0xFFFF) ? 0.031f : 0.f;
         const unsigned int wh = dmdSource.width * dmdSource.height;
         for (unsigned int i = 0; i < wh; ++i)
         {
            const uint32_t lum = luminanceData[i] <= black ? 0u : VPXColorSpace::LinearToSRGB(luminanceData[i]);
            rgb24Data[i * 3    ] = (uint8_t)((lum * tintR + 127u) / 255u);
            rgb24Data[i * 3 + 1] = (uint8_t)((lum * tintG + 127u) / 255u);
            rgb24Data[i * 3 + 2] = (uint8_t)((lum * tintB + 127u) / 255u);
         }

         m_pDmd->UpdateRGB24Data(rgb24Data, dmdSource.width, dmdSource.height);
      }
      break;

      case CTLPI_DISPLAY_FORMAT_SRGB888: m_pDmd->UpdateRGB24Data(static_cast<const uint8_t*>(frame.frame), dmdSource.width, dmdSource.height); break;

      case CTLPI_DISPLAY_FORMAT_SRGB565: m_pDmd->UpdateRGB16Data((const uint16_t*)frame.frame, dmdSource.width, dmdSource.height); break;

      case CTLPI_DISPLAY_FORMAT_SBGRA8888:
      {
         const uint8_t* const __restrict bgra = static_cast<const uint8_t*>(frame.frame);
         const unsigned int wh = dmdSource.width * dmdSource.height;
         m_rgb24Data.resize(wh * 3);
         uint8_t* const __restrict rgb24Data = m_rgb24Data.data();
         for (unsigned int i = 0; i < wh; ++i)
         {
            rgb24Data[i * 3    ] = bgra[i * 4 + 2];
            rgb24Data[i * 3 + 1] = bgra[i * 4 + 1];
            rgb24Data[i * 3 + 2] = bgra[i * 4    ];
         }
         m_pDmd->UpdateRGB24Data(rgb24Data, dmdSource.width, dmdSource.height);
      }
      break;
      }
   }

   static void DMDUTILCALLBACK OnDMDUtilLog(DMDUtil_LogLevel logLevel, const char* format, va_list args)
   {
      va_list args_copy;
      va_copy(args_copy, args);
      int size = vsnprintf(nullptr, 0, format, args_copy);
      va_end(args_copy);
      if (size > 0)
      {
         string buffer(size + 1, '\0');
         vsnprintf(buffer.data(), size + 1, format, args);
         buffer.pop_back(); // remove null terminator
         switch (logLevel)
         {
         case DMDUtil_LogLevel_INFO: LOGI(buffer); break;
         case DMDUtil_LogLevel_DEBUG: LOGD(buffer); break;
         case DMDUtil_LogLevel_ERROR: LOGE(buffer); break;
         default: break;
         }
      }
   }

   std::unique_ptr<DMDUtil::DMD> m_pDmd;
   std::unique_ptr<DMDUtil::DMD> m_pDumpDmd;
   std::thread m_updateThread;
   std::thread m_dumpThread;
   std::atomic<bool> m_isRunning = true;
   int m_lastFrameID = 0;
   std::vector<uint8_t> m_rgb24Data; // Conversion buffer for the frame formats DMDUtil does not take as they are, kept between frames
};


static void SelectSource(std::vector<DisplaySrcId>& items)
{
   bool foundDMD = false;
   DisplaySrcId newDmdId = { };

   // Skip video monitor sources of pinball/video hybrids like Baby Pac-Man or Granny
   // and the Gators, which are flagged as CRT displays and are not meant for DMD
   // devices. Also skip sources larger than libdmdutil's update buffers, which are
   // fixed at 256x64 pixels and overflowed by larger frames (vpinball/libdmdutil#65).
   constexpr unsigned int maxPixels = 256 * 64;
   auto isSupported = [](const DisplaySrcId& src)
   {
      if ((src.hardware & CTLPI_DISPLAY_HARDWARE_FAMILY_MASK) == CTLPI_DISPLAY_HARDWARE_CRT_DISPLAY)
      {
         LOGI(std::format("Display source of {}x{} pixels is a video display and cannot be shown on DMD devices, skipping it", src.width, src.height));
         return false;
      }
      if ((unsigned int)src.width * src.height > maxPixels)
      {
         LOGW(std::format("Display source of {}x{} pixels exceeds the size supported by libdmdutil and cannot be shown on DMD devices, skipping it", src.width, src.height));
         return false;
      }
      return true;
   };

   // Select the largest color display
   for (const DisplaySrcId& src : items)
   {
      if (src.frameFormat != CTLPI_DISPLAY_FORMAT_LUM32F && isSupported(src))
      {
         if (src.width > newDmdId.width)
         {
            newDmdId = src;
            foundDMD = true;
         }
      }
   }

   // Defaults to the largest monochrome display
   if (!foundDMD)
   {
      for (const DisplaySrcId& src : items)
      {
         if (src.frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F && isSupported(src))
         {
            if (src.width > newDmdId.width)
            {
               newDmdId = src;
               foundDMD = true;
            }
         }
      }
   }

   // Frames to dump come from the largest monochrome display, which holds the original emulated frames
   DisplaySrcId dumpId = { };
   for (const DisplaySrcId& src : items)
   {
      if (src.frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F && isSupported(src) && src.width > dumpId.width)
         dumpId = src;
   }

   items.clear();
   if (foundDMD)
   {
      items.push_back(newDmdId);
      if (dumpId.width > 0 && dumpId != newDmdId)
         items.push_back(dumpId);
   }
}

static void UpdateRomName()
{
   romName.clear();
   controllers->With([](const std::vector<ControllerDef>& items)
   {
      if (!items.empty())
         romName = string(items.front().gameId).substr(string(PMPI_GAMEID_PREFIX).length());
   });
   LOGI(std::format("ROM name for DMD dumps: {}", romName.empty() ? "none" : romName));
   if (dmdDispatcher)
      dmdDispatcher->SetRomName(romName);
}

}

using namespace DMDUtilPlugin;

MSGPI_EXPORT void MSGPIAPI DMDUtilPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api)
{
   msgApi = api;
   endpointId = sessionId;

   LPISetup(endpointId, msgApi); // Request and setup shared login API

   unsigned int getVpxApiId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
   msgApi->BroadcastMsg(endpointId, getVpxApiId, &vpxApi);
   msgApi->ReleaseMsgID(getVpxApiId);
   if (vpxApi)
   {
      VPXInfo vpxInfo {};
      vpxApi->GetVpxInfo(&vpxInfo);
      prefPath = vpxInfo.prefPath ? vpxInfo.prefPath : "";
   }

   msgApi->RegisterSetting(endpointId, &zeDMDProp);
   msgApi->RegisterSetting(endpointId, &zeDMDDeviceFolderProp);
   msgApi->RegisterSetting(endpointId, &zeDMDDebugFolderProp);
   msgApi->RegisterSetting(endpointId, &zeDMDBrightnessFolderProp);
   msgApi->RegisterSetting(endpointId, &zeDMDWiFiEnabledProp);
   msgApi->RegisterSetting(endpointId, &zeDMDWiFiAddrFolderProp);
   msgApi->RegisterSetting(endpointId, &zeDMDSPIEnabledProp);
   msgApi->RegisterSetting(endpointId, &zeDMDSPISpeedProp);
   msgApi->RegisterSetting(endpointId, &zeDMDSPIFramePauseProp);
   msgApi->RegisterSetting(endpointId, &zeDMDSPIWidthProp);
   msgApi->RegisterSetting(endpointId, &zeDMDSPIHeightProp);
   msgApi->RegisterSetting(endpointId, &pixelcadeProp);
   msgApi->RegisterSetting(endpointId, &pixelcadeDeviceProp);
   msgApi->RegisterSetting(endpointId, &pin2dmdProp);
   msgApi->RegisterSetting(endpointId, &pinDMD2Prop);
   msgApi->RegisterSetting(endpointId, &pinDMD3Prop);
   msgApi->RegisterSetting(endpointId, &pinDMD3DeviceProp);
   msgApi->RegisterSetting(endpointId, &dmdExtStreamProp);
   msgApi->RegisterSetting(endpointId, &dmdExtStreamUrlProp);
   msgApi->RegisterSetting(endpointId, &dmdExtStreamRetryProp);
   msgApi->RegisterSetting(endpointId, &dmdExtStreamRetryIntervalProp);
   msgApi->RegisterSetting(endpointId, &dmdServerFolderProp);
   msgApi->RegisterSetting(endpointId, &dmdServerAddrFolderProp);
   msgApi->RegisterSetting(endpointId, &dmdServerPortFolderProp);

   msgApi->RegisterSetting(endpointId, &findDisplaysProp);
   msgApi->RegisterSetting(endpointId, &lumTintRProp);
   msgApi->RegisterSetting(endpointId, &lumTintGProp);
   msgApi->RegisterSetting(endpointId, &lumTintBProp);
   msgApi->RegisterSetting(endpointId, &dumpDMDTxtProp);
   msgApi->RegisterSetting(endpointId, &dumpDMDLumProp);
   msgApi->RegisterSetting(endpointId, &dumpDMDRgb888Prop);
   msgApi->RegisterSetting(endpointId, &dumpDMDRawProp);
   msgApi->RegisterSetting(endpointId, &dumpPathProp);

   dmdSource = std::make_unique<CtrlItemConsumer<DisplaySrcId>>(
      msgApi, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG,
      [](std::vector<DisplaySrcId>& items) { SelectSource(items); },
      []() { },
      []() { dmdSource->With([](const std::vector<DisplaySrcId>& items) {
            if (items.empty())
            {
               LOGI("No DMD source selected");
               return;
            }
            const DisplaySrcId& dmdSrc = items.front();
            LOGI(std::format("DMD source selected [endpointId={}.{}, {}x{} fmt={}]", dmdSrc.id.endpointId, dmdSrc.id.resId, dmdSrc.width, dmdSrc.height, dmdSrc.frameFormat));
            if (dmdDispatcher == nullptr)
               dmdDispatcher = std::make_unique<DMDUtilDispatcher>();
         }); });
   dmdSource->Subscribe();

   controllers = std::make_unique<CtrlItemConsumer<ControllerDef>>(
      msgApi, endpointId, CTLPI_CONTROLLERS_GET_MSG, CTLPI_CONTROLLERS_ON_CHG_MSG,
      [](std::vector<ControllerDef>& items)
      {
         const string pinmamePrefix(PMPI_GAMEID_PREFIX);
         std::erase_if(items, [&pinmamePrefix](const ControllerDef& src) { return !string(src.gameId).starts_with(pinmamePrefix); });
      },
      []() { },
      []() { UpdateRomName(); });
   controllers->Subscribe();
}

MSGPI_EXPORT void MSGPIAPI DMDUtilPluginUnload()
{
   dmdDispatcher = nullptr;
   controllers->Unsubscribe();
   controllers = nullptr;
   dmdSource->Unsubscribe();
   dmdSource = nullptr;
   vpxApi = nullptr;
   msgApi = nullptr;
}
