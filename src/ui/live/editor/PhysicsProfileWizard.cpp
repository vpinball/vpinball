// license:GPLv3+

#include "core/stdafx.h"
#include "PhysicsProfileWizard.h"

#include "parts/pintable.h"
#include "ui/live/IconsLucide.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/LiveUI.h"
#include "AuditDialog.h"
#include "ScriptPanel.h"
#include "ViewportPane.h"

namespace VPX::EditorUI
{

namespace
{
   void WrappedText(const string &text)
   {
      ImGui::PushTextWrapPos(0.f);
      ImGui::TextUnformatted(text.c_str());
      ImGui::PopTextWrapPos();
   }
   const string kWindowName = string(PhysicsProfileMigration::kWindowTitle) + "###PhysicsProfileWizard";
}

PhysicsProfileWizard::PhysicsProfileWizard(EditorUI &editor)
   : m_editor(editor)
{
}

void PhysicsProfileWizard::Show()
{
   if (m_visible)
   {
      m_focusRequested = true; // Already open: keep its state
      return;
   }
   m_migration = PhysicsProfileMigration(); // Default options
   m_step = PhysicsProfileMigration::StepIntro;
   m_selected = -1;
   m_scrollToSelected = false;
   m_report.clear();
   Analyze();
   m_visible = true;
}

void PhysicsProfileWizard::ShowDowngradeWarning() { m_openDowngradePopup = true; }

void PhysicsProfileWizard::Close() { m_visible = false; }

void PhysicsProfileWizard::OnTableSwitch() { m_visible = false; }

void PhysicsProfileWizard::Analyze()
{
   const PhysicsProfileMigration::FlipperMode mode = m_migration.flipperMode;
   const bool compensate = m_migration.compensateRubberFriction;
   const bool raiseGates = m_migration.raiseGates;
   m_migration = PhysicsProfileMigration::Analyze(*m_editor.m_table);
   m_migration.flipperMode = mode;
   m_migration.compensateRubberFriction = compensate;
   m_migration.raiseGates = raiseGates;
   m_analysisUndoId = m_editor.m_undo.TopRecordId();
   m_selected = m_migration.findings.empty() ? -1 : clamp(m_selected, -1, static_cast<int>(m_migration.findings.size()) - 1);
}

void PhysicsProfileWizard::SelectFinding(const int index)
{
   m_selected = index;
   m_scrollToSelected = true;
   if (index < 0 || index >= static_cast<int>(m_migration.findings.size()))
      return;
   const TableAuditItem &item = m_migration.findings[index];
   EditorUI &editor = m_editor;
   if (item.part != nullptr)
   {
      if (item.part->GetItemType() == eItemTable)
         editor.ClearSelection(); // The properties of the table itself are shown when nothing is selected
      else
      {
         editor.UpdateEditableList();
         if (const auto it = editor.m_editableMap.find(item.part); it != editor.m_editableMap.end())
            editor.SetSelection(Selection(it->second));
      }
   }
   else if (item.scriptLine >= 0)
      editor.m_scriptPanel.ShowLine(item.scriptLine);
}

void PhysicsProfileWizard::Apply()
{
   EditorUI &editor = m_editor;
   if (editor.m_table->IsLocked() || editor.IsInspectMode() || editor.m_table->m_physicProfile != PhysicProfile::V10_8)
      return;
   // Material, table property and script edits create no undo record: re-analyze (also refreshes the part handles)
   Analyze();
   editor.m_undo.BeginUndo();
   m_migration.Apply(*editor.m_table, editor.m_undo);
   editor.m_undo.SetLabel(PhysicsProfileMigration::kUndoLabel);
   editor.m_undo.EndUndo();
   editor.m_renderer->MarkStaticsDirty();
   m_report = m_migration.FormatReport();
   m_step = PhysicsProfileMigration::StepDone;
   editor.Report("The table now uses the 10.9 physics profile");
}

void PhysicsProfileWizard::RenderFindings()
{
   const float dpi = m_editor.m_liveUI.GetDPI();
   if (m_migration.findings.empty())
   {
      WrappedText("No part or script line needs a manual check.");
      return;
   }
   WrappedText("These parts and script lines behave differently under 10.9 and have no automatic conversion. Pick an item to select its part "
               "or script line. The list is also part of the report on the last page.");
   ImGui::Spacing();

   // Same presentation as the Audit & Fix window: a severity-colored row per item, Up/Down navigates while the window is focused
   const float detailsHeight = 150.f * dpi;
   ImGui::BeginChild("##Findings", ImVec2(0.f, -detailsHeight), ImGuiChildFlags_Borders);
   const int count = static_cast<int>(m_migration.findings.size());
   for (int i = 0; i < count; ++i)
   {
      const TableAuditItem &item = m_migration.findings[i];
      ImGui::PushID(i);
      const AuditSeverityStyle style = GetAuditSeverityStyle(item.severity);
      ImGui::PushStyleColor(ImGuiCol_Text, style.color);
      if (ImGui::Selectable((style.icon + ("  " + item.summary)).c_str(), m_selected == i))
         SelectFinding(i);
      ImGui::PopStyleColor();
      if (m_scrollToSelected && m_selected == i)
      {
         ImGui::SetScrollHereY();
         m_scrollToSelected = false;
      }
      ImGui::PopID();
   }
   ImGui::EndChild();

   if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
   {
      if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
         SelectFinding(m_selected < 0 ? 0 : min(m_selected + 1, count - 1));
      else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
         SelectFinding(m_selected < 0 ? count - 1 : max(m_selected - 1, 0));
   }

   ImGui::BeginChild("##FindingDetails", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
   if (m_selected < 0 || m_selected >= count)
      ImGui::TextDisabled("No item selected.");
   else
   {
      const TableAuditItem &item = m_migration.findings[m_selected];
      const AuditSeverityStyle style = GetAuditSeverityStyle(item.severity);
      ImGui::TextColored(style.color, "%s %s", style.icon, GetAuditSeverityName(item.severity));
      ImGui::SameLine();
      ImGui::TextDisabled("·  %s", GetAuditItemSubject(item).c_str());
      WrappedText(item.details);
      ImGui::Spacing();
      if (item.part != nullptr && item.part->GetItemType() != eItemTable && ImGui::Button(ICON_LC_VIDEO " Frame part"))
      {
         SelectFinding(m_selected);
         if (ViewportPane *const vp = m_editor.GetTargetViewport(); vp != nullptr)
            vp->FrameSelection();
      }
      else if (item.scriptLine >= 0 && ImGui::Button(ICON_LC_CODE_XML " Go to script line"))
         m_editor.m_scriptPanel.ShowLine(item.scriptLine);
   }
   ImGui::EndChild();
}

void PhysicsProfileWizard::RenderStep()
{
   switch (m_step)
   {
   case PhysicsProfileMigration::StepIntro: WrappedText(PhysicsProfileMigration::GetIntroText()); break;

   case PhysicsProfileMigration::StepFlippers:
   {
      using Mode = PhysicsProfileMigration::FlipperMode;
      for (const Mode mode : { Mode::KeepLegacy, Mode::KeepSwing, Mode::None })
         if (ImGui::RadioButton(PhysicsProfileMigration::GetFlipperModeLabel(mode).c_str(), m_migration.flipperMode == mode))
            m_migration.flipperMode = mode;
      ImGui::Separator();
      WrappedText(PhysicsProfileMigration::GetFlipperModeText(m_migration.flipperMode));
      ImGui::Spacing();
      ImGui::SeparatorText("Planned changes");
      WrappedText(m_migration.GetFlipperPlanText());
      break;
   }

   case PhysicsProfileMigration::StepRubbers:
      ImGui::Checkbox("Restore the 10.8 collision friction of elastic rubbers", &m_migration.compensateRubberFriction);
      ImGui::Separator();
      WrappedText(PhysicsProfileMigration::GetRubberText());
      ImGui::Spacing();
      ImGui::SeparatorText(m_migration.compensateRubberFriction ? "Planned changes" : "Rubbers concerned (not changed)");
      WrappedText(m_migration.GetRubberPlanText());
      break;

   case PhysicsProfileMigration::StepGates:
      ImGui::Checkbox("Raise gates whose bracket plates reach into the ball (recommended)", &m_migration.raiseGates);
      ImGui::Separator();
      WrappedText(PhysicsProfileMigration::GetGateText());
      ImGui::Spacing();
      ImGui::SeparatorText(m_migration.raiseGates ? "Planned changes" : "Gates concerned (not changed)");
      WrappedText(m_migration.GetGatePlanText());
      break;

   case PhysicsProfileMigration::StepFindings: RenderFindings(); break;

   case PhysicsProfileMigration::StepReview:
      WrappedText(m_migration.GetSummaryText());
      ImGui::Spacing();
      WrappedText("'Apply' makes these changes and selects the 10.9 profile, as one undo step.");
      break;

   default: WrappedText(PhysicsProfileMigration::GetDoneText()); break;
   }
}

void PhysicsProfileWizard::RenderDowngradeWarning()
{
   if (m_openDowngradePopup)
   {
      ImGui::OpenPopup(PhysicsProfileMigration::kDowngradeTitle);
      m_openDowngradePopup = false;
   }
   const float dpi = m_editor.m_liveUI.GetDPI();
   ImGui::SetNextWindowSize(ImVec2(520.f * dpi, 0.f), ImGuiCond_Appearing);
   if (const MenuPopupPadding menuPad; ImGui::BeginPopupModal(PhysicsProfileMigration::kDowngradeTitle, nullptr, ImGuiWindowFlags_NoSavedSettings))
   {
      WrappedText(PhysicsProfileMigration::GetDowngradeWarning());
      ImGui::Separator();
      if (ImGui::Button("Switch to 10.8"))
      {
         EditorUI &editor = m_editor;
         PinTable *const table = editor.m_table;
         editor.m_undo.BeginUndo();
         const PhysicProfile before = table->m_physicProfile;
         editor.m_undo.MarkForAction([table, before]() { table->m_physicProfile = before; },
            [table]()
            {
               const PhysicProfile current = table->m_physicProfile;
               return std::function<void()>([table, current]() { table->m_physicProfile = current; });
            });
         table->m_physicProfile = PhysicProfile::V10_8;
         editor.m_undo.SetLabel(PhysicsProfileMigration::kDowngradeUndoLabel);
         editor.m_undo.EndUndo();
         ImGui::CloseCurrentPopup();
      }
      ImGui::SameLine();
      if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
         ImGui::CloseCurrentPopup();
      ImGui::SetItemDefaultFocus(); // Keyboard navigation starts on Cancel
      ImGui::EndPopup();
   }
}

void PhysicsProfileWizard::Render()
{
   RenderDowngradeWarning();
   if (!m_visible)
      return;

   EditorUI &editor = m_editor;
   // Close once the table left the profile of the step: the conversion was undone (result page), or redone (before Apply)
   if (editor.m_table->m_physicProfile != (m_step == PhysicsProfileMigration::StepDone ? PhysicProfile::V10_9 : PhysicProfile::V10_8))
   {
      m_visible = false;
      return;
   }
   // The analysis holds raw part handles: refresh it when the undo history moved (edits, deletes, undo/redo)
   if (m_step != PhysicsProfileMigration::StepDone && editor.m_undo.TopRecordId() != m_analysisUndoId)
      Analyze();

   const float dpi = editor.m_liveUI.GetDPI();
   ImGui::SetNextWindowSize(ImVec2(640.f * dpi, 520.f * dpi), ImGuiCond_Appearing);
   if (m_focusRequested)
   {
      ImGui::SetNextWindowFocus();
      m_focusRequested = false;
   }
   bool open = true;
   if (!ImGui::Begin(kWindowName.c_str(), &open, ImGuiWindowFlags_NoCollapse))
   {
      ImGui::End();
      m_visible = open;
      return;
   }

   ImGui::TextUnformatted(PhysicsProfileMigration::GetStepHeader(m_step).c_str());
   ImGui::Separator();

   const ImGuiStyle &style = ImGui::GetStyle();
   const float footerHeight = ImGui::GetFrameHeightWithSpacing() + style.ItemSpacing.y;
   ImGui::BeginChild("##Step", ImVec2(0.f, -footerHeight));
   RenderStep();
   ImGui::EndChild();
   ImGui::Separator();

   const auto buttonWidth = [&style](const char *label) { return ImGui::CalcTextSize(label, nullptr, true).x + style.FramePadding.x * 2.f; };
   if (m_step == PhysicsProfileMigration::StepDone)
   {
      if (ImGui::Button(ICON_LC_COPY " Copy Report"))
         ImGui::SetClipboardText(m_report.c_str());
      ImGui::SetItemTooltip("Copies the changes, the manual checks and the re-test list");
      ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth("Close"));
      if (ImGui::Button("Close"))
         open = false;
   }
   else
   {
      if (ImGui::Button("Cancel"))
         open = false;
      const bool canApply = !editor.m_table->IsLocked() && !editor.IsInspectMode();
      const bool review = m_step == PhysicsProfileMigration::StepReview;
      const char *const next = review ? "Apply" : "Next";
      ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth(next) - buttonWidth("Back") - style.ItemSpacing.x);
      ImGui::BeginDisabled(m_step == PhysicsProfileMigration::StepIntro);
      if (ImGui::Button("Back"))
         m_step--;
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::BeginDisabled(review && !canApply);
      if (ImGui::Button(next))
      {
         if (review)
            Apply();
         else
            m_step++;
      }
      ImGui::EndDisabled();
      if (review && !canApply && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
         ImGui::SetTooltip("%s", editor.m_table->IsLocked() ? "The table is locked" : "Not available while inspecting a live table");
   }

   ImGui::End();
   m_visible = open;
}

}
