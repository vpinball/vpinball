// license:GPLv3+

#include "core/stdafx.h"
#include "LoadingScreen.h"

#include "core/player.h"
#include "core/VPApp.h"
#include "renderer/RenderDevice.h"
#include "renderer/Sampler.h"
#include "renderer/Texture.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/LiveUI.h"

#include <algorithm>
#include <numeric>
#include <random>
#include <set>

namespace
{
   // Per-load look, picked once when a table starts loading (see GetLoadLook/RepickLoadLook).
   // Not from rand_mt, which also drives the physics
   LoadingScreen::Look s_loadLook;
}

LoadingScreen::Look LoadingScreen::PickRandomLook()
{
   std::random_device rd;
   return { 1 + static_cast<int>(rd() % 4), rd() };
}

LoadingScreen::Look LoadingScreen::GetLoadLook()
{
   if (s_loadLook.logoIndex == 0)
      RepickLoadLook();
   return s_loadLook;
}

void LoadingScreen::RepickLoadLook()
{
   s_loadLook = PickRandomLook();
}

LoadingScreen::LoadingScreen(const Look& look)
   : m_logoIndex(look.logoIndex)
   , m_netSeed(look.netSeed)
{
}

void LoadingScreen::GenerateWireNet(const ImVec2& size)
{
   m_netGenerated = true;
   std::mt19937 rng(m_netSeed);

   // The dot count is derived from the display area to keep a constant net density whatever the resolution / DPI scale
   const int nDots = std::clamp(static_cast<int>(size.x * size.y / 16000.f), 40, 400);
   std::uniform_real_distribution<float> pos(0.02f, 0.98f);
   m_netDots.reserve(nDots);
   for (int i = 0; i < nDots; i++)
      m_netDots.emplace_back(pos(rng), pos(rng));

   // Measure distances in units of screen height, as normalized coordinates would otherwise
   // make the wire lengths depend on the display aspect ratio
   const float aspect = size.x / std::max(1.f, size.y);
   const auto dist2 = [this, aspect](const int a, const int b)
   {
      const float dx = (m_netDots[a].x - m_netDots[b].x) * aspect;
      const float dy = m_netDots[a].y - m_netDots[b].y;
      return dx * dx + dy * dy;
   };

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
         dist.emplace_back(dist2(i, j), j);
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
   constexpr float minLongWireDist = 0.18f;
   constexpr float maxLongWireDist = 0.45f;
   std::uniform_int_distribution<int> pick(0, nDots - 1);
   for (int i = 0; i < nDots / 6; i++)
   {
      for (int attempt = 0; attempt < 32; attempt++)
      {
         const int a = pick(rng);
         const int b = pick(rng);
         const float d2 = a == b ? 0.f : dist2(a, b);
         if (d2 < minLongWireDist * minLongWireDist || d2 > maxLongWireDist * maxLongWireDist)
            continue;
         wires.emplace(std::min(a, b), std::max(a, b));
         break;
      }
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
            if (dist2(idx, l) < minSpread * minSpread)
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

LoadingScreen::Layout LoadingScreen::Render(Player* const player, ImDrawList* const drawList, const ImVec2& origin, const ImVec2& size, const float progress, const string& caption)
{
   if (!m_netGenerated)
      GenerateWireNet(size);

   // Dark gray vertical gradient backdrop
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

   // Logo, horizontally centered in the upper mid of the screen: one of vpinball-logo1..4
   if (!m_logo && !m_logoLoadFailed)
   {
      const string logoFile = "vpinball-logo" + std::to_string(m_logoIndex) + ".webp";
      if (std::shared_ptr<const BaseTexture> tex = BaseTexture::CreateFromFile(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, logoFile)); tex != nullptr)
         m_logo = std::make_shared<Sampler>(player->m_renderer->m_renderDevice, "LoadingScreenLogo"s, tex, false);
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

   // Caption below the bar: the spaced-letter loading phase message
   ImFont* const overlayFont = player->m_liveUI->GetOverlayFont() ? player->m_liveUI->GetOverlayFont() : ImGui::GetFont();
   const float capSize = std::clamp(size.y * 0.028f, 12.f, 42.f);
   const float captionY = barY + segH + size.y * 0.015f;
   DrawCenteredSpacedText(drawList, overlayFont, capSize, ImVec2(origin.x + size.x * 0.5f, captionY), capSize * 0.35f, IM_COL32(160, 160, 166, 255), caption.c_str());

   return { captionY, capSize };
}
