// license:GPLv3+

#include "core/stdafx.h"
#include "BallControl.h"

#include "parts/ball.h"
#include "renderer/Renderer.h"
#include "ui/live/LiveUI.h"

void BallControl::LoadSettings(const Settings& settings)
{
   const bool throwBalls = settings.GetEditor_ThrowBallsAlwaysOn();
   const bool ballControl = settings.GetEditor_BallControlAlwaysOn();
   SetMode(ballControl, throwBalls);
}

void BallControl::SetMode(bool ballControl, bool throwBalls)
{
   using enum Mode;
   if (throwBalls && !ballControl)
      SetMode(ThrowNewBall);
   else if (throwBalls && ballControl)
      SetMode(ThrowDraggedBall);
   else if (ballControl)
      SetMode(DragBall);
   else
      SetMode(Disabled);
}

void BallControl::SetMode(Mode mode)
{
   // Never on a locked table (like the debugger): moving or throwing balls by hand would go unnoticed in a tournament game
   if (g_pplayer && g_pplayer->m_ptable && g_pplayer->m_ptable->IsLocked())
      mode = Mode::Disabled;
   if (m_mode == mode)
      return;
   EndBallDrag();
   m_mode = mode;
}

bool BallControl::IsSelectedBallDraggable() const
{
   // A ball is only a valid drag target while it is in active play: visible and not held in a kicker
   // (trough/saucer/lock). Checked at use time rather than registration because a ball's state changes
   // (e.g. trough balls are briefly unlocked while being shuffled along the trough). Matches the physics
   // engine, which skips locked balls in HitBall::UpdateVelocities.
   return m_draggedBall != nullptr && m_draggedBall->m_d.m_visible && !m_draggedBall->m_hitBall.m_d.m_lockedInKicker;
}

void BallControl::Update(const int width, const int height)
{
   using enum Mode;
   const Player *const player = g_pplayer;
   // Ball control is not supported in VR (it is mouse driven, and would otherwise spuriously
   // trigger from the VR controller pointer feeding the main context's mouse state)
   if (player->IsVR())
      return;
   const bool leftFlipperPressed = player->m_pininput.IsPressed(player->m_pininput.GetLeftFlipperActionId());
   const bool leftFlipperJustPressed = leftFlipperPressed && !m_prevLeftFlipperPressed;
   m_prevLeftFlipperPressed = leftFlipperPressed;

   // Ignore mouse when it is interacting with a UI window (e.g. debugger tool window)
   if (ImGui::GetIO().WantCaptureMouse)
   {
      if (leftFlipperJustPressed)
         ReleaseDragTarget();
      return;
   }

   switch (m_mode)
   {
   case ThrowNewBall:
   case ThrowDraggedBall:
      if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
         HandleDestroyBall(width, height); 
      else if (ImGui::GetMouseDragDelta().x != 0.f || ImGui::GetMouseDragDelta().y != 0.f)
         HandleThrowBalls(width, height);
      break;

   case DragBall:
      if (IsSelectedBallDraggable() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && !leftFlipperJustPressed)
         HandleDragBall(width, height);
      break;
      
   case Disabled:
      break;
   }
   
   if (leftFlipperJustPressed)
      ReleaseDragTarget();
}

static ImVec2 ToRenderPos(const ImVec2& pos, const int orientation, const int width, const int height)
{
   switch (orientation)
   {
   case 1: return ImVec2(static_cast<float>(width) - pos.y, pos.x);
   case 2: return ImVec2(static_cast<float>(width) - pos.x, static_cast<float>(height) - pos.y);
   case 3: return ImVec2(pos.y, static_cast<float>(height) - pos.x);
   default: return pos;
   }
}

void BallControl::HandleDragBall(const int width, const int height)
{
   Player * const player = g_pplayer;
   const std::unique_ptr<Renderer> & m_renderer = player->m_renderer;
   const PinTable *const live_table = player->m_ptable;

   // Note that ball control release is handled by pininput
   m_dragging = true;
   const ImVec2 mousePos = ToRenderPos(ImGui::GetMousePos(), m_liveUI.GetUIOrientation(), width, height);
   m_dragTarget = m_renderer->Get3DPointFrom2D(width, height, Vertex2D(mousePos.x, mousePos.y), m_draggedBall ? m_draggedBall->GetPosition().z : DEFAULT_BALL_SIZE);
   m_dragTarget.x = clamp(m_dragTarget.x, 0.f, live_table->m_right);
   m_dragTarget.y = clamp(m_dragTarget.y, 0.f, live_table->m_bottom);
   
   // Double click.  Move the ball directly to the target if possible.
   // Drop it from the glass height, so it will appear over any object (or on a raised playfield)
   if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_draggedBall && !m_draggedBall->m_hitBall.m_d.m_lockedInKicker)
   {
      m_draggedBall->SetPosition({ m_dragTarget.x, m_dragTarget.y, live_table->m_glassTopHeight });
      m_draggedBall->SetVelocity({ 0.f, 0.f, -1000.f });
   }
}

void BallControl::HandleDestroyBall(const int width, const int height) const
{
   Player * const player = g_pplayer;
   const std::unique_ptr<Renderer> & renderer = player->m_renderer;

   const ImVec2 mousePos = ToRenderPos(ImGui::GetMousePos(), m_liveUI.GetUIOrientation(), width, height);
   const Vertex3Ds vertex = renderer->Get3DPointFrom2D(width, height, Vertex2D(mousePos.x, mousePos.y), DEFAULT_BALL_SIZE);
   for (size_t i = 0; i < player->m_vball.size(); i++)
   {
      Ball *const pBall = player->m_vball[i];
      const float dx = fabsf(vertex.x - pBall->GetPosition().x);
      const float dy = fabsf(vertex.y - pBall->GetPosition().y);
      if (dx < pBall->GetRadius() * 2.f && dy < pBall->GetRadius() * 2.f)
      {
         player->DestroyBall(pBall);
         break;
      }
   }
}

void BallControl::HandleThrowBalls(const int width, const int height)
{
   Player * const player = g_pplayer;
   const std::unique_ptr<Renderer> & renderer = player->m_renderer;
   const PinTable * const live_table = player->m_ptable;

   const ImVec2 mouseDrag = ImGui::GetMouseDragDelta();
   ImVec2 mousePos = ImGui::GetMousePos();
   ImVec2 mouseInitalPos = mousePos - mouseDrag;

   // Throw direction/speed overlay
   ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
   ImGui::SetNextWindowPos(ImVec2(0, 0));
   ImGui::PushStyleColor(ImGuiCol_WindowBg, 0);
   ImGui::PushStyleColor(ImGuiCol_Border, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
   ImGui::Begin("Ball throw overlay", nullptr,
      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings
         | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus);
   ImGui::GetWindowDrawList()->AddLine(mouseInitalPos, mousePos, IM_COL32(255, 128, 0, 255));
   ImGui::End();
   ImGui::PopStyleVar();
   ImGui::PopStyleColor(2);

   if (!ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Middle))
      return;

   // Adjust mouse position based on UI orientation
   const int orientation = m_liveUI.GetUIOrientation();
   mousePos = ToRenderPos(mousePos, orientation, width, height);
   mouseInitalPos = ToRenderPos(mouseInitalPos, orientation, width, height);

   const Vertex3Ds throwCenter = renderer->Get3DPointFrom2D(width, height, Vertex2D(mouseInitalPos.x, mouseInitalPos.y), DEFAULT_BALL_SIZE);
   const Vertex3Ds throwTarget = renderer->Get3DPointFrom2D(width, height, Vertex2D(mousePos.x, mousePos.y), DEFAULT_BALL_SIZE);

   const float vx = (throwTarget.x - throwCenter.x) * 0.25f;
   const float vy = (throwTarget.y - throwCenter.y) * 0.25f;

   Ball *grabbedBall = m_mode == Mode::ThrowDraggedBall ? m_draggedBall : nullptr;
   const bool isPlayfieldThrow = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
   if (isPlayfieldThrow && grabbedBall == nullptr)
   {
      for (size_t i = 0; i < player->m_vball.size(); i++)
      {
         Ball *const pBall = player->m_vball[i];
         const float dx = fabsf(throwCenter.x - pBall->GetPosition().x);
         const float dy = fabsf(throwCenter.y - pBall->GetPosition().y);
         if (dx < pBall->GetRadius() * 2.f && dy < pBall->GetRadius() * 2.f)
         {
            grabbedBall = pBall;
            break;
         }
      }
   }
   
   if (grabbedBall)
   {
      grabbedBall->SetPosition({ throwCenter.x, throwCenter.y, grabbedBall->GetPosition().z });
      grabbedBall->SetVelocity({ vx, vy, grabbedBall->GetVelocity().z });
   }
   else
   {
      const float z = isPlayfieldThrow ? 0.f : live_table->m_glassTopHeight;
      player->CreateBall(throwCenter.x, throwCenter.y, z, vx, vy, 0,
         (float)live_table->GetSettings().GetEditor_ThrowBallSize() * 0.5f, live_table->GetSettings().GetEditor_ThrowBallMass());
   }
}
