// license:GPLv3+

#pragma once

// Context aware completion and hover help for the live editor's script pane.
//
// Pure logic (no ImGui) on top of the script model and API index. Positions are a zero-based line and
// byte column in the script text. When the context can not be resolved, nothing is proposed/described.

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "ScriptAnalysis.h"
#include "ScriptApi.h"

namespace VPX::EditorUI
{

// Read access to the lines of a script (zero-based, without line ends), so that a caller can serve them from its own storage
// (e.g. the code editor widget) instead of copying the whole script: only the lines around the position are read
struct ScriptLines
{
   size_t count = 0;
   std::function<std::string(size_t)> get;
};

struct ScriptWord
{
   std::string word; // Identifier at the position, empty when there is none in the code (comment, string, number,...)
   std::vector<std::string> chain; // Objects it is a member of ("a.b.word" -> a, b; With blocks included)
   size_t start = 0; // Byte column of the word on its line
   bool member = false; // Preceded by a '.' (the chain is empty if what precedes it is unknown)
};

ScriptWord ScriptWordAt(std::string_view script, size_t line, size_t column);
ScriptWord ScriptWordAt(const ScriptLines &lines, size_t line, size_t column);

// Symbol of the table script visible under that name at the given line (locals, class members, top level)
const Symbol *FindVisibleSymbol(const ScriptModel &model, size_t line, std::string_view name);

// Members of the object designated by a chain at the given line ('Me' inside a class included), empty when its type is unknown
std::vector<const Symbol *> ScriptMembers(const ScriptModel &model, const ScriptApi &api, size_t line, const std::vector<std::string> &chain);

struct ScriptCompletion
{
   std::string text;
   std::string label;
};

// Suggestions for the word ending at the position, sorted by name
std::vector<ScriptCompletion> CompleteScript(const ScriptModel &model, const ScriptApi &api, std::string_view script, size_t line, size_t column);
std::vector<ScriptCompletion> CompleteScript(const ScriptModel &model, const ScriptApi &api, const ScriptLines &lines, size_t line, size_t column);

struct ScriptHint
{
   std::string title; // Empty when there is nothing worth showing
   std::string detail;
};

// Help on the identifier at the position, only if it tells more than what is written there
ScriptHint DescribeScript(const ScriptModel &model, const ScriptApi &api, std::string_view script, size_t line, size_t column);
ScriptHint DescribeScript(const ScriptModel &model, const ScriptApi &api, const ScriptLines &lines, size_t line, size_t column);

}
