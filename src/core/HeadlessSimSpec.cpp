// license:GPLv3+

#include "core/stdafx.h"
#include "HeadlessSimSpec.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <set>
#include <nlohmann/json.hpp>

using nlohmann::ordered_json;

namespace
{

constexpr double kMaxDurationMs = 60.0 * 60.0 * 1000.0; // 1 hour
constexpr double kMaxFrameMs = 1000.0;
constexpr double kMaxPhysicsStepMs = 1000.0;
constexpr double kMaxScriptTimeoutMs = 60.0 * 60.0 * 1000.0;
constexpr double kMaxSamplingEveryMs = 60.0 * 60.0 * 1000.0;
constexpr std::int64_t kMaxSeed = 0xFFFFFFFFll;
constexpr double kMaxCoordinate = 1000000.0;
constexpr double kMaxVelocity = 1000000.0;
constexpr double kMaxBallRadius = 1000.0;
constexpr double kMaxBallMass = 1000.0;

std::filesystem::path ResolvePath(const std::filesystem::path& baseDir, std::filesystem::path path)
{
   if (!path.empty() && path.is_relative())
      path = baseDir / path;
   return path.lexically_normal();
}

std::string GetRequiredString(const ordered_json& object, const char* key, const std::string& context)
{
   const auto it = object.find(key);
   if (it == object.end())
      throw std::runtime_error(context + " is missing '" + key + "'");
   if (!it->is_string())
      throw std::runtime_error(context + " field '" + key + "' must be a string");
   std::string value = it->get<std::string>();
   if (value.empty())
      throw std::runtime_error(context + " field '" + key + "' must not be empty");
   return value;
}

double GetRequiredNumber(const ordered_json& object, const char* key, const std::string& context)
{
   const auto it = object.find(key);
   if (it == object.end())
      throw std::runtime_error(context + " is missing '" + key + "'");
   if (!it->is_number())
      throw std::runtime_error(context + " field '" + key + "' must be a number");
   const double value = it->get<double>();
   if (!std::isfinite(value))
      throw std::runtime_error(context + " field '" + key + "' must be a finite number");
   return value;
}

double GetOptionalNumber(const ordered_json& object, const char* key, double fallback, const std::string& context)
{
   const auto it = object.find(key);
   if (it == object.end())
      return fallback;
   if (!it->is_number())
      throw std::runtime_error(context + " field '" + key + "' must be a number");
   const double value = it->get<double>();
   if (!std::isfinite(value))
      throw std::runtime_error(context + " field '" + key + "' must be a finite number");
   return value;
}

bool GetRequiredBool(const ordered_json& object, const char* key, const std::string& context)
{
   const auto it = object.find(key);
   if (it == object.end())
      throw std::runtime_error(context + " is missing '" + key + "'");
   if (!it->is_boolean())
      throw std::runtime_error(context + " field '" + key + "' must be a boolean");
   return it->get<bool>();
}

bool GetOptionalBool(const ordered_json& object, const char* key, bool fallback, const std::string& context)
{
   const auto it = object.find(key);
   if (it == object.end())
      return fallback;
   if (!it->is_boolean())
      throw std::runtime_error(context + " field '" + key + "' must be a boolean");
   return it->get<bool>();
}

std::int64_t GetOptionalSeed(const ordered_json& object, const char* key, std::int64_t fallback, const std::string& context)
{
   const auto it = object.find(key);
   if (it == object.end())
      return fallback;
   if (!it->is_number_integer())
      throw std::runtime_error(context + " field '" + key + "' must be an integer");
   if (it->is_number_unsigned())
   {
      const std::uint64_t value = it->get<std::uint64_t>();
      if (value > static_cast<std::uint64_t>(kMaxSeed))
         throw std::runtime_error(context + " field '" + key + "' is out of range");
      return static_cast<std::int64_t>(value);
   }
   const std::int64_t value = it->get<std::int64_t>();
   if (value < 0 || value > kMaxSeed)
      throw std::runtime_error(context + " field '" + key + "' is out of range");
   return value;
}

std::filesystem::path GetOptionalPath(const ordered_json& object, const char* key, const std::filesystem::path& baseDir, const std::string& context)
{
   const auto it = object.find(key);
   if (it == object.end())
      return {};
   if (!it->is_string())
      throw std::runtime_error(context + " field '" + key + "' must be a string");
   const std::string value = it->get<std::string>();
   if (value.empty())
      throw std::runtime_error(context + " field '" + key + "' must not be empty");
   return ResolvePath(baseDir, PathFromUTF8(value));
}

bool IsValidSamplingCategory(const std::string& category)
{
   return category == "balls" || category == "flippers" || category == "lights" || category == "script" || category == "collisions";
}

bool IsFiniteInRange(double value, double minValue, double maxValue)
{
   return std::isfinite(value) && value >= minValue && value <= maxValue;
}

} // namespace

HeadlessSimSpec HeadlessSimSpec::Load(const std::filesystem::path& filename)
{
   std::ifstream input(filename, std::ios::binary);
   if (!input.is_open())
      throw std::runtime_error("Unable to open headless simulation specification '" + PathToUTF8(filename) + '\'');

   std::stringstream buffer;
   buffer << input.rdbuf();

   ordered_json doc;
   try
   {
      doc = ordered_json::parse(buffer.str(), nullptr, true, true);
   }
   catch (const std::exception& e)
   {
      throw std::runtime_error("Invalid headless simulation specification '" + PathToUTF8(filename) + "': " + e.what());
   }
   if (!doc.is_object())
      throw std::runtime_error("Headless simulation specification must be a JSON object");

   const std::string context = "Headless simulation specification";
   HeadlessSimSpec spec;
   spec.sourceFile = std::filesystem::absolute(filename);
   const std::filesystem::path baseDir = filename.parent_path();

   const auto versionIt = doc.find("version");
   if (versionIt == doc.end())
      throw std::runtime_error("Headless simulation specification does not define a version");
   if (!versionIt->is_number_integer())
      throw std::runtime_error("Headless simulation specification version must be an integer");
   if (versionIt->is_number_unsigned())
   {
      const std::uint64_t version = versionIt->get<std::uint64_t>();
      if (version > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
         throw std::runtime_error("Unsupported headless simulation specification version " + std::to_string(version));
      spec.version = static_cast<int>(version);
   }
   else
   {
      const std::int64_t version = versionIt->get<std::int64_t>();
      if (version < std::numeric_limits<int>::min() || version > std::numeric_limits<int>::max())
         throw std::runtime_error("Unsupported headless simulation specification version " + std::to_string(version));
      spec.version = static_cast<int>(version);
   }

   const auto tableIt = doc.find("table");
   if (tableIt == doc.end() || !tableIt->is_string() || tableIt->get<std::string>().empty())
      throw std::runtime_error("Headless simulation specification does not define a table");
   spec.table = ResolvePath(baseDir, PathFromUTF8(tableIt->get<std::string>()));

   spec.ini = GetOptionalPath(doc, "ini", baseDir, context);
   spec.tableIni = GetOptionalPath(doc, "tableIni", baseDir, context);

   if (const auto scriptsIt = doc.find("scripts"); scriptsIt != doc.end())
   {
      if (!scriptsIt->is_array())
         throw std::runtime_error(context + " field 'scripts' must be an array");
      for (const auto& scriptJson : *scriptsIt)
      {
         if (!scriptJson.is_string())
            throw std::runtime_error(context + " script entries must be strings");
         const std::string scriptPath = scriptJson.get<std::string>();
         if (scriptPath.empty())
            throw std::runtime_error(context + " script paths must not be empty");
         spec.scripts.push_back(ResolvePath(baseDir, PathFromUTF8(scriptPath)));
      }
   }

   if (const auto simulationIt = doc.find("simulation"); simulationIt != doc.end())
   {
      if (!simulationIt->is_object())
         throw std::runtime_error(context + " field 'simulation' must be an object");
      const std::string simulationContext = "Headless simulation settings";
      spec.simulation.durationMs = GetOptionalNumber(*simulationIt, "durationMs", spec.simulation.durationMs, simulationContext);
      spec.simulation.frameMs = GetOptionalNumber(*simulationIt, "frameMs", spec.simulation.frameMs, simulationContext);
      spec.simulation.physicsStepMs = GetOptionalNumber(*simulationIt, "physicsStepMs", spec.simulation.physicsStepMs, simulationContext);
      spec.simulation.seed = GetOptionalSeed(*simulationIt, "seed", spec.simulation.seed, simulationContext);
      spec.simulation.scriptTimeoutMs = GetOptionalNumber(*simulationIt, "scriptTimeoutMs", spec.simulation.scriptTimeoutMs, simulationContext);
      spec.simulation.stopOnScriptError = GetOptionalBool(*simulationIt, "stopOnScriptError", spec.simulation.stopOnScriptError, simulationContext);
      if (const auto pluginsIt = simulationIt->find("plugins"); pluginsIt != simulationIt->end())
      {
         if (!pluginsIt->is_array())
            throw std::runtime_error(simulationContext + " field 'plugins' must be an array");
         for (const auto& pluginJson : *pluginsIt)
         {
            if (!pluginJson.is_string())
               throw std::runtime_error(simulationContext + " plugin entries must be strings");
            const std::string plugin = pluginJson.get<std::string>();
            if (plugin.empty())
               throw std::runtime_error(simulationContext + " plugin names must not be empty");
            spec.simulation.plugins.push_back(plugin);
         }
      }
   }

   if (const auto actionsIt = doc.find("actions"); actionsIt != doc.end())
   {
      if (!actionsIt->is_array())
         throw std::runtime_error(context + " field 'actions' must be an array");
      size_t actionIndex = 0;
      for (const auto& actionJson : *actionsIt)
      {
         const std::string actionContext = "Headless simulation action " + std::to_string(actionIndex++);
         if (!actionJson.is_object())
            throw std::runtime_error(actionContext + " must be an object");

         Action action;
         const std::string typeName = GetRequiredString(actionJson, "type", actionContext);
         if (!TryParseActionType(typeName, action.type))
            throw std::runtime_error("Invalid headless simulation action type '" + typeName + '\'');
         action.atMs = GetRequiredNumber(actionJson, "atMs", actionContext);

         switch (action.type)
         {
         case ActionType::Input:
            action.action = GetRequiredString(actionJson, "action", actionContext);
            action.state = GetRequiredBool(actionJson, "state", actionContext);
            break;
         case ActionType::BallCreate:
            action.x = GetRequiredNumber(actionJson, "x", actionContext);
            action.y = GetRequiredNumber(actionJson, "y", actionContext);
            action.z = GetOptionalNumber(actionJson, "z", action.z, actionContext);
            action.vx = GetOptionalNumber(actionJson, "vx", action.vx, actionContext);
            action.vy = GetOptionalNumber(actionJson, "vy", action.vy, actionContext);
            action.vz = GetOptionalNumber(actionJson, "vz", action.vz, actionContext);
            action.radius = GetOptionalNumber(actionJson, "radius", action.radius, actionContext);
            action.mass = GetOptionalNumber(actionJson, "mass", action.mass, actionContext);
            break;
         case ActionType::ScriptCall:
            action.name = GetRequiredString(actionJson, "name", actionContext);
            if (const auto argsIt = actionJson.find("args"); argsIt != actionJson.end())
            {
               if (!argsIt->is_array())
                  throw std::runtime_error(actionContext + " field 'args' must be an array");
               for (const auto& argJson : *argsIt)
               {
                  ScriptArgument argument;
                  if (argJson.is_null())
                  {
                     argument.type = ScriptArgument::Type::Null;
                  }
                  else if (argJson.is_boolean())
                  {
                     argument.type = ScriptArgument::Type::Boolean;
                     argument.boolValue = argJson.get<bool>();
                  }
                  else if (argJson.is_number())
                  {
                     const double value = argJson.get<double>();
                     if (!std::isfinite(value))
                        throw std::runtime_error(actionContext + " has a non-finite argument");
                     argument.type = ScriptArgument::Type::Number;
                     argument.numberValue = value;
                  }
                  else if (argJson.is_string())
                  {
                     argument.type = ScriptArgument::Type::String;
                     argument.stringValue = argJson.get<std::string>();
                  }
                  else
                  {
                     throw std::runtime_error(actionContext + " arguments must be null, boolean, number or string");
                  }
                  action.args.push_back(std::move(argument));
               }
            }
            break;
         case ActionType::ScriptEval:
            action.code = GetRequiredString(actionJson, "code", actionContext);
            break;
         case ActionType::Snapshot:
            action.full = GetOptionalBool(actionJson, "full", action.full, actionContext);
            break;
         }
         spec.actions.push_back(std::move(action));
      }
   }

   if (const auto samplingIt = doc.find("sampling"); samplingIt != doc.end())
   {
      if (!samplingIt->is_object())
         throw std::runtime_error(context + " field 'sampling' must be an object");
      const std::string samplingContext = "Headless simulation sampling";
      spec.sampling.everyMs = GetOptionalNumber(*samplingIt, "everyMs", spec.sampling.everyMs, samplingContext);
      if (const auto includeIt = samplingIt->find("include"); includeIt != samplingIt->end())
      {
         if (!includeIt->is_array())
            throw std::runtime_error(samplingContext + " field 'include' must be an array");
         for (const auto& includeJson : *includeIt)
         {
            if (!includeJson.is_string())
               throw std::runtime_error(samplingContext + " include entries must be strings");
            const std::string category = includeJson.get<std::string>();
            if (category.empty())
               throw std::runtime_error(samplingContext + " include entries must not be empty");
            spec.sampling.include.push_back(category);
         }
      }
   }

   spec.output = GetOptionalPath(doc, "output", baseDir, context);

   std::string error;
   if (!spec.Validate(error))
      throw std::runtime_error(error);
   return spec;
}

void HeadlessSimSpec::Save(const std::filesystem::path& filename) const
{
   ordered_json doc;
   doc["version"] = version;
   doc["table"] = PathToUTF8(table);
   if (!ini.empty())
      doc["ini"] = PathToUTF8(ini);
   if (!tableIni.empty())
      doc["tableIni"] = PathToUTF8(tableIni);

   ordered_json scriptsJson = ordered_json::array();
   for (const std::filesystem::path& script : scripts)
      scriptsJson.push_back(PathToUTF8(script));
   doc["scripts"] = scriptsJson;

   ordered_json simulationJson;
   simulationJson["durationMs"] = simulation.durationMs;
   simulationJson["frameMs"] = simulation.frameMs;
   simulationJson["physicsStepMs"] = simulation.physicsStepMs;
   simulationJson["seed"] = simulation.seed;
   simulationJson["scriptTimeoutMs"] = simulation.scriptTimeoutMs;
   simulationJson["stopOnScriptError"] = simulation.stopOnScriptError;
   ordered_json pluginsJson = ordered_json::array();
   for (const std::string& plugin : simulation.plugins)
      pluginsJson.push_back(plugin);
   simulationJson["plugins"] = pluginsJson;
   doc["simulation"] = simulationJson;

   ordered_json actionsJson = ordered_json::array();
   for (const Action& action : actions)
   {
      ordered_json actionJson;
      actionJson["atMs"] = action.atMs;
      actionJson["type"] = GetActionTypeName(action.type);
      switch (action.type)
      {
      case ActionType::Input:
         actionJson["action"] = action.action;
         actionJson["state"] = action.state;
         break;
      case ActionType::BallCreate:
         actionJson["x"] = action.x;
         actionJson["y"] = action.y;
         actionJson["z"] = action.z;
         actionJson["vx"] = action.vx;
         actionJson["vy"] = action.vy;
         actionJson["vz"] = action.vz;
         actionJson["radius"] = action.radius;
         actionJson["mass"] = action.mass;
         break;
      case ActionType::ScriptCall:
         actionJson["name"] = action.name;
         {
            ordered_json argsJson = ordered_json::array();
            for (const ScriptArgument& argument : action.args)
            {
               switch (argument.type)
               {
               case ScriptArgument::Type::Null:
                  argsJson.push_back(nullptr);
                  break;
               case ScriptArgument::Type::Boolean:
                  argsJson.push_back(argument.boolValue);
                  break;
               case ScriptArgument::Type::Number:
                  argsJson.push_back(argument.numberValue);
                  break;
               case ScriptArgument::Type::String:
                  argsJson.push_back(argument.stringValue);
                  break;
               }
            }
            actionJson["args"] = argsJson;
         }
         break;
      case ActionType::ScriptEval:
         actionJson["code"] = action.code;
         break;
      case ActionType::Snapshot:
         actionJson["full"] = action.full;
         break;
      }
      actionsJson.push_back(actionJson);
   }
   doc["actions"] = actionsJson;

   ordered_json samplingJson;
   samplingJson["everyMs"] = sampling.everyMs;
   ordered_json includeJson = ordered_json::array();
   for (const std::string& category : sampling.include)
      includeJson.push_back(category);
   samplingJson["include"] = includeJson;
   doc["sampling"] = samplingJson;

   if (!output.empty())
      doc["output"] = PathToUTF8(output);

   std::ofstream file(filename, std::ios::binary | std::ios::trunc);
   if (!file.is_open())
      throw std::runtime_error("Unable to write headless simulation specification '" + PathToUTF8(filename) + '\'');
   file << doc.dump(2);
}

bool HeadlessSimSpec::Validate(std::string& error, std::initializer_list<std::filesystem::path> additionalInputs) const
{
   const auto fail = [&error](const std::string& message)
   {
      error = message;
      return false;
   };

   if (version != 1)
      return fail("Unsupported headless simulation specification version " + std::to_string(version));
   if (table.empty())
      return fail("Headless simulation specification does not define a table");

   if (!output.empty())
   {
      const auto conflicts = [&](const std::filesystem::path& input)
      {
         if (input.empty())
            return false;
         if (output.lexically_normal() == input.lexically_normal())
            return true;
         std::error_code ec;
         if (!std::filesystem::exists(output, ec) || !std::filesystem::exists(input, ec))
            return static_cast<bool>(ec);
         const bool same = std::filesystem::equivalent(output, input, ec);
         return same || ec;
      };
      if (conflicts(sourceFile) || conflicts(table) || conflicts(ini) || conflicts(tableIni)
         || std::any_of(scripts.begin(), scripts.end(), conflicts)
         || std::any_of(additionalInputs.begin(), additionalInputs.end(), conflicts))
         return fail("Headless simulation output must be distinct from all input files");
   }

   if (!std::isfinite(simulation.durationMs) || simulation.durationMs <= 0.0 || simulation.durationMs > kMaxDurationMs)
      return fail("Headless simulation duration must be greater than 0 and at most 3600000 ms");
   if (!std::isfinite(simulation.frameMs) || simulation.frameMs <= 0.0 || simulation.frameMs > kMaxFrameMs)
      return fail("Headless simulation frame time must be greater than 0 and at most 1000 ms");
   if (!std::isfinite(simulation.physicsStepMs) || simulation.physicsStepMs <= 0.0 || simulation.physicsStepMs > kMaxPhysicsStepMs)
      return fail("Headless simulation physics step must be greater than 0 and at most 1000 ms");
   if (simulation.seed < 0 || simulation.seed > kMaxSeed)
      return fail("Headless simulation seed must be between 0 and 4294967295");
   if (!std::isfinite(simulation.scriptTimeoutMs) || simulation.scriptTimeoutMs <= 0.0 || simulation.scriptTimeoutMs > kMaxScriptTimeoutMs)
      return fail("Headless simulation script timeout must be greater than 0 and at most 3600000 ms");

   std::set<std::string> uniquePlugins;
   for (const std::string& plugin : simulation.plugins)
   {
      if (plugin.empty())
         return fail("Headless simulation plugin names must not be empty");
      if (!uniquePlugins.insert(plugin).second)
         return fail("Duplicate headless simulation plugin '" + plugin + '\'');
   }

   std::set<std::filesystem::path> uniqueScripts;
   for (const std::filesystem::path& script : scripts)
   {
      if (script.empty())
         return fail("Headless simulation script paths must not be empty");
      if (!uniqueScripts.insert(script.lexically_normal()).second)
         return fail("Duplicate headless simulation script '" + PathToUTF8(script) + '\'');
   }

   if (!std::isfinite(sampling.everyMs) || sampling.everyMs <= 0.0 || sampling.everyMs > kMaxSamplingEveryMs)
      return fail("Headless simulation sampling interval must be greater than 0 and at most 3600000 ms");
   std::set<std::string> uniqueInclude;
   for (const std::string& category : sampling.include)
   {
      if (!IsValidSamplingCategory(category))
         return fail("Invalid headless simulation sampling category '" + category + '\'');
      if (!uniqueInclude.insert(category).second)
         return fail("Duplicate headless simulation sampling category '" + category + '\'');
   }

   for (size_t index = 0; index < actions.size(); ++index)
   {
      const Action& action = actions[index];
      const std::string actionContext = "Headless simulation action " + std::to_string(index);
      if (!std::isfinite(action.atMs) || action.atMs < 0.0 || action.atMs > simulation.durationMs)
         return fail(actionContext + " time must be between 0 and the simulation duration");

      switch (action.type)
      {
      case ActionType::Input:
         if (action.action.empty())
            return fail(actionContext + " input action name must not be empty");
         break;
      case ActionType::BallCreate:
         if (!IsFiniteInRange(action.x, -kMaxCoordinate, kMaxCoordinate) || !IsFiniteInRange(action.y, -kMaxCoordinate, kMaxCoordinate)
            || !IsFiniteInRange(action.z, -kMaxCoordinate, kMaxCoordinate))
            return fail(actionContext + " ball position is out of range");
         if (!IsFiniteInRange(action.vx, -kMaxVelocity, kMaxVelocity) || !IsFiniteInRange(action.vy, -kMaxVelocity, kMaxVelocity)
            || !IsFiniteInRange(action.vz, -kMaxVelocity, kMaxVelocity))
            return fail(actionContext + " ball velocity is out of range");
         if (!std::isfinite(action.radius) || action.radius <= 0.0 || action.radius > kMaxBallRadius)
            return fail(actionContext + " ball radius must be greater than 0 and at most 1000");
         if (!std::isfinite(action.mass) || action.mass <= 0.0 || action.mass > kMaxBallMass)
            return fail(actionContext + " ball mass must be greater than 0 and at most 1000");
         break;
      case ActionType::ScriptCall:
         if (action.name.empty())
            return fail(actionContext + " script call name must not be empty");
         for (const ScriptArgument& argument : action.args)
         {
            switch (argument.type)
            {
            case ScriptArgument::Type::Null:
            case ScriptArgument::Type::Boolean:
            case ScriptArgument::Type::String:
               break;
            case ScriptArgument::Type::Number:
               if (!std::isfinite(argument.numberValue))
                  return fail(actionContext + " has a non-finite argument");
               break;
            default:
               return fail(actionContext + " has an invalid argument type");
            }
         }
         break;
      case ActionType::ScriptEval:
         if (action.code.empty())
            return fail(actionContext + " script code must not be empty");
         break;
      case ActionType::Snapshot:
         break;
      default:
         return fail(actionContext + " has an invalid action type");
      }
   }

   return true;
}

std::string HeadlessSimSpec::GetActionTypeName(ActionType type)
{
   switch (type)
   {
   case ActionType::Input: return "input";
   case ActionType::BallCreate: return "ball.create";
   case ActionType::ScriptCall: return "script.call";
   case ActionType::ScriptEval: return "script.eval";
   case ActionType::Snapshot: return "snapshot";
   }
   return "unknown";
}

bool HeadlessSimSpec::TryParseActionType(const std::string& value, ActionType& type)
{
   if (value == "input")
   {
      type = ActionType::Input;
      return true;
   }
   if (value == "ball.create")
   {
      type = ActionType::BallCreate;
      return true;
   }
   if (value == "script.call")
   {
      type = ActionType::ScriptCall;
      return true;
   }
   if (value == "script.eval")
   {
      type = ActionType::ScriptEval;
      return true;
   }
   if (value == "snapshot")
   {
      type = ActionType::Snapshot;
      return true;
   }
   return false;
}
