// license:GPLv3+

#pragma once

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

// Versioned specification for the display-less simulation mode (-HeadlessSim).
// Paths are resolved relative to the specification file directory when loaded.
class HeadlessSimSpec
{
public:
   enum class ActionType
   {
      Input,
      BallCreate,
      ScriptCall,
      ScriptEval,
      Snapshot
   };

   // Scalar argument passed to a script.call action.
   struct ScriptArgument
   {
      enum class Type
      {
         Null,
         Boolean,
         Number,
         String
      };

      Type type = Type::Null;
      bool boolValue = false;
      double numberValue = 0.0;
      std::string stringValue;

      bool operator==(const ScriptArgument&) const = default;
   };

   struct Action
   {
      ActionType type = ActionType::Snapshot;
      double atMs = 0.0;

      // input
      std::string action;
      bool state = false;

      // ball.create
      double x = 0.0;
      double y = 0.0;
      double z = 25.0;
      double vx = 0.0;
      double vy = 0.0;
      double vz = 0.0;
      double radius = 25.0;
      double mass = 1.0;

      // script.call
      std::string name;
      std::vector<ScriptArgument> args;

      // script.eval
      std::string code;

      // snapshot
      bool full = false;

      bool operator==(const Action&) const = default;
   };

   struct Simulation
   {
      double durationMs = 10000.0;
      double frameMs = 16.6667;
      double physicsStepMs = 1.0;
      std::int64_t seed = 1;
      double scriptTimeoutMs = 1000.0;
      bool stopOnScriptError = true;
      std::vector<std::string> plugins;
   };

   struct Sampling
   {
      double everyMs = 100.0;
      std::vector<std::string> include;
   };

   int version = 1;
   std::filesystem::path table;
   std::filesystem::path ini;
   std::filesystem::path tableIni;
   std::vector<std::filesystem::path> scripts;
   Simulation simulation;
   std::vector<Action> actions;
   Sampling sampling;
   std::filesystem::path output;
   std::filesystem::path sourceFile; // Load provenance, never serialized

   static HeadlessSimSpec Load(const std::filesystem::path& filename);
   void Save(const std::filesystem::path& filename) const;
   bool Validate(std::string& error, std::initializer_list<std::filesystem::path> additionalInputs = {}) const;

   static std::string GetActionTypeName(ActionType type);
   static bool TryParseActionType(const std::string& value, ActionType& type);
};
