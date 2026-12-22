#include "core/stdafx.h"

#include "TimerUIPart.h"

#include "../BlueprintRenderContext.h"
#include "math/matrix.h"
#include "utils/color.h"

namespace VPX::EditorUI
{

TimerUIPart::TimerUIPart(Timer* timer)
   : EditorUIPart(timer)
   , m_part(timer)
{
}

TimerUIPart::TransformMask TimerUIPart::GetTransform(Matrix3D& transform)
{
   // Timers are flat 2D markers in the table XY plane
   transform = Matrix3D::MatrixTranslate(m_part->m_d.m_v.x, m_part->m_d.m_v.y, 0.f);
   return static_cast<TransformMask>(TM_TransX | TM_TransY);
}

void TimerUIPart::SetTransform(const vec3& pos, const vec3& scale, const vec3& rot) { m_part->Translate(Vertex2D(pos.x - m_part->m_d.m_v.x, pos.y - m_part->m_d.m_v.y)); }

std::function<void()> TimerUIPart::CaptureTransformState()
{
   return [restoreBase = EditorUIPart::CaptureTransformState(), part = m_part, pos = m_part->m_d.m_v]()
   {
      restoreBase();
      part->m_d.m_v = pos;
   };
}

void TimerUIPart::Render(const EditorRenderContext& ctx)
{
   const bool isUIVisible = m_part->IsUIVisible(true);
   if (isUIVisible && ctx.IsShowInvisible())
   {
      const ImU32 color = ctx.GetColor(ctx.IsSelected());
      ctx.DrawCircle(Vertex3Ds(m_part->m_d.m_v.x, m_part->m_d.m_v.y, 0.f), Vertex3Ds(1.f, 0.f, 0.f), Vertex3Ds(0.f, 1.f, 0.f), 18.f, color);
      ctx.DrawCircle(Vertex3Ds(m_part->m_d.m_v.x, m_part->m_d.m_v.y, 0.f), Vertex3Ds(1.f, 0.f, 0.f), Vertex3Ds(0.f, 1.f, 0.f), 15.f, color);
      for (int i = 0; i < 12; i++)
      {
         const float angle = (float)(M_PI * 2.0 / 12.0) * (float)i;
         const float sn = sinf(angle);
         const float cs = cosf(angle);
         ctx.DrawLine(
            Vertex3Ds(m_part->m_d.m_v.x + sn * 9.0f, m_part->m_d.m_v.y - cs * 9.0f, 0.f), Vertex3Ds(m_part->m_d.m_v.x + sn * 15.0f, m_part->m_d.m_v.y - cs * 15.0f, 0.f), color);
      }

      //angle = ((PI*2)/24) * 3;
      ctx.DrawLine(Vertex3Ds(m_part->m_d.m_v.x, m_part->m_d.m_v.y, 0.f), Vertex3Ds(m_part->m_d.m_v.x + 10.5f, m_part->m_d.m_v.y - 7.5f, 0.f), color);
   }
}

void TimerUIPart::RenderBlueprint(const BlueprintRenderContext& ctx)
{
   if (ctx.GetPass() == BlueprintRenderContext::Pass::Fill)
      return;

   ctx.SetFillColor(-1);
   ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
   ctx.SetLineColor(RGB(0, 0, 0), false, 0);

   ctx.SetObject(this);

   ctx.Ellipse(m_part->m_d.m_v.x, m_part->m_d.m_v.y, 18);
   ctx.Ellipse(m_part->m_d.m_v.x, m_part->m_d.m_v.y, 15);

   for (int i = 0; i < 12; i++)
   {
      const float angle = (float)(M_PI * 2.0 / 12.0) * (float)i;
      const float sn = sinf(angle);
      const float cs = cosf(angle);
      ctx.Line(m_part->m_d.m_v.x + sn * 9.0f, m_part->m_d.m_v.y - cs * 9.0f, m_part->m_d.m_v.x + sn * 15.0f, m_part->m_d.m_v.y - cs * 15.0f);
   }

   ctx.Line(m_part->m_d.m_v.x, m_part->m_d.m_v.y, m_part->m_d.m_v.x + 10.5f, m_part->m_d.m_v.y - 7.5f);
}

void TimerUIPart::UpdatePropertyPane(PropertyPane& props)
{
   props.EditableHeader("Timer"s, m_part);

   if (props.BeginSection("Position"s))
   {
      props.InputFloat2<Timer>(
         m_part, "Position"s, //
         [](const Timer* timer) { return timer->m_d.m_v; }, //
         [](Timer* timer, const Vertex2D& v) { timer->Translate(Vertex2D(v.x - timer->m_d.m_v.x, v.y - timer->m_d.m_v.y)); }, PropertyPane::Unit::VPLength, 1);
      props.EndSection();
   }

   props.TimerSection(m_part);
}

}
