// license:GPLv3+

// Measurements,etc. by Paul Stevens:
// I can, however, measure the time from a real flipper coil energizing to when it's EOS switch activates:
//  That is about 15uS (0.015mS) on a Gottlieb System 80 Black Hole.
//  Measuring directly across the coil itself, I measured the pulse width of when there is high voltage across the flipper coil to when the high voltage is cut off - EOS switch opened.  I can see switch bounce, but clearly and consistently the EOS is definitely opened by 15uS and the hold coil is engaged.
// WPC-95 Monster Bash, Right Flipper: Time from coil - energized to EOS active(upswing): 19mS - 24mS (19mS when I see EOS first closure, 24mS when it is done bouncing and solidly closed.)
//                                     Time from when coil DE-energizes to EOS open(flipper released, downswing) 89mS
//                                     Latency from when the flipper opto board opto goes low(cabinet button pressed) to when the flipper solenoid drive signal goes low(flipper coil becomes energized): Range of time : 0.46mS - 4.14mS. Both of those measurements are one - offs that I caught when repeatedly pressing the flipper button looking for outliers.
//                                      Several were slightly less than 1mS and others were slightly less than 4mS, but the vast majority were in the 2.54mS - 3.34mS range.
// Flicking the flipper button to simulate a tap pass on Monster Bash (all times in milliseconds):
//  Button press to Flipper Energized      1.6        2.0   0.3   3.5   4.1    3.3  0.5        3.8   2.3   1.6   3.9  0.5  1.8   2.6   1.1   2.9        0.4
//  Button press to Button Release         2.2        8.8  10.3  10.4   9.0   11.9  0.9       12.9  22.9  11.6  13.6  2.6  2.4  10.1  12.5  10.3        1.8
//  Button press to Flipper de-energized   5.3/7.5*  10.1  12.4  15.6  11.8   15.1  4.6/8.5*  16.1  26.5  13.9  16.1  4.2  5.8  11.0  13.6  11.1/12.3*  4.4/7.1*
//  Observations:
//   - as before, WPC introduces different "lags" between button press and when it fires the flipper. It would seem to depend on when WPC samples the button press and then the CPU delays internally before the solenoid drive is activated
//   - could do a button press and release in under 1mS. This is the time from when the button press interrupts the opto on the flipper opto board to when the button is released, and the opto path is no longer interrupted by the button mechanism
//   - the bottom row shows that WPC delays are evident on de-energizing the flipper as well. It depends on when WPC samples the button released, and then some CPU delay later WPC turns off the flipper solenoid drive signal
//   - the "hard" flip case (22.9mS button press) was still not a full-on power flip but hard enough to smack the coil stop pretty loudly
//   - in some instances, instead of the flipper de-energizing completely, it went to around half power (35V or so) for a few milliseconds before de-energizing completely
// Take aways are:
//   - flipper button presses for tricks, tap passes, etc, have to be very short. As such, for a true simulation, the button press has to be sampled at as high a rate as possible (1mS = 1000Hz, or faster) to detect the press and, very shortly after, the release
//   - flipper button press to coil drive is even shorter - again suggesting a faster sample rate of the button is better

#include "core/stdafx.h"
#include "hitflipper.h"
#include "parts/flipper.h"

#include "physics/PhysicsEngine.h"
#include "ui/live/LiveUI.h"
#include "imgui/imgui.h"

// Ported at: VisualPinball.Engine/VPT/Flipper/FlipperMover.cs

FlipperMoverObject::FlipperMoverObject(const Vertex2D& center, const float baser, const float endr, const float flipr, const float angleStart, float angleEnd,
   const float zlow, const float zhigh, Flipper* const pflipper, const PhysicProfile profile)
   : m_hitcircleBase(pflipper, center, baser, zlow, zhigh) // base section
{
   m_physicProfile = profile;  // Before PhysicsEngine::AddCollider: the inertia model below depends on it
   m_pflipper = pflipper;

   m_endradius = endr;         // radius of flipper end
   m_flipperradius = flipr;    // radius of flipper arc, center-to-center radius

   if (angleEnd == angleStart) // otherwise hangs forever in collisions/updates
      angleEnd += 0.0001f;

   m_direction = (angleEnd >= angleStart);
   m_solState = false;
   m_isInContact = false;
   m_curTorque = 0.0f;
   m_enableRotateEvent = 0;

   m_angleStart = angleStart;
   m_angleEnd = angleEnd;
   m_angleCur = angleStart;

   m_angularMomentum = 0;
   m_angularAcceleration = 0;
   m_angleSpeed = 0;

   m_lastHitFace = false; // used to optimize hit face search order

   // V10_9: shape-accurate inertia; V10_8: legacy rod approximation
   if (GetPhysicProfile() == PhysicProfile::V10_9)
      UpdateInertia();
   else
   {
      const float ratio = (baser - endr) / flipr;

      //const float fa = asinf(ratio); // face to centerline angle (center to center)
      //const float faceNormOffset = (float)(M_PI / 2.0) - fa; // angle of normal when flipper center line at angle zero

      // model inertia of flipper as that of rod of length flipper around its end
      const float mass = (m_pflipper->m_d.m_OverridePhysics || (m_pflipper->m_ptable->m_overridePhysicsFlipper && m_pflipper->m_ptable->m_overridePhysics)) ? m_pflipper->m_d.m_OverrideMass
                                                                                                                                                            : m_pflipper->m_d.m_mass;
      m_inertia = (float)(1.0 / 3.0) * mass * (flipr * flipr);

      //m_faceLength = m_flipperradius * sqrtf(1.0f-ratio*ratio); // Cosine of face angle X hypotenuse // = m_flipperradius * cosf(fa)

      m_zeroAngNorm.x = sqrtf(1.0f - ratio * ratio); // F2 Norm, used in Green's transform, in FPM time search  // =  sinf(faceNormOffset)
      m_zeroAngNorm.y = -ratio; // F1 norm, change sign of x component, i.e -zeroAngNorm.x // = -cosf(faceNormOffset)
   }
}

void FlipperMoverObject::UpdateInertia()
{
   const float baser = m_hitcircleBase.radius;
   const float endr  = m_endradius;
   const float flipr = m_flipperradius;

   const float ratio = (baser - endr) / flipr;

   m_zeroAngNorm.x = sqrtf(1.0f - ratio*ratio); // F2 norm, used in Green's transform, in FPM time search // = sinf(M_PI/2 - fa) = cos(fa)
   m_zeroAngNorm.y = -ratio; // F1 norm, change sign of x component, i.e -zeroAngNorm.x // = -cosf(M_PI/2 - fa)

   m_inertiaShape = ComputeInertiaShape(baser, endr, flipr);

   const float mass = (m_pflipper->m_d.m_OverridePhysics || (m_pflipper->m_ptable->m_overridePhysicsFlipper && m_pflipper->m_ptable->m_overridePhysics)) ? m_pflipper->m_d.m_OverrideMass : m_pflipper->m_d.m_mass;
   m_inertia = mass * m_inertiaShape;
   m_angularMomentum = m_angleSpeed * m_inertia; // keep the angular speed if the mass changes at runtime (e.g. OverridePhysics toggled)

   // Differs from the rod model (mass * flipr^2 / 3) older tables were tuned against: smaller for tapered flippers, larger
   // for near-uniform ones, changing swing speed and kick/bounce. V10_8 keeps the rod model. With k = 3 * m_inertiaShape / flipr^2,
   // Mass / k keeps the legacy swing and response, Strength * k only the swing (see PhysicsProfileMigration)
}

float FlipperMoverObject::ComputeInertiaShape(const float baser, const float endr, const float flipr)
{
   const float ratio = (baser - endr) / flipr;

   //!! compute things in double??

   const float fa    = asinf(ratio); // face-to-centerline angle (center to center)
   const float sinFa = ratio;
   const float cosFa = sqrtf(1.0f - ratio*ratio); // = cos(fa)

   // Moment of inertia: model the flipper as the convex hull of base and end
   // circles -- an isosceles trapezoid plus two circular segments -- with
   // uniform area mass density. Compute each section's polar second moment
   // about the rotation axis (base-circle center, x=0; end-circle center is
   // at x = flipr), then combine as I = (mass / A_total) * sum(I_section)
   const float twoFa  = fa + fa;
   const float etheta = (float)M_PI - twoFa; // end segment central angle (minor)
   const float btheta = (float)M_PI + twoFa; // base segment central angle (major)
   const float sin2Fa = sinf(twoFa);
   const float sinE   =  sin2Fa;             // sin(pi - 2fa)
   const float sinB   = -sin2Fa;             // sin(pi + 2fa)
   const float cosFa2 = cosFa * cosFa;       // sin^2(theta/2) for both segments

   // Trapezoid: parallel sides b (base end) and a (flipper end), height ht
   //   chord b at x = baser*sinFa, width  2*baser*cosFa
   //   chord a at x = flipr + endr*sinFa, width  2*endr*cosFa
   const float a   = endr  * (2.0f * cosFa);
   const float b   = baser * (2.0f * cosFa);
   const float ht  = flipr - sinFa * (baser - endr); // = flipr * cos^2(fa)
   const float A_t = 0.5f * ht * (a + b);
   const float I_t_c = ht * (16.0f*(ht*ht)*(a*b) + 4.0f*(ht*ht)*(a*a + b*b)
                          + 3.0f*(a*a)*(a*a) + 6.0f*(a*a)*(b*b)
                          + 6.0f*(a*b)*(a*a + b*b) + 3.0f*(b*b)*(b*b))
                     / (144.0f * (a + b));
   const float xc_t = baser * sinFa + ht * (2.0f*a + b) / (3.0f * (a + b));
   const float I_t  = I_t_c + A_t * xc_t * xc_t;

   // Base segment (major) -- chord at x = baser*sinFa, segment wraps the back.
   // Polar moment formula gives the answer about the base-circle center,
   // which already coincides with the rotation axis
   const float A_b = 0.5f * (baser*baser) * (btheta - sinB);
   const float I_b = 0.25f * (baser*baser)*(baser*baser)
                   * (btheta - sinB + (float)(2.0/3.0) * sinB * cosFa2);

   // End segment (minor) -- chord at x = flipr + endr*sinFa, segment on the
   // far side. Translate from end-circle center, through the segment centroid,
   // out to the rotation axis
   const float A_e       = 0.5f * (endr*endr) * (etheta - sinE);
   const float I_e_local = 0.25f * (endr*endr)*(endr*endr)
                         * (etheta - sinE + (float)(2.0/3.0) * sinE * cosFa2);
   const float d_e       = (float)(4.0/3.0) * endr * cosFa*cosFa2 / (etheta - sinE);
   const float I_e       = I_e_local + A_e * ((flipr + d_e)*(flipr + d_e) - d_e*d_e);

   const float A_total = A_t + A_b + A_e;
   return (I_t + I_b + I_e) / A_total;
}

HitFlipper::HitFlipper(const Vertex2D& center, const float baser, const float endr, const float flipr, const float angleStart, const float angleEnd,
   const float zlow, const float zhigh, Flipper* const pflipper, const PhysicProfile profile)
   : HitObject(pflipper), m_flipperMover(center, baser, endr, flipr, angleStart, angleEnd, zlow, zhigh, pflipper, profile)
{
   m_physicProfile = profile;
   UpdatePhysicsFromFlipper();

   m_last_hittime = 0;
}

void HitFlipper::UpdatePhysicsFromFlipper()
{
   m_elasticityFalloff = (m_flipperMover.m_pflipper->m_d.m_OverridePhysics || (m_flipperMover.m_pflipper->m_ptable->m_overridePhysicsFlipper && m_flipperMover.m_pflipper->m_ptable->m_overridePhysics)) ? m_flipperMover.m_pflipper->m_d.m_OverrideElasticityFalloff : m_flipperMover.m_pflipper->m_d.m_elasticityFalloff;
   m_elasticity = (m_flipperMover.m_pflipper->m_d.m_OverridePhysics || (m_flipperMover.m_pflipper->m_ptable->m_overridePhysicsFlipper && m_flipperMover.m_pflipper->m_ptable->m_overridePhysics)) ? m_flipperMover.m_pflipper->m_d.m_OverrideElasticity : m_flipperMover.m_pflipper->m_d.m_elasticity;
   SetFriction((m_flipperMover.m_pflipper->m_d.m_OverridePhysics || (m_flipperMover.m_pflipper->m_ptable->m_overridePhysicsFlipper && m_flipperMover.m_pflipper->m_ptable->m_overridePhysics)) ? m_flipperMover.m_pflipper->m_d.m_OverrideFriction : m_flipperMover.m_pflipper->m_d.m_friction);
   m_scatter = ANGTORAD((m_flipperMover.m_pflipper->m_d.m_OverridePhysics || (m_flipperMover.m_pflipper->m_ptable->m_overridePhysicsFlipper && m_flipperMover.m_pflipper->m_ptable->m_overridePhysics)) ? m_flipperMover.m_pflipper->m_d.m_OverrideScatterAngle : m_flipperMover.m_pflipper->m_d.m_scatter);
   if (m_flipperMover.GetPhysicProfile() == PhysicProfile::V10_9)
      m_flipperMover.UpdateInertia(); // V10_8 did not propagate mass/geometry edits to the mover's inertia
}

// helpers for BBox computation:

static float ClampDegrees(const float angle)
{
   const float deg = fmodf(angle,360.f);
   return deg > 180.f ? deg - 360.f : deg;
}

static FRect3D ExtendBacksideBounds(FRect3D bounds, const Vertex2D& center, const float fixedRadius, const float angle)
{
   switch(lroundf(angle))
   {
   case -90:
      bounds.right  = max(bounds.right,  center.x + fixedRadius);
      break;
   case 90:
      bounds.left   = min(bounds.left,   center.x - fixedRadius);
      break;
   case 0:
      bounds.bottom = max(bounds.bottom, center.y + fixedRadius);
      break;
   case 180:
      bounds.top    = min(bounds.top,    center.y - fixedRadius);
      break;
   default:
      assert(false);
      break;
   }

   return bounds;
}

static FRect3D ExtendBoundsAtPosition(FRect3D bounds, const Vertex2D& center, const float length, const float fixedRadius, const float angle)
{
   const float deg = ClampDegrees(angle);
   if (deg > 0.f)
   {
      const float l = sinf(ANGTORAD(180.f - deg));
      const float d1 = length * l;
      const float d2 = l < 0.f ? -fixedRadius : fixedRadius;
      bounds.right = max(bounds.right, center.x + d1 + d2);
   }
   else
   {
      const float l = sinf(ANGTORAD(180.f - deg));
      const float d1 = length * l;
      const float d2 = l < 0.f ? -fixedRadius : fixedRadius;
      bounds.left = min(bounds.left, center.x + d1 + d2);
   }

   if (deg > 90.f || deg < -90.f)
   {
      const float l = cosf(ANGTORAD(180.f - deg));
      const float d1 = length * l;
      const float d2 = l < 0.f ? -fixedRadius : fixedRadius;
      bounds.bottom = max(bounds.bottom, center.y + d1 + d2);
   }
   else
   {
      const float l = cosf(ANGTORAD(180.f - deg));
      const float d1 = length * l;
      const float d2 = l < 0.f ? -fixedRadius : fixedRadius;
      bounds.top = min(bounds.top, center.y + d1 + d2);
   }

   return bounds;
}

static FRect3D ExtendBoundsAtExtreme(const FRect3D& aabb, const Vertex2D& c, const float length, const float endRadius, const float startRadius, const float startAngle, const float endAngle, const float angle)
{
   if ((startAngle < angle && endAngle > angle) || (endAngle < angle && startAngle > angle))
      // extend front side
      return ExtendBoundsAtPosition(aabb, c, length, endRadius, angle);
   else
      // extend back side
      return ExtendBacksideBounds(aabb, c, startRadius, ClampDegrees(angle + 180.f));
}

void HitFlipper::CalcHitBBox()
{
#if 1 // old, simple version:
   // Allow roundoff
   m_hitBBox.left   = m_flipperMover.m_hitcircleBase.center.x - (m_flipperMover.m_flipperradius + m_flipperMover.m_endradius + 0.1f);
   m_hitBBox.right  = m_flipperMover.m_hitcircleBase.center.x + (m_flipperMover.m_flipperradius + m_flipperMover.m_endradius + 0.1f);
   m_hitBBox.top    = m_flipperMover.m_hitcircleBase.center.y - (m_flipperMover.m_flipperradius + m_flipperMover.m_endradius + 0.1f);
   m_hitBBox.bottom = m_flipperMover.m_hitcircleBase.center.y + (m_flipperMover.m_flipperradius + m_flipperMover.m_endradius + 0.1f);
   m_hitBBox.zlow   = m_flipperMover.m_hitcircleBase.m_hitBBox.zlow;
   m_hitBBox.zhigh  = m_flipperMover.m_hitcircleBase.m_hitBBox.zhigh;
#else // new, more precise one, BUT does not handle flippers that get their angles changed during runtime
   // compute bounds. we look at the flipper angles to compute the smallest possible bounds.
   const Vertex2D c = m_flipperMover.m_hitcircleBase.center;
   const float r2 = m_flipperMover.m_endradius + 0.1f;
   const float r3 = m_flipperMover.m_hitcircleBase.radius + 0.1f;

   const float a0 = ClampDegrees(RADTOANG(m_flipperMover.m_angleStart));
   const float a1 = ClampDegrees(RADTOANG(m_flipperMover.m_angleEnd));

   // start with no bounds
   FRect3D aabb = FRect3D(c.x, c.x, c.y, c.y, m_flipperMover.m_hitcircleBase.m_hitBBox.zlow, m_flipperMover.m_hitcircleBase.m_hitBBox.zhigh);

   // extend with start and end position
   aabb = ExtendBoundsAtPosition(aabb, c, m_flipperMover.m_flipperradius, r2, a0);
   aabb = ExtendBoundsAtPosition(aabb, c, m_flipperMover.m_flipperradius, r2, a1);

   // extend with extremes (-90, 0, 90 and 180)
   aabb = ExtendBoundsAtExtreme(aabb, c, m_flipperMover.m_flipperradius, r2, r3, a0, a1, -90.f);
   aabb = ExtendBoundsAtExtreme(aabb, c, m_flipperMover.m_flipperradius, r2, r3, a0, a1, 0.f);
   aabb = ExtendBoundsAtExtreme(aabb, c, m_flipperMover.m_flipperradius, r2, r3, a0, a1, 90.f);
   aabb = ExtendBoundsAtExtreme(aabb, c, m_flipperMover.m_flipperradius, r2, r3, a0, a1, 180.f);

   m_hitBBox = aabb;
#endif
}

void FlipperMoverObject::SetStartAngle(const float r)
{
   m_angleStart = r;
   const float angleMin = min(m_angleStart, m_angleEnd);
   const float angleMax = max(m_angleStart, m_angleEnd);

   if (m_angleCur > angleMax)
      m_angleCur = angleMax;
   if (m_angleCur < angleMin)
      m_angleCur = angleMin;
}

void FlipperMoverObject::SetEndAngle(const float r)
{
   m_angleEnd = r;
   const float angleMin = min(m_angleStart, m_angleEnd);
   const float angleMax = max(m_angleStart, m_angleEnd);

   if (m_angleCur > angleMax)
      m_angleCur = angleMax;
   if (m_angleCur < angleMin)
      m_angleCur = angleMin;
}

float FlipperMoverObject::GetReturnRatio() const
{
   return (m_pflipper->m_d.m_OverridePhysics || (m_pflipper->m_ptable->m_overridePhysicsFlipper && m_pflipper->m_ptable->m_overridePhysics)) ? m_pflipper->m_d.m_OverrideReturnStrength : m_pflipper->m_d.m_return;
}

float FlipperMoverObject::GetStrength() const
{
   return (m_pflipper->m_d.m_OverridePhysics || (m_pflipper->m_ptable->m_overridePhysicsFlipper && m_pflipper->m_ptable->m_overridePhysics)) ? m_pflipper->m_d.m_OverrideStrength : m_pflipper->m_d.m_strength;
}

float FlipperMoverObject::GetMass() const
{
   if (GetPhysicProfile() == PhysicProfile::V10_9)
      return m_inertia / m_inertiaShape;
   else
      return 3.0f * m_inertia / (m_flipperradius * m_flipperradius); // V10_8 rod model //!! also change if wiring of moment of inertia happens (see ctor)
}

void FlipperMoverObject::SetMass(const float m)
{
   if (GetPhysicProfile() == PhysicProfile::V10_9)
      m_inertia = m * m_inertiaShape;
   else
      m_inertia = (float)(1.0 / 3.0) * m * (m_flipperradius * m_flipperradius); // V10_8 rod model //!! also change if wiring of moment of inertia happens (see ctor)
}

// Ported at: VisualPinball.Unity/VisualPinball.Unity/VPT/Flipper/FlipperDisplacementSystem.cs

void FlipperMoverObject::UpdateDisplacements(const float dtime)
{
   const float angleMin = min(m_angleStart, m_angleEnd);
   const float angleMax = max(m_angleStart, m_angleEnd);

   // A step reaching the stop (dtime >= GetHitTime) lands exactly on it: m_angleSpeed * hittime falls ~2^-24 of the distance
   // short, and next to a stop at angle 0 each event leaves a smaller remainder, down to FLT_MIN where FTZ/DAZ stalls the angle
   // and PhysicsSimulateCycle loops forever on the same event time
   const float stopTime = GetHitTime();
   if (stopTime >= 0.f && dtime >= stopTime)
      m_angleCur = m_angleSpeed > 0.f ? angleMax : angleMin;
   else
      m_angleCur += m_angleSpeed*dtime; // move flipper angle

   if (m_angleCur > angleMax)
      m_angleCur = angleMax;
   if (m_angleCur < angleMin)
      m_angleCur = angleMin;

   if (fabsf(m_angleSpeed) < 0.0005f) // avoids 'jumping balls' when two or more balls held on flipper (and more other balls are in play) //!! make dependent on physics update rate
      return;

   //if (m_angleSpeed)
   //    PLOGD << "Ang.speed: " << m_angleSpeed;

   bool handle_event = false;

   if (m_angleCur == angleMax) // hit stop?
   {
      if (m_angleSpeed > 0.f)
      {
#ifdef DEBUG_FLIPPERS
         if (m_startTime)
         {
            const uint32_t dur = m_physics->GetTimeMsec() - m_startTime;
            m_startTime = 0;
            PLOGD << "Stroke duration: " << dur << " ms";
            PLOGD << "Ang. velocity: " << m_angleSpeed;
            PLOGD << "Ball velocity: " << (!m_physics->GetBalls().empty() ? m_physics->GetBalls()[0]->m_d.m_vel.Length() : 0.f);
         }
#endif
         handle_event = true;
      }
   }
   else if (m_angleCur == angleMin)
   {
      if (m_angleSpeed < 0.f)
         handle_event = true;
   }

   if (handle_event)
   {
      const float anglespd = fabsf(RADTOANG(m_angleSpeed));
      m_angularMomentum *= -0.3f; //!! make configurable?
      m_angleSpeed = m_angularMomentum / m_inertia;
      if (m_enableRotateEvent > 0)
         m_pflipper->FireVoidEventParm(DISPID_LimitEvents_EOS, anglespd); // send EOS event
      else if (m_enableRotateEvent < 0)
         m_pflipper->FireVoidEventParm(DISPID_LimitEvents_BOS, anglespd); // send Beginning of Stroke/Park event
      m_enableRotateEvent = 0;
   }
}

// Ported at: VisualPinball.Unity/VisualPinball.Unity/VPT/Flipper/FlipperVelocitySystem.cs

void FlipperMoverObject::UpdateVelocities()
{
   //const float springDispl = GetStrokeRatio() * 0.5f + 0.5f; // range: [0.5 .. 1]
   //const float springForce = -0.6f * springDispl * GetStrength();
   //const float solForce = m_solState ? GetStrength() : 0.0f;
   //float force = m_dir * (solForce + springForce);

   float desiredTorque = GetStrength();
   if (!m_solState) // m_solState: true = button pressed, false = released
      desiredTorque *= -GetReturnRatio();

   // hold coil is weaker
   const float EOS_angle = ANGTORAD((m_pflipper->m_d.m_OverridePhysics || (m_pflipper->m_ptable->m_overridePhysicsFlipper && m_pflipper->m_ptable->m_overridePhysics)) ? m_pflipper->m_d.m_OverrideTorqueDampingAngle : m_pflipper->m_d.m_torqueDampingAngle);
   if (fabsf(m_angleCur - m_angleEnd) < EOS_angle)
   {
      const float lerp = sqrf(sqrf(fabsf(m_angleCur - m_angleEnd) / EOS_angle)); // fade in/out damping, depending on angle to end
      desiredTorque *= lerp + ((m_pflipper->m_d.m_OverridePhysics || (m_pflipper->m_ptable->m_overridePhysicsFlipper && m_pflipper->m_ptable->m_overridePhysics)) ? m_pflipper->m_d.m_OverrideTorqueDamping : m_pflipper->m_d.m_torqueDamping) * (1.0f - lerp);
   }

   if (!m_direction)
      desiredTorque = -desiredTorque;

   float torqueRampupSpeed = (m_pflipper->m_d.m_OverridePhysics || (m_pflipper->m_ptable->m_overridePhysicsFlipper && m_pflipper->m_ptable->m_overridePhysics)) ? m_pflipper->m_d.m_OverrideCoilRampUp : m_pflipper->m_d.m_rampUp;
   if (torqueRampupSpeed <= 0.f)
      torqueRampupSpeed = 1e6f; // set very high for instant coil response
   else
      torqueRampupSpeed = min(GetStrength() / torqueRampupSpeed, 1e6f);

   // update current torque linearly towards desired torque
   // (simple model for coil hysteresis)
   if (desiredTorque >= m_curTorque)
      m_curTorque = std::min(m_curTorque + torqueRampupSpeed * (float)PHYS_FACTOR, desiredTorque);
   else
      m_curTorque = std::max(m_curTorque - torqueRampupSpeed * (float)PHYS_FACTOR, desiredTorque);

   // resolve contacts with stoppers
   float torque = m_curTorque;
   m_isInContact = false;
   if (fabsf(m_angleSpeed) <= 1e-2f)
   {
      const float angleMin = min(m_angleStart, m_angleEnd);
      const float angleMax = max(m_angleStart, m_angleEnd);

      if (m_angleCur >= angleMax - 1e-2f && torque > 0.f)
      {
         m_angleCur = angleMax;
         m_isInContact = true;
         m_contactTorque = torque;
         m_angularMomentum = 0.f;
         torque = 0.f;
      }
      else if (m_angleCur <= angleMin + 1e-2f && torque < 0.f)
      {
         m_angleCur = angleMin;
         m_isInContact = true;
         m_contactTorque = torque;
         m_angularMomentum = 0.f;
         torque = 0.f;
      }
   }

   m_angularMomentum += (float)PHYS_FACTOR * torque;
   m_angleSpeed = m_angularMomentum / m_inertia;
   m_angularAcceleration = torque / m_inertia;
}

void FlipperMoverObject::ApplyImpulse(const Vertex3Ds& rotI)
{
   m_angularMomentum += rotI.z; // only rotation about z axis
   m_angleSpeed = m_angularMomentum / m_inertia;
}

void FlipperMoverObject::SetSolenoidState(const bool s) // true = button pressed, false = released
{
   m_solState = s;
#ifdef DEBUG_FLIPPERS
   if (m_angleCur == m_angleStart)
      m_startTime = m_physics->GetTimeMsec();
#endif
}

float FlipperMoverObject::GetStrokeRatio() const
{
   return (m_angleCur - m_angleStart) / (m_angleEnd - m_angleStart); // End == Start cannot happen, as handled in ctor
}

// compute the cross product (0,0,rz) x v
static inline Vertex3Ds CrossZ(const float rz, const Vertex3Ds& v)
{
   return {-rz * v.y, rz * v.x, 0.f};
}

// Ported at: VisualPinball.Unity/VisualPinball.Unity/VPT/Flipper/FlipperMovementData.cs

Vertex3Ds FlipperMoverObject::SurfaceVelocity(const Vertex3Ds& surfP) const
{
   //const Vertex3Ds angularVelocity(0, 0, m_angleSpeed);
   //return CrossProduct( angularVelocity, surfP );
   // equivalent:
   return CrossZ(m_angleSpeed, surfP);
}

Vertex3Ds FlipperMoverObject::SurfaceAcceleration(const Vertex3Ds& surfP) const
{
   // tangential acceleration = (0, 0, omega) x surfP
   const Vertex3Ds tangAcc = CrossZ(m_angularAcceleration, surfP);

   // centripetal acceleration = (0,0,omega) x ( (0,0,omega) x surfP )
   const float av2 = m_angleSpeed * m_angleSpeed;
   const Vertex3Ds centrAcc(-av2 * surfP.x, -av2 * surfP.y, 0.f);

   return tangAcc + centrAcc;
}

float FlipperMoverObject::GetHitTime() const
{
   if (m_angleSpeed == 0.f)
      return -1.0f;

   const float angleMin = min(m_angleStart, m_angleEnd);
   const float angleMax = max(m_angleStart, m_angleEnd);

   const float dist = (m_angleSpeed > 0.f)
      ? angleMax - m_angleCur  // >= 0
      : angleMin - m_angleCur; // <= 0

   const float hittime = dist / m_angleSpeed;

   if (infNaN(hittime) || hittime < 0.f)
      return -1.0f;
   else
      return hittime;
}

// Ported at: VisualPinball.Unity/VisualPinball.Unity/VPT/Flipper/FlipperCollider.cs

float HitFlipper::HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const
{
   if (!m_flipperMover.m_enabled) return -1;

   const bool lastface = m_flipperMover.m_lastHitFace;

   // for effective computing, adding a last face hit value to speed calculations 
   //  a ball can only hit one face never two
   // also if a ball hits a face then it can not hit either radius
   // so only check these if a face is not hit
   // endRadius is more likely than baseRadius ... so check it first

   float hittime = HitTestFlipperFace(ball, dtime, coll, lastface); // first face
   if (hittime >= 0.f)
      return hittime;

   hittime = HitTestFlipperFace(ball, dtime, coll, !lastface); // second face
   if (hittime >= 0.f)
   {
      (const_cast<HitFlipper*>(this))->m_flipperMover.m_lastHitFace = !lastface; // change this face to check first // HACK
      return hittime;
   }

   hittime = HitTestFlipperEnd(ball, dtime, coll); // end radius
   if (hittime >= 0.f)
      return hittime;

   hittime = m_flipperMover.m_hitcircleBase.HitTest(ball, dtime, coll);
   if (hittime >= 0.f)
   {
      coll.m_hitvel.x = 0; // Tangent velocity of contact point (rotate Normal right)
      coll.m_hitvel.y = 0; // units: rad*d/t (Radians*diameter/time

      //!! unused coll.m_hitmoment = 0;      //moment is zero ... only friction
      coll.m_hitmoment_bit = true;
      //!! unused coll.m_hitangularrate = 0; //radians/time at collison

      return hittime;
   }
   else
      return -1.0f;	// no hits
}

float HitFlipper::HitTestFlipperEnd(const BallS& ball, const float dtime, CollisionEvent& coll) const // replacement
{
   const float angleCur = m_flipperMover.m_angleCur;
   float anglespeed = m_flipperMover.m_angleSpeed; // rotation rate

   const Vertex2D flipperbase = m_flipperMover.m_hitcircleBase.center;

   const float angleMin = min(m_flipperMover.m_angleStart, m_flipperMover.m_angleEnd);
   const float angleMax = max(m_flipperMover.m_angleStart, m_flipperMover.m_angleEnd);

   const float feRadius = m_flipperMover.m_endradius;

   const float ballrEndr = feRadius + ball.m_radius; // magnititude of (ball - flipperEnd)

   const float ballx = ball.m_pos.x;
   const float bally = ball.m_pos.y;

   const float ballvx = ball.m_vel.x;
   const float ballvy = ball.m_vel.y;

   const Vertex2D vp(0.0f,              //m_flipperradius*sin(0));
      -m_flipperMover.m_flipperradius); //m_flipperradius*(-cos(0));

   float ballvtx, ballvty;   // new ball position at time t in flipper face coordinate
   float contactAng;
   float bfend, cbcedist;
   float t0, t1, d0, d1, dp; // Modified False Position control

   float t = 0.f; // start first interval ++++++++++++++++++++++++++
   int k;
   for (k = 1; k <= C_INTERATIONS; ++k)
   {
      // determine flipper rotation direction, limits and parking 

      contactAng = angleCur + anglespeed * t;                 // angle at time t

      if (contactAng >= angleMax) contactAng = angleMax;      // stop here
      else if (contactAng <= angleMin) contactAng = angleMin; // stop here

      const float radsin = sinf(contactAng); // Green's transform matrix... rotate angle delta 
      const float radcos = cosf(contactAng); // rotational transform from zero position to position at time t

      // rotate angle delta unit vector, rotates system according to flipper face angle
      const Vertex2D vt(
         vp.x *radcos - vp.y *radsin + flipperbase.x,         //rotate and translate to world position
         vp.y *radcos + vp.x *radsin + flipperbase.y);

      ballvtx = ballx + ballvx*t - vt.x;                      // new ball position relative to flipper end radius
      ballvty = bally + ballvy*t - vt.y;

      cbcedist = sqrtf(ballvtx*ballvtx + ballvty*ballvty);    // center ball to center end radius distance

      bfend = cbcedist - ballrEndr;                           // ball face-to-radius surface distance

      if (fabsf(bfend) <= C_PRECISION) break;

      if (k == 1) // end of pass one ... set full interval pass, t = dtime
      { // test for extreme conditions
         if (bfend < -(ball.m_radius + feRadius)) return -1.0f; // too deeply embedded, ambigious position
         if (bfend <= (float)PHYS_TOUCH)
            break; // inside the clearance limits

         t0 = t1 = dtime; d0 = 0; d1 = bfend; // set for second pass, force t=dtime
      }
      else if (k == 2) // end pass two, check if zero crossing on initial interval, exit if none
      {
         if (dp*bfend > 0.0f) return -1.0f;	// no solution ... no obvious zero crossing

         t0 = 0; t1 = dtime; d0 = dp; d1 = bfend; // set initial boundaries
      }
      else // (k >= 3) // MFP root search +++++++++++++++++++++++++++++++++++++++++
      {
         if (bfend*d0 <= 0.0f) // zero crossing
         {
            t1 = t; d1 = bfend; if (dp*bfend > 0.f) d0 *= 0.5f;
         } // move right interval limit
         else
         {
            t0 = t; d0 = bfend; if (dp*bfend > 0.f) d1 *= 0.5f;
         } // move left interval limit
      }

      t = t0 - d0*(t1 - t0) / (d1 - d0); // estimate next t
      dp = bfend;                        // remember

   } //for loop
   //+++ End time interation loop found time t soultion ++++++

   if (infNaN(t) || t < 0.f || t > dtime                             // time is outside this frame ... no collision
      ||
      ((k > C_INTERATIONS) && (fabsf(bfend) > ball.m_radius*0.25f))) // last ditch effort to accept a solution
      return -1.0f; // no solution

   // here ball and flipper end are in contact .. well in most cases, near and embedded solutions need calculations	

   const float hitz = ball.m_pos.z + ball.m_vel.z*t; // check for a hole, relative to ball rolling point at hittime

   if ((hitz + ball.m_radius*0.5f) < m_hitBBox.zlow  // check limits of object's height and depth
    || (hitz - ball.m_radius*0.5f) > m_hitBBox.zhigh)
      return -1.0f;

   // ok we have a confirmed contact, calc the stats, remember there are "near" solution, so all
   // parameters need to be calculated from the actual configuration, i.e. contact radius must be calc'ed

   const float inv_cbcedist = 1.0f / cbcedist;
   coll.m_hitnormal.x = ballvtx*inv_cbcedist; // normal vector from flipper end to ball
   coll.m_hitnormal.y = ballvty*inv_cbcedist;
   coll.m_hitnormal.z = 0.0f;

   const Vertex2D dist(
      ball.m_pos.x + ballvx*t - ball.m_radius*coll.m_hitnormal.x - m_flipperMover.m_hitcircleBase.center.x, // vector from base to flipperEnd plus the projected End radius
      ball.m_pos.y + ballvy*t - ball.m_radius*coll.m_hitnormal.y - m_flipperMover.m_hitcircleBase.center.y);

   const float distance = sqrtf(dist.x*dist.x + dist.y*dist.y);	// distance from base center to contact point

   if ((contactAng >= angleMax && anglespeed > 0.f) || (contactAng <= angleMin && anglespeed < 0.f)) // hit limits ??? 
      anglespeed = 0.f;                    // rotation stopped

   const float inv_distance = 1.0f / distance;
   coll.m_hitvel.x = -dist.y*inv_distance; // Unit Tangent vector velocity of contact point(rotate normal right)
   coll.m_hitvel.y =  dist.x*inv_distance;

   //!! unused coll.m_hitmoment = distance;        // moment arm diameter
   coll.m_hitmoment_bit = (distance == 0.f);
   //!! unused coll.m_hitangularrate = anglespeed; // radians/time at collison

   //recheck using actual contact angle of velocity direction
   const Vertex2D dv(
      ballvx - coll.m_hitvel.x *anglespeed*distance,
      ballvy - coll.m_hitvel.y *anglespeed*distance); // delta velocity ball to face

   const float bnv = dv.x*coll.m_hitnormal.x + dv.y*coll.m_hitnormal.y; // dot Normal to delta v

   if (bnv >= 0.f)
      return -1.0f; // not hit ... ball is receding from face already, must have been embedded or shallow angled

   coll.m_isContact = (fabsf(bnv) <= C_CONTACTVEL && bfend <= (float)PHYS_TOUCH);
   if(coll.m_isContact)
      coll.m_hit_org_normalvelocity = bnv;

   coll.m_hitdistance = bfend; // actual contact distance ..
   //coll.m_hitRigid = true;   // collision type

   return t;
}


float HitFlipper::HitTestFlipperFace(const BallS& ball, const float dtime, CollisionEvent& coll, const bool face1) const
{
   const float angleCur = m_flipperMover.m_angleCur;
   float anglespeed = m_flipperMover.m_angleSpeed; // rotation rate

   const Vertex2D flipperbase = m_flipperMover.m_hitcircleBase.center;
   const float feRadius = m_flipperMover.m_endradius;

   const float angleMin = min(m_flipperMover.m_angleStart, m_flipperMover.m_angleEnd);
   const float angleMax = max(m_flipperMover.m_angleStart, m_flipperMover.m_angleEnd);

   const float ballvx = ball.m_vel.x;
   const float ballvy = ball.m_vel.y;

   // flipper positions at zero degrees rotation

   float ffnx = m_flipperMover.m_zeroAngNorm.x;       // flipper face normal vector //Face2
   if (face1) ffnx = -ffnx;                           // negative for face1 (left face)

   const float ffny = m_flipperMover.m_zeroAngNorm.y; // norm y component same for either face
   const Vertex2D vp(                                 // face segment V1 point
      m_flipperMover.m_hitcircleBase.radius*ffnx,     // face endpoint of line segment on base radius
      m_flipperMover.m_hitcircleBase.radius*ffny);

   Vertex2D F;             // flipper face normal

   float bffnd;            // ball flipper face normal distance (negative for normal side)
   float ballvtx, ballvty; // new ball position at time t in flipper face coordinate
   float contactAng;

   float t0, t1, d0, d1, dp; // Modified False Position control

   float t = 0.f; //start first interval ++++++++++++++++++++++++++
   int k;
   for (k = 1; k <= C_INTERATIONS; ++k)
   {
      // determine flipper rotation direction, limits and parking

      contactAng = angleCur + anglespeed * t;                 // angle at time t

      if (contactAng >= angleMax) contactAng = angleMax;      // stop here
      else if (contactAng <= angleMin) contactAng = angleMin; // stop here

      const float radsin = sinf(contactAng); // Green's transform matrix... rotate angle delta 
      const float radcos = cosf(contactAng); // rotational transform from current position to position at time t

      F.x = ffnx *radcos - ffny *radsin;     // rotate to time t, norm and face offset point
      F.y = ffny *radcos + ffnx *radsin;

      const Vertex2D vt(
         vp.x *radcos - vp.y *radsin + flipperbase.x, // rotate and translate to world position
         vp.y *radcos + vp.x *radsin + flipperbase.y);

      ballvtx = ball.m_pos.x + ballvx*t - vt.x;       // new ball position relative to rotated line segment endpoint
      ballvty = ball.m_pos.y + ballvy*t - vt.y;

      bffnd = ballvtx *F.x + ballvty *F.y - ball.m_radius; // normal distance to segment 

      if (fabsf(bffnd) <= C_PRECISION) break;

      // loop control, boundary checks, next estimate, etc.

      if (k == 1) // end of pass one ... set full interval pass, t = dtime
      {           // test for already inside flipper plane, either embedded or beyond the face endpoints
         if (bffnd < -(ball.m_radius + feRadius)) return -1.0f; // wrong side of face, or too deeply embedded			
         if (bffnd <= (float)PHYS_TOUCH)
            break; // inside the clearance limits, go check face endpoints

         t0 = t1 = dtime; d0 = 0.f; d1 = bffnd; // set for second pass, so t=dtime
      }
      else if (k == 2) // end pass two, check if zero crossing on initial interval, exit
      {
         if (dp*bffnd > 0.0f) return -1.0f;       // no solution ... no obvious zero crossing
         t0 = 0; t1 = dtime; d0 = dp; d1 = bffnd; // testing MFP estimates
      }
      else // (k >= 3) // MFP root search +++++++++++++++++++++++++++++++++++++++++
      {
         if (bffnd*d0 <= 0.0f) // zero crossing
         {
            t1 = t; d1 = bffnd; if (dp*bffnd > 0.0f) d0 *= 0.5f;
         } // move right limits
         else
         {
            t0 = t; d0 = bffnd; if (dp*bffnd > 0.0f) d1 *= 0.5f;
         } // move left limits
      }

      t = t0 - d0*(t1 - t0) / (d1 - d0); // next estimate
      dp = bffnd;                        // remember
   } //for loop

   //+++ End time interation loop found time t solution ++++++

   if (infNaN(t) || t < 0.f || t > dtime                             // time is outside this frame ... no collision
      ||
      ((k > C_INTERATIONS) && (fabsf(bffnd) > ball.m_radius*0.25f))) // last ditch effort to accept a near solution
      return -1.0f; // no solution

   // here ball and flipper face are in contact... past the endpoints, also, don't forget embedded and near solution

   Vertex2D T; // flipper face tangent
   if (face1)  // left face?
   {
      T.x = -F.y; T.y = F.x;
   } // rotate to form Tangent vector
   else
   {
      T.x = F.y; T.y = -F.x;
   } // rotate to form Tangent vector

   const float bfftd = ballvtx * T.x + ballvty * T.y;   // ball to flipper face tanget distance

   const float len = m_flipperMover.m_flipperradius * m_flipperMover.m_zeroAngNorm.x; // face segment length ... e.g. same on either face
   if (bfftd < -C_TOL_ENDPNTS || bfftd > len + C_TOL_ENDPNTS) return -1.0f;	// not in range of touching

   const float hitz = ball.m_pos.z + ball.m_vel.z*t;    // check for a hole, relative to ball rolling point at hittime

   if ((hitz + ball.m_radius*0.5f) < m_hitBBox.zlow     // check limits of object's height and depth
    || (hitz - ball.m_radius*0.5f) > m_hitBBox.zhigh)
      return -1.0f;

   // ok we have a confirmed contact, calc the stats, remember there are "near" solution, so all
   // parameters need to be calculated from the actual configuration, i.e contact radius must be calc'ed

   coll.m_hitnormal.x = F.x; // hit normal is same as line segment normal
   coll.m_hitnormal.y = F.y;
   coll.m_hitnormal.z = 0.0f;

   const Vertex2D dist( // calculate moment from flipper base center
      ball.m_pos.x + ballvx*t - ball.m_radius*F.x - m_flipperMover.m_hitcircleBase.center.x,  // center of ball + projected radius to contact point
      ball.m_pos.y + ballvy*t - ball.m_radius*F.y - m_flipperMover.m_hitcircleBase.center.y); // all at time t

   const float distance = sqrtf(dist.x*dist.x + dist.y*dist.y); // distance from base center to contact point

   const float inv_dist = 1.0f / distance;
   coll.m_hitvel.x = -dist.y*inv_dist; // Unit Tangent velocity of contact point(rotate Normal clockwise)
   coll.m_hitvel.y =  dist.x*inv_dist;

   //coll.hitvelocity.z = 0.0f; // used as normal velocity so far, only if isContact is set, see below

   if ((contactAng >= angleMax && anglespeed > 0.f) || (contactAng <= angleMin && anglespeed < 0.f)) // hit limits ???
      anglespeed = 0.0f;                           // rotation stopped

   //!! unused coll.m_hitmoment = distance;        // moment arm diameter
   coll.m_hitmoment_bit = (distance == 0.f);
   //!! unused coll.m_hitangularrate = anglespeed; // radians/time at collison

   const Vertex2D dv(
      ballvx - coll.m_hitvel.x *(anglespeed*distance),
      ballvy - coll.m_hitvel.y *(anglespeed*distance)); // delta velocity ball to face

   const float bnv = dv.x*coll.m_hitnormal.x + dv.y*coll.m_hitnormal.y; // dot Normal to delta v

   coll.m_isContact = (fabsf(bnv) <= C_CONTACTVEL && bffnd <= (float)PHYS_TOUCH);
   if(coll.m_isContact)
      coll.m_hit_org_normalvelocity = bnv;
   else if (bnv > C_LOWNORMVEL)
      return -1.0f; // not hit ... ball is receding from endradius already, must have been embedded

   coll.m_hitdistance = bffnd; // normal ...actual contact distance ...
   //coll.m_hitRigid = true;   // collision type

   return t;
}


void HitFlipper::Collide(const CollisionEvent& coll)
{
   HitBall* const pball = coll.m_ball;
   const Vertex3Ds normal = coll.m_hitnormal;

   const Vertex3Ds rB = -pball->m_d.m_radius * normal;
   const Vertex3Ds hitPos = pball->m_d.m_pos + rB;

   const Vertex3Ds cF(
      m_flipperMover.m_hitcircleBase.center.x,
      m_flipperMover.m_hitcircleBase.center.y,
      pball->m_d.m_pos.z);           // make sure collision happens in same z plane where ball is

   const Vertex3Ds rF = hitPos - cF; // displacement relative to flipper center

   const Vertex3Ds vB = pball->SurfaceVelocity(rB);
   const Vertex3Ds vF = m_flipperMover.SurfaceVelocity(rF);
   const Vertex3Ds vrel = vB - vF;
   float bnv = normal.Dot(vrel);     // relative normal velocity

#ifdef DEBUG_FLIPPERS
   PLOGD << "Collision";
   PLOGD << "  normal: " << normal.x << ' ' << normal.y << ' ' << normal.z;
   PLOGD << "  rel.vel.: " << vrel.x << ' ' << vrel.y << ' ' << vrel.z;
   PLOGD << "  ball vel. " << pball->m_vel.x << ' ' << pball->m_vel.y << ' ' << pball->m_vel.z;
   PLOGD << "  norm.vel.: " << bnv;
   PLOGD << "  flipper: " << m_flipperMover.m_angleCur << ' ' << m_flipperMover.m_angleSpeed;
#endif

   if (bnv >= -C_LOWNORMVEL)          // nearly receding ... make sure of conditions
   {                                  // otherwise if clearly approaching .. process the collision
      if (bnv > C_LOWNORMVEL) return; // is this velocity clearly receding (i.e must > a minimum)		
#ifdef C_EMBEDDED
      if (coll.m_hitdistance < -C_EMBEDDED)
         bnv = -C_EMBEDSHOT;          // has ball become embedded???, give it a kick
      else return;
#endif
   }
   if (BallControl* const ballControl = m_physics->GetBallControl())
      ballControl->SetDraggedBall(pball->m_pBall); // Ball control most recently collided with flipper

#ifdef C_DISP_GAIN
   // correct displacements, mostly from low velocity blindness, an alternative to true acceleration processing
   float hdist = -C_DISP_GAIN * coll.m_hitdistance; // distance found in hit detection
   if (hdist > 1.0e-4f)
   {
      if (hdist > C_DISP_LIMIT)
         hdist = C_DISP_LIMIT; // crossing ramps, delta noise
      pball->m_d.m_pos += hdist * coll.m_hitnormal; // push along norm, back to free area; use the norm, but is not correct
   }
#endif

   // angular response to impulse in normal direction
   Vertex3Ds angResp = CrossProduct(rF, normal);

   // Check if flipper is in contact with its stopper and the collision impulse
   // would push it beyond the stopper. In that case, don't allow any transfer
   // of kinetic energy from ball to flipper. This avoids overly dead bounces
   // in that case.
   const float angImp = -angResp.z; // minus because impulse will apply in -normal direction
   float flipperResponseScaling = 1.0f;
   if (m_flipperMover.m_isInContact && m_flipperMover.m_contactTorque * angImp >= 0.f)
   {
      // if impulse pushes against stopper, allow no loss of kinetic energy to flipper
      // (still allow flipper recoil, but a diminished amount)
      angResp.SetZero();
      flipperResponseScaling = 0.5f;
   }

   // Rubber has a coefficient of restitution which decreases with the impact velocity.
   // We use a heuristic model which decreases the COR according to a falloff parameter:
   // 0 = no falloff, 1 = half the COR at 1 m/s (18.53 speed units)
   const float epsilon = ElasticityWithFalloff(m_elasticity, m_elasticityFalloff, bnv);

   const float invMass = 1.0f/pball->m_d.m_mass;
   float impulse = -(1.0f + epsilon) * bnv / (invMass + normal.Dot(CrossProduct(angResp / m_flipperMover.m_inertia, rF)));
   Vertex3Ds flipperImp = -(impulse * flipperResponseScaling) * normal;

#ifdef DEBUG_FLIPPERS
   PLOGD << "  epsilon: " << epsilon;
   PLOGD << "  angular response: " << normal.Dot(CrossProduct(angResp / m_flipperMover.m_inertia, rF));
#endif

   Vertex3Ds rotI = CrossProduct(rF, flipperImp);
   if (m_flipperMover.m_isInContact)
   {
      if (rotI.z * m_flipperMover.m_contactTorque < 0.f) // pushing against the solenoid?
      {
         // Get a bound on the time the flipper needs to return to static conditions.
         // If it's too short, we treat the flipper as static during the whole collision.
         const float recoilTime = -rotI.z / m_flipperMover.m_contactTorque; // time flipper needs to eliminate this impulse, in 10ms

         // Check ball normal velocity after collision. If the ball rebounded
         // off the flipper, we need to make sure it does so with full
         // reflection, i.e., treat the flipper as static, otherwise
         // we get overly dead bounces.
         const float bnv_after = bnv + impulse * invMass;

#ifdef DEBUG_FLIPPERS
         PLOGD << "  recoil time: " << recoilTime << "  norm.vel after: " << bnv_after;
#endif
         if (recoilTime <= 0.5f || bnv_after > 0.f)
         {
            // treat flipper as static for this impact
            impulse = -(1.0f + epsilon) * bnv * pball->m_d.m_mass;
            flipperImp.SetZero();
            rotI.SetZero();
         }
      }
   }

   pball->m_d.m_vel += (impulse * invMass) * normal;     // new velocity for ball after impact
   m_flipperMover.ApplyImpulse(rotI);

   // apply friction

   Vertex3Ds tangent = vrel - vrel.Dot(normal) * normal; // calc the tangential velocity

   const float tangentSpSq = tangent.LengthSquared();
   if (tangentSpSq > 1e-6f)
   {
      tangent /= sqrtf(tangentSpSq);      // normalize to get tangent direction
      const float vt = vrel.Dot(tangent); // get speed in tangential direction

      // compute friction impulse
      const Vertex3Ds crossB = CrossProduct(rB, tangent);
      float kt = invMass + tangent.Dot(CrossProduct(crossB / pball->Inertia(), rB));

      const Vertex3Ds crossF = CrossProduct(rF, tangent);
      kt += tangent.Dot(CrossProduct(crossF / m_flipperMover.m_inertia, rF)); // flipper only has angular response

      // friction impulse can't be greater than coefficient of friction times collision impulse (Coulomb friction cone)
      // (a negative friction coefficient or impulse means no friction; loading and setters already clamp the coefficient at 0)
      const float maxFric = fmaxf(m_friction, 0.f) * fmaxf(impulse, 0.f);
      const float jt = clamp(-vt / kt, -maxFric, maxFric);

      pball->ApplySurfaceImpulse(jt * crossB, jt * tangent);
      m_flipperMover.ApplyImpulse(-jt * crossF);
   }

#ifdef C_DYNAMIC
   pball->m_dynamic = C_DYNAMIC; // reactive ball if quenched
#endif

   if ((bnv < -0.25f) && (m_physics->GetTimeMsec() - m_last_hittime) > 250) // limit rate to 250 milliseconds per event
   {
      //!! unused const float distance = coll.m_hitmoment;                // moment .... and the flipper response
      const float flipperHit = /*(distance == 0.0f)*/ coll.m_hitmoment_bit ? -1.0f : -bnv; // move event processing to end of collision handler...
      if (flipperHit < 0.f)
         m_flipperMover.m_pflipper->FireGroupEvent(DISPID_HitEvents_Hit); // simple hit event
      else
         m_flipperMover.m_pflipper->FireVoidEventParm(DISPID_FlipperEvents_Collide, flipperHit); // collision velocity (normal to face)
   }

   m_last_hittime = m_physics->GetTimeMsec(); // keep resetting until idle for 250 milliseconds

   // Haptics use their own trigger rather than the script event gate above: that gate counts from the last
   // contact of any kind, and a ball resting on the raised flipper touches it every few milliseconds, so the
   // slap that follows never qualified.
   //
   // The impact is the impulse the flipper puts into the ball, and the physics delivers it as a run of contacts:
   // a ball hitting a resting flipper is one contact with the full relative speed, a ball slapped or riding along
   // the moving flipper is a dozen small ones a few milliseconds apart. The normal impact speed of a single
   // contact therefore says little about a slap; the sum over a short window does: it follows the speed the ball
   // leaves with far better than the strongest single contact. What is summed is the speed the ball itself brings
   // towards the flipper face, not the speed relative to the moving face: a flipper firing at a resting ball puts
   // everything into the contact from its own motion, and that is the solenoid the cabinet feels through the
   // button pulse, not a ball hitting the flipper. Contacts of the last RUMBLE_WINDOW_MS are summed. The
   // first contact of a run always plays (the ball arriving, however softly: a held ball rolling on the flipper
   // is felt through these), later ones only when the sum exceeds what was last played by a unit, up to the
   // saturation of the impact scale, so a hit follows to its full strength through the mixer while a resting
   // ball stays silent.
   const float arrival = -normal.Dot(vB); // the ball's own speed towards the face, positive when approaching
   if (bnv < -0.25f && arrival > 0.25f)
   {
      const uint32_t now = m_physics->GetTimeMsec();
      while (m_rumbleContactCount > 0 && now - m_rumbleContactMs[m_rumbleContactTail] > RUMBLE_WINDOW_MS)
      {
         m_rumbleContactTail = (m_rumbleContactTail + 1) % RUMBLE_CONTACTS;
         m_rumbleContactCount--;
      }
      const bool firstOfRun = (m_rumbleContactCount == 0);
      if (firstOfRun)
         m_rumblePlayed = 0.f;
      if (m_rumbleContactCount < RUMBLE_CONTACTS)
      {
         const int head = (m_rumbleContactTail + m_rumbleContactCount) % RUMBLE_CONTACTS;
         m_rumbleContactMs[head] = now;
         m_rumbleContactImpact[head] = arrival;
         m_rumbleContactCount++;
      }
      float sum = 0.f;
      for (int i = 0; i < m_rumbleContactCount; i++)
         sum += m_rumbleContactImpact[(m_rumbleContactTail + i) % RUMBLE_CONTACTS];
      if (firstOfRun || (sum > m_rumblePlayed + 1.f && m_rumblePlayed < RUMBLE_FULL_IMPACT))
      {
         m_rumblePlayed = sum;
         m_physics->PlayFlipperContactRumble(-sum);
      }
   }

#ifdef DEBUG_FLIPPERS
   PLOGD << "   ---- after collision ----\n";
   PLOGD << "  ball vel. " << pball->m_vel.x << ' ' << pball->m_vel.y << ' ' << pball->m_vel.z;
   PLOGD << "  flipper: " << m_flipperMover.m_angleCur << ' ' << m_flipperMover.m_angleSpeed;
#endif
}

void HitFlipper::Contact(CollisionEvent& coll, const float dtime)
{
   HitBall* const pball = coll.m_ball;

   const Vertex3Ds normal = coll.m_hitnormal;

#ifdef C_EMBEDDED
   if (coll.m_hitdistance < -C_EMBEDDED)
      pball->m_d.m_vel += normal*0.1f; //!! magic to avoid balls being pushed by each other through resting flippers!
#endif

   const Vertex3Ds rB = -pball->m_d.m_radius * normal;
   const Vertex3Ds hitPos = pball->m_d.m_pos + rB;

   const Vertex3Ds cF(
      m_flipperMover.m_hitcircleBase.center.x,
      m_flipperMover.m_hitcircleBase.center.y,
      pball->m_d.m_pos.z);           // make sure collision happens in same z plane where ball is

   const Vertex3Ds rF = hitPos - cF; // displacement relative to flipper center

   const Vertex3Ds vB = pball->SurfaceVelocity(rB);
   const Vertex3Ds vF = m_flipperMover.SurfaceVelocity(rF);
   const Vertex3Ds vrel = vB - vF;

   const float normVel = vrel.Dot(normal); // this should be zero, but only up to +/- C_CONTACTVEL

#ifdef DEBUG_FLIPPERS
   PLOGD << "Flipper contact - rel.vel. " << normVel;
#endif

   // If some collision has changed the ball's velocity, we may not have to do anything.
   if (normVel <= C_CONTACTVEL)
   {
      // compute accelerations of point on ball and flipper
      const Vertex3Ds aB = pball->SurfaceAcceleration(rB);
      const Vertex3Ds aF = m_flipperMover.SurfaceAcceleration(rF);
      const Vertex3Ds arel = aB - aF;

      // time derivative of the normal vector
      const Vertex3Ds normalDeriv = CrossZ(m_flipperMover.m_angleSpeed, normal);

      // relative acceleration in the normal direction
      // V10_9: gap g = (c - p).n - R between the ball center c and the flipper surface point p (n body-fixed: exact on the faces):
      // g'' = (a_c - a_p).n + 2 (v_c - v_p).n' + (c - p).n'', the last term being -R w^2 (n'' = alpha x n - w^2 n, c - p = R n),
      // so a ball turning with the flipper keeps its gap.
      //!! TODO: on the end/base circles the normal follows the ball, not the flipper: the gap acceleration then misses
      // |v_rel,t - w (R + r)|^2 / (R + r) (r: circle radius, v_rel,t: tangential velocity of the ball center relative to the circle
      // center), so a ball sliding over the tip gets too much support. Needs the touched feature (face, end, base) recorded in the
      // CollisionEvent by HitTest; do it together with end cap contacts (HitTestFlipperEnd rejects resting contacts, see the
      // should_fail test "The flipper end cap provides the same contact support")
      // V10_8: uses the ball's material contact point instead of its center, and omits -R w^2. The material point's centripetal
      // term (w x (w x rB), >= 0 along n for any spin) reads as separating, so a spinning ball loses its support (early out or a
      // weaker impulse), and its spin enters the n' term; without -R w^2 (e.g. ~6 VPU/VPT^2 late in a stroke, against a drive of
      // ~35) a ball on a swinging flipper lags behind and bounces off as a collision. Friction below keeps the material point (slip)
      const bool profile109 = m_flipperMover.GetPhysicProfile() == PhysicProfile::V10_9;
      const float normAcc = profile109
         ? (pball->m_physics->GetGravity() + pball->m_physics->GetFrameAcceleration() - aF).Dot(normal) + 2.0f * normalDeriv.Dot(pball->m_d.m_vel - vF)
            - pball->m_d.m_radius * (m_flipperMover.m_angleSpeed * m_flipperMover.m_angleSpeed)
         : arel.Dot(normal) + 2.0f * normalDeriv.Dot(vrel);

      if (normAcc >= 0.f) // objects accelerating away from each other, nothing to do
         return;

      // hypothetical accelerations arising from a unit contact force in normal direction
      const float invMass = 1.0f/pball->m_d.m_mass;
      const Vertex3Ds aBc = invMass * normal;
      const Vertex3Ds cross = CrossProduct(rF, -normal);
      const Vertex3Ds aFc = CrossProduct(cross / m_flipperMover.m_inertia, rF);
      // V10_9: a flipper on its stop stays static when the ball presses it into the stop (rigid), or pushes it off the stop
      // (against the coil) with less torque than the coil holds it with (cradled ball): the ball takes the whole support and
      // friction. V10_8 treats it as free: the ball gets only part of the support (~44% for a default flipper), the flipper's
      // share (and part of the friction) is discarded when UpdateVelocities puts it back on its stop; the normal velocity reset
      // below covers the support shortfall
      bool flipperStatic = false;
      if (profile109 && m_flipperMover.m_isInContact)
         flipperStatic = cross.z * m_flipperMover.m_contactTorque >= 0.f
            || (-normAcc * pball->m_d.m_mass) * fabsf(cross.z) <= fabsf(m_flipperMover.m_contactTorque);
      const float contactForceAcc = flipperStatic ? normal.Dot(aBc) : normal.Dot(aBc - aFc);

      assert(contactForceAcc > 0.f);

      // find j >= 0 such that normAcc + j * contactForceAcc >= 0  (bodies should not accelerate towards each other)

      const float j = -normAcc / contactForceAcc;

      pball->m_d.m_vel += ((j * dtime) * invMass - coll.m_hit_org_normalvelocity) * normal; // kill any existing normal velocity
      if (!flipperStatic)
         m_flipperMover.ApplyImpulse((j * dtime) * cross);

      // apply friction

      // first check for slippage
      const Vertex3Ds slip = vrel - normVel * normal; // calc the tangential slip velocity

      const float maxFric = j * fmaxf(m_friction, 0.f); // j >= 0, a negative friction coefficient means no friction

      const float slipspeed = slip.Length();
      Vertex3Ds slipDir,crossF;
      float numer, denomF;
      if (slipspeed < C_PRECISION) // slip speed zero - static friction case
      {
         const Vertex3Ds slipAcc = arel - arel.Dot(normal) * normal; // calc the tangential slip acceleration

         // neither slip velocity nor slip acceleration? nothing to do here
         if (slipAcc.LengthSquared() < 1e-6f)
            return;

         slipDir = slipAcc;
         slipDir.Normalize();

         numer = -slipDir.Dot(arel);
         crossF = CrossProduct(rF, slipDir);
         // V10_8 had a sign quirk here (a negative flipper inertia in the static friction response)
         denomF = slipDir.Dot(CrossProduct(crossF / (profile109 ? m_flipperMover.m_inertia : -m_flipperMover.m_inertia), rF));
      }
      else // nonzero slip speed - dynamic friction case
      {
         slipDir = slip / slipspeed;

         numer = -slipDir.Dot(vrel);
         crossF = CrossProduct(rF, slipDir);
         denomF = slipDir.Dot(CrossProduct(crossF / m_flipperMover.m_inertia, rF));
      }

      if (flipperStatic)
         denomF = 0.f;
      const Vertex3Ds crossB = CrossProduct(rB, slipDir);
      const float denomB = invMass + slipDir.Dot(CrossProduct(crossB / pball->Inertia(), rB));
      // Dynamic case, V10_9: the full slip-removing impulse, bounded by mu * j * dtime; V10_8: dtime times it (sliding friction
      // depends on the step length, as in HitBall::ApplyFriction). Static case: numer is an acceleration, times dtime
      const float fricImpulse = (profile109 && slipspeed >= C_PRECISION)
         ? clamp(numer / (denomB + denomF), -maxFric * dtime, maxFric * dtime)
         : dtime * clamp(numer / (denomB + denomF), -maxFric, maxFric);

      pball->ApplySurfaceImpulse(fricImpulse * crossB, fricImpulse * slipDir);
      if (!flipperStatic)
         m_flipperMover.ApplyImpulse(-fricImpulse * crossF);
#ifdef NEW_PHYSICS
      pball->ApplyRotationalFriction(normal, m_friction, (j * dtime) * invMass); // spin and rolling friction on the flipper too
#endif
   }
}

void HitFlipper::DrawUI(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList* drawList, bool fill) const
{
   if (m_enabled)
   {
      const float angle = m_flipperMover.m_angleCur;
      const ImU32 lCol = ImGui::GetColorU32(ImGuiCol_PlotLines), fCol = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
      const Vertex2D p0 = project(Vertex3Ds(m_flipperMover.m_hitcircleBase.center.x, m_flipperMover.m_hitcircleBase.center.y, m_hitBBox.zlow));
      const Vertex2D q0 = project(Vertex3Ds(m_flipperMover.m_hitcircleBase.center.x, m_flipperMover.m_hitcircleBase.center.y, m_hitBBox.zhigh));
      Vertex2D p2, q2;
      for (int i = 0; i <= 32; i++)
      {
         Vertex2D center = m_flipperMover.m_hitcircleBase.center;
         float radius;
         if ((i >= 16) && (i < 32))
         {
            const float anglerad = angle;
            radius = m_flipperMover.m_endradius;
            center.x += sinf(anglerad) * m_flipperMover.m_flipperradius;
            center.y -= cosf(anglerad) * m_flipperMover.m_flipperradius;
         }
         else
         {
            radius = m_flipperMover.m_hitcircleBase.radius;
         }
         float pA = angle + static_cast<float>(i) * static_cast<float>(2. * M_PI / 32.);
         const Vertex2D p1 = p2;
         p2 = project(Vertex3Ds(center.x + radius * cosf(pA), center.y + radius * sinf(pA), m_hitBBox.zlow));
         const Vertex2D q1 = q2;
         q2 = project(Vertex3Ds(center.x + radius * cosf(pA), center.y + radius * sinf(pA), m_hitBBox.zhigh));
         if (i > 0 && p0.x != FLT_MAX && p1.x != FLT_MAX && p2.x != FLT_MAX)
         {
            if (fill)
               drawList->AddTriangleFilled(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), fCol);
            drawList->AddLine(ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), lCol);
         }
         if (i > 0 && q0.x != FLT_MAX && q1.x != FLT_MAX && q2.x != FLT_MAX)
         {
            if (fill)
               drawList->AddTriangleFilled(ImVec2(q0.x, q0.y), ImVec2(q1.x, q1.y), ImVec2(q2.x, q2.y), fCol);
            drawList->AddLine(ImVec2(q1.x, q1.y), ImVec2(q2.x, q2.y), lCol);
         }
         if (i > 0 && p1.x != FLT_MAX && p2.x != FLT_MAX && q1.x != FLT_MAX && q2.x != FLT_MAX)
         {
            if (fill)
               drawList->AddQuadFilled(ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), ImVec2(q2.x, q2.y), ImVec2(q1.x, q1.y), fCol);
            else
               drawList->AddQuad(ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), ImVec2(q2.x, q2.y), ImVec2(q1.x, q1.y), fCol);
         }
      }
   }
}
