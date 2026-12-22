// license:GPLv3+

#include "core/stdafx.h"
#include "DimensionManagerDialog.h"

#include "parts/pintable.h"
#include "ui/live/EditorUI.h"
#include "ui/live/IconsLucide.h"
#include "ui/live/LiveUI.h"

namespace VPX::EditorUI
{

DimensionManagerDialog::DimensionManagerDialog(EditorUI &editor)
   : m_editor(editor)
{
}

void DimensionManagerDialog::Show()
{
   if (m_visible)
   {
      m_focusRequested = true; // Already open: keep the edited fields
      return;
   }
   if (!m_dbLoaded)
   {
      m_db.Load();
      m_dbLoaded = true;
   }
   ResetEditedFields();
   m_visible = true;
}

void DimensionManagerDialog::OnTableSwitch() { m_visible = false; }

void DimensionManagerDialog::ResetEditedFields()
{
   const PinTable *const table = m_editor.m_table;
   m_width = table->GetTableWidth();
   m_height = table->GetHeight();
   m_glassTop = VPUTOINCHES(table->m_glassTopHeight);
   m_glassBottom = VPUTOINCHES(table->m_glassBottomHeight);
   m_selected = m_db.GetBestSizeMatch(m_width, m_height, table->m_glassTopHeight, table->m_glassBottomHeight);
   m_scrollToSelected = true;
}

void DimensionManagerDialog::ApplyToTable()
{
   PinTable *const table = m_editor.m_table;
   if (table->IsLocked() || m_editor.IsInspectMode())
      return;

   // One undo step restoring the 4 dimensions, redoable (see PinUndo::MarkForAction). Stores the right/bottom bounds that
   // SetTableWidth/SetHeight write, not the width/height read back (right - left, bottom - top), which differ when left/top are not 0
   struct State
   {
      float right, bottom, glassTop, glassBottom;
   };
   const auto capture = [table]() { return State { table->m_right, table->m_bottom, table->m_glassTopHeight, table->m_glassBottomHeight }; };
   const auto restore = [table](const State &state)
   {
      table->m_right = state.right;
      table->m_bottom = state.bottom;
      table->m_glassTopHeight = state.glassTop;
      table->m_glassBottomHeight = state.glassBottom;
   };
   const State before = capture();
   m_editor.m_undo.BeginUndo();
   m_editor.m_undo.MarkForAction([table, before, restore]() { restore(before); },
      [table, capture, restore]()
      {
         const State current = capture();
         return std::function<void()>([table, current, restore]() { restore(current); });
      });
   // Invalid (zero or negative) fields are left unchanged, like the win32 dialog
   if (m_width > 0.f)
      table->SetTableWidth(m_width);
   if (m_height > 0.f)
      table->SetHeight(m_height);
   if (m_glassTop > 0.f)
      table->m_glassTopHeight = INCHESTOVPU(m_glassTop);
   if (m_glassBottom > 0.f)
      table->m_glassBottomHeight = INCHESTOVPU(m_glassBottom);
   m_editor.m_undo.SetLabel("Table Dimensions");
   m_editor.m_undo.EndUndo();
}

void DimensionManagerDialog::Render()
{
   if (!m_visible)
      return;

   PinTable *const table = m_editor.m_table;
   const float dpi = m_editor.m_liveUI.GetDPI();
   if (m_focusRequested)
   {
      ImGui::SetNextWindowFocus();
      m_focusRequested = false;
   }
   ImGui::SetNextWindowSize(ImVec2(820.f * dpi, 470.f * dpi), ImGuiCond_Appearing);
   if (!ImGui::Begin(ICON_LC_RULER " Dimensions Manager###DimensionManagerDialog", &m_visible))
   {
      ImGui::End();
      return;
   }

   const bool locked = table->IsLocked() || m_editor.IsInspectMode();

   // Reference table list, the selection driving the readonly reference details
   const float listWidth = 380.f * dpi;
   ImGui::BeginChild("##ReferenceList", ImVec2(listWidth, 0.f), ImGuiChildFlags_Borders);
   if (m_db.m_data.empty())
   {
      ImGui::TextDisabled("No reference table database found (assets/TableSizes.csv).");
   }
   else
   {
      const ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
      if (ImGui::BeginTable("##References", 5, tableFlags))
      {
         ImGui::TableSetupColumn("Manufacturer", ImGuiTableColumnFlags_WidthStretch);
         ImGui::TableSetupColumn("Width", ImGuiTableColumnFlags_WidthFixed, 50.f * dpi);
         ImGui::TableSetupColumn("Height", ImGuiTableColumnFlags_WidthFixed, 50.f * dpi);
         ImGui::TableSetupColumn("Bot.", ImGuiTableColumnFlags_WidthFixed, 45.f * dpi);
         ImGui::TableSetupColumn("Top", ImGuiTableColumnFlags_WidthFixed, 45.f * dpi);
         ImGui::TableSetupScrollFreeze(0, 1);
         ImGui::TableHeadersRow();
         const int count = static_cast<int>(m_db.m_data.size());
         for (int i = 0; i < count; ++i)
         {
            const TableDB::Entry &entry = m_db.m_data[i];
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::Selectable(entry.name.c_str(), m_selected == i, ImGuiSelectableFlags_SpanAllColumns))
               m_selected = i;
            if (m_scrollToSelected && m_selected == i)
            {
               ImGui::SetScrollHereY();
               m_scrollToSelected = false;
            }
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", entry.width);
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", entry.height);
            ImGui::TableNextColumn();
            ImGui::Text("%.3f", entry.glassBottom);
            ImGui::TableNextColumn();
            ImGui::Text("%.3f", entry.glassTop);
            ImGui::PopID();
         }
         ImGui::EndTable();

         // Up/Down navigates the list while the window is focused
         if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
         {
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
               m_selected = m_selected < 0 ? 0 : min(m_selected + 1, count - 1);
            else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
               m_selected = m_selected < 0 ? count - 1 : max(m_selected - 1, 0);
         }
      }
   }
   ImGui::EndChild();

   ImGui::SameLine();

   // Reference details and edited fields
   ImGui::BeginChild("##Details", ImVec2(0.f, 0.f));
   ImGui::SeparatorText("Selected Reference");
   if (m_selected >= 0 && m_selected < static_cast<int>(m_db.m_data.size()))
   {
      const TableDB::Entry &ref = m_db.m_data[m_selected];
      ImGui::TextUnformatted(ref.name.c_str());
      ImGui::Text("Size: %.2f x %.2f in (%.1f x %.1f VP)", ref.width, ref.height, INCHESTOVPU(ref.width), INCHESTOVPU(ref.height));
      ImGui::Text("Glass height: %.3f in (bottom), %.3f in (top)", ref.glassBottom, ref.glassTop);
      ImGui::Text("Aspect ratio: %.3f", ref.height / ref.width);
      if (!ref.comment.empty())
      {
         ImGui::PushTextWrapPos(0.f);
         ImGui::TextDisabled("%s", ref.comment.c_str());
         ImGui::PopTextWrapPos();
      }
   }
   else
      ImGui::TextDisabled("Select a reference table in the list.");

   ImGui::SeparatorText("Edited Table");
   if (locked)
      ImGui::TextDisabled("%s", table->IsLocked() ? "The table is locked: unlock it to edit its dimensions." : "Dimensions can not be edited while inspecting a play test.");
   ImGui::BeginDisabled(locked);

   // Width and height rows: coupled inches / VP units inputs (editing one updates the other)
   const float inputWidth = 75.f * dpi;
   const auto sizeRow = [&inputWidth, dpi](const char *label, float &vpValue)
   {
      ImGui::TextUnformatted(label);
      ImGui::SameLine(95.f * dpi);
      ImGui::PushID(label);
      ImGui::SetNextItemWidth(inputWidth);
      float inches = VPUTOINCHES(vpValue);
      if (ImGui::InputFloat("##in", &inches, 0.f, 0.f, "%.3f"))
         vpValue = INCHESTOVPU(inches);
      ImGui::SameLine();
      ImGui::TextUnformatted("in");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(inputWidth);
      float vp = vpValue;
      if (ImGui::InputFloat("##vp", &vp, 0.f, 0.f, "%.1f"))
         vpValue = vp;
      ImGui::SameLine();
      ImGui::TextUnformatted("VP");
      ImGui::PopID();
   };
   sizeRow("Width", m_width);
   sizeRow("Height", m_height);

   // Glass heights are authored in inches only (same as the win32 dialog)
   const auto glassRow = [&inputWidth, dpi](const char *label, float &inches)
   {
      ImGui::TextUnformatted(label);
      ImGui::SameLine(95.f * dpi);
      ImGui::PushID(label);
      ImGui::SetNextItemWidth(inputWidth);
      ImGui::InputFloat("##in", &inches, 0.f, 0.f, "%.3f");
      ImGui::SameLine();
      ImGui::TextUnformatted("in");
      ImGui::PopID();
   };
   glassRow("Glass Top", m_glassTop);
   glassRow("Glass Bottom", m_glassBottom);

   if (m_width > 0.f)
      ImGui::Text("Aspect ratio: %.3f", m_height / m_width);

   // The apply button is enabled when at least one valid field differs from the table (the win32 dialog's rule)
   const bool canApply = !locked
      && ((m_width > 0.f && table->GetTableWidth() != m_width) || (m_height > 0.f && table->GetHeight() != m_height)
         || (m_glassTop > 0.f && table->m_glassTopHeight != INCHESTOVPU(m_glassTop)) || (m_glassBottom > 0.f && table->m_glassBottomHeight != INCHESTOVPU(m_glassBottom)));

   ImGui::Spacing();
   ImGui::BeginDisabled(m_selected < 0 || m_selected >= static_cast<int>(m_db.m_data.size()));
   if (ImGui::Button("Copy from Reference"))
   {
      const TableDB::Entry &ref = m_db.m_data[m_selected];
      m_width = INCHESTOVPU(ref.width);
      m_height = INCHESTOVPU(ref.height);
      m_glassTop = ref.glassTop;
      m_glassBottom = ref.glassBottom;
   }
   if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Copy the selected reference dimensions into the edited fields");
   ImGui::EndDisabled();
   ImGui::SameLine();
   ImGui::BeginDisabled(!canApply);
   if (ImGui::Button("Apply to Table"))
      ApplyToTable();
   if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Write the edited dimensions to the table (one undo step)");
   ImGui::EndDisabled();

   ImGui::EndDisabled(); // locked
   ImGui::EndChild();

   ImGui::End();
}

}
