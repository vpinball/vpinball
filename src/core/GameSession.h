// license:GPLv3+

#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "math/vector.h"

#include "core/ScriptInterpreter.h"
#include "core/TexturePreloader.h"
#include "core/TimerManager.h"

class Ball;
class BaseTexture;
class Flasher;
class PhysicsEngine;
class Player;
class Primitive;

// Runtime state of a table session: physics, script, timers and per session rendering state.
// A session is started on a table by GameSession::InitTableSession and ended by GameSession::ShutdownTableSession.
// The host services (renderer, audio, input, UI, plugins) are reached through the player until the service
// dependencies are peeled out with the mode layer, and the players members are reference forwarders to this
// state (so no caller observes the relocation).
class GameSession final
{
public:
   // Lifecycle of the table session, driven by the player
   void InitTableSession(Player &host, bool isInitial, bool preloadTextures);
   void ShutdownTableSession(Player &host);

   // Play state control
   uint32_t m_pauseTimeTarget = 0;
   bool m_step = false; // If set to true, the physics engine will do a single physic step and stop simulation (turning this flag to false)

   // Game time
   uint64_t m_timeUpdateTimeStamp = 0; // Timestamp in computer time that correspond to last update of game time
   double m_time_sec = 0.0; // current physics time
   uint32_t m_time_msec = 0; // current physics time
   uint32_t m_last_frame_time_msec = 0; // used for non-physics controlled animations to update once per-frame only, aligned with m_time_msec
   bool m_noTimeCorrect = false; // Used so the frame after debugging does not do normal time correction

   // Physics & balls
   PhysicsEngine *m_physics = nullptr;
   std::vector<Ball *> m_vball;
   std::vector<Ball *> m_vballDelete; // Balls to free at the end of the frame
   int m_minphyslooptime = 0; // minimum physics loop processing time in usec (0-1000), effort to reduce input latency (mainly useful if vsync is enabled, too)
   Ball *m_pactiveball = nullptr; // ball the script user can get with ActiveBall
   Ball *m_pactiveballDebug = nullptr; // ball the debugger will use as ActiveBall when firing events

   // Scripting
   CComObject<ScriptInterpreter> *m_scriptInterpreter = nullptr;
   unsigned int m_nScriptErrorNotification = 0;
   bool m_detectScriptHang = false; // Arm the script interpreter's hang watchdog (a script call that does not return is interrupted)

   // Table timers
   TimerManager m_timers;

   // Implicit parts created for the session
   Primitive *m_implicitPlayfieldMesh = nullptr;
   Flasher *m_implicitVRBackglass = nullptr;

   // External DMD and displays, defined from script or captured
   int2 m_dmdSize = int2(0, 0); // DMD defined through VPX API DMDWidth/DMDHeight/DMDPixels/DMDColoredPixels, dmd size is actually commited when pixels are commited
   std::shared_ptr<BaseTexture> m_dmdFrame = nullptr;
   std::atomic_uint m_dmdFrameId = 0;

   // Play statistics of the table session (see docs/FileLayout.md)
   bool m_trackTableSessionStats = false; // If the play statistics of the current table session are collected
   uint64_t m_tableSessionStartTime = 0; // Start time of the current uninterrupted play run in us, or 0 while the game is paused or stats are not tracked
   uint64_t m_tableSessionPlayTime = 0; // Accumulated play time of the current table session in us, excluding paused time

   // Used textures cache (used_textures.xml in the table cache folder): the textures drawn in the previous plays
   TexturePreloader::UsedTextureMap m_usedTextures;

   // Texture loading state of the session preparation
   TextureLoadStats m_texLoadStats;

private:
   // Cooperative preparation state machine. Each step performs one preparation phase or visual batch, with
   // physics construction and script compilation remaining inherently monolithic blocks. The driver pumps
   // the loading UI between steps. The visual setup loops are additionally sliced in time-boxed batches.
   enum class PreparationStep
   {
      ConfigureSession,
      CreateImplicitParts,
      InitializePhysics,
      PrepareTextureLoading,
      PreloadTextures,
      InitializeVisuals,
      SetupRenderProbes,
      SetupParts,
      StartScript,
      CompleteSession,
      Done
   };

   struct TableSessionPreparationState
   {
      bool isInitial;
      bool preloadTextures;
      PreparationStep step = PreparationStep::ConfigureSession;
      size_t renderProbeIndex = 0;
      size_t partIndex = 0;
   };

   static const char *GetTableSessionPreparationPhase(PreparationStep step);
   void RunTableSessionPreparationStep(Player &host, TableSessionPreparationState &preparation);

   void ConfigureTableSession(Player &host, bool isInitial);
   void CreateImplicitParts(Player &host);
   void InitializePhysics(Player &host);
   void ApplyMirroring(Player &host);
   void ApplyStartupFlipperShortcuts(Player &host);
   void PrepareTextureLoading(Player &host, bool preloadTextures);
   void PreloadTextures(Player &host);
   void InitializeVisuals(Player &host, bool isInitial);
   void SetupRenderProbeBatch(Player &host, TableSessionPreparationState &preparation);
   void SetupPartBatch(Player &host, TableSessionPreparationState &preparation);
   void StartScript(Player &host);
   void CompleteSession(Player &host);
};
