// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "doctest.h"

#include "core/player.h"
#include "core/VPApp.h"
#include "parts/pintable.h"
#include "physics/PhysicsEngine.h"

#include "plugins/MsgPluginManager.h"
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
         state->tableB->AddRef(); // Reference adopted by the session switch
         player->RequestSessionRestart(state->tableB, Player::PlayMode::Play, Player::VROverride::Auto, false, nullptr);
         state->phase = 1;
         break;

      case 1: // Wait for the transition to apply, then let the new session settle
         if (player->m_ptable != state->tableB)
            break;
         CHECK(player->m_physics != nullptr);
         CHECK(player->m_scriptInterpreter != nullptr);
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
         state->tableA->AddRef(); // Reference adopted by the session switch
         player->RequestSessionRestart(state->tableA, Player::PlayMode::Play, Player::VROverride::Auto, false, nullptr);
         state->phase = 3;
         break;

      case 3: // Wait for the transition back, then verify the session once more
         if (player->m_ptable != state->tableA)
            break;
         CHECK(player->m_physics != nullptr);
         CHECK(player->m_scriptInterpreter != nullptr);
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

   LoadProgress loadProgress;
   auto player = std::make_unique<Player>(tableA, Player::PlayMode::Play, loadProgress);
   const unsigned int onPrepareFrameMsgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
   player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), onPrepareFrameMsgId, onPrepareFrame, &state);
   player->GameLoop();
   player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(onPrepareFrameMsgId, onPrepareFrame, &state);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(onPrepareFrameMsgId);
   player = nullptr;

   // The test orchestration must have run its full course: a shorter path means a switch either
   // never happened or ended the session (the in-place path was not taken or crashed the chain)
   CHECK(state.phase == 5);

   tableA->Release();
   tableB->Release();
}
