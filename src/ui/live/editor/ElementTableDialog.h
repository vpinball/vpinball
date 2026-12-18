// license:GPLv3+

#pragma once

#include "ElementTableModel.h"
#include "Selection.h"
#include "imgui/imgui.h"

#include <memory>
#include <vector>

class IEditable;
class Collection;

namespace VPX::EditorUI
{

class EditorUI;
class EditorUIPart;

// Floating 'Element Table' window (Tools > Element Table...): a flat, sortable and filterable
// table of all the table's elements with their main properties, ported from the win32 editor's
// Search/Select Element dialog. The window is non modal and read-only: clicking rows applies
// the selection live (ctrl/shift multi selection), double click frames a part in the viewport,
// and selection changes made elsewhere are reflected in the rows.
class ElementTableDialog
{
public:
   explicit ElementTableDialog(EditorUI &editor);

   void Show() { m_visible = true; }
   void Close() { m_visible = false; }
   bool IsVisible() const { return m_visible; }
   void Render(); // Every frame while the editor UI runs
   void OnTableSwitch(); // The edited table changed: drop the stale rows, rebuild if still visible

private:
   void RebuildRows(); // Re-extract the rows of the current table, keeping sort and filters
   bool IsStale() const;
   void ResortRows();
   std::shared_ptr<EditorUIPart> ResolvePart(const IEditable *part) const;
   void ApplyRangeSelection(int targetVisibleIndex);

   EditorUI &m_editor;
   bool m_visible = false;

   // Row cache, in the current sort order (rebuilt when the table content or the sort changes)
   vector<ElementTableRow> m_rows;
   ElementTableColumn m_sortColumn = ElementTableColumn::Name;
   bool m_sortAscending = true;
   // Indices in m_rows of the rows passing the filters, rebuilt every frame
   vector<int> m_visibleRows;

   // Filter widgets state: the raw user input of the text columns, lowercased into m_filter when it changes
   std::array<string, ElementTableColumnCount> m_filterInput;
   ElementTableFilter m_filter;
   bool m_filterDirty = true;

   // Staleness fingerprint of the row cache: the undo history id (all undoable edits) plus the
   // part/collection lists (structural changes may re-create parts without an edit on them)
   uint64_t m_undoId = 0;
   vector<const IEditable *> m_partsFingerprint;
   vector<const Collection *> m_collectionsFingerprint;

   // Selection state mirrored at the end of each Render: external changes (viewport, outliner, ...)
   // are detected by comparing, and the active row is scrolled into view. Selections applied by the
   // window's own clicks are captured by the same end-of-frame snapshot, which suppresses the scroll.
   Selection m_syncedSelection;
   vector<std::shared_ptr<EditorUIPart>> m_syncedMultiSel;
   bool m_scrollToActiveRow = false;

   const IEditable *m_anchorPart = nullptr; // Shift+click range selection anchor (part rows only)
   int m_navigateToVisibleIndex = -1; // Pending up/down keyboard navigation target
};

}
