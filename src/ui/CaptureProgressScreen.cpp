// license:GPLv3+

#include "core/stdafx.h"
#include "CaptureProgressScreen.h"

#include "core/player.h"
#include "core/VPApp.h"
#include "input/InputAction.h"
#include "renderer/RenderDevice.h"
#include "renderer/Renderer.h"
#include "renderer/RenderTarget.h"
#include "renderer/Sampler.h"
#include "renderer/Texture.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/ingameui/InGameUIWidgets.h"
#include "ui/live/LiveUI.h"

#include <algorithm>

namespace
{

string GetPhaseCaption(const string& phase)
{
   if (phase == "warmup"s)
      return "WARMING UP"s;
   if (phase == "capture"s)
      return "CAPTURING"s;
   if (phase == "encode"s)
      return "ENCODING"s;
   if (phase == "preparing"s)
      return "PREPARING CAPTURE"s;
   return upperCase(phase);
}

string FormatBatchDuration(int seconds)
{
   if (seconds < 60)
      return "less than 1 minute"s;
   const int minutes = (seconds + 30) / 60;
   if (minutes < 60)
      return std::format("{} minute{}", minutes, minutes == 1 ? "" : "s");
   return std::format("{} h {:02d} min", minutes / 60, minutes % 60);
}

const char* GetPreviewLabel(CaptureSpec::DisplayId display)
{
   switch (display)
   {
   case CaptureSpec::DisplayId::Playfield: return "PLAYFIELD";
   case CaptureSpec::DisplayId::Backglass: return "BACKGLASS";
   case CaptureSpec::DisplayId::ScoreView: return "SCORE VIEW";
   case CaptureSpec::DisplayId::Topper: return "TOPPER";
   }
   return "";
}

}

CaptureProgressScreen::CaptureProgressScreen(Player* player)
   : m_player(player)
   , m_screen(LoadingScreen::PickRandomLook())
{
}

void CaptureProgressScreen::SetProgress(const string& phase, const float progress)
{
   std::lock_guard lock(m_progressMutex);
   m_phase = phase;
   m_progress = std::clamp(progress, 0.f, 1.f);
}

void CaptureProgressScreen::SetPreview(const CaptureSpec::DisplayId display, const int width, const int height, RenderTarget* const target)
{
   const size_t index = GetPreviewIndex(display);
   if (index >= m_previews.size())
      return;
   m_previews[index].enabled = true;
   m_previews[index].width = width;
   m_previews[index].height = height;
   m_previews[index].target = target;
}

void CaptureProgressScreen::ClearPreview(const CaptureSpec::DisplayId display)
{
   const size_t index = GetPreviewIndex(display);
   if (index < m_previews.size())
      m_previews[index] = Preview();
}

void CaptureProgressScreen::RenderPreviews(ImDrawList* const drawList, const ImVec2& areaMin, const ImVec2& areaMax)
{
   static constexpr CaptureSpec::DisplayId layout[] = {
      CaptureSpec::DisplayId::Backglass,
      CaptureSpec::DisplayId::Playfield,
      CaptureSpec::DisplayId::ScoreView,
      CaptureSpec::DisplayId::Topper,
   };

   struct Item
   {
      CaptureSpec::DisplayId display;
      const Preview* preview;
      float aspect = 1.f;
   };
   vector<Item> items;
   float aspectSum = 0.f;
   for (const CaptureSpec::DisplayId display : layout)
   {
      const Preview& preview = m_previews[GetPreviewIndex(display)];
      if (!preview.enabled || preview.width <= 0 || preview.height <= 0)
         continue;
      Item& item = items.emplace_back();
      item.display = display;
      item.preview = &preview;
      item.aspect = std::clamp(static_cast<float>(preview.width) / static_cast<float>(preview.height), 0.05f, 20.f);
      aspectSum += item.aspect;
   }
   if (items.empty())
      return;

   ImFont* const font = ImGui::GetFont();
   const float areaW = areaMax.x - areaMin.x;
   const float areaH = areaMax.y - areaMin.y;
   const float labelH = std::clamp(areaH * 0.12f, 11.f, 24.f);
   const float labelGap = std::max(3.f, areaH * 0.025f);
   const float itemGap = std::max(8.f, areaW * 0.012f);
   const float maxImageH = areaH - labelH - labelGap;
   if (maxImageH <= 0.f || aspectSum <= 0.f)
      return;

   // All previews share the same height. The uniform scale is reduced until the ordered
   // row (backglass, playfield, score view, topper) fits, then the row is centered.
   const float imageH = std::max(1.f, std::min(maxImageH, (areaW - itemGap * static_cast<float>(items.size() - 1)) / aspectSum));
   float rowW = itemGap * static_cast<float>(items.size() - 1);
   for (const Item& item : items)
      rowW += item.aspect * imageH;
   const float contentH = imageH + labelGap + labelH;
   float x = areaMin.x + (areaW - rowW) * 0.5f;
   const float y = areaMin.y + (areaH - contentH) * 0.5f;

   RenderDevice* const renderDevice = m_player->m_renderer->m_renderDevice;
   for (const Item& item : items)
   {
      const float imageW = item.aspect * imageH;
      const ImVec2 imageMin(x, y);
      const ImVec2 imageMax(x + imageW, y + imageH);
      drawList->AddRectFilled(imageMin, imageMax, IM_COL32(0, 0, 0, 220));
      if (RenderTarget* const target = item.preview->target; target != nullptr)
      {
         // The capture targets are written earlier in this frame. Declare the read so the pass
         // sorter keeps the preview pass after the corresponding capture output render.
         renderDevice->AddRenderTargetDependency(target);
         if (const std::shared_ptr<Sampler>& sampler = target->GetColorSampler(); sampler != nullptr)
            drawList->AddImage(sampler, imageMin, imageMax);
      }
      drawList->AddRect(imageMin, imageMax, IM_COL32(105, 105, 112, 190), 0.f, ImDrawFlags_None, std::max(1.f, imageH * 0.008f));

      const char* const label = GetPreviewLabel(item.display);
      const float labelSize = labelH * 0.72f;
      const float spacing = labelSize * 0.22f;
      const float labelW = SpacedTextWidth(font, labelSize, label, spacing);
      DrawSpacedText(drawList, font, labelSize, ImVec2(x + (imageW - labelW) * 0.5f, y + imageH + labelGap + (labelH - labelSize) * 0.5f), spacing, IM_COL32(132, 132, 140, 255), label);
      x += imageW + itemGap;
   }
}

void CaptureProgressScreen::Render()
{
   const ImGuiIO& io = ImGui::GetIO();
   const ImVec2 origin(0.f, 0.f);
   const ImVec2 size(io.DisplaySize.x, io.DisplaySize.y);
   if (size.x <= 0.f || size.y <= 0.f)
      return;

   string phase;
   float progress;
   {
      std::lock_guard lock(m_progressMutex);
      phase = m_phase;
      progress = m_progress;
   }
   string caption = GetPhaseCaption(phase);
   if (m_player->m_isStartupLoading)
   {
      progress = std::clamp(m_player->GetStartupProgress(), 0.f, 1.f);
      caption = upperCase(m_player->m_startupLoadingPhase);
   }

   ImGui::SetNextWindowPos(origin);
   ImGui::SetNextWindowSize(size);
   ImGui::Begin("##CaptureProgressScreen", nullptr,
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus
         | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoInputs);
   ImDrawList* const drawList = ImGui::GetWindowDrawList();

   const LoadingScreen::Layout layout = m_screen.Render(m_player, drawList, origin, size, progress, caption);

   float batchCaptionBottom = layout.captionY + layout.captionSize * 1.1f;
   if (m_player->m_captureSpec != nullptr && m_player->m_captureSpec->batchState != nullptr)
   {
      const CaptureBatchState& batch = *m_player->m_captureSpec->batchState;
      const int completed = batch.completed.load(std::memory_order_acquire);
      const int current = std::min(batch.total, completed + 1);
      const int remainingSeconds = batch.total <= 0 ? 0 : batch.estimatedSeconds * std::max(0, batch.total - completed) / batch.total;
      ImFont* const overlayFont = m_player->m_liveUI->GetOverlayFont() ? m_player->m_liveUI->GetOverlayFont() : ImGui::GetFont();
      const string batchCaption = std::format("BATCH CAPTURE {} OF {}  -  ABOUT {} REMAINING", current, batch.total, upperCase(FormatBatchDuration(remainingSeconds)));
      const float batchSize = layout.captionSize * 0.68f;
      const float batchY = layout.captionY + layout.captionSize * 0.95f;
      DrawCenteredSpacedText(drawList, overlayFont, batchSize, ImVec2(origin.x + size.x * 0.5f, batchY), batchSize * 0.22f, IM_COL32(125, 125, 132, 255), batchCaption.c_str());
      batchCaptionBottom = batchY + batchSize * 1.15f;
   }

   // Live capture previews below the progress bar, vertically centered in the space left above the footer
   const float footerH = VPX::InGameUI::DesktopHintBarHeight(m_player);
   const float previewTop = batchCaptionBottom + size.y * 0.012f;
   const float previewBottom = origin.y + size.y - footerH - size.y * 0.012f;
   if (previewBottom > previewTop)
      RenderPreviews(drawList, ImVec2(origin.x + size.x * 0.04f, previewTop), ImVec2(origin.x + size.x * 0.96f, previewBottom));

   // Bottom footer: the existing exit-game action is the capture cancellation action. As the
   // mapping may be a long list of chords, the chip names the action instead of enumerating them.
   string cancelAction = "Exit Game"s;
   const unsigned int cancelActionId = m_player->m_pininput.GetExitGameActionId();
   if (cancelActionId < m_player->m_pininput.GetInputActions().size())
      cancelAction = m_player->m_pininput.GetInputActions()[cancelActionId]->GetLabel();
   vector<VPX::InGameUI::DesktopHint> hints { { cancelAction, "cancel capture", true } };
   VPX::InGameUI::RenderDesktopHintBar(m_player, drawList, ImVec2(origin.x, origin.y + size.y - footerH), size.x, hints);

   ImGui::End();
}
