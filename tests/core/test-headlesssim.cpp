// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/HeadlessSim.h"
#include "core/HeadlessSimSpec.h"
#include "core/editablereg.h"
#include "core/player.h"
#include "parts/ball.h"
#include "parts/light.h"
#include "parts/timer.h"
#include "physics/PhysicsEngine.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <nlohmann/json.hpp>

#include "doctest.h"

using nlohmann::ordered_json;

namespace
{

struct HeadlessSimResult
{
   int exitCode = 0;
   std::vector<ordered_json> events;
   string text;

   const ordered_json* FindEvent(const string& name) const
   {
      for (const ordered_json& event : events)
         if (event.contains("event") && event["event"] == name)
            return &event;
      return nullptr;
   }

   std::vector<const ordered_json*> FindEvents(const string& name) const
   {
      std::vector<const ordered_json*> found;
      for (const ordered_json& event : events)
         if (event.contains("event") && event["event"] == name)
            found.push_back(&event);
      return found;
   }
};

HeadlessSimResult RunHeadless(PinTable* table, HeadlessSimSpec spec)
{
   static int counter = 0;
   const std::filesystem::path output = GetTestTmpDir() / ("headlesssim-" + std::to_string(counter++) + ".jsonl");
   std::error_code ec;
   std::filesystem::remove(output, ec);
   spec.output = output;
   HeadlessSimResult result;
   result.exitCode = HeadlessSim(spec).Run(table);
   std::ifstream input(output, std::ios::binary);
   REQUIRE(input.is_open());
   string line;
   while (std::getline(input, line))
   {
      if (!line.empty() && line.back() == '\r')
         line.pop_back();
      if (line.rfind("VPXSIM ", 0) != 0)
         continue;
      const string jsonText = line.substr(7);
      result.text += jsonText;
      result.text += '\n';
      result.events.push_back(ordered_json::parse(jsonText));
   }
   std::filesystem::remove(output, ec);
   return result;
}

HeadlessSimSpec MakeBaseSpec()
{
   HeadlessSimSpec spec;
   spec.table = "headless-test.vpx";
   spec.simulation.durationMs = 30.0;
   spec.simulation.frameMs = 10.0;
   spec.simulation.scriptTimeoutMs = 1000.0;
   spec.sampling.everyMs = 10.0;
   spec.sampling.include = { "balls", "flippers", "lights", "script" };
   return spec;
}

} // namespace

TEST_CASE("HeadlessSim samples and snapshots preserve frame boundaries")
{
   ResetVPX();
   PinTable* const table = CreateTestTable();
   HeadlessSimSpec spec = MakeBaseSpec();
   Timer* const timer = static_cast<Timer*>(EditableRegistry::CreateAndInit(eItemTimer, table, 100.f, 100.f));
   REQUIRE(timer != nullptr);
   timer->SetName("FrameTick");
   timer->m_timerEnabled = true;
   timer->m_timerInterval = -1;
   table->AddPart(timer);
   timer->Release();
   table->SetScript("Sub FrameTick_Timer()\r\nVPXSim.Emit \"tick\", 1\r\nEnd Sub\r\n");
   spec.simulation.durationMs = 25;
   spec.sampling.everyMs = 4;
   HeadlessSimSpec::Action snapshot;
   snapshot.type = HeadlessSimSpec::ActionType::Snapshot;
   snapshot.atMs = 7;
   spec.actions.push_back(snapshot);
   const auto result = RunHeadless(table, spec);
   CHECK(result.exitCode == 0);
   table->Release();
   const auto ticks = result.FindEvents("marker");
   REQUIRE(ticks.size() == 3);
   CHECK(ticks[0]->at("tMs") == 10);
   CHECK(ticks[1]->at("tMs") == 20);
   CHECK(ticks[2]->at("tMs") == 25);
   const auto states = result.FindEvents("state");
   REQUIRE(states.size() == 9);
   const int expectedTimes[] = { 0, 4, 7, 8, 12, 16, 20, 24, 25 };
   const int expectedFrames[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3 };
   for (size_t i = 0; i < states.size(); ++i)
   {
      CHECK(states[i]->at("tMs") == expectedTimes[i]);
      CHECK(states[i]->at("frame") == expectedFrames[i]);
   }
   REQUIRE(result.FindEvent("done") != nullptr);
   CHECK(result.FindEvent("done")->at("frames") == states.back()->at("frame"));
}

TEST_CASE("HeadlessSim reports a limit when the final state exceeds the event cap")
{
   ResetVPX();
   PinTable* const table = CreateTestTable();
   HeadlessSimSpec spec = MakeBaseSpec();
   // start + ready + initial state + 199997 periodic samples fill the cap exactly.
   spec.simulation.durationMs = 199998;
   spec.simulation.frameMs = 1000;
   spec.sampling.everyMs = 1;
   spec.sampling.include = { "balls" };

   // Retain just the last flushed protocol line instead of parsing 200000 records.
   struct LastLine : std::stringbuf
   {
      std::string line;
      int sync() override
      {
         if (!view().empty())
            line = str();
         str("");
         return 0;
      }
   } output;
   struct RestoreStream
   {
      std::streambuf* original;
      ~RestoreStream() { std::cout.rdbuf(original); }
   };
   int code;
   {
      RestoreStream restore { std::cout.rdbuf(&output) };
      code = HeadlessSim(spec).Run(table);
   }
   table->Release();
   CHECK(code == 3);
   REQUIRE(output.line.starts_with("VPXSIM "));
   const auto done = ordered_json::parse(output.line.substr(7));
   CHECK(done.at("event") == "done");
   CHECK(done.at("reason") == "limit");
   CHECK(done.at("elapsedMs") == 199998);
   CHECK(done.at("events") == 200000);
}

TEST_CASE("HeadlessSim smoke session")
{
   ResetVPX();
   PinTable* const table = CreateTestTable();
   REQUIRE(table != nullptr);
   {
      LoadProgress loadProgress;
      auto player = std::make_unique<Player>(table, Player::PlayMode::HeadlessSim, loadProgress, Player::VROverride::ForceOff);

      CHECK(player->IsHeadlessSim());
      CHECK(player->IsPlaying());
      CHECK(player->m_renderer == nullptr);
      CHECK(player->m_playfieldWnd == nullptr);
      CHECK(player->m_liveUI == nullptr);
      CHECK(player->m_audioPlayer == nullptr);
      REQUIRE(player->m_physics != nullptr);
      CHECK(player->m_physics->IsStarted());
      CHECK(player->m_scriptInterpreter != nullptr);
      CHECK(player->m_physics->GetStartTime() == 0);

      Ball* const ball = player->CreateBall(0.f, 0.f, 25.f, 0.f, 0.f, 0.f, 25.f, 1.f);
      REQUIRE(ball != nullptr);
      CHECK(player->m_vball.size() == 1);
      CHECK(player->m_physics->GetBalls().size() == 1);

      for (int frame = 0; frame < 10; frame++)
         player->HeadlessStep(10.0);

      // 10 frames x 10 ms on the virtual clock: no wall-clock timestamps or SDL video are involved.
      CHECK(player->m_physics->GetStartTime() == 0);
      CHECK(player->m_physics->GetCurrentTime() == 100000);
      CHECK(player->m_physics->GetTimeSec() == doctest::Approx(0.100001).epsilon(0.001));
      CHECK(player->m_vball.size() == 1);
   }
   table->Release();
}

TEST_CASE("HeadlessSim actions, script bridge and state sampling")
{
   ResetVPX();
   PinTable* const table = CreateTestTable();
   table->SetScript("Function AddScore(a, b)\r\nAddScore = a + b\r\nEnd Function\r\n");

   HeadlessSimSpec spec = MakeBaseSpec();
   HeadlessSimSpec::Action eval;
   eval.type = HeadlessSimSpec::ActionType::ScriptEval;
   eval.atMs = 0.0;
   eval.code = "VPXSim.SetState \"boot\", 7";
   spec.actions.push_back(eval);

   HeadlessSimSpec::Action ball;
   ball.type = HeadlessSimSpec::ActionType::BallCreate;
   ball.atMs = 0.0;
   ball.x = 0.0;
   ball.y = 0.0;
   ball.z = 25.0;
   ball.radius = 25.0;
   ball.mass = 1.0;
   spec.actions.push_back(ball);

   HeadlessSimSpec::Action call;
   call.type = HeadlessSimSpec::ActionType::ScriptCall;
   call.atMs = 5.0;
   call.name = "AddScore";
   HeadlessSimSpec::ScriptArgument argA;
   argA.type = HeadlessSimSpec::ScriptArgument::Type::Number;
   argA.numberValue = 2.0;
   HeadlessSimSpec::ScriptArgument argB;
   argB.type = HeadlessSimSpec::ScriptArgument::Type::Number;
   argB.numberValue = 3.0;
   call.args.push_back(argA);
   call.args.push_back(argB);
   spec.actions.push_back(call);

   HeadlessSimSpec::Action emit;
   emit.type = HeadlessSimSpec::ActionType::ScriptEval;
   emit.atMs = 10.0;
   emit.code = "VPXSim.Emit \"hello\", \"world\"";
   spec.actions.push_back(emit);

   HeadlessSimSpec::Action snapshot;
   snapshot.type = HeadlessSimSpec::ActionType::Snapshot;
   snapshot.atMs = 20.0;
   snapshot.full = true;
   spec.actions.push_back(snapshot);

   HeadlessSimSpec::Action inputDown;
   inputDown.type = HeadlessSimSpec::ActionType::Input;
   inputDown.atMs = 5.0;
   inputDown.action = "LeftFlipper";
   inputDown.state = true;
   spec.actions.push_back(inputDown);
   HeadlessSimSpec::Action inputUp = inputDown;
   inputUp.atMs = 15.0;
   inputUp.state = false;
   spec.actions.push_back(inputUp);

   const HeadlessSimResult result = RunHeadless(table, spec);
   CHECK(result.exitCode == 0);
   REQUIRE(!result.events.empty());
   CHECK(result.events.front()["event"] == "start");
   CHECK(result.events.front()["protocol"] == "vpxsim/1");

   const ordered_json* const done = result.FindEvent("done");
   REQUIRE(done != nullptr);
   CHECK((*done)["reason"] == "duration");
   CHECK((*done)["exitCode"] == 0);
   CHECK((*done)["ballCount"] == 1);
   CHECK((*done)["scriptErrors"] == 0);

   const ordered_json* const marker = result.FindEvent("marker");
   REQUIRE(marker != nullptr);
   CHECK((*marker)["name"] == "hello");
   CHECK((*marker)["value"] == "world");

   const ordered_json* const callResult = result.FindEvent("action_result");
   REQUIRE(callResult != nullptr);
   CHECK((*callResult)["name"] == "AddScore");
   CHECK((*callResult)["result"] == "5");

   bool sawBootState = false;
   bool sawBallState = false;
   for (const ordered_json* const state : result.FindEvents("state"))
   {
      if (state->contains("script") && (*state)["script"].contains("boot") && (*state)["script"]["boot"] == "7")
         sawBootState = true;
      if (state->contains("balls") && !(*state)["balls"].empty())
         sawBallState = true;
   }
   CHECK(sawBootState);
   CHECK(sawBallState);
   CHECK(result.FindEvents("state").size() >= 3); // initial, periodic sample, explicit snapshot/final
   uint64_t expectedSeq = 0;
   for (const ordered_json& event : result.events)
   {
      REQUIRE(event.contains("seq"));
      CHECK(event["seq"].get<uint64_t>() == expectedSeq++);
   }
   int inputActions = 0;
   for (const ordered_json* const actionEvent : result.FindEvents("action"))
      if ((*actionEvent)["type"] == "input")
      {
         inputActions++;
         CHECK((*actionEvent)["success"] == true);
      }
   CHECK(inputActions == 2);
   table->Release();
}

TEST_CASE("HeadlessSim script abort, errors and timeout")
{
   SUBCASE("VPXSim.Abort stops with exit code 1")
   {
      ResetVPX();
      PinTable* const table = CreateTestTable();
      HeadlessSimSpec spec = MakeBaseSpec();
      spec.simulation.durationMs = 100.0;
      HeadlessSimSpec::Action action;
      action.type = HeadlessSimSpec::ActionType::ScriptEval;
      action.atMs = 0.0;
      action.code = "VPXSim.Abort \"manual stop\"";
      spec.actions.push_back(action);
      const HeadlessSimResult result = RunHeadless(table, spec);
      CHECK(result.exitCode == 1);
      const ordered_json* const done = result.FindEvent("done");
      REQUIRE(done != nullptr);
      CHECK((*done)["reason"] == "aborted");
      CHECK((*done)["abortReason"] == "manual stop");
      CHECK((*done)["aborted"] == true);
      table->Release();
   }

   SUBCASE("script errors stop only when stopOnScriptError is enabled")
   {
      ResetVPX();
      PinTable* const table = CreateTestTable();
      HeadlessSimSpec spec = MakeBaseSpec();
      HeadlessSimSpec::Action action;
      action.type = HeadlessSimSpec::ActionType::ScriptEval;
      action.atMs = 0.0;
      action.code = "Function Broken(\r\nEnd Function";
      spec.actions.push_back(action);
      const HeadlessSimResult result = RunHeadless(table, spec);
      CHECK(result.exitCode == 1);
      const ordered_json* const done = result.FindEvent("done");
      REQUIRE(done != nullptr);
      CHECK((*done)["reason"] == "script_error");
      CHECK((*done)["scriptErrors"].get<int>() >= 1);
      CHECK(result.FindEvent("script_error") != nullptr);
      table->Release();
   }

   SUBCASE("script errors continue when stopOnScriptError is disabled")
   {
      ResetVPX();
      PinTable* const table = CreateTestTable();
      HeadlessSimSpec spec = MakeBaseSpec();
      spec.simulation.stopOnScriptError = false;
      HeadlessSimSpec::Action action;
      action.type = HeadlessSimSpec::ActionType::ScriptEval;
      action.atMs = 0.0;
      action.code = "Function Broken(\r\nEnd Function";
      spec.actions.push_back(action);
      const HeadlessSimResult result = RunHeadless(table, spec);
      CHECK(result.exitCode == 0);
      const ordered_json* const done = result.FindEvent("done");
      REQUIRE(done != nullptr);
      CHECK((*done)["reason"] == "duration");
      CHECK((*done)["scriptErrors"].get<int>() >= 1);
      CHECK(result.FindEvent("script_error") != nullptr);
      table->Release();
   }

   SUBCASE("script timeout interrupts a hung script with exit code 3")
   {
      ResetVPX();
      PinTable* const table = CreateTestTable();
      table->SetScript("Sub Hang()\r\nOn Error Resume Next\r\nDo\r\nLoop\r\nEnd Sub\r\n");
      HeadlessSimSpec spec = MakeBaseSpec();
      spec.simulation.durationMs = 100.0;
      spec.simulation.scriptTimeoutMs = 100.0;
      HeadlessSimSpec::Action action;
      action.type = HeadlessSimSpec::ActionType::ScriptCall;
      action.atMs = 0.0;
      action.name = "Hang";
      spec.actions.push_back(action);
      const HeadlessSimResult result = RunHeadless(table, spec);
      CHECK(result.exitCode == 3);
      const ordered_json* const done = result.FindEvent("done");
      REQUIRE(done != nullptr);
      CHECK((*done)["reason"] == "timeout");
      CHECK(result.FindEvent("script_error") != nullptr);
      table->Release();
   }
}

TEST_CASE("HeadlessSim unknown input action fails cleanly")
{
   ResetVPX();
   PinTable* const table = CreateTestTable();
   HeadlessSimSpec spec = MakeBaseSpec();
   HeadlessSimSpec::Action action;
   action.type = HeadlessSimSpec::ActionType::Input;
   action.atMs = 0.0;
   action.action = "NoSuchInputAction";
   action.state = true;
   spec.actions.push_back(action);
   const HeadlessSimResult result = RunHeadless(table, spec);
   CHECK(result.exitCode == 1);
   const ordered_json* const done = result.FindEvent("done");
   REQUIRE(done != nullptr);
   CHECK((*done)["reason"] == "action_error");
   const ordered_json* const error = result.FindEvent("error");
   REQUIRE(error != nullptr);
   CHECK((*error)["message"].get<string>().find("unknown input action") != string::npos);
   table->Release();
}

TEST_CASE("HeadlessSim table loading and startup script timeout")
{
   SUBCASE("loads a table that has render probes")
   {
      ResetVPX();
      CComObject<PinTable>* table;
      CComObject<PinTable>::CreateInstance(&table);
      table->AddRef();
      VPXFileFeedback feedback;
      REQUIRE(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedback)));
      HeadlessSimSpec spec = MakeBaseSpec();
      spec.simulation.durationMs = 10.0;
      const HeadlessSimResult result = RunHeadless(table, spec);
      CHECK(result.exitCode == 0);
      const ordered_json* const done = result.FindEvent("done");
      REQUIRE(done != nullptr);
      CHECK((*done)["reason"] == "duration");
      table->Release();
   }

   SUBCASE("scriptTimeoutMs covers top-level table script execution")
   {
      ResetVPX();
      PinTable* const table = CreateTestTable();
      table->SetScript("Do While True\r\nLoop\r\n");
      HeadlessSimSpec spec = MakeBaseSpec();
      spec.simulation.durationMs = 100.0;
      spec.simulation.scriptTimeoutMs = 100.0;
      const HeadlessSimResult result = RunHeadless(table, spec);
      CHECK(result.exitCode == 3);
      const ordered_json* const done = result.FindEvent("done");
      REQUIRE(done != nullptr);
      CHECK((*done)["reason"] == "timeout");
      table->Release();
   }
}

TEST_CASE("HeadlessSim light runtime state and script.call errors")
{
   SUBCASE("light runtime values are initialized without RenderSetup")
   {
      ResetVPX();
      PinTable* const table = CreateTestTable();
      Light* const light = static_cast<Light*>(EditableRegistry::CreateAndInit(eItemLight, table, 100.f, 100.f));
      REQUIRE(light != nullptr);
      light->SetName("Light1");
      light->m_d.m_state = 1.0f;
      light->m_inPlayState = 1.0f;
      light->InitRuntimeState();
      table->AddPart(light);
      light->Release();
      HeadlessSimSpec spec = MakeBaseSpec();
      spec.sampling.include = { "lights" };
      const HeadlessSimResult result = RunHeadless(table, spec);
      CHECK(result.exitCode == 0);
      bool found = false;
      for (const ordered_json* const state : result.FindEvents("state"))
      {
         CHECK_FALSE(state->contains("balls"));
         CHECK_FALSE(state->contains("flippers"));
         CHECK_FALSE(state->contains("script"));
         if (!state->contains("lights"))
            continue;
         for (const auto& item : (*state)["lights"])
            if (item.value("name", "") == "Light1")
            {
               found = true;
               CHECK(item["state"].get<double>() == doctest::Approx(1.0));
               CHECK(std::isfinite(item["intensity"].get<double>()));
               CHECK(std::isfinite(item["filament"].get<double>()));
            }
      }
      CHECK(found);
      table->Release();
   }

   SUBCASE("script.call runtime errors continue when stopOnScriptError is disabled")
   {
      ResetVPX();
      PinTable* const table = CreateTestTable();
      table->SetScript("Sub Fail()\r\nErr.Raise 5\r\nEnd Sub\r\n");
      HeadlessSimSpec spec = MakeBaseSpec();
      spec.simulation.stopOnScriptError = false;
      HeadlessSimSpec::Action action;
      action.type = HeadlessSimSpec::ActionType::ScriptCall;
      action.atMs = 0.0;
      action.name = "Fail";
      spec.actions.push_back(action);
      const HeadlessSimResult result = RunHeadless(table, spec);
      CHECK(result.exitCode == 0);
      const ordered_json* const done = result.FindEvent("done");
      REQUIRE(done != nullptr);
      CHECK((*done)["reason"] == "duration");
      CHECK((*done)["scriptErrors"].get<int>() >= 1);
      CHECK(result.FindEvent("script_error") != nullptr);
      table->Release();
   }
}
TEST_CASE("HeadlessSim collision observation and deterministic seed")
{
   SUBCASE("collision/contact events are emitted when requested")
   {
      ResetVPX();
      PinTable* const table = CreateTestTable();
      HeadlessSimSpec spec = MakeBaseSpec();
      spec.simulation.durationMs = 60.0;
      spec.sampling.include = { "balls", "collisions" };
      HeadlessSimSpec::Action ball;
      ball.type = HeadlessSimSpec::ActionType::BallCreate;
      ball.atMs = 0.0;
      ball.x = 0.0;
      ball.y = 0.0;
      ball.z = 1.0;
      ball.radius = 25.0;
      ball.mass = 1.0;
      spec.actions.push_back(ball);
      const HeadlessSimResult result = RunHeadless(table, spec);
      CHECK(result.exitCode == 0);
      CHECK((result.FindEvent("collision") != nullptr || result.FindEvent("contact") != nullptr));
      const ordered_json* const collisionEvent = result.FindEvent("collision") != nullptr ? result.FindEvent("collision") : result.FindEvent("contact");
      REQUIRE(collisionEvent != nullptr);
      REQUIRE(collisionEvent->contains("normalVelocity"));
      CHECK((*collisionEvent)["normalVelocity"].is_number());
      CHECK(std::isfinite((*collisionEvent)["normalVelocity"].get<double>()));
      table->Release();
   }

   SUBCASE("same seed produces the same trajectory")
   {
      const auto run = []()
      {
         ResetVPX();
         PinTable* const table = CreateTestTable();
         HeadlessSimSpec spec = MakeBaseSpec();
         spec.simulation.seed = 42;
         spec.sampling.include = { "balls" };
         HeadlessSimSpec::Action ball;
         ball.type = HeadlessSimSpec::ActionType::BallCreate;
         ball.atMs = 0.0;
         ball.x = 10.0;
         ball.y = 20.0;
         ball.z = 25.0;
         ball.vx = 15.0;
         ball.vy = -20.0;
         ball.vz = 0.0;
         ball.radius = 25.0;
         ball.mass = 1.0;
         spec.actions.push_back(ball);
         const HeadlessSimResult result = RunHeadless(table, spec);
         table->Release();
         return result;
      };
      const HeadlessSimResult first = run();
      const HeadlessSimResult second = run();
      CHECK(first.exitCode == 0);
      CHECK(second.exitCode == 0);
      const std::vector<const ordered_json*> statesA = first.FindEvents("state");
      const std::vector<const ordered_json*> statesB = second.FindEvents("state");
      REQUIRE(!statesA.empty());
      REQUIRE(statesA.size() == statesB.size());
      CHECK(statesA.back()->contains("balls"));
      CHECK((*statesA.back())["balls"] == (*statesB.back())["balls"]);
   }
}
