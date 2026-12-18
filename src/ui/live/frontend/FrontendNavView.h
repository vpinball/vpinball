// license:GPLv3+

#pragma once

#include "core/TableCatalog.h"

namespace VPX::Frontend
{

// Filter applied to the tables displayed in the frontend. Persisted as int in Frontend.NavFilter.
enum class NavFilter : int
{
   None = 0,
   Favorite = 1,
   Tag = 2,
   Manufacturer = 3,
   Year = 4
};

// Sort key of the tables displayed in the frontend. Persisted as int in Frontend.NavSort.
enum class NavSort : int
{
   Title = 0,
   Year = 1,
   Manufacturer = 2,
   LastPlayed = 3,
   PlayCount = 4
};

// The filtered then sorted catalog indices (view position -> catalog index). filterValue is only
// meaningful for the Tag (a tag), Manufacturer (a manufacturer name) and Year (the decade start
// year as a string, e.g. "1990") filters. Ties are always broken by ascending sort title then
// table path, whatever the direction. When ignoreArticles is set, a leading
// "the", "a" or "an" is skipped when ordering by title.
vector<int> BuildNavView(const vector<TableCatalog::Entry>& entries, NavFilter filter, const string& filterValue, NavSort sort, bool ascending, bool ignoreArticles = false);

// Whether an entry passes a filter (see BuildNavView for the filterValue meaning)
bool MatchesNavFilter(const TableCatalog::Entry& entry, NavFilter filter, const string& filterValue);

// Whether a target missing from the filtered navigation view may be forgotten. Only the complete
// path reconciliation can prove that it is gone: before that, or while it remains in the unfiltered
// catalog, it may reappear once its details finish reloading.
bool CanDropMissingNavTarget(bool pathReconciled, bool targetInCatalog);

// The distinct filter values present in the catalog, case-insensitively deduplicated and sorted
// alphabetically, as (value, label) pairs. For the Year filter, values are the decade start years
// as strings (e.g. "1990") and labels the decade names (e.g. "1990s").
vector<std::pair<string, string>> CollectNavFilterValues(const vector<TableCatalog::Entry>& entries, NavFilter filter);

// The key defining the group of an entry for the magna-button group jump: first letter of the
// sort title for the Title sort, the distinct key value for the other sorts (the date part of
// the last run for LastPlayed). Entries sharing their group key form contiguous groups in a view
// sorted by the matching key.
string NavGroupKey(const TableCatalog::Entry& entry, NavSort sort, bool ignoreArticles = false);

}
