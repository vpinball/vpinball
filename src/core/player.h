// license:GPLv3+

#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "math/vector.h"
#include "unordered_dense.h"

#include "core/AudioLaneMixer.h"
#include "core/CaptureSpec.h"
#include "core/GameSession.h"
#include "core/LoadingUIController.h"
#include "core/TexturePreloader.h"
#include "core/TimerManager.h"
#include "core/ScriptInterpreter.h"
#include "input/InputManager.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/MsgPluginManager.h"
#include "plugins/ResURIResolver.h"
#include "plugins/VPXPlugin.h"
#include "renderer/typedefs3D.h"
#include "renderer/Window.h"
#include "ui/LoadProgress.h"
#include "utils/wintimer.h"
#include "VPXPluginAPIImpl.h"

class AttractCapture;
class Ball;
class BaseTexture;
class CaptureProgressScreen;
class Flasher;
class HitTimer;
class IEditable;
class LiveUI;
class PhysicsEngine;
class PinTable;
class Primitive;
class Renderer;
class Texture;
class VRDevice;

namespace VPX
{
class AudioPlayer;
class AudioStreamPlayer;
}

enum InfoMode
{
   IF_NONE,
   IF_FPS,
   IF_PROFILING,
   IF_STATIC_ONLY,
   IF_DYNAMIC_ONLY,
   IF_AO_ONLY,
   IF_LIGHT_BUFFER_ONLY,
   IF_RENDER_PROBES,
   IF_INVALID
};

enum ProfilingMode
{
   PF_DISABLED,
   PF_ENABLED,
};

////////////////////////////////////////////////////////////////////////////////

class Player final
{
   // The session lifecycle is implemented by the session object, reaching host services through the player
   friend class GameSession;
   friend class LoadingUIController;

public:
   enum class PlayMode
   {
      Play,
      EditPOV,
      LiveEdit,
      FullEdit,
      CaptureAttract,
      Frontend // Mini frontend session, running on a synthetic empty table (no table file loaded)
   };

   // Overrides for the PlayerVR.AskToTurnOn setting (and the forced-off rule of the edit modes) when a
   // session is restarted by the host: used by play tests requiring a different render configuration
   // (e.g. a VR play test requested from the live editor).
   enum class VROverride
   {
      Auto, // Follow the setting and the play mode rules
      ForceOn, // Require a VR session (with desktop fallback if OpenXR/headset initialization fails)
      ForceOff // Do not create a VR device whatever the setting says
   };

   struct CaptureRuntimeOptions
   {
      bool hideWindows = false;
      int playfieldWidth = 0;
      int playfieldHeight = 0;
      int uiRotationQuarterTurns = 0; // Orientation of the capture progress UI, inherited from the requesting application UI
   };

   Player(PinTable *const table, const PlayMode playMode, LoadProgress &loadProgress, const VROverride vrOverride = VROverride::Auto, const CaptureRuntimeOptions *captureOptions = nullptr);
   ~Player();

   void LockForegroundWindow(const bool enable);

   string GetPerfInfo();

   void SetPlayState(const bool isPlaying, const uint32_t delayBeforePauseMs = 0); // Allow to play/pause during UI interaction or to perform timed simulation steps (still needs the player window to be focused).
   bool IsPlaying(const bool applyWndFocus = true) const { return (m_playMode == PlayMode::CaptureAttract) || (m_wantsToPlay && ((applyWndFocus && !s_ignoreWndFocus) ? m_playfieldWnd->IsFocused() : true) && !IsEditorMode()); }
   static inline bool s_ignoreWndFocus = false; // Automated runs (vpx-test): keep playing (no pause, no pause overlay) when the playfield window is not focused
   void OnFocusChanged(); // On focus lost, pause player and show mouse cursor
   void ShowTouchControlsHint(); // First launches with a touch screen: present the touch controls
   bool ShouldHideDesktopCursor() const; // In VR, only hide the shared OS cursor when the desktop display presents a game surface (cabinet / cabinet+ancillary scene render)

   // Runtime state of the current table session: the session scoped members of the player are reference forwarders
   // to it, keeping the relocation transparent to their callers (they must be declared after the session object)
   GameSession m_gameSession;
   LoadingUIController m_loadingUI;

   uint32_t &m_pauseTimeTarget = m_gameSession.m_pauseTimeTarget;
   bool &m_step = m_gameSession.m_step; // If set to true, the physics engine will do a single physic step and stop simulation (turning this flag to false)

   PinTable *m_ptable; // The played table (which can eventually be a shallow copy of a table to allow being modified by the script without changing the original table)
   bool m_tblMirrorEnabled = false; // Mirror tables left to right.  This is activated by a cheat during table selection.

   bool IsEditorMode() const { return m_playMode == PlayMode::FullEdit; }
   PlayMode m_playMode;

   // Request to replace the played table with a new one. The given reference on the table is adopted by
   // the player. It is safe to call this at any time (including from a UI or a script callback).
   // - Tables of the same base table / live copy pair (i.e. a shallow copy created with
   //   PinTable::CopyForPlay, or the base table of one) are swapped in-place at the beginning of the
   //   next game loop iteration.
   // - Tables of a different base table require recreating the player: the request is recorded and the
   //   session is ended, then the host takes the request over with TakeTableSwitch and creates a new
   //   player. Only Replace is supported in this case (a suspended session can not survive the player
   //   destruction).
   enum class TableTransition
   {
      Replace, // Discard the current table session and switch to the new table
      Stack    // Suspend the current table session and switch to the new table (restored when the new session ends, same base table / live copy pair only)
   };
   void SetTable(PinTable *table, TableTransition transition, const std::optional<PlayMode> &playModeOverride = std::nullopt);
   bool HasPendingTableTransition() const { return m_pendingTable; }
   bool HasStackedTableSession() const { return !m_tableStack.empty(); }

   // A table session suspended by a stacked SetTable or carried across a session restart,
   // restored when the newer session ends
   struct StackedTable
   {
      PinTable *table; // Table of the suspended session (a reference is owned by the stack)
      PlayMode playMode; // Play mode to restore when getting back to this session
      bool editorWasOpened;
      bool wasVR; // True if the suspended session ran a VR device: restoring it requires
      // a session restart when the current session has a different VR state
   };

   // Requests the host to end this session and create a new player on the given table (a reference is
   // adopted). Unlike SetTable this also applies to tables of the same base table / live copy pair: it is
   // needed when the new session must run a different render configuration (e.g. a VR play test from the
   // live editor). With suspend = true, the current session (and any already suspended sessions of the
   // same base table) is pushed onto the suspended stack carried over to the new session, and restored
   // when the new session ends.
   void RequestSessionRestart(PinTable *table, PlayMode playMode, VROverride vr, bool suspend, const std::shared_ptr<CaptureSpec> &captureSpec = nullptr);

   // A session switch request pending at game loop end, taken over by the host (see TakeTableSwitch)
   struct SessionSwitch
   {
      PinTable *table = nullptr; // Table to create the new player on (a reference is owned)
      PlayMode playMode = PlayMode::Play; // Play mode to use for the new session
      VROverride vr = VROverride::Auto; // VR override to apply to the new session
      bool openEditor = false; // Open the editor UI in the new session (suspended session had it opened)
      vector<StackedTable> suspended; // Suspended sessions carried over (references are owned)
      CaptureRuntimeOptions captureOptions;
      std::shared_ptr<CaptureSpec> captureSpec;
   };

   // To be called by the host after the game loop has ended: if the session was ended by a session
   // switch request (SetTable with a table of a different base table, or RequestSessionRestart), fills
   // out with the new session to create (the caller adopts the owned references) and returns true.
   // Returns false otherwise.
   bool TakeTableSwitch(SessionSwitch &out);

   // Gives suspended sessions carried over by a session switch to this player (restored by stack pops
   // when the newer sessions end). To be called before GameLoop.
   void AdoptSuspendedSessions(vector<StackedTable> &&stack) { m_tableStack = std::move(stack); }

   static bool ShouldOpenEditorAfterTransition(bool editorWasOpened, bool targetIsLiveCopy, const PlayMode *playModeOverride, const StackedTable *restore);

private:
   vector<StackedTable> m_tableStack;
   PinTable *m_pendingTable = nullptr; // Table requested through SetTable (a reference is owned until applied)
   SessionSwitch m_pendingSwitch; // Session switch requested through SetTable/RequestSessionRestart (references are owned until taken by the host)
   bool m_pendingTableStack = false;
   PinTable *m_frontendReturnTable = nullptr; // Frontend table of the session chain (a reference is owned), returned to in-place when a play session ends
   bool m_pendingTablePlayModeOverride = false; // True when the pending in-place transition also changes the play mode (converted session restart)
   PlayMode m_pendingTablePlayMode = PlayMode::Play;
   volatile bool m_pendingTablePop = false;
   bool m_frameMutexHeld = false; // True while the game thread owns the render frame mutex, in which case table transitions must be deferred (BGFX only)
   // Single threaded loops (DX9/OpenGL): true from PrepareFrame to SubmitFrame, as the recorded frame references the session's render
   // resources (render probe targets, meshes, samplers): table transitions are deferred until it is submitted
   bool m_framePrepared = false;
   void ProcessTableTransitions();
   void ApplyTableTransition(PinTable *newTable, bool stackTable, const StackedTable *restore, const PlayMode *playModeOverride = nullptr);
   bool CanSwitchTableInPlace(PinTable *table, PlayMode playMode, VROverride vr) const;
   // Settings bound at the player creation (render device and resolution, audio devices, loaded plugins), compared by CanSwitchTableInPlace.
   // Not the current table's settings: a device setting saved during a session (e.g. MSAA from the frontend) would otherwise never apply
   struct CreationConfig
   {
      int stereo3D = 0;
      int msaaSamples = 0;
      bool compressTextures = false;
      bool useNVidiaAPI = false;
      float aaFactor = 1.f;
      string soundDeviceBG, soundDevice, soundDeviceHaptic;
      int sound3D = 0, sound3DBackglass = 0, sound3DHaptic = 0;
      int hdrOutputColorSpace = 0; // Color output settings (BGFX only, see RenderDevice::m_hdrOutputMode)
      bool colorManagedSDR = false, hdrAncillaryWindows = false;
      vector<std::pair<VPX::Properties::PropertyRegistry::PropId, bool>> pluginEnables; // Enable setting and state of each plugin at creation
      static CreationConfig FromSettings(const Settings &settings);
   };
   CreationConfig m_creationConfig;
   bool TryRecordInPlaceRestart(PinTable *table, PlayMode playMode, VROverride vr);
   void SetupAncillaryOutputs(const PinTable *previousTable);

public:
   // Saves the used textures cache: the textures drawn by the player, uploaded at load by the next plays. Called at the end of the
   // session, or just before the editor is first opened and never after: the editor views draw what play does not (like reference
   // images), and the textures are shared by all the sessions of the player
   void SaveUsedTextures();

private:
   // Used textures cache (used_textures.xml in the table cache folder): the textures drawn in the previous plays, with their sampler
   // variant and the number of saves since they were last drawn
   TexturePreloader::UsedTextureMap &m_usedTextures = m_gameSession.m_usedTextures;
   void LoadUsedTextures();

   void LockRenderThread();   // Wait for the render thread to be idle and take ownership of the render frame (BGFX only)
   void UnlockRenderThread(); // Release render frame ownership, letting the game loop resume (BGFX only)
   // Startup loading screen (BGFX, not in the mobile apps or the editor): shown after the physics initialization until the game starts.
   // The startup phases block the main thread, so frames are only rendered between them (continuously during the texture loading)

public:
   TextureLoadStats &m_texLoadStats = m_gameSession.m_texLoadStats;
   bool &m_isLoading = m_loadingUI.m_isLoading; // True while the initial table content is being loaded (the loading UI is displayed instead of the game)
   bool &m_isStartupLoading = m_loadingUI.m_isStartupLoading; // True while the loading UI covers the whole startup (see BeginStartupLoadingScreen), not only the texture compression
   string &m_startupLoadingPhase = m_loadingUI.m_startupLoadingPhase; // Startup phase shown by the loading UI (main thread only)
   float GetStartupProgress() const { return m_loadProgress->GetProgress() / 100.f; } // Overall startup progress, 0..1

   uint64_t &m_timeUpdateTimeStamp = m_gameSession.m_timeUpdateTimeStamp; // Timestamp in computer time that correspond to last update of game time
   double &m_time_sec = m_gameSession.m_time_sec; // current physics time
   uint32_t &m_time_msec = m_gameSession.m_time_msec; // current physics time
   uint32_t &m_last_frame_time_msec = m_gameSession.m_last_frame_time_msec; // used for non-physics controlled animations to update once per-frame only, aligned with m_time_msec

   Ball *&m_pactiveball = m_gameSession.m_pactiveball; // ball the script user can get with ActiveBall
   Ball *&m_pactiveballDebug = m_gameSession.m_pactiveballDebug; // ball the debugger will use as ActiveBall when firing events

   MsgPI::MsgPluginManager m_pluginManager;
   VPXPluginAPIImpl m_pluginAPI;

private:
   bool m_wantsToPlay = true; // If we want the player to play beside the player focus state
   bool m_playing = true; // If the player is actually playing or not
   bool &m_trackTableSessionStats = m_gameSession.m_trackTableSessionStats; // If the play statistics of the current table session are collected (see docs/FileLayout.md)
   uint64_t &m_tableSessionStartTime = m_gameSession.m_tableSessionStartTime; // Start time of the current uninterrupted play run in us, or 0 while the game is paused or stats are not tracked
   uint64_t &m_tableSessionPlayTime = m_gameSession.m_tableSessionPlayTime; // Accumulated play time of the current table session in us, excluding paused time

   LoadProgress m_defaultLoadProgress; // Logging reporter used after construction, as the caller's one may be gone by then
   LoadProgress *m_loadProgress; // The caller's reporter during construction (a dialog for the Win32 editor, logging elsewhere), then m_defaultLoadProgress

#pragma region Main Loop
public:
   void GameLoop();

   void UpdateGameLogic();

   VideoSyncMode GetVideoSyncMode() const { return m_playMode == Player::PlayMode::CaptureAttract ? VideoSyncMode::VSM_NONE : m_videoSyncMode; }
   bool IsUIOnlyFrameRateLimited() const;
   void SetVideoSyncMode(VideoSyncMode mode) { m_videoSyncMode = mode; }
   float GetTargetRefreshRate() const { return m_maxFramerate; }
   void SetTargetRefreshRate(float v) { m_maxFramerate = v < 0.f ? m_playfieldWnd->GetRefreshRate() : v == 0.f ? 10000.f : v < 24.f ? 24.f : v; }
   bool m_curFrameSyncOnFPS = false;
   bool m_curFrameSyncOnVBlank = false;
   bool m_lastFrameSyncOnVBlank = false;
   bool m_lastFrameSyncOnFPS = false;
   
   FrameProfiler m_logicProfiler; // Frame timing profiler to be used when measuring timings from the game logic thread
   FrameProfiler* m_renderProfiler = nullptr; // Frame timing profiler to be used when measuring timings from the render thread (same as game logic profiler for single threaded mode)

   void ProcessOSMessages(const bool isInitialized = true);

private:
   VideoSyncMode m_videoSyncMode = VideoSyncMode::VSM_FRAME_PACING;
   float m_maxFramerate = 0.f; // targeted refresh rate in Hz, if larger refresh rate it will limit FPS by uSleep() //!! currently does not work adaptively as it would require IDirect3DDevice9Ex which is not supported on WinXP
   uint64_t m_startFrameTick;  // System time in us when render frame was started (beginning of frame animation then collect,...)
   unsigned int m_onPrepareFrameMsgId;
   const std::thread::id m_osThreadId;
   SDL_Window *GetInputEventWindow(SDL_WindowID &windowID) const;

#ifdef ENABLE_BGFX
   bool CallbackSteppedGameLoop();
   void MultithreadedGameLoop();
#endif
   void FramePacingGameLoop();
   void GPUQueueStuffingGameLoop();
#pragma endregion


#pragma region Physics
public:
   Ball *CreateBall(const float x, const float y, const float z, const float vx, const float vy, const float vz, const float radius, const float mass);
   void DestroyBall(Ball *pBall);
   void RemoveBallFromSession(Ball *pBall);

   PhysicsEngine *&m_physics = m_gameSession.m_physics;

   vector<Ball *> &m_vball = m_gameSession.m_vball;

   int &m_minphyslooptime = m_gameSession.m_minphyslooptime; // minimum physics loop processing time in usec (0-1000), effort to reduce input latency (mainly useful if vsync is enabled, too)

private:
   vector<Ball *> &m_vballDelete = m_gameSession.m_vballDelete; // Balls to free at the end of the frame
#pragma endregion


#pragma region Timers
public:
   void FireTimers(const int mode); // 0 = timer, -1 = frame sync, -2 = game sync
   void TimerStateChange(HitTimer * const hittimer, bool enabled);
   void TimerSetup(IEditable *editable);
   void TimerRelease(IEditable *editable);

private:
   TimerManager &m_timers = m_gameSession.m_timers;
#pragma endregion


#pragma region UI
public:
   void InitFPS();
   bool ShowFPSonly() const;
   bool ShowStats() const;
   InfoMode GetInfoMode() const;
   ProfilingMode GetProfilingMode() const;

   LiveUI *m_liveUI = nullptr;
   InfoMode m_infoMode = IF_NONE;
   unsigned int m_infoProbeIndex = 0;
#pragma endregion


#pragma region Rendering
public:
   //VPX::RenderOutput& GetOutput(VPXWindowId window);
   VPX::Window* m_playfieldWnd = nullptr;
   VPX::RenderOutput m_backglassOutput;
   VPX::RenderOutput m_scoreViewOutput;
   VPX::RenderOutput m_topperOutput;
   std::unique_ptr<Renderer> m_renderer;
   VRDevice *m_vrDevice = nullptr;
   vector<AncillaryRendererDef> m_ancillaryWndRenderers[VPXWindowId::VPXWINDOW_Topper + 1];
   int GetAncillaryRendererPriority(VPXWindowId window, const string& id) const;
   void SetAncillaryRendererPriority(VPXWindowId window, const string& id, int priority);

   bool IsVR() const { return m_vrDevice != nullptr; }

   int GetCabinetAutoFitMode() const { return m_cabinetAutoFitMode; }
   void SetCabinetAutoFitMode(int mode);
   float GetCabinetAutoFitPos() const { return m_cabinetAutoFitPos; }
   void SetCabinetAutoFitPos(float pos);

private:
   void PrepareFrame();
   void SubmitFrame();
   void FinishFrame();

   static void OnAuxRendererChanged(const unsigned int msgId, void *userData, void *msgData);
   unsigned int m_getAuxRendererId = 0, m_onAuxRendererChgId = 0;
   // Live (unsaved) renderer priorities, seeded from settings when renderers are collected
   std::map<string, int, std::less<>> m_ancillaryWndRendererPriorities[VPXWindowId::VPXWINDOW_Topper + 1];

   int m_cabinetAutoFitMode = 0;
   float m_cabinetAutoFitPos = 0.05f;
#pragma endregion


#pragma region Input
public:
   InputManager m_pininput;

#pragma endregion


#pragma region Audio
public:
   void PauseMusic();
   void UnpauseMusic();
   void UpdateVolume();

   float m_backglassVolume;
   float m_playfieldVolume;
   float m_hapticVolume;

   // Snapshot of the plugin audio sources and their open streams, for diagnostics
   using AudioLaneInfo = AudioLaneMixer::AudioLaneInfo;
   vector<AudioLaneInfo> GetAudioLaneInfos() const;

   float GetAudioLaneMixerVolume(uint64_t laneId) const;
   void SetAudioLaneMixerVolume(uint64_t laneId, float volume);

   std::unique_ptr<VPX::AudioPlayer> m_audioPlayer;

private:
   int m_pauseMusicRefCount = 0;
   std::unique_ptr<AudioLaneMixer> m_audioLaneMixer;
#pragma endregion

public:
   vector<CLSID*> m_controlclsidsafe; // ActiveX control types which have already been okayed as being safe

   enum CloseState
   {
      CS_PLAYING = 0,    // Normal state
      CS_USER_INPUT = 1, // Open UI to let user choose between debugger, quit,...
      CS_STOP_PLAY = 2,  // Stop play and get back to editor, if started without user input (minimized) then close the application
      CS_CLOSE_APP = 3,  // Close the application and get back to operating system
      CS_FORCE_STOP = 4, // Force close the application and get back to operating system
      CS_CLOSED = 5,     // Closing (or closed is called from another thread, but g_pplayer is null when closed)
      CS_CLOSE_CAPTURE_SCREENSHOT = 6 // Close and capture screenshot for table image
   };
   void SetCloseState(CloseState state);
   void RequestCloseFromOS(); // Window close or quit requested by the OS
   CloseState GetCloseState() const { return m_closing; }
private:
   volatile CloseState m_closing = CS_PLAYING;

public:
   bool m_showDebugger = false; // Set to request opening the LiveUI debugger window (consumed by the player loop)

   bool m_disablePauseMenu = false; // Debugger (and user input close request) opening disabled; set by the legacy -Minimized command line option

   bool m_debugBalls = false;    // Draw balls in the foreground via 'O' key

   bool &m_noTimeCorrect = m_gameSession.m_noTimeCorrect; // Used so the frame after debugging does not do normal time correction

   bool &m_detectScriptHang = m_gameSession.m_detectScriptHang; // Arm the script interpreter's hang watchdog (a script call that does not return is interrupted)

   Primitive *&m_implicitPlayfieldMesh = m_gameSession.m_implicitPlayfieldMesh;
   Flasher *&m_implicitVRBackglass = m_gameSession.m_implicitVRBackglass;

   // External DMD and displays, defined from script or captured
   int2 &m_dmdSize = m_gameSession.m_dmdSize; // DMD defined through VPX API DMDWidth/DMDHeight/DMDPixels/DMDColoredPixels, dmd size is actually commited when pixels are commited
   std::shared_ptr<BaseTexture> &m_dmdFrame = m_gameSession.m_dmdFrame;
   std::atomic_uint &m_dmdFrameId = m_gameSession.m_dmdFrameId;

   int m_nFrameToCapture = 0;
   int m_frameCaptureFPS = 0;
   CaptureRuntimeOptions m_captureOptions;
   std::unique_ptr<CaptureSpec> m_captureSpec;
   std::shared_ptr<AttractCapture> m_attractCapture;
   std::unique_ptr<CaptureProgressScreen> m_captureProgressScreen;
   std::atomic<bool> m_captureFrameActive { false };

   struct CaptureResult
   {
      CaptureSpec::DisplayId display = CaptureSpec::DisplayId::Playfield;
      vector<std::filesystem::path> frames;
      std::filesystem::path outputFile;
      int width = 0;
      int height = 0;
      int frameRate = 0;
      bool framesEncoded = false;
      bool skipped = false;
      string error;
   };
   vector<CaptureResult> m_captureResults;
   bool m_captureFailed = false;

   CComObject<ScriptInterpreter> *&m_scriptInterpreter = m_gameSession.m_scriptInterpreter;
   unsigned int &m_nScriptErrorNotification = m_gameSession.m_nScriptErrorNotification;
   void OnScriptError(ScriptInterpreter::ErrorType type, int line, int column, const string &description, const vector<string> &stackDump);

   PinballPlugin::ResURIResolver m_resURIResolver;

   unsigned int m_overall_frames = 0; // amount of rendered frames since start

   // all kinds of stats tracking, incl. FPS measurement
   int m_lastMaxChangeTime; // Used to update counters every seconds
   float m_fps;             // Average number of frames per second, updated once per second
   uint32_t m_script_max;

#ifdef PLAYBACK
   float ParseLog(LARGE_INTEGER *pli1, LARGE_INTEGER *pli2);

private:
   bool m_playback = false;
   FILE *m_fplaylog = nullptr;
#endif
};
