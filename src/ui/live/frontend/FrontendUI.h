// license:GPLv3+

#pragma once

#include "core/TableCatalog.h"
#include "core/player.h"

#include "imgui/imgui.h"
#include "plugins/VPXPlugin.h"
#include "renderer/Window.h"
#include "renderer/XRHMDMonitor.h"
#include "ui/VPXFileFeedback.h"

#include "FrontendJukeboxOrder.h"
#include "FrontendMedia.h"
#include "FrontendNavView.h"
#include "FrontendTheme.h"

#include <deque>
#include <optional>

class LiveUI;

namespace ImGui
{
struct MarkdownFormatInfo;
struct MarkdownImageData;
struct MarkdownLinkCallbackData;
}

namespace VPX::InGameUI
{
class LoadingPage;
}

namespace VPX
{
class SoundPlayer;
}

namespace VPX::Frontend
{

class CatalogFolderWatcher;

// The mini frontend's main window, rendered with ImGui on top of a player session running on a
// synthetic empty table. For now it shows a text-only table wheel and a small action menu; media
// and presentation-specific layouts are layered on top in later steps.
class FrontendUI final
{
public:
   explicit FrontendUI(LiveUI &liveUI);
   ~FrontendUI();

   // Renders the frontend for the current frame (only called while a frontend session runs)
   void Update();

   // Back/escape request: closes the opened modals if any, returns true when the request was
   // consumed (a modal was open), false when the in-game UI chrome should be opened instead.
   bool OnNavigateBack();

   // Opens the in-game UI chrome on the TABLE view: the page proposing the actions
   // on the selected catalog entry (Play, Edit, media management, ...)
   void OpenActionsView();

   // Catalog actions (also the frontend's InGameUI "frontend/table" page)
   // Drops the table launch loading screen (loading page and loading input state). The screen stays up through the session
   // switch the launch triggers, and must be dropped when the new session starts: in-place switches keep the frontend alive,
   // unlike the historical recreation which dropped the loading state with the frontend and its player
   void EndTableLoading();
   void Rescan();
   // Loads the selected catalog entry's table file asynchronously, the loading screen giving
   // feedback while it parses, then requests the host to end this frontend session and start
   // a play or edit session on it.
   void LaunchSession(Player::PlayMode playMode, const std::filesystem::path &tablePath = {});
   // Starts an in-process capture session for the entry using the persisted frontend capture settings.
   bool CaptureMedia(const TableCatalog::Entry &entry, string &error, bool missingOnly = false, const std::shared_ptr<CaptureBatchState> &batchState = nullptr);

   struct MissingMediaCapturePlan
   {
      int tableCount = 0;
      int mediaCount = 0;
      int estimatedSeconds = 0;
   };
   MissingMediaCapturePlan BuildMissingMediaCapturePlan();
   bool CaptureAllMissingMedia(string &error);
   bool IsCatalogScanning() const { return m_catalogScan != nullptr; }
   static void OpenTableFile(const std::filesystem::path &tablePath) { s_openTableFile = tablePath; }
   // Restarts the frontend session on the same synthetic table with a different VR mode, to enter
   // (ForceOn) or leave (ForceOff) XR. In XR, LiveUI is submitted to the HMD as a head locked quad
   // composition layer, so the whole frontend (wheel, media, overlays) shows inside the headset
   void RestartFrontendSession(Player::VROverride vr);
   void OnFrontendSessionEntered();
   bool IsVRAvailable() const { return VPX::XR::HMDMonitor::Get().GetAvailability() == VPX::XR::HMDMonitor::Availability::Available || (m_player != nullptr && m_player->IsVR()); }
   // Jukebox wake input filtering, called by InputManager before action dispatch
   bool ConsumeJukeboxButtonInput(uint16_t deviceId, uint16_t buttonId, bool isPressed);
   bool ConsumeJukeboxAxisInput(uint16_t deviceId, uint16_t axisId, bool mappedPressed);

   bool HasSelection() const;
   const TableCatalog::Entry *GetSelected();
   void EnsureSelectedDetails();
   const TableCatalog::Entry *FindEntry(const std::filesystem::path &tablePath);
   const TableCatalog &GetCatalog() const { return m_catalog; }
   // Entries visible under the active navigation filter/sort, out of the total catalog size
   int CountVisibleEntries() const { return ViewCount(); }
   int CountCatalogEntries() const { return static_cast<int>(m_catalog.GetEntries().size()); }

private:
   void HandleInput();

   // Edge detection with key repeat for a held action, following the InGameUI navigation pattern
   bool NavTriggered(const bool pressed, uint32_t &heldSince, uint32_t &lastTrigger);

   // Jumps to the first table of the previous/next sort key group (magna buttons): letter
   // groups of the title when sorting by title, distinct key values for the other sort keys
   void JumpLetter(int dir);

   void SetSelectedIndex(int index, bool userInitiated);
   void RememberTablePath(const std::filesystem::path &tablePath);
   void PersistNavigationPosition();

   void DrawVRToggle();

   // The filtered/sorted view over the catalog: view position -> catalog index. All navigation
   // (wheel position, selection, letter jumps, jukebox) operates in view space; the catalog
   // itself stays in its raw title ordering.
   int ViewCount() const { return static_cast<int>(m_viewOrder.size()); }
   const TableCatalog::Entry *ViewEntry(int viewIndex) const;
   int ViewPositionOf(const std::filesystem::path &tablePath) const;
   // Rebuilds the view when the navigation settings changed or the catalog was mutated
   void UpdateNavView();
   // Re-resolves the selection within the view by table path (falling back to the first visible
   // entry), keeping the continuous wheel position coherent when the table stays visible.
   // Returns whether the path was found in the view.
   bool SelectPathInView(const std::filesystem::path &tablePath);
   vector<int> m_viewOrder;
   bool m_navViewDirty = true;
   int m_navFilter = -1; // Cached settings the view was built from (-1 forces the initial build)
   int m_navSort = -1;
   bool m_navSortAscending = true;
   bool m_navSortIgnoreThe = false;
   string m_navFilterValue;

   // Jukebox mode state machine and wake-only input capture
   void UpdateJukebox();
   void UpdateScreenSaver();
   void EnterJukebox();
   void ExitJukebox();
   void AdvanceJukebox();
   void NoteUserInteraction();
   bool IsMeaningfulInputHeld(bool &pointerHeld, bool &keyboardHeld) const;
   bool HideJukeboxOverlays() const;
   bool IsJukeboxInputSuppressed() const;
   void AddJukeboxCapture(uint8_t kind, uint16_t device, uint16_t control);
   void RemoveJukeboxCapture(uint8_t kind, uint16_t device, uint16_t control);
   bool HasJukeboxCapture(uint8_t kind) const;

   // Advances the continuous wheel position, independently of whether a wheel element is visible
   void AdvanceWheel(float deltaTime);
   // Applies a pointer drag delta to the wheel position and accumulates the release velocity
   void ApplyWheelDrag(float deltaX, float pxPerCell);

   // Presentation resolved from the view mode setting and the display orientation: cabinet shows
   // the playfield full window (other screens get media through the ancillary renderer), FSS/mobile
   // stacks backglass above the projected playfield, desktop keeps the three pane layout
   enum class Presentation
   {
      Desktop,
      Cabinet,
      FSS
   };
   Presentation ResolvePresentation() const;

   static string FormatRunTime(int64_t seconds);

   // Theming: when a theme is selected, each frontend output independently selects the layout
   // variant best fitting its aspect ratio and draws the elements assigned to it. When no theme
   // provides a layout, a default one matching the presentation is generated instead. Theme outputs
   // are reloaded when the theme selection/folders, the presentation or an output aspect changes
   using ThemeDisplay = FrontendTheme::Element::Display;
   struct ThemeAudioState
   {
      std::unique_ptr<VPX::SoundPlayer> player;
      std::filesystem::path path;
      bool paused = false;
      int volume = -1;
      float mainVolume = -1.f;
   };
   // Media preview panes crossfade from the currently shown image to the entry's one (kept shown
   // while the target image is still being decoded)
   struct PreviewPane
   {
      std::filesystem::path mediaPath; // Path of the media currently shown (crossfade target)
      std::shared_ptr<Sampler> current, previous; // Crossfading images
      uint32_t fadeStart = 0;
   };
   struct ThemeOutput
   {
      bool loaded = false;
      ThemeDisplay display = ThemeDisplay::Playfield;
      float targetAspect = 0.f;
      FrontendTheme::Layout layout;
      float canvasAspect = 1.f; // Design canvas aspect ratio of the loaded layout
      vector<bool> elementVisible; // Trigger driven visibility of the media elements
      vector<ThemeAudioState> elementAudio;
      vector<PreviewPane> panes;
      std::unordered_map<size_t, float> listScroll; // Scroll offset in rows of the table list elements
      std::shared_ptr<Sampler> wheelEmpty; // Placeholder drawn in wheel cells without media
      std::filesystem::path wheelEmptyPath; // Kept for the async load fade ins
      // Wheel art kept requested while attract mode hides the wheel: the slot range around the
      // selection and the decode size of the last drawn wheel (0 until the wheel is drawn)
      int wheelKeepMin = 0, wheelKeepMax = -1;
      unsigned int wheelDecodeSize = 0;
   };
   void UpdateTheme();
   ThemeOutput &GetThemeOutput(ThemeDisplay display, float targetAspect);
   void MakeDefaultLayout(ThemeOutput &output, ThemeDisplay display, float targetAspect);
   void DrawThemedLayout(const TableCatalog::Entry *selected, ThemeOutput &output);
   void DrawMediaElement(ThemeOutput &output, size_t index, const TableCatalog::Entry *selected, const ImVec2 &pos, const ImVec2 &size);
   void DrawTextElement(ThemeOutput &output, const FrontendTheme::TextElement &element, const TableCatalog::Entry *selected, const ImVec2 &pos, const ImVec2 &size);
   void DrawWheelElement(ThemeOutput &output, const FrontendTheme::WheelElement &element, const ImVec2 &pos, const ImVec2 &size);
   void KeepWheelMediaLoaded(const ThemeOutput &output);
   void DrawListElement(ThemeOutput &output, size_t index, const FrontendTheme::ListElement &element, const ImVec2 &pos, const ImVec2 &size);
   // The desktop chrome's bottom hint bar: contextual navigation hints drawn as input chips
   // followed by help text, sized and styled by the shared desktop rendering
   void DrawInfoBand();
   // Fires the navigation triggers of the media elements on a navigation event: the elements
   // listing it as a start trigger become visible and restart their playback, the ones listing
   // it as a stop trigger turn invisible (their decode sessions suspend, being no longer requested)
   void FireNavTriggers(const uint8_t trigger);
   void RestartThemeAudio(ThemeOutput &output, size_t index, const std::filesystem::path &path);
   void UpdateThemeAudio();
   // A theme font resolved from its file name, loaded once (the size is applied dynamically at
   // draw time); nullptr for the default ImGui font or a font file that failed to load
   ImFont *GetThemeFont(const string &fontFile);
   // A font reference of a text element or markdown role: a theme font file, one of the reserved
   // 'builtin:regular'/'builtin:bold' fonts, or the inherited fallback when empty
   ImFont *ResolveTextFont(const string &fontFile, ImFont *fallback);
   // Markdown formatting applying the style overrides of the text element being rendered
   static void MarkdownFormatCallback(const ImGui::MarkdownFormatInfo &info, bool start);
   // Markdown images of theme text elements, resolving table-type/theme-file image links
   static ImGui::MarkdownImageData MarkdownImageCallback(ImGui::MarkdownLinkCallbackData data);
   // Expands the table information placeholders and conditional blocks of a text element's markdown
   string SubstituteText(const string &markdown, const TableCatalog::Entry *selected) const;
   vector<FrontendTheme::Entry> m_themes;
   vector<std::filesystem::path> m_themeRoots;
   string m_themeKey;                     // Theme settings + presentation of the loaded theme
   std::filesystem::path m_themeFolder;   // Theme files are resolved inside this folder
   ImVec2 m_playfieldUISize { 0.f, 0.f }; // UI size of the playfield output (after UI rotation), from its last frame
   std::array<ThemeOutput, 4> m_themeOutputs;
   bool m_themeAudioSuspended = false;
   std::unordered_map<string, ImFont *> m_themeFonts;

   // Table name drawn over wheel placeholder cells, word wrapped once at a reference font size
   // (wrap and font scale together with the cell so the breaks stay valid), then just rescaled
   struct WheelTitle
   {
      string title;
      float size0 = 0.f;
      vector<string> lines;
      vector<float> widths; // Line widths at size0
   };
   std::unordered_map<std::filesystem::path, WheelTitle> m_wheelTitles;

   // Draws a media image inside a box, keeping its aspect ratio (letterboxed, centered) and
   // rotated by rotation degrees around the box center; autoRotate turns landscape playfield
   // media 90 degrees clockwise when the box is portrait (portrait media is left untouched)
   void DrawImage(const std::shared_ptr<Sampler> &image, const ImVec2 &boxPos, const ImVec2 &boxSize, float alpha = 1.f, float rotation = 0.f, bool autoRotate = false) const;
   // Cover fit: scales the image to fill the box, cropping the overflow. Stretch fit: fills the box without preserving its aspect.
   // autoRotate applies the playfield rotation rule (landscape media in a portrait box is turned 90 degrees clockwise)
   void DrawImageCover(const std::shared_ptr<Sampler> &image, const ImVec2 &boxPos, const ImVec2 &boxSize, float alpha = 1.f, float rotation = 0.f, bool autoRotate = false) const;
   void DrawImageStretch(const std::shared_ptr<Sampler> &image, const ImVec2 &boxPos, const ImVec2 &boxSize, float alpha = 1.f, float rotation = 0.f, bool autoRotate = false) const;
   void DrawPreviewImage(PreviewPane &pane, const std::filesystem::path &mediaPath, const string &blurredType, const TableCatalog::Entry *selected, const ImVec2 &pos, const ImVec2 &size,
      float rotation = 0.f, bool autoRotate = false, FrontendTheme::MediaElement::Fit fit = FrontendTheme::MediaElement::Fit::Contain);

   // Contributes the theme elements assigned to the backglass/score view/topper windows through
   // the plugin auxiliary renderer discovery broadcast
   void SetupAuxRenderer();
   static void OnGetAuxRenderer(const unsigned int msgId, void *userData, void *msgData);
   static int MSGPIAPI RenderAncillary(VPXRenderContext2D *ctx, void *context);
   // Builds the non interactive ImGui content of one ancillary output, inside the ancillary UI
   // context/frame owned by LiveUI. Returns false when the output has no themed content.
   bool BuildAncillaryUI(VPXWindowId window, float width, float height);
   friend class ::LiveUI;

   LiveUI &m_liveUI;
   Player *m_player = nullptr; // Resolved lazily, after g_pplayer is initialized
   std::unique_ptr<FrontendMedia> m_media; // Created lazily, once the render device exists

   // The catalog scan runs fully in the background. Path batches are published while folders are
   // enumerated, a final path update removes stale cached entries, then invalidated companion/media
   // details are published in batches. The foreground merges these updates around the stable
   // selection path instead of waiting for the scan to finish.
   struct CatalogScanUpdate
   {
      enum class Type
      {
         Upsert,
         Reconcile
      };
      Type type = Type::Upsert;
      vector<TableCatalog::Entry> entries;
   };
   struct PendingCatalogScan
   {
      TableCatalog initial;
      std::mutex updateMutex;
      std::deque<CatalogScanUpdate> updates;
      std::atomic<bool> detailsReady { false };
      std::atomic<bool> abandoned { false };
   };
   void PollCatalogScan();
   void ClearResumeTablePath();
   void LoadPersistedCatalog(bool restoreResumeSelection);
   void AdoptCatalog(TableCatalog &&catalog, bool restoreResumeSelection);
   void ApplyCatalogScanUpdate(const CatalogScanUpdate &update);
   void UpdateCatalogWatcher(const vector<std::filesystem::path> &roots);
   void PollCatalogWatcher();

   TableCatalog m_catalog;
   std::optional<std::filesystem::path> m_resumeTablePath;
   std::shared_ptr<PendingCatalogScan> m_catalogScan;
   bool m_scanned = false;
   bool m_catalogCacheLoadAttempted = false;
   std::unique_ptr<CatalogFolderWatcher> m_catalogWatcher;
   uint32_t m_catalogWatchEventSeen = 0;
   uint32_t m_catalogWatchDirtySince = 0;
   uint32_t m_catalogScanStartedAt = 0;
   int m_selected = 0;
   bool m_navigationDirty = false;
   uint32_t m_navigationSaveAt = 0;
   uint32_t m_lastWheelNavigationAt = 0;

   static constexpr uint8_t JukeboxCaptureButton = 0;
   static constexpr uint8_t JukeboxCaptureAxis = 1;
   static constexpr uint8_t JukeboxCaptureKeyboard = 2;
   static constexpr uint8_t JukeboxCapturePointer = 3;
   struct JukeboxInputSource
   {
      uint8_t kind;
      uint16_t device;
      uint16_t control;
      bool operator==(const JukeboxInputSource &) const = default;
   };
   FrontendJukeboxOrder m_jukeboxOrder;
   vector<JukeboxInputSource> m_jukeboxInputCapture;
   bool m_jukeboxActive = false;
   bool m_jukeboxSelectionDirty = false;
   bool m_jukeboxWakeThisFrame = false;
   bool m_hasInteractionTimestamp = false;
   uint32_t m_lastInteractionAt = 0;
   uint32_t m_jukeboxNextMoveAt = 0;

   // Table audio medias: the selected table's (Audio) media loops once the selection settles,
   // the (AudioLaunch) media plays once when a table is launched
   void UpdateTableAudio();
   std::unique_ptr<VPX::SoundPlayer> CreateAudioMedia(const std::filesystem::path &path) const;
   std::unique_ptr<VPX::SoundPlayer> m_tableAudio;
   std::unique_ptr<VPX::SoundPlayer> m_launchAudio;
   std::filesystem::path m_tableAudioPath;
   uint32_t m_tableAudioStartAt = 0;
   int m_tableAudioVolume = -1;
   float m_tableAudioMainVolume = -1.f;

   // XR: the OpenXR headset probe runs on the HMD monitor's worker thread (instance creation may
   // block for seconds while the runtime starts); the lease keeps it probing while this frontend
   // session is shown, the published availability gating the Enter VR action
   std::unique_ptr<VPX::XR::HMDMonitor::Lease> m_vrMonitorLease;

   uint32_t m_prevHeldSince = 0, m_prevLastTrigger = 0;
   uint32_t m_nextHeldSince = 0, m_nextLastTrigger = 0;
   bool m_confirmWasPressed = false;
   bool m_launchWasPressed = false;
   bool m_leftMagnaWasPressed = false;
   bool m_rightMagnaWasPressed = false;
   int m_wheelNavDir = 0;         // Held wheel navigation direction, 0 when none
   bool m_wheelNavResync = false;
   uint32_t m_wheelNavSince = 0;  // Hold start of the current navigation direction
   bool m_wheelDragging = false;  // A pointer drag is moving the wheel this frame (set by the drag surfaces)
   float m_wheelVel = 0.f;        // Inertial scroll speed after a flick (entries/s), decays to a cell snap
   float m_wheelWheelAccum = 0.f; // Accumulated mouse wheel delta, converted to whole selection steps
   float m_wheelPos = 0.f;        // Continuous wheel position (entry index), eased toward m_selected or scrolled on held navigation

   // An asynchronous table file load, started by a launch action and polled each frame in Update:
   // the worker thread parses the file then publishes the loaded table (null on failure) under
   // `done`; `abandoned` tells it the frontend is gone so it must release the result itself
   struct PendingTableLoad
   {
      AtomicVPXFileFeedback feedback;
      std::atomic<PinTable *> table { nullptr };
      std::atomic<bool> done { false };
      std::atomic<bool> abandoned { false };
      Player::PlayMode playMode = Player::PlayMode::Play;
      Player::VROverride vr = Player::VROverride::Auto;
      std::shared_ptr<CaptureSpec> captureSpec;
      string title;
   };
   void BeginTableLoad(const TableCatalog::Entry &entry, Player::PlayMode playMode, Player::VROverride vr, const std::shared_ptr<CaptureSpec> &captureSpec = nullptr);
   std::shared_ptr<PendingTableLoad> m_tableLoad;

   // Batch capture state survives the successive capture/frontend sessions: each capture replaces
   // its frontend, then the next frontend resumes the shared queue before showing the wheel.
   struct PendingCaptureBatch
   {
      std::shared_ptr<CaptureBatchState> state;
      vector<TableCatalog::Entry> entries;
      size_t next = 0;
   };
   void ResumeCaptureBatch();
   bool StartNextBatchCapture();
   static inline std::shared_ptr<PendingCaptureBatch> s_captureBatch;
   static inline std::filesystem::path s_openTableFile;
   // The loading screen is rendered by the frontend itself while the file parses (the in-game UI
   // chrome stays closed, it would else swallow the frontend's input)
   std::unique_ptr<InGameUI::LoadingPage> m_loadingPage;

   const MsgPluginAPI *m_msgApi = nullptr;
   uint32_t m_endpointId = 0;
   unsigned int m_auxRendererMsgId = 0, m_auxRendererChgMsgId = 0;
   bool m_auxSubscribed = false;
};

}
