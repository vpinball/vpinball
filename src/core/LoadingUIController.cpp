// license:GPLv3+

#include "core/stdafx.h"
#include "core/LoadingUIController.h"

#include "core/player.h"
#include "core/TexturePreloader.h"
#include "core/VPApp.h"
#include "renderer/RenderDevice.h"
#include "renderer/Renderer.h"
#include "renderer/Window.h"
#include "ui/live/LiveUI.h"

#ifdef _WIN32
#include <dwmapi.h>
#endif

bool LoadingUIController::TryPushFrame(Player& host)
{
#ifdef ENABLE_BGFX
   // No loading frame is drawn while the window is kept hidden
   if (!m_showLoadingScreen)
      return false;
   // If the render thread is waiting for a frame, record and submit one (SubmitFrame releases the render frame mutex)
   RenderDevice* const rd = host.m_renderer->m_renderDevice;
   if (rd->m_frameRequested && !rd->m_framePending && rd->m_frameMutex.try_lock())
   {
      host.m_frameMutexHeld = true;
      host.m_renderer->RenderUIScene();
      host.SubmitFrame();
      host.m_frameMutexHeld = false;
      m_pushedFrames++;
      return true;
   }
#endif
   return false;
}

void LoadingUIController::PumpLoadingFrame(Player& host)
{
#ifdef ENABLE_BGFX
   assert(host.m_frameMutexHeld);
   host.UnlockRenderThread();
   host.ProcessOSMessages();
   if (host.m_playMode == Player::PlayMode::CaptureAttract)
      host.m_pininput.ProcessInput();
   TryPushFrame(host);
   host.LockRenderThread();
#else
   (void)host;
#endif
}

void LoadingUIController::BeginTextureLoadPump()
{
   m_textureLoadUiActive = m_isStartupLoading; // Already open, and stays open after the textures
   if (m_textureLoadUiActive)
      m_startupLoadingPhase = "Loading textures"s;
}

void LoadingUIController::PumpTextureLoadFrame(Player& host, TextureLoadStats& stats)
{
   host.ProcessOSMessages();
   if (m_textureLoadUiActive)
   {
      host.m_pininput.ProcessInput();

      if (host.GetCloseState() != Player::CS_PLAYING && host.GetCloseState() != Player::CS_USER_INPUT && host.GetCloseState() != Player::CS_CLOSE_CAPTURE_SCREENSHOT)
         stats.skipCompression.store(true, std::memory_order_relaxed);

      // If the rendering thread is ready, push a new frame as soon as possible
      if (!TryPushFrame(host) && m_showLoadingScreen)
         SDL_DelayNS(100000);
   }
   else
   {
#ifdef ENABLE_BGFX
      // Enable a dedicated loading UI while the worker threads load & compress textures, giving the user progress feedback and a way to skip compression
      // (in VR, the UI is drawn in the scene as a world-space quad, see LiveUI::RenderUIVR)
      m_textureLoadUiActive = (host.m_playMode != Player::PlayMode::CaptureAttract) && (stats.nCompressed > 0);
      if (m_textureLoadUiActive)
      {
         m_isLoading = true;
         if (!host.m_liveUI->m_inGameUI.IsOpened())
            host.m_liveUI->m_inGameUI.Open("progress/preparing"s);
         if (m_showLoadingScreen)
            host.m_playfieldWnd->Show();
      }
#endif
      Sleep(0);
   }
}

void LoadingUIController::EndTextureLoadPump(Player& host)
{
   if (m_textureLoadUiActive && !m_isStartupLoading)
   {
      host.m_liveUI->m_inGameUI.Close(); // Page is erased once its closing animation completes, during the first gameplay frames
      m_isLoading = false;
   }
   m_textureLoadUiActive = false;
}

void LoadingUIController::BeginStartupLoadingScreen(Player& host)
{
#ifdef ENABLE_BGFX
   // Not in the Android/iOS apps (libvpinball), which show their own loading screen during the whole startup, fed by m_loadProgress
   if (g_isMobile || host.IsEditorMode() || host.m_playMode == Player::PlayMode::Frontend)
      return;
#ifdef _WIN32
   // The script start can block the main thread for seconds: keep the loading screen instead of the '(Not Responding)' ghost
   // window Windows shows after 5s. Process wide and permanent, so it also applies to the Win32 editor afterwards
   DisableProcessWindowsGhosting();
#endif
   m_isLoading = true;
   m_isStartupLoading = true;
   m_startupLoadingPhase = "Initializing physics"s;
   if (host.m_playMode != Player::PlayMode::CaptureAttract && !host.m_liveUI->m_inGameUI.IsOpened())
      host.m_liveUI->m_inGameUI.Open("progress/preparing"s);
   // The loading state (input lockout, phase) does not depend on the window being visible, so it is kept when the window stays hidden
   if (m_showLoadingScreen)
      host.m_playfieldWnd->Show();
   UpdateStartupLoadingScreen(host, m_startupLoadingPhase);
#endif
}

void LoadingUIController::UpdateStartupLoadingScreen(Player& host, const std::string& phase)
{
#ifdef ENABLE_BGFX
   if (!m_isStartupLoading)
      return;
   m_startupLoadingPhase = phase;
   if (!m_showLoadingScreen)
      return;
   // Render one loading frame: release the game thread's frame ownership and wait (at most 100ms) for the render thread to request a frame
   const bool wasHeld = host.m_frameMutexHeld;
   if (wasHeld)
      host.UnlockRenderThread();
   for (const uint64_t start = SDL_GetTicksNS() / 1000; SDL_GetTicksNS() / 1000 - start < 100000;)
   {
      host.ProcessOSMessages();
      if (host.m_playMode == Player::PlayMode::CaptureAttract)
         host.m_pininput.ProcessInput();
      if (TryPushFrame(host))
         break;
      SDL_DelayNS(1000);
   }
   if (wasHeld)
      host.LockRenderThread();
#else
   (void)phase;
#endif
}

void LoadingUIController::EndStartupLoadingScreen(Player& host)
{
   if (!m_isStartupLoading)
      return;
   // No final loading frame: the loading page would resume the play that the session start just paused (see InGameUI::Update),
   // before the physics start. The last loading frame stays on screen until the first game frame.
   if (host.m_liveUI->m_inGameUI.IsOpened())
      host.m_liveUI->m_inGameUI.Close(); // While m_isLoading: no play state change, no option event. The page is erased once its closing animation ends
   m_isStartupLoading = false;
   m_isLoading = false;
}
