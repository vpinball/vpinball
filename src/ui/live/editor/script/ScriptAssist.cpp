// license:GPLv3+

#include "core/stdafx.h"
#include "ScriptAssist.h"

#include "textedit/VbsLex.h"
#include "textedit/languages/TextEditorVbs.h"

#include <unordered_set>

namespace VPX::EditorUI
{

namespace
{

   std::string Lower(const std::string_view s)
   {
      std::string r(s);
      for (char &c : r)
         c = static_cast<char>(VbsLex::ToLower(c));
      return r;
   }

   std::vector<std::string_view> SplitLines(const std::string_view script)
   {
      std::vector<std::string_view> lines;
      for (size_t pos = 0; pos <= script.size();)
      {
         const size_t eol = std::min(script.find('\n', pos), script.size());
         std::string_view line = script.substr(pos, eol - pos);
         if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
         lines.push_back(line);
         pos = eol + 1;
      }
      return lines;
   }

   // Lower case identifiers (and numbers) of a piece of masked code
   std::vector<std::string> Words(const std::string_view code)
   {
      std::vector<std::string> words;
      for (size_t i = 0; i < code.size();)
      {
         if (!VbsLex::IsIdentChar(code[i]))
         {
            ++i;
            continue;
         }
         const size_t start = i;
         while (i < code.size() && VbsLex::IsIdentChar(code[i]))
            ++i;
         words.push_back(Lower(code.substr(start, i - start)));
      }
      return words;
   }

   bool IsContinued(const std::string_view mask)
   {
      const size_t last = mask.find_last_not_of(" \t\x01");
      return last != std::string_view::npos && mask[last] == '_' && (last == 0 || !VbsLex::IsIdentChar(mask[last - 1]));
   }

   // Parses the "a.b(1)." prefix ending right before `end` into chain (outermost first). Returns false for
   // a member of something unknown, sets `leadingDot` if the chain starts with a '.' (With block).
   // The names of calls and collection/array items get a "()" suffix: their type is unknown
   bool ParseChain(const std::string_view code, size_t end, std::vector<std::string> &chain, bool &leadingDot)
   {
      leadingDot = false;
      while (end > 0 && code[end - 1] == '.')
      {
         size_t p = end - 1;
         const bool indexed = p > 0 && code[p - 1] == ')';
         if (indexed)
         {
            int depth = 0;
            do
            {
               --p;
               depth += code[p] == ')' ? 1 : code[p] == '(' ? -1 : 0;
            } while (p > 0 && depth > 0);
         }
         const size_t nameEnd = p;
         while (p > 0 && VbsLex::IsIdentChar(code[p - 1]))
            --p;
         if (p == nameEnd)
         {
            leadingDot = !indexed;
            return !indexed;
         }
         chain.insert(chain.begin(), std::string(code.substr(p, nameEnd - p)) + (indexed ? "()" : ""));
         end = p;
      }
      return true;
   }

   // Object chain of the innermost With block open at the given line
   std::vector<std::string> WithTarget(const std::vector<std::string_view> &lines, size_t line)
   {
      int closed = 0;
      while (line-- > 0)
      {
         const std::string mask = MaskNonCode(lines[line]);
         const std::vector<std::string> words = Words(mask);
         if (words.size() >= 2 && words[0] == "end")
         {
            if (words[1] == "with")
               ++closed;
            else if (words[1] == "sub" || words[1] == "function" || words[1] == "property")
               break;
         }
         else if (!words.empty() && words[0] == "with" && closed-- == 0)
         {
            const size_t end = mask.find_last_not_of(" \t\x01") + 1;
            size_t start = end;
            while (start > 0 && mask[start - 1] != ' ' && mask[start - 1] != '\t')
               --start;
            const std::string target = mask.substr(start, end - start) + '.';
            std::vector<std::string> chain;
            bool leadingDot = false;
            if (!ParseChain(target, target.size(), chain, leadingDot))
               return {};
            if (leadingDot)
            {
               const std::vector<std::string> outer = WithTarget(lines, line);
               if (outer.empty())
                  return {};
               chain.insert(chain.begin(), outer.begin(), outer.end());
            }
            return chain;
         }
      }
      return {};
   }

   // Resolves the chain before a word starting at `start`, With block included. Empty when unknown
   std::vector<std::string> ChainAt(const std::vector<std::string_view> &lines, const size_t line, const std::string_view mask, const size_t start)
   {
      std::vector<std::string> chain;
      bool leadingDot = false;
      if (!ParseChain(mask, start, chain, leadingDot))
         return {};
      if (leadingDot)
      {
         const std::vector<std::string> target = WithTarget(lines, line);
         if (target.empty())
            return {};
         chain.insert(chain.begin(), target.begin(), target.end());
      }
      return chain;
   }

   // Innermost Sub/Function/Property/Class containing the line, -1 at top level
   int ScopeAt(const ScriptModel &model, const size_t line)
   {
      int scope = -1;
      for (size_t i = 0; i < model.Symbols().size(); ++i)
      {
         const Symbol &s = model.Symbols()[i];
         if (s.kind != SymbolKind::Dim && s.kind != SymbolKind::Const && static_cast<size_t>(s.line) <= line && line <= static_cast<size_t>(s.endLine))
            scope = static_cast<int>(i);
      }
      return scope;
   }

   bool IsInScope(const ScriptModel &model, int scope, const int parent)
   {
      while (scope >= 0 && scope != parent)
         scope = model.Symbols()[static_cast<size_t>(scope)].parent;
      return scope == parent;
   }

   // Parameter names of a "Sub x(ByVal a, b())" declaration
   std::vector<std::string> Parameters(const std::string_view signature)
   {
      std::vector<std::string> params;
      const size_t open = signature.find('(');
      const size_t close = signature.rfind(')');
      if (open == std::string_view::npos || close == std::string_view::npos || close < open)
         return params;
      for (const std::string &word : Words(signature.substr(open + 1, close - open - 1)))
         if (word != "byval" && word != "byref")
            params.push_back(word);
      return params;
   }

   std::vector<std::string> ScopeParameters(const ScriptModel &model, const int scope)
   {
      if (scope < 0 || model.Symbols()[static_cast<size_t>(scope)].kind == SymbolKind::Class)
         return {};
      return Parameters(model.Symbols()[static_cast<size_t>(scope)].signature);
   }

   bool IsScriptSymbol(const ScriptModel &model, const Symbol *s) { return !model.Symbols().empty() && s >= model.Symbols().data() && s < model.Symbols().data() + model.Symbols().size(); }

   // Members of the object designated by the chain, empty when its type is unknown
   std::vector<const Symbol *> Members(const ScriptModel &model, const ScriptApi &api, const size_t line, const std::vector<std::string> &chain)
   {
      // The type of a member is not known: only the members of a named object can be listed
      if (chain.size() != 1 || chain[0].ends_with("()"))
         return {};
      const std::string name = Lower(chain[0]);
      int cls = ScopeAt(model, line);
      while (cls >= 0 && model.Symbols()[static_cast<size_t>(cls)].kind != SymbolKind::Class)
         cls = model.Symbols()[static_cast<size_t>(cls)].parent;
      std::vector<const Symbol *> members;
      if (name == "me" && cls >= 0)
      {
         for (const int child : model.Symbols()[static_cast<size_t>(cls)].children)
            members.push_back(&model.Symbols()[static_cast<size_t>(child)]);
      }
      else
         members = api.MembersOf(name, model);
      std::erase_if(members, [&](const Symbol *s)
         { return s->lowerName == "class_initialize" || s->lowerName == "class_terminate" || (Lower(s->signature).starts_with("private ") && (cls < 0 || s->parent != cls)); });
      return members;
   }

   std::string TypeName(const std::string &iface)
   {
      if (iface == "ITextbox")
         return "TextBox";
      if (iface == "ITable" || iface == "ITableGlobal")
         return "Table";
      return iface.starts_with('I') ? iface.substr(1) : iface;
   }

   // Members of the table global object are usable without an object name ("PlaySound", "ActiveBall",...)
   const ScriptApiInterface *TableGlobals() { return ScriptApi::FindInterface("ITableGlobal"); }

} // namespace

ScriptWord ScriptWordAt(const std::string_view script, const size_t line, size_t column)
{
   ScriptWord result;
   const std::vector<std::string_view> lines = SplitLines(script);
   if (line >= lines.size())
      return result;
   const std::string mask = MaskNonCode(lines[line]);
   column = std::min(column, mask.size());
   size_t start = column, end = column;
   while (start > 0 && VbsLex::IsIdentChar(mask[start - 1]))
      --start;
   while (end < mask.size() && VbsLex::IsIdentChar(mask[end]))
      ++end;
   if (start == end || !VbsLex::IsIdentStart(mask[start]))
      return result;
   result.word = lines[line].substr(start, end - start);
   result.start = start;
   result.member = start > 0 && mask[start - 1] == '.';
   if (result.member)
      result.chain = ChainAt(lines, line, mask, start);
   return result;
}

const Symbol *FindVisibleSymbol(const ScriptModel &model, const size_t line, const std::string_view name)
{
   const std::string lower = Lower(name);
   const Symbol *best = nullptr;
   const int scope = ScopeAt(model, line);
   for (const Symbol &s : model.Symbols())
      if (s.lowerName == lower && IsInScope(model, scope, s.parent) && (best == nullptr || s.parent > best->parent))
         best = &s;
   return best;
}

std::vector<ScriptCompletion> CompleteScript(const ScriptModel &model, const ScriptApi &api, const std::string_view script, const size_t line, size_t column)
{
   const std::vector<std::string_view> lines = SplitLines(script);
   if (line >= lines.size())
      return {};
   column = std::min(column, lines[line].size());
   const std::string mask = MaskNonCode(lines[line]);
   if (column > 0 && mask[column - 1] == '\x01')
      return {}; // In a comment or a string

   size_t start = column;
   while (start > 0 && VbsLex::IsIdentChar(mask[start - 1]))
      --start;
   const std::string prefix = Lower(std::string_view(mask).substr(start, column - start));
   if (!prefix.empty() && !VbsLex::IsIdentStart(prefix[0]))
      return {}; // In a number

   std::vector<ScriptCompletion> result;
   std::unordered_set<std::string> seen;
   const auto add = [&](const std::string &text, const std::string &label)
   {
      const std::string key = Lower(text);
      if (!text.empty() && key.starts_with(prefix) && seen.insert(key).second)
         result.push_back({ text, label });
   };
   const auto addSymbol = [&](const Symbol &s) { add(s.name, (s.signature.empty() ? s.name : s.signature) + "  \xe2\x80\x94 " + SymbolKindName(s.kind)); };
   const auto addKeywords = [&add](const std::initializer_list<const char *> keywords)
   {
      for (const char *kw : keywords)
         add(kw, kw + std::string("  \xe2\x80\x94 keyword"));
   };
   const auto finish = [&]() -> std::vector<ScriptCompletion>
   {
      // A fully typed word has nothing to complete: keep Enter for the new line
      if (std::ranges::any_of(result, [&prefix](const ScriptCompletion &c) { return Lower(c.text) == prefix; }))
         return {};
      std::ranges::sort(result, {}, [](const ScriptCompletion &c) { return Lower(c.text); });
      return std::move(result);
   };

   if (start > 0 && mask[start - 1] == '.')
   {
      for (const Symbol *s : Members(model, api, line, ChainAt(lines, line, mask, start)))
         addSymbol(*s);
      return finish();
   }

   // Words of the statement before the typed one, across ` _` continuations
   std::string statement = mask.substr(0, start);
   for (size_t l = line; l > 0; --l)
   {
      const std::string previous = MaskNonCode(lines[l - 1]);
      if (!IsContinued(previous))
         break;
      statement.insert(0, previous.substr(0, previous.find_last_of('_')) + ' ');
   }
   if (const size_t colon = statement.rfind(':'); colon != std::string::npos)
      statement.erase(0, colon + 1);
   std::vector<std::string> before = Words(statement);
   const bool modified = !before.empty() && (before[0] == "public" || before[0] == "private");
   if (modified)
      before.erase(before.begin());
   if (!before.empty() && before[0] == "default")
      before.erase(before.begin());
   const std::string first = before.empty() ? std::string() : before.front();
   const std::string last = before.empty() ? std::string() : before.back();
   const size_t lastChar = statement.find_last_not_of(" \t");

   // Positions where a given keyword or a new name is expected
   if (last == "end")
   {
      addKeywords({ "Sub", "Function", "If", "Select", "With", "Class", "Property" });
      return finish();
   }
   if (last == "exit")
   {
      addKeywords({ "Sub", "Function", "For", "Do", "Property" });
      return finish();
   }
   if (first == "sub" && before.size() == 1)
   {
      // Event handlers of the table parts
      for (const Symbol &part : api.Globals())
         if (const ScriptApiInterface *iface = api.InterfaceOfName(part.name); iface != nullptr)
            for (int i = 0; i < iface->eventCount; ++i)
            {
               const std::string name = part.name + '_' + iface->events[i].name;
               if (model.Find(name) == nullptr)
                  add(name, name + '(' + iface->events[i].signature + ")  \xe2\x80\x94 event handler");
            }
      return finish();
   }
   const bool declaring = first == "dim" || first == "redim" || first == "const" || (modified && first.empty());
   if (((first == "function" || first == "class") && before.size() == 1) || (first == "property" && before.size() <= 2)
      || (declaring && statement.find('=') == std::string::npos && (lastChar == std::string::npos || statement[lastChar] != '(')))
   {
      if (modified && first.empty())
         addKeywords({ "Sub", "Function", "Property", "Const", "Default" });
      return finish();
   }
   if (prefix.empty())
      return {};

   const bool statementStart = before.empty() || last == "then" || last == "else";
   const bool callable = statementStart || last == "call"; // Subs have no value: not usable in an expression
   const bool afterNew = last == "new"; // Only classes

   const int scope = ScopeAt(model, line);
   if (!afterNew)
      for (const std::string &param : ScopeParameters(model, scope))
         add(param, param + "  \xe2\x80\x94 parameter");
   const auto isValidHere = [&](const Symbol &s)
   { return (s.kind == SymbolKind::Class) == afterNew && (callable || s.kind != SymbolKind::Sub) && s.lowerName != "class_initialize" && s.lowerName != "class_terminate"; };
   for (const Symbol &s : model.Symbols())
      if (IsInScope(model, scope, s.parent) && isValidHere(s))
         addSymbol(s);
   for (const Symbol &s : api.Globals())
   {
      if (const std::string iface = api.InterfaceOf(s.name); !iface.empty())
      {
         if (!afterNew)
            add(s.name, s.name + "  \xe2\x80\x94 " + TypeName(iface));
      }
      else if (isValidHere(s))
         addSymbol(s);
   }
   if (afterNew)
      return finish();
   if (const ScriptApiInterface *iface = TableGlobals(); iface != nullptr)
      for (int i = 0; i < iface->memberCount; ++i)
      {
         const ScriptApiEntry &entry = iface->members[i];
         if (callable || !std::string_view(entry.signature).starts_with("Sub "))
            add(entry.name, entry.signature);
      }
   if (statementStart)
      addKeywords({ "Call", "Class", "Const", "Dim", "Do", "Else", "ElseIf", "End", "Erase", "Execute", "ExecuteGlobal", "Exit", "For", "Function", "If", "Loop", "Next", "On", "Option",
         "Private", "Public", "Randomize", "ReDim", "Select", "Set", "Sub", "Wend", "While", "With" });
   else
      addKeywords(
         { "And", "ByRef", "ByVal", "Each", "Empty", "False", "In", "Is", "Me", "Mod", "New", "Not", "Nothing", "Null", "Or", "Step", "Then", "To", "True", "Until", "While", "Xor" });
   // VBScript builtins: the language word set also holds the script's and builtin libraries' symbols, filtered above
   std::unordered_set<std::string> symbols;
   for (const Symbol &s : model.Symbols())
      symbols.insert(s.lowerName);
   for (const Symbol &s : api.Globals())
      symbols.insert(s.lowerName);
   for (const std::string &w : TextEditorVbs::getDefinition()->identifiers)
      if (!symbols.contains(w))
         add(w, w + "  \xe2\x80\x94 builtin");
   return finish();
}

ScriptHint DescribeScript(const ScriptModel &model, const ScriptApi &api, const std::string_view script, const size_t line, const size_t column)
{
   const ScriptWord at = ScriptWordAt(script, line, column);
   if (at.word.empty())
      return {};
   const std::string lower = Lower(at.word);

   // A declaration is only worth a tooltip if it adds something to the name, and is not the hovered one
   const auto describe = [&](const Symbol &s, const std::string &origin) -> ScriptHint
   {
      if (IsScriptSymbol(model, &s) && static_cast<size_t>(s.line) == line)
         return {};
      const bool callable = s.kind != SymbolKind::Dim && s.kind != SymbolKind::Const && s.kind != SymbolKind::Class;
      if (s.kind != SymbolKind::Const && s.comment.empty() && !(callable && !Parameters(s.signature).empty()))
      {
         const std::string bound = s.kind == SymbolKind::Dim ? model.ResolveClassName(s.name) : std::string();
         const Symbol *const cls = bound.empty() ? nullptr : model.Find(bound);
         if (cls == nullptr || cls->kind != SymbolKind::Class)
            return {};
         return { s.name + " : " + cls->name, {} };
      }
      std::string detail = origin;
      if (!s.comment.empty())
         detail += (detail.empty() ? "" : "\n") + s.comment;
      return { s.signature.empty() ? s.name : s.signature, detail };
   };

   if (at.member)
   {
      for (const Symbol *s : Members(model, api, line, at.chain))
         if (s->lowerName == lower)
         {
            if (IsScriptSymbol(model, s))
               return describe(*s, {});
            if (const std::string iface = api.InterfaceOf(at.chain[0]); !iface.empty())
               return { s->signature, TypeName(iface) + (s->kind == SymbolKind::PropGet ? " property" : " method") };
            return describe(*s, "Builtin script");
         }
      return {};
   }

   if (TextEditorVbs::getDefinition()->keywords.contains(lower))
      return {};
   for (const std::string &param : ScopeParameters(model, ScopeAt(model, line)))
      if (param == lower)
         return {};
   if (const Symbol *s = FindVisibleSymbol(model, line, at.word); s != nullptr)
      return describe(*s, {});
   for (const Symbol &s : api.Globals())
      if (s.lowerName == lower)
      {
         const std::string iface = api.InterfaceOf(s.name);
         if (iface.empty())
            return describe(s, "Builtin script");
         if (lower == "me" || lower == "debug")
            return {};
         return { s.name + " : " + TypeName(iface), {} };
      }
   if (const ScriptApiInterface *iface = TableGlobals(); iface != nullptr)
      for (int i = 0; i < iface->memberCount; ++i)
         if (Lower(iface->members[i].name) == lower)
            return { iface->members[i].signature, "Table script API" };
   return {};
}

}
