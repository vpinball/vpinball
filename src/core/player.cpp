// license:GPLv3+

#include "core/stdafx.h"

#include <iomanip>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>
#include <array>
#include <filesystem>

#include "audio/AudioPlayer.h"
#include "audio/AudioStreamPlayer.h"
#include "core/editablereg.h"
#include "core/VPApp.h"
#include "core/VPXPluginAPIImpl.h"
#include "media/H264F4VEncoder.h"
#include "parts/ball.h"
#include "parts/flasher.h"
#include "parts/light.h"
#include "parts/primitive.h"
#include "parts/Sound.h"
#include "physics/cabinet/NudgeHandler.h"
#include "physics/hittimer.h"
#include "physics/PhysicsEngine.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/MsgPlugin.h"
#include "plugins/VPXPlugin.h"
#include "renderer/Renderer.h"
#include "renderer/Shader.h"
#include "renderer/TextureCompressor.h"
#include "renderer/trace.h"
#include "renderer/typedefs3D.h"
#include "renderer/VRDevice.h"
#include "ui/CaptureProgressScreen.h"
#include "ui/live/LiveUI.h"
#include "ui/live/ingameui/HomePage.h"
#include "ui/live/ingameui/StartupWizardModel.h"
#include "ThreadPool.h"
#include "tinyxml2/tinyxml2.h"
#include "unordered_dense.h"
#include "utils/denormals.h"
#include "utils/ushock_output.h"

#ifdef _MSC_VER
// Used to log which program steals the focus from VPX
#include "psapi.h"
#pragma comment(lib, "Psapi")
#endif

#ifdef __LIBVPINBALL__
#include "lib/src/VPinballLib.h"
#endif

#ifdef __EMSCRIPTEN__
MSGPI_EXPORT void MSGPIAPI AlphaDMDPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI AlphaDMDPluginUnload();
MSGPI_EXPORT void MSGPIAPI AltSoundPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI AltSoundPluginUnload();
MSGPI_EXPORT void MSGPIAPI B2SPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI B2SPluginUnload();
MSGPI_EXPORT void MSGPIAPI FlexDMDPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI FlexDMDPluginUnload();
MSGPI_EXPORT void MSGPIAPI InspectorPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI InspectorPluginUnload();
MSGPI_EXPORT void MSGPIAPI NixiePluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI NixiePluginUnload();
MSGPI_EXPORT void MSGPIAPI PinMAMEPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI PinMAMEPluginUnload();
MSGPI_EXPORT void MSGPIAPI PUPPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI PUPPluginUnload();
MSGPI_EXPORT void MSGPIAPI SerumPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI SerumPluginUnload();
MSGPI_EXPORT void MSGPIAPI UpscaleDMDPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI UpscaleDMDPluginUnload();
MSGPI_EXPORT void MSGPIAPI VNIPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI VNIPluginUnload();
MSGPI_EXPORT void MSGPIAPI WMPPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api);
MSGPI_EXPORT void MSGPIAPI WMPPluginUnload();
#endif

// MSVC Concurrency Viewer support
// This requires to add the MSVC Concurrency SDK to the project
//#define MSVC_CONCURRENCY_VIEWER
#ifdef MSVC_CONCURRENCY_VIEWER
#include <cvmarkersobj.h>
using namespace Concurrency::diagnostic;
extern marker_series series;
#endif

using namespace VPX;

//

#if (defined(_M_IX86) || defined(_M_X64) || defined(_M_AMD64) || defined(__i386__) || defined(__i386) || defined(__i486__) || defined(__i486) || defined(i386) || defined(__x86_64__))
#ifdef _MSC_VER
 #define init_cpu_detection int regs[4]; __cpuid(regs, 1);
 #define detect_no_sse (regs[3] & 0x002000000) == 0
#else
 #define init_cpu_detection __builtin_cpu_init();
 #define detect_no_sse !__builtin_cpu_supports("sse")
#endif
#endif


Player::Player(PinTable *const table, const PlayMode playMode, LoadProgress &loadProgress, const VROverride vrOverride, const CaptureRuntimeOptions *captureOptions)
   : m_ptable(table)
   , m_playMode(playMode)
   , m_pluginAPI(m_pluginManager)
   , m_loadProgress(&loadProgress)
   , m_osThreadId(std::this_thread::get_id())
   , m_backglassOutput(VPXWindowId::VPXWINDOW_Backglass)
   , m_scoreViewOutput(VPXWindowId::VPXWINDOW_ScoreView)
   , m_topperOutput(VPXWindowId::VPXWINDOW_Topper)
   , m_pininput(this, g_settingsService.GetAppSettings())
   , m_audioPlayer(std::make_unique<VPX::AudioPlayer>(table->GetSettings().GetPlayer_SoundDeviceBG(), table->GetSettings().GetPlayer_SoundDevice(),
        static_cast<VPX::SoundConfigTypes>(table->GetSettings().GetPlayer_Sound3D()), static_cast<VPX::BackglassConfigTypes>(table->GetSettings().GetPlayer_Sound3DBackglass()),
        table->GetSettings().GetPlayer_SoundDeviceHaptic(), static_cast<VPX::SoundConfigTypes>(table->GetSettings().GetPlayer_Sound3DHaptic())))
   , m_resURIResolver(m_pluginManager.GetMsgAPI(), m_pluginAPI.GetVPXEndPointId(), true, true, true)
{
   if (captureOptions != nullptr)
      m_captureOptions = *captureOptions;

   // For the time being, lots of access are made through the global singleton, so ensure we are unique, and define it as soon as needed
   assert(g_pplayer == nullptr);
   g_pplayer = this;
   g_settingsService.SetTableOverride(&m_ptable->GetSettings());
   m_ptable->AddRef();

   constexpr float progressStartupLength = 5.f;

   // Initialize the SDL video subsystem before anything that needs a display. This is done here
   // (rather than at application startup) so headless commands, which never create a Player, run
   // without a working video driver. It must happen before the window creation below, hence at
   // the very start of the Player. Released in the destructor.
   SDL_SetHint(SDL_HINT_WINDOW_ALLOW_TOPMOST, "0");
   SDL_SetHint(SDL_HINT_TRACKPAD_IS_TOUCH_ONLY, "1");
   #ifdef _WIN32
      // Window message key events carry the message time (~15.6 ms system tick steps): raw input reads them on a dedicated thread
      // with precise timestamps. The SDL_WINDOWS_RAW_KEYBOARD environment variable overrides the setting
      SDL_SetHint(SDL_HINT_WINDOWS_RAW_KEYBOARD, g_settingsService.GetAppSettings().GetInput_RawKeyboard() ? "1" : "0");
   #endif
   if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
   {
      PLOGE << "SDL_InitSubSystem(SDL_INIT_VIDEO) failed: " << SDL_GetError();
      exit(1);
   }
   if (const char* const drv = SDL_GetCurrentVideoDriver()) {
      PLOGI << "SDL video driver: " << drv;
   }

   if ((m_playMode == PlayMode::Play) || (m_playMode == PlayMode::CaptureAttract))
      SDL_HideCursor();

   // Load player plugins

   PLOGI << "Loading player plugins"; // For profiling
   
#if defined(__LIBVPINBALL__)
   VPinballLib::VPinballLib::SetupStaticPlugins(m_pluginManager);
#elif defined(__EMSCRIPTEN__)
   static constexpr struct {
      const char* id;
      void (*load)(uint32_t, const MsgPluginAPI*);
      void (*unload)();
   } plugins[] = {
      { "AlphaDMD",   &AlphaDMDPluginLoad,   &AlphaDMDPluginUnload   },
      { "AltSound",   &AltSoundPluginLoad,   &AltSoundPluginUnload   },
      { "B2S",        &B2SPluginLoad,        &B2SPluginUnload        },
      { "FlexDMD",    &FlexDMDPluginLoad,    &FlexDMDPluginUnload    },
      { "Inspector",  &InspectorPluginLoad,  &InspectorPluginUnload  },
      { "Nixie",      &NixiePluginLoad,      &NixiePluginUnload      },
      { "PinMAME",    &PinMAMEPluginLoad,    &PinMAMEPluginUnload    },
      { "PUP",        &PUPPluginLoad,        &PUPPluginUnload        },
      { "Serum",      &SerumPluginLoad,      &SerumPluginUnload      },
      { "UpscaleDMD", &UpscaleDMDPluginLoad, &UpscaleDMDPluginUnload },
      { "VNI",        &VNIPluginLoad,        &VNIPluginUnload        },
      { "WMP",        &WMPPluginLoad,        &WMPPluginUnload        }
   };
   for (const auto& p : plugins)
      m_pluginManager.RegisterPlugin(p.id, p.id, p.id, "", "", "", p.load, p.unload);
#else
   class SDLModuleLoader final : public MsgPI::MsgModuleLoader
   {
   public:
      ~SDLModuleLoader() override = default;
      void *Link(const std::string &directory, const std::string &file) override
      {
#if defined(_MSC_VER) || defined(__MINGW32__)
         SetDllDirectoryW(MakeWString(directory).c_str()); // The paths are UTF-8
#endif
         void *dynamicModule = static_cast<void *>(SDL_LoadObject(file.c_str())); // SDL expects UTF-8
#if defined(_MSC_VER) || defined(__MINGW32__)
         SetDllDirectory(NULL);
#endif
         return dynamicModule;
      }
      void Unlink(void *dynamicModule) override
      {
         SDL_UnloadObject(static_cast<SDL_SharedObject *>(dynamicModule));
      }
      void *GetFunction(void *dynamicModule, const std::string &functionName) override
      {
         return reinterpret_cast<void *>(SDL_LoadFunction(static_cast<SDL_SharedObject *>(dynamicModule), functionName.c_str()));
      }
   };
   const auto loader = std::make_shared<SDLModuleLoader>();
   for (const auto &folder : g_app->m_fileLocator.GetPluginFolders())
      m_pluginManager.ScanPluginFolder(loader, folder, [](MsgPI::MsgPlugin &) { });
#endif

   for (const auto& plugin : m_pluginManager.GetPlugins()) {
      VPX::Properties::PropertyRegistry::PropId enableId;
      if (auto existing = Settings::GetRegistry().GetPropertyId("Plugin." + plugin->m_id, "Enable"s); existing.has_value())
         enableId = existing.value();
      else
         enableId = Settings::GetRegistry().Register(
            std::make_unique<VPX::Properties::BoolPropertyDef>("Plugin." + plugin->m_id, "Enable"s, "Enable"s, "Enable/Disable plugin '" + plugin->m_name + '\'', true, false));
      if (m_ptable->GetSettings().GetBool(enableId))
      {
         plugin->Load(&m_pluginManager.GetMsgAPI());
      }
      else
      {
         PLOGI << "Plugin " << plugin->m_id << " was found but is disabled (" << plugin->m_library << ')';
      }
   }

   m_logicProfiler.NewFrame(0);
   m_renderProfiler = new FrameProfiler();
   m_renderProfiler->NewFrame(0);
   g_frameProfiler = &m_logicProfiler;

   m_loadProgress->SetProgress("Creating Player..."s, 0.f);

#if (defined(_M_IX86) || defined(_M_X64) || defined(_M_AMD64) || defined(__i386__) || defined(__i386) || defined(__i486__) || defined(__i486) || defined(i386) || defined(__x86_64__))
   {
      init_cpu_detection
      // check for SSE and exit if not available, as some code relies on it by now
      if (detect_no_sse) { // No SSE?
         ShowFatalError("SSE is not supported on this processor");
         exit(0);
      }
   }
#endif
   // disable denormalized floating point numbers, can be faster on some CPUs (and VP shouldn't need to rely on denormals)
   // this covers the main thread, which also runs physics, script and input; every other thread doing float work does it itself
   set_denormals_flush_to_zero();

   bool useVR = false;
   #if defined(ENABLE_XR)
      // The live editor is not available in VR, so force VR off in the modes that open it (LiveEdit / FullEdit)
   int vrDetectionMode;
   switch (vrOverride)
   {
   case VROverride::ForceOn: vrDetectionMode = 0; break;
   case VROverride::ForceOff: vrDetectionMode = 2; break;
   default: vrDetectionMode = (m_playMode == PlayMode::LiveEdit || m_playMode == PlayMode::FullEdit) ? 2 : m_ptable->GetSettings().GetPlayerVR_AskToTurnOn(); break;
   }
      if (vrDetectionMode != 2) // 2 is VR off (0 is VR on, 1 is autodetect)
      {
         m_vrDevice = new VRDevice(m_ptable->GetSettings());
         if (m_vrDevice->IsOpenXRReady())
         {
            m_vrDevice->SetupHMD();
            if (m_vrDevice->IsOpenXRHMDReady())
               useVR = true;
            else if (vrDetectionMode == 0) // 0 is VR on
            {
               while (!m_vrDevice->IsOpenXRHMDReady() && AskUser("Retry connection ?", "Connection to VR headset failed"))
                  m_vrDevice->SetupHMD();
               useVR = m_vrDevice->IsOpenXRHMDReady();
            }
         }
         else if (vrDetectionMode == 0) // 0 is VR on, tell the user that the choice will not be fullfilled
            ShowError("VR mode activated but OpenXR initialization failed.");
         if (!useVR)
         {
            delete m_vrDevice;
            m_vrDevice = nullptr;
         }
      }
   #endif

   #ifdef ENABLE_DX9
   const StereoMode stereo3D = STEREO_OFF;
   #else
   const StereoMode stereo3D = useVR ? STEREO_VR : m_ptable->GetSettings().GetPlayer_Stereo3D();
   #endif

   // Setup the audio listener: fixed pose in front of the table for desktop/cabinet play,
   // head tracked pose with per-output spatial/binaural rendering for VR play
   m_audioPlayer->SetTableDimensions(m_ptable->m_right - m_ptable->m_left, m_ptable->m_bottom - m_ptable->m_top);
   if (stereo3D == STEREO_VR)
      m_audioPlayer->SetSpatialMode(m_ptable->GetSettings().GetPlayerVR_SpatialAudioBackglass(), m_ptable->GetSettings().GetPlayerVR_SpatialAudioPlayfield());

   m_detectScriptHang = m_ptable->GetSettings().GetPlayer_DetectHang();

   m_minphyslooptime = m_ptable->GetSettings().GetPlayer_MinPhysLoopTime();

   PLOGI << "Creating main window"; // For profiling
   {
      const Settings& settings = g_settingsService.GetAppSettings(); // Always use main application settings (not overridable per table)
      if (stereo3D == STEREO_VR)
      {
         m_playfieldWnd = new VPX::Window(m_vrDevice->GetEyeWidth(), m_vrDevice->GetEyeHeight());

         // Disable VSync for VR (sync is performed by the VR runtime)
         m_videoSyncMode = VideoSyncMode::VSM_NONE;
         m_maxFramerate = 10000.f;

         // In VR the desktop display is not the main output and may lose focus while the game keeps
         // playing (e.g. another person using the computer): keep receiving joystick/gamepad input,
         // which SDL otherwise suppresses for unfocused applications (reverted in the destructor)
         SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
      }
      else
      {
         const bool captureUsesPlayfieldWindow = !m_captureOptions.offscreenPlayfieldOutput;
         m_playfieldWnd = new VPX::Window("Visual Pinball Player"s, settings, VPXWindowId::VPXWINDOW_Playfield, captureUsesPlayfieldWindow && m_captureOptions.allowOversizedWindows,
            captureUsesPlayfieldWindow ? m_captureOptions.playfieldWidth : 0, captureUsesPlayfieldWindow ? m_captureOptions.playfieldHeight : 0,
            captureUsesPlayfieldWindow && m_captureOptions.forceWindowedOutput);

         const float pfRefreshRate = m_playfieldWnd->GetRefreshRate();
         m_maxFramerate = m_ptable->GetSettings().GetPlayer_MaxFramerate();
         if (m_maxFramerate > 0.f && m_maxFramerate < 24.f) // at least 24 fps
            m_maxFramerate = 24.f;
         if (m_maxFramerate < 0.f) // Negative is display refresh rate
            m_maxFramerate = pfRefreshRate;
         if (m_maxFramerate == 0.f) // 0 is unbound refresh rate
            m_maxFramerate = 10000.f;
         m_videoSyncMode = static_cast<VideoSyncMode>(m_ptable->GetSettings().GetPlayer_SyncMode());
         if (m_videoSyncMode != VideoSyncMode::VSM_NONE)
         {
            if (m_maxFramerate > pfRefreshRate)
               // User requested a max framerate above display rate but using VSync => limit to display refresh rate
               m_maxFramerate = pfRefreshRate;
            else if (m_maxFramerate < pfRefreshRate)
            {
               // User requested a max framerate below display rate but using VSync => limit to an integral division of the display refresh rate (keeping the FPS above 24FPS)
               float divider = 1.f;
               while ((m_maxFramerate * divider > pfRefreshRate) && (24.f * divider <= pfRefreshRate))
                  divider += 1.f;
               m_maxFramerate = pfRefreshRate / divider;
            }
         }
         assert(24.f <= m_maxFramerate && m_maxFramerate <= 10000.f); // We guarantee a target framerate from 24 FPS to unbound, expressed as 10000 FPS
         PLOGI << "Synchronization mode: " << m_videoSyncMode << " with maximum FPS: " << m_maxFramerate << ", display FPS: " << pfRefreshRate;
      }
   }

   // FIXME remove or at least move legacy ushock to a plugin
   ushock_output_init();

   // General player initialization

   TRACE_FUNCTION();

   PLOGI << "Initializing player"; // For profiling

   set_lowest_possible_win_timer_resolution();

   m_loadProgress->SetProgress("Initializing Renderer..."s, m_loadProgress->GetProgress() + progressStartupLength);

   PLOGI << "Initializing renderer (global states & resources)"; // For profiling

   try
   {
      m_renderer = std::make_unique<Renderer>(m_ptable, m_playfieldWnd, m_videoSyncMode, stereo3D);
      if (m_captureOptions.offscreenPlayfieldOutput)
         m_renderer->EnableCapturePlayfieldOutput(m_captureOptions.playfieldWidth, m_captureOptions.playfieldHeight);
   }
   catch (HRESULT hr)
   {
      ShowFatalError(std::format("Renderer initialization error code: {:#010X}", static_cast<unsigned int>(hr)));
      throw hr;
   }
#ifdef ENABLE_BGFX
   m_frameMutexHeld = true; // The render device constructor locked the frame mutex for the game thread
#endif

   m_backglassOutput.SetMode(
      m_ptable->GetSettings(), static_cast<RenderOutput::OutputMode>(m_ptable->GetSettings().GetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass)), m_captureOptions.allowOversizedWindows,
      m_captureOptions.forceWindowedOutput);
   m_scoreViewOutput.SetMode(
      m_ptable->GetSettings(), static_cast<RenderOutput::OutputMode>(m_ptable->GetSettings().GetWindow_Mode(VPXWindowId::VPXWINDOW_ScoreView)), m_captureOptions.allowOversizedWindows,
      m_captureOptions.forceWindowedOutput);
   m_topperOutput.SetMode(
      m_ptable->GetSettings(), static_cast<RenderOutput::OutputMode>(m_ptable->GetSettings().GetWindow_Mode(VPXWindowId::VPXWINDOW_Topper)), m_captureOptions.allowOversizedWindows,
      m_captureOptions.forceWindowedOutput);
   #if defined(ENABLE_BGFX)
   // Ancillary windows are created hidden and only shown when rendering them (in VR mode, they are only rendered when the desktop display shows the other displays)
   if (m_backglassOutput.GetMode() == VPX::RenderOutput::OM_WINDOW)
      m_renderer->m_renderDevice->AddWindow(m_backglassOutput.GetWindow());
   if (m_scoreViewOutput.GetMode() == VPX::RenderOutput::OM_WINDOW)
      m_renderer->m_renderDevice->AddWindow(m_scoreViewOutput.GetWindow());
   if (m_topperOutput.GetMode() == VPX::RenderOutput::OM_WINDOW)
      m_renderer->m_renderDevice->AddWindow(m_topperOutput.GetWindow());
#endif

   // Disable static prerendering for VR
   if (stereo3D == STEREO_VR)
      m_renderer->DisableStaticPrePass(true);

   // Undo the cursor hidden at construction: in VR it must only be hidden when the desktop display
   // presents a game surface, otherwise it belongs to whoever is using the computer
   if (IsVR() && !ShouldHideDesktopCursor())
      SDL_ShowCursor();

   m_renderer->m_renderDevice->m_vsyncCount = 1;

   //----------------------------------------------------------------------------------

   m_liveUI = new LiveUI(m_renderer->m_renderDevice);
   // Media capture renders to dedicated offscreen targets: the playfield window can therefore
   // safely host the progress UI without contaminating the captured frames.
   if (m_playMode == PlayMode::CaptureAttract && m_renderer->GetCapturePlayfieldTarget() != nullptr)
      m_captureProgressScreen = std::make_unique<CaptureProgressScreen>(this);
   // Route the texture manager memory pressure notifications to the in-game UI
   m_renderer->m_renderDevice->m_texMan.m_notify = [this](const string& message, int lengthMs, unsigned int reuseId) -> unsigned int {
      return m_liveUI ? m_liveUI->PushNotification(message, lengthMs, reuseId) : 0u;
   };

#ifdef PLAYBACK
   if (m_playback)
      m_fplaylog = fopen("c:\\badlog.txt", "r");
#endif

   const MsgPluginAPI *msgApi = &m_pluginManager.GetMsgAPI();

   m_onPrepareFrameMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
   m_onAudioUpdatedMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG);
   m_onAudioSrcChangedMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_SRC_CHG_MSG);
   m_getAudioSrcMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_GET_SRC_MSG);
   msgApi->SubscribeMsg(m_pluginAPI.GetVPXEndPointId(), m_onAudioUpdatedMsgId, OnAudioUpdated, this);
   msgApi->SubscribeMsg(m_pluginAPI.GetVPXEndPointId(), m_onAudioSrcChangedMsgId, OnAudioSrcChanged, this);
   OnAudioSrcChanged(m_onAudioSrcChangedMsgId, this, nullptr);
   m_getAudioOutputMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_GET_OUTPUT_MSG);
   msgApi->SubscribeMsg(m_pluginAPI.GetVPXEndPointId(), m_getAudioOutputMsgId, OnGetAudioOutput, this);

   m_getAuxRendererId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER);
   m_onAuxRendererChgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_AUX_RENDERER_CHG);
   msgApi->SubscribeMsg(m_pluginAPI.GetVPXEndPointId(), m_onAuxRendererChgId, OnAuxRendererChanged, this);
   OnAuxRendererChanged(m_onAuxRendererChgId, this, nullptr);

   // Initialize the table session: physics, script, per part rendering and timers
   InitTableSession(true);
   EndStartupLoadingScreen();

   // First-run machine setup: after the loading screen, before any session-specific UI
   if ((playMode == PlayMode::Play || playMode == PlayMode::Frontend) && VPX::InGameUI::StartupWizardModel::ShouldAutoOpen(g_settingsService.GetAppSettings())
      && m_liveUI->m_inGameUI.UsesDesktopRenderer() && !IsVR())
      m_liveUI->OpenInGameUI("settings/startup_wizard"s);

   // Open UI if requested (this also disables static prerendering, so must be done before performing it)
   if (playMode == PlayMode::EditPOV)
      m_liveUI->OpenInGameUI("settings/pov"s);
   else if ((playMode == PlayMode::LiveEdit || playMode == PlayMode::FullEdit))
   {
      assert(m_renderer->m_stereo3D != STEREO_VR);
      m_liveUI->OpenEditorUI();
   }

   m_loadProgress->SetProgress("Starting..."s, 100);
   m_loadProgress = &m_defaultLoadProgress; // The caller's reporter only lives during construction, later session reloads (table switches) log

   // Perform a quick render to avoid displaying a blank screen while starting
   m_renderer->DisableStaticPrePass(true);
   PrepareFrame();
   SubmitFrame();
   FinishFrame();
   LockRenderThread();
   m_renderer->DisableStaticPrePass(false);

   // Show the window (before rendering static part to avoid delaying too long)
   if (!m_captureOptions.hideWindows)
   {
      m_playfieldWnd->Show();
      m_playfieldWnd->RaiseAndFocus();
   }

   m_physics->StartPhysics();

   PLOGI << "Startup done"; // For profiling

#ifdef _MSC_VER
   LockForegroundWindow(true);
   // Broadcast a message to notify front-ends that it is time to reveal the playfield.
   ::PostMessage(HWND_BROADCAST, RegisterWindowMessage(_T("VPTableStart")), NULL, NULL);
#endif

   // Popup notification on startup
   if (m_renderer->m_stereo3D != STEREO_OFF && m_renderer->m_stereo3D != STEREO_VR && !m_renderer->m_stereo3Denabled)
      m_liveUI->PushNotification("3D Stereo is enabled but currently toggled off"s, 4000);
   // Touch screens detected later get the hint on first use (see InputManager::OnTouchScreenUsed)
   if (m_pininput.HasTouchInput())
      ShowTouchControlsHint();

   SetPlayState(true);
}

// First launches: present the touch controls by briefly showing their overlay (unless always shown)
void Player::ShowTouchControlsHint()
{
   const int numberOfTimesToShowTouchMessage = g_settingsService.GetAppSettings().GetPlayer_NumberOfTimesToShowTouchMessage();
   if (m_liveUI == nullptr || m_vrDevice || numberOfTimesToShowTouchMessage == 0 || g_settingsService.GetAppSettings().GetPlayer_TouchOverlay())
      return;
   g_settingsService.GetAppSettings().SetPlayer_NumberOfTimesToShowTouchMessage(max(numberOfTimesToShowTouchMessage - 1, 0), false);
   constexpr int touchHintMs = 12000;
   m_liveUI->ShowTouchOverlayHint(touchHintMs);
   m_liveUI->PushNotification("This display supports touch controls, each highlighted area shows what it does.\n"
                              "To show the areas permanently, open the Menu (top right area) and enable 'Touch Overlay' in 'Input Settings' > 'Touch'."s,
      touchHintMs);
}

void Player::LockRenderThread()
{
// Wait for any pending render frame to be finished, then acquire the frame mutex on the game thread.
// This gives the game thread exclusive access to all the render data (mutual exclusion).
#ifdef ENABLE_BGFX
   while (m_renderer->m_renderDevice->m_framePending || !m_renderer->m_renderDevice->m_frameMutex.try_lock())
   {
      ProcessOSMessages();
      Sleep(0);
   }
   m_frameMutexHeld = true;
#endif
}

void Player::UnlockRenderThread()
{
#ifdef ENABLE_BGFX
   m_frameMutexHeld = false;
   m_renderer->m_renderDevice->m_frameMutex.unlock();
#endif
}

void Player::BeginStartupLoadingScreen()
{
#ifdef ENABLE_BGFX
   // Not in the Android/iOS apps (libvpinball), which show their own loading screen during the whole startup, fed by m_loadProgress
   if (g_isMobile || IsEditorMode())
      return;
#ifdef _WIN32
   // The script start can block the main thread for seconds: keep the loading screen instead of the '(Not Responding)' ghost
   // window Windows shows after 5s. Process wide and permanent, so it also applies to the Win32 editor afterwards
   DisableProcessWindowsGhosting();
#endif
   m_isLoading = true;
   m_isStartupLoading = true;
   m_startupLoadingPhase = "Initializing physics"s;
   if (m_playMode != PlayMode::CaptureAttract && !m_liveUI->m_inGameUI.IsOpened())
      m_liveUI->m_inGameUI.Open("progress/preparing"s);
   m_playfieldWnd->Show();
   m_playfieldWnd->RaiseAndFocus();
   UpdateStartupLoadingScreen(m_startupLoadingPhase);
#endif
}

void Player::UpdateStartupLoadingScreen(const string& phase)
{
#ifdef ENABLE_BGFX
   if (!m_isStartupLoading)
      return;
   m_startupLoadingPhase = phase;
   // Render one loading frame: release the game thread's frame ownership and wait (at most 100ms) for the render thread to request a frame
   const bool wasHeld = m_frameMutexHeld;
   if (wasHeld)
      UnlockRenderThread();
   RenderDevice *const rd = m_renderer->m_renderDevice;
   for (const uint64_t start = SDL_GetTicksNS() / 1000; SDL_GetTicksNS() / 1000 - start < 100000;)
   {
      ProcessOSMessages();
      if (m_playMode == PlayMode::CaptureAttract)
         m_pininput.ProcessInput();
      if (rd->m_frameRequested && !rd->m_framePending && rd->m_frameMutex.try_lock())
      {
         m_frameMutexHeld = true;
         m_renderer->RenderUIScene();
         SubmitFrame(); // Hands the recorded frame over to the render thread and releases the render frame mutex
         m_frameMutexHeld = false;
         break;
      }
      SDL_DelayNS(1000);
   }
   if (wasHeld)
      LockRenderThread();
#else
   (void)phase;
#endif
}

void Player::EndStartupLoadingScreen()
{
   if (!m_isStartupLoading)
      return;
   // No final loading frame: the loading page would resume the play that the session start just paused (see InGameUI::Update),
   // before the physics start. The last loading frame stays on screen until the first game frame.
   if (m_liveUI->m_inGameUI.IsOpened())
      m_liveUI->m_inGameUI.Close(); // While m_isLoading: no play state change, no option event. The page is erased once its closing animation ends
   m_isStartupLoading = false;
   m_isLoading = false;
}

void Player::InitTableSession(const bool isInitial)
{
   constexpr float progressPhysicLength = 10.f;
   constexpr float progressTextureLength = 40.f;
   constexpr float progressVisualLength = 5.f;
   constexpr float progressRendererLength = 30.f;

   // Prepare table for playing

   if (!isInitial)
      m_loadProgress->SetProgress("Starting Table Session..."s, 0.f);

   PLOGI << "Compiling script"; // For profiling

   // make sure the load directory is the active directory
   std::error_code cwdError; // Ignored, as before
   std::filesystem::current_path(m_ptable->m_filename.parent_path(), cwdError);

   m_ptable->SetupLookUpTables(true);

   // parse the (optional) override-physics-sets that can be set globally
   if (m_ptable->m_overridePhysics)
   {
      m_ptable->m_fOverrideGravityConstant = GRAVITYCONST * m_ptable->GetSettings().GetPlayer_TablePhysicsGravityConstant(m_ptable->m_overridePhysics - 1);
      m_ptable->m_fOverrideContactFriction = max(m_ptable->GetSettings().GetPlayer_TablePhysicsContactFriction(m_ptable->m_overridePhysics - 1), 0.f); // The setting is unbounded, but friction can not be negative
      m_ptable->m_fOverrideElasticity = m_ptable->GetSettings().GetPlayer_TablePhysicsElasticity(m_ptable->m_overridePhysics - 1);
      m_ptable->m_fOverrideElasticityFalloff = m_ptable->GetSettings().GetPlayer_TablePhysicsElasticityFalloff(m_ptable->m_overridePhysics - 1);
      m_ptable->m_fOverrideScatterAngle = m_ptable->GetSettings().GetPlayer_TablePhysicsScatterAngle(m_ptable->m_overridePhysics - 1);
      m_ptable->m_fOverrideMinSlope = m_ptable->GetSettings().GetPlayer_TablePhysicsMinSlope(m_ptable->m_overridePhysics - 1);
      m_ptable->m_fOverrideMaxSlope = m_ptable->GetSettings().GetPlayer_TablePhysicsMaxSlope(m_ptable->m_overridePhysics - 1);
      const float fOverrideContactScatterAngle = m_ptable->GetSettings().GetPlayer_TablePhysicsContactScatterAngle(m_ptable->m_overridePhysics - 1);
      c_hardScatter = ANGTORAD(m_ptable->m_overridePhysics ? fOverrideContactScatterAngle : m_ptable->m_defaultScatter);
   }

   if (!IsEditorMode())
   {
      for (int i = 0; i < 3; i++)
         m_ptable->mViewSetups[i].ApplyTableOverrideSettings(m_ptable->GetSettings(), (ViewSetupID)i);
   }

   // 'playfield' windowed mode is defined in the settings (not in the table file)
   if (ViewSetup &viewSetup = m_ptable->GetViewSetup(); viewSetup.mMode == VLM_WINDOW)
      viewSetup.SetWindowModeFromSettings(m_ptable);

   // Cabinet autofit, so that the loading screen already uses its view (window mode, which also decides the rotation).
   // Applied again after the script start (see below)
   SetCabinetAutoFitMode(m_ptable->GetSettings().GetPlayer_CabinetAutofitMode());
   SetCabinetAutoFitPos(m_ptable->GetSettings().GetPlayer_CabinetAutofitPos());

   m_backglassVolume = dequantizeUnsignedPercent(m_ptable->GetSettings().GetPlayer_MusicVolume());
   m_playfieldVolume = dequantizeUnsignedPercent(m_ptable->GetSettings().GetPlayer_SoundVolume());
   m_hapticVolume = dequantizeUnsignedPercent(m_ptable->GetSettings().GetPlayer_HapticVolume());
   UpdateVolume();

   PLOGI << "Initializing inputs & implicit objects"; // For profiling

   // Apply the (eventually per table overridden) keyboard nudge settings to the input live state
   m_pininput.m_nudgeHandler->SetKeyboardNudgeMode(static_cast<VPX::Physics::NudgeHandler::KeyboardNudgeMode>(m_ptable->GetSettings().GetPlayer_KeyboardNudgeMode()));
   m_pininput.m_nudgeHandler->SetKeyboardNudgeStrength(m_ptable->GetSettings().GetPlayer_KeyboardNudgeStrength());

   Ball::ResetBallIDCounter();

   // Add a playfield primitive if it is missing
   m_implicitPlayfieldMesh = nullptr;
   bool hasExplicitPlayfield = false;
   for (const IEditable *const pedit : m_ptable->GetParts())
   {
      if (pedit->GetItemType() == ItemTypeEnum::eItemPrimitive && ((const Primitive *)pedit)->IsPlayfield())
      {
         hasExplicitPlayfield = true;
         break;
      }
   }
   if (!hasExplicitPlayfield)
   {
      m_implicitPlayfieldMesh = (Primitive *)EditableRegistry::CreateAndInit(ItemTypeEnum::eItemPrimitive, m_ptable, 0, 0);
      if (m_implicitPlayfieldMesh)
      {
         m_implicitPlayfieldMesh->SetName("playfield_mesh"s);
         m_implicitPlayfieldMesh->m_desktopBackdrop = false;
         m_implicitPlayfieldMesh->m_d.m_staticRendering = true;
         m_implicitPlayfieldMesh->m_d.m_reflectionEnabled = true;
         m_implicitPlayfieldMesh->m_d.m_collidable = false;
         m_implicitPlayfieldMesh->m_d.m_toy = true;
         m_implicitPlayfieldMesh->m_d.m_use3DMesh = true;
         m_implicitPlayfieldMesh->m_d.m_vSize.Set(1.0f, 1.0f, 1.0f);
         m_implicitPlayfieldMesh->m_d.m_depthBias = 100000.0f; // Draw before the other objects
         m_implicitPlayfieldMesh->m_mesh.m_vertices.resize(4);
         m_implicitPlayfieldMesh->m_d.m_disableLightingBelow = 1.0f;
         m_implicitPlayfieldMesh->m_d.m_displayTexture = m_ptable->m_winEditorBackdrop;
         for (unsigned int y = 0; y <= 1; ++y)
            for (unsigned int x = 0; x <= 1; ++x)
            {
               const unsigned int offs = x + y * 2;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].x = (x & 1) ? m_ptable->m_right : m_ptable->m_left;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].y = (y & 1) ? m_ptable->m_bottom : m_ptable->m_top;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].z = 0.0f;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].tu = (x & 1) ? 1.f : 0.f;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].tv = (y & 1) ? 1.f : 0.f;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].nx = 0.f;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].ny = 0.f;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].nz = 1.f;
            }
         m_implicitPlayfieldMesh->m_mesh.m_indices.resize(6);
         m_implicitPlayfieldMesh->m_mesh.m_indices[0] = 0;
         m_implicitPlayfieldMesh->m_mesh.m_indices[1] = 1;
         m_implicitPlayfieldMesh->m_mesh.m_indices[2] = 2;
         m_implicitPlayfieldMesh->m_mesh.m_indices[3] = 2;
         m_implicitPlayfieldMesh->m_mesh.m_indices[4] = 1;
         m_implicitPlayfieldMesh->m_mesh.m_indices[5] = 3;
         m_implicitPlayfieldMesh->m_mesh.m_validBounds = false;
         m_ptable->AddPart(m_implicitPlayfieldMesh);
         m_implicitPlayfieldMesh->Release();
      }
   }

   m_implicitVRBackglass = nullptr;
   if (IsVR())
   {
      m_implicitVRBackglass = (Flasher *)EditableRegistry::CreateAndInit(ItemTypeEnum::eItemFlasher, m_ptable, 0.5f * (m_ptable->m_right - m_ptable->m_left), 0.f);
      if (m_implicitVRBackglass)
      {
         m_implicitVRBackglass->SetName(m_ptable->GetUniqueName("vr_backglass"s));
         constexpr float flasherWidth = 100.f; // We should gather this from the object instead of guessing the default size
         constexpr float flasherHeight = 100.f;
         constexpr float backglassScale = 1.2f;
         const float backglassWidth = backglassScale * (m_ptable->m_right - m_ptable->m_left);
         const float backglassHeight = backglassWidth * (float)(3. / 4.);
         m_implicitVRBackglass->Scale(backglassWidth / flasherWidth, backglassHeight / flasherHeight, Vertex2D {}, true);
         m_implicitVRBackglass->m_d.m_rotX = -90.f;
         m_implicitVRBackglass->m_d.m_height = backglassHeight * 0.5f + m_ptable->m_glassTopHeight;
         m_implicitVRBackglass->m_d.m_renderMode = FlasherData::EXT_RENDER;
         m_implicitVRBackglass->m_d.m_renderStyle = VPXWindowId::VPXWINDOW_Backglass;
         m_implicitVRBackglass->m_d.m_depthBias = 10000.0f; // Draw before other objects
         m_implicitVRBackglass->m_d.m_isVisible = m_ptable->GetSettings().GetPlayerVR_AddBackglass();
         m_ptable->AddPart(m_implicitVRBackglass);
         m_implicitVRBackglass->Release();
      }
   }

   // Adjust the implicit playfield reflection probe
   RenderProbe *pf_reflection_probe = m_ptable->GetRenderProbe(RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME);
   if (pf_reflection_probe)
   {
      constexpr vec4 plane{0.f, 0.f, 1.f, 0.f};
      pf_reflection_probe->SetReflectionPlane(plane);
   }

   PLOGI << "Initializing physics"; // For profiling
   m_loadProgress->SetProgress("Initializing Physics..."s, m_loadProgress->GetProgress() + progressRendererLength);
   // Need to set timecur here, for init functions that set timers
   m_physics = new PhysicsEngine(m_ptable);
   m_physics->SetImplicitPlayfieldMesh(m_implicitPlayfieldMesh != nullptr);
   const float minSlope = (m_ptable->m_overridePhysics ? m_ptable->m_fOverrideMinSlope : m_ptable->m_angletiltMin);
   const float maxSlope = (m_ptable->m_overridePhysics ? m_ptable->m_fOverrideMaxSlope : m_ptable->m_angletiltMax);
   const float slope = lerp(minSlope, maxSlope, m_ptable->m_globalDifficulty);
   m_physics->SetGravity(slope, m_ptable->m_overridePhysics ? m_ptable->m_fOverrideGravityConstant : m_ptable->m_Gravity);

   InitFPS();
   m_liveUI->m_ballControl.LoadSettings(m_ptable->GetSettings());

   // Reset per session runtime state
   m_timeUpdateTimeStamp = 0;
   m_time_sec = 0.0;
   m_time_msec = 0;
   m_last_frame_time_msec = 0;
   m_nScriptErrorNotification = 0;
   m_pauseMusicRefCount = 0;

   m_tblMirrorEnabled = m_ptable->GetSettings().GetPlayer_Mirror();
   if (isInitial)
   {
      // Flipper buttons held while the table loads: both mirror the table, the left one alone swaps the desktop/FSS view.
      // Pending input events are processed first, so that the buttons of every input device are seen (a joystick is
      // opened on its arrival event, then reports its pressed buttons on a later update)
      m_pininput.SetAcceptStartupEvents(true);
      for (int i = 0; i < 3; i++)
      {
         ProcessOSMessages();
         SDL_Delay(10);
      }
      m_pininput.SetAcceptStartupEvents(false);
      bool leftFlipPressed = m_pininput.IsPressed(m_pininput.GetLeftFlipperActionId());
      bool rightFlipPressed = m_pininput.IsPressed(m_pininput.GetRightFlipperActionId());
#ifdef VPX_HAS_WIN32_SDK
      // Keys held since before the window got the focus are not reported as events: also check the keyboard directly
      const int vkLeftFlip = m_pininput.GetWindowVirtualKeyForAction(m_pininput.GetLeftFlipperActionId());
      const int vkRightFlip = m_pininput.GetWindowVirtualKeyForAction(m_pininput.GetRightFlipperActionId());
      leftFlipPressed |= (GetAsyncKeyState(VK_LSHIFT) & 0x8000) || ((vkLeftFlip != ~0u) && (GetAsyncKeyState(vkLeftFlip) & 0x8000));
      rightFlipPressed |= (GetAsyncKeyState(VK_RSHIFT) & 0x8000) || ((vkRightFlip != ~0u) && (GetAsyncKeyState(vkRightFlip) & 0x8000));
#endif

      // if both flippers are hold, then mirror table
      if (leftFlipPressed && rightFlipPressed)
      {
         PLOGI << "Both flipper buttons detected as pressed during load, enabling table mirroring";
         m_tblMirrorEnabled = true;
      }

      // if left flipper is hold during load, then swap DT/FS view (for quick testing)
      if (m_ptable->GetViewMode() != BG_FSS && !m_tblMirrorEnabled && leftFlipPressed)
      {
         PLOGI << "Left flipper button detected as pressed during load, swapping playfield/backglass view";
         switch (m_ptable->GetViewMode())
         {
         case BG_DESKTOP: m_ptable->SetViewSetupOverride(BG_FSS); break;
         case BG_FSS: m_ptable->SetViewSetupOverride(BG_DESKTOP); break;
         default: break;
         }
      }
   }

   if (m_tblMirrorEnabled && IsVR())
   {
      PLOGW << "Table mirroring is not supported in VR, so disabled (for now)";
      m_tblMirrorEnabled = false;
   }
   m_pininput.m_nudgeHandler->SetMirrored(m_tblMirrorEnabled);
   if (m_tblMirrorEnabled)
   {
      m_audioPlayer->SetMirrored(true);
      int viewportWidth = m_playfieldWnd->GetWidth();
      int viewportHeight = m_playfieldWnd->GetHeight();
      if (const RenderTarget *const captureTarget = m_renderer->GetCapturePlayfieldTarget(); captureTarget != nullptr)
      {
         viewportWidth = captureTarget->GetWidth();
         viewportHeight = captureTarget->GetHeight();
      }
      int rotation = (int)(m_ptable->GetViewSetup().GetRotation(m_renderer->m_stereo3D, viewportWidth, viewportHeight)) / 90;
      m_renderer->SetFlip(rotation == 0 || rotation == 2 ? ModelViewProj::FLIPX : ModelViewProj::FLIPY);
   }

   // Loading screen for the rest of the startup (the UI rendering needs the physics)
   if (isInitial)
      BeginStartupLoadingScreen();

   //----------------------------------------------------------------------------------

   if (isInitial)
   {
      // Images are loaded once per player (shared by a base table and its live copies). A preloaded image is decoded (and compressed),
      // then kept in memory until first drawn, except the ones listed in the used textures cache (drawn in previous plays), which are
      // uploaded right away. Play only preloads what it may draw: the images of the table, of the parts shown in play (see
      // CollectPlayImages) and of the cache (f.e. swapped in by the script); the texture manager loads the others on first draw.
      // The editor modes draw everything, so they preload everything
      LoadUsedTextures();

      const bool isEditorMode = m_playMode == PlayMode::LiveEdit || m_playMode == PlayMode::FullEdit;
      vector<Texture *> preloadImages;
      if (isEditorMode)
         preloadImages = m_ptable->m_vimage;
      else
      {
         ankerl::unordered_dense::set<const Texture *> used;
         m_ptable->CollectPlayImages(used);
         for (const auto &[name, entry] : m_usedTextures)
            if (const Texture *const image = m_ptable->GetImage(name); image != nullptr)
               used.insert(image);
         for (Texture *const image : m_ptable->m_vimage)
            if (used.contains(image))
               preloadImages.push_back(image);
         if (preloadImages.size() < m_ptable->m_vimage.size())
	 {
            PLOGI << (m_ptable->m_vimage.size() - preloadImages.size()) << " of " << m_ptable->m_vimage.size() << " images are not preloaded as no part shown in play uses them";
	 }
      }

      std::mutex mutex;
      int nLoadPerformed = 0;
      int nLoadInProgress = 0;
      vector<Texture *> failedPreloads;
      m_renderer->m_renderDevice->m_texMan.SetMaxTexDimension(static_cast<unsigned int>(m_ptable->GetSettings().GetPlayer_MaxTexDimension()));
      m_texLoadStats.Reset();
      m_texLoadStats.nImagesTotal = static_cast<int>(preloadImages.size());
      for (const Texture *image : preloadImages)
         m_texLoadStats.nPixelsTotal += static_cast<uint64_t>(image->m_width) * image->m_height;

#ifdef ENABLE_BGFX
      if (m_renderer->m_renderDevice->m_compressTextures && m_ptable->IsOnDisk())
      {
         // Texture compression relies on its disk cache, so it is disabled entirely when the cache folder is not writable
         const std::filesystem::path texCacheDir = g_app->m_fileLocator.GetTablePath(m_ptable, FileLocator::TableSubFolder::Cache, true);
         if (texCacheDir.empty())
         {
            PLOGW << "Texture compression is disabled as the table cache folder is not writable";
         }
         else
         {
            std::filesystem::path texCacheFolder = texCacheDir / "textures"sv;
            std::error_code ec;
            std::filesystem::create_directories(texCacheFolder, ec);
            if (ec)
            {
               PLOGE << "Failed to create texture cache folder " << texCacheFolder << " (" << ec.message() << "), texture compression is disabled";
            }
            else
               m_renderer->m_renderDevice->m_texMan.SetCompressor(std::make_shared<TextureCompressor>(std::move(texCacheFolder)));
         }
      }
#endif

      // Uploads of the textures of the used textures cache, batched once all images are loaded
      vector<std::pair<ITexManCacheable *, bool>> deferredUploads;
      auto loadImage = [progressPos = m_loadProgress->GetProgress() + progressPhysicLength, nPreload = std::max(static_cast<float>(preloadImages.size()) - 1.f, 1.f),
                          &deferredUploads, &mutex, &nLoadInProgress, &nLoadPerformed, this, &failedPreloads](Texture *image, bool resizeOnLowMem)
      {
         set_denormals_flush_to_zero_once(); // Runs on the pool's threads below: HDR image conversion and texture compression are much slower on denormals
         bool readyToLoad = false;
         while (!readyToLoad)
         {
            {
               const std::lock_guard<std::mutex> lock(mutex);
               if (nLoadInProgress == 0)
                  readyToLoad = true;
               else
               {
                  size_t neededMem= image->GetEstimatedGPUSize() * 3; // 3x the estimated size is one for the image loader, one for the BaseTexture instance and one for the rendering API copy
#ifdef _MSC_VER
                  MEMORYSTATUSEX statex;
                  statex.dwLength = sizeof(statex);
                  GlobalMemoryStatusEx(&statex);
                  readyToLoad = statex.ullAvailPhys > neededMem;
#else
                     // TODO implement for other platforms
                     // struct sysinfo memInfo;
                     // sysinfo(&memInfo);
                     // readyToLoad = memInfo.freeram > neededMem;
                     readyToLoad = true;
#endif
               }
               if (readyToLoad)
                  nLoadInProgress++;
            }
            if (!readyToLoad)
               std::this_thread::sleep_for(std::chrono::milliseconds(100));
            else
            {
               {
                  const std::lock_guard<std::mutex> statsLock(m_texLoadStats.inFlightMutex);
                  m_texLoadStats.inFlight.emplace_back(image, false);
               }
               const std::shared_ptr<const BaseTexture> buffer = m_renderer->m_renderDevice->m_texMan.LoadBitmapCC(image, resizeOnLowMem, true,
                     [this, image, compressionStarted = false]() mutable
                     {
                        if (m_texLoadStats.skipCompression.load(std::memory_order_relaxed))
                           return true;
                        if (!compressionStarted)
                        {
                           compressionStarted = true;
                           {
                              const std::lock_guard<std::mutex> statsLock(m_texLoadStats.inFlightMutex);
                              for (auto &[tex, compressing] : m_texLoadStats.inFlight)
                                 if (tex == image)
                                    compressing = true;
                           }
                           m_texLoadStats.nCompressed.fetch_add(1, std::memory_order_relaxed);
                        }
                        return false;
                     });
               const std::lock_guard<std::mutex> lock(mutex);
               if (buffer)
               {
                  image->IsOpaque();
                  // We could upload all images, but this would need support for dynamic change of 'force linear' and would lead to load all VR textures on lower end systems
                  // Instead we register it to the texture manager that will hold a strong reference and upload when needed
                  m_renderer->m_renderDevice->m_texMan.AddPendingUpload(image, buffer);
                  if (const auto listed = m_usedTextures.find(image->m_name); listed != m_usedTextures.end())
                     deferredUploads.emplace_back(image, listed->second.linear);
                  if ((image->m_width > buffer->width()) || (image->m_height > buffer->height()))
                  {
                     PLOG(buffer->m_resizedOnLowMem ? plog::Severity::error : plog::Severity::info) << "Image '" << image->m_name << "' was downsized from " << image->m_width << 'x' << image->m_height << " to " << buffer->width() << 'x' << buffer->height()
                        << (buffer->m_resizedOnLowMem ? " due to low memory " : " due to user settings");
                     if (buffer->m_resizedOnLowMem)
                        m_liveUI->PushNotification("Image '" + image->m_name + "' was downsized due to low memory", 5000);
                  }
                  //PLOGD << "Image '" << image->m_name << "' loaded to " << (uploaded ? "GPU" : "RAM");
               }
               else if (resizeOnLowMem)
               {
                  PLOGE << "Image '" << image->m_name << "' could not be loaded, skipping it";
                  m_liveUI->PushNotification("Image '" + image->m_name + "' could not be loaded", 5000);
                  m_renderer->m_renderDevice->m_texMan.AddPlaceHolder(image);
               }
               else
               {
                  failedPreloads.push_back(image);
               }
               nLoadPerformed++;
               m_texLoadStats.nImagesDone.fetch_add(1, std::memory_order_relaxed);
               m_texLoadStats.nPixelsDone.fetch_add(static_cast<uint64_t>(image->m_width) * image->m_height, std::memory_order_relaxed);
               {
                  const std::lock_guard<std::mutex> statsLock(m_texLoadStats.inFlightMutex);
                  std::erase_if(m_texLoadStats.inFlight, [image](const std::pair<const Texture *, bool> &e) { return e.first == image; });
               }
               m_loadProgress->SetProgress("Loading Textures..."s, progressPos + progressTextureLength * static_cast<float>(nLoadPerformed) / nPreload);
            }
         }
         {
            const std::lock_guard<std::mutex> lock(mutex);
            nLoadInProgress--;
         }
      };

      // Try to load all image concurrently. Note that this dramatically increases the amount of temporary memory needed, especially if Max Texture Dimension is set (as then all the additional conversion/rescale mem is also needed 'in parallel')
#ifdef ENABLE_BGFX
      m_frameMutexHeld = false;
      m_renderer->m_renderDevice->m_frameMutex.unlock();
#endif
      progschj::ThreadPool pool(g_app->GetLogicalNumberOfProcessors());
      for (auto image : preloadImages)
         pool.enqueue_block(loadImage, image, false);

      const bool startupScreen = m_isStartupLoading; // Already open, and stays open after the textures
      if (startupScreen)
         m_startupLoadingPhase = "Loading textures"s;
      bool showLoadingUI = startupScreen;
      while (pool.has_work_in_flight())
      {
         ProcessOSMessages();
         if (showLoadingUI)
         {
            m_pininput.ProcessInput();

            if (GetCloseState() != CS_PLAYING && GetCloseState() != CS_USER_INPUT && GetCloseState() != CS_CLOSE_CAPTURE_SCREENSHOT)
               m_texLoadStats.skipCompression.store(true, std::memory_order_relaxed);

#ifdef ENABLE_BGFX // The loading UI is only shown there (see below)
            // If rendering thread is ready, push a new frame as soon as possible
            if (m_renderer->m_renderDevice->m_frameRequested && !m_renderer->m_renderDevice->m_framePending && m_renderer->m_renderDevice->m_frameMutex.try_lock())
            {
               m_frameMutexHeld = true;
               m_renderer->RenderUIScene();
               SubmitFrame(); // Hands the recorded frame over to the render thread and releases the render frame mutex
               m_frameMutexHeld = false;
            }
            else
#endif
            {
               SDL_DelayNS(100000);
            }
         }
         else
         {
#ifdef ENABLE_BGFX
            // Enable a dedicated loading UI while the worker threads load & compress textures, giving the user progress feedback and a way to skip compression
            // (in VR, the UI is drawn in the scene as a world-space quad, see LiveUI::RenderUIVR)
            showLoadingUI = (m_playMode != PlayMode::CaptureAttract) && (m_texLoadStats.nCompressed > 0);
            if (showLoadingUI)
            {
               m_isLoading = true;
               if (!m_liveUI->m_inGameUI.IsOpened())
                  m_liveUI->m_inGameUI.Open("progress/preparing"s);
               m_playfieldWnd->Show();
               m_playfieldWnd->RaiseAndFocus();
            }
#endif
            Sleep(0);
         }
      }
      if (showLoadingUI && !startupScreen)
      {
         m_liveUI->m_inGameUI.Close(); // Page is erased once its closing animation completes, during the first gameplay frames
         m_isLoading = false;
      }
      pool.wait_until_empty();
      pool.wait_until_nothing_in_flight();

      // Due to multithreaded loading and pre-allocation, check if some images could not be loaded, and perform a retry since more memory is available now
      // (before locking the render thread, like the parallel load, as uploading a preloaded texture acquires the frame mutex)
      for (auto image : failedPreloads)
         loadImage(image, true);

      m_renderer->m_renderDevice->UploadTextures(deferredUploads);

      LockRenderThread();

      m_renderer->m_renderDevice->m_texMan.EndLoading(m_ptable->m_vimage);
   }

   //----------------------------------------------------------------------------------

   PLOGI << "Initializing renderer"; // For profiling
   m_loadProgress->SetProgress("Initializing Visuals..."s);
   UpdateStartupLoadingScreen("Initializing visuals"s);

   // Setup rendering and timers
   RenderState state;
   state.SetRenderState(RenderState::CULLMODE, m_tblMirrorEnabled ? RenderState::CULL_CW : RenderState::CULL_CCW);
   m_renderer->m_renderDevice->CopyRenderStates(false, state);
   m_renderer->m_renderDevice->SetDefaultRenderState();
   m_renderer->SetAnisoFiltering(m_ptable->GetSettings().GetPlayer_ForceAnisotropicFiltering());
   for (RenderProbe *probe : m_ptable->m_vrenderprobe)
      probe->RenderSetup(m_renderer.get());
   for (auto editable : m_ptable->GetParts())
   {
      if (editable->GetItemType() == ItemTypeEnum::eItemBall)
         m_vball.push_back(static_cast<Ball *>(editable));

      editable->TimerSetup(m_vht);

      if (auto ph = editable->GetIRenderable(); ph)
         ph->RenderSetup(m_renderer.get());
   }

   if (!IsEditorMode())
   {
      PLOGI << "Starting script"; // For profiling
      m_loadProgress->SetProgress("Starting Game Scripts..."s, m_loadProgress->GetProgress() + progressVisualLength);
      UpdateStartupLoadingScreen("Starting game scripts"s); // Last frame until the script start returns (it blocks the main thread)

      // Setup script interpreter and run the main script
      CComObject<ScriptInterpreter>::CreateInstance(&m_scriptInterpreter);
      m_scriptInterpreter->AddRef();
      m_scriptInterpreter->SetScriptErrorHandler([this](ScriptInterpreter::ErrorType type, int line, int column, const string &description, const vector<string> &stackDump)
         { OnScriptError(type, line, column, description, stackDump); });
      m_scriptInterpreter->Start(m_ptable);
      m_scriptInterpreter->Evaluate(m_pluginAPI.ApplyScriptCOMObjectOverrides(m_ptable->m_script_text), false);

      // Fire Init event for table object itself and all table parts, also fire Animate event of parts having it, since initial setup is considered as the initial animation event
      m_ptable->FireVoidEvent(DISPID_GameEvents_Init);
      for (auto editable : m_ptable->GetParts())
      {
         editable->GetEventProxyBase()->FireVoidEvent(DISPID_GameEvents_Init);
         const ItemTypeEnum type = editable->GetItemType();
         if (type == ItemTypeEnum::eItemBumper || type == ItemTypeEnum::eItemDispReel || type == ItemTypeEnum::eItemFlipper || type == ItemTypeEnum::eItemGate
          || type == ItemTypeEnum::eItemHitTarget || type == ItemTypeEnum::eItemLight || type == ItemTypeEnum::eItemSpinner || type == ItemTypeEnum::eItemTrigger)
             editable->GetEventProxyBase()->FireVoidEvent(DISPID_AnimateEvents_Animate);
      }
      // Dispatch pending plugin callbacks queued during script Init (e.g. emulators registering
      // their state sources through RunOnMainThread) so that everything is visible before the
      // option event handlers query them
      m_pluginManager.ProcessAsyncCallbacks();
      m_ptable->FireOptionEvent(PinTable::OptionEventType::Initialized);

      if (m_detectScriptHang)
         m_scriptInterpreter->StartHangWatch([this]() { return IsPlaying(false); });
   }

   // Suspend play if started
   SetPlayState(false);

   // Cabinet autofit again, as the script may change what is visible and taken into account (e.g. a VR cabinet model)
   SetCabinetAutoFitMode(m_ptable->GetSettings().GetPlayer_CabinetAutofitMode());
   SetCabinetAutoFitPos(m_ptable->GetSettings().GetPlayer_CabinetAutofitPos());
   m_renderer->InvalidateLayout();

   // Initialize stereo rendering
   m_renderer->UpdateStereoShaderState();

   // Signal plugins that a game session is starting (the only thing not fully initialized is the physics)
   m_pluginAPI.OnGameStart();

   // Update the play statistics of the frontend info file along the table (see docs/FileLayout.md)
   m_trackTableSessionStats = !IsEditorMode() && (m_playMode != PlayMode::CaptureAttract) && (m_playMode != PlayMode::Frontend);
   m_tableSessionPlayTime = 0;
   m_tableSessionStartTime = (m_trackTableSessionStats && m_playing) ? SDL_GetTicksNS() / 1000 : 0;
   if (m_trackTableSessionStats)
      m_ptable->UpdateInfoFileOnGameStart();
}

void Player::LoadUsedTextures()
{
   m_usedTextures.clear();
   if ((m_ptable->GetSettings().GetPlayer_CacheMode() <= 0) || !m_ptable->IsOnDisk())
      return;
   try
   {
      const std::filesystem::path path = g_app->m_fileLocator.GetTablePath(m_ptable, FileLocator::TableSubFolder::Cache, false) / "used_textures.xml"sv;
      if (!FileExists(path))
         return;
      PLOGI << "Texture cache found at " << path;
      std::stringstream buffer;
      buffer << std::ifstream(path).rdbuf();
      tinyxml2::XMLDocument xmlDoc;
      const tinyxml2::XMLElement *const root = xmlDoc.Parse(buffer.str().c_str()) == tinyxml2::XML_SUCCESS ? xmlDoc.FirstChildElement("textures") : nullptr;
      if (root == nullptr)
         return;
      for (const tinyxml2::XMLElement *node = root->FirstChildElement("texture"); node != nullptr; node = node->NextSiblingElement("texture"))
      {
         const char *const name = node->GetText();
         bool linear;
         if (name == nullptr || node->QueryBoolAttribute("linear", &linear) != tinyxml2::XML_SUCCESS)
            continue; // Invalid entries are dropped on next save
         m_usedTextures[name] = { linear, node->IntAttribute("age", 0) }; // Duplicates are merged
      }
   }
   catch (...)
   {
      PLOGE << "Failed to load the used textures cache";
      m_usedTextures.clear();
   }
}

void Player::SaveUsedTextures()
{
   if (!m_ptable->IsOnDisk())
      return;

   const bool usesTextureCache = m_ptable->GetSettings().GetPlayer_CacheMode() > 0 || m_renderer->m_renderDevice->m_compressTextures;
   const std::filesystem::path cacheDir = usesTextureCache ? g_app->m_fileLocator.GetTablePath(m_ptable, FileLocator::TableSubFolder::Cache, true) : std::filesystem::path();
   if (!cacheDir.empty())
   {
      const auto now = std::chrono::system_clock::now().time_since_epoch();
      std::ofstream(cacheDir / "last_played"sv) << std::chrono::duration_cast<std::chrono::seconds>(now).count();
   }

   if (m_ptable->GetSettings().GetPlayer_CacheMode() <= 0)
      return;

   // Age all entries, renew the ones drawn by the player, and drop the ones not drawn for 100 saves
   for (auto &[name, entry] : m_usedTextures)
      entry.age++;
   for (ITexManCacheable *const memtex : m_renderer->m_renderDevice->m_texMan.GetUsedTextures())
      if (const auto image = std::ranges::find_if(m_ptable->m_vimage, [memtex](const Texture *x) { return x == memtex; }); image != m_ptable->m_vimage.end() && !(*image)->m_name.empty())
         m_usedTextures[(*image)->m_name] = { m_renderer->m_renderDevice->m_texMan.IsLinearRGB(memtex), 0 };
   for (auto it = m_usedTextures.begin(); it != m_usedTextures.end();)
      it = it->second.age >= 100 ? m_usedTextures.erase(it) : std::next(it);

   try
   {
      const std::filesystem::path dir = g_app->m_fileLocator.GetTablePath(m_ptable, FileLocator::TableSubFolder::Cache, true);
      if (dir.empty())
         return;
      vector<std::pair<string, UsedTexture>> entries(m_usedTextures.begin(), m_usedTextures.end());
      std::ranges::sort(entries, {}, &std::pair<string, UsedTexture>::first); // Stable file content
      tinyxml2::XMLDocument xmlDoc;
      xmlDoc.InsertEndChild(xmlDoc.NewDeclaration());
      tinyxml2::XMLElement *const root = xmlDoc.NewElement("textures");
      xmlDoc.InsertEndChild(root);
      for (const auto &[name, entry] : entries)
      {
         tinyxml2::XMLElement *const node = xmlDoc.NewElement("texture");
         node->SetText(name.c_str());
         node->SetAttribute("linear", entry.linear);
         node->SetAttribute("age", entry.age);
         root->InsertEndChild(node);
      }
      tinyxml2::XMLPrinter prn;
      xmlDoc.Print(&prn);
      std::ofstream(dir / "used_textures.xml"sv) << prn.CStr();
   }
   catch (...)
   {
      PLOGE << "Failed to save the used textures cache";
   }
}

void Player::ShutdownTableSession()
{
   // Update the play statistics of the frontend info file along the table (see docs/FileLayout.md)
   if (m_trackTableSessionStats)
   {
      if (m_tableSessionStartTime != 0)
      {
         m_tableSessionPlayTime += SDL_GetTicksNS() / 1000 - m_tableSessionStartTime;
         m_tableSessionStartTime = 0;
      }
      m_trackTableSessionStats = false;
      m_ptable->UpdateInfoFileOnGameEnd(static_cast<uint32_t>(m_tableSessionPlayTime / 1000000ull));
      m_tableSessionPlayTime = 0;
   }

   // Signal plugins that the game session is ended
   m_pluginAPI.OnGameEnd();

   // signal the script that the game is now exited to allow any cleanup
   if (!IsEditorMode())
   {
      m_ptable->FireVoidEvent(DISPID_GameEvents_Exit);
   }

   if (m_scriptInterpreter)
   {
      m_scriptInterpreter->Stop(m_ptable);
      ULONG refCount = m_scriptInterpreter->Release();
      assert(refCount == 0); // Script objects are expected to be released at this point
      m_scriptInterpreter = nullptr;
   }

   // Save modified settings if any
   if (m_playMode == PlayMode::CaptureAttract)
      m_ptable->GetSettings().SetModified(false);
   m_ptable->GetSettings().Save();

   // Save the used textures for the next plays (once the editor was opened, they were saved just before it, see SaveUsedTextures)
   if (!(m_liveUI && m_liveUI->m_editorUI.WasOpened()))
      SaveUsedTextures();

   // Stop all sounds started during the session (on the default device, mirrored audio is stopped with the master)
   for (VPX::Sound *sound : m_ptable->m_vsound)
      m_audioPlayer->StopSound(sound);
   m_audioPlayer->PauseMusic();
   m_pauseMusicRefCount = 0;
   m_audioLanes.clear();

   delete m_physics;
   m_physics = nullptr;

   // Release all per session runtime state
   m_pauseTimeTarget = 0;
   m_step = false;
   m_deferTimerChanges = false;
   m_changed_vht.clear();
   m_pactiveball = nullptr;
   m_pactiveballDebug = nullptr;
   m_vballDelete.clear();
   if (m_liveUI)
      m_liveUI->m_ballControl.EndBallDrag();

   for (auto probe : m_ptable->m_vrenderprobe)
      probe->RenderRelease();
   for (auto editable : m_ptable->GetParts())
   {
      if (auto ph = editable->GetIRenderable(); ph)
         ph->RenderRelease();
      editable->TimerRelease(m_vht);
   }
   m_vht.clear();
   // Runtime balls are session objects: drop them from the table so that a new session on this table (e.g. getting back from a play test) starts clean
   for (Ball *const ball : m_vball)
      if (ball->m_runtimeBall && FindIndexOf(m_ptable->GetParts(), static_cast<IEditable *>(ball)) != -1)
         m_ptable->RemovePart(ball);
   m_vball.clear();

   if (m_implicitPlayfieldMesh)
   {
      if (FindIndexOf(m_ptable->GetParts(), (IEditable *)m_implicitPlayfieldMesh) != -1)
         m_ptable->RemovePart(m_implicitPlayfieldMesh);
      m_implicitPlayfieldMesh = nullptr;
   }

   if (m_implicitVRBackglass)
   {
      if (FindIndexOf(m_ptable->GetParts(), (IEditable *)m_implicitVRBackglass) != -1)
         m_ptable->RemovePart(m_implicitVRBackglass);
      m_implicitVRBackglass = nullptr;
   }

   m_renderer->m_renderDevice->m_DMDShader->SetTextureNull(ShaderUniform::tex_dmd);
   if (m_dmdFrame)
   {
      m_renderer->m_renderDevice->m_texMan.UnloadTexture(m_dmdFrame.get());
      m_dmdFrame = nullptr;
   }
   m_dmdSize = int2(0, 0);
   m_dmdFrameId = 0;
}

void Player::SetTable(PinTable *const table, const TableTransition transition)
{
   if (table == nullptr)
      return;
   PinTable *const baseTable = m_ptable->m_liveBaseTable ? m_ptable->m_liveBaseTable : m_ptable;
   if (table != baseTable && table->m_liveBaseTable != baseTable)
   {
      // Switching to a table of a different base table can not be done in-place: record the request and
      // end this session, then the host takes it over (see TakeTableSwitch) and creates a new player
      if (transition == TableTransition::Stack)
      {
         PLOGE << "Player::SetTable: stacking a session is not supported for tables of a different base table";
         table->Release(); // Release the adopted reference
         return;
      }
      if (m_pendingSwitch.table != nullptr)
      {
         PLOGE << "Player::SetTable: a table switch is already pending, dropping the new request";
         table->Release(); // Release the adopted reference
         return;
      }
      if (m_closing != CS_PLAYING && m_closing != CS_USER_INPUT)
      {
         // The session is already ending: the request can not be honored, drop it
         table->Release(); // Release the adopted reference
         return;
      }
      if (m_pendingTable != nullptr) // A pending in-place transition is superseded by the session switch
      {
         m_pendingTable->Release();
         m_pendingTable = nullptr;
         m_pendingTableStack = false;
      }
      m_pendingTablePop = false; // A pending stacked session pop is superseded as well (the stack is released with the player)
      m_pendingSwitch.table = table;
      m_pendingSwitch.playMode = m_playMode;
      // Set the closing state directly, bypassing SetCloseState's stacked session handling which would
      // pop back to the previous table instead of ending the session
      m_closing = CS_STOP_PLAY;
      return;
   }
   if (m_pendingTable != nullptr || m_pendingSwitch.table != nullptr)
   {
      PLOGE << "Player::SetTable: a table switch is already pending, dropping the new request";
      table->Release(); // Release the adopted reference
      return;
   }
   m_pendingTable = table;
   m_pendingTableStack = (transition == TableTransition::Stack);
}

void Player::RequestSessionRestart(PinTable *const table, const PlayMode playMode, const VROverride vr, const bool suspend, const std::shared_ptr<CaptureSpec> &captureSpec)
{
   if (table == nullptr)
      return;
   if (m_pendingSwitch.table != nullptr)
   {
      PLOGE << "Player::RequestSessionRestart: a table switch is already pending, dropping the new request";
      table->Release(); // Release the adopted reference
      return;
   }
   if (m_closing != CS_PLAYING && m_closing != CS_USER_INPUT)
   {
      // The session is already ending: the request can not be honored, drop it
      table->Release(); // Release the adopted reference
      return;
   }
   if (m_pendingTable != nullptr) // A pending in-place transition is superseded by the session switch
   {
      m_pendingTable->Release();
      m_pendingTable = nullptr;
      m_pendingTableStack = false;
   }
   m_pendingTablePop = false; // A pending stacked session pop is superseded as well (the stack is carried over below)
   if (suspend)
   {
      // Only sessions of the new session's base table / live copy pair can be carried over (restoring
      // a session of a different base table would fail the same-base transition check)
      PinTable *const baseTable = table->m_liveBaseTable ? table->m_liveBaseTable : table;
      if (m_ptable == baseTable || m_ptable->m_liveBaseTable == baseTable)
      {
         const bool editorWasOpened = m_liveUI->IsEditorUIOpened();
         m_ptable->AddRef(); // Reference owned by the stack
         m_tableStack.push_back({ m_ptable, m_playMode, editorWasOpened, IsVR() });
         m_pendingSwitch.suspended = std::move(m_tableStack);
      }
   }
   m_pendingSwitch.table = table;
   m_pendingSwitch.playMode = playMode;
   m_pendingSwitch.vr = vr;
   m_pendingSwitch.captureSpec = captureSpec;
   if (captureSpec)
   {
      m_pendingSwitch.captureOptions.hideWindows = captureSpec->hide;
      m_pendingSwitch.captureOptions.allowOversizedWindows = true;
      m_pendingSwitch.captureOptions.forceWindowedOutput = true;
      m_pendingSwitch.captureOptions.offscreenPlayfieldOutput = CaptureSpec::UseOffscreenOutputs();
      m_pendingSwitch.captureOptions.uiRotationQuarterTurns = m_liveUI != nullptr ? m_liveUI->GetUIOrientation() : 0;
      for (const CaptureSpec::Display &display : captureSpec->displays)
         if (display.id == CaptureSpec::DisplayId::Playfield)
         {
            m_pendingSwitch.captureOptions.playfieldWidth = display.width;
            m_pendingSwitch.captureOptions.playfieldHeight = display.height;
            break;
         }
   }
   // Set the closing state directly, bypassing SetCloseState's stacked session handling which would
   // pop back to the previous table instead of ending the session
   m_closing = CS_STOP_PLAY;
}

bool Player::TakeTableSwitch(SessionSwitch &out)
{
   out = std::move(m_pendingSwitch);
   m_pendingSwitch = SessionSwitch();
   if (out.table == nullptr)
      return false;
   // Only honor the request if the session was ended for it: a later close request (e.g. QuitPlayer
   // with CS_CLOSE_APP) overrides it and the references are released here
   if (m_closing != CS_STOP_PLAY)
   {
      out.table->Release();
      for (StackedTable &stacked : out.suspended)
         stacked.table->Release();
      out = SessionSwitch();
      return false;
   }
   return true;
}

void Player::RequestCloseFromOS()
{
   // Let an open editor ask to discard its unsaved changes first
   if (m_liveUI && m_liveUI->IsEditorUIOpened())
      m_liveUI->m_editorUI.RequestClose(CS_STOP_PLAY);
   else
      SetCloseState(CS_STOP_PLAY);
}

void Player::SetCloseState(const CloseState state)
{
   if (m_closing == CS_CLOSED)
      return;
   // Ending a stacked table session pops back to the previous table instead of closing the player
   if (state == CS_STOP_PLAY && !m_tableStack.empty())
      m_pendingTablePop = true;
   else
      m_closing = state;
}

void Player::ProcessTableTransitions()
{
   // Transitions cannot be applied while the game thread owns the render frame mutex (e.g. when UpdateGameLogic
   // is called from inside a frame section like PrepareFrame): defer to the next update cycle
   if (m_frameMutexHeld)
      return;

   if (m_pendingTablePop)
   {
      m_pendingTablePop = false;
      if (!m_tableStack.empty())
      {
         StackedTable previous = m_tableStack.back();
         m_tableStack.pop_back();
         ApplyTableTransition(previous.table, false, &previous); // The stack's reference is adopted by the player
      }
   }
   if (m_pendingTable)
   {
      PinTable *const table = m_pendingTable;
      const bool stack = m_pendingTableStack;
      m_pendingTable = nullptr;
      m_pendingTableStack = false;
      ApplyTableTransition(table, stack, nullptr);
   }
}

void Player::ApplyTableTransition(PinTable *const newTable, const bool stackTable, const StackedTable *const restore)
{
   assert(newTable != nullptr);
   assert(newTable != m_ptable); // Switching to the same table is pointless and would break the reference handling below
   PinTable *const oldTable = m_ptable;
   PinTable *const baseTable = oldTable->m_liveBaseTable ? oldTable->m_liveBaseTable : oldTable;
   // For the time being, only tables of a same base table / live copy pair can be swapped
   if (newTable != baseTable && newTable->m_liveBaseTable != baseTable)
   {
      PLOGE << "Player::SetTable is limited to tables of a same base table / live copy pair";
      newTable->Release(); // Release the adopted reference
      return;
   }

   // Restoring a suspended session whose VR state differs from the current one can not be done
   // in-place (the render device configuration is bound at player creation): reroute the restore
   // as a session switch, letting the host recreate the player for it
   if (restore != nullptr && restore->wasVR != IsVR())
   {
      // When leaving a live copy, copy back the settings edited during play to the base table (as the Win32 editor does)
      if (oldTable->m_liveBaseTable)
      {
         oldTable->m_liveBaseTable->GetSettings().Load(oldTable->GetSettings());
         oldTable->m_liveBaseTable->GetSettings().SetModified(oldTable->GetSettings().IsModified());
      }
      if (m_pendingTable != nullptr) // A pending in-place transition is superseded by the session switch
      {
         m_pendingTable->Release();
         m_pendingTable = nullptr;
         m_pendingTableStack = false;
      }
      m_pendingSwitch.table = newTable; // The stack's reference is adopted by the switch
      m_pendingSwitch.playMode = restore->playMode;
      m_pendingSwitch.vr = restore->wasVR ? VROverride::ForceOn : VROverride::ForceOff;
      m_pendingSwitch.openEditor = restore->editorWasOpened;
      m_pendingSwitch.suspended = std::move(m_tableStack); // Carry over the remaining suspended sessions
      m_closing = CS_STOP_PLAY;
      return;
   }

   // Close the UIs before ending the session so that pending events are still dispatched to the script
   const bool editorWasOpened = m_liveUI->IsEditorUIOpened();
   if (m_liveUI->IsInGameUIOpened())
      m_liveUI->m_inGameUI.Close();
   if (editorWasOpened)
      m_liveUI->m_editorUI.Close();
   if (m_closing == CS_USER_INPUT) // The in-game UI requesting user input was closed by the transition
      m_closing = CS_PLAYING;

   // Wait for the render thread to be idle and take render frame ownership for the whole transition
   LockRenderThread();

   // When leaving a live copy, copy back the settings edited during play to the base table (as the Win32 editor does)
   if (oldTable->m_liveBaseTable)
   {
      oldTable->m_liveBaseTable->GetSettings().Load(oldTable->GetSettings());
      oldTable->m_liveBaseTable->GetSettings().SetModified(oldTable->GetSettings().IsModified());
   }

   if (stackTable)
   {
      oldTable->AddRef(); // Reference owned by the stack
      m_tableStack.push_back({ oldTable, m_playMode, editorWasOpened, IsVR() });
   }

   ShutdownTableSession();

   m_ptable = newTable; // The adopted reference becomes the player's one
   g_settingsService.SetTableOverride(&m_ptable->GetSettings());
   m_playMode = restore ? restore->playMode : (newTable->m_liveBaseTable ? PlayMode::Play : PlayMode::FullEdit);
   m_renderer->SetTable(newTable);
   m_liveUI->m_editorUI.SetTable(newTable);

   InitTableSession(false);

   // Restore the editor UI if it was opened in the restored/previous session, except on a play tested
   // live copy which runs without the editor (it may still be opened manually in inspect mode)
   if (restore ? restore->editorWasOpened : (editorWasOpened && newTable->m_liveBaseTable == nullptr))
      m_liveUI->OpenEditorUI();

   // Starting a new table session may have let ancillary windows (B2S, DMD, score view,...) take the
   // input focus, which would prevent the game from playing: restore focus on the playfield window
   m_playfieldWnd->RaiseAndFocus();

   m_physics->StartPhysics();
   SetPlayState(true);

   UnlockRenderThread();

   oldTable->Release();
}

Player::~Player()
{
   assert(g_pplayer == this && g_pplayer->m_closing != CS_CLOSED);

   m_attractCapture.reset();
   m_captureProgressScreen.reset();
   m_closing = CS_CLOSED;
   PLOGI << "Closing player...";

   // Release the UI first so that its teardown still sees a live script interpreter (option events,...)
   delete m_liveUI;
   m_liveUI = nullptr;

   ShutdownTableSession();

   // Release any stacked table session and pending table switch
   for (StackedTable &stacked : m_tableStack)
      stacked.table->Release();
   m_tableStack.clear();
   if (m_pendingTable)
   {
      m_pendingTable->Release();
      m_pendingTable = nullptr;
   }
   if (m_pendingSwitch.table)
   {
      m_pendingSwitch.table->Release();
      m_pendingSwitch.table = nullptr;
   }
   for (StackedTable &stacked : m_pendingSwitch.suspended)
      stacked.table->Release();
   m_pendingSwitch.suspended.clear();

   // Release plugin message Ids
   const MsgPluginAPI *msgApi = &m_pluginManager.GetMsgAPI();
   msgApi->UnsubscribeMsg(m_onAudioUpdatedMsgId, OnAudioUpdated, this);
   msgApi->ReleaseMsgID(m_onAudioUpdatedMsgId);
   msgApi->UnsubscribeMsg(m_onAudioSrcChangedMsgId, OnAudioSrcChanged, this);
   msgApi->ReleaseMsgID(m_onAudioSrcChangedMsgId);
   msgApi->ReleaseMsgID(m_getAudioSrcMsgId);
   msgApi->UnsubscribeMsg(m_getAudioOutputMsgId, OnGetAudioOutput, this);
   msgApi->ReleaseMsgID(m_getAudioOutputMsgId);
   msgApi->ReleaseMsgID(m_onPrepareFrameMsgId);
   msgApi->UnsubscribeMsg(m_onAuxRendererChgId, OnAuxRendererChanged, this);
   msgApi->ReleaseMsgID(m_getAuxRendererId);
   msgApi->ReleaseMsgID(m_onAuxRendererChgId);

   m_pluginManager.UnloadPlugins();

   // Save adjusted VR settings
   if (m_renderer->m_stereo3D == STEREO_VR)
   {
      m_vrDevice->SaveVRSettings(g_settingsService.GetAppSettings());
      // Restore SDL's default of suppressing joystick events while unfocused (enabled for VR in the constructor)
      SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
   }

   // FIXME remove or at least move legacy ushock to a plugin
   ushock_output_shutdown();

#ifdef ENABLE_DX9
   m_renderer->m_renderDevice->m_basicShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_DMDShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_FBShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_flasherShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_lightShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_ballShader->UnbindSamplers();
#endif

#ifdef PLAYBACK
   if (m_fplaylog)
      fclose(m_fplaylog);
#endif

   for (size_t i = 0; i < m_controlclsidsafe.size(); i++)
      delete m_controlclsidsafe[i];
   m_controlclsidsafe.clear();

   m_changed_vht.clear();

   #ifdef ENABLE_XR
   if (m_vrDevice)
      m_vrDevice->DiscardVisibilityMask();
   #endif
   m_renderer = nullptr;
   m_pluginManager.GetMsgAPI().FlushPendingCallbacks(m_pluginAPI.GetVPXEndPointId());
   LockForegroundWindow(false);
   delete m_playfieldWnd;
   m_playfieldWnd = nullptr;

   delete m_vrDevice;
   m_vrDevice = nullptr;

   SDL_QuitSubSystem(SDL_INIT_VIDEO); // Balances the init done in the constructor

   m_pininput.LogFlipLatencySummary();
   m_logicProfiler.LogWorstFrame();
   if (&m_logicProfiler != m_renderProfiler)
   {
      m_renderProfiler->LogWorstFrame();
      delete m_renderProfiler;
      m_renderProfiler = nullptr;
   }
   g_frameProfiler = nullptr;

   g_settingsService.ClearTableOverride(&m_ptable->GetSettings());
   g_pplayer = nullptr;

   restore_win_timer_resolution();

   m_ptable->Release();

   SDL_ShowCursor();
   PLOGI << "Player closed.";
}

void Player::InitFPS()
{
   m_fps = 0.f;
   m_lastMaxChangeTime = 0;
   m_script_max = 0;
   m_physics->ResetStats();
   m_logicProfiler.Reset();
   if (&m_logicProfiler != m_renderProfiler)
      m_renderProfiler->Reset();
}

InfoMode Player::GetInfoMode() const {
   return m_infoMode;
}

ProfilingMode Player::GetProfilingMode() const
{
   const InfoMode mode = GetInfoMode();
   if (mode == IF_PROFILING)
      return ProfilingMode::PF_ENABLED;
   else
      return ProfilingMode::PF_DISABLED;
}

bool Player::ShowFPSonly() const
{
   const InfoMode mode = GetInfoMode();
   return mode == IF_FPS || mode == IF_STATIC_ONLY || mode == IF_AO_ONLY;
}

bool Player::ShowStats() const
{
   const InfoMode mode = GetInfoMode();
   return mode == IF_FPS || mode == IF_PROFILING;
}

bool Player::ShouldHideDesktopCursor() const { return !IsVR() || (m_renderer && m_renderer->NeedsDesktopSceneRender()); }

void Player::OnFocusChanged()
{
   // A lost focus event happens during player destruction when the main window is destroyed
   if (m_closing == CS_CLOSED)
      return;

   SetPlayState(m_wantsToPlay, m_pauseTimeTarget == 0 ? 0 : max(1u, m_pauseTimeTarget - min(m_pauseTimeTarget, m_time_msec)));

   if (m_playfieldWnd->IsFocused())
   {
      PLOGI << "Playfield window gained focus";
   }
   else
   {
#ifdef _MSC_VER
      HWND foregroundWnd = GetForegroundWindow();
      if (foregroundWnd)
      {
         string focusedWnd = "undefined"s;
         DWORD foregroundProcessId;
         const DWORD foregroundThreadId = GetWindowThreadProcessId(foregroundWnd, &foregroundProcessId);
         char tmp[MAXSTRING];
         if (foregroundProcessId)
         {
            HANDLE foregroundProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION /* PROCESS_QUERY_INFORMATION | PROCESS_VM_READ */, FALSE, foregroundProcessId);
            if (foregroundProcess)
            {
               if (GetProcessImageFileName(foregroundProcess, tmp, std::size(tmp)))
                  focusedWnd = tmp;
            }
         }
         GetWindowText(foregroundWnd, tmp, std::size(tmp));
         PLOGI << "Playfield window lost focus to window with title: '" << tmp << "' created by application: " << focusedWnd;
      }
      else
      {
         PLOGI << "Playfield window lost focus.";
      }
#else
      PLOGI << "Playfield window lost focus.";
#endif
   }
}

void Player::SetPlayState(const bool isPlaying, const uint32_t delayBeforePauseMs)
{
   m_wantsToPlay = isPlaying;
   m_pauseTimeTarget = (!isPlaying || delayBeforePauseMs == 0.f) ? 0 : (m_time_msec + delayBeforePauseMs);

   const bool willPlay = IsPlaying(m_playfieldWnd->IsVisible());
   if (m_playing != willPlay)
   {
      m_playing = willPlay;

      if (m_playing)
      {
         if (m_trackTableSessionStats)
            m_tableSessionStartTime = SDL_GetTicksNS() / 1000;
         m_noTimeCorrect = true; // Disable physics engine time correction on next physic update
         UnpauseMusic();
         PLOGI << "Unpausing Game";
         if (!IsEditorMode())
            m_ptable->FireVoidEvent(DISPID_GameEvents_UnPaused); // signal the script that the game is now running again
      }
      else
      {
         if (m_tableSessionStartTime != 0)
         {
            m_tableSessionPlayTime += SDL_GetTicksNS() / 1000 - m_tableSessionStartTime;
            m_tableSessionStartTime = 0;
         }
         PauseMusic();
         PLOGI << "Pausing Game";
         if (!IsEditorMode())
            m_ptable->FireVoidEvent(DISPID_GameEvents_Paused); // signal the script that the game is now paused
      }
   }
}

void Player::OnScriptError(ScriptInterpreter::ErrorType type, int line, int column, const string &description, const vector<string> &stackDump)
{
   if (m_playMode == Player::PlayMode::CaptureAttract)
      SetCloseState(Player::CloseState::CS_STOP_PLAY);

   const string errorType = (type == ScriptInterpreter::ErrorType::Runtime) ? "Runtime" : "Compile";
   const string desc = string_from_utf8_or_cp1252(description.c_str(), description.length());
   PLOGE << errorType << " error on line " << line << ", col " << column << ": " << desc;
   if (m_liveUI && m_nScriptErrorNotification < 200)
   {
      m_liveUI->PushNotification(errorType + " error: " + desc, 5000);
      m_nScriptErrorNotification++;
   }

   // Report to the script editor, if any (live editor pane through the LiveUI,
   // Win32 code view through the table editor sink). Debugger console errors are
   // about the typed command, not a line of the table script
   if (m_liveUI && type != ScriptInterpreter::ErrorType::DebugConsole)
      m_liveUI->m_editorUI.OnScriptError(type, line, column, desc, stackDump);
   if (m_ptable->m_tableEditor)
      m_ptable->m_tableEditor->OnScriptError(type, line, column, description, stackDump);
   else if (m_ptable->m_liveBaseTable && m_ptable->m_liveBaseTable->m_tableEditor)
      m_ptable->m_liveBaseTable->m_tableEditor->OnScriptError(type, line, column, description, stackDump);
}

Ball *Player::CreateBall(const float x, const float y, const float z, const float vx, const float vy, const float vz, const float radius, const float mass)
{
   CComObject<Ball> *pBall;
   CComObject<Ball>::CreateInstance(&pBall);
   pBall->AddRef();
   pBall->Init(x, y, false, true);
   pBall->m_runtimeBall = true;
   m_ptable->AddPart(pBall);
   pBall->m_hitBall.m_d.m_pos.z = z + radius;
   pBall->m_hitBall.m_d.m_mass = mass;
   pBall->m_hitBall.m_d.m_radius = radius;
   pBall->m_hitBall.m_d.m_vel = { vx, vy, vz };
   pBall->m_d.m_useTableRenderSettings = true;
   pBall->TimerSetup(m_vht);
   pBall->RenderSetup(m_renderer.get());
   pBall->PhysicSetup(m_physics, false);
   m_vball.push_back(pBall);
   pBall->Release(); // The ball is owned by the table, not by the player
   assert(GetRefCount(pBall) == 1);
   if (!m_pactiveballDebug)
      m_pactiveballDebug = pBall;
   if (m_scriptInterpreter)
      m_scriptInterpreter->AddItem(pBall, false);
   return pBall;
}

void Player::DestroyBall(Ball *pBall)
{
   assert(pBall);
   if (!pBall) return;

   RemoveFromVectorSingle(m_vball, pBall);
   m_vballDelete.push_back(pBall);
   pBall->PhysicRelease(m_physics, false);

   if (m_pactiveball == pBall)
      m_pactiveball = m_vball.empty() ? nullptr : m_vball.front();
   if (m_pactiveballDebug == pBall)
      m_pactiveballDebug = m_vball.empty() ? nullptr : m_vball.front();
   m_liveUI->m_ballControl.ClearDraggedBall(pBall);
}

void Player::SetCabinetAutoFitMode(int mode)
{
   m_cabinetAutoFitMode = mode;
   if (m_cabinetAutoFitMode != 0 && m_ptable->GetViewMode() == ViewSetupID::BG_FULLSCREEN)
   {
      Vertex3Ds playerPos(m_ptable->GetSettings().GetPlayer_ScreenPlayerX(), m_ptable->GetSettings().GetPlayer_ScreenPlayerY(), m_ptable->GetSettings().GetPlayer_ScreenPlayerZ());
      m_ptable->GetViewSetup().SetWindowAutofit(m_ptable, playerPos, m_renderer->GetDisplayAspectRatio(), m_cabinetAutoFitPos, m_cabinetAutoFitMode == 2, [](string) { });
   }
}

void Player::SetCabinetAutoFitPos(float pos)
{
   m_cabinetAutoFitPos = pos;
   if (m_cabinetAutoFitMode == 1 && m_ptable->GetViewMode() == ViewSetupID::BG_FULLSCREEN)
   {
      Vertex3Ds playerPos(m_ptable->GetSettings().GetPlayer_ScreenPlayerX(), m_ptable->GetSettings().GetPlayer_ScreenPlayerY(), m_ptable->GetSettings().GetPlayer_ScreenPlayerZ());
      m_ptable->GetViewSetup().SetWindowAutofit(m_ptable, playerPos, m_renderer->GetDisplayAspectRatio(), m_cabinetAutoFitPos, m_cabinetAutoFitMode == 2, [](string) { });
   }
}

void Player::FireTimers(const int mode)
{
   m_deferTimerChanges = true;
   switch (mode)
   {
   case 0:
   {
      for (const auto &pht : m_vht)
         pht->Update(m_time_msec);
      break;
   }
      
   case -1:
      for (const auto &pht : m_vht)
         pht->OnNewFrame();
      break;
      
   case -2:
      for (const auto& pht : m_vht)
         pht->OnGameSync();
      break;
   }
   m_deferTimerChanges = false;
   
   for (const TimerOnOff& changedHT : m_changed_vht)
   {
      const auto it = std::find(m_vht.begin(), m_vht.end(), changedHT.m_timer);
      if (changedHT.m_enabled)
      { // Add to active timer list
         if (it == m_vht.end())
            m_vht.push_back(changedHT.m_timer);
      }
      else 
      { // Remove from active timer list
         if (it != m_vht.end())
            m_vht.erase(it);
      }
   }
   m_changed_vht.clear();
}

void Player::TimerStateChange(HitTimer * const hittimer, bool enabled)
{
   if (m_deferTimerChanges)
   { // To avoid problems with timers dis/enabling themselves when fired, we defer their state changes
      if (enabled)
         hittimer->SetInterval(hittimer->GetInterval());
      else
         hittimer->Defer();
      m_changed_vht.emplace_back(hittimer, enabled);
   }
   else if (enabled)
   { // Add to active timer list
      hittimer->SetInterval(hittimer->GetInterval());
      #ifdef _DEBUG
      const auto it = std::find(m_vht.begin(), m_vht.end(), hittimer);
      assert(it == m_vht.end()); // As this must be a state change, so the timer may not be present as it was disabled
      #endif
      m_vht.push_back(hittimer);
   }
   else 
   { // Remove from active timer list
      const auto it = std::find(m_vht.begin(), m_vht.end(), hittimer);
      assert(it != m_vht.end()); // As this must be a state change, so the timer may not be missing as it was enabled
      m_vht.erase(it);
   }
}

void Player::TimerSetup(IEditable *editable) { editable->TimerSetup(m_vht); }

void Player::TimerRelease(IEditable *editable) { editable->TimerRelease(m_vht); }


string Player::GetPerfInfo()
{
   // Make it more or less readable by updating only once per second
   static string txt;
   static uint64_t lastUpdate = 0;
   const uint64_t now = SDL_GetTicks();
   if (lastUpdate != 0 && now - lastUpdate < 1000)
      return txt;

   lastUpdate = now;
   std::ostringstream info;
   info << std::fixed << std::setprecision(1);
   
   const bool resetMax = m_time_msec - m_lastMaxChangeTime > 1000;

   if (m_logicProfiler.GetPrev(FrameProfiler::PROFILE_SCRIPT) > m_script_max || resetMax)
      m_script_max = m_logicProfiler.GetPrev(FrameProfiler::PROFILE_SCRIPT);

   if (resetMax)
      m_lastMaxChangeTime = m_time_msec;

   // Renderer additional information
   info << "Triangles: " << ((m_renderer->m_renderDevice->m_frameDrawnTriangles + 999) / 1000) << "k per frame, "
        << ((m_renderer->GetNPrerenderTris() + m_renderer->m_renderDevice->m_frameDrawnTriangles + 999) / 1000) << "k overall.\n";
   info << "Draw calls: " << m_renderer->m_renderDevice->Perf_GetNumDrawCalls() << "  (" << m_renderer->m_renderDevice->Perf_GetNumLockCalls() << " Locks)\n";
   info << "State changes: " << m_renderer->m_renderDevice->Perf_GetNumStateChanges() << '\n';
   info << "Texture changes: " << m_renderer->m_renderDevice->Perf_GetNumTextureChanges() << " (" << m_renderer->m_renderDevice->Perf_GetNumTextureUploads() << " Uploads)\n";
   info << "Shader/Parameter changes: " << m_renderer->m_renderDevice->Perf_GetNumTechniqueChanges() << " / " << m_renderer->m_renderDevice->Perf_GetNumParameterChanges() << '\n';
#if defined(ENABLE_BGFX)
   info << "Uniform cache hits/uploads: " << m_renderer->m_renderDevice->Perf_GetUniformCacheFastHits() << '+' << m_renderer->m_renderDevice->Perf_GetUniformCacheShadowHits() << " / "
        << m_renderer->m_renderDevice->Perf_GetUniformCacheUploads() << " (" << (m_renderer->m_renderDevice->Perf_GetUniformCacheSkippedBytes() + 1023) / 1024 << "kB skipped)\n";
#endif
   info << "Objects: " << static_cast<unsigned int>(m_ptable->GetParts().size()) << '\n';
   info << '\n';

   // Physics additional information
   info << m_physics->GetPerfInfo(resetMax);
   info << "Ball Velocity / Ang.Vel.: " << (m_pactiveball ? (m_pactiveball->GetVelocity() + (float)PHYS_FACTOR * m_physics->GetGravity()).Length() : -1.f) << ' '
        << (m_pactiveball ? (m_pactiveball->m_hitBall.m_angularmomentum / m_pactiveball->m_hitBall.Inertia()).Length() : -1.f) << '\n';

   // Draw performance readout - at end of CPU frame, so hopefully the previous frame
   //  (whose data we're getting) will have finished on the GPU by now.
   #if defined(ENABLE_DX9) // No GPU profiler for OpenGL / BGFX
   if (GetProfilingMode() != PF_DISABLED && m_closing == CS_PLAYING)
   {
      info << '\n';
      info << "Detailed (approximate) GPU profiling:\n";

      m_renderer->m_gpu_profiler.WaitForDataAndUpdate();

      double dTDrawTotal = 0.0;
      for (GTS gts = GTS_BeginFrame; gts < GTS_EndFrame; gts = GTS(gts + 1))
         dTDrawTotal += m_renderer->m_gpu_profiler.DtAvg(gts);

      info << std::setw(4) << std::setprecision(2);
      if (GetProfilingMode() == PF_ENABLED)
      {
         info << " Draw time: " << float(1000.0 * dTDrawTotal) << " ms\n";
         for (GTS gts = GTS(GTS_BeginFrame + 1); gts < GTS_EndFrame; gts = GTS(gts + 1))
         {
            info << "   " << GTS_name[gts] << ": " << float(1000.0 * m_renderer->m_gpu_profiler.DtAvg(gts)) << " ms (" << float(100. * m_renderer->m_gpu_profiler.DtAvg(gts) / dTDrawTotal) << "%%)\n";
         }
         info << " Frame time: " << float(1000.0 * (dTDrawTotal + m_renderer->m_gpu_profiler.DtAvg(GTS_EndFrame))) << " ms\n";
      }
      else
      {
         for (GTS gts = GTS(GTS_BeginFrame + 1); gts < GTS_EndFrame; gts = GTS(gts + 1))
         {
            info << ' ' << GTS_name_item[gts] << ": " << float(1000.0 * m_renderer->m_gpu_profiler.DtAvg(gts)) << " ms (" << float(100. * m_renderer->m_gpu_profiler.DtAvg(gts) / dTDrawTotal)
                 << "%%)\n";
         }
      }
   }
   #endif

   txt = info.str();

   return txt;
}

void Player::LockForegroundWindow(const bool enable)
{
#ifdef _MSC_VER
   // TODO how do we handle this situation with multiple windows, some being full-screen, other not ?
   if (m_playfieldWnd && m_playfieldWnd->GetWindowMode() == Window::ExclusiveFullscreen) // revert special tweaks of exclusive full-screen app
      ::LockSetForegroundWindow(enable ? LSFW_LOCK : LSFW_UNLOCK);
#endif
}

// Keyboard and text input events are emitted with the windowID of the window holding keyboard focus.
// A window may hold keyboard input without being the foreground window (for example when the
// application loses the foreground status during startup): SDL then reports the events with a
// windowID of 0 (see https://github.com/libsdl-org/SDL/issues/13777). Re-associate them to the
// window actually holding keyboard input so they are not filtered out by the per window dispatch,
// eventually defaulting to the playfield window since a key event necessarily targets one of our windows.
SDL_Window *Player::GetInputEventWindow(SDL_WindowID &windowID) const
{
   if (SDL_Window *wnd = SDL_GetWindowFromID(windowID); wnd != nullptr)
      return wnd;
#if defined(_WIN32)
   const HWND focus = GetFocus();
   for (VPX::Window *const wnd : { m_playfieldWnd, m_backglassOutput.GetWindow(), m_scoreViewOutput.GetWindow(), m_topperOutput.GetWindow() })
   {
      if (wnd && wnd->GetNativeHWND() == focus)
      {
         windowID = SDL_GetWindowID(wnd->GetCore());
         return wnd->GetCore();
      }
   }
#endif
   SDL_Window *const playfield = m_playfieldWnd ? m_playfieldWnd->GetCore() : nullptr;
   if (playfield)
      windowID = SDL_GetWindowID(playfield);
   return playfield;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++

void Player::ProcessOSMessages(const bool isInitialized)
{
   // Only process OS messages on OS thread
   if (std::this_thread::get_id() != m_osThreadId)
      return;

   const uint64_t startTick = SDL_GetTicksNS() / 1000;
   SDL_Event e;
   bool isPFWnd = true;
   static Vertex2D dragStart;
   static int dragging = 0;
#ifndef __LIBVPINBALL__
   while (SDL_PollEvent(&e) != 0)
#else
   while (VPinballLib::VPinballLib::Instance().PollAppEvent(e))
#endif
   {
      switch (e.type)
      {
      case SDL_EVENT_QUIT:
         RequestCloseFromOS();
         break;

      case SDL_EVENT_DROP_FILE:
         if (m_playMode == PlayMode::Frontend && e.drop.data)
            VPX::Frontend::FrontendUI::OpenTableFile(PathFromUTF8(e.drop.data));
         break;

      case SDL_EVENT_WINDOW_FOCUS_GAINED:
      case SDL_EVENT_WINDOW_FOCUS_LOST:
         isPFWnd = (SDL_GetWindowFromID(e.window.windowID) == m_playfieldWnd->GetCore()) || IsVR();
         OnFocusChanged();
         break;

      case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
         isPFWnd = (SDL_GetWindowFromID(e.window.windowID) == m_playfieldWnd->GetCore()) || IsVR();
         RequestCloseFromOS();
         break;

      case SDL_EVENT_WINDOW_RESIZED:
      case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      {
         SDL_Window* const wnd = SDL_GetWindowFromID(e.window.windowID);
         if (m_playfieldWnd->GetCore() == wnd)
            m_playfieldWnd->OnResized();
         else
         {
            for (VPX::RenderOutput* const output : { &m_backglassOutput, &m_scoreViewOutput, &m_topperOutput })
               if (output->GetMode() == VPX::RenderOutput::OM_WINDOW && output->GetWindow()->GetCore() == wnd)
                  output->GetWindow()->OnResized();
            // The desktop display window presented in VR is owned by the render device
            if (IsVR() && m_renderer && m_renderer->m_renderDevice->m_outputWnd.size() >= 2 && m_renderer->m_renderDevice->m_outputWnd[1]->GetCore() == wnd)
               m_renderer->m_renderDevice->m_outputWnd[1]->OnResized();
         }
         break;
      }

      case SDL_EVENT_KEY_UP:
      case SDL_EVENT_KEY_DOWN: isPFWnd = (GetInputEventWindow(e.key.windowID) == m_playfieldWnd->GetCore()) || IsVR(); break;

      case SDL_EVENT_TEXT_INPUT: isPFWnd = (GetInputEventWindow(e.text.windowID) == m_playfieldWnd->GetCore()) || IsVR(); break;
      case SDL_EVENT_MOUSE_WHEEL: isPFWnd = (SDL_GetWindowFromID(e.wheel.windowID) == m_playfieldWnd->GetCore()) || IsVR(); break;
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
      case SDL_EVENT_MOUSE_BUTTON_UP:
         isPFWnd = (SDL_GetWindowFromID(e.button.windowID) == m_playfieldWnd->GetCore()) || IsVR();
         if (!isPFWnd)
         {
            if (e.type == SDL_EVENT_MOUSE_BUTTON_UP)
               dragging = 0;
            else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && dragging == 0)
               dragging = 1;
         }
         break;

      case SDL_EVENT_MOUSE_MOTION:
         isPFWnd = (SDL_GetWindowFromID(e.motion.windowID) == m_playfieldWnd->GetCore()) || IsVR();
         if (isPFWnd)
         {
            static float m_lastcursorx = FLT_MAX, m_lastcursory = FLT_MAX;
            if (m_lastcursorx != e.motion.x || m_lastcursory != e.motion.y)
            {
               if (m_lastcursorx != FLT_MAX) // hacky...
                  SDL_ShowCursor();
               m_lastcursorx = e.motion.x;
               m_lastcursory = e.motion.y;
            }
         }
         else if (dragging)
         {
            // Handle dragging of auxiliary windows
            static const std::vector<string> settingPages = {
               "settings/display_backglass"s,
               "settings/display_scoreview"s,
               "settings/display_topper"s,
            };
            const SDL_Window *const sdlWnd = SDL_GetWindowFromID(e.motion.windowID);
            std::vector<VPX::Window *> windows = {
               m_backglassOutput.GetWindow(),
               m_scoreViewOutput.GetWindow(),
               m_topperOutput.GetWindow(),
            };
            for (int i = 0; i <3; i++)
            {
               VPX::Window *wnd = windows[i];
               if (wnd && (sdlWnd == wnd->GetCore()) && m_liveUI->m_inGameUI.IsOpened(settingPages[i]))
               {
                  SDL_Point point;
                  wnd->GetPos(point.x, point.y);
                  SDL_DisplayID display = SDL_GetDisplayForPoint(&point);
                  Vertex2D click((float)point.x + e.motion.x, (float)point.y + e.motion.y);
                  point.x = static_cast<int>(static_cast<float>(point.x) + click.x - dragStart.x);
                  point.y = static_cast<int>(static_cast<float>(point.y) + click.y - dragStart.y);
                  if (display)
                  {
                     SDL_Rect bounds;
                     SDL_GetDisplayBounds(display, &bounds);
                     // A window larger than the display stays aligned to its top left corner
                     point.x = clamp(point.x, bounds.x, max(bounds.x, bounds.x + bounds.w - wnd->GetWidth()));
                     point.y = clamp(point.y, bounds.y, max(bounds.y, bounds.y + bounds.h - wnd->GetHeight()));
                  }
                  if (dragging > 1)
                     wnd->SetPos(point.x, point.y);
                  dragStart = click;
                  dragging = 2;
                  break;
               }
            }
         }
         break;
      }

      if (!isInitialized)
         continue;

      // Forward events to ImGui, including touch/pen events which are forwarded as mouse events
      if (isPFWnd && m_liveUI)
         m_liveUI->HandleSDLEvent(e);

      m_pininput.HandleSDLEvent(e);

      // Limit to 1ms of OS message processing per call
      if ((SDL_GetTicksNS() / 1000 - startTick) > 1000ull)
         break;
   }

   #if BX_PLATFORM_WINDOWS
   if (m_renderer)
      m_renderer->m_renderDevice->OnInputSampled();
   #endif
};

class AttractCapture
{
public:
   explicit AttractCapture(Player *player)
      : m_player(player)
      , m_spec(*player->m_captureSpec)
      , m_lightStates(player->m_nFrameToCapture)
   {
      m_nLights = 0;
      for (const auto &edit : m_player->m_ptable->GetParts())
         if (edit->GetItemType() == eItemLight)
            m_nLights++;

      for (const CaptureSpec::Display &display : m_spec.displays)
      {
         CaptureOutput output;
         output.display = display;
         output.window = nullptr;
         VPX::RenderOutput *renderOutput = nullptr;
         switch (display.id)
         {
         case CaptureSpec::DisplayId::Playfield:
            output.renderTarget = m_player->m_renderer->GetCapturePlayfieldTarget();
            if (output.renderTarget == nullptr)
               output.window = m_player->m_playfieldWnd;
            break;
         case CaptureSpec::DisplayId::Backglass: renderOutput = &m_player->m_backglassOutput; break;
         case CaptureSpec::DisplayId::ScoreView: renderOutput = &m_player->m_scoreViewOutput; break;
         case CaptureSpec::DisplayId::Topper: renderOutput = &m_player->m_topperOutput; break;
         }
         const bool legacyOptionalBackglass = display.width == -1 && display.height == -1 && display.id == CaptureSpec::DisplayId::Backglass;
         if (renderOutput != nullptr)
         {
            if (renderOutput->GetMode() == VPX::RenderOutput::OM_WINDOW)
               output.window = renderOutput->GetWindow();
#ifdef ENABLE_BGFX
            else if (renderOutput->GetMode() == VPX::RenderOutput::OM_CAPTURE)
               output.renderTarget = m_player->m_renderer->EnableCaptureAncillaryOutput(CaptureSpec::GetWindowId(display.id), renderOutput->GetWidth(), renderOutput->GetHeight());
#endif
            else if (!legacyOptionalBackglass)
               m_initializationError = "Capture display '"s + CaptureSpec::GetDisplayId(display.id) + "' is not a dedicated output window"s;
         }
         if (output.window == nullptr && output.renderTarget == nullptr)
         {
            if (!legacyOptionalBackglass && m_initializationError.empty())
               m_initializationError = "Capture display '"s + CaptureSpec::GetDisplayId(display.id) + "' is not available"s;
            if (legacyOptionalBackglass)
               continue;
         }

         output.finalFile = output.display.file;
         output.captureFile = output.display.file;
         if (m_spec.mode == CaptureSpec::Mode::Still)
            output.captureFile = GetTemporaryCaptureFile(output.finalFile);
         if (m_spec.mode == CaptureSpec::Mode::Video && output.display.sequencePrefix.empty())
         {
            std::filesystem::path stem = output.display.file.stem();
            stem += "_";
            const std::filesystem::path frameDir = m_spec.workDir.empty() ? output.display.file.parent_path() : m_spec.workDir;
            output.display.sequencePrefix = frameDir / stem;
         }
         const std::filesystem::path dir = m_spec.mode == CaptureSpec::Mode::Still ? output.display.file.parent_path() : output.display.sequencePrefix.parent_path();
         if (!dir.empty())
         {
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
         }
         if (output.display.width > 0 && output.display.height > 0 && (output.GetWidth() != output.display.width || output.GetHeight() != output.display.height))
         {
            m_initializationError = "Capture display '"s + CaptureSpec::GetDisplayId(display.id) + "' size is "s + std::to_string(output.GetWidth()) + "x"s
               + std::to_string(output.GetHeight()) + " instead of the requested "s + std::to_string(output.display.width) + "x"s + std::to_string(output.display.height);
         }
         if (output.renderTarget != nullptr && m_player->m_captureProgressScreen != nullptr)
            m_player->m_captureProgressScreen->SetPreview(display.id, output.GetWidth(), output.GetHeight(), output.renderTarget);
         m_outputs.push_back(output);
      }
      if (m_outputs.empty() && m_initializationError.empty())
         m_initializationError = "Capture specification does not resolve to any output window"s;

#ifndef ENABLE_BGFX
      // Legacy single-window renderers can not show the capture UI without contaminating
      // window captures, so they keep the former minimal progress window.
      if (m_spec.hide)
      {
         m_progressWindow = SDL_CreateWindow("VPX Media Capture", 520, 88, SDL_WINDOW_BORDERLESS | SDL_WINDOW_UTILITY);
         if (m_progressWindow != nullptr)
            m_progressRenderer = SDL_CreateRenderer(m_progressWindow, nullptr);
      }
#endif
   }

   ~AttractCapture()
   {
      // A finalization in flight must complete before teardown: it writes the capture state
      // and results this object owns (the session close then proceeds without its outputs)
      if (m_finalizeThread.joinable())
         m_finalizeThread.join();
      if (m_progressRenderer != nullptr)
         SDL_DestroyRenderer(m_progressRenderer);
      if (m_progressWindow != nullptr)
         SDL_DestroyWindow(m_progressWindow);
      std::error_code ec;
      for (const CaptureOutput &output : m_outputs)
      {
         if (m_spec.mode == CaptureSpec::Mode::Still)
            std::filesystem::remove(output.captureFile, ec);
         else
         {
            for (int i = 1; i <= m_player->m_nFrameToCapture; i++)
            {
               std::filesystem::remove(GetFilename(output, i, true), ec);
               if (m_spec.video.output == CaptureSpec::VideoOutput::F4v)
                  std::filesystem::remove(GetFilename(output, i, false), ec);
            }
            if (m_spec.video.output == CaptureSpec::VideoOutput::F4v)
               std::filesystem::remove(GetTemporaryCaptureFile(output.finalFile), ec);
         }
      }
      if (!m_spec.workDir.empty())
         std::filesystem::remove(m_spec.workDir, ec);
   }

   void Update()
   {
      std::lock_guard lock(m_captureMutex);

      RenderLegacyProgress();

      if (!m_initializationError.empty())
      {
         PLOGE << m_initializationError;
         Player::CaptureResult result;
         result.error = m_initializationError;
         m_player->m_captureResults.push_back(result);
         m_player->m_captureFailed = true;
         m_player->SetCloseState(Player::CloseState::CS_STOP_PLAY);
         return;
      }

      // Physics timestamps are only initialized when the game starts: skip the update until then
      // (the initial quick render triggers a game logic update before StartPhysics is called)
      if (!m_player->m_physics->IsStarted())
         return;

      // Finalization can be expensive (video encoding): it runs on a worker thread so the game
      // loop keeps rendering the progress UI meanwhile. The session is only closed once the
      // worker is done and its results are adopted back on this thread.
      if (m_captureComplete)
      {
         if (!m_finalizeStarted)
         {
            m_finalizeStarted = true;
            m_finalizeThread = std::thread(
               [this]()
               {
                  FinishCapture();
                  m_finalizeDone.store(true, std::memory_order_release);
               });
            return;
         }
         if (!m_finalizeDone.load(std::memory_order_acquire))
            return; // Encode running on its worker: keep the session alive, rendering the progress UI
         if (m_finalizeThread.joinable())
            m_finalizeThread.join();
         for (Player::CaptureResult &result : m_finalizeResults)
            m_player->m_captureResults.push_back(std::move(result));
         m_finalizeResults.clear();
         if (m_finalizeFailed)
            m_player->m_captureFailed = true;
         m_player->SetCloseState(Player::CloseState::CS_STOP_PLAY);
         return;
      }

      m_player->m_physics->UpdatePhysics(max(m_captureTime, m_player->m_physics->GetCurrentTime()));
      m_player->FireTimers(-2);

      const uint64_t startupLength = static_cast<uint64_t>(m_spec.startupWaitSeconds) * 1000000;
      const uint64_t startupEnd = m_player->m_physics->GetStartTime() + startupLength;

      // Fast forward to capture start time
      uint64_t nextInputPoll = 0;
      while (m_player->m_physics->GetCurrentTime() < startupEnd)
      {
         const uint64_t inputNow = SDL_GetTicksNS() / 1000;
         if (inputNow >= nextInputPoll)
         {
            m_player->ProcessOSMessages();
            m_player->m_pininput.ProcessInput();
            if (m_player->GetCloseState() != Player::CS_PLAYING)
               return;
            nextInputPoll = inputNow + 20000;
         }
         m_captureTime = min(m_captureTime + 1000000 / 120, startupEnd + PHYSICS_STEPTIME);
         m_player->m_overall_frames++;
         const float diff_time_msec = (float)(m_player->m_time_msec - m_player->m_last_frame_time_msec);
         m_player->m_last_frame_time_msec = m_player->m_time_msec;
         if (diff_time_msec > 0.f)
            for (IEditable *editable : m_player->m_ptable->GetParts())
               if (auto ph = editable->GetIRenderable(); ph)
                  ph->UpdateAnimation(diff_time_msec);
         m_player->FireTimers(-1);
         m_player->FireTimers(-2);
         m_player->m_physics->UpdatePhysics(m_captureTime);
         m_player->m_pluginManager.ProcessAsyncCallbacks();
         m_captureStartupEndTime = SDL_GetTicksNS() / 1000;
         m_captureStartupEndPhysicsTime = m_player->m_physics->GetCurrentTime();
         m_startupInitialized = true;
      }

      if (!m_startupInitialized)
      {
         m_captureStartupEndTime = SDL_GetTicksNS() / 1000;
         m_captureStartupEndPhysicsTime = m_player->m_physics->GetCurrentTime();
         m_startupInitialized = true;
         EmitProgress("warmup", 0, 1);
      }

      // Run 1s of normal emulation to stabilize
      if (m_player->m_physics->GetCurrentTime() < m_captureStartupEndPhysicsTime + 1000000)
      {
         m_captureTime = m_captureStartupEndPhysicsTime + SDL_GetTicksNS() / 1000 - m_captureStartupEndTime;
      }

      // Stepped emulation & rendering at the capture frequency
      else if (!m_captureRequested && m_player->GetCloseState() == Player::CS_PLAYING)
      {
         m_captureRequested = true;
         vector<VPX::Window *> windows;
         vector<RenderTarget *> renderTargets;
         vector<std::filesystem::path> filenames;
         for (const CaptureOutput &output : m_outputs)
         {
            windows.push_back(output.window);
            renderTargets.push_back(output.renderTarget);
            filenames.push_back(GetFilename(output, m_captureFrameNumber, true));
         }
         // Screenshot completion is asynchronous in multithreaded rendering. Do not keep this capture
         // alive through the callback: if the session is closed before completion, the player and its
         // output windows may already be gone when the render thread answers.
         std::weak_ptr<AttractCapture> weakCapture = m_player->m_attractCapture;
#ifdef ENABLE_BGFX
         m_player->m_renderer->m_renderDevice->CaptureScreenshot(
            windows, renderTargets, filenames, [weakCapture](bool success)
#else
         m_player->m_renderer->m_renderDevice->CaptureScreenshot(
            windows, filenames, [weakCapture](bool success)
#endif
            {
               if (const std::shared_ptr<AttractCapture> capture = weakCapture.lock())
                  capture->OnCapture(success);
            },
            1);
      }
   }

private:
   struct CaptureOutput
   {
      CaptureSpec::Display display;
      VPX::Window *window = nullptr;
      RenderTarget *renderTarget = nullptr;
      std::filesystem::path finalFile;
      std::filesystem::path captureFile;

      int GetWidth() const { return window != nullptr ? window->GetPixelWidth() : renderTarget->GetWidth(); }
      int GetHeight() const { return window != nullptr ? window->GetPixelHeight() : renderTarget->GetHeight(); }
   };

   static std::filesystem::path GetTemporaryCaptureFile(const std::filesystem::path &target)
   {
      return target.parent_path() / PathFromUTF8(PathToUTF8(target.stem()) + ".capturetmp"s + PathToUTF8(target.extension()));
   }

   static bool InstallCaptureFile(const std::filesystem::path &temporary, const std::filesystem::path &target, string &error)
   {
#ifdef _WIN32
      if (MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0)
         return true;
      error = "Failed to install capture output '"s + PathToUTF8(target) + "' (error #"s + std::to_string(GetLastError()) + ")"s;
      return false;
#else
      std::error_code ec;
      std::filesystem::rename(temporary, target, ec);
      if (!ec)
         return true;
      error = "Failed to install capture output '"s + PathToUTF8(target) + "': "s + ec.message();
      return false;
#endif
   }

   void EmitProgress(const string &phase, int frame, int total)
   {
      const float progress = total <= 0 ? 0.f : std::clamp(static_cast<float>(frame) / static_cast<float>(total), 0.f, 1.f);
      {
         std::lock_guard stateLock(m_progressStateMutex);
         m_progressPhase = phase;
         m_progressValue = progress;
      }
      if (m_player->m_captureProgressScreen != nullptr)
         m_player->m_captureProgressScreen->SetProgress(phase, progress);
      if (!m_spec.progressEvents)
         return;
      std::cout << "VPXCAPTURE {\"event\":\"progress\",\"phase\":\"" << phase << "\",\"frame\":" << frame << ",\"total\":" << total << '}' << std::endl;
   }

   // The legacy minimal progress window, drawn on the main thread from the latest emitted
   // progress state (the finalization encode reports its progress from its worker thread)
   void RenderLegacyProgress()
   {
      if (m_progressRenderer == nullptr)
         return;
      float progress;
      {
         std::lock_guard stateLock(m_progressStateMutex);
         progress = m_progressValue;
      }
      SDL_SetRenderDrawColor(m_progressRenderer, 24, 24, 30, 255);
      SDL_RenderClear(m_progressRenderer);
      SDL_FRect bar { 20.f, 34.f, 480.f * progress, 20.f };
      SDL_FRect frameRect { 20.f, 34.f, 480.f, 20.f };
      SDL_SetRenderDrawColor(m_progressRenderer, 70, 70, 82, 255);
      SDL_RenderFillRect(m_progressRenderer, &frameRect);
      SDL_SetRenderDrawColor(m_progressRenderer, 80, 170, 255, 255);
      SDL_RenderFillRect(m_progressRenderer, &bar);
      SDL_RenderPresent(m_progressRenderer);
   }

   void OnCapture(bool success)
   {
#ifdef ENABLE_BGFX
      // OpenGL & DirectX are single threaded and this lock would fail
      std::lock_guard lock(m_captureMutex);
#endif

      if (!success)
      {
         PLOGE << "Screenshot capture failed. Capture cancelled.";
         m_player->m_captureFailed = true;
         m_player->SetCloseState(Player::CloseState::CS_STOP_PLAY);
         return;
      }

      // Request next capture (from main thread)
      m_captureRequested = false;

      // Store and log light state
      std::stringstream ss;
      for (const auto &edit : m_player->m_ptable->GetParts())
      {
         if (edit->GetItemType() == eItemLight)
         {
            Light *const light = static_cast<Light *>(edit);
            const float state
               = (light->m_d.m_intensity * light->m_d.m_intensity_scale) == 0.f ? 0.f : saturate(light->m_currentIntensity / (light->m_d.m_intensity * light->m_d.m_intensity_scale));
            m_lightStates[m_captureFrameNumber - 1].push_back(state);
            if (static_cast<int>(state * 9.f) == 0)
               ss << ' ';
            else
               ss << static_cast<int>(state * 9.f);
         }
      }

      // Evaluate best loop against previous frames
      const bool detectLoop = m_spec.mode == CaptureSpec::Mode::Video && m_spec.video.trimToLoop && m_nLights > 0;
      if (int minLoopLength = max(5, m_player->m_nFrameToCapture / 4); detectLoop && m_captureFrameNumber > minLoopLength)
      {
         float lowestDistance = FLT_MAX;
         int bestStart = -1;
         for (int j = 0; j < m_captureFrameNumber - minLoopLength; j++)
         {
            // distance favor longer loops with lowest difference between light states
            float distance = 1.f;
            for (int k = 0; k < m_nLights; k++)
               distance += sqrf(m_lightStates[m_captureFrameNumber - 1][k] - m_lightStates[j][k]);
            distance = distance * 100.f / static_cast<float>(m_nLights); // Normalize against a 'standard' number of lights
            distance = distance / static_cast<float>(m_captureFrameNumber - j); // Take loop length in account
            if (distance < lowestDistance)
            {
               lowestDistance = distance;
               bestStart = j;
            }
         }
         ss << " Best loop: #" << std::setw(2) << (bestStart + 1) << ", length: " << std::setw(2) << (m_captureFrameNumber - bestStart) << " (error: " << lowestDistance << ')';
         if (lowestDistance < m_bestLoopDistance)
         {
            m_bestLoopDistance = lowestDistance;
            m_bestLoopStart = bestStart;
            m_bestLoopEnd = m_captureFrameNumber - 1;
         }
      }

      // Step simulation & request next frame
      PLOGI << "Captured frame #" << std::setw(2) << m_captureFrameNumber << ", State of " << m_nLights << " lights : " << ss.str();
      EmitProgress("capture", m_captureFrameNumber, m_player->m_nFrameToCapture);
      m_captureFrameNumber++;
      m_captureTime += 1000000 / max(1, m_player->m_frameCaptureFPS);
      if (m_captureFrameNumber <= m_player->m_nFrameToCapture)
         return;

      // Capture is finished: finalize from the next game logic update (see Update)
      m_captureComplete = true;
   }

   void FinishCapture()
   {
      if (m_spec.mode == CaptureSpec::Mode::Still)
      {
         for (const CaptureOutput &output : m_outputs)
         {
            Player::CaptureResult result;
            result.display = output.display.id;
            result.outputFile = output.finalFile;
            result.width = output.GetWidth();
            result.height = output.GetHeight();
            string installError;
            if (!InstallCaptureFile(output.captureFile, output.finalFile, installError))
            {
               result.error = installError;
               m_finalizeFailed = true;
               PLOGE << installError;
               std::error_code ec;
               std::filesystem::remove(output.captureFile, ec);
            }
            m_finalizeResults.push_back(result);
         }
         return;
      }

      bool useDetectedLoop = m_spec.video.trimToLoop && m_bestLoopStart >= 0 && m_bestLoopEnd > m_bestLoopStart;
      int minLightFrameIndex = -1;
      if (useDetectedLoop)
      {
         // Evaluate the less lit frame to use it as the first of our loop since playback loop stutters are a bit less obvious on dark frames
         float minLightFrame = FLT_MAX;
         for (int i = m_bestLoopStart; i < m_bestLoopEnd; i++)
         {
            float totalLight = 0.f;
            for (int k = 0; k < m_nLights; k++)
               totalLight += m_lightStates[i][k];
            if (totalLight < minLightFrame)
            {
               minLightFrame = totalLight;
               minLightFrameIndex = i - m_bestLoopStart;
            }
         }
         useDetectedLoop = minLightFrameIndex >= 0;
      }
      if (m_spec.video.trimToLoop && !useDetectedLoop)
         PLOGW << "No valid attract loop could be detected from light states. Keeping the full capture sequence.";

      // The encode progress accumulates over all the captured outputs (same frame count each,
      // the loop trimming being output independent), so the bar does not restart per output
      int encodeOutputCount = 0;
      for (const CaptureOutput &output : m_outputs)
         if (m_spec.video.output == CaptureSpec::VideoOutput::F4v)
            encodeOutputCount++;
      const int framesPerOutput = useDetectedLoop ? m_bestLoopEnd - m_bestLoopStart : m_player->m_nFrameToCapture;
      const int encodeTotalFrames = framesPerOutput * encodeOutputCount;
      int encodeOutputIndex = 0;

      for (const CaptureOutput &output : m_outputs)
      {
         Player::CaptureResult result;
         result.display = output.display.id;
         result.outputFile = output.finalFile;
         result.width = output.GetWidth();
         result.height = output.GetHeight();
         result.frameRate = m_spec.video.fps;
         result.framesEncoded = m_spec.video.output == CaptureSpec::VideoOutput::F4v;
         bool framesReady = true;
         const auto renameFile = [this, &framesReady](const std::filesystem::path &from, const std::filesystem::path &to)
         {
            string renameError;
            if (!InstallCaptureFile(from, to, renameError))
            {
               PLOGE << renameError;
               m_finalizeFailed = true;
               framesReady = false;
               return false;
            }
            return true;
         };

         int finalFrameCount = m_player->m_nFrameToCapture;
         if (!useDetectedLoop)
         {
            for (int i = 1; i <= m_player->m_nFrameToCapture; i++)
               renameFile(GetFilename(output, i, true), GetFilename(output, i, false));
         }
         else
         {
            finalFrameCount = m_bestLoopEnd - m_bestLoopStart;
            PLOGI << "Truncating captured sequence to the best loop found from #" << (m_bestLoopStart + 1) << " to #" << m_bestLoopEnd; // Exclude last frame to actually get a loop
            for (int i = 0; i < m_bestLoopStart; i++)
               std::filesystem::remove(GetFilename(output, i + 1, true));
            for (int i = m_bestLoopStart; i < m_bestLoopEnd; i++)
               renameFile(GetFilename(output, i + 1, true), GetFilename(output, i - m_bestLoopStart + 1, true));
            for (int i = m_bestLoopEnd; i <= m_player->m_nFrameToCapture; i++)
               std::filesystem::remove(GetFilename(output, i + 1, true));
            for (int i = 0; i < finalFrameCount; i++)
               if (i < minLightFrameIndex)
                  renameFile(GetFilename(output, i + 1, true), GetFilename(output, i - minLightFrameIndex + 1 + finalFrameCount, false));
               else
                  renameFile(GetFilename(output, i + 1, true), GetFilename(output, i - minLightFrameIndex + 1, false));
         }

         vector<std::filesystem::path> frames;
         if (framesReady)
            for (int i = 1; i <= finalFrameCount; i++)
               frames.push_back(GetFilename(output, i, false));

         if (framesReady && m_spec.video.output == CaptureSpec::VideoOutput::F4v)
         {
            const std::filesystem::path temporaryVideo = GetTemporaryCaptureFile(output.finalFile);
            string encodeError;
            const int outputFrameBase = encodeOutputIndex * framesPerOutput;
            const bool encoded = H264F4VEncoder::EncodeF4V(
               frames, result.width, result.height, m_spec.video.fps, m_spec.video.crf, m_spec.video.preset, temporaryVideo,
               [this, outputFrameBase, encodeTotalFrames](int frame, int total) { EmitProgress("encode", outputFrameBase + frame, encodeTotalFrames); }, encodeError);
            encodeOutputIndex++;
            if (encoded)
            {
               string installError;
               if (!InstallCaptureFile(temporaryVideo, output.finalFile, installError))
               {
                  result.error = installError;
                  PLOGE << installError;
                  std::error_code ec;
                  std::filesystem::remove(temporaryVideo, ec);
               }
            }
            else
            {
               result.error = encodeError;
               PLOGE << "Failed to encode capture video: " << encodeError;
               std::error_code ec;
               std::filesystem::remove(temporaryVideo, ec);
            }
            if (!result.error.empty())
            {
               m_finalizeFailed = true;
               framesReady = false;
            }
         }

         if (m_spec.video.output == CaptureSpec::VideoOutput::F4v)
            for (const std::filesystem::path &frame : frames)
            {
               std::error_code ec;
               std::filesystem::remove(frame, ec);
            }
         else
            result.frames = frames;

         if (!framesReady && result.error.empty())
            result.error = "Failed to finalize the captured frame sequence"s;
         m_finalizeResults.push_back(result);
      }
      if (!m_spec.workDir.empty())
      {
         std::error_code ec;
         std::filesystem::remove(m_spec.workDir, ec); // Remove the transient frame folder when it is empty
      }
   }

   std::filesystem::path GetFilename(const CaptureOutput &output, int index, bool isTmp) const
   {
      if (m_spec.mode == CaptureSpec::Mode::Still)
         return output.captureFile;

      // The critical path is disk access and memory management:
      // - png is well compressed but far too slow
      // - bmp is fast to save but huge on disk (multiple times faster than png, but huge)
      // - qoi is both faster to save and small enough on disk (twice faster than bmp)
      // So we use qoi as it offers a good balance and is lossless and supported by all major video tools (ffmpeg, vlc,...)
      std::filesystem::path filename = output.display.sequencePrefix.filename();
      filename += std::format("{:05}{}.qoi", index, isTmp ? "_tmp" : "");
      return output.display.sequencePrefix.parent_path() / filename;
   };

   Player *const m_player;
   const CaptureSpec m_spec;

   std::mutex m_captureMutex;
   vector<CaptureOutput> m_outputs;
   string m_initializationError;
   int m_captureFrameNumber = 1;
   bool m_captureRequested = false;
   bool m_captureComplete = false;
   // Finalization (file installation, video encoding) runs on a worker thread once the capture
   // completes, so the game loop keeps rendering the progress UI; its results are adopted back
   // on the main thread when it is done
   std::thread m_finalizeThread;
   std::atomic<bool> m_finalizeDone { false };
   bool m_finalizeStarted = false;
   vector<Player::CaptureResult> m_finalizeResults;
   bool m_finalizeFailed = false;

   std::mutex m_progressStateMutex;
   string m_progressPhase = "preparing"s;
   float m_progressValue = 0.f;

   uint64_t m_captureTime = SDL_GetTicksNS() / 1000;
   uint64_t m_captureStartupEndTime = SDL_GetTicksNS() / 1000;
   uint64_t m_captureStartupEndPhysicsTime = SDL_GetTicksNS() / 1000;
   bool m_startupInitialized = false;

   SDL_Window *m_progressWindow = nullptr;
   SDL_Renderer *m_progressRenderer = nullptr;

   int m_nLights;
   vector<vector<float>> m_lightStates;

   int m_bestLoopStart = -1;
   int m_bestLoopEnd = -1;
   double m_bestLoopDistance = FLT_MAX;
};

void Player::UpdateGameLogic()
{
   #ifdef MSVC_CONCURRENCY_VIEWER
   //series.write_flag(_T("Sync"));
   span *tagSpan = new span(series, 1, _T("Sync"));
   #endif

   ProcessOSMessages();

   // Apply pending table switches (requested through SetTable, or ending a stacked table session)
   if (m_closing == CS_PLAYING || m_closing == CS_USER_INPUT)
      ProcessTableTransitions();

   if (m_playMode == PlayMode::CaptureAttract && m_nFrameToCapture > 0 && m_captureSpec != nullptr)
   {
      m_pininput.ProcessInput();
      if (GetCloseState() == CS_PLAYING)
      {
         if (m_attractCapture == nullptr)
            m_attractCapture = std::make_shared<AttractCapture>(this);
         m_attractCapture->Update();
      }
   }
   else if (!IsEditorMode())
   {
      m_pininput.ProcessInput(); // Trigger key events to sync with controller
      if (IsPlaying())
      {
         // Game time lagging more than maxCatchUp (main thread stall: static prerender at startup, shader compilation,...) skips the excess, as a pause.
         // Catching it up would make PinMAME (time fenced on game time by core.vbs) race forward, and the audio produced meanwhile would add the stall
         // to the audio latency for the rest of the session. Shorter lags (slow frames, long script calls) are fully simulated
         constexpr uint64_t maxCatchUp = 100000; // [us]
         const uint64_t now = SDL_GetTicksNS() / 1000;
         if (m_physics->IsStarted() && now > m_physics->GetCurrentTime() + maxCatchUp)
            m_physics->SkipTime(now - (m_physics->GetCurrentTime() + maxCatchUp));
         m_physics->UpdatePhysics(now); // Update physics (also triggering events, syncing with controller)
         m_pininput.UpdateRumble(); // Send the rumble triggered by the physics update
         // TODO These updates should also be done directly in the physics engine after collision events
         FireTimers(-2); // Trigger script sync event (to sync solenoids back)
      }
   }

   m_pluginManager.ProcessAsyncCallbacks();

   #ifdef MSVC_CONCURRENCY_VIEWER
   delete tagSpan;
   #endif
}

void Player::GameLoop()
{
   // Stereo must be run unthrottled to let VR set the frame pace according to the head set
   assert(!(m_renderer->m_stereo3D == STEREO_VR && (m_videoSyncMode != VideoSyncMode::VSM_NONE || m_maxFramerate < 1000.f)));

   // If we failed to initialize, returns immediately
   if (g_pplayer == nullptr)
      return;

   #ifdef ENABLE_BGFX
      m_frameMutexHeld = false;
      m_renderer->m_renderDevice->m_frameMutex.unlock();
      m_logicProfiler.SetThreadLock();

      #ifdef __LIBVPINBALL__
         VPinballLib::VPinballLib::Instance().SetGameLoop([this] { CallbackSteppedGameLoop(); });
      #else
         MultithreadedGameLoop();
      #endif
   #else
      delete m_renderProfiler;
      m_renderProfiler = &m_logicProfiler;
      if (m_videoSyncMode == VideoSyncMode::VSM_FRAME_PACING)
         FramePacingGameLoop();
      else
         GPUQueueStuffingGameLoop();
   #endif
}

#ifdef ENABLE_BGFX
bool Player::CallbackSteppedGameLoop()
{
   // Discard step if the player is not in one of the running states
   if (GetCloseState() != CS_PLAYING && GetCloseState() != CS_USER_INPUT && GetCloseState() != CS_CLOSE_CAPTURE_SCREENSHOT)
      return false;

   // The OpenXR runtime ended the session (headset removed, runtime exit): stop the play
   // session, which gets back to a suspended editor session if this was a play test
   if (m_vrDevice && !m_vrDevice->IsApplicationRunning())
      SetCloseState(CS_STOP_PLAY);

   // Continuously process input, synchronize with emulation and step physics to keep latency low
   UpdateGameLogic();

   // If rendering thread is ready, push a new frame as soon as possible
   if (m_renderer->m_renderDevice->m_frameRequested && !m_renderer->m_renderDevice->m_framePending && m_renderer->m_renderDevice->m_frameMutex.try_lock())
   {
      m_frameMutexHeld = true;
      FinishFrame();
      m_lastFrameSyncOnFPS
         = (m_videoSyncMode != VideoSyncMode::VSM_NONE) && ((m_renderProfiler->GetSlidingAvg(FrameProfiler::PROFILE_FRAME) - 100) * m_playfieldWnd->GetRefreshRate() < 1000000);
      PrepareFrame();
      SubmitFrame();
      m_frameMutexHeld = false;
      return true;
   }

   return false;
}

void Player::MultithreadedGameLoop()
{
   while (GetCloseState() == CS_PLAYING || GetCloseState() == CS_USER_INPUT || GetCloseState() == CS_CLOSE_CAPTURE_SCREENSHOT)
   {
      if (!CallbackSteppedGameLoop())
      {
         m_logicProfiler.EnterProfileSection(FrameProfiler::PROFILE_SLEEP);
#ifdef __EMSCRIPTEN__
         // Return to the browser event loop to process input events and proxied calls
         emscripten_sleep(0);
#else
         // Sadly waiting is very imprecise (at least on Windows) and we suffer a bit from it.
         // On Windows 10/11 experiments show a minimum delay around 300-500us (half a ms) leading to an overall latency around 2ms
         SDL_DelayNS(100000);
#endif
         // The other option would be to use spin wait to achieve sub ms overall latency but this is too CPU intensive:
         // YieldProcessor();
         m_logicProfiler.ExitProfileSection();
      }
   }

   // Flush any pending frame
   {
      while (m_renderer->m_renderDevice->m_framePending || !m_renderer->m_renderDevice->m_frameMutex.try_lock())
         SDL_DelayNS(100000);
      FinishFrame();
      m_renderer->m_renderDevice->m_frameMutex.unlock();
   }
}
#endif

void Player::GPUQueueStuffingGameLoop()
{
   // Legacy main loop performs the frame as a single block. This leads to having the input <-> physics stall between frames increasing
   // the latency and causing syncing problems with PinMAME (which runs in real-time and expects real-time inputs, especially for video modes
   // with repeated button presses like Black Rose's "Walk the Plank Video Mode" or Lethal Weapon 3's "Battle Video Mode")
   // This also leads to filling up the GPU render queue leading to a few frame latency, depending on driver setup
   while (GetCloseState() == CS_PLAYING || GetCloseState() == CS_USER_INPUT)
   {
      #ifdef MSVC_CONCURRENCY_VIEWER
      series.write_flag(_T("Frame"));
      #endif

      UpdateGameLogic();

      PrepareFrame();

      UpdateGameLogic();

      SubmitFrame();

      UpdateGameLogic();

      // Present & VSync
      #ifdef MSVC_CONCURRENCY_VIEWER
      span* tagSpan = new span(series, 1, _T("Flip"));
      #endif
      m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_FLIP);
      m_renderer->m_renderDevice->Flip();
      #if defined(ENABLE_DX9) // DirectX 9 does not support native adaptive sync, so we must emulate it at the application level
      if (m_videoSyncMode == VideoSyncMode::VSM_ADAPTIVE_VSYNC && m_fps > m_maxFramerate * ADAPT_VSYNC_FACTOR)
         m_renderer->m_renderDevice->WaitForVSync(false);
      #endif
      m_renderProfiler->ExitProfileSection();

      FinishFrame();

      // Adjust framerate if requested by user (i.e. not using a synchronization mode that will lead to blocking calls aligned to the display refresh rate)
      if (m_videoSyncMode == VideoSyncMode::VSM_NONE || m_maxFramerate < m_playfieldWnd->GetRefreshRate()) // The synchronization is not already performed by VSYNC
      {
         const int timeForFrame = static_cast<int>(SDL_GetTicksNS() / 1000 - m_startFrameTick);
         const int targetTime = static_cast<int>(1000000. / (double)m_maxFramerate);
         if (timeForFrame < targetTime)
         {
            m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_SLEEP);
            uSleep(targetTime - timeForFrame);
            m_renderProfiler->ExitProfileSection();
         }
      }

      #ifdef MSVC_CONCURRENCY_VIEWER
      delete tagSpan;
      #endif
   }
}

void Player::FramePacingGameLoop()
{
   // The main loop tries to perform a constant input/physics cycle at a 1ms pace while feeding the GPU command queue at a stable rate, without multithreading.
   // These 2 tasks are designed as follows:
   // - Input/Physics: acquire, then process input (executing script events that will trigger the PinMAME controller), then allow
   //   physics to catch up to the real machine time. The aim is to run at real time speed since the PinMAME controller does so and requires
   //   its input to be done the same way, and some flipper tricks depend a lot on precise timings.
   // - Rendering: it is performed in 3 steps:
   //   . Collect (C): update table (animation, per frame timers), build a render (R) command sequence (ideally without any GPU interaction, not yet implemented as such)
   //   . Submit  (S): Feed all commands to the GPU command queue
   //   . Finish  (F): Schedule frame presentation at the right time, perform per frame tasks
   //
   // The overall sequence looks like this (input/physics is not shown and is done as frequently as possible on the CPU, frames alternate upper/lower case):
   // Display ......v.......V.......v.......V......
   // CPU     CSS....Fcss....fCSS....Fcss....fCSS..
   // GPU     .RRRRRRR.rrrrrrr.RRRRRRR.rrrrrrr.RRRR
   // It shows that we aim at always having one frame prepared before the next VBlank. This implies a 1 frame latency but allows
   // to keep the GPU mostly always busy with lower stutter risk (missing a frame, not rendering a point in time at the right time).
   //
   // If the system is high end and the table not too demanding, it may look like this:
   // Display ......v.......V.......v.......V......
   // CPU     CS.....Fcs.....fCS.....Fcs.....fCS...
   // GPU     .RRR.....rrr.....RRR.....rrr.....RRR.
   // In these situations, to lower input-render latency, we could delay the frame start instead of starting directly after submitting 
   // the previous frame. This is not implemented for the time being.
   //
   // On the opposite, if the table is too demanding, the VBlank will be ignored and the rendering would try to catch up:
   // Display ......V...X...V....x..V.....X.V.....xV.......VX.....Vx......V.X....
   // CPU     CCSSS..Fccssss.fCCSSSSSFccssssssFCCSSSSSFccssssssFCCSSSSSFccssssssf
   // GPU     ..RRRRRRRRRrrrrrrrrrRRRRRRRRRrrrrrrrrRRRRRRRRRrrrrrrrrRRRRRRRRRrrrr
   // It shows that after the first few frames, the CPU will hit a blocking call when submitting to the GPU render queue (longer submit phase).
   // This would defeat the design since during the blocking call, the CPU is stalled and VPX's input/physics will lag behind PinMAME.
   // It also shows that since frames arrive late, they are pushed to the display out of sync. Whether they will wait for the next VBlank or 
   // not (causing tearing) depends on the user setup (DWM, fullscreen,...).
   //
   // What we do is adjust the target frame length based on averaged previous frame length (sliding average searching to get back to 
   // refresh rate). On the following diagram, it is shown as some 'W' for additional wait during which input/physics is still processed.
   // Display ......V...X...V.....x.V.......VX.....V..x....V....X.V.......Vx.....
   // CPU     CCSSS..WWFccsss..wwfCCSSS..WWFccsss..wwfCCSSS..WWFccsss..wwfCCSSSS.
   // GPU     ..RRRRRRRRR.rrrrrrrrr.RRRRRRRRR.rrrrrrrrr.RRRRRRRRR.rrrrrrrrr.RRRRR
   // This also allows, if selected (not shown), to only use multiples of the refresh rate to enforce that frames are in sync with VBlank.
   constexpr bool debugLog = false;

   while (GetCloseState() == CS_PLAYING || GetCloseState() == CS_USER_INPUT)
   {
      #ifdef MSVC_CONCURRENCY_VIEWER
      series.write_flag(_T("Frame"));
      #endif

      UpdateGameLogic();

      PLOGI_IF(debugLog) << "Frame Collect [Last frame length: " << ((double)m_renderProfiler->GetPrev(FrameProfiler::PROFILE_FRAME) / 1000.0) << "ms] at " << SDL_GetTicksNS() / 1000;
      PrepareFrame();

      UpdateGameLogic();

      PLOGI_IF(debugLog) << "Frame Submit at " << SDL_GetTicksNS() / 1000;
      SubmitFrame();
      m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_SLEEP);

      // Wait for at least one VBlank after last frame submission (adaptive sync)
      while (m_renderer->m_renderDevice->m_vsyncCount == 0)
      {
         m_curFrameSyncOnVBlank = true;
         YieldProcessor();
         UpdateGameLogic();
      }

      // If the user asked to sync on a lower frame rate than the refresh rate, then wait for it
      if (m_maxFramerate != m_playfieldWnd->GetRefreshRate())
      {
         const uint64_t now = SDL_GetTicksNS() / 1000;
         const unsigned int refreshLength = static_cast<unsigned int>(1000000. / (double)m_playfieldWnd->GetRefreshRate());
         const unsigned int minimumFrameLength = static_cast<unsigned int>(1000000. / (double)m_maxFramerate);
         const unsigned int maximumFrameLength = 5 * refreshLength;
         const unsigned int targetFrameLength = clamp(refreshLength - 2000, min(minimumFrameLength, maximumFrameLength), maximumFrameLength);
         while (now - m_renderer->m_renderDevice->m_lastPresentFrameTick < targetFrameLength)
         {
            m_curFrameSyncOnFPS = true;
            YieldProcessor();
            UpdateGameLogic();
         }
      }

      // Schedule frame presentation, ask for an asynchronous VBlank, start preparing next frame
      #ifdef MSVC_CONCURRENCY_VIEWER
      span* tagSpan = new span(series, 1, _T("Flip"));
      #endif
      m_lastFrameSyncOnVBlank = m_curFrameSyncOnVBlank;
      m_lastFrameSyncOnFPS = m_curFrameSyncOnFPS;
      PLOGI_IF(debugLog) << "Frame Scheduled at " << SDL_GetTicksNS() / 1000 << ", Waited for VBlank: " << m_curFrameSyncOnVBlank << ", Waited for FPS: " << m_curFrameSyncOnFPS;
      m_renderer->m_renderDevice->m_vsyncCount = 0;
      m_renderProfiler->ExitProfileSection(); // Out of Sleep section
      m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_FLIP);
      m_renderer->m_renderDevice->Flip();
      m_renderer->m_renderDevice->WaitForVSync(true);
      m_renderProfiler->ExitProfileSection();
      FinishFrame();
      m_curFrameSyncOnVBlank = m_curFrameSyncOnFPS = false;
      #ifdef MSVC_CONCURRENCY_VIEWER
      delete tagSpan;
      #endif
   }
}

extern void PrecompSplineTonemap(const float displayMaxLum, float out[6]);

void Player::PrepareFrame()
{
   // Rendering outputs to m_renderDevice->GetBackBufferTexture(). If MSAA is used, it is resolved as part of the rendering (i.e. this surface is NOT the MSAA render surface but its resolved copy)
   // Then it is tonemapped/bloom/dither/... to m_renderDevice->GetPostProcessRenderTarget1() if needed for postprocessing (sharpen, FXAA,...), or directly to the main output framebuffer otherwise
   // The optional postprocessing is done from m_renderDevice->GetPostProcessRenderTarget1() to the main output framebuffer
   #ifdef MSVC_CONCURRENCY_VIEWER
   span* tagSpan = new span(series, 1, _T("Prepare"));
   #endif

   m_logicProfiler.NewFrame(m_time_msec);
   m_logicProfiler.EnterProfileSection(FrameProfiler::PROFILE_PREPARE_FRAME);

   m_overall_frames++; // This causes the next VPinMAME <-> VPX sync to update light status which can be heavy since it needs to perform PWM integration of all lights
   m_startFrameTick = SDL_GetTicksNS() / 1000;

   m_pluginAPI.BroadcastVPXMsg(m_onPrepareFrameMsgId, nullptr);

   // Update visually animated parts (e.g. primitives, reels, gates, lights, bumper-skirts, hittargets, etc)
   if (IsPlaying())
   {
      const float diff_time_msec = (float)(m_time_msec - m_last_frame_time_msec);
      m_last_frame_time_msec = m_time_msec;
      if (diff_time_msec > 0.f)
         for (IEditable* editable : m_ptable->GetParts())
            if (auto ph = editable->GetIRenderable(); ph)
               ph->UpdateAnimation(diff_time_msec);
   }

   // New Frame event
   FireTimers(-1);

   // Check if we should turn animate the plunger light.
   ushock_output_set(HID_OUTPUT_PLUNGER, ((m_time_msec - m_physics->GetLastPlungerHit()) < 512) && ((m_time_msec & 512) > 0));

   #if defined(ENABLE_DX9)
   // Kill the profiler so that it does not affect performance
   if (m_infoMode != IF_PROFILING)
      m_renderer->m_gpu_profiler.Shutdown();
   if (GetProfilingMode() == PF_ENABLED)
      m_renderer->m_gpu_profiler.BeginFrame(m_renderer->m_renderDevice->GetCoreDevice());
   #endif
   
   #if defined(ENABLE_BGFX)
   // Since the script can be somewhat lengthy, we do an additional sync here
   UpdateGameLogic();
   #endif

   #ifdef MSVC_CONCURRENCY_VIEWER
   delete tagSpan;
   #endif

   #ifdef MSVC_CONCURRENCY_VIEWER
   tagSpan = new span(series, 1, _T("Build.RF"));
   #endif

   // Prepare main 3D scene frame, then apply screenspace transforms, including ancillary window rendering (MSAA, AO, AA, stereo, ball motion blur, tonemapping, dithering, bloom,...)
   m_renderer->Render3DScene();

   m_physics->ResetPerFrameStats();

   m_logicProfiler.ExitProfileSection();

   #ifdef MSVC_CONCURRENCY_VIEWER
   delete tagSpan;
   #endif
}

void Player::SubmitFrame()
{
   #ifdef ENABLE_BGFX
      // We must own m_renderer->m_renderDevice->m_frameMutex
      m_renderer->m_renderDevice->m_framePending = true;
      m_renderer->m_renderDevice->m_frameReadySem.release();
      m_renderer->m_renderDevice->m_frameMutex.unlock();
   #else
      #ifdef MSVC_CONCURRENCY_VIEWER
         span *tagSpan = new span(series, 1, _T("Submit"));
      #endif
      m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_SUBMIT);
      m_renderer->m_renderDevice->SubmitRenderFrame();
      m_renderProfiler->ExitProfileSection();
      #ifdef MSVC_CONCURRENCY_VIEWER
         delete tagSpan;
      #endif
   #endif
}

void Player::FinishFrame()
{
   m_physics->OnFinishFrame();

   if (GetProfilingMode() != PF_DISABLED)
      m_renderer->m_gpu_profiler.EndFrame();

   // Update FPS counter
   m_fps = (float) (1e6 / m_renderProfiler->GetSlidingAvg(FrameProfiler::PROFILE_FRAME));

   #ifndef ACCURATETIMERS
      FireTimers(0);
   #elif !defined(ENABLE_BGFX)
      // Not applied for BGFX as physics & input sync is managed more cleanly in the main (multithreaded) loop
      if (m_videoSyncMode != VideoSyncMode::VSM_FRAME_PACING)
         m_pininput.ProcessInput(); // trigger input events mainly for VPM<->VP roundtrip
   #endif

   // Pause after performing a simulation step
   if ((m_pauseTimeTarget > 0) && (m_pauseTimeTarget <= m_time_msec))
      SetPlayState(false);

   // Remove ball from table (but they may outlive as they may be in use for rendering) for balls that may have been destroyed from scripts
   for (Ball *const pBall : m_vballDelete)
   {
      pBall->TimerRelease(m_vht);
      if (m_scriptInterpreter)
         m_scriptInterpreter->RemoveItem(pBall);
      m_ptable->RemovePart(pBall);
   }
   m_vballDelete.clear();

   // Close requested with user input
   if (m_closing == CS_USER_INPUT)
   {
      if (m_disablePauseMenu)
         SetCloseState(CS_STOP_PLAY);
      else
      {
         m_closing = CS_PLAYING;
         m_liveUI->OpenInGameUI();
      }
   }

   // Brute force stop: blast into space
   if (m_closing == CS_FORCE_STOP)
      exit(-9999);

   // Open debugger window (LiveUI, cross-platform)
   if (m_showDebugger && !m_ptable->IsLocked() && !m_disablePauseMenu)
   {
      m_showDebugger = false;
      m_liveUI->m_debuggerUI.Open();
   }

   #if defined(_MSC_VER) && !defined(__STANDALONE__)
      // Legacy hacky Win32 focus management: keep VPX focused & overlayed by the ancillary COM created window
      // This is very hacky and does not seem to always work (we are requesting focus but also ask these window to stay on top of us as an overlay)
      // This also means that user interaction with these ancillary windows is disabled during the first seconds after starting a table which is nothing but intuitive
      // Finally, this means that we are doing the z ordering of these windows in between themselves (for example B2S DMD vs Freezy's DMD) which is not clean too...
      // Window priority order is defined by the order of names in the overlaylist array below
      // The clean way of handling this is by using windows managed by VPX through plugins & ancillary window rendering support (overlays are rendered inside the containing window)
      if (m_time_msec < 3000)
      {
         static const std::array<string, 15> overlaylist {
            // Backglass overlays
            "B2S Backglass Server"s, "B2S Backglass"s, "B2S Background"s, "Form1"s, // B2S, including legacy 'B2S Background' and 'Form1' windows
            "PUPSCREEN2"s, "PUPSCREEN0"s, // PinUp Player, including topper (after backglass, if overlayed over backglass)
            "pygame"s, // PROC controller
            // DMD & alpha segment overlays
            "formDMD"s, // Not sure which one is this ?
            "B2S DMD"s, // B2S (usually 16:9 DMD, eventually overlayed by Freezy's or VPinMAME DMD)
            "PUPSCREEN5"s, "PUPSCREEN1"s, // PinUp Player DMD display (16:9 FullDMD then 4:1 standard DMD)
            "VPinMAME"s, // VPinMAME
            "Virtual Alphanumeric Display"s, "Virtual DMD"s, // Freezy's ExtDMD (DMD but also windows for alpha segment displays)
         };
         for (const string &windowtext : overlaylist)
         {
            HWND hVPMWnd = FindWindow(nullptr, windowtext.c_str());
            if (hVPMWnd == nullptr)
               hVPMWnd = FindWindow(windowtext.c_str(), nullptr);
            if (hVPMWnd != nullptr && IsWindowVisible(hVPMWnd))
            {
               // Make sure the window is always on top of us, but does not take focus away from us (no activation flag, and not using BringWindowToTop which request focus)
               SetWindowPos(hVPMWnd, HWND_TOPMOST, 0, 0, 0, 0, (SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE));
               // Keep input focus on the VPX playfield window
               // TODO With the latest changes (early hiding of editor window, cleaner focus management), do we really need this anymore ? Not doing it would allow user interaction with ancillary windows
               if (GetForegroundWindow() == hVPMWnd)
               {
                  PLOGI << "Ancillary overlay window '" << windowtext << "' has taken input focus, keeping focus on playfield.";
                  m_playfieldWnd->RaiseAndFocus();
               }
            }
         }
      }
   #endif
}

void Player::OnAuxRendererChanged(const unsigned int msgId, void* userData, void* msgData)
{
   Player * const me = static_cast<Player *>(userData);
   const MsgPluginAPI *m_msgApi = &me->m_pluginManager.GetMsgAPI();
   for (int i = 0; i <= VPXWindowId::VPXWINDOW_Topper; i++)
   {
      const VPXWindowId window = (VPXWindowId) i;
      const string section = window == VPXWindowId::VPXWINDOW_Backglass ? "Backglass"s
                           : window == VPXWindowId::VPXWINDOW_ScoreView ? "ScoreView"s
                                                                        : "Topper"s;
      GetAncillaryRendererMsg getAuxRendererMsg { window, 0, 0, nullptr };
      m_msgApi->BroadcastMsg(me->m_pluginAPI.GetVPXEndPointId(), me->m_getAuxRendererId, &getAuxRendererMsg);
      me->m_ancillaryWndRenderers[window].resize(getAuxRendererMsg.count);
      getAuxRendererMsg = { window, getAuxRendererMsg.count, 0, me->m_ancillaryWndRenderers[window].data() };
      m_msgApi->BroadcastMsg(me->m_pluginAPI.GetVPXEndPointId(), me->m_getAuxRendererId, &getAuxRendererMsg);
      auto& priorities = me->m_ancillaryWndRendererPriorities[window];
      for (const auto& renderer : me->m_ancillaryWndRenderers[window])
      {
         Settings::GetRegistry().Register(std::make_unique<VPX::Properties::IntPropertyDef>(section, "Priority."s.append(renderer.id), renderer.name,
            "A value that will be used to select if the '"s + renderer.name + "' renderer should be used on the " + section + " display. Higher values are priorized other lower ones.",
            false, 0, 100, 0));
         // Seed the live priority from settings, keeping any live (unsaved) adjustment made through the in game UI
         priorities.try_emplace(renderer.id, g_settingsService.GetActiveSettings().GetInt(Settings::GetRegistry().GetPropertyId(section, "Priority."s.append(renderer.id)).value()));
      }
      std::ranges::stable_sort(me->m_ancillaryWndRenderers[window],
         [&](const AncillaryRendererDef &a, const AncillaryRendererDef &b)
         { return priorities[a.id] > priorities[b.id]; }); // Sort in descending order (first is the most wanted)
      std::erase_if(me->m_ancillaryWndRenderers[window],
         [&priorities](const AncillaryRendererDef &a) { return priorities[a.id] < 0; });
   }
}

int Player::GetAncillaryRendererPriority(VPXWindowId window, const string& id) const
{
   const auto& priorities = m_ancillaryWndRendererPriorities[window];
   const auto entry = priorities.find(id);
   return entry != priorities.end() ? entry->second : 0;
}

void Player::SetAncillaryRendererPriority(VPXWindowId window, const string& id, int priority)
{
   m_ancillaryWndRendererPriorities[window][id] = priority;
   // Re-collect and re-sort so the change is directly applied (also restores renderers
   // previously dropped for a negative priority)
   OnAuxRendererChanged(0, this, nullptr);
}

void Player::OnAudioSrcChanged(const unsigned int msgId, void *userData, void *msgData)
{
   Player *me = static_cast<Player *>(userData);
   me->m_pluginManager.AssertAPIThread();
   std::lock_guard lock(me->m_audioSourceMutex);

   ankerl::unordered_dense::set<uint64_t> seenIds;
   for (const auto &audioSrc : PinballPlugin::Controller::GetCtrlItems<AudioSrcId>(&me->m_pluginManager.GetMsgAPI(), me->m_pluginAPI.GetVPXEndPointId(), me->m_getAudioSrcMsgId))
   {
      if (audioSrc.target != CTLPI_AUDIO_TARGET_BACKGLASS)
         continue;
      seenIds.insert(audioSrc.id.id);
      if (!me->m_audioLanes.contains(audioSrc.id.id))
      {
         MsgEndpointInfo info { };
         me->m_pluginManager.GetMsgAPI().GetEndpointInfo(audioSrc.id.endpointId, &info);
         const string endpointId = info.id ? info.id : std::to_string(audioSrc.id.endpointId);
         const string endpointName = audioSrc.name ? audioSrc.name : info.name ? info.name : endpointId;
         const string propId = std::format("AudioSource.{}.Gain", endpointId);
         const auto propPropId = Settings::GetRegistry().Register(std::make_unique<VPX::Properties::FloatPropertyDef>(
            "Player"s, propId, std::format("{} Gain", endpointName), std::format("Volume gain applied to audio from '{}'.", endpointName), true, 0.f, 2.f, 0.f, 1.f));
         const float persistedVolume = g_settingsService.GetActiveSettings().GetFloat(propPropId);
         me->m_audioLanes[audioSrc.id.id] = { audioSrc, false, persistedVolume };
      }

   }
   for (auto it = me->m_audioLanes.begin(); it != me->m_audioLanes.end();)
   {
      if (!seenIds.contains(it->first))
      {
         for (const auto &[streamId, stream] : it->second.streams)
            me->m_audioPlayer->CloseAudioStream(stream, false);
         it->second.streams.clear();
         it = me->m_audioLanes.erase(it);
      }
      else
      {
         ++it;
      }
   }

   // Note that we do not handle the seldom situations where a source would be overriden twice (needs user interaction)
   for (auto &[_, source] : me->m_audioLanes)
      source.overriden = false;
   for (const auto &[_, source] : me->m_audioLanes)
      if (source.source.overrideId.id != 0)
         if (auto laneIt = me->m_audioLanes.find(source.source.overrideId.id); laneIt != me->m_audioLanes.end())
            laneIt->second.overriden = true;
}

void Player::OnGetAudioOutput(const unsigned int msgId, void *userData, void *msgData)
{
   // May be called from any thread (e.g. a controller starting its audio)
   const Player *const me = static_cast<Player *>(userData);
   GetAudioOutputMsg &msg = *static_cast<GetAudioOutputMsg *>(msgData);
   if (msg.target == CTLPI_AUDIO_TARGET_BACKGLASS) // All plugin audio streams are played on the backglass output (see OnAudioUpdated)
      msg.sampleRate = me->m_audioPlayer->GetStreamOutputSampleRate();
}

void Player::OnAudioUpdated(const unsigned int msgId, void *userData, void *msgData)
{
   Player *me = static_cast<Player *>(userData);
   AudioUpdateMsg &msg = *static_cast<AudioUpdateMsg *>(msgData);
   std::lock_guard lock(me->m_audioSourceMutex);

   auto laneIt = me->m_audioLanes.find(msg.sourceId.id);
   if (laneIt == me->m_audioLanes.end() || laneIt->second.overriden)
      return;
   AudioLane &lane = laneIt->second;

   auto entry = lane.streams.find(msg.streamId.id);
   if (entry != lane.streams.end() && me->m_audioPlayer->IsOpened(entry->second))
   {
      VPX::AudioPlayer::AudioStreamID const stream = entry->second;
      if (msg.buffer != nullptr && msg.bufferSize != 0)
      {
         me->m_audioPlayer->SetStreamVolume(stream, msg.volume * laneIt->second.mixerVolume);
         me->m_audioPlayer->EnqueueStream(stream, msg.buffer, msg.bufferSize);
      }
      else
      {
         me->m_audioPlayer->CloseAudioStream(stream, false);
         lane.streams.erase(entry);
      }
   }
   else if (msg.buffer != nullptr)
   {
      int nChannels;
      switch (msg.channelFormat)
      {
      case CTLPI_AUDIO_FORMAT_CHANNEL_MONO: nChannels = 1; break;
      case CTLPI_AUDIO_FORMAT_CHANNEL_STEREO: nChannels = 2; break;
      default: return;
      }
      bool isFloat;
      switch (msg.sampleFormat)
      {
      case CTLPI_AUDIO_FORMAT_SAMPLE_INT16: isFloat = false; break;
      case CTLPI_AUDIO_FORMAT_SAMPLE_FLOAT: isFloat = true; break;
      default: return;
      }
      const char* const srcName = laneIt->second.source.name ? laneIt->second.source.name : "Audio"; // The name is optional
      const auto stream = me->m_audioPlayer->OpenAudioStream(std::format("{}.{:04X}", srcName, msg.streamId.resId), static_cast<int>(msg.sampleRate), nChannels, isFloat);
      if (stream)
      {
         lane.streams[msg.streamId.id] = stream;
         me->m_audioPlayer->SetStreamVolume(stream, msg.volume * laneIt->second.mixerVolume);
         me->m_audioPlayer->EnqueueStream(stream, msg.buffer, msg.bufferSize);
      }
   }
}

vector<Player::AudioLaneInfo> Player::GetAudioLaneInfos() const
{
   std::lock_guard lock(m_audioSourceMutex);
   vector<AudioLaneInfo> lanes;
   lanes.reserve(m_audioLanes.size());
   for (const auto &[_, lane] : m_audioLanes)
   {
      AudioLaneInfo &info = lanes.emplace_back();
      info.name = lane.source.name ? lane.source.name : "Audio"; // The name is optional (see OnAudioUpdated)
      info.mixerVolume = lane.mixerVolume;
      info.overridden = lane.overriden;
      for (const auto &[streamId, stream] : lane.streams)
         info.streams.push_back({ stream->GetFrequency(), stream->GetChannels(), stream->IsFloat() });
   }
   std::ranges::sort(lanes, {}, &AudioLaneInfo::name);
   return lanes;
}

float Player::GetAudioLaneMixerVolume(uint64_t laneId) const
{
   std::lock_guard lock(m_audioSourceMutex);
   const auto it = m_audioLanes.find(laneId);
   return it != m_audioLanes.end() ? it->second.mixerVolume : 1.f;
}

void Player::SetAudioLaneMixerVolume(uint64_t laneId, float volume)
{
   std::lock_guard lock(m_audioSourceMutex);
   const auto it = m_audioLanes.find(laneId);
   if (it != m_audioLanes.end())
      it->second.mixerVolume = volume;
}

void Player::UpdateVolume() { m_audioPlayer->SetMainVolume(m_backglassVolume, m_playfieldVolume, m_hapticVolume); }

void Player::PauseMusic()
{
   if (m_pauseMusicRefCount == 0)
      m_audioPlayer->PauseMusic();
   m_pauseMusicRefCount++;
}

void Player::UnpauseMusic()
{
   m_pauseMusicRefCount--;
   if (m_pauseMusicRefCount == 0)
      m_audioPlayer->UnpauseMusic();
   else if (m_pauseMusicRefCount < 0)
      m_pauseMusicRefCount = 0;
}

#ifdef PLAYBACK
float Player::ParseLog(LARGE_INTEGER *pli1, LARGE_INTEGER *pli2)
{
   char szLine[MAXSTRING];
   float dtime = 0.45f;

   while (1)
   {
      int c=0;

      while ((szLine[c] = getc(m_fplaylog)) != '\n')
      {
         if (szLine[c] == EOF)
         {
            fclose(m_fplaylog);
            m_playback = false;
            m_fplaylog = nullptr;
            return dtime;
         }
         c++;
      }

      char szWord[64];
      char szSubWord[64];
      int index;
      sscanf_s(szLine, "%s",szWord, (unsigned)_countof(szWord));

      if (szWord == "Key"sv)
      {
         sscanf_s(szLine, "%s %s %d",szWord, (unsigned)_countof(szWord), szSubWord, (unsigned)_countof(szSubWord), &index);
         CComVariant rgvar[1] = { CComVariant(index) };
         DISPPARAMS dispparams = { rgvar, nullptr, 1, 0 };
         g_pplayer->m_ptable->FireDispID(szSubWord == "Down"sv ? DISPID_GameEvents_KeyDown : DISPID_GameEvents_KeyUp, &dispparams);
      }
      else if (szWord == "Physics"sv)
      {
         sscanf_s(szLine, "%s %s %f",szWord, (unsigned)_countof(szWord), szSubWord, (unsigned)_countof(szSubWord), &dtime);
      }
      else if (szWord == "Frame"sv)
      {
         int a,b,c,d;
         sscanf_s(szLine, "%s %s %f %u %u %u %u",szWord, (unsigned)_countof(szWord), szSubWord, (unsigned)_countof(szSubWord), &dtime, &a, &b, &c, &d);
         pli1->HighPart = a;
         pli1->LowPart = b;
         pli2->HighPart = c;
         pli2->LowPart = d;
      }
      else if (szWord == "Step"sv)
      {
         int a,b,c,d;
         sscanf_s(szLine, "%s %s %u %u %u %u",szWord, (unsigned)_countof(szWord), szSubWord, (unsigned)_countof(szSubWord), &a, &b, &c, &d);
         pli1->HighPart = a;
         pli1->LowPart = b;
         pli2->HighPart = c;
         pli2->LowPart = d;
      }
      else if (szWord == "End"sv)
      {
         return dtime;
      }
   }
}

#endif
