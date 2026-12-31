// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/VPApp.h"
#include "parts/pintable.h"

#include "doctest.h"

TEST_CASE("FileLocator")
{
   const FileLocator& locator = g_app->m_fileLocator;

   SUBCASE("application paths")
   {
      CHECK(DirExists(locator.GetAppPath(FileLocator::AppSubFolder::Root)));
      CHECK(locator.GetAppPath(FileLocator::AppSubFolder::Root, "test-assets") == GetAssetPath());
      CHECK(locator.GetAppPath(FileLocator::AppSubFolder::Root, "some-file.txt") == locator.GetAppPath(FileLocator::AppSubFolder::Root) / "some-file.txt");
      CHECK(locator.GetAppPath(FileLocator::AppSubFolder::Scripts) == locator.GetAppPath(FileLocator::AppSubFolder::Root) / "scripts");
      CHECK_FALSE(locator.GetAppPath(FileLocator::AppSubFolder::Preferences).empty());
   }

   SUBCASE("plugin folders, installation first")
   {
      const std::vector<std::filesystem::path> folders = locator.GetPluginFolders();
      REQUIRE_FALSE(folders.empty());
      CHECK(folders.front() == locator.GetAppPath(FileLocator::AppSubFolder::Plugins));
      const std::filesystem::path user = locator.GetAppPath(FileLocator::AppSubFolder::Preferences) / "plugins";
      CHECK(folders.size() == (DirExists(user) ? 2u : 1u));
      if (folders.size() == 2)
         CHECK(folders.back() == user);
   }

   SUBCASE("setting paths are relative to the application folder")
   {
      const std::filesystem::path root = locator.GetAppPath(FileLocator::AppSubFolder::Root);
      CHECK(locator.ResolveSettingPath(std::filesystem::path()).empty());
      CHECK(locator.ResolveSettingPath("tables") == (root / "tables").lexically_normal());
      CHECK(locator.ResolveSettingPath(std::filesystem::path("..") / "tables") == (root / ".." / "tables").lexically_normal());
      CHECK(locator.ResolveSettingPath(root / "tables") == root / "tables"); // Absolute: unchanged
      CHECK(locator.ResolveSettingPath("tables").is_absolute());

      const std::vector<std::filesystem::path> list = locator.GetSettingPaths("tables;;" + PathToUTF8(root / "other") + ';');
      REQUIRE(list.size() == 2);
      CHECK(list[0] == (root / "tables").lexically_normal());
      CHECK(list[1] == root / "other");
      // The stored text is kept while it designates the path in use
      CHECK(locator.GetSettingPathText("tables", root / "tables") == "tables");
      CHECK(locator.GetSettingPathText("tables", root / "other") == PathToUTF8(root / "other"));
   }

   SUBCASE("script search")
   {
      CHECK(locator.SearchScript(nullptr, "no-such-script-file-xyz.vbs").empty());
      // 'test-assets' is deployed along the test binary, so it is found through the application path search
      CHECK_FALSE(locator.SearchScript(nullptr, std::filesystem::path("test-assets") / "test000-default-table.vpx").empty());
   }

   SUBCASE("table paths without a table file")
   {
      PinTable* const table = CreateTestTable(); // empty filename, so no folder along table
      const std::filesystem::path cachePath = locator.GetTablePath(table, FileLocator::TableSubFolder::Cache, false);
      const std::filesystem::path autoSavePath = locator.GetTablePath(table, FileLocator::TableSubFolder::AutoSave, false);
      if (locator.GetFileLayoutMode() == FileLocator::FileLayoutMode::AppPrefData)
      {
         // In app/pref/data mode, table files always live along the table file
         CHECK(cachePath.empty());
         CHECK(autoSavePath.empty());
      }
      else
      {
         // In legacy app-only mode, they are resolved inside application folders
         CHECK(cachePath == locator.GetAppPath(FileLocator::AppSubFolder::Preferences) / "Cache" / table->m_title);
         CHECK(autoSavePath == locator.GetAppPath(FileLocator::AppSubFolder::Root));
      }
      table->Release();
   }
}
