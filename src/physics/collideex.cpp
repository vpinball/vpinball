// license:GPLv3+

#include "core/stdafx.h"

#include "collideex.h"

#include "imgui/imgui.h"
#include "parts/bumper.h"
#include "parts/Collection.h"
#include "parts/gate.h"
#include "parts/hittarget.h"
#include "parts/spinner.h"
#include "parts/surface.h"
#include "parts/trigger.h"
#include "physics/PhysicsEngine.h"


// Ported at: VisualPinball.Unity/VisualPinball.Unity/VPT/Bumper/BumperCollider.cs

BumperHitCircle::BumperHitCircle(Bumper* const pBumper, const Vertex2D& c, const float r, const float zlow, const float zhigh)
   : HitCircle(pBumper, c, r, zlow, zhigh)
{
   m_bumperanim_hitEvent = true;
   m_bumperanim_ringAnimOffset = 0.0f;
}

void BumperHitCircle::Collide(const CollisionEvent& coll)
{
   if (!m_enabled) return;

   const float dot = coll.m_hitnormal.Dot(coll.m_ball->m_d.m_vel); // needs to be computed before Collide3DWall()!

   coll.m_ball->Collide3DWall(coll.m_hitnormal, m_elasticity, m_elasticityFalloff, m_friction, m_scatter); // reflect ball from wall

   Bumper *const pBumper = static_cast<Bumper*>(m_editable);
   if (pBumper->m_d.m_hitEvent && (dot <= -pBumper->m_d.m_threshold)) // if velocity greater than threshold level
   {
      coll.m_ball->m_d.m_vel += coll.m_hitnormal * pBumper->m_d.m_force; // add a chunk of velocity to drive ball away

      m_bumperanim_hitEvent = true;
      m_bumperanim_hitBallPosition = coll.m_ball->m_d.m_pos;
      pBumper->FireGroupEvent(DISPID_HitEvents_Hit);
   }
}

// Ported at: VisualPinball.Unity/VisualPinball.Unity/Physics/Collider/LineCollider.cs

LineSegSlingshot::LineSegSlingshot(Surface* const psurface, const Vertex2D& p1, const Vertex2D& p2, const float _zlow, const float _zhigh)
   : LineSeg(psurface, p1, p2, _zlow, _zhigh)
   , m_psurface(psurface)
{
   m_iframe = false;
   m_animations = false;
   m_TimeReset = 0; // Reset
   m_doHitEvent = false;
   m_force = 0.f;
   m_EventTimeReset = 0;
}

float LineSegSlingshot::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   return HitTestBasic(ball, dtime, coll, true, true, true);
}

void LineSegSlingshot::Collide(const CollisionEvent& coll)
{
   HitBall* const pball = coll.m_ball;
   const Vertex3Ds& hitnormal = coll.m_hitnormal;

   const float dot = coll.m_hitnormal.Dot(coll.m_ball->m_d.m_vel); // normal velocity to slingshot

   const bool threshold = (dot <= -m_psurface->m_d.m_slingshot_threshold); // normal greater than threshold?

   if (!m_psurface->m_disabled && threshold) // enabled and if velocity greater than threshold level		
   {
      const float len = (v2.x - v1.x)*hitnormal.y - (v2.y - v1.y)*hitnormal.x; // length of segment, Unit TAN points from V1 to V2

      const Vertex2D vhitpoint(pball->m_d.m_pos.x - hitnormal.x * pball->m_d.m_radius, //project ball radius along norm
         pball->m_d.m_pos.y - hitnormal.y * pball->m_d.m_radius);

      // vhitpoint will now be the point where the ball hits the line
      // Calculate this distance from the center of the slingshot to get force

      const float btd = (vhitpoint.x - v1.x)*hitnormal.y - (vhitpoint.y - v1.y)*hitnormal.x; // distance to vhit from V1
      float force = (fabsf(len) > 1.0e-6f) ? ((btd + btd) / len - 1.0f) : -1.0f; // -1..+1
      force = 0.5f *(1.0f - force*force); //!! maximum value 0.5 ...I think this should have been 1.0...oh well
      // will match the previous physics
      force *= m_force;//-80;

      pball->m_d.m_vel -= hitnormal * force; // boost velocity, drive into slingshot (counter normal), allow CollideWall to handle the remainder
   }

   pball->Collide3DWall(hitnormal, m_elasticity, m_elasticityFalloff, m_friction, m_scatter);

   if (m_obj && m_fe && !m_psurface->m_disabled && threshold)
   {
      // is this the same place as last event? if same then ignore it
      const float dist_ls = (pball->m_lastEventPos - pball->m_d.m_pos).LengthSquared();
      pball->m_lastEventPos = pball->m_d.m_pos; // remember last collide position

      if (dist_ls > 0.25f) //!! magic distance, must be a new place if only by a little
      {
         m_obj->FireGroupEvent(DISPID_SurfaceEvents_Slingshot);
         (m_animatedSegment ? m_animatedSegment : this)->m_TimeReset = m_physics->GetTimeMsec() + 100;

         m_physics->PlaySlingshotRumble();
      }
   }
}

void LineSegSlingshot::Animate()
{
   if (!m_iframe && (m_TimeReset != 0) && m_animations)
   {
      m_iframe = true;
   }
   else if (m_iframe && (m_TimeReset < m_physics->GetTimeMsec()))
   {
      m_iframe = false;
      m_TimeReset = 0;
   }
}

// Ported at: VisualPinball.Engine/VPT/Gate/GateHit.cs
//            VisualPinball.Engine/VPT/Gate/GateHitGenerator.cs
//            VisualPinball.Engine/VPT/Spinner/SpinnerHit.cs
//            VisualPinball.Unity/VisualPinball.Unity/VPT/Gate/GateCollider.cs
//            VisualPinball.Unity/VisualPinball.Unity/VPT/Gate/GateDisplacementSystem.cs

// Colliding part of the hanging wire/plate in object space, scaled by the gate length (derived from src/meshes/gate*.h).
// Used by the ball-tracking animation under all profiles, and by the contact collider under V10_9
void HitGate::GetLaminaShape(const GateType type, float& halfSpan, float& depth, float& halfThick)
{
   switch (type)
   {
   case GateWireW:
      halfSpan = 0.240f;
      depth = 0.352f;
      halfThick = 0.006f;
      break;
   case GateWireRectangle:
      halfSpan = 0.216f;
      depth = 0.341f;
      halfThick = 0.005f;
      break;
   case GateLongPlate:
      halfSpan = 0.161f;
      depth = 0.490f;
      halfThick = 0.005f;
      break;
   default:
      halfSpan = 0.236f;
      depth = 0.350f;
      halfThick = 0.005f;
      break;
   }
}

HitGate::HitGate(Gate* const pgate, const float height, PhysicProfile profile)
   : HitObject(pgate)
   , m_pgate(pgate)
   , m_lineseg { LineSeg(pgate), LineSeg(pgate) }
{
   const float radangle = ANGTORAD(pgate->m_d.m_rotation);
   const float sn = sinf(radangle);
   const float cs = cosf(radangle);

   float halfSpan, depth, halfThick;
   GetLaminaShape(pgate->m_d.m_type, halfSpan, depth, halfThick);
   GateMoverObject& mv = m_gateMover;
   SwingLamina& lm = mv.m_lamina;
   lm.m_tangent = Vertex2D(cs, sn);
   lm.m_normal = Vertex2D(-sn, cs); // a positive applied angle tips the wire/plate toward this side
   lm.m_center = pgate->m_d.m_vCenter;
   lm.m_pivotZ = height + pgate->m_d.m_zOffset;
   lm.m_halfSpan = halfSpan * pgate->m_d.m_length;
   lm.m_alongMin = 0.f;
   lm.m_alongMax = pgate->m_d.m_heightScale; // Real wire/plate height along its hanging direction
   lm.m_halfThick = halfThick * pgate->m_d.m_length;
   lm.m_zoneZLow = height;
   lm.m_zoneZHigh = height + (float)(2.0 * PHYS_SKIN);
   mv.m_axisHalfSpan = pgate->m_d.m_length * 0.5f; // legacy axis segment extent without its PHYS_SKIN extension (crossing Hit events)

   if (profile != PhysicProfile::V10_9)
   {
      const float halflength = pgate->m_d.m_length * 0.5f;

      m_lineseg[0].m_hitBBox.zlow = height;
      m_lineseg[0].m_hitBBox.zhigh = height + (float)(2.0 * PHYS_SKIN);
      m_lineseg[1].m_hitBBox.zlow = height;
      m_lineseg[1].m_hitBBox.zhigh = height + (float)(2.0 * PHYS_SKIN);

      m_lineseg[0].m_ObjType = eGate;
      m_lineseg[1].m_ObjType = eGate;

      m_lineseg[0].v2.x = pgate->m_d.m_vCenter.x + cs * (halflength + (float)PHYS_SKIN); //oversize by the ball radius
      m_lineseg[0].v2.y = pgate->m_d.m_vCenter.y + sn * (halflength + (float)PHYS_SKIN); //this will prevent clipping
      m_lineseg[0].v1.x = pgate->m_d.m_vCenter.x - cs * (halflength + (float)PHYS_SKIN); //through the edge of the
      m_lineseg[0].v1.y = pgate->m_d.m_vCenter.y - sn * (halflength + (float)PHYS_SKIN); //spinner

      m_lineseg[1].v1.x = m_lineseg[0].v2.x;
      m_lineseg[1].v1.y = m_lineseg[0].v2.y;
      m_lineseg[1].v2.x = m_lineseg[0].v1.x;
      m_lineseg[1].v2.y = m_lineseg[0].v1.y;

      m_lineseg[0].CalcNormalAndLength();
      m_lineseg[1].CalcNormalAndLength();
   }

   m_gateMover.m_angleMin = pgate->m_d.m_angleMin;
   m_gateMover.m_angleMax = pgate->m_d.m_angleMax;

   m_gateMover.m_angle = m_gateMover.m_angleMin;
   m_gateMover.m_anglespeed = 0.0f;
   m_gateMover.m_damping = powf(pgate->m_d.m_damping, (float)PHYS_FACTOR); // 0.996f;
   m_gateMover.m_gravityfactor = pgate->m_d.m_gravityfactor;

   m_gateMover.m_pgate = pgate;
   m_gateMover.m_pHitGate = this;
   m_gateMover.m_open = false;
   m_gateMover.m_forcedMove = false;
   m_gateMover.m_hitDirection = false;
   m_gateMover.UpdateZoneExtents();
   m_twoWay = false;
}

// Swinging lamina contact model (see collideex.h for the geometry description).
// Coordinates are expressed in the swing frame: u along the axis, s along
// m_normal, h below the pivot axis. The applied angle is the rotation of the
// lamina around the axis: a lamina point at distance "along" from the pivot
// sits at (s = along·sin(applied), h = -along·cos(applied)).

bool SwingLamina::IsInsideZone(const BallS& ball, const bool ballSized) const
{
   const float u = (ball.m_pos.x - m_center.x) * m_tangent.x + (ball.m_pos.y - m_center.y) * m_tangent.y;
   const float s = (ball.m_pos.x - m_center.x) * m_normal.x  + (ball.m_pos.y - m_center.y) * m_normal.y;
   if (!ballSized) // V10_8: a fixed PHYS_SKIN margin (the default ball radius) and the legacy z window
      return fabsf(u) <= m_halfSpan + (float)PHYS_SKIN && s >= m_sweepSMin - (float)PHYS_SKIN && s <= m_sweepSMax + (float)PHYS_SKIN && ball.m_pos.z >= m_zoneZLow && ball.m_pos.z <= m_zoneZHigh;
   // Everything the ball can touch: ball radius, lamina half thickness and the contact slack of EvalContact
   const float margin = ball.m_radius + m_halfThick + 2.f;
   return fabsf(u) <= m_halfSpan + margin && s >= m_sweepSMin - margin && s <= m_sweepSMax + margin && ball.m_pos.z >= GetSweepZLow() - margin && ball.m_pos.z <= GetSweepZHigh() + margin;
}

void SwingLamina::UpdateZone(const float appliedMin, const float appliedMax)
{
   // The lamina end sweep over the applied angle range (IsInsideZone adds the ball margin)
   const float e = max(fabsf(m_alongMin), fabsf(m_alongMax));
   float sMin = e * sinf(appliedMin);
   float sMax = e * sinf(appliedMax);
   if (sMin > sMax)
      std::swap(sMin, sMax);
   // The sweep may cover the interior extrema of sin at +-90 degrees
   if (appliedMax - appliedMin >= (float)(2. * M_PI) || (appliedMin <= (float)( M_PI / 2.0) && appliedMax >= (float)( M_PI / 2.0)))
      sMax = e;
   if (appliedMax - appliedMin >= (float)(2. * M_PI) || (appliedMin <= (float)(-M_PI / 2.0) && appliedMax >= (float)(-M_PI / 2.0)))
      sMin = -e;
   m_sweepSMin = sMin;
   m_sweepSMax = sMax;
}

// True when the ball touches the lamina at its current applied angle, giving
// the applied angle matching the contact (unclamped) and the normal from the
// lamina toward the ball. blocked is set when reaching that angle would sweep
// the lamina through the ball: the contact then presses the lamina in place
// instead of being followed.
bool SwingLamina::EvalContact(const BallS& ball, const float curApplied, float& applied, bool& blocked, Vertex3Ds& normal) const
{
   // The contact can only be real when the ball actually touches the lamina at
   // its current angle: the solve below also admits roots on the ball's other
   // side (lamina swung through the ball), which must not engage
   if (!Overlaps(ball, curApplied, normal, 2.f)) // slack: keeps a ball hovering at the contact boundary latched instead of flickering touch/no-touch
      return false;

   const float s = (ball.m_pos.x - m_center.x) * m_normal.x  + (ball.m_pos.y - m_center.y) * m_normal.y;
   const float h =  ball.m_pos.z - m_pivotZ;
   const float u = (ball.m_pos.x - m_center.x) * m_tangent.x + (ball.m_pos.y - m_center.y) * m_tangent.y;
   return SolveContact(s, h, u, ball.m_radius, curApplied, applied, blocked, normal);
}

// Solves the lamina applied angle matching the contact, picking the root
// closest to curApplied, and the normal from the lamina toward the ball.
// u is folded in as an offset to the closest point on the lamina (its ends
// count as contact points), shrinking the effective contact radius to sqrt(r*r-ue*ue)
bool SwingLamina::SolveContact(const float s, const float h, const float u, const float ballRadius, const float curApplied, float& applied, bool& blocked, Vertex3Ds& normal) const
{
   const float ue = u - clamp(u, -m_halfSpan, m_halfSpan); // distance past the lamina ends, along the axis
   const float r = ballRadius + m_halfThick;
   const float rEff2 = r * r - ue * ue;
   if (rEff2 <= 0.f)
      return false;
   const float re = sqrtf(rEff2);
   const float rv = sqrtf(s * s + h * h);
   if (rv < 1e-6f)
      return false;
   const float beta = atan2f(h, s);
   const float invRv = 1.f / rv;
   const float sinCurApplied = sinf(curApplied);
   // Roots are written a = beta + x. With cos(beta) = s/rv and sin(beta) = h/rv, the contact position along the lamina
   // (s*sin(a) - h*cos(a)) is rv*sin(x), its distance to the lamina plane (s*cos(a) + h*sin(a)) is rv*cos(x), and sin(a),
   // cos(a) follow from the angle addition: only the roots themselves need inverse trigonometric functions.

   // The candidate contact angles are ranked by how well they describe the
   // contact: an angle the lamina can reach without sweeping its body through
   // the ball is preferred, and among those an angle where the lamina stays
   // clear of the ball is preferred over one where it would still penetrate
   // (ball pressed into the lamina's swept disc: the least-bad rest is better
   // than none). blocked is set when every rest angle would sweep through the
   // ball: the contact then presses the lamina in place instead of being followed
   int bestKind = 2; // 0 = clear contact, 1 = penetrating contact, 2 = sweep-through
   float best = FLT_MAX, bestDiff = FLT_MAX, bestSin = 0.f, bestCos = 1.f;
   const auto pickBest = [&](const float a, const float cosX, const float sinX, const bool penetrating)
   {
      const float an = remainderf(a, (float)(2.0 * M_PI)); // = atan2f(sinf(a), cosf(a))
      const float sinA = (h * cosX + s * sinX) * invRv; // sin(beta + x)
      const int kind = SweepsBall(an, sinA, curApplied, sinCurApplied, s, rv, beta, ballRadius) ? 2 : (penetrating ? 1 : 0);
      const float d = fabsf(remainderf(an - curApplied, (float)(2.0 * M_PI))); // wrapped distance to the current angle // = fabsf(atan2f(sinf(an - curApplied), cosf(an - curApplied)))
      if (kind < bestKind || (kind == bestKind && d < bestDiff))
      {
         bestKind = kind;
         bestDiff = d;
         best = an;
         bestSin = sinA;
         bestCos = (s * cosX - h * sinX) * invRv; // cos(beta + x)
      }
   };
   // The lamina is a segment from the pivot along (sin a, -cos a): the ball
   // touches a face when its center is at R + half thickness of the plane with
   // the contact inside the segment. Face contacts need the ball center outside
   // the pivot's contact sphere.
   if (rv >= re)
   {
      // x = +-t or +-(pi - t) with cos(t) = re/rv: the contact is at +-rv*sin(t) = +-sqrt(rv*rv - re*re) along the lamina
      const float t = acosf(clamp(re * invRv, -1.f, 1.f));
      const float cosT = re * invRv;
      const float faceAlong = sqrtf((rv - re) * (rv + re));
      const float sinT = faceAlong * invRv;
      const float faceAngles[4] = { t, -t, (float)M_PI - t, -((float)M_PI - t) };
      const float faceCos[4] = { cosT, cosT, -cosT, -cosT };
      const float faceSin[4] = { sinT, -sinT, sinT, -sinT };
      for (int i = 0; i < 4; ++i)
      {
         const float along = (faceSin[i] >= 0.f) ? faceAlong : -faceAlong; // contact position along the lamina, from the pivot
         if (along < m_alongMin || along > m_alongMax)
            continue;
         pickBest(beta + faceAngles[i], faceCos[i], faceSin[i], false);
      }
   }
   // The ball can also touch the lamina ends like a wire (the hanging tip of a
   // gate wire/plate, both tips of a spinner plate).
   for (const float e : { m_alongMin, m_alongMax })
   {
      if (e == 0.f)
         continue;
      const float k = (s * s + h * h + e * e - re * re) / (2.f * e);
      if (fabsf(k) > rv)
         continue;
      // x = tr or pi - tr with sin(tr) = k/rv: the contact is at k along the lamina, at +-sqrt(rv*rv - k*k) from its plane
      const float tr = asinf(clamp(k * invRv, -1.f, 1.f));
      const float sinTr = k * invRv;
      const float rimDelta = sqrtf(max((rv - fabsf(k)) * (rv + fabsf(k)), 0.f));
      const float cosTr = rimDelta * invRv;
      const float off = k - clamp(k, m_alongMin, m_alongMax);
      const bool penetrating = rimDelta * rimDelta + off * off < (re - 0.25f) * (re - 0.25f); // the lamina's body penetrates the ball at this angle (same at both roots)
      pickBest(beta + tr, cosTr, sinTr, penetrating);
      pickBest(beta + ((float)M_PI - tr), -cosTr, sinTr, penetrating);
   }
   if (best == FLT_MAX)
      return false;
   blocked = (bestKind == 2);
   applied = best;
   const float sb = bestSin;
   const float cb = bestCos;
   const float along = s * sb - h * cb;
   const float delta = s * cb + h * sb;
   const float off = along - clamp(along, m_alongMin, m_alongMax); // from the closest point of the lamina toward the ball
   const float ns = delta * cb + off * sb, nh = delta * sb - off * cb;
   const float nl = sqrtf(ns * ns + nh * nh + ue * ue);
   if (nl < 1e-6f)
      return false;
   const float inv_nl = 1.f / nl;
   normal = Vertex3Ds(m_normal.x * (ns * inv_nl) + m_tangent.x * (ue * inv_nl), m_normal.y * (ns * inv_nl) + m_tangent.y * (ue * inv_nl), nh * inv_nl);
   return true;
}

bool SwingLamina::Overlaps(const BallS& ball, const float applied, Vertex3Ds& normal, const float slack, float* const penetration) const
{
   const float u = (ball.m_pos.x - m_center.x) * m_tangent.x + (ball.m_pos.y - m_center.y) * m_tangent.y;
   const float ue = u - clamp(u, -m_halfSpan, m_halfSpan); // distance past the lamina ends, along the axis
   const float s = (ball.m_pos.x - m_center.x) * m_normal.x + (ball.m_pos.y - m_center.y) * m_normal.y;
   const float h = ball.m_pos.z - m_pivotZ;
   const float r = ball.m_radius + m_halfThick + slack;
   const float ca = cosf(applied);
   const float sa = sinf(applied);
   const float delta = s * ca + h * sa; // distance to the lamina plane
   const float along = s * sa - h * ca; // contact position along the lamina
   const float off = along - clamp(along, m_alongMin, m_alongMax); // from the closest point of the lamina segment toward the ball
   const float ns = delta * ca + off * sa, nh = delta * sa - off * ca;
   const float nl = sqrtf(ns * ns + nh * nh + ue * ue);
   if (nl > r)
      return false;
   if (penetration)
      *penetration = r - slack - nl;
   if (nl < 1e-6f)
      normal = Vertex3Ds(m_normal.x, m_normal.y, 0.f);
   else
   {
      const float inv_nl = 1.f / nl;
      normal = Vertex3Ds(m_normal.x * (ns * inv_nl) + m_tangent.x * (ue * inv_nl), m_normal.y * (ns * inv_nl) + m_tangent.y * (ue * inv_nl), nh * inv_nl);
   }
   return true;
}

// True when rotating the lamina from curApplied to applied sweeps its
// centerline through the ball: reaching the solved angle would push the lamina
// through the ball instead of following it. The lamina contains the ball's
// direction when its angle is beta+90° (ball on the along>0 side) or beta-90°
// (along<0 side), and only while the ball is within that end's reach.
bool SwingLamina::SweepsBall(const float applied, const float sinApplied, const float curApplied, const float sinCurApplied, const float s, const float rv, const float beta, const float ballRadius) const
{
   const float d = applied - curApplied;
   if (d == 0.f)
      return false;
   if (m_alongMin == 0.f)
   {
      // One-ended lamina (gate wire/plate hanging from its axle): the tip is the
      // leading edge — a rest angle whose tip lands past the ball's center in
      // the swing direction pushes the wire/plate through the ball's side instead of resting on it
      const float tipS = m_alongMax * sinApplied;
      if ((tipS - m_alongMax * sinCurApplied) * (s - tipS) > 0.f)
         return true;
   }
   if (rv < 1e-6f)
      return false;
   const float re = ballRadius + m_halfThick;
   for (const float e : { m_alongMin, m_alongMax })
   {
      if (e == 0.f || rv > fabsf(e) + re)
         continue; // this end cannot reach the ball
      const float cross = e > 0.f ? beta + (float)(M_PI / 2.0) : beta - (float)(M_PI / 2.0);
      float rel = cross - curApplied;
      rel -= (float)(2.0 * M_PI) * floorf(rel / (float)(2.0 * M_PI)); // wrap to [0, 2pi)
      if ((d > 0.f && rel < d) || (d < 0.f && rel > (float)(2.0 * M_PI) + d))
         return true;
   }
   return false;
}

// Time at which the ball's straight-line motion reaches the contact distance of
// the lamina frozen at curApplied, or -1. Needed to catch fast balls that would
// jump through the contact region within a substep.
float SwingLamina::HitTestContact(const BallS& ball, const float dtime, const float curApplied, float& s, float& h, float& u) const
{
   const float u0 = (ball.m_pos.x - m_center.x) * m_tangent.x + (ball.m_pos.y - m_center.y) * m_tangent.y;
   const float ue = u0 - clamp(u0, -m_halfSpan, m_halfSpan);
   const float r = ball.m_radius + m_halfThick;
   const float rEff2 = r * r - ue * ue;
   if (rEff2 <= 0.f)
      return -1.0f;
   const float s0 =(ball.m_pos.x - m_center.x) * m_normal.x  + (ball.m_pos.y - m_center.y) * m_normal.y;
   const float h0 = ball.m_pos.z - m_pivotZ;
   const float vu = ball.m_vel.x * m_tangent.x + ball.m_vel.y * m_tangent.y;
   const float vs = ball.m_vel.x * m_normal.x  + ball.m_vel.y * m_normal.y;
   const float vh = ball.m_vel.z;

   const float re = sqrtf(rEff2);
   float bestT = FLT_MAX;
   // Lamina end rims (wire tip / plate edges), wire-like contact
   const float a = vs * vs + vh * vh;
   const float sca = sinf(curApplied);
   const float cca = cosf(curApplied);
   if (a > 1e-9f)
   {
      for (const float e : { m_alongMin, m_alongMax })
      {
         if (e == 0.f)
            continue;
         const float ws = e * sca, wh = -e * cca;
         const float b = (s0 - ws) * vs + (h0 - wh) * vh;
         const float c = (s0 - ws) * (s0 - ws) + (h0 - wh) * (h0 - wh) - re * re;
         const float disc = b * b - a * c;
         if (disc >= 0.f)
         {
            const float t = (-b - sqrtf(disc)) / a;
            if (t >= 0.f && t < bestT)
               bestT = t;
         }
      }
   }
   // Lamina faces: |signed distance to the plane| = r with the contact inside the segment
   const float d0 = s0 * cca + h0 * sca, dv = vs * cca + vh * sca;
   if (fabsf(dv) > 1e-9f)
   {
      for (const float side : { 1.f, -1.f })
      {
         const float t = (side * re - d0) / dv;
         if (t >= 0.f && t < bestT)
         {
            const float along = (s0 + vs * t) * sca - (h0 + vh * t) * cca;
            if (along >= m_alongMin && along <= m_alongMax)
               bestT = t;
         }
      }
   }
   if (bestT == FLT_MAX || bestT > dtime)
      return -1.0f;
   s = s0 + vs * bestT;
   h = h0 + vh * bestT;
   u = u0 + vu * bestT;
   return bestT;
}

float GateMoverObject::ClampAppliedAngle(const float appliedAngle) const
{
   if (m_pgate->m_d.m_twoWay)
   {
      const float c = clamp(appliedAngle, -m_angleMax, m_angleMax);
      return fabsf(c) < m_angleMin ? (appliedAngle >= 0.f ? m_angleMin : -m_angleMin) : c;
   }
   return clamp(appliedAngle, -m_angleMax, -m_angleMin); // one-way gates open toward -m_normal
}

void GateMoverObject::UpdateZoneExtents() { m_lamina.UpdateZone(-m_angleMax, m_pgate->m_d.m_twoWay ? m_angleMax : -m_angleMin); }

bool GateMoverObject::IsInCrossingRegion(const BallS& ball, float& s) const
{
   const float u = (ball.m_pos.x - m_lamina.m_center.x) * m_lamina.m_tangent.x + (ball.m_pos.y - m_lamina.m_center.y) * m_lamina.m_tangent.y;
               s = (ball.m_pos.x - m_lamina.m_center.x) * m_lamina.m_normal.x  + (ball.m_pos.y - m_lamina.m_center.y) * m_lamina.m_normal.y;
   // Along the axis: the legacy axis segment extent plus the actual ball radius (V10_8: PHYS_SKIN). In height: the wire/plate
   // sweep below the axle (V10_8: a fixed ball diameter window above the surface, counting balls passing below a high gate)
   return fabsf(u) <= m_axisHalfSpan + ball.m_radius && ball.m_pos.z + ball.m_radius >= m_lamina.GetSweepZLow() && ball.m_pos.z - ball.m_radius <= m_lamina.m_pivotZ;
}

int GateMoverObject::PushDirection(const float curApplied, const float s, const float h, const Vertex3Ds& normal, float& lever) const
{
   // lever: contact point displacement along the normal (wire/plate toward ball) per +1 rad of applied angle; the ball pushes
   // the wire/plate in the direction moving the contact point away from it
   const float ca = cosf(curApplied), sa = sinf(curApplied);
   const float contactAlong = clamp(s * sa - h * ca, m_lamina.m_alongMin, m_lamina.m_alongMax);
   const float ns = normal.x * m_lamina.m_normal.x + normal.y * m_lamina.m_normal.y;
   lever = contactAlong * (ca * ns + sa * normal.z);
   if (fabsf(lever) < 1e-3f)
      return 0; // contact on the pivot or at grazing incidence: cannot push
   return lever > 0.f ? -1 : 1;
}

void GateMoverObject::TrackAxisCrossings()
{
   // Keep only the balls still inside the crossing region, firing a Hit on each
   // axis-plane crossing like the legacy axis segment did
   size_t w = 0;
   for (size_t i = 0; i < m_balls.size(); ++i)
   {
      HitBall* const pball = m_balls[i];
      float s;
      if (FindIndexOf(m_physics->GetBalls(), pball) < 0 || pball->m_d.m_lockedInKicker || !IsInCrossingRegion(pball->m_d, s))
         continue;
      // Axis-plane crossing since the last step (a position on the plane counts as the -m_normal side, so a step landing exactly on it is not missed).
      // One-way gates only count crossings in their open direction (+m_normal to -m_normal) like the legacy collider: a ball rolling back out from under the lifted wire/plate fires no Hit
      if ((m_ballS[i] > 0.f) != (s > 0.f) && (m_pgate->m_d.m_twoWay || m_ballS[i] > 0.f))
         m_pHitGate->FireHitEvent(pball);
      m_balls[w] = pball;
      m_ballS[w] = s;
      ++w;
   }
   m_balls.resize(w);
   m_ballS.resize(w);
   for (HitBall* const pball : m_physics->GetBalls())
   {
      if (pball->m_d.m_lockedInKicker || FindIndexOf(m_balls, pball) >= 0)
         continue;
      float s;
      if (IsInCrossingRegion(pball->m_d, s))
      {
         m_balls.push_back(pball);
         m_ballS.push_back(s);
      }
   }
}

float HitGate::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   if (!m_enabled) return -1.0f;

   if (GetPhysicProfile() == PhysicProfile::V10_9)
   {
      // The interaction zone only identifies the balls that may touch the wire/plate:
      // the contact is evaluated and dragged by the mover. A rigid hit is reported
      // when the wire/plate cannot follow the ball (pushed beyond its limits), except on the closed side of a one-way
      // gate (pushed onto its stop), left to its one-sided blocking segment (see Gate::PhysicSetup)
      if (ball.m_lockedInKicker)
         return -1.0f;
      const bool twoWay = m_pgate->m_d.m_twoWay;
      const float curApplied = twoWay ? m_gateMover.m_angle : -m_gateMover.m_angle;
      float appliedAngle;
      bool blocked;
      Vertex3Ds normal;
      // Blocked contacts (wire/plate swung into the ball, e.g. falling back onto a following ball) are no rigid hits:
      // the mover stops the light wire/plate on the ball, which keeps its course
      if (m_gateMover.m_lamina.IsInsideZone(ball, true) && m_gateMover.m_lamina.EvalContact(ball, curApplied, appliedAngle, blocked, normal))
      {
         if (blocked)
            return -1.0f;
         const float evalAngle = m_gateMover.ClampAppliedAngle(appliedAngle);
         if (evalAngle == appliedAngle || (!twoWay && appliedAngle > evalAngle)) // can follow, or one-way closed side
            return -1.0f;
         float penetration;
         if (!m_gateMover.m_lamina.Overlaps(ball, evalAngle, coll.m_hitnormal, 0.f, &penetration))
            return -1.0f;
         if (ball.m_vel.Dot(coll.m_hitnormal) > C_LOWNORMVEL)
            return -1.0f; // already moving away from the wire/plate
         coll.m_hitdistance = -penetration; // pushed back out by Collide3DWall
         return 0.0f;
      }
      // Not touching yet: detect the ball sweeping into contact during the step, and report a rigid hit if it pushes the
      // wire/plate toward a limit it already stands on (it cannot get out of the ball's way)
      float s, h, u;
      const float t = m_gateMover.m_lamina.HitTestContact(ball, dtime, curApplied, s, h, u);
      if (t < 0.f || !m_gateMover.m_lamina.SolveContact(s, h, u, ball.m_radius, curApplied, appliedAngle, blocked, normal) || blocked)
         return -1.0f;
      float lever;
      const int dir = m_gateMover.PushDirection(curApplied, s, h, normal, lever);
      if (dir == 0 || (dir > 0 ? m_gateMover.ClampAppliedAngle(curApplied + 1e-3f) > curApplied : m_gateMover.ClampAppliedAngle(curApplied - 1e-3f) < curApplied))
         return -1.0f; // the wire/plate can follow: the mover handles it next step
      if (!twoWay && dir > 0)
         return -1.0f; // one-way closed side
      coll.m_hitnormal = normal;
      coll.m_hitdistance = 0.f;
      return t;
   }

   for (unsigned int i = 0; i < 2; ++i)
   {
      const float hittime = m_lineseg[i].HitTestBasic(ball, dtime, coll, false, true, false); // any face, lateral, non-rigid
      if (hittime >= 0.f)
      {
         // signal the Collide() function that the hit is on the front or back side
         coll.m_hitflag = !!i;

         return hittime;
      }
   }

   return -1.0f;
}

void HitGate::Collide(const CollisionEvent& coll)
{
   if (GetPhysicProfile() == PhysicProfile::V10_9)
   {
      // The wire/plate cannot follow the ball past its limits: reflect the ball on it at its clamped position, with the gate's
      // material read live (script changes apply). No Hit event: Hit events are the axis crossings (TrackAxisCrossings)
      coll.m_ball->Collide3DWall(coll.m_hitnormal, m_pgate->m_d.m_elasticity, 0.f, m_pgate->m_d.m_friction, ANGTORAD(m_pgate->m_d.m_scatter));
      return;
   }

   const float dot = coll.m_hitnormal.Dot(coll.m_ball->m_d.m_vel);
   const float h = m_pgate->m_d.m_zOffset * 0.5f;

   // linear speed = ball speed
   // angular speed = linear/radius (height of hit)
   // Same massless / no-energy-loss kinematic model as the spinner above
   // -- see HitSpinner::Collide for why this is intentional and what an
   // opt-in physical upgrade would look like
   float speed = fabsf(dot);
   // h is the height of the gate axis
   if (fabsf(h) > 1.0f) // avoid divide by zero
      speed /= h;

   m_gateMover.m_anglespeed = speed;
   if (!coll.m_hitflag && !m_twoWay)
   {
      m_gateMover.m_hitDirection = (dot > 0.f);
      m_gateMover.m_anglespeed *= (float)(1.0/50.0); // Give a little bounce-back
      return;                                        // Hit from back doesn't count if not two-way
   }

   m_gateMover.m_hitDirection = false;

   // We encoded which side of the gate the ball hit
   if (coll.m_hitflag && m_twoWay)
       m_gateMover.m_anglespeed = -m_gateMover.m_anglespeed;

   FireHitEvent(coll.m_ball);
}

void HitGate::CalcHitBBox()
{
   if (GetPhysicProfile() == PhysicProfile::V10_9)
   {
      // The lamina swept to both sides, plus its half thickness and the contact slack (see IsInsideZone; the ball's box adds its
      // radius): gates are static colliders, the box must hold whatever Gate.TwoWay and the angle limits become at runtime
      const SwingLamina& lm = m_gateMover.m_lamina;
      const float margin = lm.m_halfThick + 2.f;
      const float reach = max(fabsf(lm.m_alongMin), fabsf(lm.m_alongMax));
      m_hitBBox.left = m_hitBBox.right = lm.m_center.x;
      m_hitBBox.top = m_hitBBox.bottom = lm.m_center.y;
      for (int i = 0; i < 4; ++i)
      {
         const Vertex2D p = lm.m_center + lm.m_tangent * ((i & 1) ? lm.m_halfSpan + margin : -(lm.m_halfSpan + margin))
                          + lm.m_normal * ((i & 2) ? reach + margin : -(reach + margin));
         m_hitBBox.left   = min(m_hitBBox.left, p.x);
         m_hitBBox.right  = max(m_hitBBox.right, p.x);
         m_hitBBox.top    = min(m_hitBBox.top, p.y);
         m_hitBBox.bottom = max(m_hitBBox.bottom, p.y);
      }
      m_hitBBox.zlow  = lm.GetSweepZLow()  - margin;
      m_hitBBox.zhigh = lm.GetSweepZHigh() + margin;
      return;
   }

   // Bounding rect for both lines will be the same
   m_lineseg[0].CalcHitBBox();
   m_hitBBox = m_lineseg[0].m_hitBBox;
}

void HitGate::DrawUI(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList* drawList, bool fill) const
{
   if (GetPhysicProfile() == PhysicProfile::V10_9)
   {
      if (!m_enabled)
         return;
      const SwingLamina& lm = m_gateMover.m_lamina;
      const ImU32 lCol = ImGui::GetColorU32(ImGuiCol_PlotLines), fCol = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
      // Zone of a default size ball
      const float margin = DEFAULT_BALL_SIZE + lm.m_halfThick + 2.f;
      const float halfU = lm.m_halfSpan + margin;
      const float zoneSMin = lm.m_sweepSMin - margin, zoneSMax = lm.m_sweepSMax + margin;
      const Vertex2D p0
         = project(Vertex3Ds(lm.m_center.x - lm.m_tangent.x * halfU + lm.m_normal.x * zoneSMin, lm.m_center.y - lm.m_tangent.y * halfU + lm.m_normal.y * zoneSMin, lm.m_zoneZLow));
      const Vertex2D p1
         = project(Vertex3Ds(lm.m_center.x + lm.m_tangent.x * halfU + lm.m_normal.x * zoneSMin, lm.m_center.y + lm.m_tangent.y * halfU + lm.m_normal.y * zoneSMin, lm.m_zoneZLow));
      const Vertex2D p2
         = project(Vertex3Ds(lm.m_center.x + lm.m_tangent.x * halfU + lm.m_normal.x * zoneSMax, lm.m_center.y + lm.m_tangent.y * halfU + lm.m_normal.y * zoneSMax, lm.m_zoneZLow));
      const Vertex2D p3
         = project(Vertex3Ds(lm.m_center.x - lm.m_tangent.x * halfU + lm.m_normal.x * zoneSMax, lm.m_center.y - lm.m_tangent.y * halfU + lm.m_normal.y * zoneSMax, lm.m_zoneZLow));
      if (p0.x != FLT_MAX && p1.x != FLT_MAX && p2.x != FLT_MAX && p3.x != FLT_MAX)
      {
         if (fill)
            drawList->AddQuadFilled(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), ImVec2(p3.x, p3.y), fCol);
         drawList->AddQuad(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), ImVec2(p3.x, p3.y), lCol);
      }
      return;
   }

   m_lineseg[0].DrawUI(project, drawList, fill);
   m_lineseg[1].DrawUI(project, drawList, fill);
}


void GateMoverObject::UpdateDisplacements(const float dtime)
{
   const bool profile109 = GetPhysicProfile() == PhysicProfile::V10_9;
   // The balls push the wire/plate (visual only under 10.8, whose ball physics stay the legacy axis segments).
   // The wire/plate is light compared to the ball, so the contact is a one-sided constraint: a ball pushes it ahead but never
   // pulls it, it keeps its swing once the ball moves away, and a ball in its way stops it instead of being bounced. The
   // regular swing below (limits, EOS/BOS events, gravity, integration) then runs as for a free swing.
   // V10_9: the wire/plate takes the speed of the pushing ball.
   // V10_8: the push is capped at the axis kick of HitGate::Collide and only speeds the wire/plate up in its current
   // direction, except near its rest position where a ball inside it holds it on its stop. The swing, hence the limit
   // events, stay close to 10.8; only, the wire/plate no longer clips through a slow ball (it lifts as far as the ball
   // needs to pass under it) nor through a ball resting against it
   if (!m_forcedMove && m_pHitGate->m_enabled && dtime > 0.f)
   {
      if (profile109)
         TrackAxisCrossings();
      const bool twoWay = m_pgate->m_d.m_twoWay;
      const float sign = twoWay ? 1.f : -1.f; // applied angle (the rendered one) = sign * m_angle
      if (twoWay || !m_hitDirection) // the 10.8 one-way bounce-back swings the other way: left to the legacy swing
         for (HitBall* const pball : m_physics->GetBalls())
         {
            if (pball->m_d.m_lockedInKicker || !m_lamina.IsInsideZone(pball->m_d, profile109))
               continue;
            const float curApplied = sign * m_angle;
            float appliedAngle;
            bool blocked;
            Vertex3Ds normal;
            if (!m_lamina.EvalContact(pball->m_d, curApplied, appliedAngle, blocked, normal))
               continue;
            // The wire/plate reaches into the ball when its contact point moves along the normal faster than the ball
            const float s = (pball->m_d.m_pos.x - m_lamina.m_center.x) * m_lamina.m_normal.x + (pball->m_d.m_pos.y - m_lamina.m_center.y) * m_lamina.m_normal.y;
            const float h =  pball->m_d.m_pos.z - m_lamina.m_pivotZ;
            float lever;
            if (PushDirection(curApplied, s, h, normal, lever) == 0)
               continue; // contact on the pivot or at grazing incidence: cannot push
            const float minLever = 0.25f * m_lamina.m_alongMax;   // bounds the swing a contact close to the pivot gives
            const float effLever = lever >= 0.f ? max(lever, minLever) : min(lever, -minLever);
            const float wApplied = sign * m_anglespeed;
            const float ballSpeed = pball->m_d.m_vel.Dot(normal); // ball speed away from the wire/plate
            Vertex3Ds n;
            const bool penetrating = m_lamina.Overlaps(pball->m_d, curApplied, n); // inside the ball, not only touching it
            // V10_8: a ball only stops the wire/plate close to its rest position (holding it on its stop); higher up the
            // wire/plate keeps its legacy free swing, through the ball, so that its limit events stay the 10.8 ones
            const float restApplied = twoWay ? copysignf(m_angleMin, curApplied) : -m_angleMin;
            const bool holds = profile109 || (penetrating && fabsf(curApplied - restApplied) < (float)(20.0 * M_PI / 180.0));
            if (wApplied * lever > ballSpeed) // reaches into the ball: takes the ball's speed
            {
               float wPushed = ballSpeed / effLever;
               // Pushed against a limit: the wire/plate cannot follow (V10_9: HitGate::HitTest bounces the ball, on the closed
               // side of a one-way gate its blocking segment)
               if ((wPushed > 0.f && ClampAppliedAngle(curApplied + 1e-3f) <= curApplied) || (wPushed < 0.f && ClampAppliedAngle(curApplied - 1e-3f) >= curApplied))
                  wPushed = 0.f;
               bool apply = true;
               if (!profile109)
               {
                  // V10_8: no faster than the axis kick, and only slowed down or reversed when the ball holds it
                  const float hAxis = m_pgate->m_d.m_zOffset * 0.5f;
                  const float vs = pball->m_d.m_vel.x * m_lamina.m_normal.x + pball->m_d.m_vel.y * m_lamina.m_normal.y;
                  const float kick = fabsf(hAxis) > 1.0f ? fabsf(vs / hAxis) : fabsf(vs);
                  wPushed = clamp(wPushed, -kick, kick);
                  apply = holds || wApplied == 0.f || (wPushed * wApplied > 0.f && fabsf(wPushed) > fabsf(wApplied));
               }
               if (apply)
                  m_anglespeed = sign * wPushed;
            }
            // A wire/plate inside the ball is moved out to the contact angle closest to its current one, in the direction
            // leaving the ball at the contact (never over the ball: a ball pressing it on its stop leaves it there) and,
            // unless the ball holds it (V10_8), along its motion. A blocked contact (swung through) is left to the push
            if (penetrating && !blocked)
            {
               const float d = ClampAppliedAngle(appliedAngle) - curApplied;
               if (d * lever < 0.f && (holds || m_anglespeed == 0.f || d * sign * m_anglespeed > 0.f))
                  m_angle += sign * d;
            }
         }
   }
   else
   {
      m_balls.clear();
      m_ballS.clear();
   }
   // The one-way blocking segment stands for the wire/plate resting on its stop: enabled only while it is back at rest (a lifted
   // wire/plate never blocks: a ball stopped under it can always roll back out), the gate is collidable (HitGate::m_enabled, set by
   // Gate.Collidable/Open/Move), not opened/moved by the script, and one-way (Gate.TwoWay can change at runtime)
   if (m_pHitGate->m_pblockseg)
      m_pHitGate->m_pblockseg->m_enabled = m_pHitGate->m_enabled && !m_open && !m_pgate->m_d.m_twoWay && m_angle <= m_angleMin + 1e-4f;
   if (m_pgate->m_d.m_twoWay)
   {
      if (fabsf(m_angle) > m_angleMax)
      {
         if (m_angle < 0.0f)
            m_angle = -m_angleMax;
         else
            m_angle = m_angleMax;
         if (!m_atLimit) // once per stay at the limit (a ball holding the wire/plate against it pushes it there every step)
            m_pgate->FireVoidEventParm(DISPID_LimitEvents_EOS, fabsf(RADTOANG(m_anglespeed))); // send EOS event
         m_atLimit = true;
         if (!m_forcedMove)
         {
            m_anglespeed = -m_anglespeed;
            m_anglespeed *= m_damping * 0.8f; // just some extra damping to reduce the anglespeed a bit faster
         }
         else if (m_anglespeed > 0.0f)
            m_anglespeed = 0.0f;
      }
      if (fabsf(m_angle) < m_angleMin)
      {
         if (m_angle < 0.0f)
            m_angle = -m_angleMin;
         else
            m_angle = m_angleMin;
         if (!m_forcedMove)
         {
            m_anglespeed = -m_anglespeed;
            m_anglespeed *= m_damping * 0.8f; // just some extra damping to reduce the anglespeed a bit faster
         }
         else if (m_anglespeed < 0.0f)
            m_anglespeed = 0.0f;
      }
   }
   else
   {
      const float direction = m_hitDirection ? -1.f : 1.f;
      if (direction * m_angle > m_angleMax)
      {
         m_angle = direction * m_angleMax;
         if (!m_atLimit) // once per stay at the limit (see above)
            m_pgate->FireVoidEventParm(DISPID_LimitEvents_EOS, fabsf(RADTOANG(m_anglespeed))); // send EOS event
         m_atLimit = true;
         if (!m_forcedMove)
         {
            m_anglespeed = -m_anglespeed;
            m_anglespeed *= m_damping * 0.8f; // just some extra damping to reduce the anglespeed a bit faster
         }
         else if (m_anglespeed > 0.0f)
            m_anglespeed = 0.0f;
      }
      if (direction * m_angle < m_angleMin)
      {
         m_angle = direction * m_angleMin;
         m_pgate->FireVoidEventParm(DISPID_LimitEvents_BOS, fabsf(RADTOANG(m_anglespeed))); // send Park event
         if (!m_forcedMove)
         {
            m_anglespeed = -m_anglespeed;
            m_anglespeed *= m_damping * 0.8f; // just some extra damping to reduce the anglespeed a bit faster
         }
         else if (m_anglespeed < 0.0f)
            m_anglespeed = 0.0f;
      }
   }
   if (fabsf(m_angle) < m_angleMax)
      m_atLimit = false;
   if(m_anglespeed == 0.0f)
      m_forcedMove = false;

   m_angle += m_anglespeed * dtime;
}

void GateMoverObject::UpdateVelocities()
{
   if (!m_open)
   {
      if (fabsf(m_angle) < (m_angleMin+0.01f) && fabsf(m_anglespeed) < 0.01f)
      {
         // stop a bit earlier to prevent a nearly endless animation (especially for slow balls)
         m_angle = m_angleMin;
         m_anglespeed = 0.0f;
      }
      // Gravity pulls the wire/plate back to hanging vertical even at zero
      // speed: the contact drag can leave it lifted without residual speed
      // once the ball has moved away, and it must fall back to its stop
      const float restAngle = m_pgate->m_d.m_twoWay ? m_angleMin : (m_hitDirection ? -m_angleMin : m_angleMin);
      if (m_angle != restAngle)
      {
         m_anglespeed -= sinf(m_angle) * m_gravityfactor * (float)(PHYS_FACTOR / 100.0); // Center of gravity towards bottom of object, makes it stop vertical
         m_anglespeed *= m_damping;
      }
   }
}

// Ported at: VisualPinball.Engine/Physics/Hit3DPoly.cs
//            VisualPinball.Engine/VPT/Spinner/SpinnerHit.cs
//            VisualPinball.Engine/VPT/Spinner/SpinnerHitGenerator.cs
//            VisualPinball.Unity/VisualPinball.Unity/VPT/Spinner/SpinnerCollider.cs
//            VisualPinball.Unity/VisualPinball.Unity/VPT/Spinner/SpinnerDisplacementSystem.cs

HitSpinner::HitSpinner(Spinner* const pspinner, const float height, PhysicProfile profile)
   : HitObject(pspinner)
   , m_lineseg { LineSeg(pspinner), LineSeg(pspinner) }
{
   m_spinnerMover.m_pspinner = pspinner;

   const float halflength = pspinner->m_d.m_length * 0.5f;

   const float radangle = ANGTORAD(pspinner->m_d.m_rotation);
   const float sn = sinf(radangle);
   const float cs = cosf(radangle);

   // Height window: V10_9: the plate sweep around the axle, reached with the actual ball radius (m_ballRadiusHeightTolerance);
   // V10_8: a fixed ball diameter above the surface, whatever the axle height
   const bool profile109 = profile == PhysicProfile::V10_9;
   const float plateReach = (0.2813f + 0.0275f) * pspinner->m_d.m_length; // see the lamina below
   const float zlow = profile109 ? height + pspinner->m_d.m_height - plateReach : height;
   const float zhigh = profile109 ? height + pspinner->m_d.m_height + plateReach : height + (float)(2.0*PHYS_SKIN);
   m_lineseg[0].m_hitBBox.zlow = zlow;
   m_lineseg[0].m_hitBBox.zhigh = zhigh;
   m_lineseg[1].m_hitBBox.zlow = zlow;
   m_lineseg[1].m_hitBBox.zhigh = zhigh;
   m_lineseg[0].m_ballRadiusHeightTolerance = m_lineseg[1].m_ballRadiusHeightTolerance = profile109;

   m_lineseg[0].m_ObjType = eSpinner;
   m_lineseg[1].m_ObjType = eSpinner;

   // Oversize by the ball radius, this will prevent clipping through the edge of the spinner.
   // V10_9: by the actual ball radius at hit test time, V10_8: by PHYS_SKIN (the default ball radius)
   const float extension = profile109 ? 0.f : (float)PHYS_SKIN;
   m_lineseg[0].m_ballRadiusEndTolerance = m_lineseg[1].m_ballRadiusEndTolerance = profile109;
   m_lineseg[0].v2.x = pspinner->m_d.m_vCenter.x + cs*(halflength + extension);
   m_lineseg[0].v2.y = pspinner->m_d.m_vCenter.y + sn*(halflength + extension);
   m_lineseg[0].v1.x = pspinner->m_d.m_vCenter.x - cs*(halflength + extension);
   m_lineseg[0].v1.y = pspinner->m_d.m_vCenter.y - sn*(halflength + extension);
   m_lineseg[1].v1.x = m_lineseg[0].v2.x;
   m_lineseg[1].v1.y = m_lineseg[0].v2.y;
   m_lineseg[1].v2.x = m_lineseg[0].v1.x;
   m_lineseg[1].v2.y = m_lineseg[0].v1.y;

   m_lineseg[0].CalcNormalAndLength();
   m_lineseg[1].CalcNormalAndLength();

   // The swinging plate as a lamina centered on the axle (render mesh units,
   // scaled by the length): drives the ball-tracking plate animation under all
   // profiles while the axis segments keep handling the ball physics
   SwingLamina& lm = m_spinnerMover.m_lamina;
   lm.m_tangent = Vertex2D(cs, sn);
   lm.m_normal = Vertex2D(-sn, cs); // a positive applied angle tips the plate toward this side
   lm.m_center = pspinner->m_d.m_vCenter;
   lm.m_pivotZ = height + pspinner->m_d.m_height;
   lm.m_halfSpan =  0.3625f * pspinner->m_d.m_length;
   lm.m_alongMin = -0.2813f * pspinner->m_d.m_length;
   lm.m_alongMax =  0.2813f * pspinner->m_d.m_length;
   lm.m_halfThick = 0.0275f * pspinner->m_d.m_length;
   lm.m_zoneZLow  = lm.m_pivotZ - lm.m_alongMax - (float)PHYS_SKIN;
   lm.m_zoneZHigh = lm.m_pivotZ + lm.m_alongMax + (float)PHYS_SKIN;
   lm.UpdateZone(-(float)M_PI, (float)M_PI); // the plate sweeps the full circle
   m_spinnerMover.m_pHitSpinner = this;

   m_spinnerMover.m_angleMax = ANGTORAD(pspinner->m_d.m_angleMax);
   m_spinnerMover.m_angleMin = ANGTORAD(pspinner->m_d.m_angleMin);

   m_spinnerMover.m_angle = clamp(0.0f, m_spinnerMover.m_angleMin, m_spinnerMover.m_angleMax);
   m_spinnerMover.m_anglespeed = 0;
   // compute proper damping factor for physics framerate
   m_spinnerMover.m_damping = powf(pspinner->m_d.m_damping, (float)PHYS_FACTOR);

   m_spinnerMover.m_elasticity = pspinner->m_d.m_elasticity;
   m_spinnerMover.m_visible = pspinner->m_d.m_visible;
}

float HitSpinner::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   if (!m_enabled) return -1.0f;

   for (unsigned int i = 0; i < 2; ++i)
   {
      const float hittime = m_lineseg[i].HitTestBasic(ball, dtime, coll, false, true, false); // any face, lateral, non-rigid
      if (hittime >= 0.f)
      {
         // signal the Collide() function that the hit is on the front or back side
         coll.m_hitflag = !i;

         return hittime;
      }
   }

   return -1.0f;
}

void HitSpinner::Collide(const CollisionEvent& coll)
{
   const float dot = coll.m_hitnormal.Dot(coll.m_ball->m_d.m_vel);

   if (dot < 0.f) return; //hit from back doesn't count

   const float h = m_spinnerMover.m_pspinner->m_d.m_height*0.5f;
   // linear speed = ball speed
   // angular speed = linear/radius (height of hit)

   // h is the height of the spinner axis;
   // Since the spinner has no mass in our equation, the spot
   // h -coll.m_radius will be moving a at linear rate of
   // 'speed'.  We can calculate the angular speed from that.

   // NOTE: this is a deliberate kinematic shortcut, not an approximation
   // worth "fixing". The spinner inherits the ball's projected velocity
   // and the ball loses no energy on the hit -- which matches the way
   // real pinball spinners feel (a ~1-3 g paddle has so little inertia
   // that ball pass-through is essentially free) and matches what tables
   // tuned over decades expect. A physically correct upgrade would be:
   //     I = mass * (width^2 + height^2) / 12   (rectangle about its
   //                                             central horizontal axis)
   // and then resolve the collision via angular impulse, deducting the
   // corresponding linear impulse from the ball. That changes ball speed
   // through spinner lanes and shifts the timing of `Spin` events that
   // many tables script against, so it should be opt-in (e.g. behind a
   // per-table flag) rather than a default change

   m_spinnerMover.m_anglespeed = fabsf(dot); // use this until a better value comes along

   if (fabsf(h) > 1.0f) // avoid divide by zero
       m_spinnerMover.m_anglespeed /= h;
   m_spinnerMover.m_anglespeed *= m_spinnerMover.m_damping;

   // We encoded which side of the spinner the ball hit
   if (coll.m_hitflag)
       m_spinnerMover.m_anglespeed = -m_spinnerMover.m_anglespeed;
}

void SpinnerMoverObject::UpdateDisplacements(const float dtime)
{
   // The ball pushes the plate (visual only, all profiles: the axis segments keep handling the ball physics). The plate is
   // light compared to the ball, so the contact is a one-sided constraint: the ball pushes the plate ahead but never pulls
   // it back, and once the ball moves away the plate keeps the spin it was given (and the axis kick of HitSpinner::Collide):
   // it keeps turning forward instead of following the ball.
   // V10_9: a plate moving into a ball is stopped by it (e.g. a ball resting under it).
   // V10_8: the push is capped at the axis kick and only speeds the plate up in its current direction, so the spin a ball
   // leaves, hence the Spin events, stay close to 10.8 (a plate spinning into a ball passes through it, as before)
   if (dtime > 0.f && m_pHitSpinner->m_enabled)
   {
      const bool profile109 = GetPhysicProfile() == PhysicProfile::V10_9;
      for (HitBall* const pball : m_physics->GetBalls())
      {
         if (pball->m_d.m_lockedInKicker || !m_lamina.IsInsideZone(pball->m_d, profile109))
            continue;
         const float curApplied = -m_angle; // the plate renders RotateX(-m_angle)
         float appliedAngle;
         bool blocked;
         Vertex3Ds normal;
         if (!m_lamina.EvalContact(pball->m_d, curApplied, appliedAngle, blocked, normal))
            continue;
         // Rotating the plate by +1 (applied) moves its contact point by lever along the contact normal (from the plate
         // toward the ball): it reaches into the ball when it moves along the normal faster than the ball
         const float s = (pball->m_d.m_pos.x - m_lamina.m_center.x) * m_lamina.m_normal.x + (pball->m_d.m_pos.y - m_lamina.m_center.y) * m_lamina.m_normal.y;
         const float h =  pball->m_d.m_pos.z - m_lamina.m_pivotZ;
         const float ca = cosf(curApplied), sa = sinf(curApplied);
         const float contactAlong = clamp(s * sa - h * ca, m_lamina.m_alongMin, m_lamina.m_alongMax);
         const float ns = normal.x * m_lamina.m_normal.x + normal.y * m_lamina.m_normal.y;
         const float lever = contactAlong * (ca * ns + sa * normal.z);
         if (fabsf(lever) < 1e-3f)
            continue; // contact on the pivot or at grazing incidence: cannot push
         const float minLever = 0.25f * m_lamina.m_alongMax; // bounds the spin a contact close to the pivot gives
         const float effLever = lever >= 0.f ? max(lever, minLever) : min(lever, -minLever);
         const float wApplied = -m_anglespeed;
         const float ballSpeed = pball->m_d.m_vel.Dot(normal); // ball speed away from the plate
         if (wApplied * lever > ballSpeed) // the plate reaches into the ball: it takes the ball's speed
         {
            float wPushed = ballSpeed / effLever;
            if (!profile109)
            {
               // V10_8: never slowed down or reversed, and no faster than the axis kick of HitSpinner::Collide (the plate
               // may lag the ball, but the spin left to it, hence the Spin events, stays the 10.8 one)
               const float hAxis = m_pspinner->m_d.m_height * 0.5f;
               const float vs = pball->m_d.m_vel.x * m_lamina.m_normal.x + pball->m_d.m_vel.y * m_lamina.m_normal.y;
               const float kick = (fabsf(hAxis) > 1.0f ? fabsf(vs / hAxis) : fabsf(vs)) * m_damping;
               wPushed = clamp(wPushed, -kick, kick);
            }
            if (profile109 || wApplied == 0.f || (wPushed * wApplied > 0.f && fabsf(wPushed) > fabsf(wApplied)))
               m_anglespeed = -wPushed;
         }
         // A plate inside the ball is moved out to the contact angle closest to its current one, in the direction leaving
         // the ball at the contact (never over the ball) and, for V10_8, along the plate's motion
         Vertex3Ds n;
         if (!blocked && m_lamina.Overlaps(pball->m_d, curApplied, n))
         {
            float d = appliedAngle - curApplied;
            d -= (float)(2.0 * M_PI) * floorf(d / (float)(2.0 * M_PI) + 0.5f);
            if (d * lever < 0.f && (profile109 || m_anglespeed == 0.f || d * m_anglespeed < 0.f)) // applied angle is -m_angle
               m_angle -= d;
         }
      }
   }
   if (m_pspinner->m_d.m_angleMin != m_pspinner->m_d.m_angleMax) // blocked spinner, limited motion spinner
   {
      m_angle += m_anglespeed * dtime;

      if (m_angle > m_angleMax)
      {
         m_angle = m_angleMax;
         m_pspinner->FireVoidEventParm(DISPID_LimitEvents_EOS, fabsf(RADTOANG(m_anglespeed))); // send EOS event

         if (m_anglespeed > 0.f)
            m_anglespeed *= -0.005f - m_elasticity;
      }
      if (m_angle < m_angleMin)
      {
         m_angle = m_angleMin;

         m_pspinner->FireVoidEventParm(DISPID_LimitEvents_BOS, fabsf(RADTOANG(m_anglespeed))); // send Park event

         if (m_anglespeed < 0.f)
            m_anglespeed *= -0.005f - m_elasticity;
      }
   }
   else
   {
      const float target = (m_anglespeed > 0.f) ?
         ((m_angle < (float)M_PI) ? (float)M_PI : (float)(3.0*M_PI))
         :
         ((m_angle < (float)M_PI) ? (float)(-M_PI) : (float)M_PI);

      m_angle += m_anglespeed * dtime;

      if (m_anglespeed > 0.f)
      {
         if (m_angle > target)
            m_pspinner->FireGroupEvent(DISPID_SpinnerEvents_Spin);
      }
      else
      {
         if (m_angle < target)
            m_pspinner->FireGroupEvent(DISPID_SpinnerEvents_Spin);
      }

      while (m_angle > (float)(2.0*M_PI))
         m_angle -= (float)(2.0*M_PI);
      while (m_angle < 0.0f)
         m_angle += (float)(2.0*M_PI);
   }
}

void SpinnerMoverObject::UpdateVelocities()
{
   m_anglespeed -= sinf(m_angle) * (float)(0.0025 * PHYS_FACTOR); // Center of gravity towards bottom of object, makes it stop vertical

   m_anglespeed *= m_damping;
}

void HitSpinner::CalcHitBBox()
{
   // Bounding rect for both lines will be the same
   m_lineseg[0].CalcHitBBox();
   m_hitBBox = m_lineseg[0].m_hitBBox;
}

void HitSpinner::DrawUI(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList* drawList, bool fill) const
{
   m_lineseg[0].DrawUI(project, drawList, fill);
   m_lineseg[1].DrawUI(project, drawList, fill);
}


void Hit3DPoly::Init(Vertex3Ds * const rgv, const int count)
{
   m_rgv = rgv;
   m_cvertex = count;

   m_normal.x = 0.f;
   m_normal.y = 0.f;
   m_normal.z = 0.f;

   // Newell's method for normal computation
   for (int i = 0; i < m_cvertex; ++i)
   {
      const int m = (i < m_cvertex - 1) ? (i + 1) : 0;

      m_normal.x += (m_rgv[i].y - m_rgv[m].y) * (m_rgv[i].z + m_rgv[m].z);
      m_normal.y += (m_rgv[i].z - m_rgv[m].z) * (m_rgv[i].x + m_rgv[m].x);
      m_normal.z += (m_rgv[i].x - m_rgv[m].x) * (m_rgv[i].y + m_rgv[m].y);
   }

   const float sqr_len = m_normal.x * m_normal.x + m_normal.y * m_normal.y + m_normal.z * m_normal.z;
   const float inv_len = (sqr_len > 0.0f) ? -1.0f / sqrtf(sqr_len) : 0.0f; // NOTE: normal is flipped! Thus we need vertices in CCW order
   m_normal.x *= inv_len;
   m_normal.y *= inv_len;
   m_normal.z *= inv_len;

   // HitTest's inside test projects the polygon onto XY: use HitTriangle or HitPlane for tilted polygons
   assert(fabsf(m_normal.z) > 0.5f);

   m_elasticity = 0.3f;
   SetFriction(0.3f);
   m_scatter = 0.f;
}

Hit3DPoly::Hit3DPoly(IEditable* const editable, Vertex3Ds* const rgv, const int count)
   : HitObject(editable)
{
    Init(rgv, count);
}

Hit3DPoly::Hit3DPoly(IEditable* const editable, const float x, const float y, const float z, const float r, const int sections) // creates a circular hit poly
   : HitObject(editable)
{
   Vertex3Ds * const rgv3d = new Vertex3Ds[sections];

   const float inv_sections = (float)(M_PI*2.0) / (float)sections;

   for (int i = 0; i < sections; ++i)
   {
      const float angle = inv_sections * (float)i;

      rgv3d[i].x = x + sinf(angle) * r;
      rgv3d[i].y = y + cosf(angle) * r;
      rgv3d[i].z = z;
   }

   Init(rgv3d, sections);
}

Hit3DPoly::~Hit3DPoly()
{
   delete[] m_rgv;
}

float Hit3DPoly::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   if (!m_enabled) return -1.0f;

   const float bnv = m_normal.Dot(ball.m_vel); // speed in Normal-vector direction

   if ((m_ObjType != eTrigger) && (bnv > C_LOWNORMVEL)) // return if clearly ball is receding from object
      return -1.0f;

   // Point on the ball that will hit the polygon, if it hits at all
   Vertex3Ds hitPos = ball.m_pos - ball.m_radius * m_normal; // nearest point on ball ... projected radius along norm

   const float bnd = m_normal.Dot(hitPos - m_rgv[0]); // distance from plane to ball

   bool bUnHit = (bnv > C_LOWNORMVEL);
   const bool inside = (bnd <= 0.f);                  // in ball inside object volume

   const bool rigid = (m_ObjType != eTrigger);
   const bool profile109 = GetPhysicProfile() == PhysicProfile::V10_9;
   float hittime;
   bool isContact = false;
   if (rigid) //rigid polygon
   {
      if (bnd < -ball.m_radius/**2.0f*/) return -1.0f; // (ball normal distance) excessive penetration of object skin ... no collision HACK //!! *2 necessary?

      if (bnd <= (float)PHYS_TOUCH)
      {
         if (profile109)
         {
            if (fabsf(bnv) <= C_CONTACTVEL && bnd > (float)(-PHYS_TOUCH)) // deeper: collide, so the embed corrections push it out
            {
               hittime = 0;
               isContact = true;
            }
            else if (inside)
               hittime = 0; // zero time for rigid fast bodies
            else
               hittime = bnd / -bnv;
         }
         else
         {
            // V10_8: no contact band on poly colliders, slow shallow touches reported a fake hittime instead (see physconst.h)
            if (inside
               || (fabsf(bnv) > C_CONTACTVEL) // fast velocity, return zero time
               //zero time for rigid fast bodies
               || (bnd <= (float)(-PHYS_TOUCH))) // slow moving but embedded
               hittime = 0;
            else
               hittime = bnd * (float)(1.0 / (2.0 * PHYS_TOUCH))
                  + 0.5f; // don't compete for fast zero time events //!! TODO: >= 0.5 never fits the 1 ms step of 0.1 VPT, i.e. no hit; kept for compatibility (like that since the physmod changes)
         }
      }
      else if (fabsf(bnv) > C_LOWNORMVEL)           // not velocity low?
          hittime = bnd / -bnv;                     // rate ok for safe divide 
      else
          return -1.0f;                             // wait for touching
   }
   else //non-rigid polygon
   {
      if (bnv * bnd >= 0.f)                         // outside-receding || inside-approaching
      {
         if (//(m_ObjType != eTrigger) ||           // not a trigger? // always false due to rigid test
            (!ball.m_vpVolObjs) ||                  // temporary ball
            // if trigger, then check:
            (fabsf(bnd) >= ball.m_radius*0.5f) ||   // not too close ... nor too far away
            (profile109 && fabsf(bnd) <= C_VOLUME_EDGE_TOL) || // V10_9: on the edge, e.g. left there by the last event
            (inside != (FindIndexOf(*(ball.m_vpVolObjs), m_obj) < 0))) // ...ball outside and hit set or ball inside and no hit set
            return -1.0f;

         hittime = 0;
         bUnHit = !inside; // ball on outside is UnHit, otherwise it's a Hit
      }
      else
      {
         hittime = bnd / -bnv;
         if (profile109 && ball.m_vpVolObjs)
         {
            // V10_9: only the crossing the volume state expects (leaving if the ball is in the volume, entering if not).
            // The other one is the event just processed, the ball being still on the edge: it was skipped by moving the ball forward
            bUnHit = (bnv > 0.f);
            if (bUnHit == (FindIndexOf(*(ball.m_vpVolObjs), m_obj) < 0))
               return -1.0f;
         }
      }
   }

   if (infNaN(hittime) || hittime < 0.f || hittime > dtime) return -1.0f; // time is outside this frame ... no collision

   hitPos += hittime * ball.m_vel; // advance hit point to contact

   // Do a point in poly test, using the xy plane, to see if the hit point is inside the polygon
   //this need to be changed to a point in polygon on 3D plane

   float x2 = m_rgv[0].x;
   float y2 = m_rgv[0].y;
   bool hx2 = (hitPos.x >= x2);
   bool hy2 = (hitPos.y <= y2);
   int crosscount = 0; // count of lines which the hit point is to the left of
   for (int i = 0; i < m_cvertex; i++)
   {
      const float x1 = x2;
      const float y1 = y2;
      const bool hx1 = hx2;
      const bool hy1 = hy2;

      const int j = (i < m_cvertex - 1) ? (i + 1) : 0;
      x2 = m_rgv[j].x;
      y2 = m_rgv[j].y;
      hx2 = (hitPos.x >= x2);
      hy2 = (hitPos.y <= y2);

      if ((y1 == y2) ||
         (hy1 && hy2) || (!hy1 && !hy2) || // if out of y range, forget about this segment
         (hx1 && hx2)) // Hit point is on the right of the line
         continue;

      if (!hx1 && !hx2)
      {
         crosscount ^= 1;
         continue;
      }

      if (x2 == x1)
      {
         if (!hx2)
            crosscount ^= 1;
         continue;
      }

      // Now the hard part - the hit point is in the line bounding box

      if (x2 - (y2 - hitPos.y)*(x1 - x2) / (y1 - y2) > hitPos.x)
         crosscount ^= 1;
   }

   if (crosscount & 1)
   {
      coll.m_hitnormal = m_normal;

      if (!rigid)                 // non rigid body collision? return direction
         coll.m_hitflag = bUnHit; // UnHit signal -> is receding from outside target

      coll.m_hitdistance = bnd; // 3dhit actual contact distance ...
      //coll.m_hitRigid = rigid;  // collision type

      if (profile109)
      {
         coll.m_isContact = isContact;
         if (isContact)
            coll.m_hit_org_normalvelocity = bnv;
      }

      return hittime;
   }

   return -1.0f;
}

void Hit3DPoly::Collide(const CollisionEvent& coll)
{
   HitBall* const pball = coll.m_ball;
   const Vertex3Ds& hitnormal = coll.m_hitnormal;

   if (m_ObjType != eTrigger)
   {
      const float dot = -(hitnormal.Dot(pball->m_d.m_vel));

      pball->Collide3DWall(m_normal, m_elasticity, m_elasticityFalloff, m_friction, m_scatter);

      if (m_obj && m_fe && dot >= m_threshold)
      {
          if (m_ObjType == ePrimitive) // FIXME Primitive but also Ramp or Rubbers
          {
             m_obj->m_currentHitThreshold = dot;
             FireHitEvent(pball);
          }
          else if (m_ObjType == eHitTarget && ((HitTarget*)m_obj)->m_d.m_isDropped == false)
          {
             ((HitTarget*)m_obj)->m_hitEvent = true;
             m_obj->m_currentHitThreshold = dot;
             FireHitEvent(pball);
          }
      }
   }
   else // trigger:
   {
      if (!pball->m_d.m_vpVolObjs) return;

      const int i = FindIndexOf(*(pball->m_d.m_vpVolObjs), m_obj); // if -1 then not in objects volume set (i.e not already hit)

      if ((!coll.m_hitflag) == (i < 0)) // Hit == NotAlreadyHit
      {
         if (GetPhysicProfile() != PhysicProfile::V10_9)       // V10_9: the hit tests do not report the edge just crossed again
            pball->m_d.m_pos += STATICTIME * pball->m_d.m_vel; // move ball slightly forward

         if (i < 0)
         {
            pball->m_d.m_vpVolObjs->push_back(m_obj);
            ((Trigger*)m_obj)->OnHit(true);
         }
         else
         {
            pball->m_d.m_vpVolObjs->erase(pball->m_d.m_vpVolObjs->begin() + i);
            ((Trigger*)m_obj)->OnHit(false);
         }
      }
   }
}

void Hit3DPoly::CalcHitBBox()
{
   m_hitBBox.left = m_rgv[0].x;
   m_hitBBox.right = m_rgv[0].x;
   m_hitBBox.top = m_rgv[0].y;
   m_hitBBox.bottom = m_rgv[0].y;
   m_hitBBox.zlow = m_rgv[0].z;
   m_hitBBox.zhigh = m_rgv[0].z;

   for (int i = 1; i < m_cvertex; i++)
   {
      m_hitBBox.left = min(m_rgv[i].x, m_hitBBox.left);
      m_hitBBox.right = max(m_rgv[i].x, m_hitBBox.right);
      m_hitBBox.top = min(m_rgv[i].y, m_hitBBox.top);
      m_hitBBox.bottom = max(m_rgv[i].y, m_hitBBox.bottom);
      m_hitBBox.zlow = min(m_rgv[i].z, m_hitBBox.zlow);
      m_hitBBox.zhigh = max(m_rgv[i].z, m_hitBBox.zhigh);
   }
}

void Hit3DPoly::DrawUI(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList* drawList, bool fill) const
{
   if (m_enabled)
   {
      const ImU32 lCol = ImGui::GetColorU32(ImGuiCol_PlotLines), fCol = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
      if (fill)
      {
         if (m_triIndices.empty())
         {
            vector<RenderVertex> vvertex(m_cvertex);
            vector<unsigned int> vpoly(m_cvertex);
            for (int i = 0; i < m_cvertex; i++)
            {
               vvertex[i].set(m_rgv[i]);
               vpoly[i] = i;
            }
            PolygonToTriangles(vvertex, vpoly, m_triIndices, true);
         }
         for (size_t i = 0; i < m_triIndices.size(); i += 3)
         {
            const Vertex2D p0 = project(m_rgv[m_triIndices[i]]);
            const Vertex2D p1 = project(m_rgv[m_triIndices[i + 1]]);
            const Vertex2D p2 = project(m_rgv[m_triIndices[i + 2]]);
            drawList->AddTriangleFilled(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), fCol);
         }
      }
      for (int i = 0; i < m_cvertex; i++)
      {
         const Vertex2D p0 = project(m_rgv[i]);
         const Vertex2D p1 = project(m_rgv[(i + 1) % m_cvertex]);
         drawList->AddLine(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), lCol);
      }
   }
}

// Ported at: VisualPinball.Engine/Physics/HitTriangle.cs
//            VisualPinball.Unity/VisualPinball.Unity/Physics/Collider/TriangleCollider.cs

HitTriangle::HitTriangle(IEditable* const editable, const Vertex3Ds rgv[3], const PhysicProfile profile)
   : HitObject(editable)
{
   m_rgv[0] = rgv[0];
   m_rgv[1] = rgv[1];
   m_rgv[2] = rgv[2];

   // due to the swapping of the order of e0 and e1,
   // the vertices must be passed in counterclockwise order
   // (but rendering uses clockwise order!)
   const Vertex3Ds e0 = m_rgv[2] - m_rgv[0];
   const Vertex3Ds e1 = m_rgv[1] - m_rgv[0];
   m_normal = CrossProduct(e0, e1);
   m_physicProfile = profile; // Before PhysicsEngine::AddCollider: the normal below depends on it
   if (profile == PhysicProfile::V10_9)
   {
      // The normal error is the vertex precision over the smallest height (|e0 x e1| / longest edge): e.g. ~0.1 rad for a
      // 1000 VPU long, 0.001 high sliver (float precision ~1e-4 at that range). Thinner than C_THIN_TRIANGLE_HEIGHT: dropped
      // (its edges/neighbors cover its sliver of area)
      const float ls = m_normal.LengthSquared();
      const float maxEdgeSq = max(max(e0.LengthSquared(), e1.LengthSquared()), (m_rgv[2] - m_rgv[1]).LengthSquared());
      if (ls <= (float)(C_THIN_TRIANGLE_HEIGHT * C_THIN_TRIANGLE_HEIGHT) * maxEdgeSq)
         m_normal.SetZero();
      else
         m_normal /= sqrtf(ls);
   }
   else
      m_normal.NormalizeSafe(); // V10_8 kept thin triangles (degenerate only for exactly null normals)

   m_elasticity = 0.3f;
   SetFriction(0.3f);
   m_scatter = 0.f;
}

float HitTriangle::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   assert(!IsDegenerate());
   if (!m_enabled) return -1.0f;

   const float bnv = m_normal.Dot(ball.m_vel); // speed in Normal-vector direction

   if (bnv > C_CONTACTVEL)                     // return if clearly ball is receding from object
      return -1.0f;

   // Point on the ball that will hit the polygon, if it hits at all
   Vertex3Ds hitPos = ball.m_pos - ball.m_radius * m_normal; // nearest point on ball ... projected radius along norm

   const float bnd = m_normal.Dot(hitPos - m_rgv[0]); // distance from plane to ball

   if (bnd < -ball.m_radius/**2.0f*/) //!! *2 necessary?
      return -1.0f; // (ball normal distance) excessive penetration of object skin ... no collision HACK

   bool isContact = false;
   float hittime;

   if (bnd <= (float)PHYS_TOUCH)
   {
      if (fabsf(bnv) <= C_CONTACTVEL)
      {
         hittime = 0;
         isContact = true;
      }
      else if (bnd <= 0.f)
         hittime = 0;                            // zero time for rigid fast bodies
      else
         hittime = bnd / -bnv;
   }
   else if (fabsf(bnv) > C_LOWNORMVEL)           // not velocity low?
      hittime = bnd / -bnv;                      // rate ok for safe divide 
   else
      return -1.0f;                              // wait for touching

   if (infNaN(hittime) || hittime < 0.f || hittime > dtime)
      return -1.0f;	// time is outside this frame ... no collision

   hitPos += hittime * ball.m_vel; // advance hit point to contact

   // check if hitPos is within the triangle

   // Compute vectors
   const Vertex3Ds v0 = m_rgv[2] - m_rgv[0];
   const Vertex3Ds v1 = m_rgv[1] - m_rgv[0];
   const Vertex3Ds v2 = hitPos - m_rgv[0];

   // Compute dot products
   const float dot00 = v0.Dot(v0);
   const float dot01 = v0.Dot(v1);
   const float dot02 = v0.Dot(v2);
   const float dot11 = v1.Dot(v1);
   const float dot12 = v1.Dot(v2);

   // Compute barycentric coordinates
   const float invDenom = 1.0f / (dot00 * dot11 - dot01 * dot01);
   const float u = (dot11 * dot02 - dot01 * dot12) * invDenom;
   const float v = (dot00 * dot12 - dot01 * dot02) * invDenom;

   // Check if point is in triangle
   if ((u >= 0.f) && (v >= 0.f) && (u + v <= 1.f))
   {
      coll.m_hitnormal = m_normal;

      coll.m_hitdistance = bnd; // 3dhit actual contact distance ...
      //coll.m_hitRigid = true; // collision type

      coll.m_isContact = isContact;
      if(isContact)
         coll.m_hit_org_normalvelocity = bnv;

      return hittime;
   }
   else
      return -1.0f;
}

void HitTriangle::Collide(const CollisionEvent& coll)
{
   HitBall* const pball = coll.m_ball;
   const Vertex3Ds& hitnormal = coll.m_hitnormal;

   const float dot = -(hitnormal.Dot(pball->m_d.m_vel));

   pball->Collide3DWall(m_normal, m_elasticity, m_elasticityFalloff, m_friction, m_scatter);

   if (m_obj && m_fe && dot >= m_threshold)
   {
      if (m_ObjType == ePrimitive) // FIXME Primitive but also Ramp or Rubbers
      {
         m_obj->m_currentHitThreshold = dot;
         FireHitEvent(pball);
      }
      else if (m_ObjType == eHitTarget && ((HitTarget*)m_obj)->m_d.m_isDropped == false)
      {
          ((HitTarget*)m_obj)->m_hitEvent = true;
          m_obj->m_currentHitThreshold = dot;
          FireHitEvent(pball);
      }
   }
}

void HitTriangle::CalcHitBBox()
{
   m_hitBBox.left   = min(m_rgv[0].x, min(m_rgv[1].x, m_rgv[2].x));
   m_hitBBox.right  = max(m_rgv[0].x, max(m_rgv[1].x, m_rgv[2].x));
   m_hitBBox.top    = min(m_rgv[0].y, min(m_rgv[1].y, m_rgv[2].y));
   m_hitBBox.bottom = max(m_rgv[0].y, max(m_rgv[1].y, m_rgv[2].y));
   m_hitBBox.zlow   = min(m_rgv[0].z, min(m_rgv[1].z, m_rgv[2].z));
   m_hitBBox.zhigh  = max(m_rgv[0].z, max(m_rgv[1].z, m_rgv[2].z));
}

void HitTriangle::DrawUI(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList* drawList, bool fill) const
{
   if (m_enabled)
   {
      const ImU32 fCol = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
      const Vertex2D p0 = project(Vertex3Ds(m_rgv[0].x, m_rgv[0].y, m_rgv[0].z));
      const Vertex2D p1 = project(Vertex3Ds(m_rgv[1].x, m_rgv[1].y, m_rgv[1].z));
      const Vertex2D p2 = project(Vertex3Ds(m_rgv[2].x, m_rgv[2].y, m_rgv[2].z));
      if (p0.x != FLT_MAX && p1.x != FLT_MAX && p2.x != FLT_MAX)
      {
         if (fill)
            drawList->AddTriangleFilled(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), fCol);
         else
            drawList->AddTriangle(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), fCol);
      }
   }
}


// Ported at: VisualPinball.Engine/Physics/HitPlane.cs
//            VisualPinball.Unity/VisualPinball.Unity/Physics/Collider/PlaneCollider.cs

float HitPlane::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   if (!m_enabled) return -1.0f;

   //PLOGD << "HitPlane test - " << pball->m_pos.z << ' ' << pball->m_vel.z;

   const float bnv = m_normal.Dot(ball.m_vel); // speed in normal direction

   if (bnv > C_CONTACTVEL)                     // return if clearly ball is receding from object
      return -1.0f;

   const float bnd = m_normal.Dot(ball.m_pos) - ball.m_radius - m_d; // distance from plane to ball surface

   if (bnd < ball.m_radius*-2.0f) //!! solely responsible for ball through playfield?? check other places, too (radius*2??)
      return -1.0f; // excessive penetration of plane ... no collision HACK

   float hittime;
   bool isContact = false;
   if (GetPhysicProfile() == PhysicProfile::V10_9)
   {
      if (bnd <= (float)PHYS_TOUCH)
      {
         if (fabsf(bnv) <= C_CONTACTVEL && bnd >= (float)(-PHYS_TOUCH)) // deeper: collide, so the embed corrections push it out
         {
            hittime = 0;
            isContact = true;
         }
         else if (bnd <= 0.f)
            hittime = 0; // zero time for rigid fast bodies
         else
            hittime = bnd / -bnv;
      }
      else if (fabsf(bnv) > C_LOWNORMVEL) // not velocity low?
         hittime = bnd / -bnv; // rate ok for safe divide
      else
         return -1.0f; // wait for touching
   }
   else
   {
      // V10_8: the contact band was |bnd| <= PHYS_TOUCH at |bnv| <= C_CONTACTVEL, deep embeds collided
      if (fabsf(bnv) <= C_CONTACTVEL)
      {
         if (fabsf(bnd) <= (float)PHYS_TOUCH)
         {
            coll.m_isContact = true;
            coll.m_hitnormal = m_normal;
            coll.m_hit_org_normalvelocity = bnv; // remember original normal velocity
            coll.m_hitdistance = bnd;
            //coll.m_hitRigid = true;
            return 0.0f; // hittime is ignored for contacts
         }
         else
            return -1.0f; // large distance, small velocity -> no hit
      }

      hittime = bnd / -bnv; // rate ok for safe divide
      if (hittime < 0.f)
         hittime = 0.0f; // already penetrating? then collide immediately
   }

   if (infNaN(hittime) || hittime < 0.f || hittime > dtime)
      return -1.0f;        // time is outside this frame ... no collision

   coll.m_hitnormal = m_normal;
   coll.m_hitdistance = bnd; // actual contact distance
   //coll.m_hitRigid = true; // collision type

   if (GetPhysicProfile() == PhysicProfile::V10_9)
   {
      coll.m_isContact = isContact;
      if (isContact)
         coll.m_hit_org_normalvelocity = bnv; // remember original normal velocity
   }

   return hittime;
}

void HitPlane::Collide(const CollisionEvent& coll)
{
   //PLOGD << "Playfield COLLISION - ("
   //      << coll.m_ball->m_d.m_pos.x << ' ' << coll.m_ball->m_d.m_pos.y << ' ' << coll.m_ball->m_d.m_pos.z << ") - ("
   //      << coll.m_ball->m_d.m_vel.x << ' ' << coll.m_ball->m_d.m_vel.y << ' ' << coll.m_ball->m_d.m_vel.z << ')';
   coll.m_ball->Collide3DWall(coll.m_hitnormal, m_elasticity, m_elasticityFalloff, m_friction, m_scatter);

#ifdef C_EMBEDSHOT_PLANE
   // if ball has penetrated, push it out of the plane
   const float bnd = m_normal.Dot(coll.m_ball->m_d.m_pos) - coll.m_ball->m_d.m_radius - m_d; // distance from plane to ball surface
   if (bnd < 0.f)
      coll.m_ball->m_d.m_pos -= bnd * m_normal;
#endif
}

// Ported at: VisualPinball.Engine/Physics/HitLine3D.cs
//            VisualPinball.Unity/VisualPinball.Unity/Physics/Collider/Line3DCollider.cs
//

HitLine3D::HitLine3D(IEditable* const editable, const Vertex3Ds& v1, const Vertex3Ds& v2)
   : HitLineZ(editable)
   , m_v1(v1)
   , m_v2(v2)
{
   Vertex3Ds vLine = v2 - v1;
   vLine.Normalize();

   // Axis of rotation to make 3D cylinder a cylinder along the z-axis
   Vertex3Ds transaxis;
   /*const Vertex3Ds vup(0,0,1.0f);
   CrossProduct(vLine, vup, &transaxis);*/
   transaxis.x = vLine.y;
   transaxis.y = -vLine.x;
   transaxis.z = 0.0f;

   const float l = transaxis.LengthSquared();
   if (l <= 1e-6f) // line already points in z axis?
      transaxis.Set(1.f, 0.f, 0.f); // choose arbitrary rotation vector
   else
      transaxis /= sqrtf(l);

   // Angle to rotate the line into the z-axis
   const float dot = vLine.z; //vLine.Dot(&vup);

   //const float transangle = acosf(dot);
   //matTrans.RotationAroundAxis(transaxis, -transangle);
   m_matrix.RotationAroundAxis(transaxis,-sqrtf(1.f-dot*dot),dot);

   const Vertex3Ds vtrans1 = m_matrix * v1;
   const float vtrans2z = (m_matrix * v2).z;

   // set up HitLineZ parameters
   m_xy.x = vtrans1.x;
   m_xy.y = vtrans1.y;
   m_zlow = min(vtrans1.z, vtrans2z);
   m_zhigh = max(vtrans1.z, vtrans2z);

   m_hitBBox.left = min(v1.x, v2.x);
   m_hitBBox.right = max(v1.x, v2.x);
   m_hitBBox.top = min(v1.y, v2.y);
   m_hitBBox.bottom = max(v1.y, v2.y);
   m_hitBBox.zlow = min(v1.z, v2.z);
   m_hitBBox.zhigh = max(v1.z, v2.z);
}

float HitLine3D::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   if (!m_enabled)
      return -1.0f;

   BallS ball_tmp = ball;
   // transform ball to cylinder coordinate system
   ball_tmp.m_pos = m_matrix * ball.m_pos;
   ball_tmp.m_vel = m_matrix * ball.m_vel;

   const float hittime = HitLineZ::HitTest(ball_tmp, dtime, coll);

   if (hittime >= 0.f) // transform hit normal back to world coordinate system
      coll.m_hitnormal = m_matrix.MulVectorT(coll.m_hitnormal);

   return hittime;
}

void HitLine3D::Collide(const CollisionEvent& coll)
{
   HitBall* const pball = coll.m_ball;
   const Vertex3Ds& hitnormal = coll.m_hitnormal;

   const float dot = -(hitnormal.Dot(pball->m_d.m_vel));

   pball->Collide3DWall(hitnormal, m_elasticity, m_elasticityFalloff, m_friction, m_scatter);

   if (m_obj && m_fe && dot >= m_threshold)
   {
       if (m_ObjType == ePrimitive) // FIXME Primitive but also Ramp or Rubbers
       {
          m_obj->m_currentHitThreshold = dot;
          FireHitEvent(pball);
       }
       else if (m_ObjType == eHitTarget && ((HitTarget*)m_obj)->m_d.m_isDropped == false)
       {
           ((HitTarget*)m_obj)->m_hitEvent = true;
           m_obj->m_currentHitThreshold = dot;
           FireHitEvent(pball);
       }
   }
}

void HitLine3D::DrawUI(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList* drawList, bool fill) const
{
   if (m_enabled)
   {
      const ImU32 lCol = ImGui::GetColorU32(ImGuiCol_PlotLines);
      const Vertex2D p0 = project(m_v1), p1 = project(m_v2);
      if (p0.x != FLT_MAX && p1.x != FLT_MAX)
         drawList->AddLine(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), lCol);
   }
}


// Ported at: VisualPinball.Engine/VPT/Trigger/TriggerHitLineSeg.cs
//            VisualPinball.Unity/VisualPinball.Unity/VPT/Trigger/TriggerCollider.cs

TriggerLineSeg::TriggerLineSeg(Trigger* const trigger, const Vertex2D& p1, const Vertex2D& p2, const float zlow, const float zhigh)
   : LineSeg(trigger, p1, p2, zlow, zhigh)
   , m_ptrigger(trigger)
{
}

float TriggerLineSeg::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   if (m_ptrigger  && !m_ptrigger->m_d.m_enabled)
       return -1.0f;

   // approach either face, not lateral-rolling point (assume center), not a rigid body contact
   return HitTestBasic(ball, dtime, coll, false, false, false);
}

void TriggerLineSeg::Collide(const CollisionEvent& coll)
{
   HitBall* const pball = coll.m_ball;

   if ((m_ObjType != eTrigger) ||
      (!pball->m_d.m_vpVolObjs)) return;

   const int i = FindIndexOf(*(pball->m_d.m_vpVolObjs), m_obj); // if -1 then not in objects volume set (i.e not already hit)

   if ((!coll.m_hitflag) == (i < 0)) // Hit == NotAlreadyHit
   {
      if (GetPhysicProfile() != PhysicProfile::V10_9)       // V10_9: the hit tests do not report the edge just crossed again
         pball->m_d.m_pos += STATICTIME * pball->m_d.m_vel; // move ball slightly forward

      if (i < 0)
      {
         pball->m_d.m_vpVolObjs->push_back(m_obj);
         ((Trigger*)m_obj)->TriggerAnimationHit();
         ((Trigger*)m_obj)->OnHit(true);
      }
      else
      {
         pball->m_d.m_vpVolObjs->erase(pball->m_d.m_vpVolObjs->begin() + i);
         ((Trigger*)m_obj)->TriggerAnimationUnhit();
         ((Trigger*)m_obj)->OnHit(false);
      }
   }
}


TriggerHitCircle::TriggerHitCircle(Trigger* const trigger, const Vertex2D& c, const float r, const float zlow, const float zhigh)
   : HitCircle(trigger, c, r, zlow, zhigh)
{
}

float TriggerHitCircle::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   return HitTestBasicRadius(ball, dtime, coll, false, false, false); // any face, not-lateral, non-rigid
}

void TriggerHitCircle::Collide(const CollisionEvent& coll)
{
   HitBall* const pball = coll.m_ball;

   if ((m_ObjType < eTrigger) || // triggers and kickers
      (!pball->m_d.m_vpVolObjs)) return;

   const int i = FindIndexOf(*(pball->m_d.m_vpVolObjs), m_obj); // if -1 then not in objects volume set (i.e not already hit)

   if ((!coll.m_hitflag) == (i < 0)) // Hit == NotAlreadyHit
   {
      if (GetPhysicProfile() != PhysicProfile::V10_9)       // V10_9: the hit tests do not report the edge just crossed again
         pball->m_d.m_pos += STATICTIME * pball->m_d.m_vel; // move ball slightly forward

      if (i < 0)
      {
         pball->m_d.m_vpVolObjs->push_back(m_obj);
         ((Trigger*)m_obj)->TriggerAnimationHit();
         ((Trigger*)m_obj)->OnHit(true);
      }
      else
      {
         pball->m_d.m_vpVolObjs->erase(pball->m_d.m_vpVolObjs->begin() + i);
         ((Trigger*)m_obj)->TriggerAnimationUnhit();
         ((Trigger*)m_obj)->OnHit(false);
      }
   }
}
