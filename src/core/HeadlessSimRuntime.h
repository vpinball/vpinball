// license:GPLv3+

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct HeadlessSimScriptMessage
{
   std::string kind; // "marker"
   std::string name;
   std::string value;
};

struct HeadlessSimScriptError
{
   int type = 0; // ScriptInterpreter::ErrorType (Compile/Runtime/DebugConsole)
   int line = 0;
   int column = 0;
   std::string description;
   std::vector<std::string> stack;
};

// Shared headless script/runner state. The HeadlessSim runner owns one instance and passes it to the
// Player/GameSession so the VPXSim script bridge and script error handler can feed observations and
// abort/error requests back to the simulation loop.
class HeadlessSimRuntime final
{
public:
   void SetScriptTimeoutUs(const uint64_t timeoutUs) { m_scriptTimeoutUs = timeoutUs; }
   uint64_t GetScriptTimeoutUs() const { return m_scriptTimeoutUs; }
   void MarkScriptTimeout() { m_scriptTimeout = true; }
   bool WasScriptTimeout() const { return m_scriptTimeout; }
   void ClearScriptTimeout() { m_scriptTimeout = false; }
public:
   void SetState(const std::string& key, const std::string& value) { m_state[key] = value; }
   void Emit(const std::string& name, const std::string& value) { m_messages.push_back({ "marker", name, value }); }
   void Abort(const std::string& reason)
   {
      if (m_abortReason.empty())
         m_abortReason = reason.empty() ? std::string("VPXSim.Abort") : reason;
   }
   void ReportScriptError(const int type, const int line, const int column, const std::string& description, const std::vector<std::string>& stack)
   {
      m_errors.push_back({ type, line, column, description, stack });
      m_scriptErrorCount++;
   }

   bool IsAborted() const { return !m_abortReason.empty(); }
   const std::string& GetAbortReason() const { return m_abortReason; }
   const std::map<std::string, std::string>& GetState() const { return m_state; }
   uint64_t GetScriptErrorCount() const { return m_scriptErrorCount; }
   const std::vector<HeadlessSimScriptError>& GetScriptErrors() const { return m_errors; }
   std::vector<HeadlessSimScriptMessage> DrainMessages()
   {
      std::vector<HeadlessSimScriptMessage> messages = std::move(m_messages);
      m_messages.clear();
      return messages;
   }
   std::vector<HeadlessSimScriptError> DrainScriptErrors()
   {
      std::vector<HeadlessSimScriptError> errors = std::move(m_errors);
      m_errors.clear();
      return errors;
   }

private:
   std::map<std::string, std::string> m_state;
   std::vector<HeadlessSimScriptMessage> m_messages;
   std::vector<HeadlessSimScriptError> m_errors;
   std::string m_abortReason;
   uint64_t m_scriptErrorCount = 0;
   uint64_t m_scriptTimeoutUs = 0;
   bool m_scriptTimeout = false;
};
