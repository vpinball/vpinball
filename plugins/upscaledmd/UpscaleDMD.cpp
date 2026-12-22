// license:GPLv3+

#include "plugins/MsgPlugin.h"
#include "plugins/ColorSpace.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/LoggingPlugin.h"

#include <format>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <string>
#include <cstring>
#include <cstdint>
#include <sstream>
#include <cstdarg>
#if defined(__APPLE__) || defined(__linux__) || defined(__ANDROID__)
#include <pthread.h>
#endif
#include <cassert>

#include "xbrz/xbrz.h"

#include "super-xbr/super-xbr.h"

#include "scalefx/scalefx.h"

#include "mmpx/mmpx.h"

#include "plugins/ResURIResolver.h"
#include "plugins/ThreadName.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <locale>
#endif

LPI_USE_CPP();
#define LOGD UpscaleDMD::LPI_LOGD_CPP
#define LOGI UpscaleDMD::LPI_LOGI_CPP
#define LOGW UpscaleDMD::LPI_LOGW_CPP
#define LOGE UpscaleDMD::LPI_LOGE_CPP

///////////////////////////////////////////////////////////////////////////////
//
// UpscaleDMD plugin: upscale DMD content to a high res DMD or a LCD/CRT display
//
// This plugin only relies on the generic messaging plugin API and the generic
// controller display and segment API. It listens for DMD source and,
// when found, provides a corresponding display source.
//
// All rendering is done by an ancillary thread, causing a one frame delay, but
// avoiding CPU load on the main thread.

namespace UpscaleDMD
{

using namespace std::string_literals;
using namespace std::string_view_literals;
using namespace PinballPlugin::Controller;

static const MsgPluginAPI* msgApi = nullptr;
static uint32_t endpointId;

static std::unique_ptr<CtrlItemConsumer<DisplaySrcId>> dmdSource;
static std::unique_ptr<class DMDUpscaler> upscaler;

enum UpscalerMode
{
   UM_Disabled,
   UM_ScaleFX_AA,
   UM_ScaleFX_3x,
   UM_MMPX_2x,
   UM_xBRZ_2x,
   UM_xBRZ_3x,
   UM_xBRZ_4x,
   UM_xBRZ_5x,
   UM_xBRZ_6x,
   UM_SuperXBR_2x
};
static const char* upscalerNames[] = { "Disabled", "ScaleFX AA 1x", "ScaleFX 3x", "MMPX 2x", "xBRZ 2x", "xBRZ 3x", "xBRZ 4x", "xBRZ 5x", "xBRZ 6x", "Super-XBR 2x" };
static constexpr int scaleFactors[] = { 1, 1, 3, 2, 2, 3, 4, 5, 6, 2 };
static UpscalerMode upscalerMode = UM_Disabled;
static UpscalerMode nextUpscalerMode = UM_Disabled;
static int GetUpscalerMode() { return (int)nextUpscalerMode; }
static void SetUpscalerMode(int v)
{
   const UpscalerMode mode = static_cast<UpscalerMode>(v);
   if (nextUpscalerMode != mode)
   {
      // Force a DMD source update (refresh would discard selecting the same source but with a different upscaler)
      dmdSource->Unsubscribe();
      nextUpscalerMode = mode;
      dmdSource->Subscribe();
   }
}
MSGPI_ENUM_SETTING(upscaleModeProp, "UpscaleMode", "Mode", "Upscaling filter and factor applied to the DMD (Disabled = original resolution)", true, 0, std::size(scaleFactors), upscalerNames, 0, GetUpscalerMode, SetUpscalerMode);

LPI_USE_CPP();
LPI_IMPLEMENT_CPP // Implement shared log support


#ifdef _WIN32
static void SetThreadName(const std::string& name)
{
   PinballPlugin::SetCurrentThreadName(name);
}
#else
static void SetThreadName(const std::string& name)
{
#ifdef __APPLE__
   pthread_setname_np(name.c_str());
#elif defined(__linux__) || defined(__ANDROID__)
   pthread_setname_np(pthread_self(), name.c_str());
#endif
}
#endif


class DMDUpscaler
{
public:
   DMDUpscaler(const DisplaySrcId& dmdSrc)
      : m_dmdSrc(dmdSrc)
      , m_upscaledDmd(msgApi, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG)
   {
      m_frameFormat = m_dmdSrc.frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F ? CTLPI_DISPLAY_FORMAT_LUM32F : CTLPI_DISPLAY_FORMAT_SBGRA8888;
      LOGI(std::format("DMD Upscaler setup for source [endpointId={}.{}, {}x{} fmt={}]", m_dmdSrc.id.endpointId, m_dmdSrc.id.resId, m_dmdSrc.width, m_dmdSrc.height, m_dmdSrc.frameFormat));

      const DisplaySrcId displayId = { //
         .id = { { endpointId, 0 } },
         .overrideId = m_dmdSrc.id,
         .width = m_dmdSrc.width * scaleFactors[upscalerMode],
         .height = m_dmdSrc.height * scaleFactors[upscalerMode],
         .hardware = m_dmdSrc.hardware,
         .callContext = this,
         .frameFormat = m_frameFormat,
         .GetRenderFrame = &Trampoline<&DMDUpscaler::GetRenderFrame>::Call
      };

      m_rgbaSrcFrame.resize(m_dmdSrc.width * m_dmdSrc.height);
      m_rgbaDstFrame.resize(displayId.width * displayId.height);
      m_targetBuffer = 1;
      if (m_frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F)
      {
         m_lumFrame[0].resize(displayId.width * displayId.height);
         m_lumFrame[1].resize(displayId.width * displayId.height);
         memset(m_lumFrame[0].data(), 0, m_lumFrame[0].size() * sizeof(float));
         m_renderedFrame.store(m_lumFrame[0].data());
      }
      else
      {
         m_bgraFrame[0].assign(displayId.width * displayId.height, 0xFF000000u);
         m_bgraFrame[1].resize(displayId.width * displayId.height);
         m_renderedFrame.store(m_bgraFrame[0].data());
      }
      m_upscaledDmd.AddItem(displayId);

      m_renderThread = std::thread(&DMDUpscaler::RenderThread, this);
   }

   ~DMDUpscaler()
   {
      {
         std::lock_guard lock(m_mutex);
         m_isRunning = false;
      }
      m_updateCondVar.notify_all();
      if (m_renderThread.joinable())
         m_renderThread.join();
      m_upscaledDmd.ClearItems();
   }

private:
   void RenderThread()
   {
      SetThreadName("UpscaleDMD.RenderThread"s);
      for (;;)
      {
         {
            std::unique_lock lock(m_mutex);
            m_updateCondVar.wait(lock, [this] { return m_upscaleRequested || !m_isRunning; });
            m_upscaleRequested = false;
            if (!m_isRunning)
               break;
            lock.unlock();
         }

         dmdSource->With([this](const std::vector<DisplaySrcId>& dmds){ ProcessFrame(); });
      }
   }
   
   void ProcessFrame()
   {
      // Request last frame and process it
      const DisplayFrame srcFrame = m_dmdSrc.GetRenderFrame(m_dmdSrc.callContext);
      if (srcFrame.frame == nullptr || srcFrame.frameId == m_renderFrameId)
         return;
      m_renderFrameId = srcFrame.frameId;

      const unsigned int dmdSrcSize = m_dmdSrc.width * m_dmdSrc.height;
      // Colour pixels are packed as each upscaler reads them: xBRZ takes 0x00RRGGBB (b,g,r,a bytes, which is also the output
      // format), ScaleFX and Super-XBR red in the low byte, MMPX either
      const bool bgra = (upscalerMode == UpscalerMode::UM_MMPX_2x) || (upscalerMode >= UpscalerMode::UM_xBRZ_2x && upscalerMode <= UpscalerMode::UM_xBRZ_6x);
      const auto pack = [bgra](const uint32_t r, const uint32_t g, const uint32_t b)
      { return 0xFF000000u | (g << 8) | (bgra ? ((r << 16) | b) : ((b << 16) | r)); };
      if (m_dmdSrc.frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F)
      {
         const float* const __restrict frame = static_cast<const float*>(srcFrame.frame);
         // Monochrome frames are provided as linear luminance while upscalers expect sRGB data,
         // so they are converted to sRGB for upscaling and back afterwards. The difference is
         // really visible when upscaling is null (ScaleFX AA) or low, and matters less as the
         // upscale factor goes up - where the conversion also costs the most, since it runs
         // over the upscaled frame on the way back
         if (upscalerMode == UpscalerMode::UM_ScaleFX_AA || upscalerMode == UpscalerMode::UM_ScaleFX_3x)
         { // Lum32F in float -> sLum8 in uint32_t
            for (unsigned int ofs = 0; ofs < dmdSrcSize; ++ofs)
               m_rgbaSrcFrame[ofs] = VPXColorSpace::LinearToSRGB(frame[ofs]);
         }
         else
         {
            for (unsigned int ofs = 0; ofs < dmdSrcSize; ++ofs)
            {
               const uint32_t lum = VPXColorSpace::LinearToSRGB(frame[ofs]);
               m_rgbaSrcFrame[ofs] = lum | (lum << 8) | (lum << 16) | 0xFF000000u;
            }
         }
      }
      else if (m_dmdSrc.frameFormat == CTLPI_DISPLAY_FORMAT_SRGB888)
      {
         const uint8_t* const __restrict frame = static_cast<const uint8_t*>(srcFrame.frame);
         for (unsigned int ofs = 0; ofs < dmdSrcSize; ++ofs)
         {
            m_rgbaSrcFrame[ofs] = pack(frame[ofs * 3 + 0], frame[ofs * 3 + 1], frame[ofs * 3 + 2]);
         }
      }
      else if (m_dmdSrc.frameFormat == CTLPI_DISPLAY_FORMAT_SBGRA8888)
      {
         const uint32_t* const __restrict frame = static_cast<const uint32_t*>(srcFrame.frame);
         for (unsigned int ofs = 0; ofs < dmdSrcSize; ++ofs)
         {
            const uint32_t p = frame[ofs];
            m_rgbaSrcFrame[ofs] = pack((p >> 16) & 0xFFu, (p >> 8) & 0xFFu, p & 0xFFu);
         }
      }
      else if (m_dmdSrc.frameFormat == CTLPI_DISPLAY_FORMAT_SRGB565)
      {
         static constexpr uint8_t lum32[]
            = { 0, 8, 16, 25, 33, 41, 49, 58, 66, 74, 82, 90, 99, 107, 115, 123, 132, 140, 148, 156, 165, 173, 181, 189, 197, 206, 214, 222, 230, 239, 247, 255 };
         static constexpr uint8_t lum64[] = { 0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 45, 49, 53, 57, 61, 65, 69, 73, 77, 81, 85, 89, 93, 97, 101, 105, 109, 113, 117, 121, 125, 130,
            134, 138, 142, 146, 150, 154, 158, 162, 166, 170, 174, 178, 182, 186, 190, 194, 198, 202, 206, 210, 215, 219, 223, 227, 231, 235, 239, 243, 247, 251, 255 };
         const uint16_t* const __restrict frame = static_cast<const uint16_t*>(srcFrame.frame);
         for (unsigned int ofs = 0; ofs < dmdSrcSize; ++ofs)
         {
            const uint16_t rgb565 = frame[ofs];
            m_rgbaSrcFrame[ofs] = pack(lum32[(rgb565 >> 11) & 0x1F], lum64[(rgb565 >> 5) & 0x3F], lum32[rgb565 & 0x1F]);
         }
      }

      switch (upscalerMode)
      {
      case UpscalerMode::UM_Disabled:
         assert(false); // As this thread is supposed to be stopped when there is no upscaling to be done
         break;

      case UpscalerMode::UM_ScaleFX_AA:
         scalefx::upscale<false>(m_rgbaSrcFrame.data(), m_rgbaDstFrame.data(), m_dmdSrc.width, m_dmdSrc.height, m_frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F);
         break;

      case UpscalerMode::UM_ScaleFX_3x:
         scalefx::upscale<true>(m_rgbaSrcFrame.data(), m_rgbaDstFrame.data(), m_dmdSrc.width, m_dmdSrc.height, m_frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F);
         break;

      case UpscalerMode::UM_MMPX_2x:
      {
         mmpx::MMPXAlgorithm a;
         a.run(m_rgbaSrcFrame.data(), m_rgbaDstFrame.data(), m_dmdSrc.width, m_dmdSrc.height);
      }
      break;

      case UpscalerMode::UM_SuperXBR_2x: superxbr::scale<2, false>(m_rgbaSrcFrame.data(), m_rgbaDstFrame.data(), m_dmdSrc.width, m_dmdSrc.height); break;

      case UpscalerMode::UM_xBRZ_2x:
      case UpscalerMode::UM_xBRZ_3x:
      case UpscalerMode::UM_xBRZ_4x:
      case UpscalerMode::UM_xBRZ_5x:
      case UpscalerMode::UM_xBRZ_6x: xbrz::scale(scaleFactors[upscalerMode], m_rgbaSrcFrame.data(), m_rgbaDstFrame.data(), m_dmdSrc.width, m_dmdSrc.height, xbrz::ColorFormat::rgb); break;
      }

      if (m_frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F)
      { // sLum8 in uint32_t -> Lum32F in float
         const size_t displaySize = m_lumFrame[m_targetBuffer].size();
         for (size_t ofs = 0; ofs < displaySize; ++ofs)
            m_lumFrame[m_targetBuffer][ofs] = VPXColorSpace::SRGBToLinear(m_rgbaDstFrame[ofs] & 0xFFu);
         m_renderedFrame.store(m_lumFrame[m_targetBuffer].data());
      }
      else
      { // To b,g,r,a bytes, opaque (xBRZ does not keep alpha): only red and blue to swap when packed with red in the low byte
         const size_t displaySize = m_bgraFrame[m_targetBuffer].size();
         const uint32_t* const __restrict src = m_rgbaDstFrame.data();
         uint32_t* const __restrict dst = m_bgraFrame[m_targetBuffer].data();
         if (bgra)
            for (size_t ofs = 0; ofs < displaySize; ++ofs)
               dst[ofs] = src[ofs] | 0xFF000000u;
         else
            for (size_t ofs = 0; ofs < displaySize; ++ofs)
            {
               const uint32_t col = src[ofs];
               dst[ofs] = 0xFF000000u | (col & 0x0000FF00u) | ((col & 0xFFu) << 16) | ((col >> 16) & 0xFFu);
            }
         m_renderedFrame.store(m_bgraFrame[m_targetBuffer].data());
      }
      m_targetBuffer = 1 - m_targetBuffer;
   }

   DisplayFrame GetRenderFrame()
   {
      {
         std::lock_guard lock(m_mutex);
         m_upscaleRequested = true;
      }
      m_updateCondVar.notify_all();
      return { m_renderFrameId, m_renderedFrame.load() };
   }
   
   const DisplaySrcId m_dmdSrc;
   CtrlItemProvider<DisplaySrcId> m_upscaledDmd;
   
   std::thread m_renderThread;
   std::condition_variable m_updateCondVar;
   std::mutex m_mutex;
   bool m_upscaleRequested = false;
   bool m_isRunning = true;

   unsigned int m_renderFrameId = 0;
   unsigned int m_frameFormat = 0;
   std::atomic<void*> m_renderedFrame;
   std::vector<uint32_t> m_rgbaSrcFrame;
   std::vector<uint32_t> m_rgbaDstFrame;
   unsigned int m_targetBuffer = 0; // Double buffering to avoid tearing when the upscaler thread is running while the display thread is reading the last frame
   std::vector<uint32_t> m_bgraFrame[2]; // b,g,r,a bytes (CTLPI_DISPLAY_FORMAT_SBGRA8888)
   std::vector<float> m_lumFrame[2];
};

}

using namespace UpscaleDMD;

MSGPI_EXPORT void MSGPIAPI UpscaleDMDPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api)
{
   msgApi = api;
   endpointId = sessionId;
   LPISetup(endpointId, api);
   dmdSource = std::make_unique<CtrlItemConsumer<DisplaySrcId>>(
      msgApi, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG,
      [](std::vector<DisplaySrcId>& items)
      {
         if (nextUpscalerMode == UpscalerMode::UM_Disabled)
         {
            items.clear();
            return;
         }
         // Select default DMD as defined by the ResURIResolver, excluding ourself if already running, and any
         // video screen: The upscalers are for reconstructing dot matrix art only (for now)
         std::erase_if(items,
            [](const DisplaySrcId& src)
            {
               const unsigned int family = src.hardware & CTLPI_DISPLAY_HARDWARE_FAMILY_MASK;
               return src.id.endpointId == endpointId || family == CTLPI_DISPLAY_HARDWARE_CRT_DISPLAY || family == CTLPI_DISPLAY_HARDWARE_LCD_DISPLAY;
            });
         const DisplaySrcId* displaySource = PinballPlugin::ResURIResolver::GetDefaultDisplaySource(items);
         items.clear();
         if (displaySource)
            items.push_back(*displaySource);
      },
      []() { upscaler = nullptr; },
      []()
      {
         upscalerMode = nextUpscalerMode;
         dmdSource->With(
            [](const std::vector<DisplaySrcId>& items)
            {
               if (!items.empty())
                  upscaler = std::make_unique<DMDUpscaler>(items.front());
            });
      });
   dmdSource->Subscribe();
   msgApi->RegisterSetting(endpointId, &upscaleModeProp);
}

MSGPI_EXPORT void MSGPIAPI UpscaleDMDPluginUnload()
{
   dmdSource->Unsubscribe();
   dmdSource = nullptr;
   msgApi = nullptr;
}
