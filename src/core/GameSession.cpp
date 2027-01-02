// license:GPLv3+

#include "core/stdafx.h"
#include "core/player.h"

#include <array>
#include <filesystem>

#include "audio/AudioPlayer.h"
#include "core/editablereg.h"
#include "core/HeadlessSimRuntime.h"
#include "core/HeadlessSimScript.h"
#include "core/VPApp.h"
#include "core/VPXPluginAPIImpl.h"
#include "parts/ball.h"
#include "parts/flasher.h"
#include "parts/pintable.h"
#include "parts/primitive.h"
#include "parts/Sound.h"
#include "physics/cabinet/NudgeHandler.h"
#include "physics/PhysicsEngine.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/MsgPlugin.h"
#include "renderer/Renderer.h"
#include "renderer/Shader.h"
#include "ui/live/LiveUI.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

// The table session lifecycle is owned by the session object, with the host services
// (renderer, audio, input, UI, plugins) reached through the player until the service
// dependencies are peeled out with the mode layer.

namespace
{
constexpr float progressPhysicLength = 10.f;
constexpr float progressTextureLength = 40.f;
constexpr float progressVisualLength = 5.f;
constexpr float progressRendererLength = 30.f;

// Visual setup is sliced at part/probe boundaries in time-boxed batches: long enough to avoid
// throttling preparation to the display rate, short enough to keep the loading UI responsive.
constexpr uint64_t preparationBatchQuantumUsec = 5000;
}

const char *GameSession::GetTableSessionPreparationPhase(const PreparationStep step)
{
   switch (step)
   {
   case PreparationStep::PreloadTextures: return "Loading textures";
   case PreparationStep::InitializeVisuals: return "Initializing visuals";
   case PreparationStep::StartScript: return "Starting game scripts";
   default: return nullptr;
   }
}

// Synchronously drives the cooperative preparation state machine. Each step returns after one preparation
// phase or visual batch (physics construction and script compilation remain inherently monolithic, while
// texture preload has its own continuous pump), letting the loading UI pump a frame before the next step starts.
void GameSession::InitTableSession(Player& host, const bool isInitial, const bool preloadTextures)
{
   TableSessionPreparationState preparation { isInitial, preloadTextures };
   PreparationStep phaseStep = PreparationStep::Done;
   while (preparation.step != PreparationStep::Done)
   {
      if (preparation.step != phaseStep)
      {
         if (const char *const phase = GetTableSessionPreparationPhase(preparation.step); phase != nullptr && !host.IsHeadlessSim())
            host.m_loadingUI.UpdateStartupLoadingScreen(host, phase);
         phaseStep = preparation.step;
      }

      const PreparationStep executedStep = preparation.step;
      RunTableSessionPreparationStep(host, preparation);

      // The frame submitted before the script start is the last loading frame: once the script is running,
      // a loading UI update could change the play state before CompleteSession has suspended it for startup.
      if (!host.IsHeadlessSim() && host.m_isStartupLoading && executedStep != PreparationStep::StartScript && executedStep != PreparationStep::CompleteSession)
         host.m_loadingUI.PumpLoadingFrame(host);
   }
}

void GameSession::RunTableSessionPreparationStep(Player &host, TableSessionPreparationState &preparation)
{
   switch (preparation.step)
   {
   case PreparationStep::ConfigureSession:
      ConfigureTableSession(host, preparation.isInitial);
      preparation.step = PreparationStep::CreateImplicitParts;
      break;

   case PreparationStep::CreateImplicitParts:
      CreateImplicitParts(host);
      preparation.step = PreparationStep::InitializePhysics;
      break;

   case PreparationStep::InitializePhysics:
      InitializePhysics(host);
      if (host.IsHeadlessSim())
      {
         preparation.partIndex = 0;
         preparation.step = PreparationStep::SetupParts;
      }
      else
         preparation.step = PreparationStep::PrepareTextureLoading;
      break;

   case PreparationStep::PrepareTextureLoading:
      PrepareTextureLoading(host, preparation.preloadTextures);
      preparation.step = preparation.preloadTextures ? PreparationStep::PreloadTextures : PreparationStep::InitializeVisuals;
      break;

   case PreparationStep::PreloadTextures:
      PreloadTextures(host);
      preparation.step = PreparationStep::InitializeVisuals;
      break;

   case PreparationStep::InitializeVisuals:
      InitializeVisuals(host, preparation.isInitial);
      preparation.renderProbeIndex = 0;
      preparation.step = PreparationStep::SetupRenderProbes;
      break;

   case PreparationStep::SetupRenderProbes:
      SetupRenderProbeBatch(host, preparation);
      if (preparation.renderProbeIndex >= host.m_ptable->m_vrenderprobe.size())
      {
         preparation.partIndex = 0;
         preparation.step = PreparationStep::SetupParts;
      }
      break;

   case PreparationStep::SetupParts:
      SetupPartBatch(host, preparation);
      if (preparation.partIndex >= host.m_ptable->GetParts().size())
         preparation.step = host.IsEditorMode() ? PreparationStep::CompleteSession : PreparationStep::StartScript;
      break;

   case PreparationStep::StartScript:
      StartScript(host);
      preparation.step = PreparationStep::CompleteSession;
      break;

   case PreparationStep::CompleteSession:
      CompleteSession(host);
      preparation.step = PreparationStep::Done;
      break;

   case PreparationStep::Done: break;
   }
}

void GameSession::ConfigureTableSession(Player &host, const bool isInitial)
{
   // Prepare table for playing

   if (!isInitial)
      host.m_loadProgress->SetProgress("Starting Table Session..."s, 0.f);

   // Evaluate the table dependent configuration of the session (re-evaluated on each table switch)
   // Setup the audio listener: fixed pose in front of the table for desktop/cabinet play,
   // head tracked pose with per-output spatial/binaural rendering for VR play
   if (host.m_audioPlayer)
   {
      host.m_audioPlayer->SetTableDimensions(host.m_ptable->m_right - host.m_ptable->m_left, host.m_ptable->m_bottom - host.m_ptable->m_top);
      if (host.m_renderer && host.m_renderer->m_stereo3D == STEREO_VR)
         host.m_audioPlayer->SetSpatialMode(host.m_ptable->GetSettings().GetPlayerVR_SpatialAudioBackglass(), host.m_ptable->GetSettings().GetPlayerVR_SpatialAudioPlayfield());
   }
   m_detectScriptHang = host.m_ptable->GetSettings().GetPlayer_DetectHang();

   m_minphyslooptime = host.IsHeadlessSim() ? 0 : host.m_ptable->GetSettings().GetPlayer_MinPhysLoopTime();

   PLOGI << "Compiling script"; // For profiling

   // make sure the load directory is the active directory
   std::error_code cwdError; // Ignored, as before
   std::filesystem::current_path(host.m_ptable->m_filename.parent_path(), cwdError);

   host.m_ptable->SetupLookUpTables(true);

   // parse the (optional) override-physics-sets that can be set globally
   if (host.m_ptable->m_overridePhysics)
   {
      host.m_ptable->m_fOverrideGravityConstant = GRAVITYCONST * host.m_ptable->GetSettings().GetPlayer_TablePhysicsGravityConstant(host.m_ptable->m_overridePhysics - 1);
      host.m_ptable->m_fOverrideContactFriction = max(host.m_ptable->GetSettings().GetPlayer_TablePhysicsContactFriction(host.m_ptable->m_overridePhysics - 1), 0.f); // The setting is unbounded, but friction can not be negative
      host.m_ptable->m_fOverrideElasticity = host.m_ptable->GetSettings().GetPlayer_TablePhysicsElasticity(host.m_ptable->m_overridePhysics - 1);
      host.m_ptable->m_fOverrideElasticityFalloff = host.m_ptable->GetSettings().GetPlayer_TablePhysicsElasticityFalloff(host.m_ptable->m_overridePhysics - 1);
      host.m_ptable->m_fOverrideScatterAngle = host.m_ptable->GetSettings().GetPlayer_TablePhysicsScatterAngle(host.m_ptable->m_overridePhysics - 1);
      host.m_ptable->m_fOverrideMinSlope = host.m_ptable->GetSettings().GetPlayer_TablePhysicsMinSlope(host.m_ptable->m_overridePhysics - 1);
      host.m_ptable->m_fOverrideMaxSlope = host.m_ptable->GetSettings().GetPlayer_TablePhysicsMaxSlope(host.m_ptable->m_overridePhysics - 1);
      const float fOverrideContactScatterAngle = host.m_ptable->GetSettings().GetPlayer_TablePhysicsContactScatterAngle(host.m_ptable->m_overridePhysics - 1);
      c_hardScatter = ANGTORAD(host.m_ptable->m_overridePhysics ? fOverrideContactScatterAngle : host.m_ptable->m_defaultScatter);
   }

   if (!host.IsEditorMode())
   {
      for (int i = 0; i < static_cast<int>(ViewSetupID::Count); i++)
         host.m_ptable->GetViewSetup(static_cast<ViewSetupID>(i)).ApplyTableOverrideSettings(host.m_ptable->GetSettings(), static_cast<ViewSetupID>(i));
   }

   // 'playfield' windowed mode is defined in the settings (not in the table file)
   if (ViewSetup &viewSetup = host.m_ptable->GetViewSetup(); viewSetup.mMode == ViewLayoutMode::Window)
      viewSetup.SetWindowModeFromSettings(host.m_ptable);

   // Cabinet autofit, so that the loading screen already uses its view (window mode, which also decides the rotation).
   // Applied again after the script start (see below)
   if (!host.IsHeadlessSim())
   {
      host.PerformAutoFit(host.m_ptable->GetSettings().GetPlayer_CabinetAutofitMode(), host.m_ptable->GetSettings().GetPlayer_CabinetAutofitPos());

      host.m_backglassVolume = dequantizeUnsignedPercent(host.m_ptable->GetSettings().GetPlayer_MusicVolume());
      host.m_playfieldVolume = dequantizeUnsignedPercent(host.m_ptable->GetSettings().GetPlayer_SoundVolume());
      host.m_hapticVolume = dequantizeUnsignedPercent(host.m_ptable->GetSettings().GetPlayer_HapticVolume());
      host.UpdateVolume();
   }
   PLOGI << "Initializing inputs & implicit objects"; // For profiling

   // Apply the (eventually per table overridden) keyboard nudge settings to the input live state
   host.m_pininput.m_nudgeHandler->SetKeyboardNudgeMode(static_cast<VPX::Physics::NudgeHandler::KeyboardNudgeMode>(host.m_ptable->GetSettings().GetPlayer_KeyboardNudgeMode()));
   host.m_pininput.m_nudgeHandler->SetKeyboardNudgeStrength(host.m_ptable->GetSettings().GetPlayer_KeyboardNudgeStrength());
   if (host.m_liveUI)
      host.m_liveUI->SetPlumbOverlayEnabled(host.m_ptable->GetSettings().GetPlayer_PlumbOverlay());

   Ball::ResetBallIDCounter();
}

void GameSession::CreateImplicitParts(Player &host)
{
   // Add a playfield primitive if it is missing
   m_implicitPlayfieldMesh = nullptr;
   bool hasExplicitPlayfield = false;
   for (const IEditable *const pedit : host.m_ptable->GetParts())
   {
      if (pedit->GetItemType() == ItemTypeEnum::eItemPrimitive && ((const Primitive *)pedit)->IsPlayfield())
      {
         hasExplicitPlayfield = true;
         break;
      }
   }
   if (!hasExplicitPlayfield)
   {
      m_implicitPlayfieldMesh = (Primitive *)EditableRegistry::CreateAndInit(ItemTypeEnum::eItemPrimitive, host.m_ptable, 0, 0);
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
         m_implicitPlayfieldMesh->m_d.m_displayTexture = host.m_ptable->m_winEditorBackdrop;
         for (unsigned int y = 0; y <= 1; ++y)
            for (unsigned int x = 0; x <= 1; ++x)
            {
               const unsigned int offs = x + y * 2;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].x = (x & 1) ? host.m_ptable->m_right : host.m_ptable->m_left;
               m_implicitPlayfieldMesh->m_mesh.m_vertices[offs].y = (y & 1) ? host.m_ptable->m_bottom : host.m_ptable->m_top;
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
         host.m_ptable->AddPart(m_implicitPlayfieldMesh);
         m_implicitPlayfieldMesh->Release();
      }
   }

   m_implicitVRBackglass = nullptr;
   if (host.IsVR())
   {
      m_implicitVRBackglass = (Flasher *)EditableRegistry::CreateAndInit(ItemTypeEnum::eItemFlasher, host.m_ptable, 0.5f * (host.m_ptable->m_right - host.m_ptable->m_left), 0.f);
      if (m_implicitVRBackglass)
      {
         m_implicitVRBackglass->SetName(host.m_ptable->GetUniqueName("vr_backglass"s));
         constexpr float flasherWidth = 100.f; // We should gather this from the object instead of guessing the default size
         constexpr float flasherHeight = 100.f;
         constexpr float backglassScale = 1.2f;
         const float backglassWidth = backglassScale * (host.m_ptable->m_right - host.m_ptable->m_left);
         const float backglassHeight = backglassWidth * (float)(3. / 4.);
         m_implicitVRBackglass->Scale(backglassWidth / flasherWidth, backglassHeight / flasherHeight, Vertex2D {}, true);
         m_implicitVRBackglass->m_d.m_rotX = -90.f;
         m_implicitVRBackglass->m_d.m_height = backglassHeight * 0.5f + host.m_ptable->m_glassTopHeight;
         m_implicitVRBackglass->m_d.m_renderMode = FlasherData::EXT_RENDER;
         m_implicitVRBackglass->m_d.m_renderStyle = VPXWindowId::VPXWINDOW_Backglass;
         m_implicitVRBackglass->m_d.m_depthBias = 10000.0f; // Draw before other objects
         m_implicitVRBackglass->m_d.m_isVisible = host.m_ptable->GetSettings().GetPlayerVR_AddBackglass();
         host.m_ptable->AddPart(m_implicitVRBackglass);
         m_implicitVRBackglass->Release();
      }
   }

   // Adjust the implicit playfield reflection probe
   RenderProbe *pf_reflection_probe = host.m_ptable->GetRenderProbe(RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME);
   if (pf_reflection_probe)
   {
      constexpr vec4 plane{0.f, 0.f, 1.f, 0.f};
      pf_reflection_probe->SetReflectionPlane(plane);
   }
}

void GameSession::InitializePhysics(Player &host)
{
   PLOGI << "Initializing physics"; // For profiling
   host.m_loadProgress->SetProgress("Initializing Physics..."s, host.m_loadProgress->GetProgress() + progressRendererLength);
   // Need to set timecur here, for init functions that set timers
   m_physics = new PhysicsEngine(host.m_ptable);
   m_physics->SetImplicitPlayfieldMesh(m_implicitPlayfieldMesh != nullptr);
   const float minSlope = (host.m_ptable->m_overridePhysics ? host.m_ptable->m_fOverrideMinSlope : host.m_ptable->m_angletiltMin);
   const float maxSlope = (host.m_ptable->m_overridePhysics ? host.m_ptable->m_fOverrideMaxSlope : host.m_ptable->m_angletiltMax);
   const float slope = lerp(minSlope, maxSlope, host.m_ptable->m_globalDifficulty);
   m_physics->SetGravity(slope, host.m_ptable->m_overridePhysics ? host.m_ptable->m_fOverrideGravityConstant : host.m_ptable->m_Gravity);

   host.InitFPS();
   if (host.m_liveUI)
      host.m_liveUI->m_ballControl.LoadSettings(host.m_ptable->GetSettings());

   // Reset per session runtime state
   m_timeUpdateTimeStamp = 0;
   m_time_sec = 0.0;
   m_time_msec = 0;
   m_last_frame_time_msec = 0;
   m_nScriptErrorNotification = 0;
   host.m_pauseMusicRefCount = 0;

   host.m_tblMirrorEnabled = host.m_ptable->GetSettings().GetPlayer_Mirror();
   ApplyMirroring(host);
}

// Applies host.m_tblMirrorEnabled, also undoing the mirroring of a previous session (in-place table switch)
void GameSession::ApplyMirroring(Player &host)
{
   if (host.IsHeadlessSim())
   {
      host.m_tblMirrorEnabled = false;
      host.m_pininput.m_nudgeHandler->SetMirrored(false);
      return;
   }
   if (host.m_tblMirrorEnabled && host.IsVR())
   {
      PLOGW << "Table mirroring is not supported in VR, so disabled (for now)";
      host.m_tblMirrorEnabled = false;
   }
   host.m_pininput.m_nudgeHandler->SetMirrored(host.m_tblMirrorEnabled);
   if (host.m_tblMirrorEnabled)
   {
      host.m_audioPlayer->SetMirrored(true);
      const int orientation = host.m_renderer->GetPrimaryView()->GetOutputOrientation();
      host.m_renderer->SetFlip(orientation == 0 || orientation == 2 ? ModelViewProj::FLIPX : ModelViewProj::FLIPY);
   }
   else
   {
      // Undo the mirroring of a previous session (in-place table switch)
      host.m_audioPlayer->SetMirrored(false);
      if (!host.IsVR()) // Not mirrored in VR (see above), where the flip is not supported
         host.m_renderer->SetFlip(ModelViewProj::NONE);
   }
}

void GameSession::PrepareTextureLoading(Player &host, const bool preloadTextures)
{
   if (host.IsHeadlessSim())
      return;
   // Loading screen for the rest of the startup (the UI rendering needs the physics)
   if (preloadTextures)
      host.m_loadingUI.BeginStartupLoadingScreen(host);

#ifdef ENABLE_BGFX
   // The texture compression cache is table specific: (re)configure it for every session, including in-place switched ones
   if (host.m_ptable->IsOnDisk())
      TexturePreloader::SetupCompressionCache(*host.m_renderer->m_renderDevice, g_app->m_fileLocator.GetTablePath(host.m_ptable, FileLocator::TableSubFolder::Cache, true));
   else
      host.m_renderer->m_renderDevice->m_texMan.SetCompressor(nullptr);
#endif
}

void GameSession::PreloadTextures(Player &host)
{
   if (host.IsHeadlessSim())
      return;
   // Images are loaded once per player (shared by a base table and its live copies). A preloaded image is decoded (and compressed),
   // then kept in memory until first drawn, except the ones listed in the used textures cache (drawn in previous plays), which are
   // uploaded right away. Play only preloads what it may draw: the images of the table, of the parts shown in play (see
   // CollectPlayImages) and of the cache (f.e. swapped in by the script); the texture manager loads the others on first draw.
   // The editor modes draw everything, so they preload everything
   host.LoadUsedTextures();

   const bool isEditorMode = host.m_playMode == Player::PlayMode::LiveEdit || host.m_playMode == Player::PlayMode::FullEdit;
   vector<Texture *> preloadImages;
   if (isEditorMode)
      preloadImages = host.m_ptable->m_vimage;
   else
   {
      ankerl::unordered_dense::set<const Texture *> used;
      host.m_ptable->CollectPlayImages(used);
      for (const auto &[name, entry] : m_usedTextures)
         if (const Texture *const image = host.m_ptable->GetImage(name); image != nullptr)
            used.insert(image);
      for (Texture *const image : host.m_ptable->m_vimage)
         if (used.contains(image))
            preloadImages.push_back(image);
      if (preloadImages.size() < host.m_ptable->m_vimage.size())
      {
         PLOGI << (host.m_ptable->m_vimage.size() - preloadImages.size()) << " of " << host.m_ptable->m_vimage.size() << " images are not preloaded as no part shown in play uses them";
      }
   }

   TexturePreloader preloader(*host.m_renderer->m_renderDevice, m_texLoadStats, *host.m_loadProgress, [this, &host](const string &msg, int ms) { host.m_liveUI->PushNotification(msg, ms); });
#ifdef ENABLE_BGFX
   host.m_frameMutexHeld = false;
   host.m_renderer->m_renderDevice->m_frameMutex.unlock();
#endif

   host.m_loadingUI.BeginTextureLoadPump();
   auto pumpLoadingFrame = [this, &host]() { host.m_loadingUI.PumpTextureLoadFrame(host, m_texLoadStats); };
   preloader.Run(preloadImages, m_usedTextures, static_cast<unsigned int>(host.m_ptable->GetSettings().GetPlayer_MaxTexDimension()),
      host.m_loadProgress->GetProgress() + progressPhysicLength, progressTextureLength, pumpLoadingFrame);

   host.m_loadingUI.EndTextureLoadPump(host);

   host.LockRenderThread();

   host.m_renderer->m_renderDevice->m_texMan.EndLoading(host.m_ptable->m_vimage);
}

// Flipper buttons held while the table loads: both mirror the table, the left one alone swaps the desktop/FSS view. Checked after the
// texture loading, so that an input device opened at startup had time to report its actual state, but before the cull mode is set and
// before the script starts (it may keep the mirrored flipper key codes).
void GameSession::ApplyStartupFlipperShortcuts(Player &host)
{
   if (host.IsHeadlessSim())
      return;
   // Pending input events are processed first, so that the buttons of every input device are seen (a joystick is
   // opened on its arrival event, then reports its pressed buttons on a later update)
   host.m_pininput.SetAcceptStartupEvents(true);
   for (int i = 0; i < 3; i++)
   {
      host.ProcessOSMessages();
      SDL_Delay(10);
   }
   // Joystick buttons are tracked purely from events: reconcile with the hardware state as a spurious or missed
   // event around device opening would otherwise leave them stuck pressed (e.g. HID controllers reporting before
   // their first input report settles) or released (a press genuinely held since before the events were accepted)
   host.m_pininput.SyncButtonStates();
   host.m_pininput.SetAcceptStartupEvents(false);
   bool leftFlipPressed = host.m_pininput.IsPressed(host.m_pininput.GetLeftFlipperActionId());
   bool rightFlipPressed = host.m_pininput.IsPressed(host.m_pininput.GetRightFlipperActionId());
#ifdef VPX_HAS_WIN32_SDK
   // Keys held since before the window got the focus are not reported as events: also check the keyboard directly
   const int vkLeftFlip = host.m_pininput.GetWindowVirtualKeyForAction(host.m_pininput.GetLeftFlipperActionId());
   const int vkRightFlip = host.m_pininput.GetWindowVirtualKeyForAction(host.m_pininput.GetRightFlipperActionId());
   leftFlipPressed |= (GetAsyncKeyState(VK_LSHIFT) & 0x8000) || ((vkLeftFlip != ~0u) && (GetAsyncKeyState(vkLeftFlip) & 0x8000));
   rightFlipPressed |= (GetAsyncKeyState(VK_RSHIFT) & 0x8000) || ((vkRightFlip != ~0u) && (GetAsyncKeyState(vkRightFlip) & 0x8000));
#endif

   if (leftFlipPressed && rightFlipPressed)
   {
      PLOGI << "Both flipper buttons detected as pressed during load, enabling table mirroring";
      host.m_tblMirrorEnabled = true;
      ApplyMirroring(host);
   }

   // Left flipper only: swap the desktop/FSS view (for quick testing)
   if (host.m_ptable->GetViewMode() != ViewSetupID::FullSingleScreen && !host.m_tblMirrorEnabled && leftFlipPressed)
   {
      PLOGI << "Left flipper button detected as pressed during load, swapping playfield/backglass view";
      switch (host.m_ptable->GetViewMode())
      {
      case ViewSetupID::Desktop: host.m_ptable->SetViewSetupOverride(ViewSetupID::FullSingleScreen); break;
      case ViewSetupID::FullSingleScreen: host.m_ptable->SetViewSetupOverride(ViewSetupID::Desktop); break;
      default: break;
      }
   }
}

void GameSession::InitializeVisuals(Player &host, const bool isInitial)
{
   if (host.IsHeadlessSim())
      return;
   PLOGI << "Initializing renderer"; // For profiling
   host.m_loadProgress->SetProgress("Initializing Visuals..."s);
   if (isInitial)
      ApplyStartupFlipperShortcuts(host);
   // Setup rendering and timers
   RenderState state;
   state.SetRenderState(RenderState::CULLMODE, host.m_tblMirrorEnabled ? RenderState::CULL_CW : RenderState::CULL_CCW);
   host.m_renderer->m_renderDevice->CopyRenderStates(false, state);
   host.m_renderer->m_renderDevice->SetDefaultRenderState();
   host.m_renderer->SetAnisoFiltering(host.m_ptable->GetSettings().GetPlayer_ForceAnisotropicFiltering());
}

void GameSession::SetupRenderProbeBatch(Player &host, TableSessionPreparationState &preparation)
{
   if (host.IsHeadlessSim())
      return;
   const auto &probes = host.m_ptable->m_vrenderprobe;
   if (preparation.renderProbeIndex >= probes.size())
      return;

   const uint64_t batchStart = SDL_GetTicksNS() / 1000;
   do
   {
      probes[preparation.renderProbeIndex]->RenderSetup(host.m_renderer.get());
      preparation.renderProbeIndex++;
   } while (preparation.renderProbeIndex < probes.size() && SDL_GetTicksNS() / 1000 - batchStart < preparationBatchQuantumUsec);
}

void GameSession::SetupPartBatch(Player &host, TableSessionPreparationState &preparation)
{
   const auto &parts = host.m_ptable->GetParts();
   if (preparation.partIndex >= parts.size())
      return;

   const uint64_t batchStart = SDL_GetTicksNS() / 1000;
   do
   {
      IEditable *const editable = parts[preparation.partIndex];
      preparation.partIndex++;

      if (editable->GetItemType() == ItemTypeEnum::eItemBall)
         m_vball.push_back(static_cast<Ball *>(editable));

      m_timers.TimerSetup(editable);

      if (host.m_renderer)
         if (auto ph = editable->GetIRenderable(); ph)
            ph->RenderSetup(host.m_renderer.get());
   } while (preparation.partIndex < parts.size() && SDL_GetTicksNS() / 1000 - batchStart < preparationBatchQuantumUsec);
}

void GameSession::StartScript(Player &host)
{
   PLOGI << "Starting script"; // For profiling
   host.m_loadProgress->SetProgress("Starting Game Scripts..."s, host.m_loadProgress->GetProgress() + progressVisualLength);

   // Setup script interpreter and run the main script
   CComObject<ScriptInterpreter>::CreateInstance(&m_scriptInterpreter);
   m_scriptInterpreter->AddRef();
   m_scriptInterpreter->SetScriptErrorHandler([this, &host](ScriptInterpreter::ErrorType type, int line, int column, const string &description, const vector<string> &stackDump)
      { host.OnScriptError(type, line, column, description, stackDump); });
   m_scriptInterpreter->SetHeadlessMode(host.IsHeadlessSim());
   m_scriptInterpreter->Start(host.m_ptable);
   if (host.m_headlessRuntime != nullptr)
   {
      CComObject<HeadlessSimScriptBridge>* bridge = nullptr;
      CComObject<HeadlessSimScriptBridge>::CreateInstance(&bridge);
      bridge->SetRuntime(host.m_headlessRuntime);
      bridge->AddRef();
      m_scriptInterpreter->AddItem(L"VPXSim", bridge->GetIDispatch(), false);
      bridge->Release();
   }
   if (host.m_headlessRuntime != nullptr && host.m_headlessRuntime->GetScriptTimeoutUs() > 0)
      m_scriptInterpreter->StartHangWatch([this, &host]() { return host.IsPlaying(); }, host.m_headlessRuntime->GetScriptTimeoutUs());
   m_scriptInterpreter->Evaluate(host.m_pluginAPI.ApplyScriptCOMObjectOverrides(host.m_ptable->GetScript()), false);
   if (host.m_headlessRuntime != nullptr && host.m_headlessRuntime->WasScriptTimeout())
      return;

   // Fire Init event for table object itself and all table parts, also fire Animate event of parts having it, since initial setup is considered as the initial animation event
   host.m_ptable->FireVoidEvent(DISPID_GameEvents_Init);
   for (auto editable : host.m_ptable->GetParts())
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
   host.m_pluginManager.ProcessAsyncCallbacks();
   host.m_ptable->FireOptionEvent(PinTable::OptionEventType::Initialized);

   if (m_detectScriptHang && !host.IsHeadlessSim())
      m_scriptInterpreter->StartHangWatch([this, &host]() { return host.IsPlaying(); });
}

void GameSession::CompleteSession(Player &host)
{
   // Suspend play if started
   host.SetPlayState(false);

   // Cabinet autofit again, as the script may change what is visible and taken into account (e.g. a VR cabinet model)
   if (!host.IsHeadlessSim())
   {
      host.PerformAutoFit(host.m_ptable->GetSettings().GetPlayer_CabinetAutofitMode(), host.m_ptable->GetSettings().GetPlayer_CabinetAutofitPos());
      host.m_renderer->InvalidateLayout();

      // Initialize stereo rendering
      host.m_renderer->UpdateStereoShaderState();
   }
   // Signal plugins that a game session is starting (the only thing not fully initialized is the physics)
   host.m_pluginAPI.OnGameStart();

   // Update the play statistics of the frontend info file along the table (see docs/FileLayout.md)
   m_trackTableSessionStats = !host.IsEditorMode() && (host.m_playMode != Player::PlayMode::CaptureAttract) && (host.m_playMode != Player::PlayMode::HeadlessSim) && (host.m_playMode != Player::PlayMode::Frontend);
   m_tableSessionPlayTime = 0;
   m_tableSessionStartTime = (m_trackTableSessionStats && host.m_playing) ? SDL_GetTicksNS() / 1000 : 0;
   if (m_trackTableSessionStats)
      host.m_ptable->UpdateInfoFileOnGameStart();
}

void GameSession::ShutdownTableSession(Player& host)
{
   // Dump the session's worst frames (when enabled) before the profiler is reset by the next session's
   // InitFPS: without this, sessions ending through an in-place table transition would lose the capture,
   // as the player teardown is the only other dump site and the player may survive many table transitions
   host.m_logicProfiler.LogWorstFrame();
   if (&host.m_logicProfiler != host.m_renderProfiler)
      host.m_renderProfiler->LogWorstFrame();

   // Update the play statistics of the frontend info file along the table (see docs/FileLayout.md)
   if (m_trackTableSessionStats)
   {
      if (m_tableSessionStartTime != 0)
      {
         m_tableSessionPlayTime += SDL_GetTicksNS() / 1000 - m_tableSessionStartTime;
         m_tableSessionStartTime = 0;
      }
      m_trackTableSessionStats = false;
      host.m_ptable->UpdateInfoFileOnGameEnd(static_cast<uint32_t>(m_tableSessionPlayTime / 1000000ull));
      m_tableSessionPlayTime = 0;
   }

   // Signal plugins that the game session is ended
   host.m_pluginAPI.OnGameEnd();

   // signal the script that the game is now exited to allow any cleanup
   if (!host.IsEditorMode())
   {
      host.m_ptable->FireVoidEvent(DISPID_GameEvents_Exit);
   }

   if (m_scriptInterpreter)
   {
      m_scriptInterpreter->Stop(host.m_ptable);
      if (host.m_headlessRuntime != nullptr)
         m_scriptInterpreter->RemoveItem(L"VPXSim");
      ULONG refCount = m_scriptInterpreter->Release();
      assert(refCount == 0); // Script objects are expected to be released at this point
      m_scriptInterpreter = nullptr;
   }

   // Save modified settings if any
   // Save modified settings if any (headless simulation is side-effect free and never writes settings)
   if (host.m_playMode == Player::PlayMode::CaptureAttract || host.IsHeadlessSim())
      host.m_ptable->GetSettings().SetModified(false);
   if (!host.IsHeadlessSim())
      host.m_ptable->GetSettings().Save();

   // Save the used textures for the next plays (once the editor was opened, they were saved just before it, see SaveUsedTextures)
   if (!host.IsHeadlessSim() && !(host.m_liveUI && host.m_liveUI->m_editorUI.WasOpened()))
      host.SaveUsedTextures();

   // Stop all sounds started during the session (on the default device, mirrored audio is stopped with the master)
   if (host.m_audioPlayer)
   {
      host.m_audioPlayer->ReleaseAllSounds();
      host.m_audioPlayer->PauseMusic();
   }
   host.m_pauseMusicRefCount = 0;
   if (host.m_audioLaneMixer)
      host.m_audioLaneMixer->ClearLanes();

   delete m_physics;
   m_physics = nullptr;

   // Release all per session runtime state
   m_pauseTimeTarget = 0;
   m_step = false;
   m_timers.DiscardPendingChanges();
   m_pactiveball = nullptr;
   m_pactiveballDebug = nullptr;
   m_vballDelete.clear();
   if (host.m_liveUI)
      host.m_liveUI->m_ballControl.EndBallDrag();

   if (!host.IsHeadlessSim())
   {
      for (auto probe : host.m_ptable->m_vrenderprobe)
         probe->RenderRelease();
      for (auto editable : host.m_ptable->GetParts())
         if (auto ph = editable->GetIRenderable(); ph)
            ph->RenderRelease();
   }
   for (auto editable : host.m_ptable->GetParts())
      m_timers.TimerRelease(editable);
   m_timers.Clear();
   // Runtime balls are session objects: drop them from the table so that a new session on this table (e.g. getting back from a play test) starts clean
   for (Ball *const ball : m_vball)
      if (ball->m_runtimeBall && FindIndexOf(host.m_ptable->GetParts(), static_cast<IEditable *>(ball)) != -1)
         host.m_ptable->RemovePart(ball);
   m_vball.clear();

   if (m_implicitPlayfieldMesh)
   {
      if (FindIndexOf(host.m_ptable->GetParts(), (IEditable *)m_implicitPlayfieldMesh) != -1)
         host.m_ptable->RemovePart(m_implicitPlayfieldMesh);
      m_implicitPlayfieldMesh = nullptr;
   }

   if (m_implicitVRBackglass)
   {
      if (FindIndexOf(host.m_ptable->GetParts(), (IEditable *)m_implicitVRBackglass) != -1)
         host.m_ptable->RemovePart(m_implicitVRBackglass);
      m_implicitVRBackglass = nullptr;
   }

   if (host.m_renderer)
   {
      host.m_renderer->m_renderDevice->m_DMDShader->SetTextureNull(ShaderUniform::tex_dmd);
      if (m_dmdFrame)
      {
         host.m_renderer->m_renderDevice->m_texMan.UnloadTexture(m_dmdFrame.get());
         m_dmdFrame = nullptr;
      }
   }
   m_dmdSize = int2(0, 0);
   m_dmdFrameId = 0;

#ifdef __EMSCRIPTEN__
   MAIN_THREAD_EM_ASM({ if (Module.onTableClosed) Module.onTableClosed(); });
#endif
}
