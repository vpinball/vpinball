// license:GPLv3+

#pragma once

#include "imgui/imgui.h"

#include <memory>

class Player;
class Sampler;

// Shared visual theme of the fullscreen progress screens (table loading, texture preparation,
// attract capture): dark gradient backdrop, a wire/dot constellation lighting up with progress,
// the application logo, a thin progress bar and a spaced-letter caption below it.
class LoadingScreen
{
public:
   // Look of a loading screen: logo variant (1..4) and constellation seed
   struct Look
   {
      int logoIndex = 0; // 0 = not picked yet
      uint32_t netSeed = 0;
   };
   // A fresh random look
   static Look PickRandomLook();
   // The look shared across the loading screens of a table load (the LOADING page re-picks it, the
   // following PREPARING page reuses it, even when they are rendered by different instances)
   static Look GetLoadLook();
   static void RepickLoadLook();

   explicit LoadingScreen(const Look& look);

   // Vertical metrics of the rendered caption, for consumers placing additional content underneath
   struct Layout
   {
      float captionY = 0.f; // y coordinate of the caption text
      float captionSize = 0.f; // font size of the caption text
   };
   Layout Render(Player* player, ImDrawList* drawList, const ImVec2& origin, const ImVec2& size, float progress, const string& caption);

private:
   void GenerateWireNet(const ImVec2& size);

   int m_logoIndex;
   uint32_t m_netSeed;
   vector<ImVec2> m_netDots; // normalized [0,1] coordinates
   vector<std::pair<int, int>> m_netWires;
   vector<float> m_netDotThresholds; // progress value lighting each dot (FLT_MAX = never lit)
   bool m_netGenerated = false;

   std::shared_ptr<Sampler> m_logo;
   bool m_logoLoadFailed = false;
};
