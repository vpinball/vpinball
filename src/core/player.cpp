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

#include "core/TournamentFile.h"
#include "audio/AudioPlayer.h"
#include "audio/AudioStreamPlayer.h"
#include "core/AttractCapture.h"
#include "core/editablereg.h"
#include "core/VPApp.h"
#include "core/VPXPluginAPIImpl.h"
#include "media/H264F4VEncoder.h"
#include "parts/ball.h"
#include "parts/flasher.h"
#include "parts/kicker.h"
#include "parts/light.h"
#include "parts/primitive.h"
#include "parts/Sound.h"
#include "physics/cabinet/NudgeHandler.h"
#include "physics/hittimer.h"
#include "physics/PhysicsEngine.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/MsgPlugin.h"
#include "core/HeadlessSimRuntime.h"
#include "plugins/VPXPlugin.h"
#include "renderer/Renderer.h"
#include "renderer/Shader.h"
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
#if defined(CRASH_HANDLER) || defined(VPX_STANDALONE_CRASH_HANDLER)
#include "utils/CrashHandler.h"
#endif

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
#ifdef VPX_EXTRA_STATIC_PLUGINS
#define VPX_EXTRA_STATIC_PLUGIN(id) \
   MSGPI_EXPORT void MSGPIAPI id##PluginLoad(const uint32_t sessionId, const MsgPluginAPI* api); \
   MSGPI_EXPORT void MSGPIAPI id##PluginUnload();
VPX_EXTRA_STATIC_PLUGINS
#undef VPX_EXTRA_STATIC_PLUGIN
#endif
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

namespace
{
constexpr uint64_t WINDOW_TITLE_UPDATE_INTERVAL_NS = 100'000'000;
bool persistedPlayerCursorVisible = false;

void UpdatePlayerWindowTitle(Player *player, const bool force = false)
{
   if ((player->m_playfieldWnd == nullptr) || (player->m_ptable == nullptr))
      return;

   static uint64_t nextUpdate = 0;
   const uint64_t now = SDL_GetTicksNS();
   if (!force && (now < nextUpdate))
      return;
   nextUpdate = now + WINDOW_TITLE_UPDATE_INTERVAL_NS;

   string title = "Visual Pinball Player"s;
   if (player->m_playMode != Player::PlayMode::Frontend)
   {
      title = player->m_ptable->GetFileDisplayName();
      if (player->m_ptable->GetDirtyState() > SaveDirtyState::Clean)
         title += '*';
      title += " - Visual Pinball";
   }
   player->m_playfieldWnd->SetTitle(title);
}
}

Player::Player(PinTable *const table, const PlayMode playMode, LoadProgress &loadProgress, const VROverride vrOverride, const CaptureRuntimeOptions *captureOptions, HeadlessSimRuntime *headlessRuntime)
   : m_ptable(table)
   , m_playMode(playMode)
   , m_pluginAPI(m_pluginManager)
   , m_loadProgress(&loadProgress)
   , m_osThreadId(std::this_thread::get_id())
   , m_backglassOutput(VPXWindowId::VPXWINDOW_Backglass)
   , m_scoreViewOutput(VPXWindowId::VPXWINDOW_ScoreView)
   , m_topperOutput(VPXWindowId::VPXWINDOW_Topper)
   , m_pininput(this, g_settingsService.GetAppSettings(), playMode == PlayMode::HeadlessSim)
   , m_resURIResolver(m_pluginManager.GetMsgAPI(), m_pluginAPI.GetVPXEndPointId(), true, true, true)
{
   m_headlessRuntime = headlessRuntime;
   if (captureOptions != nullptr)
      m_captureOptions = *captureOptions;
   m_creationConfig = CreationConfig::FromSettings(table->GetSettings());

   // For the time being, lots of access are made through the global singleton, so ensure we are unique, and define it as soon as needed
   assert(g_pplayer == nullptr);
   g_pplayer = this;
   g_settingsService.SetTableOverride(&m_ptable->GetSettings());
   const bool headless = m_playMode == PlayMode::HeadlessSim;
   if (m_playMode == PlayMode::CaptureAttract || headless)
      m_ptable->GetSettings().SetSaveEnabled(false);
   m_ptable->AddRef();

   constexpr float progressStartupLength = 5.f;

   // Initialize the SDL video subsystem before anything that needs a display. This is done here
   // (rather than at application startup) so headless commands, which never create a Player, run
   // without a working video driver. It must happen before the window creation below, hence at
   // the very start of the Player. Released in the destructor.
   // Initialize the SDL video subsystem before anything that needs a display. HeadlessSim skips SDL video,
   // windows, renderer and UI entirely, so it can run without a display/video driver.
   if (!headless)
   {
      SDL_SetHint(SDL_HINT_WINDOW_ALLOW_TOPMOST, "0");
      SDL_SetHint(SDL_HINT_TRACKPAD_IS_TOUCH_ONLY, "1");
      // Window message key events carry the message time (~15.6 ms system tick steps): raw input reads them on a dedicated thread
      // with precise timestamps. But this comes with a few issues that make it unsuitable for VPX:
      // - it breaks the SDL handling of missing Shift key release events, leading to sticky flippers when both Shift are pressed at the same time (see SDL_windowsevent.c, the fix regarding shift KEYUP based on GetKeyState which is not in sync with raw input state)
      // - it interfers with keyboard hooks
      // SDL_SetHint(SDL_HINT_WINDOWS_RAW_KEYBOARD, "1"); // Set by VPX_WINDOWS_GAMEINPUT (main.cpp): GameInput reads the keyboard in this mode
      if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
      {
         PLOGE << "SDL_InitSubSystem(SDL_INIT_VIDEO) failed: " << SDL_GetError();
         exit(1);
      }
      if (const char* const drv = SDL_GetCurrentVideoDriver()) {
         PLOGI << "SDL video driver: " << drv;
      }
      SDL_DisableScreenSaver(); // The frontend allows it again once idle (set explicitly as SDL may keep the state of a previous session)

      // The edit modes are mouse driven: the cursor is always shown there
      const bool editMode = m_playMode == PlayMode::EditPOV || m_playMode == PlayMode::LiveEdit || m_playMode == PlayMode::FullEdit;
      if (persistedPlayerCursorVisible || editMode)
         SDL_ShowCursor();
      else
         SDL_HideCursor();
   }
   // Load player plugins (disabled in HeadlessSim: scripts must not depend on player/controller plugins)
   if (!headless)
   {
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
#ifdef VPX_EXTRA_STATIC_PLUGINS
#define VPX_EXTRA_STATIC_PLUGIN(id) , { #id, &id##PluginLoad, &id##PluginUnload }
      VPX_EXTRA_STATIC_PLUGINS
#undef VPX_EXTRA_STATIC_PLUGIN
#endif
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
      const bool pluginEnabled = m_ptable->GetSettings().GetBool(enableId);
      m_creationConfig.pluginEnables.emplace_back(enableId, pluginEnabled);
      if (pluginEnabled)
      {
         plugin->Load(&m_pluginManager.GetMsgAPI());
      }
      else
      {
         PLOGI << "Plugin " << plugin->m_id << " was found but is disabled (" << plugin->m_library << ')';
      }
   }

   // Plugins can replace the process-wide exception filter while initializing (libserum does).
   // Restore VPX's handler after loading them, so their filters do not suppress crash reporting.
#if defined(CRASH_HANDLER) || defined(VPX_STANDALONE_CRASH_HANDLER)
   rde::CrashHandler::Init();
#endif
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

   if (!headless)
   {
   m_audioPlayer = std::make_unique<VPX::AudioPlayer>(m_ptable->GetSettings().GetPlayer_SoundDeviceBG(), m_ptable->GetSettings().GetPlayer_SoundDevice(),
      static_cast<VPX::SoundConfigTypes>(m_ptable->GetSettings().GetPlayer_Sound3D()), static_cast<VPX::BackglassConfigTypes>(m_ptable->GetSettings().GetPlayer_Sound3DBackglass()),
      m_ptable->GetSettings().GetPlayer_SoundDeviceHaptic(), static_cast<VPX::SoundConfigTypes>(m_ptable->GetSettings().GetPlayer_Sound3DHaptic()));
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

   PLOGI << "Setting up main window"; // For profiling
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
         m_playfieldWnd = VPX::Window::GetOrCreate("Visual Pinball Player"s, settings, VPXWindowId::VPXWINDOW_Playfield, false, 0, 0, false, true);
         if (m_captureOptions.hideWindows)
            m_playfieldWnd->Show(false);
         ApplyFramePacingSettings();
      }
   }
   UpdatePlayerWindowTitle(this, true);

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
      m_deviceSyncMode = m_videoSyncMode; // As adjusted by the render device (see ApplyFramePacingSettings)
      if (m_playMode == PlayMode::CaptureAttract)
         m_renderer->EnableCapturePlayfieldOutput(m_captureOptions.playfieldWidth, m_captureOptions.playfieldHeight, m_captureOptions.uiRotationQuarterTurns);
   }
   catch (HRESULT hr)
   {
      ShowFatalError(std::format("Renderer initialization error code: {:#010X}", static_cast<unsigned int>(hr)));
      throw hr;
   }
#ifdef ENABLE_BGFX
   m_frameMutexHeld = true; // The render device constructor locked the frame mutex for the game thread
#endif

   SetupAncillaryOutputs(true);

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
   if (m_playMode == PlayMode::CaptureAttract)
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
   m_audioLaneMixer = std::make_unique<AudioLaneMixer>(m_pluginManager, m_pluginAPI, *m_audioPlayer);

   m_getAuxRendererId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER);
   m_onAuxRendererChgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_AUX_RENDERER_CHG);
   msgApi->SubscribeMsg(m_pluginAPI.GetVPXEndPointId(), m_onAuxRendererChgId, OnAuxRendererChanged, this);
   OnAuxRendererChanged(m_onAuxRendererChgId, this, nullptr);
   }
   else
   {
      const MsgPluginAPI *msgApi = &m_pluginManager.GetMsgAPI();
      m_onPrepareFrameMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
      m_getAuxRendererId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER);
      m_onAuxRendererChgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_AUX_RENDERER_CHG);
   }
   // Initialize the table session: physics, script, per part rendering and timers
   m_gameSession.InitTableSession(*this, true, !headless);
   if (!headless)
      m_loadingUI.EndStartupLoadingScreen(*this);

#ifndef __EMSCRIPTEN__
   // First-run machine setup: after the loading screen, before any session-specific UI
   if (!headless && (playMode == PlayMode::Play || playMode == PlayMode::Frontend) && VPX::InGameUI::StartupWizardModel::ShouldAutoOpen(g_settingsService.GetAppSettings())
      && m_liveUI->m_inGameUI.UsesDesktopRenderer() && !IsVR())
      m_liveUI->OpenInGameUI("settings/startup_wizard"s);
#endif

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

   if (!headless)
   {
      if (m_playMode == PlayMode::Frontend)
         m_liveUI->m_frontendUI.OnFrontendSessionEntered();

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
         if (m_playMode == PlayMode::Play)
            m_playfieldWnd->RaiseAndFocus();
      }
   }

   if (headless)
      m_physics->StartPhysicsAt(0);
   else
      m_physics->StartPhysics();

   PLOGI << "Startup done"; // For profiling

#ifdef _MSC_VER
   if (!headless)
   {
      if (m_playMode == PlayMode::Play)
         LockForegroundWindow(true);
      // Broadcast a message to notify front-ends that it is time to reveal the playfield.
      ::PostMessage(HWND_BROADCAST, RegisterWindowMessage(_T("VPTableStart")), NULL, NULL);
   }

   // Popup notification on startup
   if (!headless && m_renderer->m_stereo3D != STEREO_OFF && m_renderer->m_stereo3D != STEREO_VR && !m_renderer->m_stereo3Denabled)
      m_liveUI->PushNotification("3D Stereo is enabled but currently toggled off"s, 4000);
   // Touch screens detected later get the hint on first use (see InputManager::OnTouchScreenUsed)
   if (!headless && m_pininput.HasTouchInput())
      ShowTouchControlsHint();

   SetPlayState(true);
}

void Player::ApplyFramePacingSettings()
{
   if (m_playfieldWnd == nullptr)
      return;
   const float pfRefreshRate = m_playfieldWnd->GetRefreshRate();
   m_maxFramerate = m_ptable->GetSettings().GetPlayer_MaxFramerate();
   if (m_maxFramerate > 0.f && m_maxFramerate < 24.f) // at least 24 fps
      m_maxFramerate = 24.f;
   if (m_maxFramerate < 0.f) // Negative is display refresh rate
      m_maxFramerate = pfRefreshRate;
   if (m_maxFramerate == 0.f) // 0 is unbound refresh rate
      m_maxFramerate = 10000.f;
   m_videoSyncMode = static_cast<VideoSyncMode>(m_ptable->GetSettings().GetPlayer_SyncMode());
   if (m_renderer)
   {
      // In-place table switch: limited to what the render device supports (see its constructor). BGFX selects the synchronization on
      // each frame but has no adaptive VSync. OpenGL and DX9 set it at device creation, so the session keeps its first table's mode
#if defined(ENABLE_BGFX)
      if (m_videoSyncMode == VideoSyncMode::VSM_ADAPTIVE_VSYNC)
         m_videoSyncMode = VideoSyncMode::VSM_VSYNC;
#else
      m_videoSyncMode = m_deviceSyncMode;
#endif
   }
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
                              "To show the areas permanently, open the Menu (top right area) and enable 'Touch Overlay' in 'Input Settings' > 'Touch'.\n"
                              "The touch layout can be changed there too."s,
      touchHintMs);
}

void Player::LockRenderThread()
{
   if (m_renderer == nullptr)
      return;
// Wait for any pending render frame to be finished, then acquire the frame mutex on the game thread.
   while (m_renderer->m_renderDevice->m_framePending || !m_renderer->m_renderDevice->m_frameMutex.try_lock())
   {
      ProcessOSMessages();
#ifdef __EMSCRIPTEN__
      emscripten_sleep(0);
#else
      Sleep(0);
#endif
   }
   m_frameMutexHeld = true;
#endif
}

void Player::UnlockRenderThread()
{
   if (m_renderer == nullptr)
      return;
#ifdef ENABLE_BGFX
   m_frameMutexHeld = false;
   m_renderer->m_renderDevice->m_frameMutex.unlock();
#endif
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
   if (m_renderer == nullptr || !m_ptable->IsOnDisk())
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
      vector<std::pair<string, TexturePreloader::UsedTexture>> entries(m_usedTextures.begin(), m_usedTextures.end());
      std::ranges::sort(entries, {}, &std::pair<string, TexturePreloader::UsedTexture>::first); // Stable file content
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


Player::CreationConfig Player::CreationConfig::FromSettings(const Settings &settings)
{
   CreationConfig config;
   config.stereo3D = static_cast<int>(settings.GetPlayer_Stereo3D());
   config.msaaSamples = static_cast<int>(settings.GetPlayer_MSAASamples());
   config.compressTextures = settings.GetPlayer_CompressTextures();
   config.useNVidiaAPI = settings.GetPlayer_UseNVidiaAPI();
   config.aaFactor = Settings::GetPlayer_AAFactor_Property()->GetValid(settings.GetPlayer_AAFactor());
   config.soundDeviceBG = settings.GetPlayer_SoundDeviceBG();
   config.soundDevice = settings.GetPlayer_SoundDevice();
   config.soundDeviceHaptic = settings.GetPlayer_SoundDeviceHaptic();
   config.sound3D = static_cast<int>(settings.GetPlayer_Sound3D());
   config.sound3DBackglass = static_cast<int>(settings.GetPlayer_Sound3DBackglass());
   config.sound3DHaptic = static_cast<int>(settings.GetPlayer_Sound3DHaptic());
   config.hdrOutputColorSpace = settings.GetPlayer_HDROutputColorSpace();
   config.colorManagedSDR = settings.GetPlayer_ColorManagedSDR();
   config.hdrAncillaryWindows = settings.GetPlayer_HDRAncillaryWindows();
   return config; // pluginEnables: filled by the plugin loading (see the constructor)
}

// Evaluates whether a session on the given table can be performed in-place, keeping the player and its render device
// alive. This requires the new table to lead to the configuration the player was created with (VR, m_creationConfig).
// When in doubt, the answer is no and the host recreates the player (the historical behavior).
bool Player::CanSwitchTableInPlace(PinTable *const table, const PlayMode playMode, const VROverride vr) const
{
   // Suspended sessions of the current table can not be restored once switched away to an unrelated table (their
   // restore is not validated against the render device configuration): keep the recreation path, which carries
   // them over to the new player
   if (!m_tableStack.empty())
   {
      PLOGI << "In-place table switch refused: suspended sessions are stacked";
      return false;
   }

   // VR state can not change in-place (the VR device and its render configuration are bound at creation). The headset
   // availability is assumed stable over the player lifetime: a VR-capable recreation is only compatible with an
   // already-VR session, since a non-VR session may have lacked the headset at startup.
   int vrDetectionMode;
   switch (vr)
   {
   case VROverride::ForceOn: vrDetectionMode = 0; break;
   case VROverride::ForceOff: vrDetectionMode = 2; break;
   default: vrDetectionMode = (playMode == PlayMode::LiveEdit || playMode == PlayMode::FullEdit) ? 2 : table->GetSettings().GetPlayerVR_AskToTurnOn(); break;
   }
   if (IsVR() != (vrDetectionMode != 2))
   {
      PLOGI << "In-place table switch refused: VR state mismatch (session " << IsVR() << ", detection mode " << vrDetectionMode << ")";
      return false;
   }

   const CreationConfig &current = m_creationConfig;
   const Settings &newSettings = table->GetSettings();
   const CreationConfig next = CreationConfig::FromSettings(newSettings);
   if (!IsVR() && next.stereo3D != current.stereo3D) // The stereo setting does not apply to VR sessions
   {
      PLOGI << "In-place table switch refused: stereo mode mismatch (" << next.stereo3D << " vs " << current.stereo3D << ')';
      return false;
   }
   if (next.msaaSamples != current.msaaSamples || next.compressTextures != current.compressTextures || next.useNVidiaAPI != current.useNVidiaAPI || next.aaFactor != current.aaFactor)
   {
      PLOGI << "In-place table switch refused: device settings mismatch (MSAA " << next.msaaSamples << '/' << current.msaaSamples << ", compression " << next.compressTextures << '/'
            << current.compressTextures << ", NVidia API " << next.useNVidiaAPI << '/' << current.useNVidiaAPI << ", AA factor " << next.aaFactor << '/' << current.aaFactor << ')';
      return false;
   }
   if (next.soundDeviceBG != current.soundDeviceBG || next.soundDevice != current.soundDevice || next.soundDeviceHaptic != current.soundDeviceHaptic || next.sound3D != current.sound3D
      || next.sound3DBackglass != current.sound3DBackglass || next.sound3DHaptic != current.sound3DHaptic)
   {
      PLOGI << "In-place table switch refused: audio device settings mismatch";
      return false;
   }
   for (const auto &[enableId, enabled] : current.pluginEnables)
      if (newSettings.GetBool(enableId) != enabled)
      {
         PLOGI << "In-place table switch refused: plugin enable mismatch";
         return false;
      }
#if defined(ENABLE_BGFX)
   // Color output settings, which define the swapchains (see RenderDevice::m_hdrOutputMode)
   if (next.hdrOutputColorSpace != current.hdrOutputColorSpace || next.colorManagedSDR != current.colorManagedSDR || next.hdrAncillaryWindows != current.hdrAncillaryWindows)
   {
      PLOGI << "In-place table switch refused: color output settings mismatch (HDR output format " << next.hdrOutputColorSpace << '/' << current.hdrOutputColorSpace
            << ", color managed SDR " << next.colorManagedSDR << '/' << current.colorManagedSDR << ", HDR ancillary windows " << next.hdrAncillaryWindows << '/'
            << current.hdrAncillaryWindows << ')';
      return false;
   }
#endif
   PLOGI << "Table switch converted to in-place transition";
   return true;
}

// Records a session restart request as an in-place table transition when the render device configuration allows it,
// avoiding the end of the session and the recreation of the player. Returns true when the request was converted.
bool Player::TryRecordInPlaceRestart(PinTable *const table, const PlayMode playMode, const VROverride vr)
{
   if (!CanSwitchTableInPlace(table, playMode, vr))
      return false;
   if (m_pendingTable != nullptr) // A pending in-place transition is superseded by the restart
   {
      m_pendingTable->Release();
      m_pendingTable = nullptr;
      m_pendingTablePlayModeOverride = false;
      m_pendingTableStack = false;
   }
   m_pendingTablePop = false; // A pending stacked session pop is superseded as well
   m_pendingTable = table; // The adopted reference is transferred to the pending transition
   m_pendingTableStack = false;
   m_pendingTablePlayModeOverride = true;
   m_pendingTablePlayMode = playMode;
   return true;
}

void Player::SetTable(PinTable *const table, const TableTransition transition, const std::optional<PlayMode> &playModeOverride)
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
         m_pendingTablePlayModeOverride = false;
         m_pendingTableStack = false;
      }
      m_pendingTablePop = false; // A pending stacked session pop is superseded as well (the stack is released with the player)
      const PlayMode targetPlayMode = playModeOverride.value_or(m_playMode);
      if (TryRecordInPlaceRestart(table, targetPlayMode, VROverride::Auto))
         return;
      m_pendingSwitch.table = table;
      m_pendingSwitch.playMode = targetPlayMode;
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
   m_pendingTablePlayModeOverride = playModeOverride.has_value();
   if (playModeOverride.has_value())
      m_pendingTablePlayMode = *playModeOverride;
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
      m_pendingTablePlayModeOverride = false;
      m_pendingTableStack = false;
   }
   m_pendingTablePop = false; // A pending stacked session pop is superseded as well (the stack is carried over below)
   if (!suspend && captureSpec == nullptr && TryRecordInPlaceRestart(table, playMode, vr))
      return;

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
   // Ending a play session of a frontend session chain returns to the frontend: switch back to its table in-place
   // when the render device configuration allows it, keeping the visual chain alive; otherwise the session ends
   // and the host recreates a frontend session (the historical behavior)
   else if (state == CS_STOP_PLAY && m_frontendReturnTable != nullptr)
   {
      PinTable *const frontendTable = m_frontendReturnTable;
      frontendTable->AddRef(); // Reference adopted by the restart request when converted
      if (!TryRecordInPlaceRestart(frontendTable, PlayMode::Frontend, IsVR() ? VROverride::ForceOn : VROverride::ForceOff))
      {
         frontendTable->Release();
         m_closing = state;
      }
   }
   else
      m_closing = state;
}

void Player::ProcessTableTransitions()
{
   // Transitions cannot be applied while the game thread owns the render frame mutex (e.g. when UpdateGameLogic
   // is called from inside a frame section like PrepareFrame), nor before a recorded frame is submitted (single
   // threaded loops): defer to the next update cycle
   if (m_frameMutexHeld || m_framePrepared)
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
      if (m_pendingTablePlayModeOverride)
      {
         const PlayMode mode = m_pendingTablePlayMode;
         m_pendingTablePlayModeOverride = false;
         ApplyTableTransition(table, stack, nullptr, &mode);
      }
      else
         ApplyTableTransition(table, stack, nullptr);
   }
}

// Evaluates the ancillary outputs against the table settings. Windowed outputs use shared windows which are reconfigured
// in place when needed. New player sessions reapply their stored layout; in-place table transitions keep the live state
// (position adjusted by dragging, ...) of outputs whose settings are unchanged, making the common case a no-op.
void Player::SetupAncillaryOutputs(bool reapplyWindowLayout)
{
   Settings &settings = m_ptable->GetSettings();
   for (int wndId = VPXWindowId::VPXWINDOW_Backglass; wndId <= VPXWindowId::VPXWINDOW_Topper; wndId++)
   {
      VPX::RenderOutput &output = wndId == VPXWindowId::VPXWINDOW_Backglass ? m_backglassOutput : wndId == VPXWindowId::VPXWINDOW_ScoreView ? m_scoreViewOutput : m_topperOutput;
      output.SetMode(settings, static_cast<VPX::RenderOutput::OutputMode>(settings.GetWindow_Mode(wndId)), false, false, reapplyWindowLayout);
   }
}

bool Player::ShouldOpenEditorAfterTransition(const bool editorWasOpened, const bool targetIsLiveCopy, const PlayMode *const playModeOverride, const StackedTable *const restore)
{
   if (restore != nullptr)
      return restore->editorWasOpened;
   if (playModeOverride != nullptr && (*playModeOverride == PlayMode::LiveEdit || *playModeOverride == PlayMode::FullEdit))
      return true;
   return editorWasOpened && !targetIsLiveCopy;
}

void Player::ApplyTableTransition(PinTable *const newTable, const bool stackTable, const StackedTable *const restore, const PlayMode *const playModeOverride)
{
   assert(newTable != nullptr);
   assert(newTable != m_ptable); // Switching to the same table is pointless and would break the reference handling below
   PinTable *const oldTable = m_ptable;
   const PlayMode previousPlayMode = m_playMode;
   const PinTable *const oldBaseTable = oldTable->m_liveBaseTable ? oldTable->m_liveBaseTable : oldTable;
   const bool sharedBaseTable = (newTable == oldBaseTable) || (newTable->m_liveBaseTable == oldBaseTable);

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
         m_pendingTablePlayModeOverride = false;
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

#ifdef ENABLE_DX9
   // The effects hold a reference on their bound textures: unbind them, as the player teardown does, so that the session's textures are
   // released with it (see also Sampler::Invalidate)
   m_renderer->m_renderDevice->m_basicShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_DMDShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_FBShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_flasherShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_lightShader->UnbindSamplers();
   m_renderer->m_renderDevice->m_ballShader->UnbindSamplers();
#endif
   m_gameSession.ShutdownTableSession(*this);

   m_ptable = newTable; // The adopted reference becomes the player's one
   g_settingsService.SetTableOverride(&m_ptable->GetSettings());
   m_pluginAPI.PluginUI().ReloadSettings();
   m_playMode = restore ? restore->playMode : playModeOverride ? *playModeOverride : (newTable->m_liveBaseTable ? PlayMode::Play : PlayMode::FullEdit);
   SDL_DisableScreenSaver(); // Leaving an idle frontend: the screens must stay on
   if (!IsVR())
      ApplyFramePacingSettings();
   if (!sharedBaseTable)
   {
      // Renderer priorities are live session state seeded from the active table settings. Across unrelated tables
      // they must be seeded again, not carried over (within a base table/live copy chain, live unsaved adjustments are kept).
      for (auto &priorities : m_ancillaryWndRendererPriorities)
         priorities.clear();
      OnAuxRendererChanged(m_onAuxRendererChgId, this, nullptr);
   }

   // Track the frontend table of the session chain: it is kept alive while playing so that ending a play
   // session can switch back to it in-place instead of ending the session chain (see SetCloseState)
   if (m_playMode == PlayMode::Frontend)
   {
      if (m_frontendReturnTable != nullptr)
      {
         m_frontendReturnTable->Release();
         m_frontendReturnTable = nullptr;
      }
   }
   else if (previousPlayMode == PlayMode::Frontend)
   {
      if (m_frontendReturnTable != nullptr) // Not expected: the return table is released when switching back to it
         m_frontendReturnTable->Release();
      oldTable->AddRef(); // Kept beyond the release at the end of the transition
      m_frontendReturnTable = oldTable;
   }
   m_renderer->SetTable(newTable, sharedBaseTable);
   m_liveUI->m_editorUI.SetTable(newTable);

   // Reconfigure the ancillary outputs (backglass, score view, topper) for the new table: their mode and output geometry are table settings
   SetupAncillaryOutputs();

   // Texture preparation (preload, compression) is only needed when the image content changes: base tables and their
   // live copies share it, keeping their swap fast; unrelated tables get the full preparation, covered by the loading screen
   if (!sharedBaseTable && newTable->m_vimage.empty())
      LoadUsedTextures(); // Not done by the preload (no images): the cache saved at the end of the session must be the new table's
   m_gameSession.InitTableSession(*this, false, !sharedBaseTable && !newTable->m_vimage.empty());
#ifdef ENABLE_XR
   if (m_vrDevice)
      m_vrDevice->SetTable(m_ptable->GetSettings());
#endif
   m_loadingUI.EndStartupLoadingScreen(*this);

   // Open the editor when the transition enters an edit session, or restore it when it was opened in the
   // restored/previous session, except on a play tested live copy which runs without the editor
   if (ShouldOpenEditorAfterTransition(editorWasOpened, newTable->m_liveBaseTable != nullptr, playModeOverride, restore))
      m_liveUI->OpenEditorUI();

   // Starting a new table session may have let ancillary windows (B2S, DMD, score view,...) take the
   // input focus, which would prevent the game from playing: restore focus on the playfield window
   if (m_playMode == PlayMode::Play)
      m_playfieldWnd->RaiseAndFocus();

   m_physics->StartPhysics();
   SetPlayState(true);

   if (m_playMode == PlayMode::Frontend)
      m_liveUI->m_frontendUI.OnFrontendSessionEntered();

   // A frontend table launch keeps its loading screen up through the switch: drop it now that the new session runs
   m_liveUI->m_frontendUI.EndTableLoading();

   UnlockRenderThread();

   oldTable->Release();
}

Player::~Player()
{
   assert(g_pplayer == this && g_pplayer->m_closing != CS_CLOSED);
   const bool headless = IsHeadlessSim();
   if (!headless)
      persistedPlayerCursorVisible = SDL_CursorVisible();

   // A cancelled media capture may have screenshots in flight (render thread, worker pool): they would write files after the capture
   // cleanup and call back into the capture and its progress screen while destroyed
   if (m_attractCapture != nullptr && m_renderer != nullptr)
      m_renderer->m_renderDevice->AbortScreenshots();
   m_attractCapture.reset();
   m_captureProgressScreen.reset();
   m_closing = CS_CLOSED;
   PLOGI << "Closing player...";

   VPX::TournamentFile::WaitForGeneration(); // It notifies the UI

   // Release the UI first so that its teardown still sees a live script interpreter (option events,...)
   delete m_liveUI;
   m_liveUI = nullptr;

   m_gameSession.ShutdownTableSession(*this);

   // Release any stacked table session and pending table switch
   if (m_frontendReturnTable != nullptr)
   {
      m_frontendReturnTable->Release();
      m_frontendReturnTable = nullptr;
   }
   for (StackedTable &stacked : m_tableStack)
      stacked.table->Release();
   m_tableStack.clear();
   if (m_pendingTable)
   {
      m_pendingTable->Release();
      m_pendingTable = nullptr;
      m_pendingTablePlayModeOverride = false;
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
   m_audioLaneMixer.reset();
   msgApi->ReleaseMsgID(m_onPrepareFrameMsgId);
   if (!headless)
      msgApi->UnsubscribeMsg(m_onAuxRendererChgId, OnAuxRendererChanged, this);
   msgApi->ReleaseMsgID(m_getAuxRendererId);
   msgApi->ReleaseMsgID(m_onAuxRendererChgId);

   m_pluginManager.UnloadPlugins();

   // Save adjusted VR settings
   if (m_renderer && m_renderer->m_stereo3D == STEREO_VR)
   {
      m_vrDevice->SaveVRSettings(g_settingsService.GetAppSettings());
      // Restore SDL's default of suppressing joystick events while unfocused (enabled for VR in the constructor)
      SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
   }

   // FIXME remove or at least move legacy ushock to a plugin
   if (!headless)
      ushock_output_shutdown();

#ifdef ENABLE_DX9
   if (m_renderer)
   {
      m_renderer->m_renderDevice->m_basicShader->UnbindSamplers();
      m_renderer->m_renderDevice->m_DMDShader->UnbindSamplers();
      m_renderer->m_renderDevice->m_FBShader->UnbindSamplers();
      m_renderer->m_renderDevice->m_flasherShader->UnbindSamplers();
      m_renderer->m_renderDevice->m_lightShader->UnbindSamplers();
      m_renderer->m_renderDevice->m_ballShader->UnbindSamplers();
   }
#endif

#ifdef PLAYBACK
   if (m_fplaylog)
      fclose(m_fplaylog);
#endif

   for (size_t i = 0; i < m_controlclsidsafe.size(); i++)
      delete m_controlclsidsafe[i];
   m_controlclsidsafe.clear();

   #ifdef ENABLE_XR
   if (m_vrDevice)
      m_vrDevice->DiscardVisibilityMask();
   #endif
   // Shared OS windows stay visible with their last rendered frame. The next session reconfigures them,
   // hiding or rendering each output; application shutdown destroys them.
   m_renderer = nullptr;
   m_pluginManager.GetMsgAPI().FlushPendingCallbacks(m_pluginAPI.GetVPXEndPointId());
   if (!headless)
      LockForegroundWindow(false);
   if (m_playfieldWnd && m_playfieldWnd->IsVROutput())
      delete m_playfieldWnd;
   m_playfieldWnd = nullptr;

   delete m_vrDevice;
   m_vrDevice = nullptr;

   if (!headless)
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

   if (!headless)
      restore_win_timer_resolution();

   m_ptable->Release();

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

void Player::SetPlayState(const bool isPlaying, const uint32_t delayBeforePauseMs)
{
   m_wantsToPlay = isPlaying;
   m_pauseTimeTarget = (!isPlaying || delayBeforePauseMs == 0.f) ? 0 : (m_time_msec + delayBeforePauseMs);

   const bool willPlay = IsPlaying();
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
   if (m_headlessRuntime != nullptr)
   {
      m_headlessRuntime->ReportScriptError(static_cast<int>(type), line, column, desc, stackDump);
      if (m_scriptInterpreter != nullptr && m_scriptInterpreter->WasHangInterrupted())
         m_headlessRuntime->MarkScriptTimeout();
   }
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
   m_timers.TimerSetup(pBall);
   if (m_renderer)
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

   RemoveBallFromSession(pBall);
   m_vballDelete.push_back(pBall);
   pBall->PhysicRelease(m_physics, false);
}

void Player::RemoveBallFromSession(Ball *pBall)
{
   assert(pBall);
   if (!pBall)
      return;

   RemoveFromVectorSingle(m_vball, pBall);
   if (m_pactiveball == pBall)
      m_pactiveball = m_vball.empty() ? nullptr : m_vball.front();
   if (m_pactiveballDebug == pBall)
      m_pactiveballDebug = m_vball.empty() ? nullptr : m_vball.front();
   if (m_liveUI)
      m_liveUI->m_ballControl.ClearDraggedBall(pBall);
   // A later Kick or LastCapturedBall would use the ball out of the session, then freed (deferred delete, or with the editor undo record)
   for (IEditable *const part : m_ptable->GetParts())
      if (part->GetItemType() == eItemKicker)
         static_cast<Kicker *>(part)->ForgetBall(&pBall->m_hitBall);
}

bool Player::PerformAutoFit(const int mode, const float pos)
{
   if (mode == 0 || m_ptable->GetViewMode() != ViewSetupID::Cabinet || m_renderer == nullptr)
      return false;
   const Settings &settings = m_ptable->GetSettings();
   const Vertex3Ds playerPos(settings.GetPlayer_ScreenPlayerX(), settings.GetPlayer_ScreenPlayerY(), settings.GetPlayer_ScreenPlayerZ());
   m_ptable->GetViewSetup().SetWindowAutofit(m_ptable, playerPos, m_renderer->GetDisplayAspectRatio(), pos, mode == 2, [](string) { });
   m_renderer->InvalidateLayout();
   return true;
}

void Player::FireTimers(const int mode) { m_timers.FireTimers(mode, m_time_msec); }

void Player::TimerStateChange(HitTimer *const hittimer, bool enabled) { m_timers.TimerStateChange(hittimer, enabled); }

void Player::TimerSetup(IEditable *editable) { m_timers.TimerSetup(editable); }

void Player::TimerRelease(IEditable *editable) { m_timers.TimerRelease(editable); }


string Player::GetPerfInfo()
{
   if (m_renderer == nullptr)
      return {};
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
   if (IsHeadlessSim())
      return;
   // Only process OS messages on OS thread
   if (std::this_thread::get_id() != m_osThreadId)
      return;

   const uint64_t startTick = SDL_GetTicksNS() / 1000;
   SDL_Event e;
   bool isPFWnd = true;
   static Vertex2D dragStart;
   static int dragging = 0;

   // OS windows of the outputs: playfield, ancillary windows, and the desktop display window presented in VR (owned by the render device)
   const auto forEachOutputWindow = [this](const std::function<void(VPX::Window*)>& fn)
   {
      if (m_playfieldWnd != nullptr)
         fn(m_playfieldWnd);
      for (VPX::RenderOutput* const output : { &m_backglassOutput, &m_scoreViewOutput, &m_topperOutput })
         if (output->GetMode() == VPX::RenderOutput::OM_WINDOW && output->GetWindow() != nullptr)
            fn(output->GetWindow());
      if (IsVR() && m_renderer && m_renderer->m_renderDevice->m_outputWnd.size() >= 2 && m_renderer->m_renderDevice->m_outputWnd[1] != nullptr)
         fn(m_renderer->m_renderDevice->m_outputWnd[1]);
   };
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

      case SDL_EVENT_DISPLAY_ORIENTATION:
      case SDL_EVENT_WINDOW_DISPLAY_CHANGED: forEachOutputWindow([](VPX::Window *wnd) { wnd->UpdateDisplayScanoutRotation(); }); break;

      case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
         isPFWnd = (SDL_GetWindowFromID(e.window.windowID) == m_playfieldWnd->GetCore()) || IsVR();
         RequestCloseFromOS();
         break;

      case SDL_EVENT_WINDOW_HDR_STATE_CHANGED:
         // SDR white point or HDR headroom changed, as reported by SDL (Windows display configuration changes, Wayland compositor, window moved to another display).
         // The tonemapping, UI and ancillary window conversions read them each frame. A HDR on/off switch is only reported (needs a restart)
         forEachOutputWindow(
            [&e](VPX::Window* wnd)
            {
               if (wnd->GetCore() != nullptr && SDL_GetWindowID(wnd->GetCore()) == e.window.windowID)
                  wnd->UpdateHDRProperties();
            });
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

   // Under macOS, follow the current EDR headroom of HDR windows, which changes with the display brightness without SDL reporting it
   // (see Window::PollHDRProperties, a no-op on other platforms). 4 times per second, as macOS itself animates headroom changes
   static uint64_t lastHDRPollTick = 0;
   if (const uint64_t now = SDL_GetTicksNS() / 1000; now - lastHDRPollTick > 250000ull)
   {
      lastHDRPollTick = now;
      forEachOutputWindow([](VPX::Window* wnd) { wnd->PollHDRProperties(); });
   }

   #if BX_PLATFORM_WINDOWS
   if (m_renderer)
      m_renderer->m_renderDevice->OnInputSampled();
   #endif

   UpdatePlayerWindowTitle(this);
};

void Player::UpdateGameLogic()
{
   #ifdef MSVC_CONCURRENCY_VIEWER
   //series.write_flag(_T("Sync"));
   span *tagSpan = new span(series, 1, _T("Sync"));
   #endif

   if (IsHeadlessSim())
      return;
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

void Player::HeadlessStep(const double frameMsec, const bool finishFrame)
{
   assert(IsHeadlessSim());
   if (m_physics == nullptr)
      return;
   if (!m_physics->IsStarted())
      m_physics->StartPhysicsAt(0);

   m_headlessTimeUs += static_cast<uint64_t>(std::llround(std::max(0.0, frameMsec) * 1000.0));
   // +1 us includes the physics step ending exactly on the virtual target boundary (same convention as PhysicsTestHarness)
   m_physics->UpdatePhysics(m_physics->GetStartTime() + m_headlessTimeUs + 1);
   if (!finishFrame)
      return;
   FireTimers(-2);

   if (IsPlaying())
   {
      const float diff_time_msec = static_cast<float>(m_time_msec - m_last_frame_time_msec);
      m_last_frame_time_msec = m_time_msec;
      if (diff_time_msec > 0.f)
         for (IEditable *editable : m_ptable->GetParts())
            if (auto ph = editable->GetIRenderable(); ph)
               ph->UpdateAnimation(diff_time_msec);
   }
   FireTimers(-1);
   m_pluginManager.ProcessAsyncCallbacks();
   m_physics->OnFinishFrame();
   FireTimers(0);

   // Remove script-destroyed runtime balls at frame end (same as Player::FinishFrame)
   for (Ball *const pBall : m_vballDelete)
   {
      m_timers.TimerRelease(pBall);
      if (m_scriptInterpreter)
         m_scriptInterpreter->RemoveItem(pBall);
      if (FindIndexOf(m_ptable->GetParts(), static_cast<IEditable *>(pBall)) != -1)
         m_ptable->RemovePart(pBall);
   }
   m_vballDelete.clear();
   m_overall_frames++;
}

bool Player::IsUIOnlyFrameRateLimited() const
{
   if (m_playMode == PlayMode::Frontend || m_playMode == PlayMode::FullEdit || m_isLoading || m_isStartupLoading)
      return true;
   if (m_playMode == PlayMode::CaptureAttract)
      return !m_captureFrameActive.load(std::memory_order_acquire);
   return false;
}

void Player::GameLoop()
{
   if (IsHeadlessSim())
      return;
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

      m_framePrepared = true; // Before PrepareFrame, which runs the game logic while recording
      PrepareFrame();

      UpdateGameLogic();

      SubmitFrame();
      m_framePrepared = false;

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
      // UI-only frames are limited to the display refresh, unless already synchronized to it (as the BGFX loop: a sleep on top of a blocking
      // present may miss the next vblank)
      const bool limitUIOnly = m_videoSyncMode == VideoSyncMode::VSM_NONE && IsUIOnlyFrameRateLimited();
      if (limitUIOnly || m_videoSyncMode == VideoSyncMode::VSM_NONE || m_maxFramerate < m_playfieldWnd->GetRefreshRate()) // The synchronization is not already performed by VSYNC
      {
         const int timeForFrame = static_cast<int>(SDL_GetTicksNS() / 1000 - m_startFrameTick);
         const float targetFPS = limitUIOnly ? std::min(m_maxFramerate, m_playfieldWnd->GetRefreshRate()) : m_maxFramerate;
         const int targetTime = static_cast<int>(1000000. / (double)targetFPS);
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
      m_framePrepared = true; // Before PrepareFrame, which runs the game logic while recording
      PrepareFrame();

      UpdateGameLogic();

      PLOGI_IF(debugLog) << "Frame Submit at " << SDL_GetTicksNS() / 1000;
      SubmitFrame();
      m_framePrepared = false;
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

   if (m_attractCapture)
      m_attractCapture->PrepareFrame();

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
      m_timers.TimerRelease(pBall);
      if (m_scriptInterpreter)
         m_scriptInterpreter->RemoveItem(pBall);
      if (FindIndexOf(m_ptable->GetParts(), static_cast<IEditable *>(pBall)) != -1)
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

   if (m_playMode == PlayMode::Play)
   {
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
            "A value that will be used to select if the '"s + renderer.name + "' renderer should be used on the " + section + " display. Higher values are prioritized over lower ones.",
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

vector<Player::AudioLaneInfo> Player::GetAudioLaneInfos() const { return m_audioLaneMixer ? m_audioLaneMixer->GetAudioLaneInfos() : vector<AudioLaneInfo> {}; }

float Player::GetAudioLaneMixerVolume(uint64_t laneId) const { return m_audioLaneMixer ? m_audioLaneMixer->GetAudioLaneMixerVolume(laneId) : 0.f; }

void Player::SetAudioLaneMixerVolume(uint64_t laneId, float volume) { if (m_audioLaneMixer) m_audioLaneMixer->SetAudioLaneMixerVolume(laneId, volume); }
void Player::UpdateVolume()
{
   if (m_audioPlayer)
      m_audioPlayer->SetMainVolume(m_backglassVolume, m_playfieldVolume, m_hapticVolume);
}

void Player::PauseMusic()
{
   if (m_pauseMusicRefCount == 0 && m_audioPlayer)
      m_audioPlayer->PauseMusic();
   m_pauseMusicRefCount++;
}

void Player::UnpauseMusic()
{
   m_pauseMusicRefCount--;
   if (m_pauseMusicRefCount == 0 && m_audioPlayer)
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
