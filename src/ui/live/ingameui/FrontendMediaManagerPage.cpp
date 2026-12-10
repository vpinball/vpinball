// license:GPLv3+

#include "core/stdafx.h"
#include "FrontendMediaManagerPage.h"

#include "core/player.h"
#include "core/TableCatalog.h"
#include "ui/live/frontend/FrontendUI.h"
#include "ui/live/LiveUI.h"


namespace VPX::InGameUI
{

static string PageTitle()
{
   // The page is built on each navigation: pick up the entry the wheel is on
   g_pplayer->m_liveUI->m_frontendUI.EnsureSelectedDetails();
   const TableCatalog::Entry *const selected = g_pplayer->m_liveUI->m_frontendUI.GetSelected();
   return selected != nullptr ? selected->title : "Media Manager"s;
}

FrontendMediaManagerPage::FrontendMediaManagerPage()
   : InGameUIPage(PageTitle(), "Media files discovered alongside the table, with deletion."s, SaveMode::None)
{
}

void FrontendMediaManagerPage::BuildPage()
{
   VPX::Frontend::FrontendUI &frontend = m_player->m_liveUI->m_frontendUI;
   frontend.EnsureSelectedDetails();
   const TableCatalog::Entry *const selected = frontend.GetSelected();
   if (selected == nullptr)
      return;
   if (!TableCatalog::TableExists(*selected))
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "This catalog entry is stale: the table file no longer exists."s));
      return;
   }

   const std::filesystem::path tablePath = selected->tablePath;

   AddItem(std::make_unique<InGameUIItem>("Capture media"s, "Captures the enabled display medias with the frontend capture settings."s,
      [this, &frontend, entry = *selected]() mutable
      {
         string error;
         if (!frontend.CaptureMedia(entry, error))
            m_player->m_liveUI->PushNotification(error, 5000);
      }));

   vector<string> types = { TableCatalog::MediaType::Playfield, TableCatalog::MediaType::Backglass, TableCatalog::MediaType::ScoreView, TableCatalog::MediaType::Topper,
      TableCatalog::MediaType::Wheel, TableCatalog::MediaType::Audio, TableCatalog::MediaType::Logo };
   // Media types are open-ended: also list every custom type discovered for this table
   for (const TableCatalog::Media &media : selected->medias)
      if (std::ranges::none_of(types, [&](const string &type) { return StrCompareNoCase(type, media.type); }))
         types.push_back(media.type);

   for (const string &typeName : types)
   {
      if (selected->HasMedia(typeName))
      {
         // Loose tables of a folder share its media folder: tell when the file is used by other tables too
         const std::filesystem::path &media = selected->GetMedia(typeName);
         const auto users = std::ranges::count_if(frontend.GetCatalog().GetEntries(), [&](const TableCatalog::Entry &e) { return e.HasMedia(typeName) && e.GetMedia(typeName) == media; });
         string tooltip = PathToUTF8(media.filename());
         if (users > 1)
            tooltip += std::format(" (shared by {} tables)", users);
         const bool armed = StrCompareNoCase(m_armedType, typeName);
         if (armed)
            tooltip = "Press again to delete " + tooltip;
         // Re-resolve the selection inside the action: deleting a file rescans the catalog,
         // which rebuilds the entries (and this page through the rebuild request)
         AddItem(std::make_unique<InGameUIItem>(armed ? std::format("Confirm Delete {}", typeName) : std::format("Delete {}", typeName), tooltip,
            [this, &frontend, typeName, tablePath]()
            {
               if (!StrCompareNoCase(m_armedType, typeName))
               {
                  m_armedType = typeName;
                  RequestRebuild();
                  return;
               }
               m_armedType.clear();
               const TableCatalog::Entry *const sel = frontend.FindEntry(tablePath);
               if (sel == nullptr || !sel->HasMedia(typeName))
               {
                  RequestRebuild();
                  return;
               }
               const std::filesystem::path file = sel->GetMedia(typeName);
               std::error_code ec;
               if (std::filesystem::remove(file, ec))
                  m_player->m_liveUI->PushNotification(std::format("Deleted {}", PathToUTF8(file.filename())), 2500);
               else
                  m_player->m_liveUI->PushNotification(std::format("Failed to delete {}", PathToUTF8(file.filename())), 4000);
               frontend.Rescan();
               RequestRebuild();
            }));
      }
      else
         AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, std::format("{}  (none)", typeName)));
   }
}

}
