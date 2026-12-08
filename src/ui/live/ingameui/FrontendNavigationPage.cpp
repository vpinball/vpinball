// license:GPLv3+

#include "core/stdafx.h"
#include "FrontendNavigationPage.h"

#include "core/extern.h"
#include "core/SettingsService.h"
#include "core/player.h"
#include "ui/live/LiveUI.h"
#include "ui/live/frontend/FrontendUI.h"

namespace VPX::InGameUI
{

using VPX::Frontend::NavFilter;

FrontendNavigationPage::FrontendNavigationPage()
   : InGameUIPage("Table Navigation"s, "Filter and sort the tables displayed in the frontend."s, SaveMode::Global)
{
}

void FrontendNavigationPage::BuildPage()
{
   VPX::Frontend::FrontendUI &frontend = m_player->m_liveUI->m_frontendUI;
   Settings &activeSettings = g_settingsService.GetActiveSettings();

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Filter"s));

   // The enum values map one to one onto the persisted filter types, so the plain property
   // item covers editing, undo and saving. The filter value list depends on the type, so a
   // type change rebuilds the page.
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_NavFilter, //
      []() { return g_settingsService.GetActiveSettings().GetFrontend_NavFilter(); }, //
      [this](int, int v)
      {
         Settings &settings = g_settingsService.GetActiveSettings();
         settings.SetFrontend_NavFilter(v, false);
         // The value is only meaningful for the type it was picked with: on a type change,
         // restart from a valid value of the new type instead of carrying over a stale value
         // of the previous one. The active table's own value is preferred, so it stays part
         // of the filtered view and no forced navigation occurs; fall back to the first
         // value of the catalog when it does not carry the metadata.
         const auto newType = static_cast<VPX::Frontend::NavFilter>(v);
         string newValue;
         if (newType == VPX::Frontend::NavFilter::Tag || newType == VPX::Frontend::NavFilter::Manufacturer || newType == VPX::Frontend::NavFilter::Year)
         {
            VPX::Frontend::FrontendUI &frontend = m_player->m_liveUI->m_frontendUI;
            frontend.EnsureSelectedDetails();
            if (const TableCatalog::Entry *const selected = frontend.GetSelected())
            {
               if (newType == VPX::Frontend::NavFilter::Manufacturer)
                  newValue = selected->info.manufacturer;
               else if (newType == VPX::Frontend::NavFilter::Year)
               {
                  if (selected->info.year >= 1000)
                     newValue = std::to_string((selected->info.year / 10) * 10);
               }
               else if (!selected->user.tags.empty())
                  newValue = selected->user.tags.front();
            }
            if (newValue.empty())
            {
               const auto values = VPX::Frontend::CollectNavFilterValues(frontend.GetCatalog().GetEntries(), newType);
               if (!values.empty())
                  newValue = values.front().first;
            }
         }
         settings.SetFrontend_NavFilterValue(newValue, false);
         RequestRebuild();
      }));

   const auto filterType = static_cast<NavFilter>(Settings::GetFrontend_NavFilter_Property()->GetValid(activeSettings.GetFrontend_NavFilter()));
   if (filterType == NavFilter::Tag || filterType == NavFilter::Manufacturer || filterType == NavFilter::Year)
   {
      vector<string> values;
      vector<string> labels;
      for (const auto &[value, label] : VPX::Frontend::CollectNavFilterValues(frontend.GetCatalog().GetEntries(), filterType))
      {
         values.push_back(value);
         labels.push_back(label);
      }
      // A stored value outside the list (hand edited INI, or set for another filter type) stays
      // visible and selectable instead of being misrepresented
      const string stored = activeSettings.GetFrontend_NavFilterValue();
      if (!stored.empty() && std::ranges::find(values, stored) == values.end())
      {
         values.push_back(stored);
         labels.push_back("Custom: " + stored);
      }
      const auto indexOf = [values](const string &v)
      {
         const auto it = std::ranges::find(values, v);
         return it == values.end() ? 0 : static_cast<int>(std::distance(values.begin(), it));
      };
      const string typeLabel = filterType == NavFilter::Tag ? "Tag"s : filterType == NavFilter::Manufacturer ? "Manufacturer"s : "Decade"s;
      if (values.empty())
         AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "No " + lowerCase(typeLabel) + " was found in the catalog tables scanned so far."));
      else
         AddItem(std::make_unique<InGameUIItem>(
            VPX::Properties::EnumPropertyDef(""s, ""s, typeLabel,
               filterType == NavFilter::Tag               ? "Only tables carrying this tag are displayed."s
                  : filterType == NavFilter::Manufacturer ? "Only tables of this manufacturer are displayed."s
                                                          : "Only tables of this decade are displayed."s,
               false, 0, 0, labels),
            [indexOf]() { return indexOf(g_settingsService.GetActiveSettings().GetFrontend_NavFilterValue()); }, //
            [indexOf](const Settings &settings) { return indexOf(settings.GetFrontend_NavFilterValue()); }, //
            [values](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_NavFilterValue(values[v], false); }, //
            [](Settings &settings) { settings.Reset(Settings::m_propFrontend_NavFilterValue); }, //
            [values](int v, Settings &settings, bool isTableOverride) { settings.Set(Settings::m_propFrontend_NavFilterValue, values[v], isTableOverride); }));
   }

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Sort"s));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_NavSort, //
      []() { return g_settingsService.GetActiveSettings().GetFrontend_NavSort(); }, //
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_NavSort(v, false); }));

   // Ascending/descending as an enum presentation of the persisted boolean
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::EnumPropertyDef(""s, ""s, "Sort order"s, "Direction of the sort applied to the frontend tables."s, false, 0, 0, vector<string> { "Ascending"s, "Descending"s }),
      []() { return g_settingsService.GetActiveSettings().GetFrontend_NavSortAscending() ? 0 : 1; }, //
      [](const Settings &settings) { return settings.GetFrontend_NavSortAscending() ? 0 : 1; }, //
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_NavSortAscending(v == 0, false); }, //
      [](Settings &settings) { settings.Reset(Settings::m_propFrontend_NavSortAscending); }, //
      [](int v, Settings &settings, bool isTableOverride) { settings.Set(Settings::m_propFrontend_NavSortAscending, v == 0, isTableOverride); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_NavSortIgnoreArticles, //
      []() { return g_settingsService.GetActiveSettings().GetFrontend_NavSortIgnoreArticles(); }, //
      [](bool v) { g_settingsService.GetActiveSettings().SetFrontend_NavSortIgnoreArticles(v, false); }));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("{} tables displayed out of {}", frontend.CountVisibleEntries(), frontend.CountCatalogEntries())));
}

}
