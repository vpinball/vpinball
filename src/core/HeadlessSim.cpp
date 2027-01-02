// license:GPLv3+

#include "core/stdafx.h"
#include "HeadlessSim.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <nlohmann/json.hpp>

#include "core/HeadlessSimRuntime.h"
#include "core/ScriptInterpreter.h"
#include "core/SettingsService.h"
#include "core/player.h"
#include "core/vpversion.h"
#include "parts/ball.h"
#include "parts/flipper.h"
#include "parts/light.h"
#include "parts/pintable.h"
#include "physics/PhysicsEngine.h"
#include "ui/LoadProgress.h"

using nlohmann::ordered_json;

namespace
{

constexpr uint64_t kMaxEmittedEvents = 200000;
constexpr uint64_t kMaxFrames = 10000000;
constexpr const char* kProtocol = "vpxsim/1";
constexpr uint64_t kPhysicsSteptimeUs = 1000;

std::string VariantToUtf8String(const VARIANT* value)
{
   if (value == nullptr || V_VT(value) == VT_EMPTY || V_VT(value) == VT_NULL || V_VT(value) == VT_ERROR)
      return {};
   if (V_VT(value) == VT_BSTR)
      return V_BSTR(value) != nullptr ? MakeString(V_BSTR(value)) : std::string();
   auto numberToString = [](const auto number)
   {
      char buffer[64];
      const auto result = std::to_chars(buffer, buffer + sizeof(buffer), number);
      return result.ec == std::errc {} ? std::string(buffer, result.ptr) : std::string();
   };
   switch (V_VT(value))
   {
   case VT_BOOL: return V_BOOL(value) == VARIANT_FALSE ? "false" : "true";
   case VT_R8: return numberToString(V_R8(value));
   case VT_R4: return numberToString(V_R4(value));
   case VT_I1: return numberToString(static_cast<int>(V_I1(value)));
   case VT_I2: return numberToString(static_cast<int>(V_I2(value)));
   case VT_I4: return numberToString(static_cast<long long>(V_I4(value)));
   case VT_I8: return numberToString(static_cast<long long>(V_I8(value)));
   case VT_UI1: return numberToString(static_cast<unsigned int>(V_UI1(value)));
   case VT_UI2: return numberToString(static_cast<unsigned int>(V_UI2(value)));
   case VT_UI4: return numberToString(static_cast<unsigned long long>(V_UI4(value)));
   case VT_UI8: return numberToString(static_cast<unsigned long long>(V_UI8(value)));
   default: break;
   }
   CComVariant converted;
   if (SUCCEEDED(converted.ChangeType(VT_BSTR, const_cast<VARIANT*>(value))) && converted.bstrVal != nullptr)
      return MakeString(converted.bstrVal);
   return {};
}

class HeadlessSimRunner final
{
public:
   explicit HeadlessSimRunner(const HeadlessSimSpec& spec)
      : m_spec(spec)
   {
      if (!m_spec.output.empty())
      {
         m_output.open(m_spec.output, std::ios::out | std::ios::trunc);
         if (!m_output.is_open())
            throw std::runtime_error("Unable to open HeadlessSim output file '" + PathToUTF8(m_spec.output) + '\'');
      }

      m_actions = m_spec.actions;
      std::stable_sort(m_actions.begin(), m_actions.end(), [](const HeadlessSimSpec::Action& a, const HeadlessSimSpec::Action& b) { return a.atMs < b.atMs; });

      const std::vector<std::string>& include = m_spec.sampling.include;
      if (include.empty())
      {
         m_includeBalls = m_includeFlippers = m_includeLights = m_includeScript = true;
      }
      else
      {
         for (const std::string& category : include)
         {
            m_includeBalls |= category == "balls";
            m_includeFlippers |= category == "flippers";
            m_includeLights |= category == "lights";
            m_includeScript |= category == "script";
            m_includeCollisions |= category == "collisions";
         }
      }
   }

   int Run(PinTable* table)
   {
      SeedRandom();
      m_runtime.SetScriptTimeoutUs(static_cast<uint64_t>(std::llround(std::max(0.0, m_spec.simulation.scriptTimeoutMs) * 1000.0)));
      LoadProgress loadProgress;
      auto playerPtr = std::make_unique<Player>(table, Player::PlayMode::HeadlessSim, loadProgress, Player::VROverride::ForceOff, nullptr, &m_runtime);
      Player& player = *playerPtr;
      m_player = &player;
      m_table = table;

      if (m_includeCollisions && player.m_physics != nullptr)
      {
         player.m_physics->SetCollisionObserver([this, &player](const CollisionEvent& event) { OnCollision(event, player); });
         player.m_physics->SetContactObserver([this, &player](const CollisionEvent& event) { OnCollision(event, player); });
      }

      const uint64_t durationUs = static_cast<uint64_t>(std::llround(m_spec.simulation.durationMs * 1000.0));
      const uint64_t frameUs = std::max<uint64_t>(1, static_cast<uint64_t>(std::llround(m_spec.simulation.frameMs * 1000.0)));
      const uint64_t samplingUs = std::max<uint64_t>(1, static_cast<uint64_t>(std::llround(m_spec.sampling.everyMs * 1000.0)));
      uint64_t elapsedUs = 0;
      uint64_t nextSampleUs = samplingUs;
      uint64_t nextFrameUs = frameUs;
      size_t nextAction = 0;
      bool stop = false;
      std::string doneReason = "duration";
      std::string doneMessage;
      int exitCode = 0;

      ordered_json start = MakeBaseEvent("start", elapsedUs);
      start["table"] = PathToUTF8(m_spec.table);
      start["engineVersion"] = VP_VERSION_STRING_FULL_LITERAL;
      Emit(start);

      ordered_json ready = MakeBaseEvent("ready", elapsedUs);
      ready["physicsProfile"] = static_cast<int>(player.m_physics ? player.m_physics->GetPhysicProfile() : PhysicProfile::V10_8);
      ready["parts"] = table->GetParts().size();
      ready["frameMs"] = m_spec.simulation.frameMs;
      ready["durationMs"] = m_spec.simulation.durationMs;
      ready["samplingMs"] = m_spec.sampling.everyMs;
      Emit(ready);

      // Drain script initialization events, then execute actions scheduled at t=0 before the initial state snapshot.
      CheckHangTimeout(player, 0);
      DrainRuntimeEvents(elapsedUs, doneReason, doneMessage, exitCode);
      bool initialStateEmitted = false;

      while (elapsedUs < durationUs && !m_stopRequested && !m_limitReached && !stop)
      {
         // Execute all actions due at or before the current simulated time, in order.
         while (nextAction < m_actions.size())
         {
            const uint64_t actionUs = static_cast<uint64_t>(std::llround(m_actions[nextAction].atMs * 1000.0));
            if (actionUs > elapsedUs)
               break;
            const uint64_t errorsBefore = m_runtime.GetScriptErrorCount();
            const bool executed = ExecuteAction(m_actions[nextAction], player, elapsedUs);
            nextAction++;
            CheckHangTimeout(player, errorsBefore);
            DrainRuntimeEvents(elapsedUs, doneReason, doneMessage, exitCode);
            if (!executed && !m_stopRequested)
            {
               doneReason = "action_error";
               exitCode = 1;
               m_stopRequested = true;
            }
            if (!executed || m_stopRequested)
            {
               stop = true;
               break;
            }
            if (m_limitReached)
            {
               doneReason = "limit";
               doneMessage = "event or state limit reached";
               exitCode = 3;
               stop = true;
               break;
            }
         }
         if (stop || m_stopRequested)
            break;
         if (!initialStateEmitted)
         {
            EmitState(true, elapsedUs);
            initialStateEmitted = true;
         }
         if (nextSampleUs <= elapsedUs)
         {
            EmitState(false, elapsedUs);
            while (nextSampleUs <= elapsedUs)
               nextSampleUs += samplingUs;
         }

         if (m_limitReached)
            break;

         // Advance to the next frame/action/sample/duration boundary so actions and samples are time-accurate.
         uint64_t nextTimeUs = nextFrameUs;
         if (nextAction < m_actions.size())
            nextTimeUs = std::min(nextTimeUs, static_cast<uint64_t>(std::llround(m_actions[nextAction].atMs * 1000.0)));
         if (nextSampleUs > elapsedUs)
            nextTimeUs = std::min(nextTimeUs, nextSampleUs);
         nextTimeUs = std::min(nextTimeUs, durationUs);
         if (nextTimeUs <= elapsedUs)
            nextTimeUs = std::min(durationUs, elapsedUs + 1);
         const uint64_t stepUs = nextTimeUs - elapsedUs;
         const double stepMs = static_cast<double>(stepUs) / 1000.0;
         m_currentElapsedUs = elapsedUs;
         const uint64_t errorsBefore = m_runtime.GetScriptErrorCount();
         const bool finishFrame = nextTimeUs == nextFrameUs || nextTimeUs == durationUs;
         player.HeadlessStep(stepMs, finishFrame);
         if (finishFrame)
         {
            ++m_frames;
            nextFrameUs += frameUs;
         }
         CheckHangTimeout(player, errorsBefore);
         elapsedUs = nextTimeUs;

         DrainRuntimeEvents(elapsedUs, doneReason, doneMessage, exitCode);
         if (m_stopRequested)
         {
            stop = true;
            break;
         }
         if (m_frames >= kMaxFrames && elapsedUs < durationUs)
         {
            doneReason = "limit";
            doneMessage = "maximum frame count reached";
            exitCode = 3;
            stop = true;
            break;
         }

         if (m_limitReached)
         {
            doneReason = "limit";
            doneMessage = "event or state limit reached";
            exitCode = 3;
            stop = true;
            break;
         }
      }

      // Execute actions scheduled exactly at the duration boundary before the final state, then drain events.
      while (!m_stopRequested && !m_limitReached && nextAction < m_actions.size())
      {
         const uint64_t actionUs = static_cast<uint64_t>(std::llround(m_actions[nextAction].atMs * 1000.0));
         if (actionUs > elapsedUs)
            break;
         const uint64_t errorsBefore = m_runtime.GetScriptErrorCount();
         const bool executed = ExecuteAction(m_actions[nextAction], player, elapsedUs);
         nextAction++;
         CheckHangTimeout(player, errorsBefore);
         DrainRuntimeEvents(elapsedUs, doneReason, doneMessage, exitCode);
         if (!executed && !m_stopRequested)
         {
            doneReason = "action_error";
            exitCode = 1;
            m_stopRequested = true;
         }
         if (!executed)
         {
            stop = true;
            break;
         }
      }
      DrainRuntimeEvents(elapsedUs, doneReason, doneMessage, exitCode);

      if (m_stopRequested)
      {
         doneReason = doneReason == "duration" ? "script_error" : doneReason;
         if (exitCode == 0)
            exitCode = 1;
      }

      if (!m_suppressFinalState)
         EmitState(true, elapsedUs);

      // Fire the table Exit handler during teardown before reporting done so Exit-side markers/errors/abort are observed.
      const int64_t ballCount = static_cast<int64_t>(player.m_vball.size());
      playerPtr.reset();
      DrainRuntimeEvents(elapsedUs, doneReason, doneMessage, exitCode);
      // The final state or an Exit event may be the first record over the cap.
      if (m_limitReached && doneReason == "duration")
      {
         doneReason = "limit";
         doneMessage = "event or state limit reached";
         exitCode = 3;
      }
      if (m_outputFailed)
      {
         doneReason = "output_error";
         doneMessage = "failed to write vpxsim output";
         exitCode = 1;
      }
      ordered_json done = MakeBaseEvent("done", elapsedUs);
      done["reason"] = doneReason;
      done["tMs"] = elapsedUs / 1000;
      done["elapsedMs"] = static_cast<double>(elapsedUs) / 1000.0;
      done["frames"] = m_frames;
      done["ballCount"] = ballCount;
      done["scriptErrors"] = static_cast<int64_t>(m_runtime.GetScriptErrorCount());
      done["markers"] = static_cast<int64_t>(m_markerCount);
      done["events"] = static_cast<int64_t>(m_eventCount);
      done["aborted"] = m_runtime.IsAborted();
      if (!doneMessage.empty())
         done["message"] = doneMessage;
      if (m_runtime.IsAborted())
         done["abortReason"] = m_runtime.GetAbortReason();
      done["exitCode"] = exitCode;
      EmitAlways(done);
      return exitCode;
   }

private:
   ordered_json MakeBaseEvent(const char* const eventName, const uint64_t elapsedUs)
   {
      ordered_json event;
      event["protocol"] = kProtocol;
      event["seq"] = m_seq++;
      event["tMs"] = elapsedUs / 1000;
      event["event"] = eventName;
      return event;
   }

   void WriteLine(const ordered_json& event)
   {
      const std::string line = "VPXSIM " + event.dump();
      std::cout << line << std::endl;
      if (m_output.is_open())
      {
         m_output << line << '\n';
         if (!m_output.flush())
            m_outputFailed = true;
      }
   }

   // Emits a regular event, enforcing the event cap. `done` is emitted through EmitAlways.
   bool Emit(ordered_json& event, const bool force = false)
   {
      if (!force && (m_limitReached || m_eventCount >= kMaxEmittedEvents))
      {
         m_limitReached = true;
         return false;
      }
      WriteLine(event);
      m_eventCount++;
      return true;
   }

   void EmitAlways(ordered_json& event)
   {
      WriteLine(event);
      m_eventCount++;
   }

   void SeedRandom()
   {
      // The engine RNG (mwc64x_state in def.h/def.cpp) is global. Seed it deterministically from the spec.
      const uint64_t seed = static_cast<uint64_t>(m_spec.simulation.seed);
      mwc64x_state = ((seed + 1ull) * 0x9E3779B97F4A7C15ull) ^ 4077358422479273989ull;
      if (mwc64x_state == 0)
         mwc64x_state = 1;
   }

   void DrainRuntimeEvents(const uint64_t elapsedUs, std::string& doneReason, std::string& doneMessage, int& exitCode)
   {
      for (const HeadlessSimScriptMessage& message : m_runtime.DrainMessages())
      {
         ordered_json event = MakeBaseEvent("marker", elapsedUs);
         event["name"] = message.name;
         event["value"] = message.value;
         if (!Emit(event))
            return;
         m_markerCount++;
      }
      for (const HeadlessSimScriptError& error : m_runtime.DrainScriptErrors())
      {
         ordered_json event = MakeBaseEvent("script_error", elapsedUs);
         switch (error.type)
         {
         case 0: event["type"] = "Compile"; break;
         case 1: event["type"] = "Runtime"; break;
         case 2: event["type"] = "DebugConsole"; break;
         default: event["type"] = error.type; break;
         }
         event["line"] = error.line;
         event["column"] = error.column;
         event["description"] = error.description;
         ordered_json stack = ordered_json::array();
         for (const std::string& frame : error.stack)
            stack.push_back(frame);
         event["stack"] = std::move(stack);
         if (!Emit(event))
            return;
         m_scriptErrorEventCount++;
         if (m_runtime.WasScriptTimeout())
         {
            m_stopRequested = true;
            doneReason = "timeout";
            doneMessage = error.description;
            exitCode = 3;
         }
         else if (m_spec.simulation.stopOnScriptError)
         {
            m_stopRequested = true;
            doneReason = "script_error";
            doneMessage = error.description;
            exitCode = 1;
         }
         }
      m_runtime.ClearScriptTimeout();
      if (m_runtime.IsAborted() && !m_stopRequested)
      {
         m_stopRequested = true;
         doneReason = "aborted";
         doneMessage = m_runtime.GetAbortReason();
         exitCode = 1;
      }
   }

   void CheckHangTimeout(const Player& player, const uint64_t errorsBefore)
   {
      ScriptInterpreter* const interpreter = player.m_gameSession.m_scriptInterpreter;
      if (interpreter != nullptr && interpreter->ConsumeHangTimeout())
      {
         m_runtime.MarkScriptTimeout();
         if (m_runtime.GetScriptErrorCount() == errorsBefore)
            m_runtime.ReportScriptError(1, 0, 0, "Script call timed out", {});
      }
   }

   ordered_json MakeBallArray() const
   {
      ordered_json balls = ordered_json::array();
      for (const IEditable* const editable : m_table->GetParts())
      {
         if (editable->GetItemType() != ItemTypeEnum::eItemBall)
            continue;
         const Ball* const ball = static_cast<const Ball*>(editable);
         const vec3& pos = ball->GetPosition();
         const vec3& vel = ball->GetVelocity();
         ordered_json b;
         b["id"] = static_cast<int>(ball->GetID());
         b["x"] = pos.x;
         b["y"] = pos.y;
         b["z"] = pos.z;
         b["vx"] = vel.x;
         b["vy"] = vel.y;
         b["vz"] = vel.z;
         b["radius"] = ball->GetRadius();
         b["mass"] = ball->m_hitBall.m_d.m_mass;
         b["runtime"] = ball->m_runtimeBall;
         balls.push_back(std::move(b));
      }
      return balls;
   }

   ordered_json MakeFlipperArray() const
   {
      ordered_json flippers = ordered_json::array();
      for (const IEditable* const editable : m_table->GetParts())
      {
         if (editable->GetItemType() != ItemTypeEnum::eItemFlipper)
            continue;
         const Flipper* const flipper = static_cast<const Flipper*>(editable);
         ordered_json f;
         f["name"] = flipper->GetName();
         f["angle"] = flipper->GetCurrentAngle();
         f["coil"] = flipper->IsSolenoidOn();
         flippers.push_back(std::move(f));
      }
      return flippers;
   }

   ordered_json MakeLightArray() const
   {
      ordered_json lights = ordered_json::array();
      for (const IEditable* const editable : m_table->GetParts())
      {
         if (editable->GetItemType() != ItemTypeEnum::eItemLight)
            continue;
         const Light* const light = static_cast<const Light*>(editable);
         ordered_json l;
         l["name"] = light->GetName();
         l["authored"] = light->m_d.m_state;
         l["state"] = light->m_inPlayState;
         l["intensity"] = light->m_currentIntensity;
         l["filament"] = light->m_currentFilamentTemperature;
         lights.push_back(std::move(l));
      }
      return lights;
   }

   static std::string SnapshotSignature(const ordered_json& values)
   {
      return values.dump();
   }

   void EmitState(const bool full, const uint64_t elapsedUs)
   {
      ordered_json event = MakeBaseEvent("state", elapsedUs);
      event["full"] = full;
      event["frame"] = m_frames;

      if (m_includeBalls)
         event["balls"] = MakeBallArray();

      if (m_includeScript)
      {
         ordered_json script = ordered_json::object();
         for (const auto& [key, value] : m_runtime.GetState())
            script[key] = value;
         event["script"] = std::move(script);
      }

      ordered_json flippers = m_includeFlippers ? MakeFlipperArray() : ordered_json::array();
      ordered_json lights = m_includeLights ? MakeLightArray() : ordered_json::array();
      ordered_json changed = ordered_json::object();

      if (full)
      {
         if (m_includeFlippers)
            event["flippers"] = flippers;
         if (m_includeLights)
            event["lights"] = lights;
         UpdateBaseline(flippers, lights);
      }
      else
      {
         if (m_includeFlippers)
         {
            ordered_json changedFlippers = ordered_json::array();
            for (const auto& f : flippers)
            {
               const std::string name = f["name"].get<std::string>();
               const std::string signature = SnapshotSignature(f);
               const auto it = m_lastFlippers.find(name);
               if (it == m_lastFlippers.end() || it->second != signature)
                  changedFlippers.push_back(f);
               m_lastFlippers[name] = signature;
            }
            if (!changedFlippers.empty())
               changed["flippers"] = std::move(changedFlippers);
         }
         if (m_includeLights)
         {
            ordered_json changedLights = ordered_json::array();
            for (const auto& l : lights)
            {
               const std::string name = l["name"].get<std::string>();
               const std::string signature = SnapshotSignature(l);
               const auto it = m_lastLights.find(name);
               if (it == m_lastLights.end() || it->second != signature)
                  changedLights.push_back(l);
               m_lastLights[name] = signature;
            }
            if (!changedLights.empty())
               changed["lights"] = std::move(changedLights);
         }
         if (!changed.empty())
            event["changed"] = std::move(changed);
      }
      Emit(event);
   }

   void UpdateBaseline(const ordered_json& flippers, const ordered_json& lights)
   {
      m_lastFlippers.clear();
      for (const auto& f : flippers)
         m_lastFlippers[f["name"].get<std::string>()] = SnapshotSignature(f);
      m_lastLights.clear();
      for (const auto& l : lights)
         m_lastLights[l["name"].get<std::string>()] = SnapshotSignature(l);
   }


   void OnCollision(const CollisionEvent& event, const Player& player)
   {
      if (!m_includeCollisions || m_limitReached)
         return;
      const uint64_t physicsTimeUs = player.m_physics != nullptr ? player.m_physics->GetCurrentTime() : m_currentElapsedUs;
      ordered_json collision = MakeBaseEvent(event.m_isContact ? "contact" : "collision", physicsTimeUs);
      const HitBall* const hitBall = event.m_ball;
      if (hitBall != nullptr && hitBall->m_pBall != nullptr)
         collision["ballId"] = static_cast<int>(hitBall->m_pBall->GetID());
      if (event.m_obj != nullptr)
      {
         if (event.m_obj->m_obj != nullptr)
         {
            // m_editable holds the owning part; use its script name when available.
         }
         if (event.m_obj->m_editable != nullptr)
            collision["object"] = event.m_obj->m_editable->GetName();
         collision["objectType"] = event.m_obj->GetType();
      }
      collision["hitDistance"] = event.m_hitdistance;
      collision["isContact"] = event.m_isContact;
      collision["hitFlag"] = event.m_hitflag;
      collision["normalVelocity"] = event.m_isContact ? event.m_hit_org_normalvelocity
         : (event.m_ball != nullptr ? event.m_ball->m_d.m_vel.Dot(event.m_hitnormal) : 0.f);
      Emit(collision);
   }

   bool ResolveInputAction(const std::string& name, unsigned int& actionId) const
   {
      const std::string lower = lowerCase(name);
      const InputManager& input = m_player->m_pininput;
      if (lower == "leftflipper") actionId = input.GetLeftFlipperActionId();
      else if (lower == "rightflipper") actionId = input.GetRightFlipperActionId();
      else if (lower == "stagedleftflipper") actionId = input.GetStagedLeftFlipperActionId();
      else if (lower == "stagedrightflipper") actionId = input.GetStagedRightFlipperActionId();
      else if (lower == "launchball") actionId = input.GetLaunchBallActionId();
      else if (lower == "start" || lower == "startgame") actionId = input.GetStartActionId();
      else if (lower == "leftnudge") actionId = input.GetLeftNudgeActionId();
      else if (lower == "rightnudge") actionId = input.GetRightNudgeActionId();
      else if (lower == "centernudge") actionId = input.GetCenterNudgeActionId();
      else if (lower == "tilt" || lower == "slamtilt") actionId = lower == "tilt" ? input.GetTiltActionId() : input.GetSlamTiltActionId();
      else if (lower == "addlecredit" || lower == "addcredit" || lower == "credit1") actionId = input.GetAddCreditActionId(0);
      else if (lower == "addcredit2" || lower == "credit2") actionId = input.GetAddCreditActionId(1);
      else if (lower == "addcredit3" || lower == "credit3") actionId = input.GetAddCreditActionId(2);
      else if (lower == "addcredit4" || lower == "credit4") actionId = input.GetAddCreditActionId(3);
      else if (lower == "leftmagna" || lower == "leftmagnasave") actionId = input.GetLeftMagnaActionId();
      else if (lower == "rightmagna" || lower == "rightmagnasave") actionId = input.GetRightMagnaActionId();
      else if (lower == "lockbar") actionId = input.GetLockbarActionId();
      else if (lower == "exitgame") actionId = input.GetExitGameActionId();
      else if (lower == "openingameui") actionId = input.GetOpenInGameUIActionId();
      else if (lower == "volumedown") actionId = input.GetVolumeDownActionId();
      else if (lower == "volumeup") actionId = input.GetVolumeUpActionId();
      else if (lower == "extraball") actionId = input.GetExtraBallActionId();
      else if (lower == "coindoor") actionId = input.GetCoinDoorActionId();
      else if (lower == "reset") actionId = input.GetResetActionId();
      else return false;
      return true;
   }

   bool InvokeScriptFunction(Player& player, const HeadlessSimSpec::Action& action, const uint64_t elapsedUs)
   {
      ScriptInterpreter* const interpreter = player.m_gameSession.m_scriptInterpreter;
      if (interpreter == nullptr)
      {
         ordered_json error = MakeBaseEvent("error", elapsedUs);
         error["message"] = "Script interpreter is not available";
         error["action"] = action.name;
         EmitAlways(error);
         return false;
      }

      CComPtr<IDispatch> dispatch;
      interpreter->GetScriptDispatch(&dispatch);
      if (dispatch == nullptr)
      {
         ordered_json error = MakeBaseEvent("error", elapsedUs);
         error["message"] = "Script dispatch is not available";
         error["action"] = action.name;
         EmitAlways(error);
         return false;
      }

      wstring wideName = MakeWString(action.name);
      LPOLESTR functionName = wideName.data();
      DISPID dispatchId = 0;
      if (FAILED(dispatch->GetIDsOfNames(IID_NULL, &functionName, 1, LOCALE_USER_DEFAULT, &dispatchId)))
      {
         ordered_json error = MakeBaseEvent("error", elapsedUs);
         error["message"] = "Script function '" + action.name + "' was not found";
         error["action"] = action.name;
         EmitAlways(error);
         return false;
      }

      std::vector<VARIANTARG> arguments(action.args.size());
      for (VARIANTARG& value : arguments)
         VariantInit(&value);
      for (size_t i = 0; i < action.args.size(); i++)
      {
         const HeadlessSimSpec::ScriptArgument& arg = action.args[i];
         VARIANTARG& value = arguments[action.args.size() - 1 - i];
         switch (arg.type)
         {
         case HeadlessSimSpec::ScriptArgument::Type::Null:
            value.vt = VT_NULL;
            break;
         case HeadlessSimSpec::ScriptArgument::Type::Boolean:
            value.vt = VT_BOOL;
            value.boolVal = arg.boolValue ? VARIANT_TRUE : VARIANT_FALSE;
            break;
         case HeadlessSimSpec::ScriptArgument::Type::Number:
            value.vt = VT_R8;
            value.dblVal = arg.numberValue;
            break;
         case HeadlessSimSpec::ScriptArgument::Type::String:
            value.vt = VT_BSTR;
            value.bstrVal = SysAllocString(MakeWString(arg.stringValue).c_str());
            break;
         }
      }

      DISPPARAMS params {};
      params.rgvarg = arguments.empty() ? nullptr : arguments.data();
      params.cArgs = static_cast<UINT>(arguments.size());
      params.rgdispidNamedArgs = nullptr;
      params.cNamedArgs = 0;
      EXCEPINFO exceptionInfo {};
      UINT argError = 0;
      CComVariant result;
      const uint64_t errorsBefore = m_runtime.GetScriptErrorCount();
      const HRESULT hr = dispatch->Invoke(dispatchId, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &params, &result, &exceptionInfo, &argError);
      for (VARIANTARG& value : arguments)
         if (V_VT(&value) == VT_BSTR)
            SysFreeString(V_BSTR(&value));
      if (FAILED(hr))
      {
         std::string message = "Script call '" + action.name + "' failed";
         if (exceptionInfo.bstrDescription != nullptr)
            message = MakeString(exceptionInfo.bstrDescription);
         else
            message += std::format(" (HRESULT {:#010X})", static_cast<unsigned int>(hr));
         if (exceptionInfo.bstrSource != nullptr)
            SysFreeString(exceptionInfo.bstrSource);
         if (exceptionInfo.bstrDescription != nullptr)
            SysFreeString(exceptionInfo.bstrDescription);
         if (exceptionInfo.bstrHelpFile != nullptr)
            SysFreeString(exceptionInfo.bstrHelpFile);
         if (m_runtime.GetScriptErrorCount() == errorsBefore)
            m_runtime.ReportScriptError(1, 0, 0, message, {});
         return false;
      }
      if (V_VT(&result) != VT_EMPTY && V_VT(&result) != VT_NULL)
      {
         ordered_json actionEvent = MakeBaseEvent("action_result", elapsedUs);
         actionEvent["name"] = action.name;
         actionEvent["result"] = VariantToUtf8String(&result);
         Emit(actionEvent);
      }
      return true;
   }

   bool ExecuteAction(const HeadlessSimSpec::Action& action, Player& player, const uint64_t elapsedUs)
   {
      m_player = &player;
      m_table = player.m_ptable;
      m_currentElapsedUs = elapsedUs;

      ordered_json event = ordered_json::object();
      event["type"] = HeadlessSimSpec::GetActionTypeName(action.type);
      event["atMs"] = action.atMs;
      bool success = true;
      bool continueSimulation = true;
      switch (action.type)
      {
      case HeadlessSimSpec::ActionType::Input:
      {
         event["action"] = action.action;
         event["state"] = action.state;
         unsigned int actionId = 0;
         if (!ResolveInputAction(action.action, actionId))
         {
            success = false;
            continueSimulation = false;
            event["error"] = "unknown input action '" + action.action + "'";
         }
         else
         {
            player.m_pininput.SetActionDirectState(actionId, action.state);
         }
         break;
      }
      case HeadlessSimSpec::ActionType::BallCreate:
      {
         Ball* const ball = player.CreateBall(static_cast<float>(action.x), static_cast<float>(action.y), static_cast<float>(action.z), static_cast<float>(action.vx),
            static_cast<float>(action.vy), static_cast<float>(action.vz), static_cast<float>(action.radius), static_cast<float>(action.mass));
         if (ball == nullptr)
         {
            success = false;
            continueSimulation = false;
            event["error"] = "failed to create ball";
         }
         else
         {
            event["ballId"] = static_cast<int>(ball->GetID());
         }
         break;
      }
      case HeadlessSimSpec::ActionType::ScriptCall:
      {
         event["name"] = action.name;
         const uint64_t errorsBefore = m_runtime.GetScriptErrorCount();
         success = InvokeScriptFunction(player, action, elapsedUs);
         if (!success)
         {
            event["error"] = "script call failed";
            continueSimulation = m_runtime.GetScriptErrorCount() > errorsBefore && !m_spec.simulation.stopOnScriptError;
         }
         break;
      }
      case HeadlessSimSpec::ActionType::ScriptEval:
      {
         ScriptInterpreter* const interpreter = player.m_gameSession.m_scriptInterpreter;
         if (interpreter == nullptr)
         {
            success = false;
            continueSimulation = false;
            event["error"] = "script interpreter is not available";
         }
         else
         {
            const uint64_t errorsBefore = m_runtime.GetScriptErrorCount();
            interpreter->Evaluate(action.code, false);
            if (m_runtime.GetScriptErrorCount() > errorsBefore)
            {
               success = false;
               event["error"] = "script evaluation reported errors";
            }
         }
         break;
      }
      case HeadlessSimSpec::ActionType::Snapshot:
         EmitState(action.full, elapsedUs);
         break;
      }
      event["success"] = success;
      ordered_json actionEvent = MakeBaseEvent("action", elapsedUs);
      for (auto it = event.begin(); it != event.end(); ++it)
         actionEvent[it.key()] = it.value();
      Emit(actionEvent);
      if (!success)
      {
         ordered_json error = MakeBaseEvent("error", elapsedUs);
         error["message"] = event.contains("error") ? event["error"].get<std::string>() : "action failed";
         error["type"] = HeadlessSimSpec::GetActionTypeName(action.type);
         EmitAlways(error);
      }
      return continueSimulation;
   }

   const HeadlessSimSpec& m_spec;
   std::ofstream m_output;
   std::vector<HeadlessSimSpec::Action> m_actions;
   uint64_t m_seq = 0;
   uint64_t m_eventCount = 0;
   uint64_t m_markerCount = 0;
   uint64_t m_scriptErrorEventCount = 0;
   uint64_t m_frames = 0;
   uint64_t m_currentElapsedUs = 0;
   bool m_limitReached = false;
   bool m_outputFailed = false;
   bool m_stopRequested = false;
   bool m_suppressFinalState = false;
   bool m_includeBalls = false;
   bool m_includeFlippers = false;
   bool m_includeLights = false;
   bool m_includeScript = false;
   bool m_includeCollisions = false;
   std::map<std::string, std::string> m_lastFlippers;
   std::map<std::string, std::string> m_lastLights;
   HeadlessSimRuntime m_runtime;
   const Player* m_player = nullptr;
   const PinTable* m_table = nullptr;
};

} // namespace

HeadlessSim::HeadlessSim(const HeadlessSimSpec& spec)
   : m_spec(spec)
{
}

int HeadlessSim::Run(PinTable* const table)
{
   if (std::abs(m_spec.simulation.physicsStepMs - 1.0) > 1e-9)
      throw std::invalid_argument("HeadlessSim currently supports only physicsStepMs=1");
   if (!m_spec.simulation.plugins.empty())
      throw std::invalid_argument("HeadlessSim plugins are not supported in this build");
   if (table == nullptr)
      throw std::invalid_argument("HeadlessSim requires a loaded table");
   std::string error;
   if (!m_spec.Validate(error, { table->m_filename, table->GetSettings().GetIniPath(), g_settingsService.GetAppSettings().GetIniPath() }))
      throw std::invalid_argument(error);
   HeadlessSimRunner runner(m_spec);
   return runner.Run(table);
}
