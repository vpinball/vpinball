// license:GPLv3+

#include "core/stdafx.h"
#include "LoadingPage.h"

#include "core/player.h"
#include "core/VPApp.h"
#include "renderer/Texture.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/LiveUI.h"

#include <algorithm>
#include <set>

namespace VPX::InGameUI
{

namespace
{

   // Popup page proposing the different scopes for discarding the remaining texture compressions
   class SkipTextureCompressionPage final : public InGameUIPage
   {
   public:
      SkipTextureCompressionPage()
         : InGameUIPage("Skip texture compression ?"s,
              "The remaining textures will be uploaded to the GPU uncompressed, using more GPU memory.\n"
              "Texture compression can also be adjusted in the graphics settings ('Compress Textures')."s,
              SaveMode::None)
      {
      }

      bool IsPlayerPauseAllowed() const override { return false; }
      bool IsBackAllowedWhileLoading() const override { return true; }

   private:
      void BuildPage() override
      {
         AddItem(std::make_unique<InGameUIItem>("For this run only"s, "Skip compressing the remaining textures, only for this session."s,
            [this]()
            {
               m_player->m_texLoadStats.skipCompression.store(true, std::memory_order_relaxed);
               m_player->m_liveUI->m_inGameUI.NavigateBack();
            }));
         AddItem(std::make_unique<InGameUIItem>("For this table"s, "Persist a table override disabling texture compression, applying on this run and the following ones."s,
            [this]()
            {
               m_player->m_texLoadStats.skipCompression.store(true, std::memory_order_relaxed);
               if (m_player->m_ptable->IsOnDisk())
               {
                  Settings& tableSettings = g_settingsService.GetActiveSettings();
                  tableSettings.Set(Settings::m_propPlayer_CompressTextures, false, true);
                  tableSettings.Save();
               }
               else
                  m_player->m_liveUI->PushNotification("You need to save the table before saving table setting overrides"s, 5000);
               m_player->m_liveUI->m_inGameUI.NavigateBack();
            }));
         AddItem(std::make_unique<InGameUIItem>("For all tables"s, "Disable texture compression in the application settings, applying to all tables."s,
            [this]()
            {
               m_player->m_texLoadStats.skipCompression.store(true, std::memory_order_relaxed);
               Settings& appSettings = g_settingsService.GetAppSettings();
               appSettings.Set(Settings::m_propPlayer_CompressTextures, false, false);
               appSettings.Save();
               m_player->m_liveUI->m_inGameUI.NavigateBack();
            }));
      }
   };

}

namespace
{
   // The loading pages of a table load share one look: the LOADING page re-picks it, the following ones reuse it
   LoadingScreen::Look GetPageLook(const string& caption)
   {
      if (caption == "LOADING"s)
         LoadingScreen::RepickLoadLook();
      return LoadingScreen::GetLoadLook();
   }
}

LoadingPage::LoadingPage(string caption, std::function<float()> progressOverride)
   : InGameUIPage("Loading & Compressing textures..."s, ""s, SaveMode::None)
   , m_caption(std::move(caption))
   , m_progressOverride(std::move(progressOverride))
   , m_screen(GetPageLook(m_caption))
{
}

bool LoadingPage::CanSkipCompression() const
{
   const auto& stats = m_player->m_texLoadStats;
   return stats.nCompressed.load(std::memory_order_relaxed) > 0 && !stats.skipCompression.load(std::memory_order_relaxed);
}

void LoadingPage::BuildPage()
{
   if (CanSkipCompression())
      AddItem(std::make_unique<InGameUIItem>("Skip texture compression"s, "Stop compressing the remaining textures. They will be uploaded uncompressed."s, [this]() { OpenSkipOptions(); }));
}

void LoadingPage::CollectPanes(vector<InGameUIPane>& panes)
{
   InGameUIPage::CollectPanes(panes);

   InGameUIPane& pane = panes.emplace_back();
   pane.placement = InGameUIPane::Placement::Modal;
   pane.id = "loadingScreen"s;
   pane.render = [this](const ImVec4& rect) { RenderLoadingScreen(rect); };
}

void LoadingPage::OpenSkipOptions()
{
   m_player->m_liveUI->m_inGameUI.AddPage("popup/skip_texcompress"s, []() { return std::make_unique<SkipTextureCompressionPage>(); });
   m_player->m_liveUI->m_inGameUI.Navigate("popup/skip_texcompress"s);
}

void LoadingPage::RenderLoadingScreen(const ImVec4& rect)
{
   const ImVec2 origin(rect.x, rect.y);
   const ImVec2 size(rect.z, rect.w);

   ImGui::SetNextWindowPos(origin);
   ImGui::SetNextWindowSize(size);
   ImGui::Begin("##LoadingScreen", nullptr,
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus
         | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
   ImDrawList* const drawList = ImGui::GetWindowDrawList();

   // Overall progress: external loading work when provided, whole startup when covered, else texture loading progress
   const auto& stats = m_player->m_texLoadStats;
   const uint64_t totalPixels = stats.nPixelsTotal.load(std::memory_order_relaxed);
   const uint64_t donePixels = stats.nPixelsDone.load(std::memory_order_relaxed);
   const float progress = m_progressOverride ? std::clamp(m_progressOverride(), 0.f, 1.f)
      : m_player->m_isStartupLoading         ? std::clamp(m_player->GetStartupProgress(), 0.f, 1.f)
      : totalPixels > 0                      ? std::clamp(static_cast<float>(donePixels) / static_cast<float>(totalPixels), 0.f, 1.f)
                                             : 0.f;

   m_screen.Render(m_player, drawList, origin, size, progress, m_caption);

   // Bottom info bar: explains the compression process and gives access to the skip options
   const bool canSkip = CanSkipCompression();
   const string info = canSkip ? "Compressing textures (one-time operation, results are cached for future launches).\nYou can adjust compression settings by pressing any UI button."s
      : stats.skipCompression.load(std::memory_order_relaxed) ? "Loading the remaining textures with compression skipped."s
      : m_player->m_isStartupLoading                          ? m_player->m_startupLoadingPhase + "..."s
      : totalPixels > 0                                       ? "Loading table textures."s
                                                              : "Loading table."s;
   ImFont* const font = ImGui::GetFont();
   const float fontSize = ImGui::GetFontSize();
   const char* const link = canSkip ? "Options..." : nullptr;
   const float gap = link ? fontSize * 1.5f : 0.f;
   const ImVec2 infoSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, info.c_str());
   const ImVec2 linkSize = link ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, link) : ImVec2(0.f, 0.f);
   const float fitScale = std::min(1.f, size.x * 0.92f / (infoSize.x + gap + linkSize.x));
   const float drawSize = fontSize * fitScale;
   const ImVec2 infoDrawSize = infoSize * fitScale;
   const ImVec2 linkDrawSize = linkSize * fitScale;
   // The bar grows to fit the info text, which may span multiple lines
   const float infoBarH = std::max({ 30.f, size.y * 0.05f, infoDrawSize.y + drawSize });
   const ImVec2 infoBarMin(origin.x, origin.y + size.y - infoBarH);
   drawList->AddRectFilled(infoBarMin, origin + size, IM_COL32(0, 0, 0, 110));
   const float textY = infoBarMin.y + (infoBarH - infoDrawSize.y) * 0.5f;
   const float linkY = infoBarMin.y + (infoBarH - linkDrawSize.y) * 0.5f;
   float textX = origin.x + (size.x - infoDrawSize.x - gap - linkDrawSize.x) * 0.5f;
   drawList->AddText(font, drawSize, ImVec2(textX, textY), IM_COL32(140, 140, 146, 255), info.c_str());
   textX += infoDrawSize.x + gap;
   if (link)
   {
      // Only interactive while this page is the active one (the screen keeps drawing under an opened options page)
      const bool interactive = IsActive();
      ImGui::SetCursorScreenPos(ImVec2(textX, infoBarMin.y));
      ImGui::InvisibleButton("##LoadingOptions", ImVec2(linkDrawSize.x, infoBarH));
      const ImU32 linkCol = interactive && ImGui::IsItemHovered() ? IM_COL32(235, 235, 240, 255) : IM_COL32(190, 190, 198, 255);
      drawList->AddText(font, drawSize, ImVec2(textX, linkY), linkCol, link);
      drawList->AddLine(ImVec2(textX, linkY + drawSize + 1.f), ImVec2(textX + linkDrawSize.x, linkY + drawSize + 1.f), linkCol);
      if (interactive && ImGui::IsItemClicked())
         OpenSkipOptions();
   }

   ImGui::End();
}
}
