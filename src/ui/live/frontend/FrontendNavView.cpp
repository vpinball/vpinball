// license:GPLv3+

#include "core/stdafx.h"
#include "ui/live/frontend/FrontendNavView.h"

namespace VPX::Frontend
{

namespace
{
   bool EqualsNoCase(const string& a, const string& b) { return lowerCase(a) == lowerCase(b); }

   int ParseDecade(const string& filterValue)
   {
      // The year filter value is the decade start year as a string (e.g. "1990")
      const int decade = std::atoi(filterValue.c_str());
      return decade >= 1000 ? (decade / 10) * 10 : -1;
   }

   std::string_view TitleKey(const TableCatalog::Entry& entry, const bool ignoreArticles)
   {
      std::string_view key = entry.sortTitle;
      if (ignoreArticles)
         for (const std::string_view article : { "the "sv, "an "sv, "a "sv })
            if (key.size() > article.size() && key.starts_with(article))
            {
               key.remove_prefix(article.size());
               break;
            }
      return key;
   }

   // The primary ordering key comparisons. Ties are always broken by ascending sort title then
   // table path, whatever the direction, so the ordering stays deterministic.
   int CompareKeys(const TableCatalog::Entry& a, const TableCatalog::Entry& b, const NavSort sort, const bool ignoreArticles)
   {
      switch (sort)
      {
      case NavSort::Year:
         if (a.info.year != b.info.year)
            return a.info.year < b.info.year ? -1 : 1;
         break;
      case NavSort::Manufacturer:
      {
         const string ma = lowerCase(a.info.manufacturer);
         const string mb = lowerCase(b.info.manufacturer);
         if (ma != mb)
            return ma < mb ? -1 : 1;
         break;
      }
      case NavSort::LastPlayed:
         // Fixed width ISO UTC stamps: lexicographic comparison is chronological, empty (never
         // played) sorts below any date
         if (a.vpx.lastRun != b.vpx.lastRun)
            return a.vpx.lastRun < b.vpx.lastRun ? -1 : 1;
         break;
      case NavSort::PlayCount:
         if (a.vpx.startCount != b.vpx.startCount)
            return a.vpx.startCount < b.vpx.startCount ? -1 : 1;
         break;
      case NavSort::Title:
      default:
      {
         const std::string_view ta = TitleKey(a, ignoreArticles);
         const std::string_view tb = TitleKey(b, ignoreArticles);
         if (ta != tb)
            return ta < tb ? -1 : 1;
         break;
      }
      }
      return 0;
   }

   bool EntryLess(const TableCatalog::Entry& a, const TableCatalog::Entry& b, const NavSort sort, const bool ascending, const bool ignoreArticles)
   {
      const int cmp = CompareKeys(a, b, sort, ignoreArticles);
      if (cmp != 0)
         return ascending ? cmp < 0 : cmp > 0;
      const std::string_view ta = TitleKey(a, ignoreArticles);
      const std::string_view tb = TitleKey(b, ignoreArticles);
      if (ta != tb)
         return ta < tb;
      if (a.sortTitle != b.sortTitle)
         return a.sortTitle < b.sortTitle;
      return a.tablePath < b.tablePath;
   }
}

bool CanDropMissingNavTarget(const bool pathReconciled, const bool targetInCatalog) { return pathReconciled && !targetInCatalog; }

bool MatchesNavFilter(const TableCatalog::Entry& entry, const NavFilter filter, const string& filterValue)
{
   switch (filter)
   {
   case NavFilter::Favorite: return entry.user.favorite;
   case NavFilter::Tag: return std::ranges::any_of(entry.user.tags, [&filterValue](const string& tag) { return EqualsNoCase(tag, filterValue); });
   case NavFilter::Manufacturer: return EqualsNoCase(entry.info.manufacturer, filterValue);
   case NavFilter::Year:
   {
      const int decade = ParseDecade(filterValue);
      return decade >= 0 && entry.info.year >= decade && entry.info.year <= decade + 9;
   }
   case NavFilter::None:
   default: return true;
   }
}

vector<int> BuildNavView(const vector<TableCatalog::Entry>& entries, const NavFilter filter, const string& filterValue, const NavSort sort, const bool ascending, const bool ignoreArticles)
{
   vector<int> view;
   view.reserve(entries.size());
   for (int i = 0; i < static_cast<int>(entries.size()); ++i)
      if (MatchesNavFilter(entries[i], filter, filterValue))
         view.push_back(i);
   std::ranges::sort(view, [&entries, sort, ascending, ignoreArticles](const int lhs, const int rhs) { return EntryLess(entries[lhs], entries[rhs], sort, ascending, ignoreArticles); });
   return view;
}

vector<std::pair<string, string>> CollectNavFilterValues(const vector<TableCatalog::Entry>& entries, const NavFilter filter)
{
   // Case-insensitive deduplication: the first spelling encountered is kept for the display
   ankerl::unordered_dense::map<string, string> values;
   const auto add = [&values](const string& value)
   {
      if (!value.empty())
         values.try_emplace(lowerCase(value), value);
   };
   if (filter == NavFilter::Tag)
   {
      for (const TableCatalog::Entry& entry : entries)
         for (const string& tag : entry.user.tags)
            add(tag);
   }
   else if (filter == NavFilter::Manufacturer)
   {
      for (const TableCatalog::Entry& entry : entries)
         add(entry.info.manufacturer);
   }
   else if (filter == NavFilter::Year)
   {
      for (const TableCatalog::Entry& entry : entries)
         if (entry.info.year >= 1000)
         {
            const int decade = (entry.info.year / 10) * 10;
            values.try_emplace(std::to_string(decade), std::to_string(decade) + 's');
         }
   }
   vector<std::pair<string, string>> result;
   result.reserve(values.size());
   for (const auto& [key, label] : values)
   {
      if (filter == NavFilter::Year)
         result.emplace_back(key, label); // key is the decade start year, label the display name
      else
         result.emplace_back(label, label); // value is the original spelling
   }
   std::ranges::sort(result, [](const auto& a, const auto& b) { return lowerCase(a.second) < lowerCase(b.second); });
   return result;
}

string NavGroupKey(const TableCatalog::Entry& entry, const NavSort sort, const bool ignoreArticles)
{
   switch (sort)
   {
   case NavSort::Year: return std::to_string(entry.info.year);
   case NavSort::Manufacturer: return lowerCase(entry.info.manufacturer);
   case NavSort::LastPlayed: return entry.vpx.lastRun.substr(0, 10); // Jump by play date, not timestamp
   case NavSort::PlayCount: return std::to_string(entry.vpx.startCount);
   case NavSort::Title:
   default:
   {
      const std::string_view key = TitleKey(entry, ignoreArticles);
      return key.empty() ? " "s : string(key.substr(0, 1));
   }
   }
}

}
