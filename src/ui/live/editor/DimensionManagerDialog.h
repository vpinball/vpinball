// license:GPLv3+

#pragma once

#include "core/TableDB.h"

namespace VPX::EditorUI
{

class EditorUI;

// Floating 'Dimensions Manager' window (Tools > Dimensions Manager...), ported from the win32
// editor's dialog: the reference table size database (assets/TableSizes.csv) presented as a
// selectable list, next to the edited table's dimensions. The edited fields are kept in inches
// and VP units (editing one updates the other), 'Copy from Reference' fills them from the
// selected reference entry and 'Apply to Table' writes them to the table as one undo step.
class DimensionManagerDialog
{
public:
   explicit DimensionManagerDialog(EditorUI &editor);

   void Show(); // Opens the window, reloading the edited fields from the table (only focuses it when already open)
   void Close() { m_visible = false; }
   bool IsVisible() const { return m_visible; }
   void Render(); // Every frame while the editor UI runs
   void OnTableSwitch(); // The edited table changed: close (the edited fields reference the previous table)

private:
   void ResetEditedFields(); // Reloads the edited fields from the edited table and preselects the closest reference entry
   void ApplyToTable();

   EditorUI &m_editor;
   bool m_visible = false;
   bool m_focusRequested = false;
   bool m_scrollToSelected = false;

   TableDB m_db;
   bool m_dbLoaded = false;
   int m_selected = -1; // Selected reference entry in m_db.m_data

   // Edited fields, initialized from the table when the window opens: width/height in VP units, glass heights in inches
   float m_width = 0.f;
   float m_height = 0.f;
   float m_glassTop = 0.f;
   float m_glassBottom = 0.f;
};

}
