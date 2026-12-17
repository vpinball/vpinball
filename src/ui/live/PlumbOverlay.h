// license:GPLv3+

#pragma once

class PlumbOverlay final
{
public:
   PlumbOverlay() = default;
   ~PlumbOverlay() = default;

   void SetUIScale(float scale) { m_uiScale = scale; }
   bool IsEnabled() const { return m_enabled; }
   void SetEnabled(bool enabled) { m_enabled = enabled; }

   void Update();

private:
   float m_uiScale = 1.0f;
   bool m_enabled = true;
   int m_lastTiltIndex = 0;
   float m_tiltFade = 0.f;
   int m_plumbFadeCounter = 1000;
};
