// license:GPLv3+

#pragma once

#include "PlotData.h"

class Player;

class PerfUI final
{
public:
   PerfUI(Player* const player);
   ~PerfUI();

   void SetUIScale(float scale) { m_uiScale = scale; }

   enum PerfMode
   {
      PM_DISABLED,
      PM_FPS,
      PM_STATS
   };
   void NextPerfMode();
   PerfMode GetPerfMode() const { return m_showPerf; }
   void SetPerfMode(PerfMode mode) { m_showPerf = mode; }

   void Update();

   // Rectangle occupied by the FPS window in overlay space, as of the last Update()
   // (zero sized while the perf overlay is disabled)
   ImVec2 GetFPSWindowPos() const { return m_fpsWindowPos; }
   ImVec2 GetFPSWindowSize() const { return m_fpsWindowSize; }

private:
   void RenderFPS();
   void RenderStats() const;
   void RenderPlots();

   Player* const m_player;
   float m_uiScale = 1.0f;

   PerfMode m_showPerf = PerfMode::PM_DISABLED;
   bool m_showAvgFPS = true;
   bool m_showRollingFPS = true;
   
   PlotData m_plotFPS;
   PlotData m_plotFPSSmoothed;
   PlotData m_plotPhysx;
   PlotData m_plotPhysxSmoothed;
   PlotData m_plotScript;
   PlotData m_plotScriptSmoothed;

   ImVec2 m_fpsWindowPos = ImVec2(0.f, 0.f);
   ImVec2 m_fpsWindowSize = ImVec2(0.f, 0.f);
};
