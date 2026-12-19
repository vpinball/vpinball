#include "FlexDMD.h"
#include "UltraDMD.h"
#include "actors/Group.h"
#include "actors/Label.h"
#include "actors/Frame.h"
#include "actors/Image.h"
#include "actors/ImageSequence.h"
#include "actors/GIFImage.h"
#include "actors/Video.h"
#include "resources/AssetManager.h"
#include "plugins/ColorSpace.h"

#include <bit>
#include <format>

#include <SDL3/SDL_timer.h>

namespace Flex {

FlexDMD::FlexDMD(const MsgPluginAPI* msgApi, unsigned int endpointId, VPXPluginAPI* vpxApi)
   : m_vpxApi(vpxApi)
   , m_endpointId(endpointId)
   , m_dmdProvider(msgApi, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG)
   , m_segProvider(msgApi, endpointId, CTLPI_SEG_GET_SRC_MSG, CTLPI_SEG_ON_SRC_CHG_MSG)
{
   m_pStage = new Group(this, "Stage"s);
   m_pStage->SetSize(m_width, m_height);
   m_pAssetManager = new AssetManager(m_vpxApi);
}

FlexDMD::~FlexDMD()
{
   SetRun(false);
   StopRenderThread();
   m_pStage->Release();
   DiscardFrames();
   delete m_pAssetManager;
   delete m_pSurface;
   if (m_onDestroyHandler != nullptr)
      m_onDestroyHandler(this);
}

void FlexDMD::SetRun(bool run)
{
   if (run == m_run)
      return;

   m_segProvider.ClearItems();
   m_dmdProvider.ClearItems();

   {
      std::lock_guard renderLock(m_renderMutex);
      m_run = run;
      if (m_run) {
         m_lastRenderTick = SDL_GetTicks();
         m_pStage->SetOnStage(true);
      }
      else {
         StopRenderThread();
         m_pAssetManager->ClearAll();
         m_pStage->SetOnStage(false);
      }
   }

   AdvertiseDisplay();
}

void FlexDMD::SetShow(bool v)
{
   if (m_show == v)
      return;

   m_segProvider.ClearItems();
   m_dmdProvider.ClearItems();

   m_show = v;

   AdvertiseDisplay();
}

void FlexDMD::SetWidth(int w)
{
   if (m_width == w)
      return;

   m_dmdProvider.ClearItems();
   m_segProvider.ClearItems();

   {
      std::lock_guard renderLock(m_renderMutex);
      m_width = w;
      m_pStage->SetSize(m_width, m_height);
      DiscardFrames();
   }

   AdvertiseDisplay();
}

void FlexDMD::SetHeight(int h)
{
   if (m_height == h)
      return;

   m_dmdProvider.ClearItems();
   m_segProvider.ClearItems();

   {
      std::lock_guard renderLock(m_renderMutex);
      m_height = h;
      m_pStage->SetSize(m_width, m_height);
      DiscardFrames();
   }

   AdvertiseDisplay();
}

void FlexDMD::SetRenderMode(RenderMode renderMode)
{
   if (m_renderMode == renderMode)
      return;

   m_dmdProvider.ClearItems();
   m_segProvider.ClearItems();

   {
      std::lock_guard renderLock(m_renderMutex);
      m_renderMode = renderMode;
      DiscardFrames();
   }

   AdvertiseDisplay();
}

DisplayFrame FlexDMD::GetRenderFrame(void* callContext)
{
   auto ctx = static_cast<CallContext*>(callContext);
   FlexDMD* me = ctx->me;
   // Request the render thread to render a frame, and serve the latest rendered one
   {
      std::lock_guard requestLock(me->m_requestMutex);
      me->m_renderRequested = true;
   }
   me->m_requestCond.notify_one();
   return { me->m_frameId, ctx->renderFrame };
}

DisplayFrame FlexDMD::GetIdentifyFrame(void* callContext)
{
   FlexDMD* me = static_cast<CallContext*>(callContext)->me;
   {
      std::lock_guard requestLock(me->m_requestMutex);
      me->m_renderRequested = true;
   }
   me->m_requestCond.notify_one();
   return { me->m_frameId, me->m_idFrame.data() };
}

SegDisplayFrame FlexDMD::GetSegState(void* callContext)
{
   static const int sizes[17][14] = {
      {}, // RenderMode_DMD_GRAY_2
      {}, // RenderMode_DMD_GRAY_4
      {}, // RenderMode_DMD_RGB
      { 16, 16 }, // RenderMode_SEG_2x16Alpha
      { 20, 20 }, // RenderMode_SEG_2x20Alpha
      { 7, 7, 7, 7 }, // RenderMode_SEG_2x7Alpha_2x7Num
      { 7, 7, 7, 7, 1, 1, 1, 1 }, // RenderMode_SEG_2x7Alpha_2x7Num_4x1Num
      { 7, 7, 7, 7, 1, 1, 1, 1 }, // RenderMode_SEG_2x7Num_2x7Num_4x1Num
      { 7, 7, 7, 7, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}, // RenderMode_SEG_2x7Num_2x7Num_10x1Num
      { 7, 7, 7, 7, 1, 1, 1, 1 }, // RenderMode_SEG_2x7Num_2x7Num_4x1Num_gen7
      { 7, 7, 7, 7, 1, 1, 1, 1 }, // RenderMode_SEG_2x7Num10_2x7Num10_4x1Num
      { 6, 6, 6, 6, 1, 1, 1, 1 }, // RenderMode_SEG_2x6Num_2x6Num_4x1Num
      { 6, 6, 6, 6, 1, 1, 1, 1 }, // RenderMode_SEG_2x6Num10_2x6Num10_4x1Num
      { 7, 7, 7, 7 }, // RenderMode_SEG_4x7Num10
      { 6, 6, 6, 6, 1, 1, 1, 1 }, // RenderMode_SEG_6x4Num_4x1Num
      { 7, 7, 1, 1, 1, 1, 16 }, // RenderMode_SEG_2x7Num_4x1Num_1x16Alpha,
      { 16, 16, 7 }, // RenderMode_SEG_1x16Alpha_1x16Num_1x7Num
   };
   auto ctx = static_cast<CallContext*>(callContext);
   FlexDMD* me = ctx->me;
   // Update the display state unless the client is mutating it (between LockRenderThread/UnlockRenderThread)
   std::unique_lock renderLock(me->m_renderMutex, std::try_to_lock);
   if (renderLock.owns_lock())
   {
      const uint32_t subId = ctx->index;
      int pos = 0;
      float* __restrict lum = ctx->segFrame;
      for (uint32_t i = 0; i < subId; i++)
         pos += sizes[me->GetRenderMode()][i];
      for (int i = 0; i < sizes[me->GetRenderMode()][subId]; i++)
      {
         uint16_t v = me->m_segData[pos + i];
         for (int j = 0; j < 16; j++, v >>= 1)
            lum[i * 16 + j] = (v & 1) ? 1.f : 0.f;
      }
      ctx->segFrameId = me->m_frameId;
   }
   return { ctx->segFrameId, ctx->segFrame };
}

void FlexDMD::AdvertiseDisplay()
{
   assert(m_segProvider.GetItems().empty());
   assert(m_dmdProvider.GetItems().empty());

   if (!m_run || !m_show)
   {
      StopRenderThread();
      return;
   }

   m_callContexts.clear();
   if (GetRenderMode() == RenderMode_DMD_GRAY_2 || GetRenderMode() == RenderMode_DMD_GRAY_4 || GetRenderMode() == RenderMode_DMD_RGB)
   {
      {
         // Allocate the advertised frame backing store, so that requests always return a valid frame
         std::lock_guard renderLock(m_renderMutex);
         if (m_rgbFrame == nullptr)
            m_rgbFrame = new uint8_t[m_width * m_height * 3]();
         if (m_idFrame.empty())
            m_idFrame.resize(m_width * m_height);
         m_callContexts.emplace_back(this, 0, m_rgbFrame);
      }
      m_dmdProvider.SetItem({ //
         .id = { .endpointId = m_endpointId, .resId = GetId() << 8 },
         .overrideId = { },
         .width = static_cast<unsigned int>(m_width),
         .height = static_cast<unsigned int>(m_height),
         .callContext = &m_callContexts[0],
         .frameFormat = CTLPI_DISPLAY_FORMAT_SRGB888,
         .GetRenderFrame = GetRenderFrame,
         .identifyFormat = GetRenderMode() == RenderMode_DMD_GRAY_2 ? CTLPI_DISPLAY_ID_FORMAT_BITPLANE2 : CTLPI_DISPLAY_ID_FORMAT_BITPLANE4,
         .GetIdentifyFrame = GetIdentifyFrame });
      StartRenderThread();
      return;
   }

   StopRenderThread();
   std::vector<SegSrcId> segSrcs;
   auto AddSegSrc = [this, &segSrcs](uint32_t displayIndex, int nDisplays, unsigned int nElements, SegElementType type)
   {
      SegSrcId src = { };
      src.id = { .endpointId = m_endpointId, .resId = (GetId() << 8) | displayIndex };
      src.groupId = { m_endpointId, GetId() };
      src.hardware = CTLPI_SEG_HARDWARE_UNKNOWN;
      src.nElements = nElements;
      for (unsigned int j = 0; j < nElements; j++)
         src.elementType[j] = type;
      src.GetState = GetSegState;
      segSrcs.push_back(src);
      m_callContexts.emplace_back(this, displayIndex, nullptr);
   };
   switch (GetRenderMode())
   {
   case RenderMode_SEG_2x16Alpha:
      AddSegSrc(0, 2, 16, CTLPI_SEG_LAYOUT_14D);
      AddSegSrc(1, 2, 16, CTLPI_SEG_LAYOUT_14D);
      break;
   case RenderMode_SEG_2x20Alpha:
      AddSegSrc(0, 2, 20, CTLPI_SEG_LAYOUT_14D);
      AddSegSrc(1, 2, 20, CTLPI_SEG_LAYOUT_14D);
      break;
   case RenderMode_SEG_2x7Alpha_2x7Num:
      AddSegSrc(0, 4, 7, CTLPI_SEG_LAYOUT_14D);
      AddSegSrc(1, 4, 7, CTLPI_SEG_LAYOUT_14D);
      AddSegSrc(2, 4, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(3, 4, 7, CTLPI_SEG_LAYOUT_7C);
      break;
   case RenderMode_SEG_2x7Alpha_2x7Num_4x1Num:
      AddSegSrc(0, 6, 7, CTLPI_SEG_LAYOUT_14D);
      AddSegSrc(1, 6, 7, CTLPI_SEG_LAYOUT_14D);
      AddSegSrc(2, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(3, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(4, 6, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(5, 6, 2, CTLPI_SEG_LAYOUT_7C);
      break;
   case RenderMode_SEG_2x7Num_2x7Num_4x1Num:
      AddSegSrc(0, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(1, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(2, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(3, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(4, 6, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(5, 6, 2, CTLPI_SEG_LAYOUT_7C);
      break;
   case RenderMode_SEG_2x7Num_2x7Num_10x1Num:
      AddSegSrc(0, 9, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(1, 9, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(2, 9, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(3, 9, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(4, 9, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(5, 9, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(6, 9, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(7, 9, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(8, 9, 2, CTLPI_SEG_LAYOUT_7C);
      break;
   case RenderMode_SEG_2x7Num_2x7Num_4x1Num_gen7:
      AddSegSrc(0, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(1, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(2, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(3, 6, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(4, 6, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(5, 6, 2, CTLPI_SEG_LAYOUT_7C);
      break;
   case RenderMode_SEG_2x7Num10_2x7Num10_4x1Num:
      AddSegSrc(0, 6, 7, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(1, 6, 7, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(2, 6, 7, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(3, 6, 7, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(4, 6, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(5, 6, 2, CTLPI_SEG_LAYOUT_7C);
      break;
   case RenderMode_SEG_2x6Num_2x6Num_4x1Num:
      AddSegSrc(0, 6, 6, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(1, 6, 6, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(2, 6, 6, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(3, 6, 6, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(4, 6, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(5, 6, 2, CTLPI_SEG_LAYOUT_7C);
      break;
   case RenderMode_SEG_2x6Num10_2x6Num10_4x1Num:
      AddSegSrc(0, 6, 6, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(1, 6, 6, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(2, 6, 6, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(3, 6, 6, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(4, 6, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(5, 6, 2, CTLPI_SEG_LAYOUT_7C);
      break;
   case RenderMode_SEG_4x7Num10:
      AddSegSrc(0, 4, 7, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(1, 4, 7, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(2, 4, 7, CTLPI_SEG_LAYOUT_9C);
      AddSegSrc(3, 4, 7, CTLPI_SEG_LAYOUT_9C);
      break;
   case RenderMode_SEG_6x4Num_4x1Num:
      AddSegSrc(0, 6, 4, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(1, 6, 4, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(2, 6, 4, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(3, 6, 4, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(4, 6, 4, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(5, 6, 4, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(4, 6, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(5, 6, 2, CTLPI_SEG_LAYOUT_7C);
      break;
   case RenderMode_SEG_2x7Num_4x1Num_1x16Alpha:
      AddSegSrc(0, 5, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(1, 5, 7, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(2, 5, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(3, 5, 2, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(4, 5, 16, CTLPI_SEG_LAYOUT_14D);
      break;
   case RenderMode_SEG_1x16Alpha_1x16Num_1x7Num:
      AddSegSrc(0, 3, 16, CTLPI_SEG_LAYOUT_14D);
      AddSegSrc(1, 3, 16, CTLPI_SEG_LAYOUT_7C);
      AddSegSrc(2, 3, 7, CTLPI_SEG_LAYOUT_7C);
      break;
   default: break;
   }
   for (size_t i = 0; i < segSrcs.size(); i++)
      segSrcs[i].callContext = &m_callContexts[i];
   m_segProvider.AddItems(segSrcs);
}

void FlexDMD::StartRenderThread()
{
   if (m_renderThread.joinable())
      return;
   {
      std::lock_guard requestLock(m_requestMutex);
      m_renderThreadStop = false;
      m_renderRequested = true; // Render a first frame
   }
   m_renderThread = std::thread(&FlexDMD::RenderLoop, this);
}

void FlexDMD::StopRenderThread()
{
   {
      std::lock_guard requestLock(m_requestMutex);
      if (!m_renderThread.joinable())
         return;
      m_renderThreadStop = true;
   }
   m_requestCond.notify_all();
   m_renderThread.join();
}

void FlexDMD::RenderLoop()
{
   std::unique_lock requestLock(m_requestMutex);
   while (!m_renderThreadStop)
   {
      m_requestCond.wait(requestLock, [this] { return m_renderThreadStop || m_renderRequested; });
      if (m_renderThreadStop)
         break;
      m_renderRequested = false;
      requestLock.unlock();
      {
         // Only render when the client is not mutating the scene graph (between LockRenderThread/UnlockRenderThread).
         // Try-locking also guarantees that the render thread never blocks on the lock, allowing it to be stopped
         // and joined even while the client holds it.
         std::unique_lock renderLock(m_renderMutex, std::try_to_lock);
         if (renderLock.owns_lock())
         {
            Render();
            if (m_renderMode == RenderMode_DMD_RGB)
               UpdateRGBFrame();
            else if ((m_renderMode == RenderMode_DMD_GRAY_2) || (m_renderMode == RenderMode_DMD_GRAY_4))
               UpdateColoredGrayFrame();
            UpdateIdentifyFrame();
         }
      }
      requestLock.lock();
   }
}

void FlexDMD::Render()
{
   // Must only be called with the render lock acquired
   if (!m_run)
      return;
   uint64_t tick = SDL_GetTicks();
   uint64_t elapsedMs = tick - m_lastRenderTick;
   if (elapsedMs > 2)
   {
      m_frameId++;
      m_lum8FrameDirty = m_lumFP32FrameDirty = m_lumFrameDirty = m_rgbFrameDirty = m_rgbaFrameDirty = m_idFrameDirty = true;
      m_lastRenderTick = tick;
      m_pStage->Update((float)((double)elapsedMs / 1000.0));
      if (m_pSurface == nullptr)
      {
         SDL_Surface* pSurface = SDL_CreateSurface(m_width, m_height, SDL_PIXELFORMAT_RGB24);
         m_pSurface = new Flex::SurfaceGraphics(pSurface);
      }
      if (m_clear)
      {
         m_pSurface->SetColor(RGB(0, 0, 0));
         m_pSurface->Clear();
      }
      m_pStage->Draw(m_pSurface);
   }
}

uint8_t* FlexDMD::UpdateLum8Frame()
{
   if ((m_lum8Frame != nullptr) && !m_lum8FrameDirty)
      return m_lum8Frame;
   if (m_lum8Frame == nullptr)
      m_lum8Frame = new uint8_t[m_width * m_height];
   UpdateLumFP32Frame();
   if (m_lumFP32Frame == nullptr)
      return m_lum8Frame;
   m_lum8FrameDirty = false;
   const float* __restrict src = m_lumFP32Frame;
   uint8_t* __restrict dst = m_lum8Frame;
   for (int o = 0; o < m_height * m_width; o++)
      *dst++ = static_cast<uint8_t>(static_cast<float>(*src++) * 255.0f);
   return m_lum8Frame;
}

float* FlexDMD::UpdateLumFP32Frame()
{
   if ((m_lumFP32Frame != nullptr) && !m_lumFP32FrameDirty)
      return m_lumFP32Frame;
   if (m_lumFP32Frame == nullptr)
      m_lumFP32Frame = new float[m_width * m_height];
   if (m_pSurface == nullptr)
      return m_lumFP32Frame;
   m_lumFP32FrameDirty = false;
   SDL_Surface* surf = m_pSurface->GetSurface();
   SDL_LockSurface(surf);
   float* __restrict dst = m_lumFP32Frame;
   for (int y = 0; y < m_height; ++y)
   {
      const uint8_t* __restrict src = static_cast<const uint8_t*>(surf->pixels) + y * surf->pitch;
      for (int x = 0; x < m_width; ++x, src += 3)
         // CTLPI_DISPLAY_FORMAT_LUM32F is a linear luminance (via VPX's BW_FP32, which the display shaders use as-is), and the Rec.709 weights only yield a luminance on linear values
         *dst++ = VPXColorSpace::SRGBToLuminance(src[0], src[1], src[2]);
   }
   SDL_UnlockSurface(surf);
   return m_lumFP32Frame;
}

void FlexDMD::UpdateLumFrame()
{
   if (!m_lumFrame.empty() && !m_lumFrameDirty)
      return;
   if (m_lumFrame.empty())
      m_lumFrame.resize(m_width * m_height);
   if (m_pSurface == nullptr)
      return;
   m_lumFrameDirty = false;
   UpdateLum8Frame();
   const uint8_t* __restrict src = m_lum8Frame;
   uint8_t* __restrict dst = m_lumFrame.data();
   static constexpr uint8_t lum4[] = { 0, 85, 170, 255 };
   static constexpr uint8_t lum16[] = { 0, 17, 34, 51, 68, 85, 102, 119, 136, 153, 170, 187, 204, 221, 238, 255 };
   if (m_renderMode == RenderMode_DMD_GRAY_2)
      for (int o = 0; o < m_height*m_width; o++)
         *dst++ = lum4[(*src++) >> 6];

   if (m_renderMode == RenderMode_DMD_GRAY_4)
      for (int o = 0; o < m_height*m_width; o++)
         *dst++ = lum16[(*src++) >> 4];
}

void FlexDMD::UpdateColoredGrayFrame()
{
   if ((m_rgbFrame != nullptr) && !m_rgbFrameDirty)
      return;
   if (m_rgbFrame == nullptr)
      m_rgbFrame = new uint8_t[m_width * m_height * 3];
   if (m_pSurface == nullptr)
      return;
   m_rgbFrameDirty = false;
   const int shift = m_renderMode == RenderMode_DMD_GRAY_2 ? 6 : 4;
   const int maxLevel = 255 >> shift;
   uint8_t palette[16][3];
   for (int i = 0; i <= maxLevel; i++)
   {
      palette[i][0] = static_cast<uint8_t>((m_dmdColor & 0xFF) * i / maxLevel);
      palette[i][1] = static_cast<uint8_t>(((m_dmdColor >> 8) & 0xFF) * i / maxLevel);
      palette[i][2] = static_cast<uint8_t>(((m_dmdColor >> 16) & 0xFF) * i / maxLevel);
   }
   SDL_Surface* surf = m_pSurface->GetSurface();
   SDL_LockSurface(surf);
   uint8_t* __restrict dst = m_rgbFrame;
   for (int y = 0; y < m_height; ++y)
   {
      const uint8_t* __restrict src = static_cast<const uint8_t*>(surf->pixels) + y * surf->pitch;
      for (int x = 0; x < m_width; ++x, src += 3, dst += 3)
      {
         const int v = min(static_cast<int>(0.2126f * (float)src[0] + 0.7152f * (float)src[1] + 0.0722f * (float)src[2]), 255);
         const uint8_t* const c = palette[v >> shift];
         dst[0] = c[0];
         dst[1] = c[1];
         dst[2] = c[2];
      }
   }
   SDL_UnlockSurface(surf);
}

void FlexDMD::UpdateIdentifyFrame()
{
   if (m_idFrame.empty() || !m_idFrameDirty || m_pSurface == nullptr)
      return;
   m_idFrameDirty = false;
   SDL_Surface* surf = m_pSurface->GetSurface();
   SDL_LockSurface(surf);
   uint8_t* __restrict dst = m_idFrame.data();
   if (m_renderMode == RenderMode_DMD_RGB)
   {
      // DmdExt's HSL lightness (PUP triggers)
      for (int y = 0; y < m_height; ++y)
      {
         const uint8_t* __restrict src = static_cast<const uint8_t*>(surf->pixels) + y * surf->pitch;
         for (int x = 0; x < m_width; ++x, src += 3)
            *dst++ = VPXColorSpace::DmdExtLightness16(max(max(src[0], src[1]), src[2]), min(min(src[0], src[1]), src[2]));
      }
   }
   else
   {
      // The palette index of UpdateColoredGrayFrame
      const int shift = m_renderMode == RenderMode_DMD_GRAY_2 ? 6 : 4;
      for (int y = 0; y < m_height; ++y)
      {
         const uint8_t* __restrict src = static_cast<const uint8_t*>(surf->pixels) + y * surf->pitch;
         for (int x = 0; x < m_width; ++x, src += 3)
            *dst++ = static_cast<uint8_t>(min(static_cast<int>(0.2126f * (float)src[0] + 0.7152f * (float)src[1] + 0.0722f * (float)src[2]), 255) >> shift);
      }
   }
   SDL_UnlockSurface(surf);
}

uint8_t* FlexDMD::UpdateRGBFrame()
{
   if ((m_rgbFrame != nullptr) && !m_rgbFrameDirty)
      return m_rgbFrame;
   if (m_rgbFrame == nullptr)
      m_rgbFrame = new uint8_t[m_width * m_height * 3];
   if (m_pSurface == nullptr)
      return m_rgbFrame;
   m_rgbFrameDirty = false;
   SDL_Surface* surf = m_pSurface->GetSurface();
   SDL_LockSurface(surf);
   // Surface rows are padded by SDL (pitch), and the frame ones are not
   const size_t rowSize = static_cast<size_t>(m_width) * 3;
   if (static_cast<size_t>(surf->pitch) == rowSize)
      memcpy(m_rgbFrame, surf->pixels, rowSize * m_height);
   else
      for (int y = 0; y < m_height; ++y)
         memcpy(m_rgbFrame + y * rowSize, static_cast<const uint8_t*>(surf->pixels) + y * surf->pitch, rowSize);
   SDL_UnlockSurface(surf);
   return m_rgbFrame;
}

void FlexDMD::UpdateRGBAFrame()
{
   if (!m_rgbaFrame.empty() && !m_rgbaFrameDirty)
      return;
   if (m_rgbaFrame.empty())
      m_rgbaFrame.resize(m_width * m_height);
   if (m_pSurface == nullptr)
      return;
   m_rgbaFrameDirty = false;
   SDL_Surface* surf = m_pSurface->GetSurface();
   SDL_LockSurface(surf);
   // A pixel read as a little endian 32 bit word, with its 4th byte masked out, is RGB(r, g, b). The last pixel of a row is
   // assembled from its 3 bytes instead, as this read would overrun the end of the last row
   static_assert(std::endian::native == std::endian::little);
   uint32_t* __restrict dst = m_rgbaFrame.data();
   for (int y = 0; m_width > 0 && y < m_height; ++y)
   {
      const uint8_t* __restrict src = static_cast<const uint8_t*>(surf->pixels) + y * surf->pitch;
      for (int x = 1; x < m_width; ++x, src += 3)
      {
         uint32_t rgbx;
         memcpy(&rgbx, src, sizeof(rgbx));
         *dst++ = rgbx & 0x00FFFFFFu;
      }
      *dst++ = RGB(src[0], src[1], src[2]);
   }
   SDL_UnlockSurface(surf);
}

const std::vector<uint32_t>& FlexDMD::GetDmdColoredPixels()
{
   std::lock_guard renderLock(m_renderMutex);
   Render();
   UpdateRGBAFrame();
   return m_rgbaFrame;
}

const std::vector<uint8_t>& FlexDMD::GetDmdPixels()
{
   std::lock_guard renderLock(m_renderMutex);
   Render();
   UpdateLumFrame();
   return m_lumFrame;
}

void FlexDMD::SetSegments(const std::vector<uint16_t>& segments)
{
   std::lock_guard renderLock(m_renderMutex);
   const size_t size = min(segments.size(), std::size(m_segData));
   if (memcmp(m_segData, segments.data(), size * sizeof(uint16_t)) != 0)
   {
      memcpy(m_segData, segments.data(), size * sizeof(uint16_t));
      m_frameId++;
   }
}

Group* FlexDMD::NewGroup(const string& name) { return new Group(this, name); }

Frame* FlexDMD::NewFrame(const string& name) { return new Frame(this, name); }

Label* FlexDMD::NewLabel(const string& Name, Font *Font_, const string& Text) { return new Label(this, Font_, Text,  Name); }

Image* FlexDMD::NewImage(const string& name, const string& image)
{
   std::lock_guard renderLock(m_renderMutex);
   return Image::Create(this, m_pAssetManager, image, name);
}

UltraDMD* FlexDMD::NewUltraDMD()
{
   std::lock_guard renderLock(m_renderMutex);
   return new UltraDMD(this);
}

Font* FlexDMD::NewFont(const string& font, uint32_t tint, uint32_t borderTint, int borderSize)
{
   std::lock_guard renderLock(m_renderMutex);
   const string tintHex = std::format("{:08X}", ((tint & 0x0000FFu) << 24) | ((tint & 0x00FF00u) << 8) | ((tint & 0xFF0000u) >> 8) | 0xFFu);
   const string borderHex = std::format("{:08X}", ((borderTint & 0x0000FFu) << 24) | ((borderTint & 0x00FF00u) << 8) | ((borderTint & 0xFF0000u) >> 8) | 0xFFu);
   AssetSrc* pAssetSrc = m_pAssetManager->ResolveSrc(font + "&tint=" + tintHex + "&border_size=" + std::to_string(borderSize) + "&border_tint=" + borderHex, nullptr);
   if (pAssetSrc == nullptr) // Invalid name: an empty font (callers expect a font)
      pAssetSrc = m_pAssetManager->ResolveSrc(string(), nullptr);
   Font* pFont = m_pAssetManager->GetFont(pAssetSrc);
   pAssetSrc->Release();
   return pFont;
}

AnimatedActor* FlexDMD::NewVideo(const string& name, const string& video)
{
   std::lock_guard renderLock(m_renderMutex);
   if (video.find('|') != string::npos)
      return (AnimatedActor*)ImageSequence::Create(this, m_pAssetManager, video, name, 30, true);
   else {
      AssetSrc* pAssetSrc = m_pAssetManager->ResolveSrc(video, nullptr);
      if (pAssetSrc == nullptr)
         return nullptr;
      AssetType assetType = pAssetSrc->GetAssetType();
      pAssetSrc->Release();

      if (assetType == AssetType_Video)
         return (AnimatedActor*)Video::Create(this, m_pAssetManager, video, name, true);
      else if (assetType == AssetType_GIF)
         return (AnimatedActor*)GIFImage::Create(this, m_pAssetManager, video, name);
      else if (assetType == AssetType_Image)
         return (AnimatedActor*)ImageSequence::Create(this, m_pAssetManager, video, name, 30, true);
   }
   return nullptr;
}

}
