// license:GPLv3+

#include "core/stdafx.h"
#include "FrontendUI.h"

#include "audio/SoundPlayer.h"
#include "core/player.h"
#include "core/Settings.h"
#include "core/SettingsService.h"
#include "core/extern.h"
#include "core/FileLocator.h"
#include "core/VPApp.h"
#include "imgui/imgui_internal.h"
#include "imgui_markdown/imgui_markdown.h"
#include "parts/pintable.h"
#include "renderer/Sampler.h"
#include "renderer/Texture.h"
#include "renderer/VRDevice.h"
#include "ui/live/IconsLucide.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/ingameui/InGameUIWidgets.h"
#include "ui/live/ingameui/LoadingPage.h"
#include "ui/live/LiveUI.h"
#include "ui/VPXFileFeedback.h"

#include <fstream>
#include <optional>


namespace VPX::Frontend
{

static uint32_t FrontendTimeMs() { return static_cast<uint32_t>(SDL_GetTicks()); }

static const string &GetCaptureMediaType(const CaptureSpec::DisplayId display)
{
   switch (display)
   {
   case CaptureSpec::DisplayId::Backglass: return TableCatalog::MediaType::Backglass;
   case CaptureSpec::DisplayId::ScoreView: return TableCatalog::MediaType::ScoreView;
   case CaptureSpec::DisplayId::Topper: return TableCatalog::MediaType::Topper;
   case CaptureSpec::DisplayId::Playfield:
   default: return TableCatalog::MediaType::Playfield;
   }
}

static std::filesystem::path GetCaptureTargetFile(const TableCatalog::Entry &entry, const CaptureSpec::DisplayId display, const CaptureSpec::Mode mode)
{
   std::error_code ec;
   const string baseName = PathToUTF8(std::filesystem::is_directory(entry.tablePath, ec) ? entry.tablePath.filename() : entry.tablePath.stem());
   const string &type = GetCaptureMediaType(display);
   const string extension = mode == CaptureSpec::Mode::Still ? ".webp"s : ".f4v"s;
   return entry.mediaFolder / std::format("({}) {}{}", type, baseName, extension);
}

static int CountMissingCaptureMedias(const TableCatalog::Entry &entry, const Settings &settings)
{
   int missing = 0;
   const auto countDisplay = [&](CaptureSpec::DisplayId id, bool enabled)
   {
      if (enabled && !entry.HasMedia(GetCaptureMediaType(id)))
         missing++;
   };
   countDisplay(CaptureSpec::DisplayId::Playfield, settings.GetFrontend_CapturePlayfieldEnabled());
   countDisplay(CaptureSpec::DisplayId::Backglass, settings.GetFrontend_CaptureBackglassEnabled());
   countDisplay(CaptureSpec::DisplayId::ScoreView, settings.GetFrontend_CaptureScoreViewEnabled());
   countDisplay(CaptureSpec::DisplayId::Topper, settings.GetFrontend_CaptureTopperEnabled());
   return missing;
}

FrontendUI::FrontendUI(LiveUI &liveUI)
   : m_liveUI(liveUI)
{
}

FrontendUI::~FrontendUI()
{
   // An in-flight asynchronous table load must not keep a stale owner: once flagged abandoned the
   // worker releases the loaded table itself, and a completed result is released right away
   if (m_tableLoad)
      if (PinTable *const table = (m_tableLoad->abandoned.store(true), m_tableLoad->table.exchange(nullptr)))
         table->Release();
   if (m_catalogScan)
      m_catalogScan->abandoned.store(true, std::memory_order_release);
   if (m_auxSubscribed)
   {
      m_msgApi->UnsubscribeMsg(m_auxRendererMsgId, OnGetAuxRenderer, this);
      m_msgApi->BroadcastMsg(m_endpointId, m_auxRendererChgMsgId, nullptr); // Let the next session recollect renderers without us
      m_msgApi->ReleaseMsgID(m_auxRendererMsgId);
      m_msgApi->ReleaseMsgID(m_auxRendererChgMsgId);
   }
}

void FrontendUI::SetupAuxRenderer()
{
   if (m_auxSubscribed)
      return;
   m_msgApi = &m_player->m_pluginManager.GetMsgAPI();
   m_endpointId = m_player->m_pluginAPI.GetVPXEndPointId();
   m_auxRendererMsgId = m_msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER);
   m_auxRendererChgMsgId = m_msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_AUX_RENDERER_CHG);
   m_msgApi->SubscribeMsg(m_endpointId, m_auxRendererMsgId, OnGetAuxRenderer, this);
   // The initial renderer collection may have run before we subscribed: ask for a recollect
   m_msgApi->BroadcastMsg(m_endpointId, m_auxRendererChgMsgId, nullptr);
   m_auxSubscribed = true;
}

void FrontendUI::OnGetAuxRenderer(const unsigned int msgId, void *userData, void *msgData)
{
   auto *me = static_cast<FrontendUI *>(userData);
   if (me->m_player == nullptr || me->m_player->m_playMode != Player::PlayMode::Frontend)
      return;
   auto *msg = static_cast<GetAncillaryRendererMsg *>(msgData);
   if (msg->window != VPXWindowId::VPXWINDOW_Backglass && msg->window != VPXWindowId::VPXWINDOW_ScoreView && msg->window != VPXWindowId::VPXWINDOW_Topper)
      return;
   AncillaryRendererDef entry { "VPX.Frontend", "Frontend", "Frontend theme output", userData, &FrontendUI::RenderAncillary };
   if (msg->count < msg->maxEntryCount)
      msg->entries[msg->count] = entry;
   msg->count++;
}

int MSGPIAPI FrontendUI::RenderAncillary(VPXRenderContext2D *ctx, void *context)
{
   auto *me = static_cast<FrontendUI *>(context);
   if (me->m_player == nullptr || me->m_player->m_playMode != Player::PlayMode::Frontend)
      return 0;
   if (!me->m_liveUI.RenderAncillaryFrontend(ctx->window, ctx->srcWidth, ctx->srcHeight, Renderer::GetAncillaryOutputTransform(ctx), Renderer::IsAncillaryOutputLinear(ctx)))
      return 0;
   Renderer::SetAncillaryContentBounds(ctx, vec4(0.f, 0.f, 1.f, 1.f));
   return 1;
}

static std::filesystem::path ResolveMediaPath(const VPX::Frontend::FrontendTheme::MediaElement &media, const TableCatalog::Entry *selected, const std::filesystem::path &themeFolder);

bool FrontendUI::BuildAncillaryUI(const VPXWindowId window, const float width, const float height)
{
   ThemeDisplay display;
   switch (window)
   {
   case VPXWindowId::VPXWINDOW_Backglass: display = ThemeDisplay::Backglass; break;
   case VPXWindowId::VPXWINDOW_ScoreView: display = ThemeDisplay::ScoreView; break;
   case VPXWindowId::VPXWINDOW_Topper: display = ThemeDisplay::Topper; break;
   default: return false;
   }
   if (m_media == nullptr)
      m_media = std::make_unique<FrontendMedia>(m_player->m_renderer->m_renderDevice);
   UpdateTheme();
   ThemeOutput &output = GetThemeOutput(display, width / std::max(1.f, height));
   // Only claim the output when something shows on it (a non media element, or visual media of the selected table):
   // otherwise the window would be shown black, and later renderers (e.g. plugins) never tried
   const TableCatalog::Entry *const selected = GetSelected();
   const bool hasContent = std::ranges::any_of(output.layout.elements,
      [this, selected](const FrontendTheme::Element &element)
      {
         if (element.type != FrontendTheme::Element::Type::Media)
            return true;
         const std::filesystem::path path = ResolveMediaPath(element.media, selected, m_themeFolder);
         return !path.empty() && !TableCatalog::IsAudioFile(path);
      });
   if (!hasContent)
      return false;

   ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));
   ImGui::SetNextWindowSize(ImVec2(width, height));
   ImGui::Begin("##FrontendAncillary", nullptr,
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs);
   DrawThemedLayout(selected, output);
   ImGui::End();
   return true;
}

// Media folder of a capture session whose results must be picked up by the next frontend
// session (capture sessions replace the frontend, so this is handed over statically)
static std::filesystem::path s_captureMediaFolderToRefresh;

// Recursive folder watcher used to keep the catalog synchronized while the frontend runs. Windows
// uses the OS change notifications; other platforms fall back to a low-frequency scan trigger.
class CatalogFolderWatcher
{
public:
   ~CatalogFolderWatcher() { Stop(); }

   void Start(const vector<std::filesystem::path> &roots)
   {
      vector<string> key;
      for (const std::filesystem::path &root : roots)
         key.push_back(PathToUTF8(root));
      std::ranges::sort(key);
      if (m_key == key)
         return;
      Stop();
      m_key = std::move(key);
      m_lastEventMs.store(0, std::memory_order_release);
      if (roots.empty())
         return;

#ifdef _WIN32
      m_usePolling = false;
      for (const std::filesystem::path &root : roots)
      {
         std::error_code ec;
         if (!std::filesystem::is_directory(root, ec))
            continue;
         HANDLE handle
            = FindFirstChangeNotificationW(root.c_str(), TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
         if (handle != INVALID_HANDLE_VALUE)
            m_handles.push_back(handle);
      }
      if (m_handles.size() > MAXIMUM_WAIT_OBJECTS - 1)
      {
         PLOGW << "Too many frontend table roots to watch them all; using polling";
         for (HANDLE handle : m_handles)
            FindCloseChangeNotification(handle);
         m_handles.clear();
         m_usePolling = true;
      }
      if (m_handles.empty())
         m_usePolling = true;
#else
      m_usePolling = true;
#endif

      m_stop.store(false, std::memory_order_release);
      m_thread = std::thread(
         [this]()
         {
#ifdef _WIN32
            if (!m_usePolling)
            {
               while (!m_stop.load(std::memory_order_acquire))
               {
                  const DWORD result = WaitForMultipleObjects(static_cast<DWORD>(m_handles.size()), m_handles.data(), FALSE, 500);
                  if (result >= WAIT_OBJECT_0 && result < WAIT_OBJECT_0 + m_handles.size())
                  {
                     m_lastEventMs.store(FrontendTimeMs(), std::memory_order_release);
                     FindNextChangeNotification(m_handles[result - WAIT_OBJECT_0]);
                  }
                  else if (result == WAIT_FAILED)
                  {
                     PLOGW << "Frontend table folder watcher stopped after a Windows wait failure";
                     break;
                  }
               }
               for (HANDLE handle : m_handles)
                  FindCloseChangeNotification(handle);
               return;
            }
#endif
            // Portable fallback: periodically request a scan. Scanning is incremental and reuses
            // validated cached details, but folder enumeration can still be expensive on very large
            // libraries, so this low-frequency safety net must not scan continuously.
            while (!m_stop.load(std::memory_order_acquire))
            {
               for (int i = 0; i < 3000 && !m_stop.load(std::memory_order_acquire); ++i)
                  std::this_thread::sleep_for(std::chrono::milliseconds(100));
               if (!m_stop.load(std::memory_order_acquire))
                  m_lastEventMs.store(FrontendTimeMs(), std::memory_order_release);
            }
         });
   }

   uint32_t LastEventMs() const { return m_lastEventMs.load(std::memory_order_acquire); }

private:
   void Stop()
   {
      m_stop.store(true, std::memory_order_release);
      if (m_thread.joinable())
         m_thread.join();
#ifdef _WIN32
      // Handles are closed by the worker after its wait loop exits.
      m_handles.clear();
#endif
      m_usePolling = false;
   }

   vector<string> m_key;
   std::thread m_thread;
   std::atomic<bool> m_stop { true };
   std::atomic<uint32_t> m_lastEventMs { 0 };
   bool m_usePolling = false;
#ifdef _WIN32
   vector<HANDLE> m_handles;
#endif
};

static std::filesystem::path GetCatalogCachePath() { return g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences) / "table-catalog.cache"s; }

struct CatalogScanAborted
{
};

static vector<std::filesystem::path> GetTableFolderRoots()
{
   vector<std::filesystem::path> roots;
#ifdef __EMSCRIPTEN__
   const string folders = "/tables"s;
#else
   const string &folders = g_settingsService.GetAppSettings().GetFrontend_TableFolders();
#endif
   size_t start = 0;
   while (start <= folders.size())
   {
      const size_t end = folders.find(';', start);
      const string folder = folders.substr(start, end == string::npos ? string::npos : end - start);
      if (!folder.empty())
         roots.emplace_back(folder);
      if (end == string::npos)
         break;
      start = end + 1;
   }
   return roots;
}

void FrontendUI::ClearResumeTablePath() { m_resumeTablePath.reset(); }

void FrontendUI::LoadPersistedCatalog(const bool restoreResumeSelection)
{
   const vector<std::filesystem::path> roots = GetTableFolderRoots();
   if (restoreResumeSelection && !m_resumeTablePath.has_value())
   {
      const string &lastTable = g_settingsService.GetAppSettings().GetFrontend_LastTable();
      if (!lastTable.empty())
         m_resumeTablePath = PathFromUTF8(lastTable);
   }

   TableCatalog cached;
   if (cached.LoadCacheFile(GetCatalogCachePath(), roots))
      AdoptCatalog(std::move(cached), restoreResumeSelection);
   else if (restoreResumeSelection && m_resumeTablePath.has_value())
   {
      m_navViewDirty = true;
      UpdateNavView();
      if (SelectPathInView(*m_resumeTablePath))
         m_wheelPos = static_cast<float>(m_selected);
   }
   m_catalogCacheLoadAttempted = true;
}

void FrontendUI::Rescan()
{
   const vector<std::filesystem::path> roots = GetTableFolderRoots();

   UpdateCatalogWatcher(roots);

   if (!m_catalogCacheLoadAttempted)
      LoadPersistedCatalog(true);

   // Capture outputs are written while no frontend session exists to observe the media folder.
   // Force their folder to be re-enumerated: directory timestamps do not reliably report files
   // replaced inside an existing folder, so the usual cached-detail validation can miss them.
   if (!s_captureMediaFolderToRefresh.empty())
   {
      m_catalog.InvalidateMediaFolder(s_captureMediaFolderToRefresh);
      s_captureMediaFolderToRefresh.clear();
   }

   if (m_catalogScan)
      m_catalogScan->abandoned.store(true, std::memory_order_release);
   m_catalogScanStartedAt = FrontendTimeMs();
   const std::shared_ptr<PendingCatalogScan> scan = std::make_shared<PendingCatalogScan>();
   scan->initial = m_catalog;
   m_catalogScan = scan;
   m_scanned = true;
   const std::filesystem::path cachePath = GetCatalogCachePath();
   const bool discardStaleCache = g_settingsService.GetAppSettings().GetFrontend_CacheDiscardStale();
   constexpr std::array<int, 8> cacheLimits { 0, 1, 2, 5, 10, 25, 50, -1 };
   const int textureCacheLimit = cacheLimits[std::clamp(g_settingsService.GetAppSettings().GetFrontend_TextureCacheLimit(), 0, static_cast<int>(cacheLimits.size()) - 1)];
   std::thread(
      [scan, roots = std::move(roots), cachePath, discardStaleCache, textureCacheLimit]() mutable
      {
         const auto pushUpdate = [scan](CatalogScanUpdate::Type type, vector<TableCatalog::Entry> entries)
         {
            if (entries.empty() && type == CatalogScanUpdate::Type::Upsert)
               return;
            std::lock_guard lock(scan->updateMutex);
            scan->updates.push_back({ type, std::move(entries) });
         };
         try
         {
            TableCatalog scanned;
            vector<std::filesystem::path> cacheFolders;
            vector<TableCatalog::Entry> batch;
            size_t published = 0;
            auto lastPublish = std::chrono::steady_clock::now();
            const auto flushBatch = [&](const bool force)
            {
               const auto now = std::chrono::steady_clock::now();
               if (!batch.empty() && (force || batch.size() >= 50 || now - lastPublish >= std::chrono::milliseconds(200)))
               {
                  pushUpdate(CatalogScanUpdate::Type::Upsert, batch);
                  batch.clear();
                  lastPublish = now;
               }
            };
            scanned.ScanPaths(
               roots,
               [&](const size_t count)
               {
                  if (scan->abandoned.load(std::memory_order_acquire))
                     throw CatalogScanAborted {};
                  if (count > published)
                  {
                     const auto &entries = scanned.GetEntries();
                     batch.insert(batch.end(), entries.begin() + static_cast<ptrdiff_t>(published), entries.begin() + static_cast<ptrdiff_t>(count));
                     published = count;
                  }
                  flushBatch(false);
               },
               &cacheFolders);
            flushBatch(true);

            // The complete path pass is the only point where entries missing from the filesystem
            // are removed. Upserts before it are additive, keeping the cached catalog usable.
            pushUpdate(CatalogScanUpdate::Type::Reconcile, scanned.GetEntries());

            TableCatalog working = scan->initial;
            working.ReconcileEntries(scanned.GetEntries());
            vector<TableCatalog::Entry> detailsBatch;
            lastPublish = std::chrono::steady_clock::now();
            const auto flushDetails = [&](const bool force)
            {
               const auto now = std::chrono::steady_clock::now();
               if (!detailsBatch.empty() && (force || detailsBatch.size() >= 25 || now - lastPublish >= std::chrono::milliseconds(200)))
               {
                  pushUpdate(CatalogScanUpdate::Type::Upsert, detailsBatch);
                  detailsBatch.clear();
                  lastPublish = now;
               }
            };
            for (size_t i = 0; i < working.GetEntries().size(); ++i)
            {
               if (scan->abandoned.load(std::memory_order_acquire))
                  throw CatalogScanAborted {};
               if (!working.GetEntries()[i].detailsLoaded)
               {
                  working.EnsureEntryDetails(i);
                  detailsBatch.push_back(working.GetEntries()[i]);
                  flushDetails(false);
               }
            }
            flushDetails(true);
            working.LoadAllDetails(); // Entries are already loaded: this only restores title ordering
            // Serialized across scans. An abandoned scan (frontend closed, or superseded by a rescan)
            // neither touches the cache folders nor writes the catalog cache
            static std::mutex finalizeMutex;
            std::lock_guard finalizeLock(finalizeMutex);
            if (scan->abandoned.load(std::memory_order_acquire))
               throw CatalogScanAborted {};
            const TableCatalog::TextureCacheCleanupResult cleanup
               = TableCatalog::CleanupTextureCaches(roots, working.GetEntries(), discardStaleCache, textureCacheLimit, &cacheFolders, &scan->abandoned);
            if (scan->abandoned.load(std::memory_order_acquire))
               throw CatalogScanAborted {};
            if (cleanup.staleRemoved != 0 || cleanup.overflowRemoved != 0 || cleanup.failedRemovals != 0)
	    {
               PLOGI << "Frontend texture cache cleanup removed " << cleanup.staleRemoved << " stale and " << cleanup.overflowRemoved << " overflowing table caches ("
                     << cleanup.failedRemovals << " failures)";
	    }
            // Do not rewrite an unchanged cache: besides being wasted IO for large libraries, a
            // broadly configured watch root could otherwise keep triggering scans recursively.
            std::error_code cacheEc;
            const bool cacheExists = std::filesystem::is_regular_file(cachePath, cacheEc);
            if ((working.GetEntries() != scan->initial.GetEntries() || !cacheExists) && !working.SaveCacheFile(cachePath, roots))
	    {
               PLOGW << "Failed to write the frontend table catalog cache";
	    }
         }
         catch (const CatalogScanAborted &)
         {
         }
         catch (const std::exception &e)
         {
            PLOGE << "Frontend table scan failed: " << e.what();
         }
         scan->detailsReady.store(true, std::memory_order_release);
      })
      .detach();
}

void FrontendUI::UpdateCatalogWatcher(const vector<std::filesystem::path> &roots)
{
   if (m_catalogWatcher == nullptr)
      m_catalogWatcher = std::make_unique<CatalogFolderWatcher>();
   m_catalogWatcher->Start(roots);
}

void FrontendUI::PollCatalogWatcher()
{
   if (m_catalogWatcher == nullptr)
      return;
   const uint32_t eventAt = m_catalogWatcher->LastEventMs();
   if (eventAt != 0 && eventAt != m_catalogWatchEventSeen)
   {
      m_catalogWatchEventSeen = eventAt;
      // Events already preceding the scan start are covered by it; events occurring while it
      // runs may affect a folder it has already enumerated and are debounced for another pass.
      const bool coveredByCurrentScan = m_catalogScanStartedAt != 0 && static_cast<int32_t>(m_catalogScanStartedAt - eventAt) >= 0;
      if (!coveredByCurrentScan)
         m_catalogWatchDirtySince = FrontendTimeMs();
   }
   if (m_catalogWatchDirtySince != 0 && FrontendTimeMs() - m_catalogWatchDirtySince > 1500 && m_catalogScan == nullptr)
   {
      m_catalogWatchDirtySince = 0;
      Rescan();
   }
}

void FrontendUI::PollCatalogScan()
{
   if (!m_catalogScan)
      return;
   // Catalog updates reorder and copy the table vector. Never apply them while the wheel is
   // being navigated: keeping input and animation fluid takes precedence over publishing scan
   // details, which are coalesced and applied as soon as the navigation pauses.
   const uint32_t now = FrontendTimeMs();
   if (m_wheelNavDir != 0 || m_wheelDragging || fabsf(m_wheelVel) > 0.f || (m_lastWheelNavigationAt != 0 && now - m_lastWheelNavigationAt < 250))
      return;
   const std::shared_ptr<PendingCatalogScan> scan = m_catalogScan;
   std::deque<CatalogScanUpdate> updates;
   bool complete = false;
   {
      std::lock_guard lock(scan->updateMutex);
      updates.swap(scan->updates);
      // Once detailsReady is set the worker does not publish anymore, but it may have published
      // after the previous frame drained the queue: only retire the scan with an empty queue.
      complete = scan->detailsReady.load(std::memory_order_acquire) && scan->updates.empty();
   }
   // Path batches published before the complete reconciliation are obsolete as soon as that
   // reconciliation is available: it carries the whole path scan and preserves still valid details.
   if (const auto reconcile = std::ranges::find_if(updates, [](const CatalogScanUpdate &update) { return update.type == CatalogScanUpdate::Type::Reconcile; }); reconcile != updates.end())
      updates.erase(updates.begin(), reconcile);

   // Coalesce adjacent additive batches: applying every small worker batch would reorder the
   // catalog repeatedly on the UI thread, while only the merged result affects the final state.
   std::deque<CatalogScanUpdate> coalesced;
   for (CatalogScanUpdate &update : updates)
   {
      if (update.type == CatalogScanUpdate::Type::Upsert && !coalesced.empty() && coalesced.back().type == CatalogScanUpdate::Type::Upsert)
         coalesced.back().entries.insert(coalesced.back().entries.end(), std::make_move_iterator(update.entries.begin()), std::make_move_iterator(update.entries.end()));
      else
         coalesced.push_back(std::move(update));
   }
   for (const CatalogScanUpdate &update : coalesced)
      ApplyCatalogScanUpdate(update);
   if (complete)
   {
      // A filesystem event during the scan is settled by the follow-up scan it schedules.
      if (m_catalogWatchDirtySince == 0)
         ClearResumeTablePath();
      m_catalogScan.reset();
   }
}

void FrontendUI::AdoptCatalog(TableCatalog &&catalog, const bool restoreResumeSelection)
{
   std::filesystem::path wanted;
   if (restoreResumeSelection && m_resumeTablePath.has_value())
      wanted = *m_resumeTablePath;
   else if (HasSelection())
      wanted = ViewEntry(m_selected)->tablePath;
   m_catalog = std::move(catalog);

   m_navViewDirty = true;
   UpdateNavView();
   SelectPathInView(wanted);
   m_wheelPos = static_cast<float>(m_selected);
   // A startup cache is only a snapshot: the scan may temporarily invalidate the metadata making
   // the resume target visible, so keep its path until the scan has finished settling.
}

void FrontendUI::ApplyCatalogScanUpdate(const CatalogScanUpdate &update)
{
   std::filesystem::path wanted;
   const bool restoringResumeSelection = m_resumeTablePath.has_value();
   if (restoringResumeSelection)
      wanted = *m_resumeTablePath;
   else if (HasSelection())
      wanted = ViewEntry(m_selected)->tablePath;
   if (update.type == CatalogScanUpdate::Type::Reconcile)
      m_catalog.ReconcileEntries(update.entries);
   else
      m_catalog.UpsertEntries(update.entries);

   m_navViewDirty = true;
   UpdateNavView();
   const bool found = SelectPathInView(wanted);
   if (restoringResumeSelection || !found)
      m_wheelPos = static_cast<float>(m_selected);
   // The resumed table may appear in any incremental batch. Keep looking until it is found, or
   // until the complete path reconciliation proves that it is not in the catalog anymore. A table
   // merely hidden by the active filter is still in the catalog: it keeps its remembered path.
   const bool missingTargetCanBeDropped = !found && CanDropMissingNavTarget(update.type == CatalogScanUpdate::Type::Reconcile, !wanted.empty() && FindEntry(wanted) != nullptr);
   if (!wanted.empty() && missingTargetCanBeDropped)
      RememberTablePath(ViewEntry(m_selected) != nullptr ? ViewEntry(m_selected)->tablePath : std::filesystem::path());
   if (restoringResumeSelection && missingTargetCanBeDropped)
      ClearResumeTablePath();
}

void FrontendUI::LaunchSession(const Player::PlayMode playMode, const std::filesystem::path &tablePath)
{
   const TableCatalog::Entry *const entry = tablePath.empty() ? GetSelected() : FindEntry(tablePath);
   if (entry == nullptr || m_tableLoad)
      return;
   if (!TableCatalog::TableExists(*entry))
   {
      m_liveUI.PushNotification("The selected table no longer exists; rescanning the table folders"s, 3500);
      Rescan();
      return;
   }

   // Keep the VR state when playing from an XR frontend; edit sessions stay on the desktop as the
   // live editor is not available inside the headset
   const Player::VROverride vr = m_player->IsVR() && playMode == Player::PlayMode::Play ? Player::VROverride::ForceOn : Player::VROverride::Auto;
   BeginTableLoad(*entry, playMode, vr);
}

bool FrontendUI::CaptureMedia(const TableCatalog::Entry &entry, string &error, const bool missingOnly, const std::shared_ptr<CaptureBatchState> &batchState)
{
   if (m_tableLoad)
   {
      error = "A table is already being loaded"s;
      return false;
   }
   if (!TableCatalog::TableExists(entry))
   {
      error = "The selected table no longer exists"s;
      Rescan();
      return false;
   }
   // Loose tables share a 'medias' folder beside their table files. The folder is only indexed
   // when it exists, so derive it when the scan did not see it yet; capture creates it on demand.
   TableCatalog::Entry captureEntry = entry;
   if (captureEntry.mediaFolder.empty() && !captureEntry.isPack && !captureEntry.tablePath.empty())
      captureEntry.mediaFolder = captureEntry.tablePath.parent_path() / "medias"s;
   if (captureEntry.mediaFolder.empty())
   {
      error = "The selected table does not have a media folder"s;
      return false;
   }
   std::error_code ec;
   std::filesystem::create_directories(captureEntry.mediaFolder, ec);
   if (ec)
   {
      error = "Failed to create the table media folder"s;
      return false;
   }

   const Settings &settings = g_settingsService.GetActiveSettings();
   const auto spec = std::make_shared<CaptureSpec>();
   spec->table = entry.tablePath;
   spec->hide = true;
   spec->progressEvents = false;
   spec->skipEmptyAncillaryDisplays = true;
   spec->startupWaitSeconds = settings.GetFrontend_CaptureStartupWait();
   spec->mode = settings.GetFrontend_CaptureMode() == 1 ? CaptureSpec::Mode::Still : CaptureSpec::Mode::Video;
   switch (settings.GetFrontend_CapturePlayfieldViewMode())
   {
   case 0: spec->playfieldViewMode = "system"s; break;
   case 1: spec->playfieldViewMode = "desktop"s; break;
   case 2: spec->playfieldViewMode = "cabinet"s; break;
   case 3: spec->playfieldViewMode = "fullSingleScreen"s; break;
   default: break;
   }
   spec->video.fps = settings.GetFrontend_CaptureVideoFPS();
   spec->video.maxFrames = std::max(1, settings.GetFrontend_CaptureVideoLength() * spec->video.fps);
   spec->video.trimToLoop = true;
   spec->video.output = CaptureSpec::VideoOutput::F4v;
   spec->video.crf = settings.GetFrontend_CaptureVideoCRF();
   if (spec->mode == CaptureSpec::Mode::Video)
   {
      std::error_code tempEc;
      const std::filesystem::path tempDir = std::filesystem::temp_directory_path(tempEc);
      if (!tempEc)
         spec->workDir = tempDir / std::format("VPXMediaCapture-{}-{}", std::chrono::system_clock::now().time_since_epoch().count(), std::hash<std::thread::id> {}(std::this_thread::get_id()));
   }
   static constexpr const char *presets[] = { "ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow", "slower", "veryslow" };
   spec->video.preset = presets[std::clamp(settings.GetFrontend_CaptureVideoPreset(), 0, 8)];

   const auto addDisplay = [&](CaptureSpec::DisplayId id, bool enabled, int width, int height)
   {
      if (!enabled)
         return;
      CaptureSpec::Display display;
      display.id = id;
      display.width = width;
      display.height = height;
      const string &mediaType = GetCaptureMediaType(id);
      if (missingOnly && captureEntry.HasMedia(mediaType))
         return;
      display.file = GetCaptureTargetFile(captureEntry, id, spec->mode);
      spec->displays.push_back(display);
   };
   addDisplay(CaptureSpec::DisplayId::Playfield, settings.GetFrontend_CapturePlayfieldEnabled(), settings.GetFrontend_CapturePlayfieldWidth(), settings.GetFrontend_CapturePlayfieldHeight());
   addDisplay(CaptureSpec::DisplayId::Backglass, settings.GetFrontend_CaptureBackglassEnabled(), settings.GetFrontend_CaptureBackglassWidth(), settings.GetFrontend_CaptureBackglassHeight());
   addDisplay(CaptureSpec::DisplayId::ScoreView, settings.GetFrontend_CaptureScoreViewEnabled(), settings.GetFrontend_CaptureScoreViewWidth(), settings.GetFrontend_CaptureScoreViewHeight());
   addDisplay(CaptureSpec::DisplayId::Topper, settings.GetFrontend_CaptureTopperEnabled(), settings.GetFrontend_CaptureTopperWidth(), settings.GetFrontend_CaptureTopperHeight());

   string validationError;
   if (!spec->Validate(validationError))
   {
      error = validationError;
      return false;
   }

   spec->batchState = batchState;

   // Captures run on the desktop renderer, even when they are started from a VR frontend
   // session. They run in-process: the frontend session is replaced by the capture session,
   // then the frontend host loops back to a fresh frontend when it ends.
   s_captureMediaFolderToRefresh = captureEntry.mediaFolder;
   BeginTableLoad(entry, Player::PlayMode::CaptureAttract, Player::VROverride::ForceOff, spec);
   return true;
}

FrontendUI::MissingMediaCapturePlan FrontendUI::BuildMissingMediaCapturePlan()
{
   MissingMediaCapturePlan plan;
   const Settings &settings = g_settingsService.GetActiveSettings();
   for (size_t i = 0; i < m_catalog.GetEntries().size(); ++i)
   {
      m_catalog.EnsureEntryDetails(i, false);
      const TableCatalog::Entry &entry = m_catalog.GetEntries()[i];
      if (!TableCatalog::TableExists(entry))
         continue;
      const int missing = CountMissingCaptureMedias(entry, settings);
      if (missing == 0)
         continue;
      plan.tableCount++;
      plan.mediaCount += missing;
   }
   const int captureSeconds = settings.GetFrontend_CaptureStartupWait() + 1 + (settings.GetFrontend_CaptureMode() == 1 ? 1 : std::max(1, settings.GetFrontend_CaptureVideoLength()));
   plan.estimatedSeconds = plan.tableCount * captureSeconds;
   return plan;
}

bool FrontendUI::CaptureAllMissingMedia(string &error)
{
   if (s_captureBatch != nullptr)
   {
      error = "A media capture batch is already running"s;
      return false;
   }
   const Settings &settings = g_settingsService.GetActiveSettings();
   vector<TableCatalog::Entry> entries;
   int missingMediaCount = 0;
   for (size_t i = 0; i < m_catalog.GetEntries().size(); ++i)
   {
      m_catalog.EnsureEntryDetails(i, false);
      const TableCatalog::Entry &entry = m_catalog.GetEntries()[i];
      if (!TableCatalog::TableExists(entry))
         continue;
      const int missing = CountMissingCaptureMedias(entry, settings);
      if (missing == 0)
         continue;
      missingMediaCount += missing;
      entries.push_back(entry);
   }
   if (entries.empty())
   {
      error = "No enabled media is missing from the table catalog"s;
      return false;
   }
   const auto batch = std::make_shared<PendingCaptureBatch>();
   batch->state = std::make_shared<CaptureBatchState>();
   batch->state->total = static_cast<int>(entries.size());
   batch->state->missingMediaCount = missingMediaCount;
   batch->state->estimatedSeconds = BuildMissingMediaCapturePlan().estimatedSeconds;
   batch->entries = std::move(entries);
   s_captureBatch = batch;
   if (!StartNextBatchCapture())
   {
      s_captureBatch.reset();
      error = "No missing media capture could be started"s;
      return false;
   }
   m_liveUI.PushNotification(std::format("Starting capture of {} missing medias on {} tables", batch->state->missingMediaCount, batch->state->total), 6000);
   return true;
}

bool FrontendUI::StartNextBatchCapture()
{
   const std::shared_ptr<PendingCaptureBatch> batch = s_captureBatch;
   if (batch == nullptr || m_tableLoad)
      return false;
   const Settings &settings = g_settingsService.GetActiveSettings();
   while (batch->next < batch->entries.size())
   {
      const TableCatalog::Entry queued = batch->entries[batch->next++];
      const TableCatalog::Entry *const current = FindEntry(queued.tablePath);
      const TableCatalog::Entry entry = current != nullptr && current->detailsLoaded ? *current : queued;
      if (!TableCatalog::TableExists(entry) || CountMissingCaptureMedias(entry, settings) == 0)
         continue;
      string error;
      if (CaptureMedia(entry, error, true, batch->state))
         return true;
      m_liveUI.PushNotification(std::format("Capture of '{}' skipped: {}", entry.title, error), 5000);
   }
   return false;
}

void FrontendUI::ResumeCaptureBatch()
{
   if (s_captureBatch == nullptr || m_tableLoad)
      return;
   const std::shared_ptr<PendingCaptureBatch> batch = s_captureBatch;
   if (batch->state->cancelRequested.load(std::memory_order_acquire))
   {
      m_liveUI.PushNotification(std::format("Media capture batch cancelled after {} of {} captures", batch->state->completed.load(), batch->state->total), 6000);
      s_captureBatch.reset();
      return;
   }
   if (StartNextBatchCapture())
      return;
   if (batch->next >= batch->entries.size())
   {
      const int failed = batch->state->failed.load();
      m_liveUI.PushNotification(failed == 0 ? std::format("Media capture batch complete: {} captures", batch->state->total)
                                            : std::format("Media capture batch complete: {} captures, {} failed", batch->state->total, failed),
         8000);
      s_captureBatch.reset();
   }
}

void FrontendUI::BeginTableLoad(const TableCatalog::Entry &entry, const Player::PlayMode playMode, const Player::VROverride vr, const std::shared_ptr<CaptureSpec> &captureSpec)
{
   const auto load = std::make_shared<PendingTableLoad>();
   load->playMode = playMode;
   load->vr = vr;
   load->captureSpec = captureSpec;
   load->title = entry.title;
   const std::filesystem::path tablePath = entry.tablePath;
   m_tableLoad = load;
   RememberTablePath(tablePath); // The next frontend session puts the wheel back on it
   ClearResumeTablePath();
   g_settingsService.GetAppSettings().Save();
   m_navigationSaveAt = 0;

   m_tableAudio.reset();
   m_launchAudio.reset();
   m_themeAudioSuspended = true;
   for (ThemeOutput &output : m_themeOutputs)
      for (ThemeAudioState &state : output.elementAudio)
         if (state.player != nullptr && !state.paused)
         {
            state.player->Pause();
            state.paused = true;
         }
   if (g_settingsService.GetActiveSettings().GetFrontend_LaunchAudio() && entry.HasMedia("AudioLaunch"s))
      m_launchAudio = CreateAudioMedia(entry.GetMedia("AudioLaunch"s));

   // The table file is parsed on a worker thread: the load may take seconds on a full
   // featured table, and the loading screen keeps giving the user feedback meanwhile
   std::thread(
      [load, tablePath]()
      {
         CComObject<PinTable> *table;
         CComObject<PinTable>::CreateInstance(&table);
         table->AddRef();
         const HRESULT hr = table->LoadGameFromFilename(tablePath, load->feedback);
         PinTable *loaded = FAILED(hr) && (hr != APPX_E_BLOCK_HASH_INVALID) && (hr != APPX_E_CORRUPT_CONTENT) ? nullptr : table;
         if (loaded == nullptr)
            table->Release();
         else if (load->playMode == Player::PlayMode::Play)
         {
            // Play sessions run on a copy, keeping the loaded table as the startup state of tweak mode
            PinTable *const liveTable = loaded->CopyForPlay();
            loaded->Release();
            loaded = liveTable;
         }
         load->table.store(loaded, std::memory_order_release);
         load->done.store(true, std::memory_order_release);
         // The owner may have been destroyed while the file was being parsed: it never polls
         // the result anymore, the loaded table is released here instead of being adopted
         if (load->abandoned.load(std::memory_order_acquire))
            if (PinTable *const t = load->table.exchange(nullptr))
               t->Release();
      })
      .detach();

   // The loading screen gives feedback while the file parses, rendered by the frontend itself:
   // back navigation is suspended (see OnNavigateBack) until the load completes
   m_player->m_isLoading = true;
   if (m_liveUI.IsInGameUIOpened())
      m_liveUI.m_inGameUI.Close();
   m_loadingPage = std::make_unique<InGameUI::LoadingPage>("LOADING"s,
      [load]()
      {
         if (load->done.load(std::memory_order_acquire))
            return 1.f;
         const unsigned int length = load->feedback.length.load(std::memory_order_relaxed);
         if (length == 0)
            return 0.f;
         return static_cast<float>(load->feedback.progress.load(std::memory_order_relaxed)) / static_cast<float>(length);
      });
   m_loadingPage->Open(false);
}

bool FrontendUI::OnNavigateBack()
{
   // The loading screen is the navigation root while a table file is parsed: back is suspended
   if (m_tableLoad)
      return true;

   return false;
}

bool FrontendUI::NavTriggered(const bool pressed, uint32_t &heldSince, uint32_t &lastTrigger)
{
   const uint32_t now = FrontendTimeMs();
   if (!pressed)
   {
      heldSince = 0;
      return false;
   }
   if (heldSince == 0)
   {
      heldSince = now;
      lastTrigger = now;
      return true;
   }
   const uint32_t repeat = (now - heldSince) < 500 ? 500 : 150;
   if (now - lastTrigger >= repeat)
   {
      lastTrigger = now;
      return true;
   }
   return false;
}

void FrontendUI::AdvanceWheel(const float deltaTime)
{
   const int count = ViewCount();
   if (count == 0)
      return;

   // Held navigation scrolls the wheel continuously at a speed ramping up with the hold
   // duration, the selection following the position so the centered entry stays in sync.
   // Otherwise the position eases toward the selection, taking the shortest wrap around path
   m_wheelPos = fmodf(fmodf(m_wheelPos, static_cast<float>(count)) + static_cast<float>(count), static_cast<float>(count));
   const uint32_t navHeldFor = m_wheelNavDir != 0 ? FrontendTimeMs() - m_wheelNavSince : 0;
   if (m_wheelDragging)
   {
      // The position was dragged by the pointer; the selection tracks the centered entry
      SetSelectedIndex(((static_cast<int>(roundf(m_wheelPos)) % count) + count) % count, true);
   }
   else if (fabsf(m_wheelVel) > 0.f)
   {
      // Inertial scroll after a flick release: exponential decay, then the ease snaps to a cell
      m_wheelPos += m_wheelVel * deltaTime;
      m_wheelVel *= std::exp(-6.f * deltaTime);
      if (fabsf(m_wheelVel) < 0.4f)
         m_wheelVel = 0.f;
      SetSelectedIndex(((static_cast<int>(roundf(m_wheelPos)) % count) + count) % count, true);
   }
   else if (navHeldFor > 400)
   {
      const float ramp = std::min(1.f, (navHeldFor - 400) / 1600.f);
      m_wheelPos += m_wheelNavDir * (2.5f + 9.5f * ramp * ramp) * deltaTime;
      SetSelectedIndex(((static_cast<int>(roundf(m_wheelPos)) % count) + count) % count, true);
   }
   else
   {
      const float delta = fmodf(m_selected - m_wheelPos + count + count * 0.5f, static_cast<float>(count)) - count * 0.5f;
      if (fabsf(delta) < 0.001f)
         m_wheelPos = static_cast<float>(m_selected);
      else
         m_wheelPos += delta * std::min(1.f, deltaTime * 8.f);
   }
}

void FrontendUI::ApplyWheelDrag(const float deltaX, const float pxPerCell)
{
   m_wheelDragging = true;
   m_wheelPos -= deltaX / pxPerCell;
   // Smoothed release velocity for the inertial scroll, bounded to keep a violent flick sane
   const float v = -deltaX / pxPerCell / std::max(ImGui::GetIO().DeltaTime, 1e-4f);
   m_wheelVel = std::clamp(m_wheelVel * 0.7f + v * 0.3f, -20.f, 20.f);
   m_wheelNavDir = 0; // A drag cancels a held navigation scroll
   m_wheelNavSince = 0;
}

void FrontendUI::HandleInput()
{
   // The in-game UI chrome owns the input while it is open over the wheel, and the loading
   // screen suspends it while a table file is being parsed
   if (m_liveUI.IsInGameUIOpened() || m_tableLoad || IsJukeboxInputSuppressed())
   {
      m_wheelNavDir = m_wheelNavSince = 0;
      m_confirmWasPressed = m_launchWasPressed = false;
      m_leftMagnaWasPressed = m_rightMagnaWasPressed = false;
      return;
   }
   InputManager &input = m_player->m_pininput;
   const int count = ViewCount();
   const auto unmappedKeyDown = [&input](const ImGuiKey key, const SDL_Scancode scancode)
   {
      if (!ImGui::IsKeyDown(key))
         return false;
      const uint16_t keyboardDevice = input.GetKeyboardDeviceId();
      const uint16_t buttonId = static_cast<uint16_t>(scancode);
      return !std::ranges::any_of(input.GetInputActions(), [keyboardDevice, buttonId](const auto &action) { return action->IsMappedToElement(keyboardDevice, buttonId); });
   };

   // Navigation: keyboard arrows, cabinet flippers and UI nav actions. A press steps the
   // selection one entry; held past a short delay the wheel scrolls continuously, its speed
   // ramping up with the hold duration (integrated by AdvanceWheel)
   const bool prevHeld = input.IsPressed(input.GetUILeftActionId()) || input.IsPressed(input.GetUIUpActionId()) || input.IsPressed(input.GetLeftFlipperActionId())
      || unmappedKeyDown(ImGuiKey_LeftArrow, SDL_SCANCODE_LEFT) || unmappedKeyDown(ImGuiKey_UpArrow, SDL_SCANCODE_UP);
   const bool nextHeld = input.IsPressed(input.GetUIRightActionId()) || input.IsPressed(input.GetUIDownActionId()) || input.IsPressed(input.GetRightFlipperActionId())
      || unmappedKeyDown(ImGuiKey_RightArrow, SDL_SCANCODE_RIGHT) || unmappedKeyDown(ImGuiKey_DownArrow, SDL_SCANCODE_DOWN);
   const int navDir = (nextHeld ? 1 : 0) - (prevHeld ? 1 : 0);
   if (m_wheelNavResync)
   {
      m_wheelNavResync = false;
      m_wheelNavDir = navDir;
      m_wheelNavSince = navDir != 0 ? FrontendTimeMs() : 0;
   }
   else if (navDir != m_wheelNavDir)
   {
      m_wheelNavDir = navDir;
      m_wheelNavSince = navDir != 0 ? FrontendTimeMs() : 0;
      if (count > 0 && navDir != 0)
         SetSelectedIndex(((m_selected + navDir) % count + count) % count, true);
   }

   // Start (or Enter/Space) opens the table actions view, the launch ball button
   // starts the game directly on the selected table
   const bool tablePressed = input.IsPressed(input.GetStartActionId()) || unmappedKeyDown(ImGuiKey_Enter, SDL_SCANCODE_RETURN) || unmappedKeyDown(ImGuiKey_KeypadEnter, SDL_SCANCODE_KP_ENTER)
      || unmappedKeyDown(ImGuiKey_Space, SDL_SCANCODE_SPACE);
   const bool launchPressed = input.IsPressed(input.GetLaunchBallActionId());
   if (tablePressed && !m_confirmWasPressed)
      OpenActionsView();
   if (launchPressed && !m_launchWasPressed)
      LaunchSession(Player::PlayMode::Play);
   m_confirmWasPressed = tablePressed;
   m_launchWasPressed = launchPressed;

   // Magna buttons jump by one letter group in the catalog
   const bool magnaPrevPressed = input.IsPressed(input.GetLeftMagnaActionId());
   const bool magnaNextPressed = input.IsPressed(input.GetRightMagnaActionId());
   if (magnaPrevPressed && !m_leftMagnaWasPressed)
      JumpLetter(-1);
   if (magnaNextPressed && !m_rightMagnaWasPressed)
      JumpLetter(1);
   m_leftMagnaWasPressed = magnaPrevPressed;
   m_rightMagnaWasPressed = magnaNextPressed;
}

void FrontendUI::JumpLetter(const int dir)
{
   const int count = ViewCount();
   if (count == 0 || !HasSelection())
      return;
   // The view is sorted by the active key, so entries sharing their group key form contiguous
   // groups. The scan is linear: this is a rare keypress over at most a few thousand entries.
   const NavSort sort = static_cast<NavSort>(m_navSort);
   const auto keyAt = [this, sort, ignoreArticles = m_navSortIgnoreThe](const int index)
   {
      const TableCatalog::Entry *const entry = ViewEntry(index);
      return entry != nullptr ? NavGroupKey(*entry, sort, ignoreArticles) : string();
   };
   const string currentKey = keyAt(m_selected);
   int currentStart = m_selected;
   while (currentStart > 0 && keyAt(currentStart - 1) == currentKey)
      --currentStart;

   int target;
   if (dir > 0)
   {
      // First position after the end of the current group, wrapping to the first group
      int end = m_selected;
      while (end + 1 < count && keyAt(end + 1) == currentKey)
         ++end;
      target = end + 1 < count ? end + 1 : 0;
   }
   else if (currentStart > 0)
   {
      // First position of the group just before the current one
      const string previousKey = keyAt(currentStart - 1);
      target = currentStart - 1;
      while (target > 0 && keyAt(target - 1) == previousKey)
         --target;
   }
   else
   {
      // Already in the first group: wrap to the first position of the last group
      const string lastKey = keyAt(count - 1);
      target = count - 1;
      while (target > 0 && keyAt(target - 1) == lastKey)
         --target;
   }
   if (target == currentStart)
      return; // A single group: nowhere to jump
   SetSelectedIndex(target, true);
   FireNavTriggers(dir < 0 ? FrontendTheme::TriggerNavCatLeft : FrontendTheme::TriggerNavCatRight);
   m_wheelPos = static_cast<float>(target);
}

void FrontendUI::OpenActionsView()
{
   // The in-game UI opens on the frontend's navigation root (the chrome's table of
   // contents), then navigates straight to the selected table's actions page
   EnsureSelectedDetails();
   m_liveUI.OpenInGameUI();
   m_liveUI.m_inGameUI.NavigateTo("frontend/table"s);
}

bool FrontendUI::HasSelection() const { return m_selected >= 0 && m_selected < ViewCount(); }

const TableCatalog::Entry *FrontendUI::ViewEntry(const int viewIndex) const
{
   if (viewIndex < 0 || viewIndex >= ViewCount())
      return nullptr;
   const auto &entries = m_catalog.GetEntries();
   const int catalogIndex = m_viewOrder[viewIndex];
   return catalogIndex >= 0 && catalogIndex < static_cast<int>(entries.size()) ? &entries[catalogIndex] : nullptr;
}

int FrontendUI::ViewPositionOf(const std::filesystem::path &tablePath) const
{
   for (int i = 0; i < ViewCount(); ++i)
      if (const TableCatalog::Entry *const entry = ViewEntry(i); entry != nullptr && entry->tablePath == tablePath)
         return i;
   return -1;
}

void FrontendUI::UpdateNavView()
{
   const Settings &settings = g_settingsService.GetActiveSettings();
   const int filter = Settings::GetFrontend_NavFilter_Property()->GetValid(settings.GetFrontend_NavFilter());
   const int sort = Settings::GetFrontend_NavSort_Property()->GetValid(settings.GetFrontend_NavSort());
   const string filterValue = settings.GetFrontend_NavFilterValue();
   const bool ascending = settings.GetFrontend_NavSortAscending();
   const bool ignoreArticles = settings.GetFrontend_NavSortIgnoreArticles();
   if (!m_navViewDirty && filter == m_navFilter && sort == m_navSort && ascending == m_navSortAscending && ignoreArticles == m_navSortIgnoreThe && filterValue == m_navFilterValue)
      return;

   // The selection is carried across the rebuild by table path, in the view ordering valid
   // before the rebuild
   std::filesystem::path wanted;
   if (HasSelection())
      if (const TableCatalog::Entry *const selected = ViewEntry(m_selected))
         wanted = selected->tablePath;

   m_navFilter = filter;
   m_navSort = sort;
   m_navSortAscending = ascending;
   m_navSortIgnoreThe = ignoreArticles;
   m_navFilterValue = filterValue;
   m_viewOrder = BuildNavView(m_catalog.GetEntries(), static_cast<NavFilter>(filter), filterValue, static_cast<NavSort>(sort), ascending, ignoreArticles);
   m_navViewDirty = false;
   SelectPathInView(wanted);
}

bool FrontendUI::SelectPathInView(const std::filesystem::path &tablePath)
{
   const int position = tablePath.empty() ? -1 : ViewPositionOf(tablePath);
   const int previousSelected = m_selected;
   const int count = ViewCount();
   m_selected = count == 0 ? 0 : std::clamp(position < 0 ? 0 : position, 0, count - 1);
   // Entries inserted before the selection shift its position. Shift the continuous wheel
   // position by the same amount so a rebuild does not visually jump or fight an in-flight ease;
   // when the table is not visible anymore, snap instead.
   if (position >= 0)
      m_wheelPos += static_cast<float>(m_selected - previousSelected);
   else
      m_wheelPos = static_cast<float>(m_selected);
   return position >= 0;
}

const TableCatalog::Entry *FrontendUI::GetSelected()
{
   if (!HasSelection())
      return nullptr;
   return ViewEntry(m_selected);
}

void FrontendUI::EnsureSelectedDetails()
{
   if (HasSelection())
   {
      const int oldIndex = m_viewOrder[m_selected];
      const int newIndex = static_cast<int>(m_catalog.EnsureEntryDetails(static_cast<size_t>(oldIndex), true));
      // The entry may have moved inside the catalog, shifting the entries in between: remap the view's
      // catalog indices, so that GetSelected() and the next rebuild keep resolving to the same tables
      if (newIndex != oldIndex)
         for (int &index : m_viewOrder)
         {
            if (index == oldIndex)
               index = newIndex;
            else if (oldIndex < newIndex && index > oldIndex && index <= newIndex)
               index--;
            else if (newIndex < oldIndex && index >= newIndex && index < oldIndex)
               index++;
         }
      // The loaded details may change the filter/sort keys
      m_navViewDirty = true;
   }
}

void FrontendUI::SetSelectedIndex(const int index, const bool userInitiated)
{
   if (index == m_selected)
      return;
   const int count = ViewCount();
   int diff = index - m_selected;
   if (count > 0) // Shortest wrap around direction of the move
   {
      if (diff > count / 2)
         diff -= count;
      else if (diff < -count / 2)
         diff += count;
   }
   m_selected = index;
   if (userInitiated)
   {
      ClearResumeTablePath();
      m_navigationDirty = true;
      m_lastWheelNavigationAt = FrontendTimeMs();
      if (diff < 0)
         FireNavTriggers(FrontendTheme::TriggerNavLeft);
      else if (diff > 0)
         FireNavTriggers(FrontendTheme::TriggerNavRight);
   }
}

void FrontendUI::RememberTablePath(const std::filesystem::path &tablePath)
{
   const string utf8 = tablePath.empty() ? string() : PathToUTF8(tablePath);
   Settings &appSettings = g_settingsService.GetAppSettings();
   if (appSettings.GetFrontend_LastTable() != utf8)
   {
      appSettings.SetFrontend_LastTable(utf8, false);
      m_navigationSaveAt = FrontendTimeMs() + 1000;
   }
}

void FrontendUI::PersistNavigationPosition()
{
   if (!m_navigationDirty)
      return;
   m_navigationDirty = false;
   if (HasSelection())
      RememberTablePath(ViewEntry(m_selected)->tablePath);
}

void FrontendUI::AddJukeboxCapture(const uint8_t kind, const uint16_t device, const uint16_t control)
{
   const JukeboxInputSource source { kind, device, control };
   if (std::ranges::find(m_jukeboxInputCapture, source) == m_jukeboxInputCapture.end())
      m_jukeboxInputCapture.push_back(source);
}

void FrontendUI::RemoveJukeboxCapture(const uint8_t kind, const uint16_t device, const uint16_t control) { std::erase(m_jukeboxInputCapture, JukeboxInputSource { kind, device, control }); }

bool FrontendUI::HasJukeboxCapture(const uint8_t kind) const
{
   return std::ranges::any_of(m_jukeboxInputCapture, [kind](const JukeboxInputSource &source) { return source.kind == kind; });
}

bool FrontendUI::IsJukeboxInputSuppressed() const { return m_jukeboxWakeThisFrame || !m_jukeboxInputCapture.empty(); }

void FrontendUI::NoteUserInteraction()
{
   m_lastInteractionAt = FrontendTimeMs();
   m_hasInteractionTimestamp = true;
}

bool FrontendUI::IsMeaningfulInputHeld(bool &pointerHeld, bool &keyboardHeld) const
{
   const ImGuiIO &io = ImGui::GetIO();
   pointerHeld = false;
   keyboardHeld = false;
   bool pointerClicked = false;
   for (int button = 0; button < ImGuiMouseButton_COUNT; ++button)
   {
      pointerHeld |= io.MouseDown[button];
      pointerClicked |= io.MouseClicked[button];
   }
   for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
      keyboardHeld |= ImGui::IsKeyDown(static_cast<ImGuiKey>(key));
   bool actionHeld = false;
   if (m_player != nullptr)
      for (const auto &action : m_player->m_pininput.GetInputActions())
         actionHeld |= action->IsPressed();
   return pointerHeld || pointerClicked || keyboardHeld || actionHeld || io.MouseWheel != 0.f || io.MouseWheelH != 0.f;
}

// A table is eligible for the jukebox rotation only when it has at least one of the medias the
// frontend displays in its theme regions (playfield, backglass or instruction card): anything else
// would leave the screen empty
static bool HasJukeboxDisplayMedia(const TableCatalog::Entry &entry)
{
   return entry.HasMedia(TableCatalog::MediaType::Playfield) || entry.HasMedia(TableCatalog::MediaType::Backglass) || entry.HasMedia("GameHelp"s);
}

void FrontendUI::EnterJukebox()
{
   const int count = ViewCount();
   int eligible = 0;
   for (int i = 0; i < count; ++i)
      if (const TableCatalog::Entry *const entry = ViewEntry(i); entry != nullptr && HasJukeboxDisplayMedia(*entry))
         ++eligible;
   if (eligible < 2)
      return;
   m_jukeboxOrder.SetTableCount(count);
   m_jukeboxOrder.SyncToIndex(m_selected);
   m_jukeboxActive = true;
   m_jukeboxSelectionDirty = false;
   AdvanceJukebox();
   const int period = Settings::GetFrontend_JukeboxTablePeriod_Property()->GetValid(g_settingsService.GetActiveSettings().GetFrontend_JukeboxTablePeriod());
   m_jukeboxNextMoveAt = FrontendTimeMs() + static_cast<uint32_t>(period) * 1000;
}

void FrontendUI::ExitJukebox()
{
   if (!m_jukeboxActive)
      return;
   m_jukeboxActive = false;
   if (m_jukeboxSelectionDirty && HasSelection())
      RememberTablePath(ViewEntry(m_selected)->tablePath);
   m_jukeboxSelectionDirty = false;
}

void FrontendUI::AdvanceJukebox()
{
   const int count = ViewCount();
   // Skip media-less entries: they would show nothing. A full cycle without an eligible table
   // leaves the selection unchanged (entry is gated on eligible tables, so this is only a
   // catalog-changed-mid-session safeguard)
   for (int step = 0; step < count; ++step)
   {
      const int index = m_jukeboxOrder.Next();
      const TableCatalog::Entry *const entry = index >= 0 && index < count ? ViewEntry(index) : nullptr;
      if (entry == nullptr || !HasJukeboxDisplayMedia(*entry))
         continue;
      SetSelectedIndex(index, false);
      m_jukeboxSelectionDirty = true;
      break;
   }
}

void FrontendUI::UpdateJukebox()
{
   if (!m_hasInteractionTimestamp)
      NoteUserInteraction();

   bool pointerHeld = false, keyboardHeld = false;
   const bool meaningfulInput = IsMeaningfulInputHeld(pointerHeld, keyboardHeld);
   if (meaningfulInput)
      NoteUserInteraction();
   if (!pointerHeld)
      RemoveJukeboxCapture(JukeboxCapturePointer, 0, 0);
   if (!keyboardHeld)
      RemoveJukeboxCapture(JukeboxCaptureKeyboard, 0, 0);

   if (m_jukeboxActive && meaningfulInput)
   {
      ExitJukebox();
      m_jukeboxWakeThisFrame = true;
      if (pointerHeld)
         AddJukeboxCapture(JukeboxCapturePointer, 0, 0);
      if (keyboardHeld)
         AddJukeboxCapture(JukeboxCaptureKeyboard, 0, 0);
   }

   const int count = ViewCount();
   m_jukeboxOrder.SetTableCount(count);
   const Settings &settings = g_settingsService.GetActiveSettings();
   const int idleDelay = Settings::GetFrontend_JukeboxIdleDelay_Property()->GetValid(settings.GetFrontend_JukeboxIdleDelay());
   const int period = Settings::GetFrontend_JukeboxTablePeriod_Property()->GetValid(settings.GetFrontend_JukeboxTablePeriod());
   if (idleDelay == 0)
   {
      ExitJukebox();
      return;
   }

   const uint32_t now = FrontendTimeMs();
   if (!m_jukeboxActive)
   {
      if (count >= 2 && !m_liveUI.IsInGameUIOpened() && m_tableLoad == nullptr && now - m_lastInteractionAt >= static_cast<uint32_t>(idleDelay) * 1000)
         EnterJukebox();
      return;
   }

   if (count < 2)
   {
      ExitJukebox();
      return;
   }
   if (now >= m_jukeboxNextMoveAt)
   {
      AdvanceJukebox();
      m_jukeboxNextMoveAt = now + static_cast<uint32_t>(period) * 1000;
   }
}

std::unique_ptr<VPX::SoundPlayer> FrontendUI::CreateAudioMedia(const std::filesystem::path &path) const
{
   if (m_player == nullptr || m_player->m_audioPlayer == nullptr)
      return nullptr;
   // Not script music: no MusicDone (it could reach the launched table's script)
   std::unique_ptr<VPX::SoundPlayer> sound(VPX::SoundPlayer::Create(m_player->m_audioPlayer.get(), path, false));
   if (sound != nullptr)
   {
      sound->SetMainVolume(m_player->m_backglassVolume, m_player->m_playfieldVolume, m_player->m_hapticVolume);
      sound->SetVolume(static_cast<float>(g_settingsService.GetActiveSettings().GetFrontend_TableAudioVolume()) / 100.f);
   }
   return sound;
}

// Let the system turn the screens off when the frontend is left unused. The delay after the last interaction
// is needed as the system idle timer does not see all inputs, notably gamepads
void FrontendUI::UpdateScreenSaver()
{
   constexpr uint32_t interactionHoldMs = 2 * 60 * 1000;
   const bool allow = FrontendTimeMs() - m_lastInteractionAt >= interactionHoldMs;
   if (allow == SDL_ScreenSaverEnabled())
      return;
   if (allow)
      SDL_EnableScreenSaver();
   else
      SDL_DisableScreenSaver();
}

void FrontendUI::UpdateTableAudio()
{
   const Settings &settings = g_settingsService.GetActiveSettings();
   std::filesystem::path wanted;
   if (settings.GetFrontend_TableAudio() && m_tableLoad == nullptr && !m_liveUI.IsInGameUIOpened() && HasSelection())
      if (const TableCatalog::Entry *const entry = ViewEntry(m_selected); entry != nullptr && entry->HasMedia(TableCatalog::MediaType::Audio))
         wanted = entry->GetMedia(TableCatalog::MediaType::Audio);

   // Started once the selection settles, so scrolling through the wheel does not start each table's audio
   const uint32_t now = FrontendTimeMs();
   if (wanted != m_tableAudioPath)
   {
      m_tableAudio.reset();
      m_tableAudioPath = wanted;
      m_tableAudioStartAt = now + 400;
   }
   if (m_tableAudioPath.empty())
      return;

   if (m_tableAudio == nullptr)
   {
      if (static_cast<int32_t>(now - m_tableAudioStartAt) < 0)
         return;
      m_tableAudio = CreateAudioMedia(m_tableAudioPath);
      if (m_tableAudio != nullptr)
         m_tableAudio->SetLooping(true); // Gapless loop by the audio engine
      m_tableAudioVolume = settings.GetFrontend_TableAudioVolume();
      m_tableAudioMainVolume = m_player->m_backglassVolume;
      return;
   }

   const int volume = settings.GetFrontend_TableAudioVolume();
   if (volume != m_tableAudioVolume)
   {
      m_tableAudioVolume = volume;
      m_tableAudio->SetVolume(static_cast<float>(volume) / 100.f);
   }
   if (m_player->m_backglassVolume != m_tableAudioMainVolume)
   {
      m_tableAudioMainVolume = m_player->m_backglassVolume;
      m_tableAudio->SetMainVolume(m_player->m_backglassVolume, m_player->m_playfieldVolume, m_player->m_hapticVolume);
   }
}

bool FrontendUI::ConsumeJukeboxButtonInput(const uint16_t deviceId, const uint16_t buttonId, const bool isPressed)
{
   if (isPressed)
      NoteUserInteraction();
   const bool wasCapturing = !m_jukeboxInputCapture.empty();
   if (!m_jukeboxActive && !wasCapturing)
      return false;
   if (m_jukeboxActive && !isPressed && !wasCapturing)
      return false;
   if (m_jukeboxActive && isPressed)
   {
      ExitJukebox();
      m_jukeboxWakeThisFrame = true;
   }
   if (isPressed)
      AddJukeboxCapture(JukeboxCaptureButton, deviceId, buttonId);
   else
      RemoveJukeboxCapture(JukeboxCaptureButton, deviceId, buttonId);
   return true;
}

bool FrontendUI::ConsumeJukeboxAxisInput(const uint16_t deviceId, const uint16_t axisId, const bool mappedPressed)
{
   if (mappedPressed)
      NoteUserInteraction();
   const bool wasCapturing = !m_jukeboxInputCapture.empty();
   if (!m_jukeboxActive && !wasCapturing)
      return false;
   if (m_jukeboxActive && !mappedPressed && !wasCapturing)
      return false;
   if (m_jukeboxActive && mappedPressed)
   {
      ExitJukebox();
      m_jukeboxWakeThisFrame = true;
   }
   if (mappedPressed)
      AddJukeboxCapture(JukeboxCaptureAxis, deviceId, axisId);
   else
      RemoveJukeboxCapture(JukeboxCaptureAxis, deviceId, axisId);
   return true;
}

bool FrontendUI::HideJukeboxOverlays() const { return m_jukeboxActive && g_settingsService.GetActiveSettings().GetFrontend_JukeboxHideOverlays(); }

const TableCatalog::Entry *FrontendUI::FindEntry(const std::filesystem::path &tablePath)
{
   for (const TableCatalog::Entry &entry : m_catalog.GetEntries())
      if (entry.tablePath == tablePath)
         return &entry;
   return nullptr;
}

void FrontendUI::RestartFrontendSession(const Player::VROverride vr)
{
   PinTable *const table = m_player->m_ptable;
   table->AddRef(); // The session switch takes an owned reference
   m_player->RequestSessionRestart(table, Player::PlayMode::Frontend, vr, false);
}

void FrontendUI::DrawVRToggle()
{
#ifdef ENABLE_XR
   // Hidden while a table loads, a menu is open or the jukebox captures input (drawn on top, it would stay clickable)
   if (!IsVRAvailable() || m_tableLoad != nullptr || m_liveUI.IsInGameUIOpened() || IsJukeboxInputSuppressed())
      return;

   const ImGuiIO &io = ImGui::GetIO();
   const ImGuiStyle &style = ImGui::GetStyle();
   const float dpi = m_liveUI.GetDPI();
   ImGui::PushFont(nullptr, style.FontSizeBase * 2.f);
   ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(style.FramePadding.x * 2.f, style.FramePadding.y * 2.f));
   const ImVec2 size = IconButtonInkSize(ICON_LC_RECTANGLE_GOGGLES);
   ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - size.x) * 0.5f, 8.f * dpi));
   ImGui::SetNextWindowSize(size);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
   ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.f, 1.f));
   ImVec4 buttonColor = style.Colors[ImGuiCol_Button];
   buttonColor.w = 0.45f;
   ImVec4 hoveredColor = style.Colors[ImGuiCol_ButtonHovered];
   hoveredColor.w = 0.65f;
   ImVec4 activeColor = style.Colors[ImGuiCol_ButtonActive];
   activeColor.w = 0.75f;
   ImGui::PushStyleColor(ImGuiCol_Button, buttonColor);
   ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hoveredColor);
   ImGui::PushStyleColor(ImGuiCol_ButtonActive, activeColor);
   bool hovered = false;
   if (ImGui::Begin("##FrontendVRToggle", nullptr,
          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
             | ImGuiWindowFlags_NoNav))
   {
      ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
      if (IconButtonInk(ICON_LC_RECTANGLE_GOGGLES, "##ToggleVR"))
         RestartFrontendSession(m_player->IsVR() ? Player::VROverride::ForceOff : Player::VROverride::ForceOn);
      hovered = ImGui::IsItemHovered();
   }
   ImGui::End();
   ImGui::PopStyleColor(3);
   ImGui::PopStyleVar(3);
   ImGui::PopFont();
   if (hovered)
      ImGui::SetTooltip(m_player->IsVR() ? "Exit VR" : "Enter VR");
#endif
}

void FrontendUI::DrawImage(const std::shared_ptr<Sampler> &image, const ImVec2 &boxPos, const ImVec2 &boxSize, const float alpha, const float rotation, const bool autoRotate) const
{
   // Landscape playfield media is rotated 90 degrees clockwise when shown in a portrait zone
   float rot = autoRotate && boxSize.x < boxSize.y && image->GetWidth() > image->GetHeight() ? 90.f : rotation;
   rot = fmodf(rot, 360.f);
   if (rot < 0.f)
      rot += 360.f;
   const float rad = rot * static_cast<float>(M_PI) / 180.f;
   const float cs = fabsf(cosf(rad)), sn = fabsf(sinf(rad));

   // Letterbox fit of the rotated image inside the box: the image at height h has width
   // h * aspect, its rotated bounding box must fit the box on both axes
   const float aspect = static_cast<float>(image->GetWidth()) / static_cast<float>(image->GetHeight());
   const float rbw = aspect * cs + sn, rbh = aspect * sn + cs; // Bounding box of the image at height 1
   const float h = std::min(boxSize.x / rbw, boxSize.y / rbh);
   const float w = h * aspect;
   const ImVec2 center(boxPos.x + boxSize.x * 0.5f, boxPos.y + boxSize.y * 0.5f);
   const ImU32 col = IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.f));
   const float rc = cosf(rad), rs = sinf(rad);
   const auto corner = [&](const float x, const float y) { return ImVec2(center.x + x * rc - y * rs, center.y + x * rs + y * rc); };
   ImGui::GetWindowDrawList()->AddImageQuad(image, corner(-w * 0.5f, -h * 0.5f), corner(w * 0.5f, -h * 0.5f), corner(w * 0.5f, h * 0.5f), corner(-w * 0.5f, h * 0.5f), ImVec2(0.f, 0.f),
      ImVec2(1.f, 0.f), ImVec2(1.f, 1.f), ImVec2(0.f, 1.f), col);
}

void FrontendUI::DrawImageCover(const std::shared_ptr<Sampler> &image, const ImVec2 &boxPos, const ImVec2 &boxSize, const float alpha, const float rotation, const bool autoRotate) const
{
   // Same rotation rule as DrawImage, scaling up until the rotated image covers the target box
   float rot = autoRotate && boxSize.x < boxSize.y && image->GetWidth() > image->GetHeight() ? 90.f : rotation;
   rot = fmodf(rot, 360.f);
   if (rot < 0.f)
      rot += 360.f;
   const float rad = rot * static_cast<float>(M_PI) / 180.f;
   const float cs = fabsf(cosf(rad)), sn = fabsf(sinf(rad));
   const float aspect = static_cast<float>(image->GetWidth()) / static_cast<float>(image->GetHeight());
   // Transform the box corners into the image frame: at height h, its half width/height must
   // bound their farthest coordinates (sufficient by symmetry of the two centered rectangles)
   const float h = std::max((boxSize.x * cs + boxSize.y * sn) / aspect, boxSize.x * sn + boxSize.y * cs);
   const float w = h * aspect;
   const ImVec2 center(boxPos.x + boxSize.x * 0.5f, boxPos.y + boxSize.y * 0.5f);
   const ImU32 col = IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.f));
   const float rc = cosf(rad), rs = sinf(rad);
   const auto corner = [&](const float x, const float y) { return ImVec2(center.x + x * rc - y * rs, center.y + x * rs + y * rc); };
   ImDrawList *const drawList = ImGui::GetWindowDrawList();
   drawList->PushClipRect(boxPos, ImVec2(boxPos.x + boxSize.x, boxPos.y + boxSize.y), true);
   drawList->AddImageQuad(image, corner(-w * 0.5f, -h * 0.5f), corner(w * 0.5f, -h * 0.5f), corner(w * 0.5f, h * 0.5f), corner(-w * 0.5f, h * 0.5f), ImVec2(0.f, 0.f), ImVec2(1.f, 0.f),
      ImVec2(1.f, 1.f), ImVec2(0.f, 1.f), col);
   drawList->PopClipRect();
}

void FrontendUI::DrawImageStretch(const std::shared_ptr<Sampler> &image, const ImVec2 &boxPos, const ImVec2 &boxSize, const float alpha, const float rotation, const bool autoRotate) const
{
   // Stretch the unrotated image to the box, then apply the same rotation rule as the other fits
   float rot = autoRotate && boxSize.x < boxSize.y && image->GetWidth() > image->GetHeight() ? 90.f : rotation;
   rot = fmodf(rot, 360.f);
   if (rot < 0.f)
      rot += 360.f;
   const float rad = rot * static_cast<float>(M_PI) / 180.f;
   const float rc = cosf(rad), rs = sinf(rad);
   const float w = boxSize.x, h = boxSize.y;
   const ImVec2 center(boxPos.x + boxSize.x * 0.5f, boxPos.y + boxSize.y * 0.5f);
   const ImU32 col = IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.f));
   const auto corner = [&](const float x, const float y) { return ImVec2(center.x + x * rc - y * rs, center.y + x * rs + y * rc); };
   ImDrawList *const drawList = ImGui::GetWindowDrawList();
   drawList->PushClipRect(boxPos, ImVec2(boxPos.x + boxSize.x, boxPos.y + boxSize.y), true);
   drawList->AddImageQuad(image, corner(-w * 0.5f, -h * 0.5f), corner(w * 0.5f, -h * 0.5f), corner(w * 0.5f, h * 0.5f), corner(-w * 0.5f, h * 0.5f), ImVec2(0.f, 0.f), ImVec2(1.f, 0.f),
      ImVec2(1.f, 1.f), ImVec2(0.f, 1.f), col);
   drawList->PopClipRect();
}

void FrontendUI::DrawPreviewImage(PreviewPane &pane, const std::filesystem::path &want, const string &blurredType, const TableCatalog::Entry *const selected, const ImVec2 &pos,
   const ImVec2 &size, const float rotation, const bool autoRotate, const FrontendTheme::MediaElement::Fit fit)
{
   // The wanted media is requested on every frame, not only while it is being decoded: for
   // videos this keeps the decode session alive and the (persistent) sampler animates in place
   std::shared_ptr<Sampler> image;
   if (!want.empty())
   {
      if (!blurredType.empty() && selected != nullptr)
         image = m_media->GetBlurred(*selected, blurredType);
      else if (blurredType.empty())
      {
         // Square bound of the longest box side (orientation independent: autoRotate swaps the axes),
         // in output raster pixels — logical units would decode at half resolution on Retina
         const ImGuiIO &io = ImGui::GetIO();
         const unsigned int decodeSize = std::max(UiToOutputPixels(size.x, io.DisplayFramebufferScale.x), UiToOutputPixels(size.y, io.DisplayFramebufferScale.y));
         image = m_media->Get(want, decodeSize, decodeSize);
      }
   }
   if (want != pane.mediaPath)
   {
      if (image != nullptr || want.empty())
      {
         pane.previous = pane.current;
         pane.current = image;
         pane.mediaPath = want;
         pane.fadeStart = FrontendTimeMs();
      }
   }
   else if (image != nullptr && image != pane.current)
      pane.current = image; // Re-decoded at a larger bound (or a resized video stream): swap in place, no crossfade
   const float t = std::clamp(static_cast<float>(FrontendTimeMs() - pane.fadeStart) / 250.f, 0.f, 1.f);
   const auto draw = [&](const std::shared_ptr<Sampler> &sampler, const float alpha)
   {
      if (fit == FrontendTheme::MediaElement::Fit::Cover)
         DrawImageCover(sampler, pos, size, alpha, rotation, autoRotate);
      else if (fit == FrontendTheme::MediaElement::Fit::Stretch)
         DrawImageStretch(sampler, pos, size, alpha, rotation, autoRotate);
      else
         DrawImage(sampler, pos, size, alpha, rotation, autoRotate);
   };
   if (pane.previous != nullptr && t < 1.f)
      draw(pane.previous, 1.f - t);
   if (pane.current != nullptr)
      draw(pane.current, t);
}

void FrontendUI::EndTableLoading()
{
   if (m_player != nullptr) // Null outside frontend sessions (e.g. editor play test transitions)
      m_player->m_isLoading = false;
   m_loadingPage.reset();
}

void FrontendUI::OnFrontendSessionEntered()
{
   NoteUserInteraction();
   m_themeAudioSuspended = false;
   m_jukeboxActive = false;
   m_jukeboxSelectionDirty = false;
   LoadPersistedCatalog(true);
   Rescan();
   m_wheelNavDir = 0;
   m_wheelNavResync = true;
   m_wheelNavSince = 0;
   m_wheelDragging = false;
   m_wheelVel = 0.f;
   m_wheelWheelAccum = 0.f;
   m_wheelPos = static_cast<float>(m_selected);
}

void FrontendUI::Update()
{
   if (m_player == nullptr)
      m_player = g_pplayer;

   ResumeCaptureBatch();

   // An asynchronous table load completes on the main thread: adopt the result into a session
   // switch, or report the failure back on the wheel. The loading screen stays up through a
   // successful switch, the new session showing its own preparation screen when needed
   if (m_tableLoad && m_tableLoad->done.load(std::memory_order_acquire))
   {
      const std::shared_ptr<PendingTableLoad> load = std::move(m_tableLoad);
      PinTable *const table = load->table.exchange(nullptr);
      load->abandoned.store(true, std::memory_order_release);
      if (table != nullptr)
      {
         if (load->captureSpec)
            load->captureSpec->ApplyToTable(table);
         m_player->RequestSessionRestart(table, load->playMode, load->vr, false, load->captureSpec);
      }
      else
      {
         if (load->captureSpec != nullptr && load->captureSpec->batchState != nullptr)
         {
            load->captureSpec->batchState->completed++;
            load->captureSpec->batchState->failed++;
         }
         m_themeAudioSuspended = false;
         m_player->m_isLoading = false;
         m_loadingPage.reset();
         m_liveUI.PushNotification(std::format("Failed to load table '{}'", load->title), 4000);
      }
   }

   if (!s_openTableFile.empty())
   {
      const std::filesystem::path tablePath = std::move(s_openTableFile);
      s_openTableFile.clear();
      const string ext = lowerCase(PathToUTF8(tablePath.extension()));
      if (!m_tableLoad && (ext == ".vpx" || ext == ".vpz"))
      {
         TableCatalog::Entry opened;
         opened.tablePath = tablePath;
         opened.title = PathToUTF8(tablePath.stem());
         const TableCatalog::Entry *const entry = FindEntry(tablePath);
         BeginTableLoad(entry != nullptr ? *entry : opened, Player::PlayMode::Play, m_player->IsVR() ? Player::VROverride::ForceOn : Player::VROverride::Auto);
      }
   }

   if (m_media == nullptr)
      m_media = std::make_unique<FrontendMedia>(m_player->m_renderer->m_renderDevice);
   SetupAuxRenderer();
   PollCatalogWatcher();
   if (!m_scanned && !m_catalogScan)
      Rescan();
   m_media->BeginFrame();

   const ImGuiIO &io = ImGui::GetIO();
   m_playfieldUISize = io.DisplaySize;
   UpdateTheme();
   ThemeOutput &playfieldOutput = GetThemeOutput(ThemeDisplay::Playfield, io.DisplaySize.x / std::max(1.f, io.DisplaySize.y));

   // HMD availability is probed in the background by the monitor (creating the OpenXR instance
   // starts the runtime inline and may block for seconds, e.g. SteamVR's vrserver). The probe
   // instance is kept alive so a headset connected while the frontend is shown is detected without
   // restarting the runtime, and torn down while a real VR session owns the instance slot.
   if (m_vrMonitorLease == nullptr)
      m_vrMonitorLease = VPX::XR::HMDMonitor::Get().AcquireLease();

   UpdateNavView();
   UpdateJukebox();
   UpdateScreenSaver();
   HandleInput();
   UpdateTableAudio();
   PollCatalogScan();
   UpdateThemeAudio();

   AdvanceWheel(io.DeltaTime);

   ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));
   ImGui::SetNextWindowSize(io.DisplaySize);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.02f, 0.02f, 0.04f, 1.f));
   ImGui::Begin(
      "##Frontend", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus);

   const TableCatalog::Entry *const selected = GetSelected();

   DrawThemedLayout(selected, playfieldOutput);

   if (!IsCatalogScanning() && CountCatalogEntries() == 0)
   {
      const char *const title = "No table to display";
      const char *const message = "Define the table folder in Settings > Frontend Settings > Table Folders.";
      ImDrawList *const drawList = ImGui::GetWindowDrawList();
      const ImGuiStyle &style = ImGui::GetStyle();
      const float dpi = m_liveUI.GetDPI();
      const float maxWidth = io.DisplaySize.x * 0.85f;
      ImFont *const titleFont = m_liveUI.GetOverlayBoldFont() != nullptr ? m_liveUI.GetOverlayBoldFont() : ImGui::GetFont();
      ImFont *const messageFont = m_liveUI.GetOverlayFont() != nullptr ? m_liveUI.GetOverlayFont() : ImGui::GetFont();
      float titleSize = style.FontSizeBase * 1.7f;
      float messageSize = style.FontSizeBase;
      const auto fitWidth = [maxWidth](ImFont *font, float &size, const char *text)
      {
         float width = font->CalcTextSizeA(size, FLT_MAX, 0.f, text).x;
         if (width > maxWidth)
         {
            size *= maxWidth / width;
            width = font->CalcTextSizeA(size, FLT_MAX, 0.f, text).x;
         }
         return width;
      };
      const float titleWidth = fitWidth(titleFont, titleSize, title);
      const float messageWidth = fitWidth(messageFont, messageSize, message);
      const float textHeight = titleSize + messageSize + 6.f * dpi;
      const float top = (io.DisplaySize.y - textHeight) * 0.5f;
      const ImU32 textColor = ImGui::GetColorU32(style.Colors[ImGuiCol_Text]);
      const ImU32 dimColor = ImGui::GetColorU32(ImVec4(style.Colors[ImGuiCol_Text].x, style.Colors[ImGuiCol_Text].y, style.Colors[ImGuiCol_Text].z, 0.75f));
      drawList->AddText(titleFont, titleSize, ImVec2((io.DisplaySize.x - titleWidth) * 0.5f, top), textColor, title);
      drawList->AddText(messageFont, messageSize, ImVec2((io.DisplaySize.x - messageWidth) * 0.5f, top + titleSize + 6.f * dpi), dimColor, message);
   }

   PersistNavigationPosition();
   if (m_navigationSaveAt != 0 && FrontendTimeMs() >= m_navigationSaveAt)
   {
      m_navigationSaveAt = 0;
      g_settingsService.GetAppSettings().Save();
   }

   DrawVRToggle();

   ImGui::End();
   ImGui::PopStyleColor();

   // The loading page is rendered directly by the frontend while the table file parses on its
   // worker thread (the in-game UI stays closed: it would swallow the frontend's input)
   if (m_loadingPage != nullptr)
   {
      // Its window may sit below the opaque frontend one in ImGui's creation ordered window list
      // (the session's own startup loading screen created it first): hoist it on top
      if (ImGuiWindow *const wnd = ImGui::FindWindowByName("##LoadingScreen"))
         ImGui::BringWindowToDisplayFront(wnd);
      m_loadingPage->Update(io.DeltaTime);
      vector<InGameUI::InGameUIPane> panes;
      m_loadingPage->CollectPanes(panes);
      for (InGameUI::InGameUIPane &pane : panes)
         if (pane.placement == InGameUI::InGameUIPane::Placement::Modal && pane.render)
            pane.render(ImVec4(0.f, 0.f, io.DisplaySize.x, io.DisplaySize.y));
   }
   m_jukeboxWakeThisFrame = false;
}

FrontendUI::Presentation FrontendUI::ResolvePresentation() const
{
   const int bgSet = g_settingsService.GetActiveSettings().GetPlayer_BGSet();
   if (bgSet == 1)
      return Presentation::Cabinet;
   // FSS is forced or auto-detected on portrait displays (phones, rotated screens); in XR the
   // frontend is a head locked quad layer in the HMD, where the full single screen layout fits best.
   // Use the playfield output's UI size, not the current ImGui context (ancillary outputs resolve the theme in their own context) nor the window size (which ignores the UI quarter turn)
   const bool hasPlayfieldUISize = m_playfieldUISize.x > 0.f && m_playfieldUISize.y > 0.f;
   const bool hasPlayfieldWnd = m_player != nullptr && m_player->m_playfieldWnd != nullptr;
   const float width  = hasPlayfieldUISize ? m_playfieldUISize.x : hasPlayfieldWnd ? static_cast<float>(m_player->m_playfieldWnd->GetWidth()) : ImGui::GetIO().DisplaySize.x;
   const float height = hasPlayfieldUISize ? m_playfieldUISize.y : hasPlayfieldWnd ? static_cast<float>(m_player->m_playfieldWnd->GetHeight()) : ImGui::GetIO().DisplaySize.y;
   if (bgSet == 2 || height > width || (m_player != nullptr && m_player->IsVR()))
      return Presentation::FSS;
   return Presentation::Desktop;
}

// Resolves the table media type a media element shows. The playfield media falls back to the
// backglass when missing; a blurred backglass background falls back to the playfield instead,
// matching the former hardcoded frontend background.
static string ResolveTableMediaType(const VPX::Frontend::FrontendTheme::MediaElement &media, const TableCatalog::Entry *const selected)
{
   if (selected == nullptr)
      return {};
   if (selected->HasMedia(media.source))
      return media.source;
   if (StrCompareNoCase(media.source, TableCatalog::MediaType::Playfield) && selected->HasMedia(TableCatalog::MediaType::Backglass))
      return TableCatalog::MediaType::Backglass;
   if (media.blur && StrCompareNoCase(media.source, TableCatalog::MediaType::Backglass) && selected->HasMedia(TableCatalog::MediaType::Playfield))
      return TableCatalog::MediaType::Playfield;
   return {};
}

// Resolves the media file a media element shows: theme files inside the theme folder, table
// media of the selected entry (with the fallback rules of ResolveTableMediaType)
static std::filesystem::path ResolveMediaPath(const VPX::Frontend::FrontendTheme::MediaElement &media, const TableCatalog::Entry *selected, const std::filesystem::path &themeFolder)
{
   if (media.themeFile)
   {
      if (media.source.empty() || themeFolder.empty())
         return {};
#ifdef _WIN32
      return themeFolder / std::filesystem::path(MakeWString(media.source));
#else
      return themeFolder / std::filesystem::path(media.source);
#endif
   }
   const string type = ResolveTableMediaType(media, selected);
   return type.empty() ? std::filesystem::path() : selected->GetMedia(type);
}

void FrontendUI::FireNavTriggers(const uint8_t trigger)
{
   vector<string> restartedAudio;
   for (ThemeOutput &output : m_themeOutputs)
   {
      if (!output.loaded)
         continue;
      for (size_t i = 0; i < output.layout.elements.size() && i < output.elementVisible.size(); i++)
      {
         const FrontendTheme::Element &element = output.layout.elements[i];
         if (element.type != FrontendTheme::Element::Type::Media)
            continue;
         if ((element.media.stopTriggers & trigger) != 0)
         {
            output.elementVisible[i] = false;
            if (i < output.elementAudio.size() && output.elementAudio[i].player != nullptr && !output.elementAudio[i].paused)
            {
               output.elementAudio[i].player->Pause();
               output.elementAudio[i].paused = true;
            }
         }
         if ((element.media.startTriggers & trigger) != 0)
         {
            output.elementVisible[i] = true;
            // The start trigger restarts the playback from its beginning, so animations and sounds replay on each navigation
            if (const std::filesystem::path path = ResolveMediaPath(element.media, GetSelected(), m_themeFolder); !path.empty())
            {
               if (TableCatalog::IsAudioFile(path))
               {
                  const string key = lowerCase(PathToUTF8(path));
                  if (std::ranges::find(restartedAudio, key) == restartedAudio.end())
                  {
                     restartedAudio.push_back(key);
                     RestartThemeAudio(output, i, path);
                  }
               }
               else if (m_media != nullptr)
                  m_media->RestartPlayback(path);
            }
         }
      }
   }
}

void FrontendUI::RestartThemeAudio(ThemeOutput &output, const size_t index, const std::filesystem::path &path)
{
   if (index >= output.elementAudio.size())
      return;
   ThemeAudioState &state = output.elementAudio[index];
   const int volume = g_settingsService.GetActiveSettings().GetFrontend_TableAudioVolume();
   const float mainVolume = m_player != nullptr ? m_player->m_backglassVolume : -1.f;
   if (state.player != nullptr && state.path == path)
   {
      state.player->Stop();
      state.player->SetVolume(static_cast<float>(volume) / 100.f);
      if (m_player != nullptr)
         state.player->SetMainVolume(mainVolume, m_player->m_playfieldVolume, m_player->m_hapticVolume);
      state.player->Unpause();
      state.volume = volume;
      state.mainVolume = mainVolume;
   }
   else
   {
      state.player = CreateAudioMedia(path);
      state.path = state.player != nullptr ? path : std::filesystem::path();
      if (state.player != nullptr)
      {
         state.volume = volume;
         state.mainVolume = mainVolume;
      }
   }
   state.paused = false;
}

void FrontendUI::UpdateThemeAudio()
{
   if (m_player == nullptr || m_player->m_audioPlayer == nullptr)
      return;
   const int volume = g_settingsService.GetActiveSettings().GetFrontend_TableAudioVolume();
   const float mainVolume = m_player->m_backglassVolume;
   const TableCatalog::Entry *const selected = GetSelected();
   vector<string> activeAudio;
   for (ThemeOutput &output : m_themeOutputs)
   {
      if (!output.loaded)
         continue;
      for (size_t i = 0; i < output.layout.elements.size() && i < output.elementAudio.size(); i++)
      {
         const FrontendTheme::Element &element = output.layout.elements[i];
         if (element.type != FrontendTheme::Element::Type::Media)
            continue;
         ThemeAudioState &state = output.elementAudio[i];
         const std::filesystem::path path = ResolveMediaPath(element.media, selected, m_themeFolder);
         if (path.empty() || !TableCatalog::IsAudioFile(path))
         {
            state.player.reset();
            state.path.clear();
            state.paused = false;
            continue;
         }
         if (state.player != nullptr && state.path != path)
         {
            state.player.reset();
            state.paused = false;
         }

         bool active = !m_themeAudioSuspended && m_tableLoad == nullptr && i < output.elementVisible.size() && output.elementVisible[i] && (!m_jukeboxActive || element.showInAttract);
         if (active)
         {
            const string key = lowerCase(PathToUTF8(path));
            if (std::ranges::find(activeAudio, key) != activeAudio.end())
               active = false;
            else
               activeAudio.push_back(key);
         }
         if (!active)
         {
            if (state.player != nullptr && !state.paused)
            {
               state.player->Pause();
               state.paused = true;
            }
            continue;
         }

         if (state.player == nullptr)
         {
            state.player = CreateAudioMedia(path);
            if (state.player == nullptr)
               continue;
            state.path = path;
            state.volume = volume;
            state.mainVolume = mainVolume;
         }
         if (state.volume != volume)
         {
            state.volume = volume;
            state.player->SetVolume(static_cast<float>(volume) / 100.f);
         }
         if (state.mainVolume != mainVolume)
         {
            state.mainVolume = mainVolume;
            state.player->SetMainVolume(mainVolume, m_player->m_playfieldVolume, m_player->m_hapticVolume);
         }
         if (state.paused)
         {
            state.player->Unpause();
            state.paused = false;
         }
      }
   }
}

ImFont *FrontendUI::GetThemeFont(const string &fontFile)
{
   if (fontFile.empty() || m_themeFolder.empty())
      return nullptr;
#ifdef _WIN32
   const std::filesystem::path path = m_themeFolder / std::filesystem::path(MakeWString(fontFile));
#else
   const std::filesystem::path path = m_themeFolder / std::filesystem::path(fontFile);
#endif
   const string key = PathToUTF8(path);
   const auto it = m_themeFonts.find(key);
   if (it != m_themeFonts.end())
      return it->second;
   ImFont *font = nullptr;
   if (FileExists(path))
      font = ImGui::GetIO().Fonts->AddFontFromFileTTF(key.c_str(), 20.f); // Sized dynamically at draw time (ImGui 1.93 font atlas)
   if (font == nullptr)
   {
      PLOGE << "Frontend theme: failed to load font file '" << fontFile << "'";
   }
   m_themeFonts[key] = font;
   return font;
}

ImFont *FrontendUI::ResolveTextFont(const string &fontFile, ImFont *const fallback)
{
   if (fontFile.empty())
      return fallback;
   if (fontFile == "builtin:regular"s)
      return m_liveUI.GetOverlayFont();
   if (fontFile == "builtin:bold"s)
      return m_liveUI.GetOverlayBoldFont();
   if (ImFont *const font = GetThemeFont(fontFile); font != nullptr)
      return font;
   return fallback;
}

string FrontendUI::SubstituteText(const string &markdown, const TableCatalog::Entry *const selected) const
{
   // Substitutes the table information placeholders through the theme template expander; unknown
   // ones are left as is, semantically absent ones resolve to empty (hiding conditional blocks)
   return FrontendTheme::ExpandTextTemplate(markdown,
      [selected](const string &key, string &value)
      {
         value.clear();
         if (key == "title"s)
            value = selected != nullptr ? selected->title : string();
         else if (key == "manufacturer"s)
            value = selected != nullptr ? selected->info.manufacturer : string();
         else if (key == "year"s)
            value = selected != nullptr && selected->info.year != 0 ? std::to_string(selected->info.year) : string();
         else if (key == "description"s)
            value = selected != nullptr ? selected->info.description : string();
         else if (key == "authors"s)
         {
            if (selected != nullptr)
               for (size_t i = 0; i < selected->info.authors.size(); i++)
                  value += (i == 0 ? ""s : ", "s) + selected->info.authors[i];
         }
         else if (key == "playcount"s)
            value = selected != nullptr && selected->vpx.startCount > 0 ? std::to_string(selected->vpx.startCount) : string();
         else if (key == "runtime"s)
            value = selected != nullptr ? FormatRunTime(selected->vpx.runTime) : string();
         else if (key == "last-played"s)
            value = selected != nullptr && !selected->vpx.lastRun.empty() ? selected->vpx.lastRun.substr(0, 10) : string();
         else if (key == "rating"s)
            value = selected != nullptr && selected->user.rating > 0 ? std::format("{}/10", selected->user.rating) : string();
         else if (key == "table-filename"s)
            value = selected != nullptr ? PathToUTF8(selected->tablePath.filename()) : string();
         else if (key.starts_with("media:"s) || key.starts_with("no-media:"s))
         {
            const bool missingKey = key.starts_with("no-media:"s);
            const string type = key.substr(missingKey ? std::size("no-media:") - 1 : std::size("media:") - 1);
            const bool hasMedia = selected != nullptr && !type.empty() && selected->HasMedia(type);
            value = hasMedia != missingKey ? type : string();
         }
         else
            return false;
         return true;
      });
}

void FrontendUI::UpdateTheme()
{
   const Settings &app = g_settingsService.GetAppSettings();
   const string key = app.GetFrontend_Theme() + '|' + app.GetFrontend_ThemeFolders() + '|' + std::to_string(static_cast<int>(ResolvePresentation()));
   if (key == m_themeKey)
      return;
   m_themeKey = key;

   // Theme roots: the bundled application assets first, then the user configured folders
   m_themeRoots = { g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets) / "frontend"s };
   const string &folders = app.GetFrontend_ThemeFolders();
   size_t start = 0;
   while (start <= folders.size())
   {
      const size_t end = folders.find(';', start);
      const string folder = folders.substr(start, end == string::npos ? string::npos : end - start);
      if (!folder.empty())
         m_themeRoots.emplace_back(folder);
      if (end == string::npos)
         break;
      start = end + 1;
   }
   m_themes = FrontendTheme::Discover(m_themeRoots);

   const FrontendTheme::Entry *const theme = FrontendTheme::Select(m_themes, app.GetFrontend_Theme());
   m_themeFolder = theme != nullptr ? theme->folder : std::filesystem::path();
   m_themeOutputs = {};
}

static size_t ThemeOutputIndex(const FrontendTheme::Element::Display display)
{
   switch (display)
   {
   case FrontendTheme::Element::Display::Backglass: return 1;
   case FrontendTheme::Element::Display::ScoreView: return 2;
   case FrontendTheme::Element::Display::Topper: return 3;
   case FrontendTheme::Element::Display::Playfield:
   default: return 0;
   }
}

static const char *ThemeOutputName(const FrontendTheme::Element::Display display)
{
   switch (display)
   {
   case FrontendTheme::Element::Display::Backglass: return "Backglass";
   case FrontendTheme::Element::Display::ScoreView: return "ScoreView";
   case FrontendTheme::Element::Display::Topper: return "Topper";
   case FrontendTheme::Element::Display::Playfield:
   default: return "Playfield";
   }
}

FrontendUI::ThemeOutput &FrontendUI::GetThemeOutput(const ThemeDisplay display, const float targetAspect)
{
   ThemeOutput &output = m_themeOutputs[ThemeOutputIndex(display)];
   const float aspect = std::max(0.05f, targetAspect);
   if (output.loaded && fabsf(output.targetAspect - aspect) < 0.0005f)
      return output;

   output = {};
   output.loaded = true;
   output.display = display;
   output.targetAspect = aspect;
   output.canvasAspect = aspect;

   bool parsedLayout = false;
   if (!m_themeFolder.empty())
   {
      float layoutAspect = 0.f;
      if (const std::filesystem::path layoutPath = FrontendTheme::SelectLayoutFile(m_themeFolder, aspect, layoutAspect); !layoutPath.empty())
      {
         std::ifstream stream(layoutPath);
         std::stringstream buffer;
         buffer << stream.rdbuf();
         FrontendTheme::Layout layout;
         if (FrontendTheme::ParseLayout(buffer.str(), layout) && !layout.elements.empty())
         {
            parsedLayout = true;
            // Playfield layouts keep their design canvas aspect (fit on height, cropped on width). Ancillary
            // outputs use their exact aspect as coordinate system: their highly variable shapes must not crop
            // or letterbox the elements just because the nearest layout variant was designed for another aspect.
            output.canvasAspect = display == FrontendTheme::Element::Display::Playfield && layoutAspect > 0.f ? layoutAspect : aspect;
            for (FrontendTheme::Element &element : layout.elements)
               if (element.display == display)
                  output.layout.elements.push_back(std::move(element));
            PLOGI << "Frontend " << ThemeOutputName(display) << " output loaded from " << PathToUTF8(layoutPath);
         }
      }
   }

   // No usable layout (no theme or no valid elements): generate a default one matching the
   // presentation, so the whole UI always renders through the same themed code path. A parsed
   // theme without any element assigned to this output intentionally leaves it empty instead.
   if (!parsedLayout)
      MakeDefaultLayout(output, display, aspect);

   // Wheel placeholder for cells without media: theme specific variant first, then the shared
   // 'wheel-empty.webp' sitting next to the theme folders
   if (!m_themeFolder.empty())
      output.wheelEmptyPath = FrontendTheme::SelectVariant(m_themeFolder, "wheel-empty"s, aspect, true);
   for (const std::filesystem::path &root : m_themeRoots)
      if (output.wheelEmptyPath.empty())
         output.wheelEmptyPath = FrontendTheme::SelectVariant(root, "wheel-empty"s, aspect, true);
   if (!output.wheelEmptyPath.empty() && m_media != nullptr)
      output.wheelEmpty = m_media->Get(output.wheelEmptyPath);

   // Initial element state: media elements start visible when they trigger on show, the preview
   // panes crossfade from nothing, the table lists start unscrolled
   output.elementVisible.assign(output.layout.elements.size(), false);
   for (size_t i = 0; i < output.layout.elements.size(); i++)
      if (output.layout.elements[i].type == FrontendTheme::Element::Type::Media)
         output.elementVisible[i] = (output.layout.elements[i].media.startTriggers & FrontendTheme::TriggerShow) != 0;
   output.elementAudio.resize(output.layout.elements.size());
   output.panes.resize(output.layout.elements.size());
   return output;
}

void FrontendUI::MakeDefaultLayout(ThemeOutput &output, const ThemeDisplay display, const float targetAspect)
{
   output.canvasAspect = targetAspect;
   FrontendTheme::Layout &layout = output.layout;
   const auto mediaElement = [](const string &type, const float x, const float y, const float w, const float h)
   {
      FrontendTheme::Element element;
      element.type = FrontendTheme::Element::Type::Media;
      element.media.themeFile = false;
      element.media.source = type;
      element.showInAttract = true;
      element.media.autoRotate = type == TableCatalog::MediaType::Playfield;
      element.media.rect = { x, y, w, h };
      return element;
   };

   // Ancillary outputs default to the corresponding table media, matching the behavior they
   // had before themes controlled them. These media types have no fallback on these outputs.
   if (display != ThemeDisplay::Playfield)
   {
      const string &type = display == ThemeDisplay::Backglass ? TableCatalog::MediaType::Backglass
         : display == ThemeDisplay::ScoreView                 ? TableCatalog::MediaType::ScoreView
                                                              : TableCatalog::MediaType::Topper;
      FrontendTheme::Element media = mediaElement(type, 0.f, 0.f, 1.f, 1.f);
      media.media.fit = FrontendTheme::MediaElement::Fit::Stretch;
      layout.elements.push_back(media);
      return;
   }

   const auto backgroundElement = []()
   {
      FrontendTheme::Element element;
      element.type = FrontendTheme::Element::Type::Media;
      element.media.themeFile = false;
      element.media.source = TableCatalog::MediaType::Backglass;
      element.media.fit = FrontendTheme::MediaElement::Fit::Cover;
      element.showInAttract = true;
      element.media.blur = true;
      element.media.rect = { 0.f, 0.f, 1.f, 1.f };
      return element;
   };
   const auto infoElement = [](const float x, const float y, const float w, const float h)
   {
      FrontendTheme::Element element;
      element.type = FrontendTheme::Element::Type::Text;
      element.text.rect = { x, y, w, h };
      element.text.fontSize = 0.017f;
      element.text.color = FrontendTheme::Color { 0.667f, 0.667f, 0.745f, 0.902f };
      element.text.padding = { 0.006f, 0.006f, 0.006f, 0.006f };
      element.text.headings[0].fontFile = "builtin:bold"s;
      element.text.headings[0].scale = 1.65f;
      element.text.headings[0].color = FrontendTheme::Color { 1.f, 1.f, 1.f, 1.f };
      element.text.headings[0].separator = true;
      element.text.markdown = "# {title}\n{manufacturer}{#year}{#manufacturer} {/manufacturer}({year}){/year}\n{#playcount}Played {playcount} times{/playcount}";
      return element;
   };
   switch (ResolvePresentation())
   {
   case Presentation::Cabinet:
      // The playfield media fills the whole window over the blurred background
      layout.elements.push_back(backgroundElement());
      layout.elements.push_back(mediaElement(TableCatalog::MediaType::Playfield, 0.f, 0.f, 1.f, 1.f));
      layout.elements.push_back(infoElement(0.56f, 0.06f, 0.43f, 0.10f));
      break;
   case Presentation::FSS:
      // Single screen: backglass stacked above the projected playfield
      layout.elements.push_back(backgroundElement());
      layout.elements.push_back(mediaElement(TableCatalog::MediaType::Backglass, 0.01f, 0.06f, 0.59f, 0.28f));
      layout.elements.push_back(infoElement(0.62f, 0.06f, 0.37f, 0.28f));
      layout.elements.push_back(mediaElement(TableCatalog::MediaType::Playfield, 0.01f, 0.36f, 0.98f, 0.42f));
      break;
   default:
      // Desktop: playfield centered, backglass top left, table info top right
      layout.elements.push_back(backgroundElement());
      layout.elements.push_back(mediaElement(TableCatalog::MediaType::Backglass, 0.01f, 0.06f, 0.25f, 0.09f));
      layout.elements.push_back(infoElement(0.55f, 0.06f, 0.44f, 0.09f));
      layout.elements.push_back(mediaElement(TableCatalog::MediaType::Playfield, 0.01f, 0.17f, 0.98f, 0.61f));
      break;
   }
   // The table wheel slides along the display bottom
   FrontendTheme::Element wheel;
   wheel.type = FrontendTheme::Element::Type::Wheel;
   wheel.wheel.rect = { 0.f, 0.78f, 1.f, 0.18f };
   wheel.wheel.band = { { 0.f, 0.1f, 0.9f }, { 1.f, 0.1f, 0.9f } };
   layout.elements.push_back(wheel);

   // The bottom input hint bar is part of every default playfield layout, as the last drawn item
   FrontendTheme::Element hintBar;
   hintBar.type = FrontendTheme::Element::Type::HintBar;
   hintBar.showInAttract = true;
   layout.elements.push_back(hintBar);
}

void FrontendUI::DrawThemedLayout(const TableCatalog::Entry *const selected, ThemeOutput &output)
{
   const ImGuiIO &io = ImGui::GetIO();
   float scale, offsetX, offsetY;
   FrontendTheme::ComputeFit(output.canvasAspect, 1.f, static_cast<int>(io.DisplaySize.x), static_cast<int>(io.DisplaySize.y), scale, offsetX, offsetY);

   const auto mapRect = [&](const FrontendTheme::Rect &r, ImVec2 &pos, ImVec2 &size)
   {
      pos = ImVec2(offsetX + r.x * output.canvasAspect * scale, offsetY + r.y * scale);
      size = ImVec2(r.w * output.canvasAspect * scale, r.h * scale);
   };

   // The output's draw sequence: media, text, table wheel, table list and hint bar elements in authored order
   for (size_t i = 0; i < output.layout.elements.size(); i++)
   {
      const FrontendTheme::Element &element = output.layout.elements[i];
      if (m_jukeboxActive && !element.showInAttract)
      {
         // Attract mode visibility is explicit in the theme layout. A hidden wheel still keeps its
         // art requested, else the attract medias evict it and the wheel comes back showing the
         // placeholders while the art decodes again
         if (element.type == FrontendTheme::Element::Type::Wheel)
            KeepWheelMediaLoaded(output);
         continue;
      }
      ImGui::PushID(static_cast<int>(i)); // Scopes the interaction ids of the element (wheel cells, list rows, text child)
      ImVec2 pos, size;
      switch (element.type)
      {
      case FrontendTheme::Element::Type::Media:
         mapRect(element.media.rect, pos, size);
         DrawMediaElement(output, i, selected, pos, size);
         break;
      case FrontendTheme::Element::Type::Text:
         mapRect(element.text.rect, pos, size);
         DrawTextElement(output, element.text, selected, pos, size);
         break;
      case FrontendTheme::Element::Type::Wheel:
         mapRect(element.wheel.rect, pos, size);
         DrawWheelElement(output, element.wheel, pos, size);
         break;
      case FrontendTheme::Element::Type::List:
         mapRect(element.list.rect, pos, size);
         DrawListElement(output, i, element.list, pos, size);
         break;
      case FrontendTheme::Element::Type::HintBar: DrawInfoBand(); break;
      }
      ImGui::PopID();
   }
}

void FrontendUI::DrawMediaElement(ThemeOutput &output, const size_t index, const TableCatalog::Entry *const selected, const ImVec2 &pos, const ImVec2 &size)
{
   const FrontendTheme::MediaElement &media = output.layout.elements[index].media;
   if (index < output.elementVisible.size() && !output.elementVisible[index])
      return; // Turned invisible by its navigation triggers: its decode sessions suspend, unrequested
   const std::filesystem::path want = ResolveMediaPath(media, selected, m_themeFolder);
   if (!want.empty() && TableCatalog::IsAudioFile(want))
      return;

   if (!media.themeFile)
   {
      const string type = ResolveTableMediaType(media, selected);
      // The blurred backglass background falls back to the playfield, auto-rotated like the former
      // hardcoded background (landscape media turned in a portrait box only)
      const bool playfieldFallback = media.blur && StrCompareNoCase(media.source, TableCatalog::MediaType::Backglass) && StrCompareNoCase(type, TableCatalog::MediaType::Playfield)
         && media.rotation == 0.f;
      // Table media crossfade from the currently shown image to the selection's one
      if (index < output.panes.size())
         DrawPreviewImage(output.panes[index], want, media.blur ? type : string(), selected, pos, size, media.rotation, media.autoRotate || playfieldFallback, media.fit);
      return;
   }

   // Theme file media: in jukebox attract mode the decorative overlay medias are hidden
   if (HideJukeboxOverlays() && lowerCase(PathToUTF8(want.stem())).find("overlay") != string::npos)
      return;
   if (want.empty())
      return;
   // Requested on every frame: the fetch retries while they decode, and for videos it keeps the
   // decode session alive so the theme keeps animating
   const ImGuiIO &io = ImGui::GetIO();
   const unsigned int decodeW = std::max(64u, UiToOutputPixels(size.x, io.DisplayFramebufferScale.x));
   const unsigned int decodeH = std::max(64u, UiToOutputPixels(size.y, io.DisplayFramebufferScale.y));
   const std::shared_ptr<Sampler> sampler = media.blur ? m_media->GetBlurred(want) : m_media->Get(want, decodeW, decodeH);
   if (sampler != nullptr)
   {
      std::filesystem::path key = want;
      if (media.blur)
         key = want.wstring() + L".blur";
      const float fade = std::clamp(static_cast<float>(FrontendTimeMs() - m_media->GetReadyTime(key)) / 300.f, 0.f, 1.f);
      if (media.fit == FrontendTheme::MediaElement::Fit::Cover)
         DrawImageCover(sampler, pos, size, fade, media.rotation, media.autoRotate);
      else if (media.fit == FrontendTheme::MediaElement::Fit::Stretch)
         DrawImageStretch(sampler, pos, size, fade, media.rotation, media.autoRotate);
      else
         DrawImage(sampler, pos, size, fade, media.rotation, media.autoRotate);
   }
}

namespace
{
   struct FrontendMarkdownContext
   {
      FrontendUI *ui;
      const TableCatalog::Entry *selected;
      const FrontendTheme::TextElement *element;
      ImFont *baseFont;
      float baseFontPx;
      ImVec4 normalColor;
      bool firstBlock = true;
   };

   ImVec4 ToImVec4(const FrontendTheme::Color &color) { return ImVec4(color[0], color[1], color[2], color[3]); }

   struct MarkdownRoleFormat
   {
      const FrontendTheme::TextStyle *style = nullptr;
      bool styled = false;
      bool boldByDefault = false;
      bool heading = false;
      bool link = false;
      int headingIndex = 0;
      float defaultScale = 1.f;
      ImVec4 defaultColor;
   };

   MarkdownRoleFormat GetMarkdownRoleFormat(const ImGui::MarkdownFormatInfo &info, const FrontendTheme::TextElement &element, const ImVec4 &normalColor)
   {
      MarkdownRoleFormat role;
      role.defaultColor = normalColor;
      switch (info.type)
      {
      case ImGui::MarkdownFormatType::EMPHASIS:
         role.styled = true;
         if (info.level == 1)
         {
            role.style = &element.emphasis;
            role.defaultColor = ImGui::GetStyle().Colors[ImGuiCol_TextDisabled];
         }
         else
         {
            role.style = &element.strong;
            role.boldByDefault = true;
         }
         break;
      case ImGui::MarkdownFormatType::HEADING:
         role.styled = true;
         role.heading = true;
         role.boldByDefault = true;
         role.headingIndex = std::clamp(info.level, 1, 3) - 1;
         role.style = &element.headings[role.headingIndex];
         role.defaultScale = role.headingIndex == 0 ? 20.f / 13.f : role.headingIndex == 1 ? 18.f / 13.f : 15.f / 13.f;
         break;
      case ImGui::MarkdownFormatType::LINK:
         role.styled = true;
         role.link = true;
         role.style = &element.link;
         role.defaultColor = ImGui::GetStyle().Colors[ImGuiCol_ButtonHovered];
         break;
      default: break;
      }
      return role;
   }

   ImVec4 GetMarkdownRoleColor(const MarkdownRoleFormat &role) { return role.style != nullptr && role.style->color.has_value() ? ToImVec4(*role.style->color) : role.defaultColor; }
}

void FrontendUI::MarkdownFormatCallback(const ImGui::MarkdownFormatInfo &info, const bool start)
{
   FrontendMarkdownContext *const context = static_cast<FrontendMarkdownContext *>(info.config != nullptr ? info.config->userData : nullptr);
   if (context == nullptr)
      return;
   const MarkdownRoleFormat role = GetMarkdownRoleFormat(info, *context->element, context->normalColor);
   if (!role.styled)
   {
      if (start)
         context->firstBlock = false;
      return;
   }

   if (start)
   {
      const bool firstBlock = context->firstBlock;
      context->firstBlock = false;
      if (role.heading && !firstBlock)
         ImGui::NewLine();

      ImFont *const inheritedFont = role.boldByDefault ? context->ui->m_liveUI.GetOverlayBoldFont() : context->baseFont;
      ImFont *const font = role.style->fontFile.empty() ? inheritedFont : context->ui->ResolveTextFont(role.style->fontFile, inheritedFont);
      const float scale = role.style->scale.value_or(role.defaultScale);
      ImGui::PushFont(font, context->baseFontPx * scale);
      ImGui::PushStyleColor(ImGuiCol_Text, GetMarkdownRoleColor(role));
      return;
   }

   const ImVec4 color = GetMarkdownRoleColor(role);
   if (role.heading)
   {
      if (role.style->separator.value_or(role.headingIndex < 2))
      {
         ImGui::PushStyleColor(ImGuiCol_Separator, color);
         ImGui::Separator();
         ImGui::PopStyleColor();
      }
      ImGui::NewLine();
   }
   if (role.link && role.style->underline.value_or(true))
      ImGui::UnderLine(color);
   ImGui::PopStyleColor();
   ImGui::PopFont();
}

ImGui::MarkdownImageData FrontendUI::MarkdownImageCallback(ImGui::MarkdownLinkCallbackData data)
{
   FrontendMarkdownContext *const context = static_cast<FrontendMarkdownContext *>(data.userData);
   if (!data.isImage || context == nullptr || context->ui == nullptr || context->ui->m_media == nullptr)
      return ImGui::MarkdownImageData {};

   const string url(data.link, data.linkLength);
   FrontendTheme::MediaElement media;
   if (url.starts_with("table-type:"s))
   {
      media.themeFile = false;
      media.source = url.substr(std::size("table-type:") - 1);
   }
   else if (url.starts_with("theme-file:"s))
   {
      media.themeFile = true;
      media.source = url.substr(std::size("theme-file:") - 1);
   }
   else
      return ImGui::MarkdownImageData {};
   if (media.source.empty())
      return ImGui::MarkdownImageData {};

   const std::filesystem::path path = ResolveMediaPath(media, context->selected, context->ui->m_themeFolder);
   if (path.empty())
      return ImGui::MarkdownImageData {};

   const float contentWidth = std::max(1.f, ImGui::GetContentRegionAvail().x);
   const ImGuiIO &io = ImGui::GetIO();
   const unsigned int decodeSize = std::max(64u, UiToOutputPixels(contentWidth, io.DisplayFramebufferScale.x));
   const std::shared_ptr<Sampler> sampler = context->ui->m_media->Get(path, decodeSize, decodeSize);
   if (sampler == nullptr || sampler->GetWidth() == 0 || sampler->GetHeight() == 0)
   {
      // Images decode asynchronously. Reserve no artificial height (their aspect ratio drives the
      // markdown flow once ready), but stay valid to avoid the markdown fallback text flashing up.
      ImGui::MarkdownImageData loading {};
      loading.isValid = true;
      loading.size = ImVec2(contentWidth, 0.f);
      loading.tint_col = ImVec4(1.f, 1.f, 1.f, 0.f);
      return loading;
   }

   // Inline theme images fit the available text width, their height following the media aspect
   // ratio and therefore pushing the subsequent markdown lines down dynamically.
   const float height = contentWidth * static_cast<float>(sampler->GetHeight()) / static_cast<float>(sampler->GetWidth());
   const float fade = std::clamp(static_cast<float>(FrontendTimeMs() - context->ui->m_media->GetReadyTime(path)) / 300.f, 0.f, 1.f);
   ImGui::MarkdownImageData imageData { true, false, sampler, ImVec2(contentWidth, height) };
   imageData.tint_col = ImVec4(1.f, 1.f, 1.f, fade);
   return imageData;
}

void FrontendUI::DrawTextElement(ThemeOutput &output, const FrontendTheme::TextElement &element, const TableCatalog::Entry *const selected, const ImVec2 &pos, const ImVec2 &size)
{
   const string text = SubstituteText(element.markdown, selected);
   const ImGuiIO &io = ImGui::GetIO();
   float scale, offsetX, offsetY;
   FrontendTheme::ComputeFit(output.canvasAspect, 1.f, static_cast<int>(io.DisplaySize.x), static_cast<int>(io.DisplaySize.y), scale, offsetX, offsetY);
   const float fontPx = std::max(8.f, (element.fontSize > 0.f ? element.fontSize : 0.03f) * scale);
   ImFont *const baseFont = ResolveTextFont(element.fontFile, ImGui::GetFont());
   const ImVec4 normalColor = element.color.has_value() ? ToImVec4(*element.color) : ImGui::GetStyle().Colors[ImGuiCol_Text];

   if (element.background.has_value() && (*element.background)[3] > 0.f)
   {
      ImDrawList *const drawList = ImGui::GetWindowDrawList();
      drawList->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), ImGui::ColorConvertFloat4ToU32(ToImVec4(*element.background)));
   }
   if (text.empty())
      return;

   // Padding is authored in canvas height fractions, like the font size, so it scales uniformly
   // with the design canvas independently of the display aspect ratio
   const float padL = element.padding[0] * scale;
   const float padT = element.padding[1] * scale;
   const float padR = element.padding[2] * scale;
   const float padB = element.padding[3] * scale;
   const ImVec2 innerPos(pos.x + padL, pos.y + padT);
   const ImVec2 innerSize(size.x - padL - padR, size.y - padT - padB);
   if (innerSize.x <= 0.f || innerSize.y <= 0.f)
      return;

   // The markdown renderer wraps inside the window content region: a transparent child sized to
   // the padded element rect constrains the layout to it (the pane background is drawn explicitly)
   ImGui::SetCursorScreenPos(innerPos);
   ImGui::PushID(&element);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
   ImGui::BeginChild("##themeText", innerSize, ImGuiChildFlags_None,
      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs);

   FrontendMarkdownContext context { this, selected, &element, baseFont, fontPx, normalColor };
   ImGui::MarkdownConfig config = m_liveUI.GetMarkdownConfig();
   config.userData = &context;
   config.formatCallback = MarkdownFormatCallback;
   config.imageCallback = MarkdownImageCallback;

   ImGui::PushFont(baseFont, fontPx);
   ImGui::PushStyleColor(ImGuiCol_Text, normalColor);
   ImGui::Markdown(text.c_str(), text.length(), config);
   ImGui::PopStyleColor();
   ImGui::PopFont();
   ImGui::EndChild();
   ImGui::PopStyleVar();
   ImGui::PopID();
}

void FrontendUI::DrawWheelElement(ThemeOutput &output, const FrontendTheme::WheelElement &element, const ImVec2 &pos, const ImVec2 &size)
{
   const ImGuiIO &io = ImGui::GetIO();
   ImDrawList *const drawList = ImGui::GetWindowDrawList();
   const float uiScale = m_liveUI.GetDPI();
   const int count = ViewCount();
   if (count == 0 || element.band.size() < 2)
      return;

   // The band control points define the wheel shape: x along the rect width, y1/y2 the lower/upper
   // edges of the band in rect relative coordinates with a bottom left origin (for a vertical wheel:
   // y along the rect height, x1/x2 the left/right edges, top left origin). The cells fit between
   // the first and last control points
   const float bandX0 = element.band.front()[0];
   const float bandX1 = element.band.back()[0];
   const float span = bandX1 - bandX0;
   if (span <= 0.f)
      return;
   const float bandCenter = (bandX0 + bandX1) * 0.5f;
   const bool vertical = element.vertical;
   const float unitsPerCell = span / static_cast<float>(element.cells);
   const float pxPerCell = unitsPerCell * (vertical ? size.y : size.x);
   float narrowestBand = FLT_MAX;
   for (const auto &point : element.band)
      if (point[2] > point[1])
         narrowestBand = std::min(narrowestBand, point[2] - point[1]);
   const bool playfieldOutput = output.display == ThemeDisplay::Playfield;
   const bool wheelInteractive = playfieldOutput && !m_liveUI.IsInGameUIOpened() && m_tableLoad == nullptr && !IsJukeboxInputSuppressed();

   if (playfieldOutput)
      m_wheelDragging = false;
   if (wheelInteractive)
   {
      // The whole screen is a drag surface for the wheel (flick scroll on touch, drag scroll
      // with a mouse). Overlappable: without it, the first submitted item under the cursor
      // wins the hover and every cell and chrome button beneath it goes dead
      ImGui::SetNextItemAllowOverlap();
      ImGui::SetCursorScreenPos(ImVec2(0.f, 0.f));
      ImGui::InvisibleButton("##wheelDrag", io.DisplaySize);
      if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.f * uiScale))
         ApplyWheelDrag(vertical ? io.MouseDelta.y : io.MouseDelta.x, pxPerCell);

      // The mouse wheel steps the selection one entry per notch, the position easing to it like
      // with keyboard navigation. Fractional trackpad deltas accumulate into steps
      if (!m_wheelDragging && ImGui::IsWindowHovered() && io.MouseWheel != 0.f)
      {
         m_wheelVel = 0.f; // A wheel scroll cancels an in-flight flick
         m_wheelWheelAccum += io.MouseWheel;
         while (m_wheelWheelAccum >= 1.f)
         {
            SetSelectedIndex((m_selected - 1 + count) % count, true);
            m_wheelWheelAccum -= 1.f;
         }
         while (m_wheelWheelAccum <= -1.f)
         {
            SetSelectedIndex((m_selected + 1) % count, true);
            m_wheelWheelAccum += 1.f;
         }
      }
   }

   const int reach = element.cells / 2 + 1;
   const int kMin = -std::min(reach, (count - 1) / 2), kMax = std::min(reach, count / 2);
   const auto [cy1, cy2] = FrontendTheme::EvalWheelBand(element, bandCenter);
   const float wheelCellHeight = (cy2 - cy1) * (vertical ? size.x : size.y);
   const bool spoked = vertical && element.rotation != 0.f;
   const float spokeStep = element.rotation * (static_cast<float>(M_PI) / 180.f);
   const ImVec2 spokePivot(pos.x + element.pivot * size.x, pos.y + bandCenter * size.y);
   const float spokeRadius = pos.x + (cy1 + cy2) * 0.5f * size.x - spokePivot.x;
   // 2x supersampled on standard density displays; on HiDPI the framebuffer scale is the binding factor
   const float wheelScale = std::max(2.f, std::max(io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y));
   const unsigned int wheelDecodeSize = std::max(64u, UiToOutputPixels(wheelCellHeight, wheelScale));
   if (!output.wheelEmptyPath.empty())
      if (const std::shared_ptr<Sampler> sampler = m_media->Get(output.wheelEmptyPath))
         output.wheelEmpty = sampler;
   drawList->PushClipRect(pos, ImVec2(pos.x + size.x, pos.y + size.y), true);
   // Unframed items sliding smoothly along the band, farthest first so the centered item draws on top
   for (int d = std::max(-kMin, kMax); d >= 0; d--)
      for (int side = 0; side < (d == 0 ? 1 : 2); side++)
      {
         const int k = side == 0 ? d : -d;
         if (k < kMin || k > kMax)
            continue;
         const int index = ((m_selected + k) % count + count) % count;
         // Fractional slot offset on the circle: the eased position may sit just below 0 when the
         // selection wraps from the first to the last entry
         const float o = fmodf(static_cast<float>(m_selected + k) - m_wheelPos + count + count * 0.5f, static_cast<float>(count)) - count * 0.5f;
         const float alpha = std::clamp(static_cast<float>(element.cells) * 0.5f + 0.1f - fabsf(o), 0.f, 1.f) // fade out at the band edges
            * std::lerp(1.f, element.unselectedAlpha, std::min(1.f, fabsf(o)));
         if (alpha <= 0.f)
            continue;
         const float xNorm = bandCenter + o * unitsPerCell;
         const auto [y1, y2] = FrontendTheme::EvalWheelBand(element, xNorm);
         if (y2 <= y1)
            continue;
         const float maxW = vertical ? (y2 - y1) * size.x : FLT_MAX;
         const float angle = spoked ? o * spokeStep : 0.f;
         // The hub may be on either side of the band (signed radius): the cell size uses its distance
         const float h = vertical ? (spoked ? fabsf(spokeRadius * spokeStep) : pxPerCell) * (y2 - y1) / narrowestBand : (y2 - y1) * size.y;
         const float cy = spoked ? spokePivot.y + spokeRadius * sinf(angle) : vertical ? pos.y + xNorm * size.y : pos.y + (1.f - (y1 + y2) * 0.5f) * size.y;
         const float cx = spoked ? spokePivot.x + spokeRadius * cosf(angle) : vertical ? pos.x + (y1 + y2) * 0.5f * size.x : pos.x + xNorm * size.x;
         const auto drawCell = [drawList, cx, cy, angle](const std::shared_ptr<Sampler> &texture, const ImVec2 &cellSize, const ImU32 color)
         {
            if (angle == 0.f)
            {
               const ImVec2 cellPos(cx - cellSize.x * 0.5f, cy - cellSize.y * 0.5f);
               drawList->AddImage(texture, cellPos, ImVec2(cellPos.x + cellSize.x, cellPos.y + cellSize.y), ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), color);
               return;
            }
            const float c = cosf(angle), sn = sinf(angle), hw = cellSize.x * 0.5f, hh = cellSize.y * 0.5f;
            const auto corner = [cx, cy, c, sn](const float x, const float y) { return ImVec2(cx + x * c - y * sn, cy + x * sn + y * c); };
            drawList->AddImageQuad(texture, corner(-hw, -hh), corner(hw, -hh), corner(hw, hh), corner(-hw, hh), ImVec2(0.f, 0.f), ImVec2(1.f, 0.f), ImVec2(1.f, 1.f), ImVec2(0.f, 1.f), color);
         };
         const auto fitCell = [h, maxW](const float aspect)
         {
            const float w = h * aspect;
            return w > maxW ? ImVec2(maxW, maxW / aspect) : ImVec2(w, h);
         };

         const TableCatalog::Entry &entry = *ViewEntry(index);
         const std::filesystem::path mediaPath = entry.HasMedia(TableCatalog::MediaType::Wheel) ? entry.GetMedia(TableCatalog::MediaType::Wheel) : std::filesystem::path {};
         const std::shared_ptr<Sampler> image = mediaPath.empty() ? nullptr : m_media->Get(mediaPath, wheelDecodeSize, wheelDecodeSize);
         // The wheel art fades in once decoded; the shared wheel-empty placeholder carries the
         // table name for media-less entries and stands in until the art is fully faded in
         const float artAlpha = image != nullptr ? std::clamp(static_cast<float>(FrontendTimeMs() - m_media->GetReadyTime(mediaPath)) / 300.f, 0.f, 1.f) : 0.f;
         ImVec2 cellSize = fitCell(1.f);
         const bool drawWheelEmpty = output.wheelEmpty != nullptr && (image == nullptr || artAlpha < 1.f);
         if (drawWheelEmpty)
         {
            cellSize = fitCell(static_cast<float>(output.wheelEmpty->GetWidth()) / static_cast<float>(output.wheelEmpty->GetHeight()));
            drawCell(output.wheelEmpty, cellSize, IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.f)));

            // Table name in the cell, word wrapped once per entry then just rescaled:
            // measuring text at an arbitrary, constantly changing font size while the wheel slides
            // continuously bakes new font variants, which stutters the navigation
            WheelTitle &wt = m_wheelTitles[entry.tablePath];
            if (wt.title != entry.title)
               wt = WheelTitle { entry.title };
            if (wt.size0 == 0.f && !entry.title.empty())
            {
               string title = entry.title;
               std::ranges::replace(title, '_', ' '); // '_' is common in table names and wraps poorly
               ImFont *const font = ImGui::GetFont();
               wt.size0 = 20.f;
               const float wrap0 = wt.size0 * (cellSize.x * 0.8f) / (cellSize.y * 0.14f);
               for (const char *p = title.c_str(), *const end = p + title.size(); p < end;)
               {
                  const char *lineEnd = font->CalcWordWrapPosition(wt.size0, p, end, wrap0);
                  while (lineEnd > p && lineEnd[-1] == ' ')
                     --lineEnd;
                  if (lineEnd <= p)
                     lineEnd = p + 1; // always progress, even for a narrow cell or unbreakable word
                  wt.lines.emplace_back(p, lineEnd);
                  p = lineEnd;
                  while (p < end && (*p == ' ' || *p == '\n'))
                     ++p;
               }

               // Ellipsize the last line when the wrapped title does not fit in the cell height
               const int maxLines = static_cast<int>(floorf(0.9f / 0.14f));
               if (static_cast<int>(wt.lines.size()) > maxLines)
               {
                  wt.lines.resize(maxLines);
                  string &last = wt.lines.back();
                  const float dotsW = font->CalcTextSizeA(wt.size0, FLT_MAX, 0, "...").x;
                  while (!last.empty() && (last.back() == ' ' || font->CalcTextSizeA(wt.size0, FLT_MAX, 0, last.c_str()).x + dotsW > wrap0))
                     last.pop_back();
                  last += "...";
               }
               wt.widths.reserve(wt.lines.size());
               for (const string &line : wt.lines)
                  wt.widths.push_back(font->CalcTextSizeA(wt.size0, FLT_MAX, 0, line.c_str()).x);
            }
            ImFont *const font = ImGui::GetFont();
            const float fontSize = std::max(8.f, roundf(cellSize.y * 0.14f)); // whole pixels bound the font bake variants
            const float titleScale = fontSize / wt.size0;
            const ImU32 col = IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.f));
            float ty = cy - wt.lines.size() * fontSize * 0.5f;
            for (size_t i = 0; i < wt.lines.size(); ++i, ty += fontSize)
               drawList->AddText(font, fontSize, ImVec2(cx - wt.widths[i] * titleScale * 0.5f, ty), col, wt.lines[i].c_str());
         }
         else if (image == nullptr)
         {
            const ImVec2 iconSize = ImGui::CalcTextSize(ICON_LC_IMAGE);
            drawList->AddText(ImVec2(cx - iconSize.x * 0.5f, cy - iconSize.y * 0.5f), IM_COL32(90, 90, 110, static_cast<int>(alpha * 200.f)), ICON_LC_IMAGE);
         }
         if (image != nullptr)
         {
            cellSize = fitCell(static_cast<float>(image->GetWidth()) / static_cast<float>(image->GetHeight()));
            drawCell(image, cellSize, IM_COL32(255, 255, 255, static_cast<int>(alpha * artAlpha * 255.f)));
         }

         ImGui::SetCursorScreenPos(ImVec2(cx - cellSize.x * 0.5f, cy - cellSize.y * 0.5f));
         ImGui::PushID(k); // Id by slot: stable and unique even when the catalog wraps
         ImGui::InvisibleButton("##cell", cellSize);
         if (wheelInteractive && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.f * uiScale))
            ApplyWheelDrag(vertical ? io.MouseDelta.y : io.MouseDelta.x, pxPerCell);
         if (wheelInteractive && ImGui::IsItemDeactivated())
         {
            const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
            if (fabsf(drag.x) < 8.f * uiScale && fabsf(drag.y) < 8.f * uiScale)
            {
               if (index == m_selected)
                  OpenActionsView();
               else
                  SetSelectedIndex(index, true);
            }
         }
         ImGui::PopID();
      }
   drawList->PopClipRect();

   // Prefetch a small margin past the visible items so scrolling feels instant
   for (int k = kMin - 3; k <= kMax + 3; k++)
   {
      if (k >= kMin && k <= kMax)
         continue; // already requested by the draw loop
      const int index = ((m_selected + k) % count + count) % count;
      const TableCatalog::Entry &e = *ViewEntry(index);
      if (e.HasMedia(TableCatalog::MediaType::Wheel) && !TableCatalog::IsVideoFile(e.GetMedia(TableCatalog::MediaType::Wheel)))
         m_media->Get(
            e.GetMedia(TableCatalog::MediaType::Wheel), wheelDecodeSize, wheelDecodeSize); // Videos open when the cell actually shows; animated images are classified by the decode worker
   }
   output.wheelKeepMin = kMin - 3;
   output.wheelKeepMax = kMax + 3;
   output.wheelDecodeSize = wheelDecodeSize;
}

void FrontendUI::KeepWheelMediaLoaded(const ThemeOutput &output)
{
   const int count = ViewCount();
   if (count == 0 || output.wheelDecodeSize == 0)
      return;
   // Still images only, at the size the wheel draws them: video and animated wheels would keep
   // their decode sessions running behind the attract medias
   const int kMin = std::max(output.wheelKeepMin, -((count - 1) / 2)), kMax = std::min(output.wheelKeepMax, count / 2);
   for (int k = kMin; k <= kMax; k++)
   {
      const TableCatalog::Entry *const e = ViewEntry(((m_selected + k) % count + count) % count);
      if (e == nullptr || !e->HasMedia(TableCatalog::MediaType::Wheel))
         continue;
      const std::filesystem::path &path = e->GetMedia(TableCatalog::MediaType::Wheel);
      if (!TableCatalog::IsVideoFile(path) && !m_media->IsVideoBacked(path))
         m_media->Get(path, output.wheelDecodeSize, output.wheelDecodeSize);
   }
}

void FrontendUI::DrawListElement(ThemeOutput &output, const size_t index, const FrontendTheme::ListElement &element, const ImVec2 &pos, const ImVec2 &size)
{
   const int count = ViewCount();
   if (count == 0)
      return;
   const ImGuiIO &io = ImGui::GetIO();
   ImDrawList *const drawList = ImGui::GetWindowDrawList();
   float scale, offsetX, offsetY;
   FrontendTheme::ComputeFit(output.canvasAspect, 1.f, static_cast<int>(io.DisplaySize.x), static_cast<int>(io.DisplaySize.y), scale, offsetX, offsetY);
   const float fontPx = std::max(8.f, (element.fontSize > 0.f ? element.fontSize : 0.03f) * scale);
   ImFont *const font = GetThemeFont(element.fontFile) != nullptr ? GetThemeFont(element.fontFile) : ImGui::GetFont();
   const float rowH = fontPx * 1.4f;
   const int visibleRows = std::max(1, static_cast<int>(floorf(size.y / rowH)));
   const float padX = 8.f * m_liveUI.GetDPI();

   // The scroll offset eases so the selection rows around the middle of the list
   float &scroll = output.listScroll[index];
   const float target = std::clamp(m_selected - (visibleRows - 1) * 0.5f, 0.f, static_cast<float>(std::max(0, count - visibleRows)));
   scroll += (target - scroll) * std::min(1.f, io.DeltaTime * 8.f);
   if (fabsf(target - scroll) < 0.02f)
      scroll = target;

   const bool interactive = output.display == ThemeDisplay::Playfield && !m_liveUI.IsInGameUIOpened() && m_tableLoad == nullptr && !IsJukeboxInputSuppressed();
   drawList->PushClipRect(pos, ImVec2(pos.x + size.x, pos.y + size.y), true);
   const int firstRow = std::max(0, static_cast<int>(floorf(scroll)));
   const int lastRow = std::min(count - 1, static_cast<int>(ceilf(scroll)) + visibleRows);
   for (int row = firstRow; row <= lastRow; row++)
   {
      const TableCatalog::Entry *const entry = ViewEntry(row);
      if (entry == nullptr)
         continue;
      const float y = pos.y + (row - scroll) * rowH;
      const bool isSelected = row == m_selected;
      if (isSelected)
         drawList->AddRectFilled(ImVec2(pos.x, y), ImVec2(pos.x + size.x, y + rowH), IM_COL32(255, 255, 255, 30), 4.f);

      // Row interaction: a click selects the row, a click on the selection opens its actions
      ImGui::SetCursorScreenPos(ImVec2(pos.x, y));
      ImGui::PushID(row);
      ImGui::InvisibleButton("##row", ImVec2(size.x, rowH));
      if (interactive && ImGui::IsItemClicked())
      {
         if (row == m_selected)
            OpenActionsView();
         else
            SetSelectedIndex(row, true);
      }
      ImGui::PopID();

      const ImU32 col = isSelected ? IM_COL32(255, 255, 255, 255) : IM_COL32(180, 180, 200, 210);
      const float textY = y + (rowH - fontPx) * 0.5f;
      drawList->PushClipRect(ImVec2(pos.x + padX, y), ImVec2(pos.x + size.x - padX, y + rowH), true);
      drawList->AddText(font, fontPx, ImVec2(pos.x + padX, textY), col, entry->title.c_str());
      drawList->PopClipRect();
   }
   drawList->PopClipRect();
}

void FrontendUI::DrawInfoBand()
{
   // The in-game UI chrome draws its own hint bar at the same place when it is open
   if (m_liveUI.IsInGameUIOpened() || HideJukeboxOverlays())
      return;
   ImDrawList *const drawList = ImGui::GetWindowDrawList();
   const ImGuiIO &io = ImGui::GetIO();

   // Contextual hints following the navigation state, drawn by the InGameUI
   // desktop renderer's shared bottom bar (same band height and chip styling)
   vector<InGameUI::DesktopHint> hints;
   if (m_player->m_pininput.AreXRControllerMappingsSuspended())
   {
      hints.push_back({ ICON_LC_GAMEPAD_2 " Controller", "point / click / drag to navigate", true });
   }
   else
   {
      hints.insert(hints.end(), { { "Flippers", "navigate" }, { "Magna", "letter" } });
      hints.insert(hints.end(), { { "Start", "table actions" }, { "Launch", "play" }, { "Esc", "quit" } });
      if (IsVRAvailable())
         hints.insert(hints.end() - 1, { "Stereo", m_player->IsVR() ? "desktop" : "VR" });
   }
   InGameUI::RenderDesktopHintBar(m_player, drawList, ImVec2(0.f, io.DisplaySize.y - InGameUI::DesktopHintBarHeight(m_player)), io.DisplaySize.x, hints);
}


string FrontendUI::FormatRunTime(const int64_t seconds)
{
   if (seconds <= 0)
      return { };
   const int64_t hours = seconds / 3600;
   const int64_t minutes = (seconds % 3600) / 60;
   if (hours > 0)
      return std::format("{}h {:02}m", hours, minutes);
   return std::format("{}m", std::max<int64_t>(minutes, 1)); // Sub-minute sessions round up to avoid "0m"
}

}
