// license:GPLv3+

#include "core/stdafx.h"
#include "PointOfViewSettingsPage.h"

#include "core/player.h"
#include "core/TableDB.h"
#include "parts/pintable.h"
#include "renderer/Renderer.h"
#include "ui/live/LiveUI.h"

#include <regex>

namespace VPX::InGameUI
{

PointOfViewSettingsPage::PointOfViewSettingsPage()
   : InGameUIPage("Point of View Table Override"s, "Point of view's settings page:\nOptions to override the table's rendering's point of view"s, SaveMode::Table)
{
}

ViewSetup& PointOfViewSettingsPage::GetCurrentViewSetup() const { return m_player->m_ptable->GetViewSetup(); }

void PointOfViewSettingsPage::Open(bool isBackwardAnimation)
{
   assert(!m_opened);
   InGameUIPage::Open(isBackwardAnimation);
   m_opened = true;
   m_staticPrepassDisabled = false;
   const PinTable* const table = m_player->m_ptable;
   ViewSetupID vsId = table->GetViewMode();
   m_initialViewSetup = table->GetViewSetup();
   const Settings& settings = GetSettings();
   m_playerPos.x = settings.GetPlayer_ScreenPlayerX();
   m_playerPos.y = settings.GetPlayer_ScreenPlayerY();
   m_playerPos.z = settings.GetPlayer_ScreenPlayerZ();
   m_pendingAutoFitMode = settings.GetPlayer_CabinetAutofitMode();
   m_pendingAutoFitPos = settings.GetPlayer_CabinetAutofitPos();
   UpdateDefaults();
}

void PointOfViewSettingsPage::Close(bool isBackwardAnimation)
{
   assert(m_opened);
   InGameUIPage::Close(isBackwardAnimation);
   m_opened = false;
   if (m_staticPrepassDisabled)
      m_player->m_renderer->DisableStaticPrePass(false);
}

bool PointOfViewSettingsPage::IsPovEditAction() const
{
   // POV edit playtests from the editor run on a live copy of the edited table: only standalone sessions
   // (PovEdit command line action) are meant to close the application once the user is done
   return m_player->m_playMode == Player::PlayMode::EditPOV && m_player->m_ptable->m_liveBaseTable == nullptr;
}

void PointOfViewSettingsPage::Save()
{
   InGameUIPage::Save();

   if (IsPovEditAction())
      m_player->SetCloseState(Player::CS_CLOSE_APP);
}

void PointOfViewSettingsPage::ResetToStoredValues()
{
   InGameUIPage::ResetToStoredValues();

   UpdateDefaults();
   RequestRebuild();

   if (IsPovEditAction())
      m_player->SetCloseState(Player::CS_CLOSE_APP);
}

void PointOfViewSettingsPage::ResetToDefaults()
{
   InGameUIPage::ResetToDefaults();

   if (ViewSetup& viewSetup = GetCurrentViewSetup(); viewSetup.mMode == ViewLayoutMode::Window)
   {
      const PinTable* table = m_player->m_ptable;
      const float screenInclination = table->GetSettings().GetPlayer_ScreenInclination();
      viewSetup.SetViewPosFromPlayerPosition(table, m_playerPos, screenInclination);
   }
   OnPointOfViewChanged();
   UpdateDefaults();
   RequestRebuild();
}

void PointOfViewSettingsPage::OnPointOfViewChanged()
{
   assert(m_opened);
   if (!m_staticPrepassDisabled)
   {
      m_player->m_renderer->DisableStaticPrePass(true);
      m_staticPrepassDisabled = true;
   }
   m_player->m_renderer->InvalidateLayout();
}

VPX::Properties::PropertyRegistry::PropId PointOfViewSettingsPage::SelectProp(
   VPX::Properties::PropertyRegistry::PropId dt, VPX::Properties::PropertyRegistry::PropId fss, VPX::Properties::PropertyRegistry::PropId cab) const
{
   switch (m_player->m_ptable->GetViewMode())
   {
   case ViewSetupID::Desktop: return dt;
   case ViewSetupID::FullSingleScreen: return fss;
   case ViewSetupID::Cabinet: return cab;
   default: assert(false); return dt;
   }
}

void PointOfViewSettingsPage::UpdateDefaults()
{
   ViewSetup defViewSetup;
   if (m_player->m_ptable->GetViewMode() == ViewSetupID::Cabinet)
   { // Cabinet mode
      const Settings& settings = GetSettings();
      const float screenWidth = settings.GetPlayer_ScreenWidth();
      const float screenHeight = settings.GetPlayer_ScreenHeight();
      if (screenWidth <= 1.f || screenHeight <= 1.f)
      {
         AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "You must setup your screen size before using Window mode"s));
         AddItem(std::make_unique<InGameUIItem>("Cabinet Settings"s, ""s, "settings/cabinet"s));
         return;
      }
      const bool isFitted = (m_player->m_ptable->GetViewSetup().mViewHOfs == 0.f) && (m_player->m_ptable->GetViewSetup().mSceneScaleY == m_player->m_ptable->GetViewSetup().mSceneScaleX);
      defViewSetup.SetWindowAutofit(m_player->m_ptable, m_playerPos, m_player->m_renderer->GetDisplayAspectRatio(), m_pendingAutoFitPos, isFitted,
         [this](const string& info) { m_glassNotifId = m_player->m_liveUI->PushNotification(info, 10000, m_glassNotifId); });
   }
   else if (const bool portrait = m_player->m_playfieldWnd->GetWidth() < m_player->m_playfieldWnd->GetHeight(); m_player->m_ptable->GetViewMode() == ViewSetupID::Desktop && !portrait)
   { // Desktop
      const Settings& settings = GetSettings();
      defViewSetup.mMode = static_cast<ViewLayoutMode>(settings.GetDefaultCamera_DesktopMode());
      defViewSetup.mViewX = CMTOVPU(settings.GetDefaultCamera_DesktopCamX());
      defViewSetup.mViewY = CMTOVPU(settings.GetDefaultCamera_DesktopCamY());
      defViewSetup.mViewZ = CMTOVPU(settings.GetDefaultCamera_DesktopCamZ());
      defViewSetup.mSceneScaleX = settings.GetDefaultCamera_DesktopScaleX();
      defViewSetup.mSceneScaleY = settings.GetDefaultCamera_DesktopScaleY();
      defViewSetup.mSceneScaleZ = settings.GetDefaultCamera_DesktopScaleZ();
      defViewSetup.mFOV = settings.GetDefaultCamera_DesktopFov();
      defViewSetup.mLookAt = settings.GetDefaultCamera_DesktopLookAt();
      defViewSetup.mViewVOfs = settings.GetDefaultCamera_DesktopViewVOfs();
   }
   else if (m_player->m_ptable->GetViewMode() == ViewSetupID::Desktop || m_player->m_ptable->GetViewMode() == ViewSetupID::FullSingleScreen)
   { // FSS
      const Settings& settings = GetSettings();
      defViewSetup.mMode = static_cast<ViewLayoutMode>(settings.GetDefaultCamera_FSSMode());
      defViewSetup.mViewX = CMTOVPU(settings.GetDefaultCamera_FSSCamX());
      defViewSetup.mViewY = CMTOVPU(settings.GetDefaultCamera_FSSCamY());
      defViewSetup.mViewZ = CMTOVPU(settings.GetDefaultCamera_FSSCamZ());
      defViewSetup.mSceneScaleX = settings.GetDefaultCamera_FSSScaleX();
      defViewSetup.mSceneScaleY = settings.GetDefaultCamera_FSSScaleY();
      defViewSetup.mSceneScaleZ = settings.GetDefaultCamera_FSSScaleZ();
      defViewSetup.mFOV = settings.GetDefaultCamera_FSSFov();
      defViewSetup.mLookAt = settings.GetDefaultCamera_FSSLookAt();
      defViewSetup.mViewVOfs = settings.GetDefaultCamera_FSSViewVOfs();
   }

   // Update defaults
   auto setEnumDef = [this](VPX::Properties::PropertyRegistry::PropId dt, VPX::Properties::PropertyRegistry::PropId fss, VPX::Properties::PropertyRegistry::PropId cab, int def)
   { Settings::GetRegistry().Register(Settings::GetRegistry().GetEnumProperty(SelectProp(dt, fss, cab))->WithDefault(def)); };
   auto setFloatDef = [this](VPX::Properties::PropertyRegistry::PropId dt, VPX::Properties::PropertyRegistry::PropId fss, VPX::Properties::PropertyRegistry::PropId cab, float def)
   { Settings::GetRegistry().Register(Settings::GetRegistry().GetFloatProperty(SelectProp(dt, fss, cab))->WithDefault(def)); };
   setEnumDef(Settings::m_propTableOverride_ViewDTMode, Settings::m_propTableOverride_ViewFSSMode, Settings::m_propTableOverride_ViewCabMode, static_cast<int>(defViewSetup.mMode));
   setFloatDef(Settings::m_propTableOverride_ViewDTLookAt, Settings::m_propTableOverride_ViewFSSLookAt, Settings::m_propTableOverride_ViewCabLookAt, defViewSetup.mLookAt);
   setFloatDef(Settings::m_propTableOverride_ViewDTFOV, Settings::m_propTableOverride_ViewFSSFOV, Settings::m_propTableOverride_ViewCabFOV, defViewSetup.mFOV);
   setFloatDef(Settings::m_propTableOverride_ViewDTLayback, Settings::m_propTableOverride_ViewFSSLayback, Settings::m_propTableOverride_ViewCabLayback, defViewSetup.mLayback);
   setFloatDef(Settings::m_propTableOverride_ViewDTScaleX, Settings::m_propTableOverride_ViewFSSScaleX, Settings::m_propTableOverride_ViewCabScaleX, defViewSetup.mSceneScaleX);
   setFloatDef(Settings::m_propTableOverride_ViewDTScaleY, Settings::m_propTableOverride_ViewFSSScaleY, Settings::m_propTableOverride_ViewCabScaleY, defViewSetup.mSceneScaleY);
   setFloatDef(Settings::m_propTableOverride_ViewDTScaleZ, Settings::m_propTableOverride_ViewFSSScaleZ, Settings::m_propTableOverride_ViewCabScaleZ, defViewSetup.mSceneScaleZ);
   setFloatDef(Settings::m_propTableOverride_ViewDTPlayerX, Settings::m_propTableOverride_ViewFSSPlayerX, Settings::m_propTableOverride_ViewCabPlayerX, defViewSetup.mViewX);
   setFloatDef(Settings::m_propTableOverride_ViewDTPlayerY, Settings::m_propTableOverride_ViewFSSPlayerY, Settings::m_propTableOverride_ViewCabPlayerY, defViewSetup.mViewY);
   setFloatDef(Settings::m_propTableOverride_ViewDTPlayerZ, Settings::m_propTableOverride_ViewFSSPlayerZ, Settings::m_propTableOverride_ViewCabPlayerZ, defViewSetup.mViewZ);
   setFloatDef(Settings::m_propTableOverride_ViewDTHOfs, Settings::m_propTableOverride_ViewFSSHOfs, Settings::m_propTableOverride_ViewCabHOfs, defViewSetup.mViewHOfs);
   setFloatDef(Settings::m_propTableOverride_ViewDTVOfs, Settings::m_propTableOverride_ViewFSSVOfs, Settings::m_propTableOverride_ViewCabVOfs, defViewSetup.mViewVOfs);
   setFloatDef(Settings::m_propTableOverride_ViewDTWindowBot, Settings::m_propTableOverride_ViewFSSWindowBot, Settings::m_propTableOverride_ViewCabWindowBot, defViewSetup.mWindowBottomZOfs);
   setFloatDef(Settings::m_propTableOverride_ViewDTWindowTop, Settings::m_propTableOverride_ViewFSSWindowTop, Settings::m_propTableOverride_ViewCabWindowTop, defViewSetup.mWindowTopZOfs);
   setFloatDef(Settings::m_propTableOverride_ViewDTRotation, Settings::m_propTableOverride_ViewFSSRotation, Settings::m_propTableOverride_ViewCabRotation, defViewSetup.mViewportRotation);
}

void PointOfViewSettingsPage::BuildPage()
{
   assert(m_opened);
   const PinTable* table = m_player->m_ptable;

   ViewSetupID vsId = table->GetViewMode();
   const ViewSetup& viewSetup = table->GetViewSetup();
   //const bool isLegacy = viewSetup.mMode == ViewLayoutMode::Legacy;
   const string keyPrefix = vsId == ViewSetupID::Desktop ? "ViewDT"s : vsId == ViewSetupID::FullSingleScreen ? "ViewFSS"s : "ViewCab"s;

   auto viewMode = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTMode, Settings::m_propTableOverride_ViewFSSMode, Settings::m_propTableOverride_ViewCabMode),
      [this]() { return static_cast<int>(GetCurrentViewSetup().mMode); },
      [this](int, int v)
      {
         GetCurrentViewSetup().mMode = static_cast<ViewLayoutMode>(v);
         OnPointOfViewChanged();
         UpdateDefaults();
         RequestRebuild();
      });

   auto lookAt = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTLookAt, Settings::m_propTableOverride_ViewFSSLookAt, Settings::m_propTableOverride_ViewCabLookAt), 1.f, "%4.1f %%"s,
      [this]() { return GetCurrentViewSetup().mLookAt; },
      [this](float, float v)
      {
         GetCurrentViewSetup().mLookAt = v;
         OnPointOfViewChanged();
      });

   auto fov = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTFOV, Settings::m_propTableOverride_ViewFSSFOV, Settings::m_propTableOverride_ViewCabFOV), 1.f, "%4.1f deg"s, //
      [this]() { return GetCurrentViewSetup().mFOV; }, //
      [this](float, float v)
      {
         GetCurrentViewSetup().mFOV = v;
         OnPointOfViewChanged();
         RequestRebuild();
      });

   auto layback = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTLayback, Settings::m_propTableOverride_ViewFSSLayback, Settings::m_propTableOverride_ViewCabLayback), 1.f, "%4.1f  "s,
      [this]() { return GetCurrentViewSetup().mLayback; },
      [this](float, float v)
      {
         GetCurrentViewSetup().mLayback = v;
         OnPointOfViewChanged();
         RequestRebuild();
      });

   auto lockScale = std::make_unique<InGameUIItem>(
      VPX::Properties::BoolPropertyDef(""s, ""s, "Lock XYZ Scale"s, "Scale all axis homogeneously (recommended)"s, false, true), //
      [this]() { return m_lockScale; }, //
      [this](const Settings&) { return m_lockScale; }, //
      [this](bool v) { m_lockScale = v; }, [](Settings&) { /* UI state, not persisted */ }, //
      [](bool, const Settings&, bool) { /* UI state, not persisted */ });
   lockScale->m_excludeFromDefault = true;

   const float zoomDisplayScale = 100.f / viewSetup.GetRealToVirtualScale(table);
   auto xScale = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTScaleX, Settings::m_propTableOverride_ViewFSSScaleX, Settings::m_propTableOverride_ViewCabScaleX), zoomDisplayScale, "%4.1f %%"s,
      [this]() { return GetCurrentViewSetup().mSceneScaleX; },
      [this](float prev, float v)
      {
         ViewSetup& vs = GetCurrentViewSetup();
         vs.mSceneScaleX = v;
         if (m_lockScale && !IsResetting())
         {
            vs.mSceneScaleY = clamp(vs.mSceneScaleY + (v - prev), 0.5f, 1.5f);
            vs.mSceneScaleZ = clamp(vs.mSceneScaleZ + (v - prev), 0.5f, 1.5f);
         }
         OnPointOfViewChanged();
         RequestRebuild();
      });
   auto yScale = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTScaleY, Settings::m_propTableOverride_ViewFSSScaleY, Settings::m_propTableOverride_ViewCabScaleY), zoomDisplayScale, "%4.1f %%"s,
      [this]() { return GetCurrentViewSetup().mSceneScaleY; },
      [this](float prev, float v)
      {
         ViewSetup& vs = GetCurrentViewSetup();
         vs.mSceneScaleY = v;
         if (m_lockScale && !IsResetting())
         {
            vs.mSceneScaleX = clamp(vs.mSceneScaleX + (v - prev), 0.5f, 1.5f);
            vs.mSceneScaleZ = clamp(vs.mSceneScaleZ + (v - prev), 0.5f, 1.5f);
         }
         OnPointOfViewChanged();
         RequestRebuild();
      });
   auto zScale = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTScaleZ, Settings::m_propTableOverride_ViewFSSScaleZ, Settings::m_propTableOverride_ViewCabScaleZ), zoomDisplayScale, "%4.1f %%"s,
      [this]() { return GetCurrentViewSetup().mSceneScaleZ; },
      [this](float prev, float v)
      {
         ViewSetup& vs = GetCurrentViewSetup();
         vs.mSceneScaleZ = v;
         if (m_lockScale && !IsResetting())
         {
            vs.mSceneScaleX = clamp(vs.mSceneScaleX + (v - prev), 0.5f, 1.5f);
            vs.mSceneScaleY = clamp(vs.mSceneScaleY + (v - prev), 0.5f, 1.5f);
         }
         OnPointOfViewChanged();
         RequestRebuild();
      });

   auto playerX = std::make_unique<InGameUIItem>(
      Settings::m_propPlayer_ScreenPlayerX, 1.f, "%4.1f cm"s, //
      [this]() { return m_playerPos.x; },
      [this](float, float v)
      {
         m_playerPos.x = v;
         const float screenInclination = g_settingsService.GetActiveSettings().GetPlayer_ScreenInclination();
         GetCurrentViewSetup().SetViewPosFromPlayerPosition(m_player->m_ptable, m_playerPos, screenInclination);
         OnPointOfViewChanged();
         RequestRebuild();
      });
   playerX->m_excludeFromDefault = true;

   auto playerY = std::make_unique<InGameUIItem>(
      Settings::m_propPlayer_ScreenPlayerY, 1.f, "%4.1f cm"s, //
      [this]() { return m_playerPos.y; },
      [this](float, float v)
      {
         m_playerPos.y = v;
         const float screenInclination = g_settingsService.GetActiveSettings().GetPlayer_ScreenInclination();
         GetCurrentViewSetup().SetViewPosFromPlayerPosition(m_player->m_ptable, m_playerPos, screenInclination);
         OnPointOfViewChanged();
         RequestRebuild();
      });
   playerY->m_excludeFromDefault = true;

   auto playerZ = std::make_unique<InGameUIItem>(
      Settings::m_propPlayer_ScreenPlayerZ, 1.f, "%4.1f cm"s, //
      [this]() { return m_playerPos.z; },
      [this](float, float v)
      {
         m_playerPos.z = v;
         const float screenInclination = g_settingsService.GetActiveSettings().GetPlayer_ScreenInclination();
         GetCurrentViewSetup().SetViewPosFromPlayerPosition(m_player->m_ptable, m_playerPos, screenInclination);
         OnPointOfViewChanged();
         RequestRebuild();
      });
   playerZ->m_excludeFromDefault = true;

   auto viewX = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTPlayerX, Settings::m_propTableOverride_ViewFSSPlayerX, Settings::m_propTableOverride_ViewCabPlayerX), VPUTOCM(1.f), "%4.1f cm"s, //
      [this]() { return GetCurrentViewSetup().mViewX; },
      [this](float, float v)
      {
         GetCurrentViewSetup().mViewX = v;
         OnPointOfViewChanged();
         RequestRebuild();
      });

   auto viewY = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTPlayerY, Settings::m_propTableOverride_ViewFSSPlayerY, Settings::m_propTableOverride_ViewCabPlayerY), VPUTOCM(1.f), "%4.1f cm"s, //
      [this]() { return GetCurrentViewSetup().mViewY; },
      [this](float, float v)
      {
         GetCurrentViewSetup().mViewY = v;
         OnPointOfViewChanged();
         RequestRebuild();
      });

   auto viewZ = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTPlayerZ, Settings::m_propTableOverride_ViewFSSPlayerZ, Settings::m_propTableOverride_ViewCabPlayerZ), VPUTOCM(1.f), "%4.1f cm"s, //
      [this]() { return GetCurrentViewSetup().mViewZ; },
      [this](float, float v)
      {
         GetCurrentViewSetup().mViewZ = v;
         OnPointOfViewChanged();
         RequestRebuild();
      });

   auto hOfs = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTHOfs, Settings::m_propTableOverride_ViewFSSHOfs, Settings::m_propTableOverride_ViewCabHOfs), 1.f, "%4.1f cm"s, //
      [this]() { return GetCurrentViewSetup().mViewHOfs; },
      [this](float, float v)
      {
         GetCurrentViewSetup().mViewHOfs = v;
         OnPointOfViewChanged();
         RequestRebuild();
      });

   auto vOfs = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTVOfs, Settings::m_propTableOverride_ViewFSSVOfs, Settings::m_propTableOverride_ViewCabVOfs), 1.f, "%4.1f cm"s, //
      [this]() { return GetCurrentViewSetup().mViewVOfs; },
      [this](float, float v)
      {
         GetCurrentViewSetup().mViewVOfs = v;
         OnPointOfViewChanged();
         RequestRebuild();
      });

   auto wndTopZ = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTWindowTop, Settings::m_propTableOverride_ViewFSSWindowTop, Settings::m_propTableOverride_ViewCabWindowTop), VPUTOCM(1.f), "%4.1f cm"s, //
      [this]() { return GetCurrentViewSetup().mWindowTopZOfs; },
      [this](float, float v)
      {
         GetCurrentViewSetup().mWindowTopZOfs = v;
         const float screenInclination = g_settingsService.GetActiveSettings().GetPlayer_ScreenInclination();
         m_player->m_ptable->GetViewSetup().SetViewPosFromPlayerPosition(m_player->m_ptable, m_playerPos, screenInclination);
         OnPointOfViewChanged();
         RequestRebuild(); // As it changes the real to virtual world scale
      });

   auto wndBotZ = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTWindowBot, Settings::m_propTableOverride_ViewFSSWindowBot, Settings::m_propTableOverride_ViewCabWindowBot), VPUTOCM(1.f), "%4.1f cm"s, //
      [this]() { return GetCurrentViewSetup().mWindowBottomZOfs; },
      [this](float, float v)
      {
         GetCurrentViewSetup().mWindowBottomZOfs = v;
         const float screenInclination = g_settingsService.GetActiveSettings().GetPlayer_ScreenInclination();
         m_player->m_ptable->GetViewSetup().SetViewPosFromPlayerPosition(m_player->m_ptable, m_playerPos, screenInclination);
         OnPointOfViewChanged();
         RequestRebuild(); // As it changes the real to virtual world scale
      });

   auto vpRotation = std::make_unique<InGameUIItem>(
      SelectProp(Settings::m_propTableOverride_ViewDTRotation, Settings::m_propTableOverride_ViewFSSRotation, Settings::m_propTableOverride_ViewCabRotation), 1.f, "%3.0f deg"s, //
      [this]() { return GetCurrentViewSetup().mViewportRotation; }, //
      [this](float, float v)
      {
         GetCurrentViewSetup().mViewportRotation = ViewSetup::NormalizeViewportRotation(v);
         OnPointOfViewChanged();
         RequestRebuild();
      });

   AddItem(std::move(viewMode));
   switch (viewSetup.mMode)
   {
   case ViewLayoutMode::Legacy:
      AddItem(std::move(lookAt)); // Actually inclination
      AddItem(std::move(fov));
      AddItem(std::move(layback));
      AddItem(std::move(lockScale));
      AddItem(std::move(xScale));
      AddItem(std::move(yScale));
      AddItem(std::move(zScale));
      AddItem(std::move(viewX));
      AddItem(std::move(viewY));
      AddItem(std::move(viewZ));
      AddItem(std::move(vpRotation));
      break;

   case ViewLayoutMode::Camera:
      AddItem(std::move(fov));
      AddItem(std::move(hOfs));
      AddItem(std::move(vOfs));
      AddItem(std::move(lockScale));
      AddItem(std::move(xScale));
      AddItem(std::move(yScale));
      AddItem(std::move(zScale));
      AddItem(std::move(lookAt));
      AddItem(std::move(viewX));
      AddItem(std::move(viewY));
      AddItem(std::move(viewZ));
      AddItem(std::move(vpRotation));
      break;

   case ViewLayoutMode::Window:
      AddItem(std::make_unique<InGameUIItem>(
         Settings::m_propPlayer_CabinetAutofitMode, //
         [this]() { return m_pendingAutoFitMode; }, // Live
         [this](int, int v)
         {
            m_pendingAutoFitMode = v;
            if (m_player->PerformAutoFit(m_pendingAutoFitMode, m_pendingAutoFitPos))
               OnPointOfViewChanged();
            RequestRebuild();
         }));
      if (m_pendingAutoFitMode == 0)
      {
         AddItem(std::move(hOfs));
         AddItem(std::move(vOfs));
         AddItem(std::move(lockScale));
         AddItem(std::move(xScale));
         AddItem(std::move(yScale));
         AddItem(std::move(wndTopZ));
         AddItem(std::move(wndBotZ));
         AddItem(std::move(vpRotation));
         AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header, "Global cabinet options"s));
         AddItem(std::move(playerX));
         AddItem(std::move(playerY));
         AddItem(std::move(playerZ));
      }
      else if (m_pendingAutoFitMode == 1)
      {
         AddItem(std::make_unique<InGameUIItem>(
            Settings::m_propPlayer_CabinetAutofitPos, 100.f, "%4.1f %%"s, //
            [this]() { return m_pendingAutoFitPos; },
            [this](float, float v)
            {
               m_pendingAutoFitPos = v;
               if (m_player->PerformAutoFit(m_pendingAutoFitMode, m_pendingAutoFitPos))
                  OnPointOfViewChanged();
            }));
      }
      break;
   }
}

void PointOfViewSettingsPage::Update(float elapsedS)
{
   InGameUIPage::Update(elapsedS);

   if ((m_player->m_ptable->GetViewMode() == ViewSetupID::Cabinet) && (m_player->m_ptable->GetViewSetup().mMode == ViewLayoutMode::Window))
   {
      const float screenInclination = g_settingsService.GetActiveSettings().GetPlayer_ScreenInclination();
      m_playerPos = m_player->m_ptable->GetViewSetup().GetPlayerPositionFromViewPos(m_player->m_ptable, screenInclination);
   }
}

void PointOfViewSettingsPage::CollectPanes(vector<InGameUIPane>& panes)
{
   InGameUIPage::CollectPanes(panes);

   if ((m_player->m_ptable->GetViewMode() == ViewSetupID::Cabinet) && (m_player->m_ptable->GetViewSetup().mMode == ViewLayoutMode::Window))
   {
      InGameUIPane pane;
      pane.id = "cabinet"s;
      pane.measure = [](float availW, float availH)
      {
         const float spacing = ImGui::GetStyle().ItemSpacing.y;
         return ImVec2(availW, min(availW, availH - spacing));
      };
      // CabinetRender expects its rect as (x, bottomY, w, h)
      pane.render = [this](const ImVec4& rect) { m_cabinetRender.Render(ImVec4(rect.x, rect.y + rect.w, rect.z, rect.w), m_player->m_ptable, m_playerPos); };
      panes.push_back(std::move(pane));
   }
}
}
