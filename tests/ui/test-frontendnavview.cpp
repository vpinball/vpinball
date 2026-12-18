// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "ui/live/frontend/FrontendNavView.h"

#include "doctest.h"

using VPX::Frontend::BuildNavView;
using VPX::Frontend::CanDropMissingNavTarget;
using VPX::Frontend::CollectNavFilterValues;
using VPX::Frontend::MatchesNavFilter;
using VPX::Frontend::NavFilter;
using VPX::Frontend::NavGroupKey;
using VPX::Frontend::NavSort;

namespace
{
TableCatalog::Entry MakeEntry(const string& path, const string& sortTitle)
{
   TableCatalog::Entry entry;
   entry.tablePath = path;
   entry.sortTitle = sortTitle;
   return entry;
}

// A small catalog covering the interactions of every filter and sort key:
// 0 Attack from Mars - Bally - 1995 - favorite, tags {space, classic}, 3 plays, last played 2024-03-05
// 1 Medieval Madness - Williams - 1997 - tags {castle}, 10 plays, last played 2024-06-01
// 2 Twilight Zone - Bally - 1993 - never played
// 3 Star Trek - williams (lowercase) - 1993 - favorite, tags {space}, 1 play, last played 2023-12-20
// 4 No Good Gofers - Williams - 1997 - 5 plays, same day as Medieval Madness, later time
vector<TableCatalog::Entry> MakeCatalog()
{
   vector<TableCatalog::Entry> entries;

   TableCatalog::Entry afm = MakeEntry("tables/afm.vpx", "attack from mars");
   afm.info.manufacturer = "Bally";
   afm.info.year = 1995;
   afm.user.favorite = true;
   afm.user.tags = { "space", "classic" };
   afm.vpx.startCount = 3;
   afm.vpx.lastRun = "2024-03-05T20:15:00Z";
   entries.push_back(afm);

   TableCatalog::Entry mm = MakeEntry("tables/mm.vpx", "medieval madness");
   mm.info.manufacturer = "Williams";
   mm.info.year = 1997;
   mm.user.tags = { "castle" };
   mm.vpx.startCount = 10;
   mm.vpx.lastRun = "2024-06-01T10:00:00Z";
   entries.push_back(mm);

   TableCatalog::Entry tz = MakeEntry("tables/tz.vpx", "twilight zone");
   tz.info.manufacturer = "Bally";
   tz.info.year = 1993;
   entries.push_back(tz);

   TableCatalog::Entry st = MakeEntry("tables/st.vpx", "star trek");
   st.info.manufacturer = "williams";
   st.info.year = 1993;
   st.user.favorite = true;
   st.user.tags = { "space" };
   st.vpx.startCount = 1;
   st.vpx.lastRun = "2023-12-20T18:00:00Z";
   entries.push_back(st);

   TableCatalog::Entry ngg = MakeEntry("tables/ngg.vpx", "no good gofers");
   ngg.info.manufacturer = "Williams";
   ngg.info.year = 1997;
   ngg.vpx.startCount = 5;
   ngg.vpx.lastRun = "2024-06-01T22:30:00Z";
   entries.push_back(ngg);

   return entries;
}
}

TEST_CASE("FrontendNavView filtering")
{
   const vector<TableCatalog::Entry> entries = MakeCatalog();

   SUBCASE("no filter passes everything")
   {
      const vector<int> view = BuildNavView(entries, NavFilter::None, "", NavSort::Title, true);
      CHECK(view.size() == 5);
   }

   SUBCASE("favorites only")
   {
      const vector<int> view = BuildNavView(entries, NavFilter::Favorite, "", NavSort::Title, true);
      REQUIRE(view.size() == 2);
      CHECK(std::ranges::find(view, 0) != view.end());
      CHECK(std::ranges::find(view, 3) != view.end());
   }

   SUBCASE("tag matching is case insensitive and covers multi-tag tables")
   {
      const vector<int> view = BuildNavView(entries, NavFilter::Tag, "Space", NavSort::Title, true);
      REQUIRE(view.size() == 2);
      CHECK(std::ranges::find(view, 0) != view.end());
      CHECK(std::ranges::find(view, 3) != view.end());
      CHECK(BuildNavView(entries, NavFilter::Tag, "classic", NavSort::Title, true).size() == 1);
      CHECK(BuildNavView(entries, NavFilter::Tag, "missing", NavSort::Title, true).empty());
   }

   SUBCASE("manufacturer matching is case insensitive")
   {
      const vector<int> view = BuildNavView(entries, NavFilter::Manufacturer, "Williams", NavSort::Title, true);
      CHECK(view.size() == 3);
      CHECK(BuildNavView(entries, NavFilter::Manufacturer, "bally", NavSort::Title, true).size() == 2);
      CHECK(BuildNavView(entries, NavFilter::Manufacturer, "Gottlieb", NavSort::Title, true).empty());
   }

   SUBCASE("year filter matches the decade bounds and never matches unknown years")
   {
      const vector<int> nineties = BuildNavView(entries, NavFilter::Year, "1990", NavSort::Title, true);
      CHECK(nineties.size() == 5);
      CHECK(BuildNavView(entries, NavFilter::Year, "1980", NavSort::Title, true).empty());
      CHECK(BuildNavView(entries, NavFilter::Year, "2000", NavSort::Title, true).empty());

      TableCatalog::Entry unknown = MakeEntry("tables/unknown.vpx", "unknown");
      CHECK(!MatchesNavFilter(unknown, NavFilter::Year, "1990"));
      TableCatalog::Entry boundary = MakeEntry("tables/b.vpx", "b");
      boundary.info.year = 1999;
      CHECK(MatchesNavFilter(boundary, NavFilter::Year, "1990"));
      boundary.info.year = 2000;
      CHECK(!MatchesNavFilter(boundary, NavFilter::Year, "1990"));
      CHECK(MatchesNavFilter(boundary, NavFilter::Year, "2000"));
   }

   SUBCASE("an invalid decade value matches nothing")
   {
      CHECK(BuildNavView(entries, NavFilter::Year, "junk", NavSort::Title, true).empty());
      CHECK(BuildNavView(entries, NavFilter::Year, "", NavSort::Title, true).empty());
   }
}

TEST_CASE("FrontendNavView sorting")
{
   const vector<TableCatalog::Entry> entries = MakeCatalog();

   SUBCASE("title ascending follows the sort titles, descending reverses")
   {
      const vector<int> asc = BuildNavView(entries, NavFilter::None, "", NavSort::Title, true);
      REQUIRE(asc.size() == 5);
      CHECK(entries[asc[0]].sortTitle == "attack from mars");
      CHECK(entries[asc[4]].sortTitle == "twilight zone");
      const vector<int> desc = BuildNavView(entries, NavFilter::None, "", NavSort::Title, false);
      CHECK(entries[desc[0]].sortTitle == "twilight zone");
      CHECK(entries[desc[4]].sortTitle == "attack from mars");
   }

   SUBCASE("year ordering, ties broken by title")
   {
      const vector<int> asc = BuildNavView(entries, NavFilter::None, "", NavSort::Year, true);
      REQUIRE(asc.size() == 5);
      // 1993: star trek before twilight zone (title tie-break), then 1995, then the two 1997
      CHECK(entries[asc[0]].sortTitle == "star trek");
      CHECK(entries[asc[1]].sortTitle == "twilight zone");
      CHECK(entries[asc[2]].sortTitle == "attack from mars");
      CHECK(entries[asc[3]].sortTitle == "medieval madness");
      CHECK(entries[asc[4]].sortTitle == "no good gofers");
      const vector<int> desc = BuildNavView(entries, NavFilter::None, "", NavSort::Year, false);
      // Primary key reversed: 1997 group first, but the title tie-break inside stays ascending
      CHECK(entries[desc[0]].sortTitle == "medieval madness");
      CHECK(entries[desc[1]].sortTitle == "no good gofers");
      CHECK(entries[desc[4]].sortTitle == "twilight zone");
   }

   SUBCASE("manufacturer ordering is case insensitive, empty first ascending")
   {
      vector<TableCatalog::Entry> withBlank = entries;
      TableCatalog::Entry blank = MakeEntry("tables/aaa.vpx", "aaa blank maker");
      withBlank.push_back(blank);
      const vector<int> asc = BuildNavView(withBlank, NavFilter::None, "", NavSort::Manufacturer, true);
      CHECK(withBlank[asc[0]].info.manufacturer.empty());
      // Bally x2 (title tie-break), then williams/Williams merged whatever the spelling
      CHECK(withBlank[asc[1]].info.manufacturer == "Bally");
      CHECK(withBlank[asc[2]].info.manufacturer == "Bally");
      CHECK(lowerCase(withBlank[asc[3]].info.manufacturer) == "williams");
   }

   SUBCASE("last played: never played first ascending, last descending")
   {
      const vector<int> asc = BuildNavView(entries, NavFilter::None, "", NavSort::LastPlayed, true);
      CHECK(entries[asc[0]].vpx.lastRun.empty());
      CHECK(entries[asc[1]].vpx.lastRun == "2023-12-20T18:00:00Z");
      CHECK(entries[asc[4]].vpx.lastRun == "2024-06-01T22:30:00Z");
      const vector<int> desc = BuildNavView(entries, NavFilter::None, "", NavSort::LastPlayed, false);
      CHECK(entries[desc[0]].vpx.lastRun == "2024-06-01T22:30:00Z");
      CHECK(entries[desc[4]].vpx.lastRun.empty());
   }

   SUBCASE("play count ordering, zero first ascending")
   {
      const vector<int> asc = BuildNavView(entries, NavFilter::None, "", NavSort::PlayCount, true);
      CHECK(entries[asc[0]].vpx.startCount == 0);
      CHECK(entries[asc[1]].vpx.startCount == 1);
      CHECK(entries[asc[4]].vpx.startCount == 10);
      const vector<int> desc = BuildNavView(entries, NavFilter::None, "", NavSort::PlayCount, false);
      CHECK(entries[desc[0]].vpx.startCount == 10);
      CHECK(entries[desc[4]].vpx.startCount == 0);
   }

   SUBCASE("tie break falls back to table path for identical titles")
   {
      vector<TableCatalog::Entry> twins;
      twins.push_back(MakeEntry("tables/bbb.vpx", "same title"));
      twins.push_back(MakeEntry("tables/aaa.vpx", "same title"));
      const vector<int> view = BuildNavView(twins, NavFilter::None, "", NavSort::Title, true);
      REQUIRE(view.size() == 2);
      CHECK(twins[view[0]].tablePath == "tables/aaa.vpx");
   }
}

TEST_CASE("FrontendNavView missing navigation targets")
{
   SUBCASE("a target hidden by the active filter is not dropped")
   {
      CHECK(!CanDropMissingNavTarget(true, true));
      CHECK(!CanDropMissingNavTarget(false, true));
   }

   SUBCASE("the completed path pass drops only targets absent from the catalog")
   {
      CHECK(CanDropMissingNavTarget(true, false));
      CHECK(!CanDropMissingNavTarget(false, false));
   }
}

TEST_CASE("FrontendNavView filter values")
{
   const vector<TableCatalog::Entry> entries = MakeCatalog();

   SUBCASE("tags are deduplicated case insensitively and sorted")
   {
      const auto tags = CollectNavFilterValues(entries, NavFilter::Tag);
      REQUIRE(tags.size() == 3);
      vector<string> labels;
      for (const auto& [value, label] : tags)
         labels.push_back(label);
      CHECK(labels == vector<string> { "castle", "classic", "space" });
   }

   SUBCASE("manufacturers deduplicate case insensitively keeping one spelling")
   {
      const auto manufacturers = CollectNavFilterValues(entries, NavFilter::Manufacturer);
      REQUIRE(manufacturers.size() == 2);
      CHECK(manufacturers[0].second == "Bally");
      CHECK(lowerCase(manufacturers[1].second) == "williams");
   }

   SUBCASE("years are grouped by decade")
   {
      const auto years = CollectNavFilterValues(entries, NavFilter::Year);
      REQUIRE(years.size() == 1);
      CHECK(years[0].first == "1990");
      CHECK(years[0].second == "1990s");
      vector<TableCatalog::Entry> mixed = entries;
      TableCatalog::Entry eighties = MakeEntry("tables/e.vpx", "eighties");
      eighties.info.year = 1985;
      mixed.push_back(eighties);
      const auto two = CollectNavFilterValues(mixed, NavFilter::Year);
      REQUIRE(two.size() == 2);
      CHECK(two[0].first == "1980");
      CHECK(two[1].first == "1990");
   }

   SUBCASE("empty catalog and irrelevant filters yield no values")
   {
      CHECK(CollectNavFilterValues({}, NavFilter::Tag).empty());
      CHECK(CollectNavFilterValues(entries, NavFilter::None).empty());
      CHECK(CollectNavFilterValues(entries, NavFilter::Favorite).empty());
   }
}

TEST_CASE("FrontendNavView ignoring leading articles")
{
   vector<TableCatalog::Entry> entries;
   entries.push_back(MakeEntry("tables/getaway.vpx", "the getaway"));
   entries.push_back(MakeEntry("tables/fishtales.vpx", "fish tales"));
   entries.push_back(MakeEntry("tables/theatre.vpx", "theatre of magic"));
   entries.push_back(MakeEntry("tables/the.vpx", "the"));
   entries.push_back(MakeEntry("tables/avengers.vpx", "an evening with elvira"));
   entries.push_back(MakeEntry("tables/atm.vpx", "a real american hero"));

   SUBCASE("off keeps the raw title order")
   {
      const vector<int> view = BuildNavView(entries, NavFilter::None, "", NavSort::Title, true);
      CHECK(view == vector<int> { 5, 4, 1, 3, 0, 2 });
      CHECK(NavGroupKey(entries[0], NavSort::Title) == "t");
   }

   SUBCASE("on files the table under its next word")
   {
      const vector<int> view = BuildNavView(entries, NavFilter::None, "", NavSort::Title, true, true);
      CHECK(view == vector<int> { 4, 1, 0, 5, 3, 2 });
      CHECK(NavGroupKey(entries[0], NavSort::Title, true) == "g");
      CHECK(NavGroupKey(entries[2], NavSort::Title, true) == "t");
      CHECK(NavGroupKey(entries[3], NavSort::Title, true) == "t");
      CHECK(NavGroupKey(entries[4], NavSort::Title, true) == "e");
      CHECK(NavGroupKey(entries[5], NavSort::Title, true) == "r");
   }
}

TEST_CASE("FrontendNavView group keys")
{
   const vector<TableCatalog::Entry> entries = MakeCatalog();

   SUBCASE("title group is the first letter")
   {
      CHECK(NavGroupKey(entries[0], NavSort::Title) == "a");
      CHECK(NavGroupKey(entries[2], NavSort::Title) == "t");
      TableCatalog::Entry empty;
      CHECK(NavGroupKey(empty, NavSort::Title) == " ");
   }

   SUBCASE("other sorts group by their distinct key value")
   {
      CHECK(NavGroupKey(entries[0], NavSort::Year) == "1995");
      CHECK(NavGroupKey(entries[0], NavSort::Manufacturer) == "bally");
      CHECK(NavGroupKey(entries[0], NavSort::PlayCount) == "3");
      // Same day, different times: the last played group is the play date
      CHECK(NavGroupKey(entries[1], NavSort::LastPlayed) == "2024-06-01");
      CHECK(NavGroupKey(entries[4], NavSort::LastPlayed) == "2024-06-01");
      CHECK(NavGroupKey(entries[2], NavSort::LastPlayed).empty());
   }
}

TEST_CASE("FrontendNavView combined and degenerate inputs")
{
   const vector<TableCatalog::Entry> entries = MakeCatalog();

   SUBCASE("filter and sort compose")
   {
      const vector<int> view = BuildNavView(entries, NavFilter::Manufacturer, "Williams", NavSort::Year, false);
      REQUIRE(view.size() == 3);
      CHECK(entries[view[0]].info.year == 1997);
      CHECK(entries[view[2]].info.year == 1993);
   }

   SUBCASE("empty catalog yields an empty view") { CHECK(BuildNavView({}, NavFilter::None, "", NavSort::Title, true).empty()); }
}
