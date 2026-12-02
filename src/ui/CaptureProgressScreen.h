// license:GPLv3+

#pragma once

#include "core/CaptureSpec.h"
#include "imgui/imgui.h"

#include <array>
#include <mutex>

class Player;
class RenderTarget;
class Sampler;

// Fullscreen progress UI of attract media capture sessions. Its backdrop, logo, progress bar
// and footer follow the startup loading screen, with live previews of the captured outputs.
class CaptureProgressScreen final
{
public:
   explicit CaptureProgressScreen(Player* player);

   void SetProgress(const string& phase, float progress);
   void SetPreview(CaptureSpec::DisplayId display, int width, int height, RenderTarget* target);
   void Render();

private:
   struct Preview
   {
      bool enabled = false;
      int width = 0;
      int height = 0;
      RenderTarget* target = nullptr;
   };

   static size_t GetPreviewIndex(CaptureSpec::DisplayId display) { return static_cast<size_t>(display); }
   void GenerateWireNet(const ImVec2& size);
   void RenderPreviews(ImDrawList* drawList, const ImVec2& areaMin, const ImVec2& areaMax);

   Player* const m_player;

   mutable std::mutex m_progressMutex;
   string m_phase = "preparing"s;
   float m_progress = 0.f;

   std::array<Preview, 4> m_previews;

   // Same logo and wire/dot constellation backdrop as the loading screen
   int m_logoIndex = 1;
   uint32_t m_netSeed = 0;
   vector<ImVec2> m_netDots; // normalized [0,1] coordinates
   vector<std::pair<int, int>> m_netWires;
   vector<float> m_netDotThresholds; // progress value lighting each dot (FLT_MAX = never lit)
   bool m_netGenerated = false;

   std::shared_ptr<Sampler> m_logo;
   bool m_logoLoadFailed = false;
};
