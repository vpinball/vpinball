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
#include <numeric>
#include <random>
#include <set>

namespace
{

// Centered variant of the shared letter-spaced text helpers (ImGuiHelpers.h)
void DrawCenteredSpacedText(ImDrawList* const drawList, ImFont* const font, const float fontSize, const ImVec2& center, const float spacing, const ImU32 col, const char* const text)
{
   DrawSpacedText(drawList, font, fontSize, ImVec2(center.x - SpacedTextWidth(font, fontSize, text, spacing) * 0.5f, center.y), spacing, col, text);
}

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
{
   std::random_device rd;
   m_logoIndex = 1 + static_cast<int>(rd() % 4);
   m_netSeed = rd();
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

void CaptureProgressScreen::GenerateWireNet(const ImVec2& size)
{
   m_netGenerated = true;
   std::mt19937 rng(m_netSeed);

   // The dot count is derived from the display area to keep a constant net density whatever the resolution / DPI scale
   const int nDots = std::clamp(static_cast<int>(size.x * size.y / 16000.f), 40, 400);
   std::uniform_real_distribution<float> pos(0.02f, 0.98f);
   m_netDots.reserve(nDots);
   for (int i = 0; i < nDots; i++)
      m_netDots.emplace_back(pos(rng), pos(rng));

   // Each dot is wired to its 2 nearest neighbors within a distance cap, and a few long
   // range wires are sprinkled on top to give the net its constellation look
   constexpr float maxWireDist = 0.14f;
   std::set<std::pair<int, int>> wires;
   for (int i = 0; i < nDots; i++)
   {
      vector<std::pair<float, int>> dist;
      dist.reserve(nDots);
      for (int j = 0; j < nDots; j++)
      {
         if (j == i)
            continue;
         const float dx = m_netDots[i].x - m_netDots[j].x;
         const float dy = m_netDots[i].y - m_netDots[j].y;
         dist.emplace_back(dx * dx + dy * dy, j);
      }
      std::partial_sort(dist.begin(), dist.begin() + 3, dist.end());
      for (int k = 0, linked = 0; k < 3 && linked < 2; k++)
      {
         if (dist[k].first > maxWireDist * maxWireDist)
            break;
         wires.emplace(std::min(i, dist[k].second), std::max(i, dist[k].second));
         linked++;
      }
   }
   std::uniform_int_distribution<int> pick(0, nDots - 1);
   for (int i = 0; i < nDots / 6; i++)
   {
      const int a = pick(rng);
      const int b = pick(rng);
      if (a != b)
         wires.emplace(std::min(a, b), std::max(a, b));
   }
   m_netWires.assign(wires.begin(), wires.end());

   // Landmark dots (one per progress step), picked spread over the net and ordered left
   // to right so they light up following the progress bar direction
   const int nLandmarks = std::min(10, nDots);
   m_netDotThresholds.assign(nDots, FLT_MAX);
   vector<int> shuffled(nDots);
   std::iota(shuffled.begin(), shuffled.end(), 0);
   std::shuffle(shuffled.begin(), shuffled.end(), rng);
   vector<int> landmarks;
   landmarks.reserve(nLandmarks);
   for (int pass = 0; pass < 2 && (int)landmarks.size() < nLandmarks; pass++)
   {
      const float minSpread = pass == 0 ? 0.2f : 0.f;
      for (const int idx : shuffled)
      {
         if ((int)landmarks.size() >= nLandmarks)
            break;
         bool isSpread = true;
         for (const int l : landmarks)
         {
            const float dx = m_netDots[idx].x - m_netDots[l].x;
            const float dy = m_netDots[idx].y - m_netDots[l].y;
            if (dx * dx + dy * dy < minSpread * minSpread)
            {
               isSpread = false;
               break;
            }
         }
         if (isSpread)
            landmarks.push_back(idx);
      }
   }
   std::sort(landmarks.begin(), landmarks.end(), [this](const int a, const int b) { return m_netDots[a].x < m_netDots[b].x; });
   for (int k = 0; k < (int)landmarks.size(); k++)
      m_netDotThresholds[landmarks[k]] = (k + 1.f) / landmarks.size();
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

   if (!m_netGenerated)
      GenerateWireNet(size);

   // Dark gray vertical gradient backdrop, identical to the loading screen
   drawList->AddRectFilledMultiColor(origin, origin + size, IM_COL32(38, 38, 44, 255), IM_COL32(38, 38, 44, 255), IM_COL32(16, 16, 20, 255), IM_COL32(16, 16, 20, 255));

   // Static wire/dot constellation: each wire is shaded as a gradient between its endpoints' lit levels
   vector<float> lit(m_netDots.size(), 0.f);
   for (size_t i = 0; i < m_netDots.size(); i++)
      lit[i] = std::clamp((progress - m_netDotThresholds[i]) / 0.04f, 0.f, 1.f);
   const float wireThickness = std::max(1.f, size.x * 0.0006f);
   const auto wireColor = [](const float l)
   {
      const int shade = 90 + static_cast<int>(l * 50.f);
      return IM_COL32(shade, shade, shade + 4, 38 + static_cast<int>(l * 70.f));
   };
   for (const auto& wire : m_netWires)
   {
      const ImVec2 a(origin.x + m_netDots[wire.first].x * size.x, origin.y + m_netDots[wire.first].y * size.y);
      const ImVec2 b(origin.x + m_netDots[wire.second].x * size.x, origin.y + m_netDots[wire.second].y * size.y);
      const ImU32 colA = wireColor(lit[wire.first]);
      const ImU32 colB = wireColor(lit[wire.second]);
      if (colA == colB)
      {
         drawList->AddLine(a, b, colA, wireThickness);
      }
      else
      {
         const ImVec4 fA = ImGui::ColorConvertU32ToFloat4(colA);
         const ImVec4 fB = ImGui::ColorConvertU32ToFloat4(colB);
         constexpr int segs = 6;
         for (int s = 0; s < segs; s++)
         {
            const float t0 = static_cast<float>(s) / segs;
            const float t1 = static_cast<float>(s + 1) / segs;
            const float tm = (t0 + t1) * 0.5f;
            drawList->AddLine(a + (b - a) * t0, a + (b - a) * t1,
               ImGui::ColorConvertFloat4ToU32(ImVec4(fA.x + (fB.x - fA.x) * tm, fA.y + (fB.y - fA.y) * tm, fA.z + (fB.z - fA.z) * tm, fA.w + (fB.w - fA.w) * tm)), wireThickness);
         }
      }
   }
   const float dotRadius = std::max(1.5f, size.x * 0.0016f);
   for (size_t i = 0; i < m_netDots.size(); i++)
   {
      const ImVec2 c(origin.x + m_netDots[i].x * size.x, origin.y + m_netDots[i].y * size.y);
      const float l = lit[i];
      if (l > 0.f)
         drawList->AddCircleFilled(c, dotRadius * 2.f, IM_COL32(200, 200, 210, static_cast<int>(l * 25.f)));
      const int shade = 80 + static_cast<int>(l * 50.f);
      drawList->AddCircleFilled(c, dotRadius * (1.f + 0.4f * l), IM_COL32(shade, shade, shade + 6, 140 + static_cast<int>(l * 60.f)));
   }

   // Logo, horizontally centered in the upper mid of the screen like on the loading screen
   if (!m_logo && !m_logoLoadFailed)
   {
      const string logoFile = "vpinball-logo" + std::to_string(m_logoIndex) + ".webp";
      if (std::shared_ptr<const BaseTexture> tex = BaseTexture::CreateFromFile(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, logoFile)); tex != nullptr)
         m_logo = std::make_shared<Sampler>(m_player->m_renderer->m_renderDevice, "CaptureProgressLogo"s, tex, false);
      else
         m_logoLoadFailed = true;
   }
   if (m_logo)
   {
      const float logoW = std::min(size.x * 0.32f, size.y * 0.45f * m_logo->GetWidth() / m_logo->GetHeight());
      const float logoH = logoW * m_logo->GetHeight() / m_logo->GetWidth();
      const ImVec2 logoMin(origin.x + (size.x - logoW) * 0.5f, origin.y + size.y * 0.30f - logoH * 0.5f);
      drawList->AddImage(m_logo, logoMin, logoMin + ImVec2(logoW, logoH));
   }

   // Minimalistic progress bar: a thin white line spanned by a thicker gray-to-white gradient tip
   const float barY = origin.y + size.y * 0.60f;
   const float barX0 = origin.x + size.x * 0.075f;
   const float barX1 = origin.x + size.x * 0.925f;
   const float tipX = barX0 + (barX1 - barX0) * progress;
   const float segH = std::max(4.f, size.y * 0.008f);
   drawList->AddLine(ImVec2(barX0, barY), ImVec2(barX1, barY), IM_COL32(255, 255, 255, 150), std::max(1.f, size.y * 0.002f));
   if (progress > 0.f)
   {
      drawList->AddRectFilledMultiColor(ImVec2(barX0, barY - segH * 0.5f), ImVec2(tipX, barY + segH * 0.5f), IM_COL32(60, 60, 66, 255), IM_COL32(255, 255, 255, 255),
         IM_COL32(255, 255, 255, 255), IM_COL32(60, 60, 66, 255));
      drawList->AddCircleFilled(ImVec2(barX0, barY), segH * 0.5f, IM_COL32(60, 60, 66, 255));
      drawList->AddCircleFilled(ImVec2(tipX, barY), segH * 0.5f, IM_COL32(255, 255, 255, 255));
   }

   // Caption below the bar, matching the loading screen
   ImFont* const overlayFont = m_player->m_liveUI->GetOverlayFont() ? m_player->m_liveUI->GetOverlayFont() : ImGui::GetFont();
   const float capSize = std::clamp(size.y * 0.028f, 12.f, 42.f);
   const float captionY = barY + segH + size.y * 0.015f;
   DrawCenteredSpacedText(drawList, overlayFont, capSize, ImVec2(origin.x + size.x * 0.5f, captionY), capSize * 0.35f, IM_COL32(160, 160, 166, 255), caption.c_str());

   float batchCaptionBottom = captionY + capSize * 1.1f;
   if (m_player->m_captureSpec != nullptr && m_player->m_captureSpec->batchState != nullptr)
   {
      const CaptureBatchState& batch = *m_player->m_captureSpec->batchState;
      const int completed = batch.completed.load(std::memory_order_acquire);
      const int current = std::min(batch.total, completed + 1);
      const int remainingSeconds = batch.total <= 0 ? 0 : batch.estimatedSeconds * std::max(0, batch.total - completed) / batch.total;
      const string batchCaption = std::format("BATCH CAPTURE {} OF {}  -  ABOUT {} REMAINING", current, batch.total, upperCase(FormatBatchDuration(remainingSeconds)));
      const float batchSize = capSize * 0.68f;
      const float batchY = captionY + capSize * 0.95f;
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
