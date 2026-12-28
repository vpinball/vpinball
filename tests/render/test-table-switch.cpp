// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "doctest.h"

#include "core/player.h"
#include "core/VPApp.h"
#include "parts/pintable.h"
#include "physics/PhysicsEngine.h"

#include "plugins/MsgPluginManager.h"
#include "renderer/Renderer.h"
#include "ui/live/LiveUI.h"
using namespace MsgPI;

// In-place table switching across unrelated tables: playing a first table, the session is switched
// to a second one (a distinct instance, so not a base/live-copy pair: the full preparation path runs),
// then back to the first one. The player object and its render device must survive both switches (in the
// test harness nothing would recreate them, so the loop continuing at all already proves the in-place
// path), with the session state consistently reinitialized: physics and script restarted, game time reset.

namespace
{

struct SwitchTestState
{
   PinTable* tableA = nullptr;
   PinTable* tableB = nullptr;
   int phase = 0; // 0: settling on A, 1: switching to B, 2: settling on B, 3: switching back to A, 4: verifying back on A, 5: done
   uint64_t phaseFrame = 0;
   uint32_t timeAfterSwitch = 0;
   bool sawTimeAdvance = false;
};

int MSGPIAPI NullAncillaryRender(VPXRenderContext2D*, void*) { return 0; }

bool HasFrontendAncillaryRenderer(const Player* player)
{
   const auto& renderers = player->m_ancillaryWndRenderers[VPXWindowId::VPXWINDOW_Backglass];
   return std::ranges::any_of(renderers, [](const AncillaryRendererDef& renderer) { return strcmp(renderer.id, "VPX.Frontend") == 0; });
}

} // namespace

TEST_CASE("In-place table switch across unrelated tables [render]")
{
   ResetVPX();

   // Pin Vulkan: this test validates session logic, not rendering backends, and the Debug_BGFX Direct3D12 path loads
   // the D3D12 debug layer, whose tiny-stack internal sync thread overflows during the texture upload burst (the ensuing
   // crash cascade makes the test crash and hang in unrelated-looking ways on NVIDIA machines). Vulkan/D3D11 are unaffected.
#if defined(ENABLE_BGFX) // The backend setting only exists with BGFX
   g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Vulkan"s, false);
#endif

   // Two unrelated tables: distinct instances of the same file, so unrelated in the object sense
   // (not a base/live-copy pair), exercising the full preparation path of the transition
   CComObject<PinTable>* tableA;
   CComObject<PinTable>::CreateInstance(&tableA);
   tableA->AddRef(); // Reference owned by the test
   TestFileFeedback feedbackA;
   CHECK(SUCCEEDED(tableA->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedbackA)));

   CComObject<PinTable>* tableB;
   CComObject<PinTable>::CreateInstance(&tableB);
   tableB->AddRef(); // Reference owned by the test
   TestFileFeedback feedbackB;
   CHECK(SUCCEEDED(tableB->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedbackB)));

   // Table overrides must be re-evaluated by each in-place session instead of surviving in player runtime caches
   // Contextual placeholder, redefined with its UI metadata when the ancillary renderer is collected
   const auto testPriorityProp
      = Settings::GetRegistry().Register(std::make_unique<VPX::Properties::IntPropertyDef>("ScoreView"s, "Priority.VPX.SwitchTest"s, "Switch Test"s, ""s, true, 0, 100, 0));
   tableA->GetSettings().Set(testPriorityProp, 20, true);
   tableB->GetSettings().Set(testPriorityProp, 80, true);
   tableA->GetSettings().SetPlayer_MusicVolume(20, true);
   tableA->GetSettings().SetPlayer_SoundVolume(40, true);
   tableA->GetSettings().SetPlayer_SyncMode(static_cast<int>(VideoSyncMode::VSM_FRAME_PACING), true);
   tableA->GetSettings().SetPlayer_MaxFramerate(0.f, true);
   tableA->GetSettings().SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_EMBEDDED, true);
   tableA->GetSettings().SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 320, true);
   tableA->GetSettings().SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, 220, true);
   tableA->GetSettings().SetPlayer_OverrideTableEmissionScale(false, true);
   tableB->GetSettings().SetPlayer_MusicVolume(70, true);
   tableB->GetSettings().SetPlayer_OverrideTableEmissionScale(true, true);
   tableB->GetSettings().SetPlayer_DynamicDayNight(false, true);
   tableB->GetSettings().SetPlayer_EmissionScale(0.3f, true);
   tableB->GetSettings().SetPlayer_SoundVolume(90, true);
   tableB->GetSettings().SetPlayer_SyncMode(static_cast<int>(VideoSyncMode::VSM_NONE), true);
   tableB->GetSettings().SetPlayer_MaxFramerate(60.f, true);
   tableB->GetSettings().SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_EMBEDDED, true);
   tableB->GetSettings().SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 360, true);
   tableB->GetSettings().SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, 240, true);

   SwitchTestState state;
   state.tableA = tableA;
   state.tableB = tableB;

   msgpi_msg_callback onPrepareFrame = [](const unsigned int msgId, void* context, void* msgData)
   {
      SwitchTestState* state = reinterpret_cast<SwitchTestState*>(context);
      Player* const player = g_pplayer;
      const uint64_t frame = player->m_overall_frames;

      // Bound the whole test to keep it from stalling if a transition never applies
      if (frame > 3000)
      {
         MESSAGE("Timed out waiting for the table switches, phase ", state->phase);
         player->SetCloseState(Player::CS_STOP_PLAY);
         state->phase = 5;
         return;
      }

      switch (state->phase)
      {
      case 0: // Let the first session settle, then switch to the second table
         if (frame < 30)
            break;
         CHECK(player->m_ptable == state->tableA);
         CHECK(player->GetAncillaryRendererPriority(VPXWindowId::VPXWINDOW_ScoreView, "VPX.SwitchTest"s) == 20);
         CHECK(player->m_backglassVolume == doctest::Approx(0.2f));
         CHECK(player->m_playfieldVolume == doctest::Approx(0.4f));
         state->tableB->AddRef(); // Reference adopted by the session switch
         player->RequestSessionRestart(state->tableB, Player::PlayMode::Play, Player::VROverride::Auto, false, nullptr);
         state->phase = 1;
         break;

      case 1: // Wait for the transition to apply, then let the new session settle
         if (player->m_ptable != state->tableB)
            break;
         CHECK(player->m_physics != nullptr);
         CHECK(player->m_scriptInterpreter != nullptr);
         CHECK(player->GetVideoSyncMode() == VideoSyncMode::VSM_NONE);
         CHECK(player->GetTargetRefreshRate() == doctest::Approx(60.f));
         CHECK(player->GetAncillaryRendererPriority(VPXWindowId::VPXWINDOW_ScoreView, "VPX.SwitchTest"s) == 80);
         CHECK(player->m_backglassVolume == doctest::Approx(0.7f));
         CHECK(player->m_playfieldVolume == doctest::Approx(0.9f));
         CHECK(player->m_renderer->m_sceneLighting.GetMode() == Renderer::SceneLighting::Mode::User);
         CHECK(player->m_renderer->m_sceneLighting.GetGlobalEmissionScale() == doctest::Approx(0.3f));
         CHECK(player->m_backglassOutput.GetWidth() == 360);
         CHECK(player->m_backglassOutput.GetHeight() == 240);
         state->timeAfterSwitch = player->m_time_msec;
         state->phaseFrame = frame;
         state->phase = 2;
         break;

      case 2: // The new session must advance its game time, then switch back to the first table
         if (player->m_time_msec > state->timeAfterSwitch)
            state->sawTimeAdvance = true;
         if (frame < state->phaseFrame + 30)
            break;
         CHECK(state->sawTimeAdvance);
         player->SetAncillaryRendererPriority(VPXWindowId::VPXWINDOW_ScoreView, "VPX.SwitchTest"s, 42);
         state->tableA->AddRef(); // Reference adopted by the session switch
         player->RequestSessionRestart(state->tableA, Player::PlayMode::Play, Player::VROverride::Auto, false, nullptr);
         state->phase = 3;
         break;

      case 3: // Wait for the transition back, then verify the session once more
         if (player->m_ptable != state->tableA)
            break;
         CHECK(player->m_physics != nullptr);
         CHECK(player->m_scriptInterpreter != nullptr);
         CHECK(player->GetVideoSyncMode() == VideoSyncMode::VSM_FRAME_PACING);
         CHECK(player->GetTargetRefreshRate() == doctest::Approx(player->m_playfieldWnd->GetRefreshRate()));
         CHECK(player->GetAncillaryRendererPriority(VPXWindowId::VPXWINDOW_ScoreView, "VPX.SwitchTest"s) == 20);
         CHECK(player->m_backglassVolume == doctest::Approx(0.2f));
         CHECK(player->m_playfieldVolume == doctest::Approx(0.4f));
         CHECK(player->m_renderer->m_sceneLighting.GetMode() == Renderer::SceneLighting::Mode::Table);
         CHECK(player->m_backglassOutput.GetWidth() == 320);
         CHECK(player->m_backglassOutput.GetHeight() == 220);
         state->timeAfterSwitch = player->m_time_msec;
         state->phaseFrame = frame;
         state->sawTimeAdvance = false;
         state->phase = 4;
         break;

      case 4: // The restored session must advance its game time, then end the test
         if (player->m_time_msec > state->timeAfterSwitch)
            state->sawTimeAdvance = true;
         if (frame < state->phaseFrame + 30)
            break;
         CHECK(state->sawTimeAdvance);
         state->phase = 5;
         player->SetCloseState(Player::CS_STOP_PLAY);
         break;

      default: break;
      }
   };

   msgpi_msg_callback onGetAuxRenderer = [](const unsigned int msgId, void* context, void* msgData)
   {
      auto* msg = static_cast<GetAncillaryRendererMsg*>(msgData);
      if (msg->window != VPXWindowId::VPXWINDOW_ScoreView)
         return;
      static AncillaryRendererDef renderer { "VPX.SwitchTest", "Switch Test", "In-place table switch test renderer", nullptr, &NullAncillaryRender };
      if (msg->count < msg->maxEntryCount)
         msg->entries[msg->count] = renderer;
      msg->count++;
   };

   LoadProgress loadProgress;
   auto player = std::make_unique<Player>(tableA, Player::PlayMode::Play, loadProgress);
   const unsigned int onPrepareFrameMsgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
   const unsigned int getAuxRendererMsgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER);
   const unsigned int auxRendererChgMsgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_AUX_RENDERER_CHG);
   player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), onPrepareFrameMsgId, onPrepareFrame, &state);
   player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), getAuxRendererMsgId, onGetAuxRenderer, nullptr);
   player->m_pluginManager.GetMsgAPI().BroadcastMsg(player->m_pluginAPI.GetVPXEndPointId(), auxRendererChgMsgId, nullptr);
   player->GameLoop();
   player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(onPrepareFrameMsgId, onPrepareFrame, &state);
   player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(getAuxRendererMsgId, onGetAuxRenderer, nullptr);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(onPrepareFrameMsgId);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(getAuxRendererMsgId);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(auxRendererChgMsgId);
   player = nullptr;

   // The test orchestration must have run its full course: a shorter path means a switch either
   // never happened or ended the session (the in-place path was not taken or crashed the chain)
   CHECK(state.phase == 5);

   tableA->Release();
   tableB->Release();
}

TEST_CASE("In-place table switch inside a live-copy chain preserves scene lighting state [render]")
{
   ResetVPX();

#if defined(ENABLE_BGFX)
   g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Vulkan"s, false);
#endif

   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef(); // Reference owned by the test
   TestFileFeedback feedback;
   CHECK(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedback)));
   table->GetSettings().SetPlayer_OverrideTableEmissionScale(false, true);

   struct LiveCopySwitchState
   {
      PinTable* table = nullptr;
      PinTable* liveTable = nullptr;
      int phase = 0; // 0: settling on the base table, 1: switching back to it, 2: verifying it, 3: done
   } state;
   state.table = table;

   msgpi_msg_callback onPrepareFrame = [](const unsigned int msgId, void* context, void* msgData)
   {
      LiveCopySwitchState* state = reinterpret_cast<LiveCopySwitchState*>(context);
      Player* const player = g_pplayer;
      const uint64_t frame = player->m_overall_frames;

      if (frame > 1000)
      {
         CHECK(false); // Timed out waiting for the table switches
         player->SetCloseState(Player::CS_STOP_PLAY);
         state->phase = 3;
         return;
      }

      switch (state->phase)
      {
      case 0: // Apply unsaved live lighting adjustments, then switch to the playtest copy
         if (frame < 30)
            break;
         CHECK(player->m_renderer->m_sceneLighting.GetMode() == Renderer::SceneLighting::Mode::Table);
         player->m_renderer->m_sceneLighting.SetMode(Renderer::SceneLighting::Mode::User);
         player->m_renderer->m_sceneLighting.SetUserLightLevel(0.42f);
         state->liveTable = state->table->CopyForPlay();
         player->SetTable(state->liveTable, Player::TableTransition::Replace);
         state->phase = 1;
         break;

      case 1: // The live copy must retain the unsaved adjustments, then switch back to its base table
         if (player->m_ptable != state->liveTable)
            break;
         CHECK(player->m_renderer->m_sceneLighting.GetMode() == Renderer::SceneLighting::Mode::User);
         CHECK(player->m_renderer->m_sceneLighting.GetUserLightLevel() == doctest::Approx(0.42f));
         CHECK(player->m_renderer->m_sceneLighting.GetGlobalEmissionScale() == doctest::Approx(0.42f));
         state->table->AddRef(); // Reference adopted by the session switch
         player->SetTable(state->table, Player::TableTransition::Replace);
         state->phase = 2;
         break;

      case 2: // Returning to the base table is the other half of the same live-copy chain
         if (player->m_ptable != state->table)
            break;
         CHECK(player->m_renderer->m_sceneLighting.GetMode() == Renderer::SceneLighting::Mode::User);
         CHECK(player->m_renderer->m_sceneLighting.GetUserLightLevel() == doctest::Approx(0.42f));
         CHECK(player->m_renderer->m_sceneLighting.GetGlobalEmissionScale() == doctest::Approx(0.42f));
         state->phase = 3;
         player->SetCloseState(Player::CS_STOP_PLAY);
         break;

      default: break;
      }
   };

   LoadProgress loadProgress;
   auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
   const unsigned int onPrepareFrameMsgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
   player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), onPrepareFrameMsgId, onPrepareFrame, &state);
   player->GameLoop();
   player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(onPrepareFrameMsgId, onPrepareFrame, &state);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(onPrepareFrameMsgId);
   player = nullptr;

   CHECK(state.phase == 3);
   table->Release();
}

namespace
{

struct EditorOrientationState
{
   PinTable* table = nullptr;
   int phase = 0; // 0: editing the first table, 1: switching to the second one, 2: editing it, 3: done
   uint64_t phaseFrame = 0;
};

} // namespace

// The view setup of a table holds the rotation needed by the display of its author: it must not turn the editor
TEST_CASE("The editor follows the display orientation and not the edited table [render]")
{
   ResetVPX();
#if defined(ENABLE_BGFX) // The backend setting only exists with BGFX
   g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Vulkan"s, false);
#endif

   Settings& appSettings = g_settingsService.GetAppSettings();
   appSettings.SetPlayer_BGSet(1, false); // Cabinet, on a portrait display
   appSettings.SetWindow_Width(VPXWindowId::VPXWINDOW_Playfield, 360, false);
   appSettings.SetWindow_Height(VPXWindowId::VPXWINDOW_Playfield, 640, false);

   CComObject<PinTable>* tables[2];
   for (CComObject<PinTable>*& table : tables)
   {
      CComObject<PinTable>::CreateInstance(&table);
      table->AddRef(); // Reference owned by the test
      TestFileFeedback feedback;
      CHECK(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedback)));
   }
   ViewSetup& landscapeSetup = tables[1]->GetViewSetup(ViewSetupID::Cabinet);
   landscapeSetup.mMode = ViewLayoutMode::Legacy;
   landscapeSetup.mViewportRotation = 270.f;
   EditorOrientationState state;
   state.table = tables[1];

   msgpi_msg_callback onPrepareFrame = [](const unsigned int msgId, void* context, void* msgData)
   {
      EditorOrientationState* state = static_cast<EditorOrientationState*>(context);
      Player* const player = g_pplayer;
      const uint64_t frame = player->m_overall_frames;
      if (frame > 3000)
         player->SetCloseState(Player::CS_STOP_PLAY);
      switch (state->phase)
      {
      case 0:
         if (frame < 10)
            break;
         CHECK(player->m_liveUI->IsEditorUIOpened());
         CHECK(player->m_liveUI->GetUIOrientation() == 0);
         state->table->AddRef(); // Reference adopted by the session switch
         player->RequestSessionRestart(state->table, Player::PlayMode::FullEdit, Player::VROverride::Auto, false, nullptr);
         state->phase = 1;
         break;

      case 1:
         if (player->m_ptable != state->table)
            break;
         state->phaseFrame = frame;
         state->phase = 2;
         break;

      case 2:
         if (frame < state->phaseFrame + 10)
            break;
         CHECK(player->m_liveUI->IsEditorUIOpened());
         CHECK(player->m_liveUI->GetUIOrientation() == 0);
         // The view of the table itself still has its rotation, when it covers the window
         player->m_renderer->GetPrimaryView()->SetRenderScene(true);
         CHECK(player->m_renderer->GetPrimaryView()->GetOutputOrientation() == 3);
         state->phase = 3;
         player->SetCloseState(Player::CS_STOP_PLAY);
         break;

      default: break;
      }
   };

   LoadProgress loadProgress;
   auto player = std::make_unique<Player>(tables[0], Player::PlayMode::FullEdit, loadProgress);
   const unsigned int onPrepareFrameMsgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
   player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), onPrepareFrameMsgId, onPrepareFrame, &state);
   player->GameLoop();
   player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(onPrepareFrameMsgId, onPrepareFrame, &state);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(onPrepareFrameMsgId);
   player = nullptr;
   CHECK(state.phase == 3);

   for (CComObject<PinTable>* table : tables)
      table->Release();
}

TEST_CASE("Frontend ancillary renderer is dropped outside frontend sessions [render]")
{
   ResetVPX();

#if defined(ENABLE_BGFX)
   g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Vulkan"s, false);
#endif

   CComObject<PinTable>* frontendTable;
   CComObject<PinTable>::CreateInstance(&frontendTable);
   frontendTable->AddRef(); // Reference owned by the test
   frontendTable->m_title = "Visual Pinball"s;
   frontendTable->GetSettings().SetIniPath(std::filesystem::path());
   // Identical backglass window settings in the frontend and played table: transitions must reuse the OS window as-is
   frontendTable->GetSettings().SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_WINDOW, true);
   frontendTable->GetSettings().SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 320, true);
   frontendTable->GetSettings().SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, 240, true);
   frontendTable->GetSettings().SetWindow_WndX(VPXWindowId::VPXWINDOW_Backglass, 64, true);
   frontendTable->GetSettings().SetWindow_WndY(VPXWindowId::VPXWINDOW_Backglass, 48, true);

   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef(); // Reference owned by the test
   TestFileFeedback feedback;
   CHECK(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedback)));
   table->GetSettings().SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_WINDOW, true);
   table->GetSettings().SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 320, true);
   table->GetSettings().SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, 240, true);
   table->GetSettings().SetWindow_WndX(VPXWindowId::VPXWINDOW_Backglass, 64, true);
   table->GetSettings().SetWindow_WndY(VPXWindowId::VPXWINDOW_Backglass, 48, true);

   struct FrontendSwitchState
   {
      PinTable* frontendTable = nullptr;
      PinTable* table = nullptr;
      VPX::Window* backglassWindow = nullptr;
      SDL_Window* backglassCoreWindow = nullptr;
      uint64_t backglassRevision = 0;
      int phase = 0; // 0: waiting for the frontend renderer, 1: switching to play, 2: switching back to the frontend, 3: done, 4: timed out
   } state;
   state.frontendTable = frontendTable;
   state.table = table;

   msgpi_msg_callback onPrepareFrame = [](const unsigned int msgId, void* context, void* msgData)
   {
      const auto checkBackglassReused = [](const Player* player, const FrontendSwitchState* state)
      {
         VPX::Window* const outputWindow = player->m_backglassOutput.GetWindow();
         CHECK(outputWindow == state->backglassWindow);
         if (outputWindow != nullptr)
            CHECK(outputWindow->GetCore() == state->backglassCoreWindow);
         CHECK(state->backglassWindow->GetConfigurationRevision() == state->backglassRevision);
      };
      FrontendSwitchState* state = reinterpret_cast<FrontendSwitchState*>(context);
      Player* const player = g_pplayer;
      const uint64_t frame = player->m_overall_frames;
      const bool hasFrontendRenderer = HasFrontendAncillaryRenderer(player);

      if (frame > 3000)
      {
         MESSAGE("Timed out waiting for the frontend session switches, phase ", state->phase);
         state->phase = 4;
      }

      switch (state->phase)
      {
      case 0: // The frontend renderer is registered once the frontend UI has run, then launch the table
         if (!hasFrontendRenderer)
            break;
         CHECK(player->m_ptable == state->frontendTable);
         CHECK(player->m_playMode == Player::PlayMode::Frontend);
         CHECK(player->m_backglassOutput.GetMode() == VPX::RenderOutput::OM_WINDOW);
         state->backglassWindow = player->m_backglassOutput.GetWindow();
         CHECK(state->backglassWindow != nullptr);
         if (state->backglassWindow == nullptr)
         {
            state->phase = 4;
            break;
         }
         state->backglassCoreWindow = state->backglassWindow->GetCore();
         state->backglassRevision = state->backglassWindow->GetConfigurationRevision();
         state->table->AddRef(); // Reference adopted by the session switch
         player->RequestSessionRestart(state->table, Player::PlayMode::Play, Player::VROverride::Auto, false, nullptr);
         state->phase = 1;
         break;

      case 1: // The play session must not keep the frozen frontend media over the table backglass
         if (player->m_ptable != state->table)
            break;
         CHECK(player->m_playMode == Player::PlayMode::Play);
         CHECK_FALSE(hasFrontendRenderer);
         checkBackglassReused(player, state);
         state->phase = 2;
         player->SetCloseState(Player::CS_STOP_PLAY);
         break;

      case 2: // Leaving the play session returns to the frontend, whose media renderer is active again
         if (player->m_ptable != state->frontendTable || !hasFrontendRenderer)
            break;
         CHECK(player->m_playMode == Player::PlayMode::Frontend);
         checkBackglassReused(player, state);
         state->phase = 3;
         player->SetCloseState(Player::CS_STOP_PLAY);
         break;

      case 4: // Timed out: leave the session chain (closing a play session first returns to the frontend)
         player->SetCloseState(Player::CS_STOP_PLAY);
         break;

      default: break;
      }
   };

   LoadProgress loadProgress;
   auto player = std::make_unique<Player>(frontendTable, Player::PlayMode::Frontend, loadProgress);
   const unsigned int onPrepareFrameMsgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
   player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), onPrepareFrameMsgId, onPrepareFrame, &state);
   player->GameLoop();
   player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(onPrepareFrameMsgId, onPrepareFrame, &state);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(onPrepareFrameMsgId);
   player = nullptr;

   CHECK(state.phase == 3);

   frontendTable->Release();
   table->Release();
}
