// license:GPLv3+

#include "core/stdafx.h"
#include "ElementTableDialog.h"

#include "parts/Collection.h"
#include "parts/pintable.h"
#include "ui/live/EditorUI.h"
#include "ui/live/IconsLucide.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/LiveUI.h"
#include "EditorTheme.h"
#include "ViewportPane.h"

#include "imgui/imgui_stdlib.h"

namespace VPX::EditorUI
{

namespace
{
   constexpr struct
   {
      const char *title;
      float width; // Fixed column width, scaled by the display DPI
   } ColumnSetup[ElementTableColumnCount] = {
      { "Name", 200.f },
      { "Type", 80.f },
      { "Layer", 110.f },
      { "Image", 180.f },
      { "Material", 200.f },
      { "Physics Material", 120.f },
      { "Collection", 110.f },
      { "Collidable", 70.f },
      { "Visible", 60.f },
      { "Timer", 60.f },
      { "Depth Bias", 70.f },
      { "Static", 60.f },
      { "Reflections", 80.f },
      { "Surface", 100.f },
   };

   // Push the selection row colors (3 colors, pop with PopStyleColor(3)): dimmed for the rows of a
   // multi selection that are not the active part (same convention as the outliner)
   void PushRowSelectionColors(const bool inactive)
   {
      const ImVec4 color = EditorTheme::V(EditorTheme::RowSelected);
      const ImVec4 hover = EditorTheme::V(EditorTheme::RowSelectedHover);
      const float dim = inactive ? 0.5f : 1.f;
      ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(color.x, color.y, color.z, color.w * dim));
      ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(hover.x, hover.y, hover.z, hover.w * dim));
      ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(hover.x, hover.y, hover.z, hover.w * dim));
   }
}

ElementTableDialog::ElementTableDialog(EditorUI &editor)
   : m_editor(editor)
{
}

void ElementTableDialog::OnTableSwitch()
{
   // The rows hold handles of the previous table's parts and collections: drop everything, rebuild on next render if visible
   m_rows.clear();
   m_visibleRows.clear();
   m_partsFingerprint.clear();
   m_collectionsFingerprint.clear();
   m_undoId = 0;
   m_anchorPart = nullptr;
   m_syncedSelection = Selection();
   m_syncedMultiSel.clear();
}

bool ElementTableDialog::IsStale() const
{
   if (m_rows.empty())
      return true;
   const PinTable *const table = m_editor.m_table;
   if (m_editor.m_undo.TopRecordId() != m_undoId || table->GetParts().size() != m_partsFingerprint.size() || table->GetCollections().size() != m_collectionsFingerprint.size())
      return true;
   for (size_t i = 0; i < m_partsFingerprint.size(); ++i)
      if (table->GetParts()[i] != m_partsFingerprint[i])
         return true;
   for (size_t i = 0; i < m_collectionsFingerprint.size(); ++i)
      if (table->GetCollections()[i] != m_collectionsFingerprint[i])
         return true;
   return false;
}

void ElementTableDialog::RebuildRows()
{
   const PinTable *const table = m_editor.m_table;
   m_undoId = m_editor.m_undo.TopRecordId();
   m_partsFingerprint.assign(table->GetParts().begin(), table->GetParts().end());
   m_collectionsFingerprint.clear();
   for (const Collection *const collection : table->GetCollections())
      m_collectionsFingerprint.push_back(collection);
   m_rows = ExtractTableRows(table);
   ResortRows();
}

void ElementTableDialog::ResortRows() { SortTableRows(m_rows, m_sortColumn, m_sortAscending); }

std::shared_ptr<EditorUIPart> ElementTableDialog::ResolvePart(const IEditable *part) const
{
   const auto it = m_editor.m_editableMap.find(part);
   return it != m_editor.m_editableMap.end() ? it->second : nullptr;
}

void ElementTableDialog::ApplyRangeSelection(const int targetVisibleIndex)
{
   // Range between the anchor row and the clicked one, in the visible (sorted, filtered) order,
   // replacing the selection — the outliner's shift+click semantics. Restricted to the anchor's
   // domain (the selection may not mix desktop backdrop and 3D scene parts).
   int anchorVisibleIndex = -1, targetRow = -1;
   for (int i = 0; i < static_cast<int>(m_visibleRows.size()); ++i)
   {
      const ElementTableRow &row = m_rows[m_visibleRows[i]];
      if (row.part != nullptr && row.part == m_anchorPart)
         anchorVisibleIndex = i;
      if (i == targetVisibleIndex)
         targetRow = m_visibleRows[i];
   }
   const std::shared_ptr<EditorUIPart> targetPart = targetRow >= 0 ? ResolvePart(m_rows[targetRow].part) : nullptr;
   if (m_anchorPart == nullptr || anchorVisibleIndex < 0 || targetPart == nullptr)
   {
      if (targetPart != nullptr)
      {
         m_editor.SetSelection(Selection(targetPart));
         m_anchorPart = m_rows[targetRow].part;
      }
      return;
   }
   vector<std::shared_ptr<EditorUIPart>> range;
   const bool domain = m_anchorPart->m_desktopBackdrop;
   const bool forward = anchorVisibleIndex <= targetVisibleIndex;
   // The clicked part must end up the active one (the last of the multi selection): iterate away from the anchor
   for (int i = forward ? anchorVisibleIndex : targetVisibleIndex; forward ? (i <= targetVisibleIndex) : (i <= anchorVisibleIndex); ++i)
   {
      const ElementTableRow &row = m_rows[m_visibleRows[i]];
      if (row.part == nullptr || row.part->m_desktopBackdrop != domain)
         continue;
      if (std::shared_ptr<EditorUIPart> uiPart = ResolvePart(row.part); uiPart != nullptr && uiPart != targetPart)
         range.push_back(uiPart);
   }
   range.push_back(targetPart);
   m_editor.m_multiSel = range;
   m_editor.m_selection = Selection(targetPart);
   m_editor.m_multiSelImages.clear();
   m_editor.m_multiSelSounds.clear();
   m_editor.m_multiSelMaterials.clear();
}

void ElementTableDialog::Render()
{
   if (!m_visible)
      return;

   if (IsStale())
      RebuildRows();

   EditorUI &editor = m_editor;
   const float dpi = editor.m_liveUI.GetDPI();
   ImGui::SetNextWindowSize(ImVec2(900.f * dpi, 500.f * dpi), ImGuiCond_Appearing);
   if (!ImGui::Begin("Element Table", &m_visible))
   {
      ImGui::End();
      return;
   }

   // Toolbar: row counts, and a reset of all the column filters
   const int total = static_cast<int>(m_rows.size());
   if (m_filterDirty)
   {
      for (int i = 0; i < ElementTableColumnCount; ++i)
         m_filter.text[i] = lowerCase(m_filterInput[i]);
      m_filterDirty = false;
   }
   m_visibleRows.clear();
   for (int i = 0; i < total; ++i)
      if (RowMatchesFilter(m_rows[i], m_filter))
         m_visibleRows.push_back(i);
   const bool filtered = static_cast<int>(m_visibleRows.size()) != total;
   ImGui::TextDisabled(filtered ? "%d of %d elements" : "%d elements", static_cast<int>(m_visibleRows.size()), total);
   const char *const clearLabel = ICON_LC_X " Clear filters";
   const float clearWidth = ImGui::CalcTextSize(clearLabel).x + ImGui::GetStyle().FramePadding.x * 2.f;
   ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - clearWidth);
   ImGui::BeginDisabled(m_filter.Empty() && std::ranges::all_of(m_filterInput, [](const string &input) { return input.empty(); }));
   if (ImGui::SmallButton(clearLabel))
   {
      for (string &input : m_filterInput)
         input.clear();
      for (TriState &tri : m_filter.tri)
         tri = TriState::NA;
      m_filterDirty = true;
   }
   ImGui::EndDisabled();

   ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable | ImGuiTableFlags_Resizable
      | ImGuiTableFlags_SizingFixedFit;
   if (ImGui::BeginTable("##ElementTable", ElementTableColumnCount, tableFlags))
   {
      for (int col = 0; col < ElementTableColumnCount; ++col)
      {
         ImGuiTableColumnFlags columnFlags = ImGuiTableColumnFlags_WidthFixed;
         if (col == static_cast<int>(ElementTableColumn::Name))
            columnFlags |= ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_PreferSortAscending;
         ImGui::TableSetupColumn(ColumnSetup[col].title, columnFlags, ColumnSetup[col].width * dpi, col);
      }
      ImGui::TableSetupScrollFreeze(0, 2); // Header row and filter row stay visible while scrolling
      ImGui::TableHeadersRow();

      // Filter row: a text input per text column, a cycling yes/no/all button per boolean column
      ImGui::TableNextRow();
      for (int col = 0; col < ElementTableColumnCount; ++col)
      {
         ImGui::TableNextColumn();
         ImGui::PushID(col);
         const ElementTableColumn column = static_cast<ElementTableColumn>(col);
         if (ElementTableIsBooleanColumn(column))
         {
            TriState &tri = m_filter.tri[col];
            const char *const labels[] = { "all", "no", "yes" }; // TriState order: NA, No, Yes
            if (ImGui::SmallButton(labels[static_cast<int>(tri)]))
            {
               tri = tri == TriState::NA ? TriState::Yes : tri == TriState::Yes ? TriState::No : TriState::NA;
               m_filterDirty = true;
            }
            if (ImGui::IsItemHovered())
               ImGui::SetTooltip("%s", tri == TriState::NA ? "Filter: show all" : tri == TriState::Yes ? "Filter: yes only" : "Filter: no only");
         }
         else
         {
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputText("##filter", &m_filterInput[col]))
               m_filterDirty = true;
         }
         ImGui::PopID();
      }

      // Sorting: the specs are dirty after a header click (and on the first layout, due to the DefaultSort name column)
      if (ImGuiTableSortSpecs *const sortSpecs = ImGui::TableGetSortSpecs(); sortSpecs != nullptr && sortSpecs->SpecsDirty)
      {
         if (sortSpecs->SpecsCount > 0)
         {
            const int column = sortSpecs->Specs[0].ColumnUserID;
            if (column >= 0 && column < ElementTableColumnCount)
            {
               m_sortColumn = static_cast<ElementTableColumn>(column);
               m_sortAscending = sortSpecs->Specs[0].SortDirection == ImGuiSortDirection_Ascending;
               ResortRows();
            }
         }
         sortSpecs->SpecsDirty = false;
      }

      // Lookup set for the per row selected tests: a linear scan of the multi selection per row would be quadratic
      ankerl::unordered_dense::set<const EditorUIPart *> selectedParts;
      selectedParts.reserve(editor.m_multiSel.size());
      for (const auto &part : editor.m_multiSel)
         selectedParts.insert(part.get());

      const std::shared_ptr<EditorUIPart> activePart = editor.m_selection.GetPart();
      Collection *const activeCollection = editor.m_selection.GetCollection();

      // Pending scroll to the active row: resolve it in the visible rows and force its submission
      // (the clipper would skip it while it is outside the visible range, which is why it needs scrolling)
      int scrollVisibleIndex = -1;
      if (m_scrollToActiveRow)
      {
         for (int i = 0; i < static_cast<int>(m_visibleRows.size()); ++i)
         {
            const ElementTableRow &row = m_rows[m_visibleRows[i]];
            if ((row.collection != nullptr && row.collection == activeCollection) || (row.part != nullptr && activePart != nullptr && ResolvePart(row.part) == activePart))
            {
               scrollVisibleIndex = i;
               break;
            }
         }
         m_scrollToActiveRow = false; // Consumed, whether the row was found or is filtered out
      }

      ImGuiListClipper clipper;
      clipper.Begin(static_cast<int>(m_visibleRows.size()));
      if (scrollVisibleIndex >= 0)
         clipper.IncludeItemByIndex(scrollVisibleIndex);
      while (clipper.Step())
      {
         for (int visIdx = clipper.DisplayStart; visIdx < clipper.DisplayEnd; ++visIdx)
         {
            const int rowIndex = m_visibleRows[visIdx];
            const ElementTableRow &row = m_rows[rowIndex];
            ImGui::PushID(rowIndex);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();

            const bool isCollection = row.collection != nullptr;
            const std::shared_ptr<EditorUIPart> uiPart = isCollection ? nullptr : ResolvePart(row.part);
            const bool selected = isCollection ? (row.collection == activeCollection) : (uiPart != nullptr && selectedParts.contains(uiPart.get()));
            const bool inactive = !isCollection && selected && uiPart != activePart;
            if (selected)
               PushRowSelectionColors(inactive);
            const string label = (isCollection ? ICON_LC_LAYERS " "s : ""s) + row.cells[static_cast<int>(ElementTableColumn::Name)] + "##row";
            const bool clicked = ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick);
            if (selected)
               ImGui::PopStyleColor(3);

            if (visIdx == scrollVisibleIndex && !ImGui::IsItemVisible())
               ImGui::SetScrollHereY();

            if (clicked)
            {
               const ImGuiIO &io = ImGui::GetIO();
               if (isCollection)
                  editor.SetSelection(Selection(row.collection));
               else if (uiPart != nullptr)
               {
                  if (io.KeyCtrl)
                  {
                     editor.TogglePartSelection(uiPart);
                     m_anchorPart = row.part;
                  }
                  else if (io.KeyShift)
                     ApplyRangeSelection(visIdx);
                  else
                  {
                     editor.SetSelection(Selection(uiPart));
                     m_anchorPart = row.part;
                     if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        if (ViewportPane *const viewport = editor.GetTargetViewport(); viewport != nullptr)
                           viewport->FrameSelection();
                  }
               }
            }

            // Remaining cells, overlaid on the row-spanning selectable
            for (int col = 1; col < ElementTableColumnCount; ++col)
            {
               ImGui::TableNextColumn();
               const string &text = row.cells[col];
               if (!text.empty())
                  ImGui::TextUnformatted(text.c_str());
            }
            ImGui::PopID();
         }
      }
      ImGui::EndTable();
   }

   // Up/Down navigation: move the active selection within the visible rows (not while editing a filter)
   if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive() && !m_visibleRows.empty())
   {
      const bool down = ImGui::IsKeyPressed(ImGuiKey_DownArrow);
      const bool up = !down && ImGui::IsKeyPressed(ImGuiKey_UpArrow);
      if (down || up)
      {
         int current = -1;
         for (int i = 0; i < static_cast<int>(m_visibleRows.size()); ++i)
         {
            const ElementTableRow &row = m_rows[m_visibleRows[i]];
            if ((row.collection != nullptr && row.collection == editor.m_selection.GetCollection())
               || (row.part != nullptr && editor.m_selection.GetPart() != nullptr && ResolvePart(row.part) == editor.m_selection.GetPart()))
            {
               current = i;
               break;
            }
         }
         const int count = static_cast<int>(m_visibleRows.size());
         const int next = current < 0 ? (down ? 0 : count - 1) : clamp(current + (down ? 1 : -1), 0, count - 1);
         const ElementTableRow &row = m_rows[m_visibleRows[next]];
         if (row.collection != nullptr)
            editor.SetSelection(Selection(row.collection));
         else if (const std::shared_ptr<EditorUIPart> uiPart = ResolvePart(row.part); uiPart != nullptr)
         {
            editor.SetSelection(Selection(uiPart));
            m_anchorPart = row.part;
         }
         m_scrollToActiveRow = true;
      }
   }

   // Mirror the selection, detecting changes (viewport, outliner, undo, ...) to reveal the active row.
   // The window's own clicks trigger the same scroll but it is a no-op for them: the clicked row is visible.
   if (editor.m_selection != m_syncedSelection || editor.m_multiSel != m_syncedMultiSel)
      m_scrollToActiveRow = true;
   m_syncedSelection = editor.m_selection;
   m_syncedMultiSel = editor.m_multiSel;

   ImGui::End();
}

}
