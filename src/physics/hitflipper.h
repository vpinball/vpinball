// license:GPLv3+

#pragma once

#include "collide.h"

//#define DEBUG_FLIPPERS

class Flipper;

class FlipperMoverObject : public MoverObject
{
public:
   // profile: of the engine the flipper is built for, it selects the inertia model (see PhysicsEngine::GetPhysicProfile)
   FlipperMoverObject(const Vertex2D& center, const float baser, const float endr, const float flipr, const float angleStart, float angleEnd,
      const float zlow, const float zhigh, Flipper* const pflipper, PhysicProfile profile);

   void UpdateDisplacements(const float dtime) override;
   void UpdateVelocities() override;

   bool AddToList() const override { return true; }

   void SetSolenoidState(const bool s);
   float GetStrokeRatio() const;

   // Recomputes m_zeroAngNorm, m_inertiaShape and m_inertia
   // from current geometry (m_hitcircleBase.radius, m_endradius, m_flipperradius)
   // and current mass (m_d.m_OverrideMass or m_d.m_mass).
   // Called from the constructor and from HitFlipper::UpdatePhysicsFromFlipper
   // so live edits to mass propagate. Geometry edits via the COM API today
   // do not propagate to the runtime mover, but this helper is ready for the wiring
   void UpdateInertia();
   // V10_9 moment of inertia per unit mass about the pivot: convex hull of base and end circles, uniform density
   // (V10_8 uses the rod model flipr^2 / 3)
   static float ComputeInertiaShape(const float baser, const float endr, const float flipr);

   void SetStartAngle(const float r);
   void SetEndAngle(const float r);
   float GetReturnRatio() const;
   float GetMass() const;
   void SetMass(const float m);
   float GetStrength() const;

   // rigid body functions
   Vertex3Ds SurfaceVelocity(const Vertex3Ds& surfP) const;
   Vertex3Ds SurfaceAcceleration(const Vertex3Ds& surfP) const;

   float GetHitTime() const;

   void ApplyImpulse(const Vertex3Ds& rotI);

   Flipper *m_pflipper;

   //float m_faceLength;
   HitCircle m_hitcircleBase;
   float m_endradius;
   float m_flipperradius;

   // kinematic state
   float m_angularMomentum;
   float m_angularAcceleration;
   float m_angleSpeed;
   float m_angleCur;

   float m_curTorque;
   float m_contactTorque;

   float m_angleStart, m_angleEnd;

   float m_inertia; // moment of inertia: shape-accurate under the V10_9 profile, rod approximation (mass * flipr^2 / 3) under V10_8
   float m_inertiaShape = 0.f; // shape-only factor k^2 (length^2), so m_inertia = mass * m_inertiaShape (V10_9 only)

   Vertex2D m_zeroAngNorm;  // base norms at zero degrees

   short m_enableRotateEvent; // -1,0,1

   bool m_direction;

   bool m_solState;         // is solenoid enabled?
   bool m_isInContact;

   bool m_enabled;
   bool m_lastHitFace;

#ifdef DEBUG_FLIPPERS
   uint32_t m_startTime;
#endif
};

class HitFlipper : public HitObject
{
public:
   HitFlipper(const Vertex2D& center, const float baser, const float endr, const float flipr, const float angleStart, const float angleEnd,
              const float zlow, const float zhigh, Flipper* const pflipper, PhysicProfile profile); // profile: see FlipperMoverObject
   ~HitFlipper() override { /*m_pflipper->m_phitflipper = nullptr;*/ }

   float HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const override;
   int GetType() const override { return eFlipper; }
   void Collide(const CollisionEvent& coll) override;
   void Contact(CollisionEvent& coll, const float dtime) override;
   void CalcHitBBox() override;
   MoverObject *GetMoverObject() override { return &m_flipperMover; }

   void UpdatePhysicsFromFlipper();

   float HitTestFlipperFace(const BallS& ball, const float dtime, CollisionEvent& coll, const bool face1) const;
   float HitTestFlipperEnd(const BallS& ball, const float dtime, CollisionEvent& coll) const;

   float GetHitTime() const { return m_flipperMover.GetHitTime(); }

   void DrawUI(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList* drawList, bool fill) const override;

   FlipperMoverObject m_flipperMover;

private:
   uint32_t m_last_hittime;
   // Contacts of the last RUMBLE_WINDOW_MS, summed for the contact rumble, see Collide()
   static constexpr uint32_t RUMBLE_WINDOW_MS = 80;
   static constexpr int RUMBLE_CONTACTS = 32; // more than a slap delivers within a window
   static constexpr float RUMBLE_FULL_IMPACT = 30.f; // the sum at which the contact rumble saturates in level and length, see InputManager::PlayFlipperContactRumble
   uint32_t m_rumbleContactMs[RUMBLE_CONTACTS];
   float m_rumbleContactImpact[RUMBLE_CONTACTS];
   int m_rumbleContactTail = 0;
   int m_rumbleContactCount = 0;
   float m_rumblePlayed = 0.f; // sum last played, reset when the window runs empty
};
