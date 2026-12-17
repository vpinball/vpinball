// license:GPLv3+

#include "core/stdafx.h"

#include "InGameUI.h"
#include "ui/live/LiveUI.h"

#include "AudioSettingsPage.h"
#include "CabinetSettingsPage.h"
#include "DisplayProfileSettingsPage.h"
#include "DisplaySettingsPage.h"
#include "FrontendHomePage.h"
#include "FrontendMediaManagerPage.h"
#include "FrontendNavigationPage.h"
#include "FrontendSettingsPage.h"
#include "FrontendTableInfoPage.h"
#include "FrontendTablePage.h"
#include "GraphicSettingsPage.h"
#include "HomePage.h"
#include "InGameUIDesktopRenderer.h"
#include "InputProfilePage.h"
#include "InputSettingsPage.h"
#include "LoadingPage.h"
#include "LoggingSettingsPage.h"
#include "MiscSettingsPage.h"
#include "NudgeSettingsPage.h"
#include "PluginSettingsPage.h"
#include "PlungerSettingsPage.h"
#include "PointOfViewSettingsPage.h"
#include "StartupWizardPage.h"
#include "StereoSettingsPage.h"
#include "TableMiscPage.h"
#include "TableOptionsPage.h"
#include "TableRulesPage.h"
#include "VRSettingsPage.h"
#include "SystemInfoPage.h"
#include "parts/ball.h"


namespace VPX::InGameUI
{

InGameUI::InGameUI(LiveUI &liveUI)
   : m_player(g_pplayer)
   , m_renderer(InGameUIRenderer::Create(*this))
{
   AddPage("frontend/home"s, []() { return std::make_unique<FrontendHomePage>(); });
   AddPage("frontend/table"s, []() { return std::make_unique<FrontendTablePage>(); });
   AddPage("table/info"s, []() { return std::make_unique<FrontendTableInfoPage>(); });
   AddPage("table/media"s, []() { return std::make_unique<FrontendMediaManagerPage>(); });
   AddPage("table/navigation"s, []() { return std::make_unique<FrontendNavigationPage>(); });
   AddPage("settings/frontend"s, []() { return std::make_unique<FrontendSettingsPage>(); });
   AddPage("homepage"s, []() { return std::make_unique<HomePage>(); });
   AddPage("progress/loading"s, []() { return std::make_unique<LoadingPage>("LOADING"s); });
   AddPage("progress/preparing"s, []() { return std::make_unique<LoadingPage>("PREPARING"s); });
   AddPage("settings/audio"s, []() { return std::make_unique<AudioSettingsPage>(); });
   AddPage("settings/cabinet"s, []() { return std::make_unique<CabinetSettingsPage>(); });
   AddPage("settings/display_profiles"s, []() { return std::make_unique<DisplayProfileSettingsPage>(); });
   AddPage("settings/displays"s, []() { return std::make_unique<DisplayHomePage>(); });
   AddPage("settings/graphics"s, []() { return std::make_unique<GraphicSettingsPage>(); });
   AddPage("settings/input"s, []() { return std::make_unique<InputSettingsPage>(); });
   AddPage("settings/logging"s, []() { return std::make_unique<LoggingSettingsPage>(); });
   AddPage("settings/misc"s, []() { return std::make_unique<MiscSettingsPage>(); });
   AddPage("settings/nudge"s, []() { return std::make_unique<NudgeSettingsPage>(); });
   AddPage("settings/plunger"s, []() { return std::make_unique<PlungerSettingsPage>(); });
   AddPage("settings/pov"s, []() { return std::make_unique<PointOfViewSettingsPage>(); });
   AddPage("settings/stereo"s, []() { return std::make_unique<StereoSettingsPage>(); });
   AddPage("settings/startup_wizard"s, []() { return std::make_unique<StartupWizardPage>(); });
   AddPage("settings/vr"s, []() { return std::make_unique<VRSettingsPage>(); });
   AddPage("table/general"s, []() { return std::make_unique<TableMiscPage>(); });
   AddPage("table/options"s, []() { return std::make_unique<TableOptionsPage>(); });
   AddPage("table/rules"s, []() { return std::make_unique<TableRulesPage>(); });
   AddPage("plugins/homepage"s, []() { return std::make_unique<PluginHomePage>(); });
   AddPage("misc/systeminfo"s, []() { return std::make_unique<SystemInfoPage>(); });
}

bool InGameUI::UsesDesktopRenderer() const { return dynamic_cast<InGameUIDesktopRenderer *>(m_renderer.get()) != nullptr; }

void InGameUI::AddPage(const string &path, const std::function<std::unique_ptr<InGameUIPage>()>& pageFactory)
{
   m_pages[path] = pageFactory;
}

void InGameUI::Navigate(const string &path, bool isBack)
{
   if (!m_activePages.empty() && m_activePages.back()->IsActive())
   {
      m_activePages.back()->Close(isBack);
   }
   auto it = m_pages.find(path);
   if (it == m_pages.end())
   {
      PLOGE << "InGameUI: unknown page '" << path << '\'';
      Close();
      return;
   }
   m_activePages.push_back(it->second());
   if (m_activePages.back())
   {
      m_navigationHistory.push_back(path);
      if (m_navigationHistory.size() == 1)
         m_rootPage = m_activePages.back().get();
      m_activePages.back()->Open(isBack);
   }
   else
   {
      PLOGE << "InGameUI: Failed to create page '" << path << '\'';
      m_activePages.pop_back();
      Close();
   }
}

void InGameUI::NavigateTo(const string &path)
{
   if (m_navigationHistory.empty())
   {
      Navigate(path);
      return;
   }
   if (m_navigationHistory.back() == path)
      return;
   // Truncate the history to the target level then re-navigate so the target page is
   // instantiated; open pages below it are closed like on a backward navigation
   const bool toRoot = m_navigationHistory.front() == path;
   m_navigationHistory.resize(toRoot ? 0 : 1);
   for (const auto &page : m_activePages)
      if (page->IsActive())
         page->Close(true);
   Navigate(path, true);
}

void InGameUI::RequestRebuildAll()
{
   for (const auto &page : m_activePages)
      page->RequestRebuild();
}

void InGameUI::NavigateBack()
{
   assert(IsOpened());
   assert(!m_navigationHistory.empty());

   // The loading page is the navigation root while loading: it cannot be closed until the table is loaded
   if (m_player->m_isLoading && m_navigationHistory.size() == 1)
      return;

   m_navigationHistory.pop_back();
   if (m_navigationHistory.empty())
   {
      Close();
   }
   else
   {
      const string path = m_navigationHistory.back();
      m_navigationHistory.pop_back();
      Navigate(path, true);
   }
}

void InGameUI::Open(const string& page)
{
   assert(!IsOpened());
   Navigate(page);
   m_useFlipperNav = m_player->m_vrDevice || m_player->m_ptable->GetViewMode() == ViewSetupID::BG_FULLSCREEN;
   m_renderer->OnUIOpened();
}

void InGameUI::Close()
{
   m_navigationHistory.clear();
   if (GetActivePage())
      GetActivePage()->Close(false);
   // Closing the loading page does not end a UI session: the startup owns the play state, and no option was edited
   if (m_player->m_isLoading)
      return;
   if (!m_player->IsPlaying(false))
      m_player->SetPlayState(true);
   m_player->m_ptable->FireOptionEvent(PinTable::OptionEventType::EndOfEdit);
}

void InGameUI::Update()
{
   const uint64_t now = SDL_GetTicksNS();
   float elapsed = static_cast<float>(static_cast<double>(now - m_lastRenderNs) / 1000000000.);
   if (elapsed > 1.f)
      elapsed = 0.f;
   m_lastRenderNs = now;
   if (m_activePages.empty())
      return;

   // Remove closed pages (after closing animation), except during popup (that will get back to previous page)
   if (m_navigationHistory.empty() || !m_navigationHistory.back().starts_with("popup/"))
   {
      for (auto it = m_activePages.begin(); it != m_activePages.end();)
      {
         // A page closed before its first update (navigation straight after opening it) is kept
         // one more frame: the renderer needs one render to cache its items (sections, plugins)
         if ((*it)->IsClosed() && (*it)->WasUpdated())
         {
            if (it->get() == m_rootPage)
               m_rootPage = nullptr; // Do not keep a dangling pointer to the erased instance
            it = m_activePages.erase(it);
         }
         else
            ++it;
      }
   }

   if (const InGameUIPage *const activePage = GetActivePage(); activePage && activePage->IsActive())
   {
      // Only pause player if balls are moving to keep attract mode if possible
      if (m_player->IsPlaying(false))
      {
         if (activePage->IsPlayerPauseAllowed())
         {
            bool ballMoving = false;
            for (const auto &ball : m_player->m_vball)
            {
               if (ball->GetVelocity().LengthSquared() > 0.25f)
               {
                  ballMoving = true;
                  break;
               }
            }
            if (ballMoving)
            {
               m_player->SetPlayState(false);
            }
         }
      }
      else if (!activePage->IsPlayerPauseAllowed())
      {
         m_player->SetPlayState(true);
      }

      HandlePageInput();
   }

   // Copy list as it may be modified when the page is updated (for example when a navigation event is triggered)
   vector<InGameUIPage*> pages;
   pages.reserve(m_activePages.size());
   for (const auto &page : m_activePages)
      pages.push_back(page.get());
   // Update page models, then render them: pages declare their custom panes, the renderer lays them out
   for (const auto &page : pages)
      page->Update(elapsed);
   m_renderer->RenderPages(pages, elapsed);
}

void InGameUI::OnUIUpAction()
{
   if (ImGui::IsAnyItemActive())
      return;

   const bool wasFlipperNav = m_useFlipperNav;
   m_useFlipperNav = true;
   m_flipperNavStart = SDL_GetTicks();
   m_flipperNavRepeatCount = 0;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (m_renderer->OnUINavigatePrev(GetActivePage()))
      return;
   GetActivePage()->SelectPrevItem();
   if (!wasFlipperNav)
      GetActivePage()->SelectNextItem();
}

void InGameUI::OnUIDownAction()
{
   if (ImGui::IsAnyItemActive())
      return;

   const bool wasFlipperNav = m_useFlipperNav;
   m_useFlipperNav = true;
   m_flipperNavStart = SDL_GetTicks();
   m_flipperNavRepeatCount = 0;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (m_renderer->OnUINavigateNext(GetActivePage()))
      return;
   GetActivePage()->SelectNextItem();
   if (!wasFlipperNav)
      GetActivePage()->SelectPrevItem();
}

void InGameUI::OnUILeftAction()
{
   if (ImGui::IsAnyItemActive())
      return;

   m_useFlipperNav = true;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (!m_renderer->OnUIAdjust(GetActivePage(), -1.f, true))
      GetActivePage()->AdjustItem(-1, true);
}

void InGameUI::OnUIRightAction()
{
   if (ImGui::IsAnyItemActive())
      return;

   m_useFlipperNav = true;
   if (m_player->ShouldHideDesktopCursor())
      SDL_HideCursor();
   if (!m_renderer->OnUIAdjust(GetActivePage(), 1.f, true))
      GetActivePage()->AdjustItem(1, true);
}

void InGameUI::OnUIResetToDefaults()
{
   if (ImGui::IsAnyItemActive())
      return;

   GetActivePage()->ResetToDefaults();
}

void InGameUI::OnUICancelChanges()
{
   if (ImGui::IsAnyItemActive())
      return;

   GetActivePage()->ResetToStoredValues();
}

void InGameUI::OnUISaveChanges()
{
   if (ImGui::IsAnyItemActive())
      return;

   GetActivePage()->Save();
}

void InGameUI::OnUINavigateBack()
{
   if (ImGui::IsAnyItemActive())
      return;

   // Back is a plain navigation request: it must not engage flipper navigation by
   // itself. Renderers with multi-level focus navigation only consume it when
   // flipper navigation is already active; otherwise the history is navigated directly
   if (m_renderer->OnUINavigateBack(GetActivePage()))
   {
      if (m_player->ShouldHideDesktopCursor())
         SDL_HideCursor();
      return;
   }
   NavigateBack();
}

void InGameUI::HandlePageInput()
{
   // Disable command input while a control or the input-mapping capture owns input
   if (ImGui::IsAnyItemActive() || m_player->m_pininput.IsButtonCaptureActive())
      return;

   // If user has moved the mouse, disable command/focus navigation
   if (m_useFlipperNav && !m_player->m_vrDevice)
   {
      ImVec2 delta = m_prevMousePos - ImGui::GetMousePos();
      m_useFlipperNav &= fabs(delta.x) <= 3.f && fabs(delta.y) <= 3.f;
   }
   m_prevMousePos = ImGui::GetMousePos();

   InputManager &input = m_player->m_pininput;

   // While a VR controller points at a scrollable pane, pointer gestures
   // (wheel/drag) own its scroll position: drop focus navigation so the
   // keep-focus-visible scrolling doesn't fight them (causing a flicker)
   if (m_useFlipperNav && input.IsUIPointerScrollingActive())
      m_useFlipperNav = false;

   // Allow pages to force focus navigation (needed by anaglyph calibration)
   for (const auto &page : m_activePages)
      m_useFlipperNav |= page->IsFlipperNavNeeded();

   // Handle continuous press navigation
   const uint64_t now = SDL_GetTicks();
   const uint32_t flipperNavRepeat = m_flipperNavRepeatCount == 0 ? 500 : m_flipperNavRepeatCount == 1 ? 250 : 125;
   const bool prevPressed = input.IsPressed(input.GetUIUpActionId()) || input.IsPressed(input.GetLeftMagnaActionId());
   const bool nextPressed = input.IsPressed(input.GetUIDownActionId()) || input.IsPressed(input.GetRightMagnaActionId());
   if (m_useFlipperNav && prevPressed && (now - m_flipperNavStart) > flipperNavRepeat)
   {
      m_flipperNavStart = now;
      m_flipperNavRepeatCount++;
      if (!m_renderer->OnUINavigatePrev(GetActivePage()))
         GetActivePage()->SelectPrevItem();
   }
   else if (m_useFlipperNav && nextPressed && (now - m_flipperNavStart) > flipperNavRepeat)
   {
      m_flipperNavStart = now;
      m_flipperNavRepeatCount++;
      if (!m_renderer->OnUINavigateNext(GetActivePage()))
         GetActivePage()->SelectNextItem();
   }

   // Handle continuous press item adjustment, applying remaining adjustment on release
   const bool leftPressed = m_useFlipperNav && (input.IsPressed(input.GetUILeftActionId()) || input.IsPressed(input.GetLeftFlipperActionId()));
   const bool rightPressed = m_useFlipperNav && (input.IsPressed(input.GetUIRightActionId()) || input.IsPressed(input.GetRightFlipperActionId()));
   if (leftPressed)
   {
      if (!m_renderer->OnUIAdjust(GetActivePage(), -1.f, false))
         GetActivePage()->AdjustItem(-1, false);
   }
   else if (rightPressed)
   {
      if (!m_renderer->OnUIAdjust(GetActivePage(), 1.f, false))
         GetActivePage()->AdjustItem(1, false);
   }
   else if (m_itemAdjustWasPressed)
   {
      if (!m_renderer->OnUIReleaseAdjust(GetActivePage()))
         GetActivePage()->ReleaseAdjustedItem();
   }
   m_itemAdjustWasPressed = leftPressed || rightPressed;
}

bool InGameUI::ProposeInputLayout(const string& deviceName, const std::function<void(bool, bool)>& handler)
{
   if (IsOpened())
      return false;
   m_pages["popup/new_input_profile"s] = [deviceName, handler]() { return std::make_unique<InputProfilePage>(deviceName, handler); };
   Open("popup/new_input_profile"s);
   return true;
}

}
