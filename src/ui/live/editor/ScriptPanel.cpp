// license:GPLv3+

#include "core/stdafx.h"
#include "ScriptPanel.h"

#include "core/SettingsService.h"
#include "core/ScriptInterpreter.h"
#include "ui/live/IconsLucide.h"
#include "parts/pintable.h"
#include "ui/live/EditorUI.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/LiveUI.h"

#include "EditorTheme.h"
#include "textedit/VbsLex.h"
#include "textedit/languages/TextEditorVbs.h"

#include <SDL3/SDL_error.h>

#include "imgui/imgui_internal.h"
#include "imgui/imgui_stdlib.h"

#include <fstream>

namespace VPX::EditorUI
{

namespace
{

   // Code editor palette: dark base adjusted to the live editor theme (VS Code dark like syntax colors)
   TextEditor::Palette BuildScriptPalette()
   {
      TextEditor::Palette palette = TextEditor::GetDarkPalette();
      using C = TextEditor::Color;
      palette[static_cast<size_t>(C::text)] = EditorTheme::Text;
      palette[static_cast<size_t>(C::keyword)] = EditorTheme::Rgb(86, 156, 214);
      palette[static_cast<size_t>(C::declaration)] = EditorTheme::Rgb(78, 201, 176);
      palette[static_cast<size_t>(C::number)] = EditorTheme::Rgb(181, 206, 168);
      palette[static_cast<size_t>(C::string)] = EditorTheme::Rgb(206, 145, 120);
      palette[static_cast<size_t>(C::punctuation)] = EditorTheme::Text;
      palette[static_cast<size_t>(C::identifier)] = EditorTheme::Text;
      palette[static_cast<size_t>(C::knownIdentifier)] = EditorTheme::Rgb(220, 220, 170);
      palette[static_cast<size_t>(C::comment)] = EditorTheme::Rgb(106, 153, 85);
      palette[static_cast<size_t>(C::background)] = EditorTheme::Strip;
      palette[static_cast<size_t>(C::cursor)] = EditorTheme::Text;
      palette[static_cast<size_t>(C::selection)] = EditorTheme::Rgb(71, 114, 179, 110);
      palette[static_cast<size_t>(C::whitespace)] = EditorTheme::TextFaint;
      palette[static_cast<size_t>(C::matchingBracketBackground)] = EditorTheme::Raised;
      palette[static_cast<size_t>(C::matchingBracketActive)] = EditorTheme::Accent;
      palette[static_cast<size_t>(C::matchingBracketError)] = EditorTheme::Rgb(220, 80, 80);
      palette[static_cast<size_t>(C::lineNumber)] = EditorTheme::TextFaint;
      palette[static_cast<size_t>(C::currentLineNumber)] = EditorTheme::Text;
      palette[static_cast<size_t>(C::currentLineHighlight)] = EditorTheme::Rgb(255, 255, 255, 10);
      palette[static_cast<size_t>(C::currentLineHighlightBorder)] = EditorTheme::Rgb(0, 0, 0, 0);
      return palette;
   }

   // Snapshots of the language's built-in word sets, captured before dynamic script
   // symbols get merged in (see ReparseModel); first call must precede the first merge
   const std::unordered_set<std::string> &BaseDeclarations()
   {
      static const std::unordered_set<std::string> s = TextEditorVbs::getDefinition()->declarations;
      return s;
   }
   const std::unordered_set<std::string> &BaseIdentifiers()
   {
      static const std::unordered_set<std::string> s = TextEditorVbs::getDefinition()->identifiers;
      return s;
   }

   // Byte offset of a glyph index in a line (UTF-8 continuation bytes are not glyphs)
   size_t ByteColumn(const std::string_view line, size_t glyph)
   {
      size_t p = 0;
      for (; p < line.size(); ++p)
         if ((static_cast<unsigned char>(line[p]) & 0xC0) != 0x80 && glyph-- == 0)
            break;
      return p;
   }

   std::string LowerWord(const std::string_view s)
   {
      std::string r(s);
      for (char &c : r)
         c = static_cast<char>(VbsLex::ToLower(c));
      return r;
   }

   // Flat menu header for the pane's top bar: a selectable label that opens the
   // given popup anchored under it (menu bar style)
   void MenuHeader(const char *label, const char *popupId)
   {
      const ImVec2 size(ImGui::CalcTextSize(label).x + 2.f * ImGui::GetStyle().FramePadding.x, ImGui::GetFrameHeight());
      if (ImGui::Selectable(label, false, 0, size))
         ImGui::OpenPopup(popupId);
   }
}

ScriptPanel::ScriptPanel(EditorUI &editor)
   : m_editor(editor)
{
   m_te.SetLanguage(TextEditorVbs::getDefinition());
   m_te.SetPalette(BuildScriptPalette());
   m_te.SetShowLineNumbersEnabled(true);
   // No line folding: the widget folds on brackets, which VBScript blocks do not use, and rebuilding the fold list costs on every edit
   m_te.SetShowMatchingBrackets(true);
   m_te.SetCompletePairedGlyphs(true);
   m_te.SetShowCurrentLineHighlightEnabled(true);
   m_te.SetInsertSpacesOnTabs(false);
   m_te.SetFindReplaceEnabled(true);
   // Any document change (the return value of Render only reports the keyboard edits)
   m_te.SetChangeCallback([this] { MarkEdited(); });

   // autocomplete: trigger on typing and on '.' for member completion; Ctrl+Space manually
   m_acConfig.triggerCharacters = ".";
   m_acConfig.callback = [this](TextEditor::AutoCompleteState &state) { OnAutoComplete(state); };
   m_acConfig.userData = this;
   m_te.SetAutoCompleteConfig(&m_acConfig);

   // right-click "go to definition"
   m_te.SetTextContextMenuCallback([this](TextEditor::PopupData &data) { OnContextMenu(data); });

   BaseDeclarations(); // pin the base word snapshots before the first dynamic merge
   BaseIdentifiers();
}

// Rebuild the script model/API index and push the dynamic identifier sets into the
// language so script symbols, part names and core.vbs API names get their own color
void ScriptPanel::ReparseModel()
{
   const TextEditor::Language *lang = TextEditorVbs::getDefinition();
   m_model.Parse(m_editor.m_table->m_script_text);
   m_api.Refresh(m_editor.m_table, m_editor.m_table->m_script_text);

   TextEditor::Language *mutableLang = const_cast<TextEditor::Language *>(lang);
   mutableLang->declarations = BaseDeclarations();
   mutableLang->identifiers = BaseIdentifiers();
   for (const Symbol &s : m_model.Symbols())
      (s.kind == SymbolKind::Class ? mutableLang->declarations : mutableLang->identifiers).insert(s.lowerName);
   for (const Symbol &s : m_api.Globals())
      mutableLang->identifiers.insert(s.lowerName);
   m_te.SetLanguage(lang);
   m_te.RecolorizeAll(); // the language is unchanged, only its word sets: lines using a new or removed symbol need new colors

   // Unbalanced block structure (the Win32 code view's "Construct not closed/opened"), as warning underlines with the reason as tooltip
   m_te.ClearSquiggles(s_blockSquiggle);
   const ImU32 warning = EditorTheme::Rgb(230, 170, 60);
   for (const ScriptDiagnostic &d : m_model.Diagnostics())
   {
      // Byte column to glyph index (UTF-8 continuation bytes are not glyphs)
      const std::string line = m_te.GetLineText(static_cast<size_t>(d.line));
      size_t glyph = 0;
      for (size_t p = 0; p < static_cast<size_t>(d.column) && p < line.size(); ++p)
         if ((static_cast<unsigned char>(line[p]) & 0xC0) != 0x80)
            ++glyph;
      m_te.AddSquiggle(TextEditor::DocPos(static_cast<size_t>(d.line), glyph), TextEditor::DocPos(static_cast<size_t>(d.line), glyph + static_cast<size_t>(d.length)), s_blockSquiggle,
         warning, d.message);
   }
}

ScriptLines ScriptPanel::WidgetLines() const
{
   return { m_te.GetLineCount(), [this](const size_t line) { return m_te.GetLineText(line); } };
}

// Fills the widget's suggestion list with what is valid at the cursor (see CompleteScript)
void ScriptPanel::OnAutoComplete(TextEditor::AutoCompleteState &state)
{
   if (state.inComment || state.inString)
      return;

   state.suggestions.clear();
   const TextEditor::DocPos end = state.searchTermEnd;
   const size_t column = ByteColumn(m_te.GetLineText(end.line), end.index);
   for (ScriptCompletion &c : CompleteScript(m_model, m_api, WidgetLines(), end.line, column))
   {
      state.suggestions.push_back(std::move(c.text));
      state.labels.push_back(std::move(c.label));
   }
}

void ScriptPanel::JumpToLine(const size_t line)
{
   // An explicit jump wins over the view captured when the last pane was unhosted (ShowLine hosts the pane only on the next frame)
   m_teViewStateValid = false;
   m_teRestoreViewState = false;
   m_te.SetCursor(TextEditor::DocPos(line, 0));
   m_te.ScrollToLine(line, TextEditor::Scroll::alignMiddle);
   m_te.SetFocus();
}

void ScriptPanel::ShowLine(const int line)
{
   Show();
   JumpToLine(static_cast<size_t>(std::max(line - 1, 0))); // The text editor's DocPos is 0-based
}

// Only the table script's own symbols are navigable (core.vbs symbols and COM members have no script location)
void ScriptPanel::GoToDefinition(const TextEditor::DocPos pos)
{
   const ScriptWord at = ScriptWordAt(WidgetLines(), pos.line, ByteColumn(m_te.GetLineText(pos.line), pos.index));
   if (at.word.empty())
      return;
   if (at.member)
   {
      const std::vector<Symbol> &scriptSymbols = m_model.Symbols();
      for (const Symbol *s : ScriptMembers(m_model, m_api, pos.line, at.chain))
         if (s->lowerName == LowerWord(at.word))
         {
            if (!scriptSymbols.empty() && s >= scriptSymbols.data() && s < scriptSymbols.data() + scriptSymbols.size())
               JumpToLine(static_cast<size_t>(s->line));
            else
               m_status = s->signature;
            return;
         }
   }
   else
   {
      if (const Symbol *s = FindVisibleSymbol(m_model, pos.line, at.word); s != nullptr)
      {
         JumpToLine(static_cast<size_t>(s->line));
         return;
      }
      if (const Symbol *s = m_model.Find(at.word); s != nullptr)
      {
         JumpToLine(static_cast<size_t>(s->line));
         return;
      }
      if (const Symbol *s = m_api.CoreModel().Find(at.word); s != nullptr)
      {
         m_status = '\'' + at.word + "' is defined in the builtin scripts (" + s->signature + ')';
         return;
      }
      if (const std::string iface = m_api.InterfaceOf(at.word); !iface.empty())
      {
         m_status = '\'' + at.word + "' is a script object (" + iface + ')';
         return;
      }
   }
   m_status = "No definition for '" + at.word + '\'';
}

void ScriptPanel::OnContextMenu(TextEditor::PopupData &data)
{
   // Runs every frame while the menu is open: whether there is a word only needs the line (not the whole document)
   const string lineText = m_te.GetLineText(data.pos.line);
   const bool onWord = !ScriptWordAt(lineText, 0, ByteColumn(lineText, data.pos.index)).word.empty();
   if (ImGui::MenuItem(ICON_LC_ARROW_RIGHT "  Go to definition", "F12", false, onWord))
      GoToDefinition(data.pos);
}

// Help on the word under a resting mouse. A plain tooltip: it never takes the mouse, and any click, key,
// wheel or move to something else dismisses it
void ScriptPanel::UpdateHover(const bool editorHovered)
{
   const ImGuiIO &io = ImGui::GetIO();
   const ImVec2 mouse = ImGui::GetMousePos();
   if (!editorHovered || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || !m_te.IsMousePosOverGlyph(mouse))
   {
      m_hoverLine = SIZE_MAX;
      return;
   }
   const bool interacting = ImGui::IsAnyMouseDown() || io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f || !io.InputQueueCharacters.empty()
      || std::ranges::any_of(io.KeysData, [](const ImGuiKeyData &key) { return key.Down; });
   const TextEditor::DocPos pos = m_te.GetDocPosAtMousePos(mouse);
   const std::string word = m_te.GetWordAtMousePos(mouse);
   const bool sameWord = pos.line == m_hoverLine && word == m_hoverWord && std::abs(mouse.x - m_hoverPos.x) <= ImGui::GetFontSize() * static_cast<float>(word.size());
   if (!sameWord || interacting || (!m_hoverShown && (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f)))
   {
      // After a click or a key, stay quiet until the mouse moves to another word
      m_hoverDismissed = interacting || (sameWord && m_hoverDismissed);
      m_hoverShown = false;
      m_hoverSince = ImGui::GetTime();
      m_hoverLine = pos.line;
      m_hoverWord = word;
      m_hoverPos = mouse;
      return;
   }
   if (m_hoverDismissed || ImGui::GetTime() - m_hoverSince < 0.6)
      return;
   if (!m_hoverShown)
   {
      m_hoverShown = true;
      m_hoverPos = mouse;
      const bool hasError = m_errorLines.contains(pos.line) // Already has its own tooltip
         || std::ranges::any_of(m_model.Diagnostics(), [&pos](const ScriptDiagnostic &d) { return static_cast<size_t>(d.line) == pos.line; });
      m_hoverHint = hasError ? ScriptHint {} : DescribeScript(m_model, m_api, WidgetLines(), pos.line, ByteColumn(m_te.GetLineText(pos.line), pos.index));
   }
   if (m_hoverHint.title.empty())
      return;
   ImGui::SetNextWindowPos(ImVec2(m_hoverPos.x, m_hoverPos.y - ImGui::GetTextLineHeight()), ImGuiCond_Always, ImVec2(0.f, 1.f));
   if (ImGui::BeginTooltip())
   {
      ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.f);
      ImGui::TextUnformatted(m_hoverHint.title.c_str());
      if (!m_hoverHint.detail.empty())
      {
         ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
         ImGui::TextUnformatted(m_hoverHint.detail.c_str());
         ImGui::PopStyleColor();
      }
      ImGui::PopTextWrapPos();
      ImGui::EndTooltip();
   }
}

// Gutter marker + squiggly underline for one script engine diagnostic (1-based line), the first one of each line only
// (the widget never drops markers by itself: an error raised again and again, e.g. in a timer, would pile them up)
void ScriptPanel::ReportError(const int line, const int column, const std::string &description)
{
   const size_t l = static_cast<size_t>(line > 0 ? line - 1 : 0);
   const size_t c = static_cast<size_t>(column > 0 ? column : 0);
   if (!m_errorLines.insert(l).second)
      return;
   const ImU32 red = EditorTheme::Rgb(240, 80, 80);
   m_te.AddMarker(l, red, red, description, description);
   m_te.AddSquiggle(TextEditor::DocPos(l, c), TextEditor::DocPos(l, c + 8), s_errorSquiggle, red, description);
}

void ScriptPanel::ClearErrors()
{
   m_te.ClearMarkers();
   m_te.ClearSquiggles(s_errorSquiggle);
   m_errorLines.clear();
}

bool ScriptPanel::HasKeyboardFocus() const { return m_teFocusFrame == ImGui::GetFrameCount(); }

// Loads the table script into the widget, which keeps line feeds only: CR LF and lone CR line ends are loaded as line feeds,
// and written back as CR LF if the script had any CR. Any other difference between the script and what the widget holds
// (text that is not valid UTF-8) makes the widget read-only, so that an edit can not silently rewrite the whole script.
void ScriptPanel::LoadScript(const string &script, const bool keepUndo)
{
   m_teSyncedScript = script;
   m_teCrlf = script.find('\r') != string::npos;
   string text;
   text.reserve(script.size());
   for (size_t i = 0; i < script.size(); ++i)
   {
      if (script[i] != '\r')
         text += script[i];
      else
      {
         text += '\n';
         if (i + 1 < script.size() && script[i + 1] == '\n')
            ++i;
      }
   }
   if (keepUndo)
   {
      // Undoable, keeps the edit history; the cursor stays where it was (SetCursor clamps it to the new text)
      const TextEditor::DocPos cursor = m_te.GetMainCursorPosition();
      m_te.ReplaceAllText(text);
      m_te.SetCursor(cursor);
   }
   else
      m_te.SetText(text);
   m_teSynced = m_te.GetText();
   m_teLossy = m_teSynced != text;
   DropPendingEdits();
}

// Writes a widget text (line feeds only) to the table script, restoring CR LF line ends when the script had them
void ScriptPanel::StoreScriptText(PinTable *const table, string text)
{
   if (m_teCrlf)
   {
      string crlf;
      crlf.reserve(text.size() + text.size() / 16);
      for (const char c : text)
      {
         if (c == '\n')
            crlf += '\r';
         crlf += c;
      }
      text = std::move(crlf);
   }
   table->m_script_text = std::move(text);
   m_teSyncedScript = table->m_script_text;
   // Written once the edits paused: tell the Win32 code view and reparse the model right away
   m_notifyTableEditorAt = 0.0;
   table->SetDirtyScript(SaveDirtyState::Dirty);
   m_modelDirty = true;
   m_modelDirtyAt = 0.0;
   m_status.clear();
   ClearErrors(); // diagnostics point at stale positions after an edit
}

// Writes the widget text back to the table script after any change of the widget's document (typing, autocomplete,
// find/replace, menu actions, undo/redo); reloads (LoadScript) are already in sync. Copying the whole script costs a few ms on large
// scripts, so it is done once the edits pause, or when forced before something reads the script (see PinTable::FlushScriptEdits)
void ScriptPanel::SyncScript(const bool force)
{
   if (!m_teEdited || (!force && ImGui::GetTime() - m_teEditedAt < 0.25))
      return;
   PinTable *const table = m_teEditedTable; // Kept alive until written: the widget still holds its text
   m_teEditedTable = nullptr;
   m_teEdited = false;
   if (table == nullptr)
      return;
   string text = m_te.GetText();
   if (!m_teLossy && text != m_teSynced) // Lossy: read-only, but some widget API edits do not check it
   {
      m_teSynced = text;
      StoreScriptText(table, std::move(text));
   }
   table->Release();
}

void ScriptPanel::MarkEdited()
{
   m_teEdited = true;
   m_teEditedAt = ImGui::GetTime();
   if (m_teEditedTable == nullptr && m_teTable != nullptr)
   {
      m_teEditedTable = m_teTable;
      m_teEditedTable->AddRef();
   }
}

void ScriptPanel::DropPendingEdits()
{
   m_teEdited = false;
   if (m_teEditedTable != nullptr)
   {
      m_teEditedTable->Release();
      m_teEditedTable = nullptr;
   }
}

void ScriptPanel::FlushScriptEdits() { SyncScript(true); }

// The user accepts the lossy round trip: the widget's normalized text replaces the table script, dropping
// the text the widget can not hold (invalid UTF-8), and edition is force-enabled
void ScriptPanel::AcceptLossyScriptText(PinTable *const table)
{
   if (!m_teLossy)
      return;
   m_teLossy = false;
   m_teSynced = m_te.GetText();
   StoreScriptText(table, m_teSynced);
}

// Runtime error during a play test: mark it in the editor and log it
void ScriptPanel::OnScriptError(const ScriptInterpreter::ErrorType type, const int line, const int column, const string &description, const vector<string> &stackDump)
{
   ReportError(line, column, description);
   AddErrorLog(type, line, column, description, stackDump);
}

void ScriptPanel::AddErrorLog(const ScriptInterpreter::ErrorType type, const int line, const int column, const string &description, const vector<string> &stackDump)
{
   for (ErrorLogEntry &entry : m_errorLog)
      if (entry.type == type && entry.line == line && entry.column == column && entry.description == description)
      {
         entry.count++;
         entry.stackDump = stackDump; // The latest call site (arguments may differ)
         return;
      }
   constexpr size_t maxEntries = 100;
   if (m_errorLog.size() >= maxEntries)
      m_errorLog.erase(m_errorLog.begin());
   m_errorLog.push_back({ type, line, column, description, stackDump });
   m_errorLogOpen = true;
}

// Error log list above the code: newest first, a click jumps to the line, the stack trace of an entry unfolds under it
void ScriptPanel::RenderErrorLog()
{
   if (m_errorLog.empty())
      return;
   char header[48];
   snprintf(header, sizeof(header), "Script errors (%d)###ScriptErrorLog", static_cast<int>(m_errorLog.size()));
   ImGui::SetNextItemOpen(m_errorLogOpen);
   m_errorLogOpen = ImGui::TreeNodeEx(header, ImGuiTreeNodeFlags_NoTreePushOnOpen); // Not spanning the width: the Clear button follows it
   ImGui::SameLine();
   const bool clear = ImGui::SmallButton("Clear##ScriptErrorLog");
   if (m_errorLogOpen)
   {
      const float rows = static_cast<float>(std::min<size_t>(m_errorLog.size(), 5));
      if (ImGui::BeginChild("##ScriptErrorLogList", ImVec2(-FLT_MIN, rows * ImGui::GetTextLineHeightWithSpacing() + 2.f * ImGui::GetStyle().WindowPadding.y),
             ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeY))
      {
         for (size_t i = m_errorLog.size(); i-- > 0;)
         {
            const ErrorLogEntry &entry = m_errorLog[i];
            ImGui::PushID(static_cast<int>(i));
            const char *const kind = entry.type == ScriptInterpreter::ErrorType::Compile ? "Compile" : "Runtime";
            string label = string(kind) + " error, line " + std::to_string(entry.line) + ", col " + std::to_string(entry.column) + ": " + entry.description;
            if (entry.count > 1)
               label += " (x" + std::to_string(entry.count) + ')';
            ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Rgb(240, 120, 120));
            const bool open = ImGui::TreeNodeEx("##entry", ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow | (entry.stackDump.empty() ? ImGuiTreeNodeFlags_Leaf : 0), "%s", label.c_str());
            ImGui::PopStyleColor();
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
               JumpToLine(static_cast<size_t>(entry.line > 0 ? entry.line - 1 : 0));
            if (open)
            {
               // The call stack, most recent call first, each with its arguments and local variables
               for (const string &callSite : entry.stackDump)
                  ImGui::BulletText("%s", callSite.c_str());
               ImGui::TreePop();
            }
            ImGui::PopID();
         }
      }
      ImGui::EndChild();
   }
   if (clear)
      m_errorLog.clear();
}

// Win32 code view's double click highlight: a background behind every occurrence of the word (whole word, case insensitive as
// VBScript), until the next double click (squiggles stay on their glyphs through edits)
void ScriptPanel::HighlightOccurrences(const std::string &word)
{
   m_te.ClearSquiggles(s_occurrenceSquiggle);
   if (word.empty() || !VbsLex::IsIdentStart(word[0]))
      return;
   const std::string lowerWord = LowerWord(word);
   const ImU32 color = EditorTheme::Rgb(255, 255, 255, 40);
   constexpr int maxOccurrences = 5000;
   int count = 0;
   for (size_t l = 0; l < m_te.GetLineCount() && count < maxOccurrences; ++l)
   {
      const std::string line = m_te.GetLineText(l);
      size_t glyph = 0; // Glyph index of byte p (UTF-8 continuation bytes are not glyphs)
      for (size_t p = 0; p < line.size();)
      {
         if (VbsLex::IsIdentStart(line[p]) && (p == 0 || !VbsLex::IsIdentChar(line[p - 1])))
         {
            size_t e = p + 1;
            while (e < line.size() && VbsLex::IsIdentChar(line[e]))
               ++e;
            if (e - p == lowerWord.size() && LowerWord(std::string_view(line).substr(p, e - p)) == lowerWord)
            {
               m_te.AddSquiggle(TextEditor::DocPos(l, glyph), TextEditor::DocPos(l, glyph + (e - p)), s_occurrenceSquiggle, color, {}, TextEditor::SquiggleStyle::background);
               count++;
            }
            glyph += e - p; // ASCII identifier: one glyph per byte
            p = e;
            continue;
         }
         if ((static_cast<unsigned char>(line[p]) & 0xC0) != 0x80)
            ++glyph;
         ++p;
      }
   }
}

// Compile pass through the script engine: parse errors land in ReportError via the error handler. The script is only
// parsed, not run: its top-level code would otherwise run against the edited table while the editor's player is live
// (part property writes saved with the table, sounds, renderer settings, an endless loop freezing the editor)
void ScriptPanel::CheckSyntax()
{
   FlushScriptEdits();
   ClearErrors();
   std::erase_if(m_errorLog, [](const ErrorLogEntry &entry) { return entry.type == ScriptInterpreter::ErrorType::Compile; }); // Replaced by this check's
   int errorCount = 0;
   std::string firstError;
   CComObject<ScriptInterpreter> *interpreter;
   CComObject<ScriptInterpreter>::CreateInstance(&interpreter);
   interpreter->AddRef();
   interpreter->Start(m_editor.m_table);
   interpreter->SetScriptErrorHandler(
      [this, &errorCount, &firstError](ScriptInterpreter::ErrorType type, int line, int column, const string &description, const vector<string> &stackDump)
      {
         if (type != ScriptInterpreter::ErrorType::DebugConsole)
         {
            ++errorCount;
            if (firstError.empty())
               firstError = description;
            ReportError(line, column, description);
            AddErrorLog(type, line, column, description, stackDump);
         }
      });
   interpreter->Parse(m_editor.m_table->m_script_text);
   const bool hasError = interpreter->HasError();
   interpreter->Stop(m_editor.m_table);
   interpreter->Release();
   m_status = hasError ? std::to_string(errorCount) + " error(s): " + firstError : "Syntax OK";
}

// Outliner menu entry: classes open a submenu of their members, everything else
// is a leaf item that jumps to the declaration line
void ScriptPanel::RenderSymbolMenuItem(const Symbol &symbol)
{
   const std::string label = symbol.name + "  \xe2\x80\x94 " + SymbolKindName(symbol.kind) + "##" + std::to_string(symbol.line);
   if (symbol.children.empty())
   {
      if (ImGui::MenuItem(label.c_str()))
         JumpToLine(static_cast<size_t>(symbol.line));
      return;
   }
   if (ImGui::BeginMenu(label.c_str()))
   {
      for (const int child : symbol.children)
         RenderSymbolMenuItem(m_model.Symbols()[static_cast<size_t>(child)]);
      ImGui::EndMenu();
   }
}

// Top bar "View" menu: display options, zoom and navigation
void ScriptPanel::RenderViewMenu()
{
   MenuHeader("View", "ScriptViewMenu");
   if (const MenuPopupPadding menuPad; ImGui::BeginPopup("ScriptViewMenu"))
   {
      Settings &settings = g_settingsService.GetAppSettings();
      const bool wordWrap = settings.GetEditor_ScriptEditorWordWrap();
      if (ImGui::MenuItem("Word wrap", nullptr, wordWrap))
         settings.SetEditor_ScriptEditorWordWrap(!wordWrap, false);
      const bool minimap = settings.GetEditor_ScriptEditorShowMinimap();
      if (ImGui::MenuItem("Minimap", nullptr, minimap))
         settings.SetEditor_ScriptEditorShowMinimap(!minimap, false);
      const bool whitespace = settings.GetEditor_ScriptEditorShowWhitespace();
      if (ImGui::MenuItem("Show whitespace", nullptr, whitespace))
         settings.SetEditor_ScriptEditorShowWhitespace(!whitespace, false);
      ImGui::Separator();
      char zoomLabel[24];
      snprintf(zoomLabel, sizeof(zoomLabel), "Zoom: %d%%", static_cast<int>(m_fontZoom * 100.f + 0.5f));
      ImGui::MenuItem(zoomLabel, nullptr, false, false);
      if (ImGui::MenuItem("Zoom In", "Ctrl+Scroll"))
         m_fontZoom = ImClamp(m_fontZoom * 1.1f, 0.5f, 3.0f);
      if (ImGui::MenuItem("Zoom Out"))
         m_fontZoom = ImClamp(m_fontZoom / 1.1f, 0.5f, 3.0f);
      if (ImGui::MenuItem("Reset Zoom", nullptr, false, m_fontZoom != 1.0f))
         m_fontZoom = 1.0f;
      ImGui::EndPopup();
   }
}

// Top bar "Edit" menu: clipboard, editing actions and the script check
void ScriptPanel::RenderEditMenu()
{
   MenuHeader("Edit", "ScriptEditMenu");
   if (const MenuPopupPadding menuPad; ImGui::BeginPopup("ScriptEditMenu"))
   {
      const bool canEdit = !m_editor.IsInspectMode() && !m_editor.m_table->IsLocked() && m_extTable == nullptr && !m_teLossy;
      const bool hasSelection = m_te.MainCursorHasSelection();
      if (ImGui::MenuItem("Cut", "Ctrl+X", false, canEdit && hasSelection))
      {
         m_te.Cut();
         m_te.SetFocus();
      }
      if (ImGui::MenuItem("Copy", "Ctrl+C", false, hasSelection))
         m_te.Copy();
      if (ImGui::MenuItem("Paste", "Ctrl+V", false, canEdit))
      {
         m_te.Paste();
         m_te.SetFocus();
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Duplicate Line", "Ctrl+D", false, canEdit))
         DuplicateLine();
      ImGui::Separator();
      if (ImGui::MenuItem("Find & Replace", "Ctrl+F"))
         m_te.OpenFindReplaceWindow();
      if (ImGui::MenuItem("Go to line", "Ctrl+G"))
         m_gotoLinePopup = true;
      if (ImGui::MenuItem("Go to definition", "F12"))
         GoToDefinition(m_te.GetMainCursorPosition());
      // Outliner: jump to any declaration (classes expose their members as submenus)
      if (ImGui::BeginMenu("Go to symbol"))
      {
         for (const Symbol *s : m_model.TopLevel())
            RenderSymbolMenuItem(*s);
         ImGui::EndMenu();
      }
      ImGui::Separator();
      // Not offered while inspecting a play test session: the check binds the parts of the inspected live table to its own
      // script engine, and unbinds them when done (VPX_MANUAL_SCRIPT_DISPATCH), under the running session's engine
      if (ImGui::MenuItem("Check syntax", "F7", false, !m_editor.IsInspectMode()))
         CheckSyntax();
      ImGui::Separator();

      // Event handler stub insertion: one submenu per script-visible object that has
      // events (the table's own script name, parts, collections); picking an already
      // implemented handler jumps to it (the Win32 code view's item/event lists)
      if (ImGui::BeginMenu("Insert event handler"))
      {
         for (const Symbol &global : m_api.Globals())
         {
            if (global.lowerName == "me" || global.lowerName == "debug" || global.signature.empty())
               continue;
            const ScriptApiInterface *iface = ScriptApi::FindInterface(global.signature);
            if (iface == nullptr || iface->eventCount == 0)
               continue;
            if (ImGui::BeginMenu(global.name.c_str()))
            {
               for (int e = 0; e < iface->eventCount; ++e)
               {
                  const ScriptApiEntry &event = iface->events[e];
                  const std::string handlerName = global.name + '_' + event.name;
                  const Symbol *const handler = m_model.Find(handlerName);
                  const std::string label = handlerName + '(' + event.signature + ')' + (handler != nullptr ? "  \xe2\x80\x94 go to" : "");
                  if (ImGui::MenuItem(label.c_str(), nullptr, false, handler != nullptr || canEdit))
                  {
                     if (handler != nullptr)
                        JumpToLine(static_cast<size_t>(handler->line));
                     else
                     {
                        const TextEditor::DocPos pos = m_te.GetMainCursorPosition();
                        m_te.ReplaceTextInCurrentCursor("Sub " + handlerName + '(' + event.signature + ")\n\t\nEnd Sub\n");
                        m_te.SetCursor(TextEditor::DocPos(pos.line + 1, 1));
                     }
                  }
               }
               ImGui::EndMenu();
            }
         }
         ImGui::EndMenu();
      }
      ImGui::EndPopup();
   }
}

// Top bar "Format" menu: indentation and whitespace transforms
void ScriptPanel::RenderFormatMenu()
{
   MenuHeader("Format", "ScriptFormatMenu");
   if (const MenuPopupPadding menuPad; ImGui::BeginPopup("ScriptFormatMenu"))
   {
      const bool canEdit = !m_editor.IsInspectMode() && !m_editor.m_table->IsLocked() && m_extTable == nullptr && !m_teLossy;
      if (ImGui::MenuItem("Indent", "Tab", false, canEdit))
      {
         m_te.IndentLines();
         m_te.SetFocus();
      }
      if (ImGui::MenuItem("Unindent", "Shift+Tab", false, canEdit))
      {
         m_te.DeindentLines();
         m_te.SetFocus();
      }
      if (ImGui::BeginMenu("Auto Indent"))
      {
         const bool hasSelection = canEdit && m_te.MainCursorHasSelection();
         if (ImGui::MenuItem("Selection", nullptr, false, hasSelection))
         {
            const TextEditor::DocSelection sel = m_te.GetMainCursorSelection();
            AutoIndent(sel.start.line, sel.end.line);
            m_te.SetFocus();
         }
         if (ImGui::MenuItem("Script", nullptr, false, canEdit))
         {
            AutoIndent(0, m_te.GetLineCount() - 1);
            m_te.SetFocus();
         }
         ImGui::EndMenu();
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Toggle Comments", "Ctrl+/", false, canEdit))
      {
         m_te.ToggleComments();
         m_te.SetFocus();
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Convert whitespaces to tabs", nullptr, false, canEdit))
         ConvertIndentation(true);
      if (ImGui::MenuItem("Convert tabs to whitespaces", nullptr, false, canEdit))
         ConvertIndentation(false);
      ImGui::EndPopup();
   }
}

// Small line-number input opened by "Go to line" (Ctrl+G)
void ScriptPanel::RenderGotoLinePopup()
{
   if (m_gotoLinePopup)
   {
      ImGui::OpenPopup("Go to Line##script");
      m_gotoLine = static_cast<int>(m_te.GetMainCursorPosition().line) + 1;
      m_gotoLinePopup = false;
   }
   if (const MenuPopupPadding menuPad; ImGui::BeginPopup("Go to Line##script"))
   {
      if (ImGui::IsWindowAppearing())
         ImGui::SetKeyboardFocusHere();
      ImGui::TextUnformatted("Go to line:");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.f);
      const bool go = ImGui::InputInt("##gotoline", &m_gotoLine, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue);
      ImGui::SameLine();
      if (go || ImGui::SmallButton("Go"))
      {
         m_gotoLine = ImClamp(m_gotoLine, 1, static_cast<int>(m_te.GetLineCount()));
         JumpToLine(static_cast<size_t>(m_gotoLine - 1));
         ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
   }
}

// Scintilla-style Ctrl+D: insert a copy of the cursor line right below it
void ScriptPanel::DuplicateLine()
{
   const TextEditor::DocPos pos = m_te.GetMainCursorPosition();
   const std::string line = m_te.GetLineText(pos.line);
   if (pos.line + 1 < m_te.GetLineCount())
      m_te.InsertSectionText(TextEditor::DocPos(pos.line + 1, 0), line + '\n');
   else // the last line has no trailing newline: add one before the copy
      m_te.InsertSectionText(TextEditor::DocPos(pos.line, line.size()), '\n' + line);
   m_te.SetCursor(TextEditor::DocPos(pos.line + 1, pos.index));
   m_te.SetFocus();
}

// Re-indents the lines [first, last] from the block level reached before
// `first`: each line's indent is rewritten to the running VBScript block
// level (see VbsLex::SmartIndentSelfDelta/SmartIndentDelta), the rest of the
// line is left untouched
void ScriptPanel::AutoIndent(const size_t first, const size_t last)
{
   const size_t lineCount = m_te.GetLineCount();
   int level = 0;
   for (size_t i = 0; i < first && i < lineCount; ++i)
   {
      const std::string line = m_te.GetLineText(i);
      level = VbsLex::SmartIndentNextLevel(level, line);
   }
   const size_t tabSize = std::max<size_t>(m_te.GetTabSize(), 1);
   const std::string unit = m_te.IsInsertSpacesOnTabs() ? std::string(tabSize, ' ') : "\t";
   std::string out;
   for (size_t i = first; i <= last && i < lineCount; ++i)
   {
      const std::string line = m_te.GetLineText(i);
      size_t ws = 0;
      while (ws < line.size() && (line[ws] == ' ' || line[ws] == '\t'))
         ++ws;
      if (ws == line.size()) // blank line: untouched, no level change
      {
         out += line;
         if (i < lineCount - 1)
            out += '\n';
         continue;
      }
      for (int k = std::max(level + VbsLex::SmartIndentSelfDelta(line), 0); k > 0; --k)
         out += unit;
      out.append(line, ws, std::string::npos);
      if (i < lineCount - 1)
         out += '\n';
      level = VbsLex::SmartIndentNextLevel(level, line);
   }
   const TextEditor::DocPos endPos = last + 1 < lineCount ? TextEditor::DocPos(last + 1, 0) : TextEditor::DocPos(lineCount, 0);
   m_te.ReplaceSectionText(TextEditor::DocPos(first, 0), endPos, out);
}

// Rewrites the leading whitespace of every line: spaces to tabSize-sized tabs,
// or tabs to tabSize spaces each
void ScriptPanel::ConvertIndentation(const bool toTabs)
{
   const size_t tabSize = std::max<size_t>(m_te.GetTabSize(), 1);
   const std::string text = m_te.GetText();
   std::string out;
   out.reserve(text.size() + 16);
   for (size_t start = 0;;)
   {
      const size_t eol = text.find('\n', start);
      const size_t len = (eol == std::string::npos ? text.size() : eol) - start;
      size_t ws = 0;
      if (toTabs)
      {
         while (ws < len && text[start + ws] == ' ')
            ++ws;
         out.append(ws / tabSize, '\t');
         out.append(ws % tabSize, ' ');
      }
      else
      {
         while (ws < len && text[start + ws] == '\t')
            ++ws;
         out.append(ws * tabSize, ' ');
      }
      out.append(text, start + ws, len - ws);
      if (eol == std::string::npos)
         break;
      out += '\n';
      start = eol + 1;
   }
   m_te.ReplaceAllText(out);
   m_te.SetFocus();
}

ScriptPanel::~ScriptPanel()
{
   *m_flushToken = nullptr;
   SyncScript(true); // The table may outlive the editor (back to the Win32 editor): keep the last edits (no ImGui call on this path)
   StopExternalSession();
}

void ScriptPanel::Show()
{
   m_focus = true;
   if (!IsVisible())
      m_editor.ShowAreaEditor(AreaType::Script);
}

bool ScriptPanel::IsVisible() const { return m_editor.m_layout.IsHosted(AreaType::Script); }

// The script editor document and cursor live in this shared panel, but the scroll offset is owned by the Dear ImGui
// child window of the hosting pane: capture the view state before that pane is dropped, and reapply it in the next one.
void ScriptPanel::OnPaneUnhosted()
{
   if (m_teTable == nullptr)
      return;
   m_teSavedCursor = m_te.GetMainCursorPosition();
   m_teSavedTopLine = m_te.VisPos2DocPos(TextEditor::VisPos(m_te.GetFirstVisibleRow(), 0)).line;
   m_teViewStateValid = true;
}

void ScriptPanel::OnPaneHosted()
{
   if (m_teViewStateValid)
      m_teRestoreViewState = true;
}

// Split a command line into arguments, honoring double quotes (e.g. "C:\My Editor\editor.exe" --wait)
static vector<string> SplitCommandLine(const string &cmd)
{
   vector<string> args;
   string arg;
   bool quoted = false;
   for (const char c : cmd)
   {
      if (c == '"')
         quoted = !quoted;
      else if (c == ' ' && !quoted)
      {
         if (!arg.empty())
         {
            args.push_back(arg);
            arg.clear();
         }
      }
      else
         arg += c;
   }
   if (!arg.empty())
      args.push_back(arg);
   return args;
}

void ScriptPanel::OpenInExternalEditor()
{
   if (m_extEditorCmd.empty() || m_editor.IsInspectMode() || m_editor.m_table->IsLocked())
      return;
   FlushScriptEdits();

   // Write the script of the edited (base) table to the watched temporary file
   PinTable *const baseTable = m_editor.m_table->m_liveBaseTable ? m_editor.m_table->m_liveBaseTable : m_editor.m_table;
   if (m_extTable != baseTable)
   {
      string name = baseTable->m_tableName;
      for (char &c : name)
         if (!isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_')
            c = '_';
      std::error_code ec;
      const std::filesystem::path tempDir = std::filesystem::temp_directory_path(ec);
      if (ec)
      {
         m_editor.m_liveUI.PushNotification("Failed to locate a temporary folder for the script file"s, 10000);
         return;
      }
      m_extTable = baseTable;
      m_extFile = tempDir / ("vpinball_" + (name.empty() ? "table"s : name) + ".vbs");
   }
   {
      std::ofstream file(m_extFile, std::ios::binary | std::ios::trunc);
      if (!file)
      {
         m_editor.m_liveUI.PushNotification("Failed to write the script file '" + PathToUTF8(m_extFile) + '\'', 10000);
         return;
      }
      file.write(m_extTable->m_script_text.data(), static_cast<std::streamsize>(m_extTable->m_script_text.size()));
   }
   std::error_code ec;
   m_extFileTime = std::filesystem::last_write_time(m_extFile, ec);
   if (ec)
      m_extFileTime = {};

   // Launch the external editor: '{file}' is replaced by the script file path, appended when absent
   vector<string> args = SplitCommandLine(m_extEditorCmd);
   if (args.empty())
      return;
   const string fileArg = PathToUTF8(m_extFile);
   bool fileInArgs = false;
   for (string &arg : args)
   {
      if (const size_t pos = arg.find("{file}"sv); pos != string::npos)
      {
         arg.replace(pos, "{file}"sv.size(), fileArg);
         fileInArgs = true;
      }
   }
   if (!fileInArgs)
      args.push_back(fileArg);
   vector<const char *> argv;
   argv.reserve(args.size() + 1);
   for (const string &arg : args)
      argv.push_back(arg.c_str());
   argv.push_back(nullptr);
   SDL_Process *const process = SDL_CreateProcess(argv.data(), false);
   if (process == nullptr)
   {
      m_editor.m_liveUI.PushNotification("Failed to launch external editor '" + args.front() + "': " + SDL_GetError(), 10000);
      return;
   }
   if (m_extProcess != nullptr)
      SDL_DestroyProcess(m_extProcess); // Releases the tracking object, the previous editor process keeps running
   m_extProcess = process;
}

void ScriptPanel::SyncExternalScript()
{
   if (m_extTable == nullptr || m_extFile.empty())
      return;
   std::ifstream file(m_extFile, std::ios::binary | std::ios::ate);
   if (!file)
      return;
   const std::streamsize size = file.tellg();
   file.seekg(0, std::ios::beg);
   vector<char> buffer(static_cast<size_t>(size));
   if (size > 0 && !file.read(buffer.data(), size))
      return;
   const size_t bom = (buffer.size() >= 3 && memcmp(buffer.data(), "\xEF\xBB\xBF", 3) == 0) ? 3 : 0; // UTF-8 BOM
   string script = string_from_utf8_or_cp1252(buffer.data() + bom, buffer.size() - bom);
   if (script != m_extTable->m_script_text)
   {
      m_extTable->m_script_text = script;
      m_extTable->SetDirtyScript(SaveDirtyState::Dirty);
      m_notifyTableEditorAt = ImGui::GetTime(); // The embedded editor picks the new text up by itself (see RenderPane), the Win32 code view is told
   }
}

void ScriptPanel::StopExternalSession()
{
   if (m_extProcess != nullptr)
   {
      SDL_DestroyProcess(m_extProcess); // Releases the tracking object, the editor process keeps running
      m_extProcess = nullptr;
   }
   m_extTable = nullptr;
   m_extFile.clear();
}

void ScriptPanel::Update()
{
   // Pending edits are written once they pause, also while the pane is not rendered
   SyncScript(false);

   // External editing session housekeeping (kept running while the pane is closed):
   // the session is bound to the edited (base) table, dropped when the table is replaced
   PinTable *const baseTable = m_editor.m_table->m_liveBaseTable ? m_editor.m_table->m_liveBaseTable : m_editor.m_table;
   if (m_extTable != nullptr && m_extTable != baseTable)
      StopExternalSession();

   // The Win32 code view of the same table keeps its own copy of the script: tell it once the edits here pause (it replaces its
   // whole text, too slow for every keystroke on a large script). It also checks when it gets the focus, before any edit there
   if (m_notifyTableEditorAt >= 0.0 && ImGui::GetTime() - m_notifyTableEditorAt > 0.25)
   {
      m_notifyTableEditorAt = -1.0;
      if (baseTable->m_tableEditor)
         baseTable->m_tableEditor->OnScriptChanged();
   }
   if (m_extProcess != nullptr)
   {
      int exitCode = 0;
      if (SDL_WaitProcess(m_extProcess, false, &exitCode))
      {
         SyncExternalScript(); // Apply the editor's last save before releasing it
         SDL_DestroyProcess(m_extProcess);
         m_extProcess = nullptr;
      }
   }
   if (m_extTable != nullptr && !m_extFile.empty())
   {
      std::error_code ec;
      const auto fileTime = std::filesystem::last_write_time(m_extFile, ec);
      if (!ec && fileTime != m_extFileTime)
      {
         m_extFileTime = fileTime;
         SyncExternalScript();
      }
   }
}

void ScriptPanel::RenderPane(const AreaRect &rect, const int leafId)
{
   char name[40];
   snprintf(name, sizeof(name), "##Pane%d", leafId);
   ImGui::SetNextWindowPos(ImVec2(rect.x0, rect.y0));
   ImGui::SetNextWindowSize(ImVec2(rect.Width(), rect.Height()));
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
   ImGui::Begin(name, nullptr,
      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus);
   ImGui::PushID(leafId);
   m_editor.RenderAreaTypeButton(leafId);
   ImGui::SameLine();
   RenderViewMenu();
   ImGui::SameLine();
   RenderEditMenu();
   ImGui::SameLine();
   RenderFormatMenu();
   ImGui::SameLine();
   ImGui::AlignTextToFramePadding();
   ImGui::SetCursorPosX((rect.Width() - ImGui::CalcTextSize("Table Script").x) * 0.5f);
   ImGui::TextDisabled("Table Script");
   RenderGotoLinePopup();
   ImGui::Separator();

   if (m_focus)
   {
      m_focus = false;
      ImGui::SetWindowFocus();
      m_te.SetFocus();
   }
   if (!m_extCmdLoaded)
   {
      m_extCmdLoaded = true;
      m_extEditorCmd = g_settingsService.GetAppSettings().GetEditor_ExternalScriptEditor();
   }

   {
      // The embedded editor is read-only while inspecting a play test, when the table is
      // locked, and while an external editing session is armed (the file on disk wins)
      const bool readOnly = m_editor.IsInspectMode() || m_editor.m_table->IsLocked() || m_extTable != nullptr;
      if (m_editor.IsInspectMode())
         ImGui::TextDisabled("Inspecting a play test session: the script is read-only");
      else if (m_editor.m_table->IsLocked())
         ImGui::TextDisabled("The table is locked: the script is read-only");
      if (!m_editor.m_table->m_external_script_name.empty())
         ImGui::TextDisabled("External script file: %s", PathToUTF8(m_editor.m_table->m_external_script_name).c_str());
      if (m_extTable != nullptr)
         ImGui::TextDisabled("Editing externally: %s", PathToUTF8(m_extFile).c_str());

      // External editor: user configured command launched on a temporary copy of the script
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("External editor:");
      ImGui::SameLine();
      const float buttonWidth = IconButtonInkSize(ICON_LC_EXTERNAL_LINK).x;
      ImGui::SetNextItemWidth(-buttonWidth - ImGui::GetStyle().ItemSpacing.x);
      ImGui::InputTextWithHint("##exteditor", "Editor command, e.g. notepad++ {file}", &m_extEditorCmd);
      if (ImGui::IsItemDeactivatedAfterEdit())
         g_settingsService.GetAppSettings().SetEditor_ExternalScriptEditor(m_extEditorCmd, false);
      ImGui::SameLine();
      const bool canOpenExternal = !m_editor.IsInspectMode() && !m_editor.m_table->IsLocked() && !m_extEditorCmd.empty();
      ImGui::BeginDisabled(!canOpenExternal);
      if (IconButtonInk(ICON_LC_EXTERNAL_LINK, "##OpenExternal"))
         OpenInExternalEditor();
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
         ImGui::SetTooltip("%s", canOpenExternal ? "Open the script in the external editor" : "Configure an external editor command to open the script in it");
      if (!m_status.empty())
         ImGui::TextDisabled("%s", m_status.c_str());

      // (Re)load the editor content when the edited table changes, or when another editor changed the table script: the Win32
      // code view of the same table (it writes it on each edit), the external editor file sync, or a script file override.
      // Without this, the next edit here would overwrite the other editor's changes with the stale text
      PinTable *const table = m_editor.m_table;
      const bool scriptTextChanged = table->m_script_text != m_teSyncedScript;
      if (m_teTable != table)
      {
         SyncScript(true); // Pending edits go to their table before the widget reloads another one
         m_teTable = table;
         // Readers of the table script get the pending edits first (only while this panel edits that table)
         table->m_scriptEditsFlush = [token = std::weak_ptr<ScriptPanel *>(m_flushToken), table]()
         {
            if (const std::shared_ptr<ScriptPanel *> panel = token.lock(); panel && *panel && (*panel)->m_teEditedTable == table)
               (*panel)->FlushScriptEdits();
         };
         LoadScript(table->m_script_text, false);
         m_modelDirty = true;
         m_modelDirtyAt = 0.0;
      }
      else if (scriptTextChanged)
      {
         LoadScript(table->m_script_text, true);
         ClearErrors(); // diagnostics point at stale positions
         m_modelDirty = true;
         m_modelDirtyAt = ImGui::GetTime();
      }
      if (m_teLossy)
      {
         ImGui::TextDisabled("The script has text the code editor can not keep unchanged: it is read-only here");
         const float acceptWidth = ImGui::CalcTextSize("Accept the text change").x + 2.f * ImGui::GetStyle().FramePadding.x;
         ImGui::SameLine();
         ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - acceptWidth);
         ImGui::BeginDisabled(readOnly); // Would write the script of a locked table, the play test copy, or under the external editor sync
         if (ImGui::SmallButton("Accept the text change##LossyScript"))
            AcceptLossyScriptText(table);
         ImGui::EndDisabled();
         if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Write the code editor's version of the text to the script, dropping what it can not keep, and enable editing");
      }
      RenderErrorLog();

      const Settings &settings = g_settingsService.GetAppSettings();
      m_te.SetTabSize(static_cast<size_t>(settings.GetEditor_ScriptEditorTabSize()));
      m_te.SetAutoIndentEnabled(settings.GetEditor_ScriptEditorAutoIndent());
      const bool wordWrap = settings.GetEditor_ScriptEditorWordWrap();
      m_te.SetWordWrapEnabled(wordWrap);
      m_te.SetShowMiniMapEnabled(settings.GetEditor_ScriptEditorShowMinimap());
      m_te.SetShowWhitespacesEnabled(settings.GetEditor_ScriptEditorShowWhitespace());
      m_te.SetReadOnlyEnabled(readOnly || m_teLossy);

      // Rebuild the script model shortly after the last edit (drives dynamic coloring
      // and autocomplete) — cheap enough to keep simple, debounced per keystroke burst
      if (m_modelDirty && ImGui::GetTime() - m_modelDirtyAt > 0.25)
      {
         m_modelDirty = false;
         ReparseModel();
      }

      // Embedded code editor, applied to the table script on every edit. Esc releases the
      // editor focus, but only after the widget's transient UI (autocomplete popup,
      // find/replace window, secondary cursors) had its chance to consume it.
      const bool transientActive = m_te.HasActiveTransient();

      // Ctrl+mouse wheel zooms the editor font (consumed here so it doesn't also scroll the text)
      ImGuiIO &io = ImGui::GetIO();
      if (io.KeyCtrl && io.MouseWheel != 0.0f && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows))
      {
         m_fontZoom = ImClamp(m_fontZoom * powf(1.1f, io.MouseWheel), 0.5f, 3.0f);
         io.MouseWheel = 0.0f;
      }

      // Ctrl+D duplicates the cursor line (Scintilla style); the widget binds Ctrl+D to
      // "add next occurrence", so claim the chord before the widget sees it
      if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !readOnly && !m_teLossy)
      {
         if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D))
            DuplicateLine();
         // Toggle comments: claim the chord ourselves because the widget binds it too
         // late for AZERTY, where Ctrl+/ is typed on the ':' key (the physical key at
         // the US '/' position, delivered as ImGuiKey_Slash)
         else if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Slash))
            m_te.ToggleComments();
      }
      const ImGuiID scriptWindowId = ImGui::GetCurrentWindow()->GetID("##script");
      if (m_teRestoreViewState)
      {
         m_teRestoreViewState = false;
         m_teViewStateValid = false;
         if (!scriptTextChanged)
         {
            if (m_te.GetMainCursorPosition() != m_teSavedCursor)
               m_te.SetCursor(m_teSavedCursor);
            if (ImGuiWindow *const scriptWindow = ImGui::FindWindowByID(scriptWindowId); scriptWindow != nullptr)
            {
               ImGui::SetScrollX(scriptWindow, m_teSavedScroll.x);
               ImGui::SetScrollY(scriptWindow, m_teSavedScroll.y);
            }
            else
               m_te.ScrollToLine(m_teSavedTopLine, TextEditor::Scroll::alignTop);
         }
      }
      ImGui::PushFont(m_editor.m_liveUI.GetMonoFont(), m_editor.m_liveUI.GetMonoFont()->LegacySize * m_fontZoom);
      const ImGuiWindowFlags teFlags = wordWrap ? ImGuiWindowFlags_NoMove : (ImGuiWindowFlags_NoMove | ImGuiWindowFlags_HorizontalScrollbar);
      if (m_te.Render("##script", ImVec2(-FLT_MIN, -FLT_MIN), ImGuiChildFlags_None, teFlags))
         MarkEdited(); // Keyboard edits are reported right away, the change callback catches up with the others
      if (ImGuiWindow *const scriptWindow = ImGui::FindWindowByID(scriptWindowId); scriptWindow != nullptr)
      {
         m_teSavedScroll = scriptWindow->Scroll;
         if (scriptWindow->ScrollTarget.x < FLT_MAX)
            m_teSavedScroll.x = scriptWindow->ScrollTarget.x;
         if (scriptWindow->ScrollTarget.y < FLT_MAX)
            m_teSavedScroll.y = scriptWindow->ScrollTarget.y;
      }
      const bool editorHovered = ImGui::IsItemHovered();
      if (editorHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
         HighlightOccurrences(m_te.GetWordAtMousePos(ImGui::GetMousePos())); // Under the editor font, as the widget measured it
      ImGui::PopFont();
      UpdateHover(editorHovered);
      SyncScript(false);
      if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows))
      {
         m_teFocusFrame = ImGui::GetFrameCount();
         if (ImGui::IsKeyPressed(ImGuiKey_F12, false))
            GoToDefinition(m_te.GetMainCursorPosition());
         else if (ImGui::IsKeyPressed(ImGuiKey_F7, false) && !m_editor.IsInspectMode())
            CheckSyntax();
         else if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_G))
            m_gotoLinePopup = true;
         else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !transientActive)
         {
            ImGui::SetWindowFocus(static_cast<const char *>(nullptr));
            m_editor.m_suppressNextEscape = true;
         }
      }
   }
   ImGui::PopID();
   ImGui::End();
   ImGui::PopStyleVar(2);
}

ScriptPane::ScriptPane(EditorUI &editor)
   : EditorAreaView(editor)
{
   editor.m_scriptPanel.OnPaneHosted();
}

void ScriptPane::RenderPane(const AreaRect &rect, const int leafId) { m_editor.m_scriptPanel.RenderPane(rect, leafId); }

void ScriptPane::OnUnhosted() { m_editor.m_scriptPanel.OnPaneUnhosted(); }

void ScriptPane::AppendStatusHints(vector<StatusHint> &hints) const
{
   // Same save label as the status bar fallback: a play test inspection saves the live changes back to the base table
   hints = { { "Esc", "Leave Editor Field" }, { StatusModKey + "+S"s, m_editor.IsInspectMode() ? "Save Changes" : "Save Table" } };
}
}
