// license:GPLv3+

#include "core/stdafx.h"
#include "PlumbOverlay.h"

#include "imgui/imgui.h"
#include "physics/PhysicsEngine.h"
#include "renderer/Renderer.h"
#include "ui/live/LiveUI.h"

void PlumbOverlay::Update()
{
   const Player *m_player = g_pplayer;

   if (!m_player->m_physics->m_plumbHandler.IsPlumbSimulated())
      return;

   // The nudge settings page always shows the plumb, as its settings are tuned there
   const bool isInNudgeSettings = m_player->m_liveUI->m_inGameUI.IsOpened("settings/nudge"s);
   if (!m_enabled && !isInNudgeSettings)
      return;

   if (m_lastTiltIndex != m_player->m_physics->m_plumbHandler.GetPlumbTiltIndex())
   {
      m_lastTiltIndex = m_player->m_physics->m_plumbHandler.GetPlumbTiltIndex();
      m_tiltFade = 1.f;
      m_plumbFadeCounter = 0;
   }
   else
   {
      m_tiltFade = std::max(m_tiltFade - 0.01f, 0.f);
   }

   const float vel = m_player->m_physics->m_plumbHandler.GetPlumbVel().Length();
   if (isInNudgeSettings || vel > 0.025f)
      m_plumbFadeCounter = 0;
   else
      m_plumbFadeCounter++;
   if (m_plumbFadeCounter > 120)
      return;

   float plumbFade;
   if (m_plumbFadeCounter < 20)
      plumbFade = 1.f;
   else 
      plumbFade = static_cast<float>(120 - m_plumbFadeCounter) / 100.f;

   const auto& io = ImGui::GetIO();
   const float size = min(200.f * m_uiScale, 0.15f * min(io.DisplaySize.x, io.DisplaySize.y));
   const float offset = 0.1f * size;
   const ImVec2 fullSize = ImVec2(size, size);
   const ImVec2 halfSize = fullSize * 0.5f;
   constexpr ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground| ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings
      | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
   // Stack above the FPS overlay when it is shown, so that both remain readable
   float posY = io.DisplaySize.y - fullSize.y - offset;
   const PerfUI &perfUI = m_player->m_liveUI->m_perfUI;
   if (const ImVec2 fpsSize = perfUI.GetFPSWindowSize(); fpsSize.x > 0.f && fpsSize.y > 0.f)
      posY = min(posY, perfUI.GetFPSWindowPos().y - offset - fullSize.y);
   ImGui::SetNextWindowPos(ImVec2(offset, max(posY, offset)));
   ImGui::SetNextWindowSize(fullSize);
   ImGui::Begin("PlumbOverlay", nullptr, window_flags);
   const ImVec2 &pos = ImGui::GetWindowPos();
   const ImVec2 radius = fullSize * (float)(0.5 * 0.8);
   const ImVec2 scale = radius / (m_player->m_physics->m_plumbHandler.GetPlumbPoleLength() * sinf(m_player->m_physics->m_plumbHandler.GetPlumbTiltThreshold()));
   const int gb = IsAnaglyphStereoMode(m_player->m_renderer->m_stereo3D) ? 255 : 0; // Use white for anaglyph to avoid retinal rivalry/ghosting
   // Background
   const ImU32 backCol = IM_COL32(isInNudgeSettings ? 0.f : (m_tiltFade * 255.f), isInNudgeSettings ? 0.f : (m_tiltFade * gb), isInNudgeSettings ? 0.f : (m_tiltFade * gb), plumbFade * 64.f);
   ImGui::GetWindowDrawList()->AddEllipseFilled(pos + halfSize, radius * 1.1f, backCol);
   // Tilt circle
   const ImU32 alphaCol = IM_COL32(255, gb, gb, plumbFade * 255.f);
   ImGui::GetWindowDrawList()->AddEllipse(pos + halfSize, radius, alphaCol, 0.0f, 0, 2.f * m_uiScale);
   // Plumb position
   const Vertex3Ds &plumb = m_player->m_physics->m_plumbHandler.GetPlumbPos();
   const ImVec2 plumbPos = pos + halfSize + scale * ImVec2(plumb.x, plumb.y) + ImVec2(0.5f, 0.5f);
   ImGui::GetWindowDrawList()->AddLine(pos + halfSize, plumbPos, alphaCol, 2.f * m_uiScale);
   ImGui::GetWindowDrawList()->AddCircleFilled(plumbPos, 5.f * m_uiScale, alphaCol);
   ImGui::End();
}
