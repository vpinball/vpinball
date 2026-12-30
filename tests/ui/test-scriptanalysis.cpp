// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "parts/pintable.h"
#include "parts/textbox.h"
#include "ui/live/editor/script/ScriptAnalysis.h"
#include "ui/live/editor/script/ScriptAssist.h"

#include "textedit/TextEditor.h"
#include "textedit/VbsLex.h"
#include "textedit/languages/TextEditorVbs.h"

#include "doctest.h"

using VPX::EditorUI::ScriptModel;
using VPX::EditorUI::Symbol;
using VPX::EditorUI::SymbolKind;

namespace
{

const Symbol *FindKind(const ScriptModel &m, const char *name, const SymbolKind kind)
{
   for (const Symbol &s : m.Symbols())
      if (s.lowerName == name && s.kind == kind)
         return &s;
   return nullptr;
}

TEST_CASE("ScriptModel: subs, functions and line numbers")
{
   ScriptModel m;
   m.Parse("Option Explicit\n"
           "\n"
           "Sub Init()\n"
           "End Sub\n"
           "\n"
           "Function Add(a, b)\n"
           "   Add = a + b\n"
           "End Function\n");

   REQUIRE(m.Symbols().size() == 2);
   const Symbol *init = m.Find("init");
   REQUIRE(init != nullptr);
   CHECK(init->kind == SymbolKind::Sub);
   CHECK(init->name == "Init");
   CHECK(init->line == 2);
   CHECK(init->signature == "Sub Init()");
   const Symbol *add = m.Find("ADD");
   REQUIRE(add != nullptr);
   CHECK(add->kind == SymbolKind::Function);
   CHECK(add->signature == "Function Add(a, b)");
   CHECK(m.TopLevel().size() == 2);
}

TEST_CASE("ScriptModel: colon separated statements and modifiers")
{
   ScriptModel m;
   m.Parse("Public Sub A() : End Sub\n"
           "Private Const K = 1 : Dim x, y(10), z\n"
           "Default Property Get P() : End Property\n");

   CHECK(m.Find("a") != nullptr);
   CHECK(m.Find("k") != nullptr);
   CHECK(m.Find("x") != nullptr);
   CHECK(m.Find("y") != nullptr);
   CHECK(m.Find("z") != nullptr);
   const Symbol *p = FindKind(m, "p", SymbolKind::PropGet);
   REQUIRE(p != nullptr);
   CHECK(p->signature == "Default Property Get P()");
}

TEST_CASE("ScriptModel: line continuations join into one declaration")
{
   ScriptModel m;
   m.Parse("Sub Load(ByVal name, _\n"
           "         ByRef count)\n"
           "End Sub\n");

   const Symbol *load = m.Find("load");
   REQUIRE(load != nullptr);
   CHECK(load->line == 0);
   CHECK(load->signature == "Sub Load(ByVal name, ByRef count)");
}

TEST_CASE("ScriptModel: comments and strings are skipped")
{
   ScriptModel m;
   m.Parse("' Sub InComment()\n"
           "Rem Function InRem()\n"
           "Dim s : s = \"Sub InString()\"\n"
           "Dim t : t = \"don't stop \"\"now\"\"\" ' Sub Fake()\n"
           "Sub Real() ' the real one\n"
           "End Sub\n");

   CHECK(m.Find("incomment") == nullptr);
   CHECK(m.Find("inrem") == nullptr);
   CHECK(m.Find("instring") == nullptr);
   CHECK(m.Find("fake") == nullptr);
   const Symbol *real = m.Find("real");
   REQUIRE(real != nullptr);
   CHECK(real->comment == "the real one");
   CHECK(m.Find("s") != nullptr);
   CHECK(m.Find("t") != nullptr);
}

TEST_CASE("ScriptModel: classes and member lookup")
{
   ScriptModel m;
   m.Parse("Class Point\n"
           "   Public X, Y\n"
           "   Private m_tag\n"
           "   Public Sub Move(dx, dy)\n"
           "      Dim tmp\n"
           "   End Sub\n"
           "   Public Property Get Name()\n"
           "   End Property\n"
           "End Class\n"
           "Dim origin\n");

   const Symbol *cls = m.Find("point");
   REQUIRE(cls != nullptr);
   CHECK(cls->kind == SymbolKind::Class);
   CHECK(cls->children.size() == 5); // X, Y, m_tag, Move, Name

   const auto members = m.MembersOf("POINT");
   std::vector<std::string> names;
   for (const Symbol *s : members)
      names.push_back(s->name);
   CHECK(std::find(names.begin(), names.end(), "X") != names.end());
   CHECK(std::find(names.begin(), names.end(), "Y") != names.end());
   CHECK(std::find(names.begin(), names.end(), "m_tag") != names.end());
   CHECK(std::find(names.begin(), names.end(), "Move") != names.end());
   CHECK(std::find(names.begin(), names.end(), "Name") != names.end());
   // Move's local Dim is not a class member
   CHECK(std::find(names.begin(), names.end(), "tmp") == names.end());
   // but it is still a known symbol inside the Sub
   const Symbol *tmp = m.Find("tmp");
   REQUIRE(tmp != nullptr);
   const Symbol *move = FindKind(m, "move", SymbolKind::Sub);
   REQUIRE(move != nullptr);
   CHECK(tmp->parent == static_cast<int>(move - m.Symbols().data()));
}

TEST_CASE("ScriptModel: Set x = New C resolves a variable's class")
{
   ScriptModel m;
   m.Parse("Class Ball\n"
           "   Public Sub Roll()\n"
           "   End Sub\n"
           "End Class\n"
           "Dim b\n"
           "Set b = New Ball\n");

   CHECK(m.ResolveClassName("B") == "ball");
   CHECK(m.ResolveClassName("Ball") == "ball");
   CHECK(m.ResolveClassName("nope").empty());
   const auto members = m.MembersOf(m.ResolveClassName("b"));
   REQUIRE(members.size() == 1);
   CHECK(members[0]->name == "Roll");
}

TEST_CASE("ScriptModel: doc comment block above a declaration")
{
   ScriptModel m;
   m.Parse("' Draws the playfield.\n"
           "' Called every frame.\n"
           "Sub Draw()\n"
           "End Sub\n");

   const Symbol *draw = m.Find("draw");
   REQUIRE(draw != nullptr);
   CHECK(draw->comment == "Draws the playfield.\nCalled every frame.");
}

TEST_CASE("ScriptModel: malformed input stays safe")
{
   ScriptModel m;
   m.Parse("Sub\nEnd Sub\nClass\nProperty Get\nEnd Property\nDim\nConst\n' trailing comment only");
   // Sub/Class/Property without a name produce nothing, same for bare Dim/Const
   CHECK(m.Symbols().empty());
   m.Parse("");
   CHECK(m.Symbols().empty());
}

TEST_CASE("VbsLex: SmartIndentDelta block awareness")
{
   using VbsLex::SmartIndentDelta;

   // block openers indent the following line
   CHECK(SmartIndentDelta("Sub Foo()") == 1);
   CHECK(SmartIndentDelta("Private Function Foo()") == 1);
   CHECK(SmartIndentDelta("Public Property Get X()") == 1);
   CHECK(SmartIndentDelta("Class Foo") == 1);
   CHECK(SmartIndentDelta("If x Then") == 1);
   CHECK(SmartIndentDelta("If x Then ' comment") == 1);
   CHECK(SmartIndentDelta("Else") == 1);
   CHECK(SmartIndentDelta("ElseIf x Then") == 1);
   CHECK(SmartIndentDelta("For i = 1 To 10") == 1);
   CHECK(SmartIndentDelta("For Each f In c") == 1);
   CHECK(SmartIndentDelta("Do While x") == 1);
   CHECK(SmartIndentDelta("While x") == 1);
   CHECK(SmartIndentDelta("Select Case a") == 1);
   CHECK(SmartIndentDelta("Case 1, 2") == 1);
   CHECK(SmartIndentDelta("Case Else") == 1);
   CHECK(SmartIndentDelta("With x") == 1);

   // block closers dedent the following line
   CHECK(SmartIndentDelta("End Sub") == -1);
   CHECK(SmartIndentDelta("End If") == -1);
   CHECK(SmartIndentDelta("End Select") == -1);
   CHECK(SmartIndentDelta("End Class") == -1);
   CHECK(SmartIndentDelta("Next") == -1);
   CHECK(SmartIndentDelta("Loop") == -1);
   CHECK(SmartIndentDelta("Wend") == -1);

   // everything else keeps the same indent
   CHECK(SmartIndentDelta("x = 1") == 0);
   CHECK(SmartIndentDelta("If x Then y") == 0); // single-line If
   CHECK(SmartIndentDelta("If x Then : y") == 0);
   CHECK(SmartIndentDelta("End") == 0); // bare End ends the script
   CHECK(SmartIndentDelta("") == 0);
   CHECK(SmartIndentDelta("' just a comment") == 0);
   CHECK(SmartIndentDelta("x = \"End Sub\"") == 0); // inside a string, not a closer
}

TEST_CASE("VbsLex: SmartIndentSelfDelta re-indentation")
{
   using VbsLex::SmartIndentSelfDelta;

   // hard closers and mid-block statements back out of the enclosing block
   CHECK(SmartIndentSelfDelta("End Sub") == -1);
   CHECK(SmartIndentSelfDelta("End If") == -1);
   CHECK(SmartIndentSelfDelta("Private Sub Foo()") == 0); // modifiers skipped, opener
   CHECK(SmartIndentSelfDelta("Next") == -1);
   CHECK(SmartIndentSelfDelta("Loop") == -1);
   CHECK(SmartIndentSelfDelta("Wend") == -1);
   CHECK(SmartIndentSelfDelta("Else") == -1);
   CHECK(SmartIndentSelfDelta("ElseIf x Then") == -1);
   CHECK(SmartIndentSelfDelta("Case 1, 2") == -1);
   CHECK(SmartIndentSelfDelta("Case Else") == -1);

   // openers and neutral statements stay at the enclosing level
   CHECK(SmartIndentSelfDelta("Sub Foo()") == 0);
   CHECK(SmartIndentSelfDelta("If x Then") == 0);
   CHECK(SmartIndentSelfDelta("Select Case a") == 0);
   CHECK(SmartIndentSelfDelta("x = 1") == 0);
   CHECK(SmartIndentSelfDelta("End") == 0); // bare End ends the script
   CHECK(SmartIndentSelfDelta("") == 0);
   CHECK(SmartIndentSelfDelta("' comment") == 0);
}

TEST_CASE("VbsLex: SmartIndentNextLevel nested blocks")
{
   // Re-indentation of nested blocks (Format > Auto Indent): each closer leaves exactly one level
   const char *const lines[] = { "Sub Foo()", "If x Then", "y = 1", "Else", "y = 2", "End If", "Select Case a", "Case 1", "z = 1", "Case Else", "z = 2",
      "End Select", "For i = 1 To 2", "Next", "w = 1", "End Sub", "v = 1" };
   const int indents[] = { 0, 1, 2, 1, 2, 1, 1, 1, 2, 1, 2, 1, 1, 1, 1, 0, 0 };
   int level = 0;
   for (size_t i = 0; i < std::size(lines); ++i)
   {
      CAPTURE(lines[i]);
      CHECK(level + VbsLex::SmartIndentSelfDelta(lines[i]) == indents[i]);
      level = VbsLex::SmartIndentNextLevel(level, lines[i]);
   }
   CHECK(level == 0);
}

TEST_CASE("TextEditor: a script with line feeds loads and reads back unchanged")
{
   // The script pane writes the widget text back to the table script: tabs, accents, characters beyond 0xFFFF (needs
   // IMGUI_USE_WCHAR32), blank lines and the trailing line feed must survive (CR are handled by the pane, see LoadScript)
   const std::string script = "' Caf\xc3\xa9 \xe2\x82\xac \xf0\x9f\x8e\xb1 \xf0\x9f\x98\x80\n"
                              "Sub Foo()\n"
                              "\tx = \"\xf0\x9f\x8e\xb1\"\n"
                              "\n"
                              "End Sub\n";
   TextEditor te;
   te.SetInsertSpacesOnTabs(false);
   te.SetText(script);
   CHECK(te.GetText() == script);
}

TEST_CASE("TextEditor: toggle comments applies one action to the whole selection")
{
   const std::string script = "Sub Foo()\n"
                              "   ' existing note\n"
                              "   x = 1\n"
                              "End Sub\n";
   const std::string commented = "' Sub Foo()\n"
                                 "   ' ' existing note\n"
                                 "   ' x = 1\n"
                                 "' End Sub\n";
   TextEditor te;
   te.SetLanguage(TextEditorVbs::getDefinition());
   te.SetText(script);
   te.SelectAll();

   te.ToggleComments();
   CHECK(te.GetText() == commented);

   te.ToggleComments();
   CHECK(te.GetText() == script);
}

TEST_CASE("ScriptModel: doc comment of a declaration below a large commented out block")
{
   std::string script;
   for (int i = 0; i < 1000; ++i)
      script += "' old code " + std::to_string(i) + "\n";
   script += "Sub Draw()\nEnd Sub\n";
   ScriptModel m;
   m.Parse(script);
   const Symbol *draw = m.Find("draw");
   REQUIRE(draw != nullptr);
   // Only the last lines of the block are kept as its documentation
   CHECK(draw->comment.starts_with("old code 984\n"));
   CHECK(draw->comment.ends_with("old code 999"));
}

// '|' marks the position: it is removed from the script
struct AssistFixture
{
   AssistFixture()
   {
      table = CreateTestTable();
      Textbox *const textbox = Textbox::COMCreate();
      textbox->Init(0.f, 0.f, false);
      textbox->SetName("ScoreText");
      table->AddPart(textbox);
      textbox->Release();
   }

   void Set(const std::string &marked)
   {
      const size_t at = marked.find('|');
      REQUIRE(at != std::string::npos);
      script = marked.substr(0, at) + marked.substr(at + 1);
      line = static_cast<size_t>(std::count(marked.begin(), marked.begin() + at, '\n'));
      const size_t bol = marked.rfind('\n', at);
      column = at - (bol == std::string::npos ? 0 : bol + 1);
      model.Parse(script);
      api.Refresh(table, script);
   }

   std::vector<std::string> Complete(const std::string &marked)
   {
      Set(marked);
      std::vector<std::string> names;
      for (const auto &c : VPX::EditorUI::CompleteScript(model, api, script, line, column))
         names.push_back(c.text);
      return names;
   }

   std::string Hint(const std::string &marked)
   {
      Set(marked);
      return VPX::EditorUI::DescribeScript(model, api, script, line, column).title;
   }

   PinTable *table;
   ScriptModel model;
   VPX::EditorUI::ScriptApi api;
   std::string script;
   size_t line = 0, column = 0;
};

bool Has(const std::vector<std::string> &names, const char *name) { return std::ranges::find(names, name) != names.end(); }

TEST_CASE("ScriptAssist: member completion only proposes the object's members")
{
   AssistFixture f;
   for (const char *const script : { "Dim other\nScoreText.|", "Sub A()\n   scoretext.|\nEnd Sub", "With ScoreText\n   .|\nEnd With", "x = 1 : ScoreText.| ' c" })
   {
      CAPTURE(script);
      const auto names = f.Complete(script);
      CHECK(Has(names, "Text"));
      CHECK(Has(names, "Visible"));
      CHECK_FALSE(Has(names, "other"));
      CHECK_FALSE(Has(names, "ScoreText"));
      CHECK_FALSE(Has(names, "Dim"));
   }
   CHECK(f.Complete("ScoreText.Te|") == std::vector<std::string> { "Text" });
   CHECK(f.Complete("unknown.|").empty());
   CHECK(f.Complete("ScoreText.Text.|").empty());
   CHECK(f.Complete("' ScoreText.|").empty());
   CHECK(f.Complete("x = \"ScoreText.|\"").empty());
   CHECK(Has(f.Complete("ActiveBall.|"), "VelX"));
}

TEST_CASE("ScriptAssist: completion follows the statement and the scope")
{
   AssistFixture f;
   const std::string subs = "Sub Other()\n   Dim hidden\nEnd Sub\nSub Helper()\nEnd Sub\nSub A(height)\n   Dim here\n   ";
   CHECK(f.Complete(subs + "h|\nEnd Sub") != std::vector<std::string> {});
   CHECK(Has(f.Complete(subs + "h|\nEnd Sub"), "here"));
   CHECK(Has(f.Complete(subs + "h|\nEnd Sub"), "height"));
   CHECK(Has(f.Complete(subs + "h|\nEnd Sub"), "Helper"));
   CHECK_FALSE(Has(f.Complete(subs + "h|\nEnd Sub"), "hidden"));
   CHECK_FALSE(Has(f.Complete(subs + "x = h|\nEnd Sub"), "Helper")); // a Sub has no value
   CHECK(f.Complete("Dim Sco|").empty());
   CHECK(f.Complete("x = 12|").empty());
   CHECK(Has(f.Complete("Sub Sco|"), "ScoreText_Timer"));
   CHECK(f.Complete("ScoreText|").empty()); // already complete: Enter must insert a new line
   CHECK(Has(f.Complete("Sco|"), "ScoreText"));
}

TEST_CASE("ScriptAssist: hover only tells what is not already written")
{
   AssistFixture f;
   CHECK(f.Hint("Score|Text.Visible = True") == "ScoreText : TextBox");
   CHECK(f.Hint("ScoreText.Vis|ible = True").starts_with("Visible"));
   CHECK(f.Hint("' Score|Text").empty());
   CHECK(f.Hint("x = \"Score|Text\"").empty());
   CHECK(f.Hint("Sub Table1_Key|Down(ByVal keycode)\nEnd Sub").empty());
   CHECK(f.Hint("Sub A(ByVal keycode)\n   x = key|code\nEnd Sub").empty());
   CHECK(f.Hint("D|im x").empty());
   CHECK(f.Hint("Dim x\n|x = 1").empty());
   CHECK(f.Hint("unknown.Vis|ible = 1").empty());
   CHECK(f.Hint("Sub A(n)\nEnd Sub\n|A 1") == "Sub A(n)");
}

TEST_CASE("ScriptAssist: With blocks, chains and exact matches")
{
   AssistFixture f;
   // A With block closed on the same line as its member does not hide the outer one
   CHECK(Has(f.Complete("With ScoreText\n   With unknown : .x = 1 : End With\n   .|\nEnd With"), "Text"));
   CHECK(Has(f.Complete("With ScoreText : .|"), "Text"));
   // Members of a [bracketed] name or a string are not With block members
   CHECK(f.Complete("With ScoreText\n   x = [ScoreText].|\nEnd With").empty());
   CHECK(f.Complete("With ScoreText\n   x = \"a\".|\nEnd With").empty());
   // A fully typed word still lists the longer names starting with it
   const auto names = f.Complete("Sub Helper()\nEnd Sub\nSub HelperTwo()\nEnd Sub\nHelper|");
   CHECK(Has(names, "Helper"));
   CHECK(Has(names, "HelperTwo"));
   // Members of 'Me' inside a class
   f.Set("Class C\n   Public Sub M()\n   End Sub\n   Sub N()\n      Me.|\n   End Sub\nEnd Class");
   const auto members = VPX::EditorUI::ScriptMembers(f.model, f.api, f.line, { "Me" });
   CHECK(std::ranges::any_of(members, [](const Symbol *sym) { return sym->lowerName == "m"; }));
}
}
