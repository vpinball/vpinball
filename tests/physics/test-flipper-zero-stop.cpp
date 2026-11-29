// license:GPLv3+
//
// Physics freeze: a flipper whose stop is at angle 0 (a post or diverter helper flipper, e.g. "uppostf" in X-Men Magneto LE,
// start 45, end 0) made PhysicsSimulateCycle loop forever under the FPU mode the player runs physics with (FTZ/DAZ, see
// set_denormals_flush_to_zero in the Player constructor).
//
// Approaching a stop, FlipperMoverObject::GetHitTime returns the time to reach it, and UpdateDisplacements moves the angle by
// m_angleSpeed * hittime. Rounding leaves a remainder of about 2^-24 of the distance: next to a non zero stop it ends within a
// step or two (the remainder is below the ulp of the angle), but next to a stop at 0 the remainder is representable, so the
// chain goes on, each event 2^-24 smaller, down to FLT_MIN. There, m_angleSpeed * hittime is just below FLT_MIN, FTZ flushes it to
// zero: the angle does not move, GetHitTime returns the same 1e-38 time again, and dtime -= hittime no longer changes dtime.
// Non-ball events have no STATICTIME clamp, so the cycle never ends: the game freezes with the main thread at 100%.
//
// The doctest runner does not set FTZ/DAZ (no Player is created), so the tests below set it on the thread that runs the physics.

#include "core/stdafx.h"
#include "../vpx-test.h"
#include "physics-harness.h"

#include "parts/flipper.h"
#include "parts/pintable.h"
#include "physics/PhysicsEngine.h"
#include "physics/hitflipper.h"
#include "physics/physconst.h"
#include "utils/denormals.h"

#include "doctest.h"

#include <bit>
#include <cfloat>
#include <chrono>
#include <future>
#include <thread>

namespace
{

// Runs f with FTZ/DAZ set on the current thread, restoring the previous mode
template <typename F> void WithFlushToZero(F &&f)
{
#if defined(DENORMALS_VIA_MXCSR)
   const unsigned int csr = _mm_getcsr();
   set_denormals_flush_to_zero();
   f();
   _mm_setcsr(csr);
#else
   set_denormals_flush_to_zero();
   f();
#endif
}

// "uppostf" of X-Men Magneto LE (Stern 2012)
Flipper *AddZeroStopFlipper(PhysicsTestHarness &harness)
{
   Flipper *const part = Flipper::COMCreate();
   part->Init(500.f, 1000.f, false);
   part->SetName("ZeroStopFlipper");
   FlipperData &d = part->m_d;
   d.m_BaseRadius = 4.f; d.m_EndRadius = 2.f; d.m_FlipperRadiusMax = d.m_FlipperRadius = 25.f;
   d.m_StartAngle = 45.f; d.m_EndAngle = 0.f;
   d.m_mass = 1.f; d.m_strength = 3300.f; d.m_return = 0.052f; d.m_rampUp = 0.5f; d.m_torqueDamping = 0.55f; d.m_torqueDampingAngle = 5.f;
   harness.GetTable()->AddPart(part);
   part->Release(); // owned by the table
   return part;
}

HitFlipper *GetHitFlipper(Flipper *part)
{
   for (HitObject *ho : part->GetHitObjects(false))
      if (ho->GetType() == eFlipper)
         return static_cast<HitFlipper *>(ho);
   return nullptr;
}

} // namespace

// The event chain toward the stop at 0 must reach it (or stop reporting events) instead of stalling at FLT_MIN
TEST_CASE("Flipper: the event chain toward a stop at angle 0 converges under FTZ/DAZ")
{
   PhysicsTestHarness harness;
   harness.GetTable()->m_physicProfile = PhysicProfile::V10_8;
   Flipper *const part = AddZeroStopFlipper(harness);
   harness.Start();
   HitFlipper *const hf = GetHitFlipper(part);
   REQUIRE(hf != nullptr);
   FlipperMoverObject &mover = hf->m_flipperMover;

   WithFlushToZero([&]()
   {
      // A chain found by brute force: from 0.0130707556 rad at -0.394953161 rad/T, 5 events bring the angle to FLT_MIN, where it stalled
      mover.m_angleCur = std::bit_cast<float>(0x3c5626b9u);
      mover.m_angleSpeed = std::bit_cast<float>(0xbeca374du);
      mover.m_angularMomentum = mover.m_angleSpeed * mover.m_inertia;
      int events = 0;
      for (; events < 100; ++events)
      {
         const float hittime = mover.GetHitTime();
         if (hittime <= 0.f)
            break;
         const float before = mover.m_angleCur;
         mover.UpdateDisplacements(hittime);
         CAPTURE(events);
         CAPTURE(before);
         CAPTURE(hittime);
         REQUIRE(mover.m_angleCur != before); // stalled: the next GetHitTime returns the same time, forever
         if (mover.m_angleSpeed >= 0.f) // reached the stop and bounced
            break;
      }
      CHECK(events < 100);
   });
}

// End to end: a physics step with the flipper next to its stop at 0 must return (it never did, for most speeds)
TEST_CASE("Flipper: a physics step next to a stop at angle 0 terminates under FTZ/DAZ")
{
   // Speeds that stall from FLT_MIN (found by brute force, bit exact)
   for (const uint32_t speedBits : { 0xbeca374du, 0xbed7302bu, 0xbe6520c9u, 0xbdc901a8u, 0xbe5cb4d3u })
   {
      const float speed = std::bit_cast<float>(speedBits);
      CAPTURE(speed);
      PhysicsTestHarness harness;
      harness.GetTable()->m_physicProfile = PhysicProfile::V10_8;
      Flipper *const part = AddZeroStopFlipper(harness);
      harness.Start();
      HitFlipper *const hf = GetHitFlipper(part);
      REQUIRE(hf != nullptr);
      FlipperMoverObject &mover = hf->m_flipperMover;

      // The angle is already FLT_MIN away from the stop at 0 (the state logged on the frozen game). A huge inertia keeps the coil
      // torque applied by UpdateVelocities from changing the speed set here (most speeds stall from FLT_MIN)
      mover.SetSolenoidState(true);
      mover.m_inertia = 1e12f;
      mover.m_angleCur = FLT_MIN;
      mover.m_angleSpeed = speed;
      mover.m_angularMomentum = speed * mover.m_inertia;

      auto step = std::async(std::launch::async, [&]() { WithFlushToZero([&]() { harness.Step(); }); });
      if (step.wait_for(std::chrono::seconds(10)) != std::future_status::ready)
      {
         // The physics thread spins forever: report and stop the runner, it cannot be joined
         MESSAGE("PhysicsSimulateCycle did not terminate (initial speed " << speed << ", flipper angle " << mover.m_angleCur << ", speed " << mover.m_angleSpeed
            << ", hit time " << mover.GetHitTime() << ")");
         fflush(stdout);
         std::_Exit(3);
      }
      CHECK(std::isfinite(mover.m_angleCur));
   }
}
