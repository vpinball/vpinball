// license:GPLv3+

#pragma once

#include <array>

#include "core/ieditable.h"

class PinTable;
class Collection;

namespace VPX::EditorUI
{

// UI-free data model of the 'Element Table' window: a flat table of all the table's elements
// (collections, then parts), with one display text per column, ported from the win32 editor's
// Search/Select Element dialog (SearchSelectDialog). All functions are pure and unit-tested;
// the window (ElementTableDialog) only adds rendering and interaction.

enum class ElementTableColumn : int
{
   Name = 0,
   Type,
   Layer,
   Image,
   Material,
   PhysicsMaterial,
   Collection,
   Collidable,
   Visible,
   Timer,
   DepthBias,
   StaticRendering,
   Reflections,
   Surface,
   Count
};
inline constexpr int ElementTableColumnCount = static_cast<int>(ElementTableColumn::Count);

// Boolean columns carry a tri-state (yes / no / not applicable) instead of a plain text,
// used by the typed sorting and the yes/no/any column filters. The other columns are plain text.
constexpr bool ElementTableIsBooleanColumn(const ElementTableColumn column)
{
   return column == ElementTableColumn::Collidable || column == ElementTableColumn::Timer || column == ElementTableColumn::StaticRendering || column == ElementTableColumn::Reflections;
}

enum class TriState
{
   NA, // Not applicable to this row (displayed "N/A"): matches only the 'any' filter, sorts after yes/no
   No,
   Yes
};

struct ElementTableRow
{
   IEditable *part = nullptr; // nullptr for collection rows
   Collection *collection = nullptr; // nullptr for part rows
   std::array<string, ElementTableColumnCount> cells; // Display text of each column
   std::array<string, ElementTableColumnCount> lowerCells; // Lowercase copy, for filtering and sorting
   std::array<TriState, ElementTableColumnCount> tri {}; // Typed value of the boolean columns (NA elsewhere)
   float depthBias = 0.f;
   bool hasDepthBias = false; // Whether the DepthBias cell is numeric (type dependent)
};

// Per-column filters, combined with AND semantics. Text filters are case-insensitive substring
// matches against the rendered cell text and must be stored already lowercased (the caller
// lowercases the user input). Boolean columns use the tri-state filter (NA = no filtering).
struct ElementTableFilter
{
   std::array<string, ElementTableColumnCount> text;
   std::array<TriState, ElementTableColumnCount> tri {}; // NA = any (value-initialized)
   bool Empty() const;
};

// Legacy type display names of the win32 dialog ("Wall" for surfaces, "EMReel" for display reels, ...).
const char *ElementTablePartTypeName(ItemTypeEnum type);

// Rows of the element table: the collections in their storage order, then every scriptable
// part of the table in its storage order (including part groups).
vector<ElementTableRow> ExtractTableRows(const PinTable *table);

bool RowMatchesFilter(const ElementTableRow &row, const ElementTableFilter &filter);

// Stable sort by the given column. Text columns compare case-insensitively on the rendered text,
// boolean columns by their tri-state rank (no < yes < n/a), Depth Bias numerically with the
// non numeric cells sorting after the numeric ones in both directions.
void SortTableRows(vector<ElementTableRow> &rows, ElementTableColumn column, bool ascending);

}
