// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/HeadlessSimSpec.h"

#include <fstream>
#include <limits>

#include "doctest.h"

namespace
{

std::filesystem::path WriteSpec(const std::filesystem::path& dir, const std::string& name, const std::string& content)
{
   std::filesystem::create_directories(dir);
   const std::filesystem::path filename = dir / name;
   std::ofstream output(filename, std::ios::binary | std::ios::trunc);
   output << content;
   return filename;
}

std::string MinimalSpecJson(const std::string& body)
{
   return R"({ "version": 1, "table": "table.vpx", )" + body + " }";
}

} // namespace

TEST_CASE("HeadlessSimSpec protects inputs from output truncation")
{
   const auto dir = GetTestTmpDir() / "sim-output";
   const auto source = WriteSpec(dir, "sim.json", MinimalSpecJson(R"("output": "sim.json")"));
   CHECK_THROWS(HeadlessSimSpec::Load(source));

   HeadlessSimSpec spec;
   spec.table = WriteSpec(dir, "table.vpx", "table");
   spec.ini = dir / "app.ini";
   spec.tableIni = dir / "table.ini";
   spec.scripts = { dir / "init.vbs" };
   std::string error;
   for (const auto& input : { spec.table, spec.ini, spec.tableIni, spec.scripts.front() })
   {
      spec.output = input;
      CHECK_FALSE(spec.Validate(error));
   }
   spec.output = dir / "alias.jsonl";
   std::error_code ec;
   std::filesystem::remove(spec.output, ec);
   std::filesystem::create_hard_link(spec.table, spec.output, ec);
   if (!ec)
   {
      CHECK_FALSE(spec.Validate(error));
      std::filesystem::remove(spec.output);
   }
   CHECK(spec.Validate(error));
   CHECK_FALSE(spec.Validate(error, { spec.output }));
}

TEST_CASE("HeadlessSimSpec")
{
   SUBCASE("default specification values and action type names")
   {
      HeadlessSimSpec spec;
      std::string error;
      CHECK_FALSE(spec.Validate(error)); // Missing table
      spec.table = "table.vpx";
      CHECK(spec.Validate(error));

      CHECK(spec.version == 1);
      CHECK(spec.simulation.durationMs == doctest::Approx(10000.0));
      CHECK(spec.simulation.frameMs == doctest::Approx(16.6667));
      CHECK(spec.simulation.physicsStepMs == doctest::Approx(1.0));
      CHECK(spec.simulation.seed == 1);
      CHECK(spec.simulation.scriptTimeoutMs == doctest::Approx(1000.0));
      CHECK(spec.simulation.stopOnScriptError);
      CHECK(spec.simulation.plugins.empty());
      CHECK(spec.sampling.everyMs == doctest::Approx(100.0));
      CHECK(spec.sampling.include.empty());

      CHECK(HeadlessSimSpec::GetActionTypeName(HeadlessSimSpec::ActionType::Input) == "input");
      CHECK(HeadlessSimSpec::GetActionTypeName(HeadlessSimSpec::ActionType::BallCreate) == "ball.create");
      CHECK(HeadlessSimSpec::GetActionTypeName(HeadlessSimSpec::ActionType::ScriptCall) == "script.call");
      CHECK(HeadlessSimSpec::GetActionTypeName(HeadlessSimSpec::ActionType::ScriptEval) == "script.eval");
      CHECK(HeadlessSimSpec::GetActionTypeName(HeadlessSimSpec::ActionType::Snapshot) == "snapshot");

      HeadlessSimSpec::ActionType type = HeadlessSimSpec::ActionType::Snapshot;
      CHECK(HeadlessSimSpec::TryParseActionType("input", type));
      CHECK(type == HeadlessSimSpec::ActionType::Input);
      CHECK(HeadlessSimSpec::TryParseActionType("ball.create", type));
      CHECK(type == HeadlessSimSpec::ActionType::BallCreate);
      CHECK(HeadlessSimSpec::TryParseActionType("script.call", type));
      CHECK(type == HeadlessSimSpec::ActionType::ScriptCall);
      CHECK(HeadlessSimSpec::TryParseActionType("script.eval", type));
      CHECK(type == HeadlessSimSpec::ActionType::ScriptEval);
      CHECK(HeadlessSimSpec::TryParseActionType("snapshot", type));
      CHECK(type == HeadlessSimSpec::ActionType::Snapshot);
      CHECK_FALSE(HeadlessSimSpec::TryParseActionType("capture", type));
      CHECK(type == HeadlessSimSpec::ActionType::Snapshot);
   }

   SUBCASE("load documentation example")
   {
      const std::filesystem::path dir = GetTestTmpDir() / "headlesssimspec-example";
      const std::filesystem::path filename = WriteSpec(dir, "sim.json", R"({
         "version": 1,
         "table": "table.vpx",
         "ini": "optional/VPinballX.ini",
         "tableIni": "optional/table.ini",
         "scripts": ["optional/driver.vbs"],
         "simulation": {
            "durationMs": 10000,
            "frameMs": 16.6667,
            "physicsStepMs": 1,
            "seed": 1,
            "scriptTimeoutMs": 1000,
            "stopOnScriptError": true,
            "plugins": []
         },
         "actions": [
            { "atMs": 1000, "type": "input", "action": "LeftFlipper", "state": true },
            { "atMs": 1100, "type": "input", "action": "LeftFlipper", "state": false },
            { "atMs": 1500, "type": "ball.create", "x": 500, "y": 900, "z": 25,
              "vx": 0, "vy": -900, "vz": 0, "radius": 25, "mass": 1 },
            { "atMs": 2000, "type": "script.call", "name": "TestGetScore", "args": [] },
            { "atMs": 2500, "type": "script.eval", "code": "SomeGlobal = 1" },
            { "atMs": 3000, "type": "snapshot", "full": true }
         ],
         "sampling": {
            "everyMs": 100,
            "include": ["balls", "flippers", "lights", "script"]
         },
         "output": "optional/sim.jsonl"
      })");

      const HeadlessSimSpec spec = HeadlessSimSpec::Load(filename);
      CHECK(spec.version == 1);
      CHECK(spec.table == dir / "table.vpx");
      CHECK(spec.ini == dir / "optional" / "VPinballX.ini");
      CHECK(spec.tableIni == dir / "optional" / "table.ini");
      REQUIRE(spec.scripts.size() == 1);
      CHECK(spec.scripts[0] == dir / "optional" / "driver.vbs");
      CHECK(spec.simulation.durationMs == doctest::Approx(10000.0));
      CHECK(spec.simulation.frameMs == doctest::Approx(16.6667));
      CHECK(spec.simulation.physicsStepMs == doctest::Approx(1.0));
      CHECK(spec.simulation.seed == 1);
      CHECK(spec.simulation.scriptTimeoutMs == doctest::Approx(1000.0));
      CHECK(spec.simulation.stopOnScriptError);
      CHECK(spec.simulation.plugins.empty());
      CHECK(spec.sampling.everyMs == doctest::Approx(100.0));
      CHECK(spec.sampling.include == std::vector<std::string> { "balls", "flippers", "lights", "script" });
      CHECK(spec.output == dir / "optional" / "sim.jsonl");

      REQUIRE(spec.actions.size() == 6);
      CHECK(spec.actions[0].type == HeadlessSimSpec::ActionType::Input);
      CHECK(spec.actions[0].atMs == doctest::Approx(1000.0));
      CHECK(spec.actions[0].action == "LeftFlipper");
      CHECK(spec.actions[0].state);
      CHECK_FALSE(spec.actions[1].state);
      CHECK(spec.actions[2].type == HeadlessSimSpec::ActionType::BallCreate);
      CHECK(spec.actions[2].x == doctest::Approx(500.0));
      CHECK(spec.actions[2].y == doctest::Approx(900.0));
      CHECK(spec.actions[2].z == doctest::Approx(25.0));
      CHECK(spec.actions[2].vy == doctest::Approx(-900.0));
      CHECK(spec.actions[2].radius == doctest::Approx(25.0));
      CHECK(spec.actions[2].mass == doctest::Approx(1.0));
      CHECK(spec.actions[3].type == HeadlessSimSpec::ActionType::ScriptCall);
      CHECK(spec.actions[3].name == "TestGetScore");
      CHECK(spec.actions[3].args.empty());
      CHECK(spec.actions[4].type == HeadlessSimSpec::ActionType::ScriptEval);
      CHECK(spec.actions[4].code == "SomeGlobal = 1");
      CHECK(spec.actions[5].type == HeadlessSimSpec::ActionType::Snapshot);
      CHECK(spec.actions[5].full);
   }

   SUBCASE("save and load roundtrip")
   {
      const std::filesystem::path dir = GetTestTmpDir() / "headlesssimspec-roundtrip";
      std::filesystem::create_directories(dir);
      const std::filesystem::path filename = dir / "sim.json";

      HeadlessSimSpec spec;
      spec.table = dir / "table.vpx";
      spec.ini = dir / "VPinballX.ini";
      spec.tableIni = dir / "table.ini";
      spec.scripts.push_back(dir / "driver.vbs");
      spec.simulation.durationMs = 2500.0;
      spec.simulation.frameMs = 8.0;
      spec.simulation.physicsStepMs = 0.5;
      spec.simulation.seed = 42;
      spec.simulation.scriptTimeoutMs = 250.0;
      spec.simulation.stopOnScriptError = false;
      spec.simulation.plugins.push_back("PinMAME");

      HeadlessSimSpec::Action input;
      input.type = HeadlessSimSpec::ActionType::Input;
      input.atMs = 100.0;
      input.action = "RightFlipper";
      input.state = true;
      spec.actions.push_back(input);

      HeadlessSimSpec::Action ball;
      ball.type = HeadlessSimSpec::ActionType::BallCreate;
      ball.atMs = 200.0;
      ball.x = 400.0;
      ball.y = 800.0;
      ball.z = 30.0;
      ball.vx = 1.0;
      ball.vy = -2.0;
      ball.vz = 3.0;
      ball.radius = 24.0;
      ball.mass = 1.5;
      spec.actions.push_back(ball);

      HeadlessSimSpec::Action call;
      call.type = HeadlessSimSpec::ActionType::ScriptCall;
      call.atMs = 300.0;
      call.name = "DoThing";
      HeadlessSimSpec::ScriptArgument nullArg;
      call.args.push_back(nullArg);
      HeadlessSimSpec::ScriptArgument boolArg;
      boolArg.type = HeadlessSimSpec::ScriptArgument::Type::Boolean;
      boolArg.boolValue = true;
      call.args.push_back(boolArg);
      HeadlessSimSpec::ScriptArgument numberArg;
      numberArg.type = HeadlessSimSpec::ScriptArgument::Type::Number;
      numberArg.numberValue = 12.5;
      call.args.push_back(numberArg);
      HeadlessSimSpec::ScriptArgument stringArg;
      stringArg.type = HeadlessSimSpec::ScriptArgument::Type::String;
      stringArg.stringValue = "score";
      call.args.push_back(stringArg);
      spec.actions.push_back(call);

      HeadlessSimSpec::Action eval;
      eval.type = HeadlessSimSpec::ActionType::ScriptEval;
      eval.atMs = 400.0;
      eval.code = "X = 2";
      spec.actions.push_back(eval);

      HeadlessSimSpec::Action snapshot;
      snapshot.type = HeadlessSimSpec::ActionType::Snapshot;
      snapshot.atMs = 500.0;
      snapshot.full = true;
      spec.actions.push_back(snapshot);

      spec.sampling.everyMs = 50.0;
      spec.sampling.include = { "balls", "script" };
      spec.output = dir / "sim.jsonl";

      spec.Save(filename);
      const HeadlessSimSpec loaded = HeadlessSimSpec::Load(filename);
      CHECK(loaded.version == 1);
      CHECK(loaded.table == spec.table);
      CHECK(loaded.ini == spec.ini);
      CHECK(loaded.tableIni == spec.tableIni);
      CHECK(loaded.scripts == spec.scripts);
      CHECK(loaded.simulation.durationMs == doctest::Approx(2500.0));
      CHECK(loaded.simulation.frameMs == doctest::Approx(8.0));
      CHECK(loaded.simulation.physicsStepMs == doctest::Approx(0.5));
      CHECK(loaded.simulation.seed == 42);
      CHECK(loaded.simulation.scriptTimeoutMs == doctest::Approx(250.0));
      CHECK_FALSE(loaded.simulation.stopOnScriptError);
      CHECK(loaded.simulation.plugins == std::vector<std::string> { "PinMAME" });
      CHECK(loaded.actions == spec.actions);
      CHECK(loaded.sampling.everyMs == doctest::Approx(50.0));
      CHECK(loaded.sampling.include == spec.sampling.include);
      CHECK(loaded.output == spec.output);
   }

   SUBCASE("relative paths resolve against the specification folder")
   {
      const std::filesystem::path dir = GetTestTmpDir() / "headlesssimspec-relative";
      const std::filesystem::path filename = WriteSpec(dir, "sim.json", R"({
         "version": 1,
         "table": "tables/test.vpx",
         "ini": "cfg/VPinballX.ini",
         "tableIni": "cfg/table.ini",
         "scripts": ["scripts/a.vbs", "scripts/sub/../b.vbs"],
         "output": "out/sim.jsonl"
      })");

      const HeadlessSimSpec spec = HeadlessSimSpec::Load(filename);
      CHECK(spec.table == dir / "tables" / "test.vpx");
      CHECK(spec.ini == dir / "cfg" / "VPinballX.ini");
      CHECK(spec.tableIni == dir / "cfg" / "table.ini");
      REQUIRE(spec.scripts.size() == 2);
      CHECK(spec.scripts[0] == dir / "scripts" / "a.vbs");
      CHECK(spec.scripts[1] == dir / "scripts" / "b.vbs");
      CHECK(spec.output == dir / "out" / "sim.jsonl");
      CHECK(spec.actions.empty());
   }

   SUBCASE("validation rejects invalid specifications")
   {
      HeadlessSimSpec spec;
      spec.table = "table.vpx";
      std::string error;
      CHECK(spec.Validate(error));

      spec.version = 2;
      CHECK_FALSE(spec.Validate(error));
      spec.version = 1;

      spec.table.clear();
      CHECK_FALSE(spec.Validate(error));
      spec.table = "table.vpx";

      spec.simulation.durationMs = 0.0;
      CHECK_FALSE(spec.Validate(error));
      spec.simulation.durationMs = -1.0;
      CHECK_FALSE(spec.Validate(error));
      spec.simulation.durationMs = 10000.0;

      spec.simulation.frameMs = 0.0;
      CHECK_FALSE(spec.Validate(error));
      spec.simulation.frameMs = 16.6667;

      spec.simulation.physicsStepMs = 0.0;
      CHECK_FALSE(spec.Validate(error));
      spec.simulation.physicsStepMs = 1.0;

      spec.simulation.seed = -1;
      CHECK_FALSE(spec.Validate(error));
      spec.simulation.seed = 1;

      spec.simulation.scriptTimeoutMs = 0.0;
      CHECK_FALSE(spec.Validate(error));
      spec.simulation.scriptTimeoutMs = 1000.0;

      spec.simulation.plugins.push_back("");
      CHECK_FALSE(spec.Validate(error));
      spec.simulation.plugins[0] = "PinMAME";
      spec.simulation.plugins.push_back("PinMAME");
      CHECK_FALSE(spec.Validate(error));
      spec.simulation.plugins.clear();

      spec.scripts.push_back("driver.vbs");
      spec.scripts.push_back("driver.vbs");
      CHECK_FALSE(spec.Validate(error));
      spec.scripts.clear();

      spec.sampling.everyMs = 0.0;
      CHECK_FALSE(spec.Validate(error));
      spec.sampling.everyMs = 100.0;

      spec.sampling.include.push_back("unknown");
      CHECK_FALSE(spec.Validate(error));
      spec.sampling.include[0] = "balls";
      spec.sampling.include.push_back("balls");
      CHECK_FALSE(spec.Validate(error));
      spec.sampling.include.clear();

      HeadlessSimSpec::Action action;
      action.type = HeadlessSimSpec::ActionType::Input;
      action.atMs = 100.0;
      action.action = "LeftFlipper";
      spec.actions.push_back(action);
      CHECK(spec.Validate(error));

      spec.actions[0].atMs = -1.0;
      CHECK_FALSE(spec.Validate(error));
      spec.actions[0].atMs = spec.simulation.durationMs + 1.0;
      CHECK_FALSE(spec.Validate(error));
      spec.actions[0].atMs = 100.0;

      spec.actions[0].action.clear();
      CHECK_FALSE(spec.Validate(error));
      spec.actions[0] = action;

      HeadlessSimSpec::Action ball;
      ball.type = HeadlessSimSpec::ActionType::BallCreate;
      ball.atMs = 100.0;
      ball.x = 0.0;
      ball.y = 0.0;
      ball.radius = 0.0;
      spec.actions[0] = ball;
      CHECK_FALSE(spec.Validate(error));
      ball.radius = 25.0;
      ball.mass = 0.0;
      spec.actions[0] = ball;
      CHECK_FALSE(spec.Validate(error));
      ball.mass = 1.0;
      ball.x = std::numeric_limits<double>::quiet_NaN();
      spec.actions[0] = ball;
      CHECK_FALSE(spec.Validate(error));
      ball.x = 0.0;
      spec.actions[0] = ball;
      CHECK(spec.Validate(error));

      HeadlessSimSpec::Action call;
      call.type = HeadlessSimSpec::ActionType::ScriptCall;
      call.atMs = 100.0;
      call.name = "";
      spec.actions[0] = call;
      CHECK_FALSE(spec.Validate(error));
      call.name = "TestGetScore";
      HeadlessSimSpec::ScriptArgument argument;
      argument.type = HeadlessSimSpec::ScriptArgument::Type::Number;
      argument.numberValue = std::numeric_limits<double>::infinity();
      call.args.push_back(argument);
      spec.actions[0] = call;
      CHECK_FALSE(spec.Validate(error));
      call.args.clear();
      spec.actions[0] = call;
      CHECK(spec.Validate(error));

      HeadlessSimSpec::Action eval;
      eval.type = HeadlessSimSpec::ActionType::ScriptEval;
      eval.atMs = 100.0;
      eval.code = "";
      spec.actions[0] = eval;
      CHECK_FALSE(spec.Validate(error));
      eval.code = "X = 1";
      spec.actions[0] = eval;
      CHECK(spec.Validate(error));
   }

   SUBCASE("load rejects malformed specifications")
   {
      const std::filesystem::path dir = GetTestTmpDir() / "headlesssimspec-invalid";
      const auto expectInvalid = [&dir](const std::string& name, const std::string& content)
      {
         const std::filesystem::path filename = WriteSpec(dir, name, content);
         CHECK_THROWS_AS(HeadlessSimSpec::Load(filename), std::runtime_error);
      };

      CHECK_THROWS_AS(HeadlessSimSpec::Load(dir / "missing.json"), std::runtime_error);

      expectInvalid("syntax.json", R"({ "version": 1, "table": )");
      expectInvalid("array.json", R"([1, 2, 3])");
      expectInvalid("missing-version.json", R"({ "table": "table.vpx" })");
      expectInvalid("float-version.json", R"({ "version": 1.5, "table": "table.vpx" })");
      expectInvalid("version2.json", R"({ "version": 2, "table": "table.vpx" })");
      expectInvalid("missing-table.json", R"({ "version": 1 })");
      expectInvalid("empty-table.json", R"({ "version": 1, "table": "" })");
      expectInvalid("table-type.json", R"({ "version": 1, "table": 42 })");
      expectInvalid("ini-type.json", MinimalSpecJson(R"("ini": 42)"));
      expectInvalid("empty-ini.json", MinimalSpecJson(R"("ini": "")"));
      expectInvalid("scripts-type.json", MinimalSpecJson(R"("scripts": "driver.vbs")"));
      expectInvalid("scripts-entry.json", MinimalSpecJson(R"("scripts": ["driver.vbs", 42])"));
      expectInvalid("scripts-empty.json", MinimalSpecJson(R"("scripts": [""])"));
      expectInvalid("scripts-duplicate.json", MinimalSpecJson(R"("scripts": ["driver.vbs", "driver.vbs"])"));
      expectInvalid("simulation-type.json", MinimalSpecJson(R"("simulation": [])"));
      expectInvalid("duration-type.json", MinimalSpecJson(R"("simulation": { "durationMs": "1000" })"));
      expectInvalid("duration-zero.json", MinimalSpecJson(R"("simulation": { "durationMs": 0 })"));
      expectInvalid("frame-zero.json", MinimalSpecJson(R"("simulation": { "frameMs": 0 })"));
      expectInvalid("physics-zero.json", MinimalSpecJson(R"("simulation": { "physicsStepMs": 0 })"));
      expectInvalid("seed-float.json", MinimalSpecJson(R"("simulation": { "seed": 1.5 })"));
      expectInvalid("seed-negative.json", MinimalSpecJson(R"("simulation": { "seed": -1 })"));
      expectInvalid("timeout-zero.json", MinimalSpecJson(R"("simulation": { "scriptTimeoutMs": 0 })"));
      expectInvalid("stop-type.json", MinimalSpecJson(R"("simulation": { "stopOnScriptError": "yes" })"));
      expectInvalid("plugins-type.json", MinimalSpecJson(R"("simulation": { "plugins": "PinMAME" })"));
      expectInvalid("plugins-entry.json", MinimalSpecJson(R"("simulation": { "plugins": [42] })"));
      expectInvalid("plugins-empty.json", MinimalSpecJson(R"("simulation": { "plugins": [""] })"));
      expectInvalid("plugins-duplicate.json", MinimalSpecJson(R"("simulation": { "plugins": ["PinMAME", "PinMAME"] })"));
      expectInvalid("actions-type.json", MinimalSpecJson(R"("actions": {})"));
      expectInvalid("action-type.json", MinimalSpecJson(R"("actions": [42])"));
      expectInvalid("action-missing-type.json", MinimalSpecJson(R"("actions": [{ "atMs": 0 }])"));
      expectInvalid("action-unknown-type.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "capture" }])"));
      expectInvalid("action-missing-time.json", MinimalSpecJson(R"("actions": [{ "type": "snapshot" }])"));
      expectInvalid("action-time-negative.json", MinimalSpecJson(R"("actions": [{ "atMs": -1, "type": "snapshot" }])"));
      expectInvalid("action-time-late.json", MinimalSpecJson(R"("actions": [{ "atMs": 10001, "type": "snapshot" }])"));
      expectInvalid("input-missing-action.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "input", "state": true }])"));
      expectInvalid("input-missing-state.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "input", "action": "LeftFlipper" }])"));
      expectInvalid("input-state-type.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "input", "action": "LeftFlipper", "state": 1 }])"));
      expectInvalid("ball-missing-x.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "ball.create", "y": 900 }])"));
      expectInvalid("ball-x-type.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "ball.create", "x": "500", "y": 900 }])"));
      expectInvalid("ball-radius-zero.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "ball.create", "x": 500, "y": 900, "radius": 0 }])"));
      expectInvalid("ball-mass-zero.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "ball.create", "x": 500, "y": 900, "mass": 0 }])"));
      expectInvalid("call-missing-name.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "script.call", "args": [] }])"));
      expectInvalid("call-args-type.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "script.call", "name": "Test", "args": {} }])"));
      expectInvalid("call-arg-type.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "script.call", "name": "Test", "args": [{ "nested": true }] }])"));
      expectInvalid("eval-missing-code.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "script.eval" }])"));
      expectInvalid("snapshot-full-type.json", MinimalSpecJson(R"("actions": [{ "atMs": 0, "type": "snapshot", "full": "yes" }])"));
      expectInvalid("sampling-type.json", MinimalSpecJson(R"("sampling": [])"));
      expectInvalid("sampling-every-type.json", MinimalSpecJson(R"("sampling": { "everyMs": "100" })"));
      expectInvalid("sampling-every-zero.json", MinimalSpecJson(R"("sampling": { "everyMs": 0 })"));
      expectInvalid("sampling-include-type.json", MinimalSpecJson(R"("sampling": { "include": "balls" })"));
      expectInvalid("sampling-include-entry.json", MinimalSpecJson(R"("sampling": { "include": [42] })"));
      expectInvalid("sampling-include-unknown.json", MinimalSpecJson(R"("sampling": { "include": ["dmd"] })"));
      expectInvalid("sampling-include-duplicate.json", MinimalSpecJson(R"("sampling": { "include": ["balls", "balls"] })"));
      expectInvalid("output-type.json", MinimalSpecJson(R"("output": 42)"));
      expectInvalid("output-empty.json", MinimalSpecJson(R"("output": "")"));
   }
}
