// license:GPLv3+

#pragma once

// Context aware completion and hover help for the live editor's script pane.
//
// Pure logic (no ImGui) on top of the script model and API index. Positions are a zero-based line and
// byte column in the script text. When the context can not be resolved, nothing is proposed/described.

#include <string>
#include <string_view>
#include <vector>

#include "ScriptAnalysis.h"
#include "ScriptApi.h"

namespace VPX::EditorUI
{

struct ScriptWord
{
   std::string word; // Identifier at the position, empty when there is none in the code (comment, string, number,...)
   std::vector<std::string> chain; // Objects it is a member of ("a.b.word" -> a, b; With blocks included)
   size_t start = 0; // Byte column of the word on its line
   bool member = false; // Preceded by a '.' (the chain is empty if what precedes it is unknown)
};

ScriptWord ScriptWordAt(std::string_view script, size_t line, size_t column);

// Symbol of the table script visible under that name at the given line (locals, class members, top level)
const Symbol *FindVisibleSymbol(const ScriptModel &model, size_t line, std::string_view name);

struct ScriptCompletion
{
   std::string text;
   std::string label;
};

// Suggestions for the word ending at the position, sorted by name
std::vector<ScriptCompletion> CompleteScript(const ScriptModel &model, const ScriptApi &api, std::string_view script, size_t line, size_t column);

struct ScriptHint
{
   std::string title; // Empty when there is nothing worth showing
   std::string detail;
};

// Help on the identifier at the position, only if it tells more than what is written there
ScriptHint DescribeScript(const ScriptModel &model, const ScriptApi &api, std::string_view script, size_t line, size_t column);

}
