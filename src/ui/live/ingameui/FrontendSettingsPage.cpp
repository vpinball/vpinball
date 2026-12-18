// license:GPLv3+

#include "core/stdafx.h"
#include "FrontendSettingsPage.h"

#include "core/extern.h"
#include "core/FileLocator.h"
#include "core/SettingsService.h"
#include "core/VPApp.h"
#include "ui/live/LiveUI.h"

namespace VPX::InGameUI
{

namespace
{
   int FindThemeIndex(const vector<VPX::Frontend::FrontendTheme::Entry>& themes, const string& selected)
   {
      if (selected.empty())
         return 0;
      const auto it = std::ranges::find_if(themes, [&selected](const VPX::Frontend::FrontendTheme::Entry& theme) { return theme.name == selected; });
      return it == themes.end() ? 0 : static_cast<int>(std::distance(themes.begin(), it));
   }

   int FindSecondsIndex(const vector<int>& values, int seconds)
   {
      const auto it = std::ranges::find(values, seconds);
      return it == values.end() ? 0 : static_cast<int>(std::distance(values.begin(), it));
   }

   string FormatCaptureDuration(int seconds)
   {
      if (seconds < 60)
         return "less than 1 minute"s;
      const int minutes = (seconds + 30) / 60;
      if (minutes < 60)
         return std::format("{} minute{}", minutes, minutes == 1 ? "" : "s");
      return std::format("{} h {:02d} min", minutes / 60, minutes % 60);
   }

   std::unique_ptr<InGameUIItem> MakeJukeboxSecondsItem(
      const VPX::Properties::PropertyRegistry::PropId propId, const string& label, const string& tooltip, const vector<std::pair<int, string>>& presets, int defaultSeconds)
   {
      vector<int> values;
      vector<string> labels;
      values.reserve(presets.size() + 1);
      labels.reserve(presets.size() + 1);
      for (const auto& [seconds, presetLabel] : presets)
      {
         values.push_back(seconds);
         labels.push_back(presetLabel);
      }
      const auto* property = Settings::GetRegistry().GetIntProperty(propId);
      const int currentSeconds = property->GetValid(g_settingsService.GetActiveSettings().GetInt(propId));
      if (std::ranges::find(values, currentSeconds) == values.end())
      {
         values.push_back(currentSeconds);
         labels.push_back(std::format("Custom: {} seconds", currentSeconds));
      }
      const int defaultIndex = FindSecondsIndex(values, defaultSeconds);
      return std::make_unique<InGameUIItem>(
         VPX::Properties::EnumPropertyDef(""s, ""s, label, tooltip, false, 0, defaultIndex, labels),
         [values, propId]() { return FindSecondsIndex(values, Settings::GetRegistry().GetIntProperty(propId)->GetValid(g_settingsService.GetActiveSettings().GetInt(propId))); },
         [values, propId](const Settings& settings) { return FindSecondsIndex(values, Settings::GetRegistry().GetIntProperty(propId)->GetValid(settings.GetInt(propId))); },
         [values, propId](int, int v) { g_settingsService.GetActiveSettings().Set(propId, values[v], false); }, [propId](Settings& settings) { settings.Reset(propId); },
         [values, propId](int v, Settings& settings, bool isTableOverride) { settings.Set(propId, values[v], isTableOverride); });
   }
}

FrontendSettingsPage::FrontendSettingsPage()
   : InGameUIPage("Frontend Settings"s, ""s, SaveMode::Global)
{
}

void FrontendSettingsPage::RefreshThemes()
{
   vector<std::filesystem::path> roots { g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets) / "frontend"s };
   const string& setting = g_settingsService.GetAppSettings().GetFrontend_ThemeFolders();
   size_t start = 0;
   while (start <= setting.size())
   {
      const size_t end = setting.find(';', start);
      const string folder = setting.substr(start, end == string::npos ? string::npos : end - start);
      if (!folder.empty())
         roots.emplace_back(folder);
      if (end == string::npos)
         break;
      start = end + 1;
   }
   m_themes = VPX::Frontend::FrontendTheme::Discover(roots);
}

void FrontendSettingsPage::BuildPage()
{
   m_builtThemeFolders = g_settingsService.GetActiveSettings().GetFrontend_ThemeFolders();
   RefreshThemes();

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Table folders"s));
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::StringPropertyDef("Frontend"s, "TableFolders"s, "Table Folders"s, "Semicolon separated list of root folders which are recursively scanned for tables"s, false, ""s,
         VPX::Properties::StringPropertyDef::PathType::Folder),
      [this]() { return g_settingsService.GetActiveSettings().GetFrontend_TableFolders(); },
      [](const Settings& settings) { return settings.GetString(Settings::m_propFrontend_TableFolders); }, [this](const string&, const string& v)
      { g_settingsService.GetActiveSettings().SetFrontend_TableFolders(v, false); }, [](Settings& settings) { settings.Reset(Settings::m_propFrontend_TableFolders); },
      [](const string& v, Settings& settings, bool isTableOverride) { settings.Set(Settings::m_propFrontend_TableFolders, v, isTableOverride); }));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Theme"s));
   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "Themes bundled with the application (in its 'assets/frontend' folder) are always available."s));
   if (m_themes.empty())
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "No usable theme was found in the configured theme folders."s));
   }
   else
   {
      vector<string> themeNames;
      themeNames.reserve(m_themes.size());
      for (const auto& theme : m_themes)
         themeNames.push_back(theme.name);
      AddItem(std::make_unique<InGameUIItem>(
         VPX::Properties::EnumPropertyDef(""s, ""s, "Theme"s, "Theme used to lay out and decorate the frontend."s, false, 0, 0, themeNames), //
         [this]() { return FindThemeIndex(m_themes, g_settingsService.GetActiveSettings().GetFrontend_Theme()); }, //
         [this](const Settings& settings) { return FindThemeIndex(m_themes, settings.GetFrontend_Theme()); }, //
         [this](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_Theme(m_themes[v].name, false); }, //
         [](Settings& settings) { settings.ResetFrontend_Theme(); }, //
         [this](int v, Settings& settings, bool isTableOverride) { settings.SetFrontend_Theme(m_themes[v].name, isTableOverride); }));
   }
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::StringPropertyDef("Frontend"s, "ThemeFolders"s, "Theme Folders"s, "Semicolon separated list of root folders which are scanned for frontend themes"s, false, ""s,
         VPX::Properties::StringPropertyDef::PathType::Folder),
      [this]() { return g_settingsService.GetActiveSettings().GetFrontend_ThemeFolders(); },
      [](const Settings& settings) { return settings.GetString(Settings::m_propFrontend_ThemeFolders); }, [this](const string&, const string& v)
      { g_settingsService.GetActiveSettings().SetFrontend_ThemeFolders(v, false); }, [](Settings& settings) { settings.Reset(Settings::m_propFrontend_ThemeFolders); },
      [](const string& v, Settings& settings, bool isTableOverride) { settings.Set(Settings::m_propFrontend_ThemeFolders, v, isTableOverride); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_ShowHintBar, //
      [this]() { return g_settingsService.GetActiveSettings().GetFrontend_ShowHintBar(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetFrontend_ShowHintBar(v, false); }));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Jukebox mode"s));
   AddItem(MakeJukeboxSecondsItem(Settings::m_propFrontend_JukeboxIdleDelay, "Idle delay"s, "Delay without meaningful input before the frontend enters jukebox mode."s,
      vector<std::pair<int, string>> { { 0, "Never"s }, { 600, "10 minutes"s }, { 300, "5 minutes"s }, { 180, "3 minutes"s }, { 120, "2 minutes"s }, { 60, "1 minute"s },
         { 45, "45 seconds"s }, { 30, "30 seconds"s }, { 15, "15 seconds"s } },
      120));
   AddItem(MakeJukeboxSecondsItem(Settings::m_propFrontend_JukeboxTablePeriod, "Table period"s, "Time each table is shown before jukebox mode advances to the next random table."s,
      vector<std::pair<int, string>> { { 600, "10 minutes"s }, { 300, "5 minutes"s }, { 180, "3 minutes"s }, { 120, "2 minutes"s }, { 60, "1 minute"s }, { 45, "45 seconds"s },
         { 30, "30 seconds"s }, { 15, "15 seconds"s }, { 10, "10 seconds"s }, { 5, "5 seconds"s } },
      10));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_JukeboxHideOverlays, //
      [this]() { return g_settingsService.GetActiveSettings().GetFrontend_JukeboxHideOverlays(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetFrontend_JukeboxHideOverlays(v, false); }));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Table audio"s));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_TableAudio, //
      [this]() { return g_settingsService.GetActiveSettings().GetFrontend_TableAudio(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetFrontend_TableAudio(v, false); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_TableAudioVolume, "%3d %%"s, //
      [this]() { return g_settingsService.GetActiveSettings().GetFrontend_TableAudioVolume(); }, //
      [this](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_TableAudioVolume(v, false); }));
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_LaunchAudio, //
      [this]() { return g_settingsService.GetActiveSettings().GetFrontend_LaunchAudio(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetFrontend_LaunchAudio(v, false); }));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Media capture"s));
   AddItem(std::make_unique<InGameUIItem>(
      Settings::m_propFrontend_CaptureMode, []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureMode(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureMode(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(
      Settings::m_propFrontend_CaptureStartupWait, "%d s"s, []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureStartupWait(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureStartupWait(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(
      Settings::m_propFrontend_CaptureVideoLength, "%d s"s, []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureVideoLength(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureVideoLength(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(
      Settings::m_propFrontend_CaptureVideoFPS, "%d"s, []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureVideoFPS(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureVideoFPS(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(
      Settings::m_propFrontend_CaptureVideoCRF, "%d"s, []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureVideoCRF(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureVideoCRF(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(
      Settings::m_propFrontend_CaptureVideoPreset, []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureVideoPreset(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureVideoPreset(v, false); }));
   AddItem(std::make_unique<InGameUIItem>(
      Settings::m_propFrontend_CapturePlayfieldViewMode, []() { return g_settingsService.GetActiveSettings().GetFrontend_CapturePlayfieldViewMode(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CapturePlayfieldViewMode(v, false); }));

   const auto addCaptureDisplay = [this](auto enabledProp, auto widthProp, auto heightProp, auto enabledGet, auto enabledSet, auto widthGet, auto widthSet, auto heightGet, auto heightSet)
   {
      AddItem(std::make_unique<InGameUIItem>(enabledProp, enabledGet, enabledSet));
      AddItem(std::make_unique<InGameUIItem>(widthProp, "%d px"s, widthGet, widthSet));
      AddItem(std::make_unique<InGameUIItem>(heightProp, "%d px"s, heightGet, heightSet));
   };
   addCaptureDisplay(
      Settings::m_propFrontend_CapturePlayfieldEnabled, Settings::m_propFrontend_CapturePlayfieldWidth, Settings::m_propFrontend_CapturePlayfieldHeight,
      []() { return g_settingsService.GetActiveSettings().GetFrontend_CapturePlayfieldEnabled(); }, [](bool v)
      { g_settingsService.GetActiveSettings().SetFrontend_CapturePlayfieldEnabled(v, false); }, []() { return g_settingsService.GetActiveSettings().GetFrontend_CapturePlayfieldWidth(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CapturePlayfieldWidth(v, false); },
      []() { return g_settingsService.GetActiveSettings().GetFrontend_CapturePlayfieldHeight(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CapturePlayfieldHeight(v, false); });
   addCaptureDisplay(
      Settings::m_propFrontend_CaptureBackglassEnabled, Settings::m_propFrontend_CaptureBackglassWidth, Settings::m_propFrontend_CaptureBackglassHeight,
      []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureBackglassEnabled(); }, [](bool v)
      { g_settingsService.GetActiveSettings().SetFrontend_CaptureBackglassEnabled(v, false); }, []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureBackglassWidth(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureBackglassWidth(v, false); },
      []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureBackglassHeight(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureBackglassHeight(v, false); });
   addCaptureDisplay(
      Settings::m_propFrontend_CaptureScoreViewEnabled, Settings::m_propFrontend_CaptureScoreViewWidth, Settings::m_propFrontend_CaptureScoreViewHeight,
      []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureScoreViewEnabled(); }, [](bool v)
      { g_settingsService.GetActiveSettings().SetFrontend_CaptureScoreViewEnabled(v, false); }, []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureScoreViewWidth(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureScoreViewWidth(v, false); },
      []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureScoreViewHeight(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureScoreViewHeight(v, false); });
   addCaptureDisplay(
      Settings::m_propFrontend_CaptureTopperEnabled, Settings::m_propFrontend_CaptureTopperWidth, Settings::m_propFrontend_CaptureTopperHeight, []()
      { return g_settingsService.GetActiveSettings().GetFrontend_CaptureTopperEnabled(); }, [](bool v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureTopperEnabled(v, false); },
      []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureTopperWidth(); }, [](int, int v)
      { g_settingsService.GetActiveSettings().SetFrontend_CaptureTopperWidth(v, false); }, []() { return g_settingsService.GetActiveSettings().GetFrontend_CaptureTopperHeight(); },
      [](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_CaptureTopperHeight(v, false); });

   auto& frontend = m_player->m_liveUI->m_frontendUI;
   if (frontend.IsCatalogScanning())
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "The table catalog is still being scanned. The missing media count will appear when the scan completes."s));
   }
   else
   {
      const VPX::Frontend::FrontendUI::MissingMediaCapturePlan plan = frontend.BuildMissingMediaCapturePlan();
      const string duration = FormatCaptureDuration(plan.estimatedSeconds);
      const string label = plan.tableCount == 0 ? "Capture all missing medias (none missing)"s : std::format("Capture all missing medias ({} captures, about {})", plan.tableCount, duration);
      const string tooltip = plan.tableCount == 0
         ? "All enabled capture medias are present for the tables of the catalog."s
         : std::format("{} capture sessions for {} missing medias. The estimate uses the configured startup wait and capture length; table loading and encoding time are additional.",
              plan.tableCount, plan.mediaCount);
      AddItem(std::make_unique<InGameUIItem>(label, tooltip,
         [this, &frontend]()
         {
            string error;
            if (!frontend.CaptureAllMissingMedia(error))
               m_player->m_liveUI->PushNotification(error, 5000);
         }));
   }

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Cache management"s));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_CacheDiscardStale, //
      [this]() { return g_settingsService.GetActiveSettings().GetFrontend_CacheDiscardStale(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetFrontend_CacheDiscardStale(v, false); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propFrontend_TextureCacheLimit, //
      [this]() { return g_settingsService.GetActiveSettings().GetFrontend_TextureCacheLimit(); }, //
      [this](int, int v) { g_settingsService.GetActiveSettings().SetFrontend_TextureCacheLimit(v, false); }));
}

void FrontendSettingsPage::Update(float elapsedS)
{
   InGameUIPage::Update(elapsedS);
   if (!ImGui::IsAnyItemActive() && g_settingsService.GetActiveSettings().GetFrontend_ThemeFolders() != m_builtThemeFolders)
      RequestRebuild();
   const bool catalogScanning = m_player->m_liveUI->m_frontendUI.IsCatalogScanning();
   if (m_wasCatalogScanning && !catalogScanning)
      RequestRebuild();
   m_wasCatalogScanning = catalogScanning;
}

void FrontendSettingsPage::SaveGlobally()
{
   InGameUIPage::SaveGlobally();
   m_player->m_liveUI->m_frontendUI.Rescan();
}

}
