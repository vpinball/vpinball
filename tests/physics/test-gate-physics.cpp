// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"
#include "physics-harness.h"

#include "parts/ball.h"
#include "parts/gate.h"
#include "parts/pintable.h"
#include "physics/PhysicsEngine.h"
#include "physics/collide.h"
#include "physics/collideex.h"
#include "physics/hitball.h"
#include "physics/physconst.h"

#include "doctest.h"

// Gate setup used by all tests: axis along x at (500,1000), pivot at z = playfield + 60,
// the hanging wire/plate swings along y (negative applied angle tips it toward -y)
static Gate *AddTestGate(PhysicsTestHarness &harness, const bool twoWay, const float minDeg = 0.f, const float maxDeg = 90.f, const GateType type = GateWireW)
{
   Gate *const gate = Gate::COMCreate();
   gate->Init(500.f, 1000.f, false);
   gate->SetName("Gate");
   gate->m_d.m_length = 90.f;
   gate->m_d.m_heightScale = 90.f * Gate::GetReferenceHeight(type);
   gate->m_d.m_zOffset = 60.f;
   gate->m_d.m_rotation = 0.f;
   gate->m_d.m_twoWay = twoWay;
   gate->m_d.m_collidable = true;
   gate->m_d.m_showBracket = false;
   gate->m_d.m_type = type;
   gate->m_d.m_angleMin = ANGTORAD(minDeg);
   gate->m_d.m_angleMax = ANGTORAD(maxDeg);
   gate->m_d.m_damping = 0.999f;
   gate->m_d.m_gravityfactor = 1.f;
   harness.GetTable()->AddPart(gate);
   gate->Release();
   return gate;
}

static float GateAngleDeg(const Gate *gate)
{
   float angle = 0.f;
   const_cast<Gate *>(gate)->get_CurrentAngle(&angle);
   return angle;
}

// The dedicated one-sided segment standing for the wire/plate pressed on its
// stop (10.9 profile): the only LineSeg collider owned by the gate
static LineSeg *FindBlockSeg(PhysicsTestHarness &harness, const Gate *gate)
{
   for (HitObject *const hobj : harness.GetEngine()->GetHitObjects())
      if (LineSeg *const seg = dynamic_cast<LineSeg *>(hobj); seg && seg->m_editable == gate)
         return seg;
   return nullptr;
}

// Counts the Hit events of the gate's collider (installed as its event sink in place of the gate)
class GateHitCounter final : public IFireEvents
{
public:
   void FireGroupEvent(const int dispid) override
   {
      if (dispid == DISPID_HitEvents_Hit)
         ++m_hits;
   }
   IDispatch *GetIDispatch() override { return nullptr; }
   const IDispatch *GetIDispatch() const override { return nullptr; }
   int m_hits = 0;
};

static void CountGateHits(const Gate *gate, GateHitCounter &counter)
{
   for (HitObject *const hobj : const_cast<Gate *>(gate)->GetHitObjects(false))
      if (HitGate *const hg = dynamic_cast<HitGate *>(hobj); hg)
         hg->m_obj = &counter;
}

static float MaxAngleDuring(PhysicsTestHarness &harness, const Gate *gate, const uint32_t ms)
{
   float peak = 0.f;
   for (uint32_t i = 0; i < ms; ++i)
   {
      harness.AdvanceMs(1);
      peak = max(peak, fabsf(GateAngleDeg(gate)));
   }
   return peak;
}

TEST_CASE("Gate: one-way gate (10.9)")
{
   SUBCASE("ball rolling through the open side passes and drags the wire")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f); // flat: isolate the gate interaction
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f); // one-way gates open toward -y
      harness.Start();

      const float peak = MaxAngleDuring(harness, gate, 160);
      CHECK(peak > 60.f); // the ball dragged the wire to follow its contact
      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y < 600.f; }, 300));
      CHECK(ball->m_hitBall.m_d.m_vel.y == doctest::Approx(-30.f).epsilon(0.01)); // the wire follows kinematically, ball unaffected
   }

   SUBCASE("an open one-way gate does not block: the segment follows the wire position")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -60.f, 0.f);
      harness.Start();

      CHECK(harness.AdvanceUntil([&] { return fabsf(GateAngleDeg(gate)) > 40.f; }, 300));
      ball->m_hitBall.m_d.m_vel = Vertex3Ds(0.f, 60.f, 0.f); // sent back down-table while the wire is still up
      // While the wire is off its stop, the blocking segment must not stand,
      // even when no ball is being followed
      LineSeg *const blockseg = FindBlockSeg(harness, gate);
      REQUIRE(blockseg != nullptr);
      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y > 1150.f && fabsf(GateAngleDeg(gate)) > 5.f && !blockseg->m_enabled; }, 300));
      ball->m_hitBall.m_d.m_vel = Vertex3Ds(0.f, -60.f, 0.f); // and straight back through the still-raised wire
      bool passed = harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y < 950.f; }, 500);
      INFO("wire angle when stopped: ", GateAngleDeg(gate), " ball y: ", ball->m_hitBall.m_d.m_pos.y);
      CHECK(passed);
   }

   SUBCASE("ball rolling toward the closed side bounces on the wire")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 700.f, 0.f, 0.f, 30.f, 0.f);
      harness.Start();

      harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_vel.y < 0.f; }, 500);
      CHECK(ball->m_hitBall.m_d.m_vel.y < 0.f);
      harness.AdvanceMs(100);
      CHECK(ball->m_hitBall.m_d.m_pos.y < 1000.f); // never crossed the gate axis
   }

   SUBCASE("fast ball rolling toward the closed side does not tunnel through the wire")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 700.f, 0.f, 0.f, 600.f, 0.f); // 60 VPU per substep: jumps over the wire's contact disc
      harness.Start();

      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_vel.y < 0.f; }, 500)); // bounced
      bool crossed = false;
      harness.AdvanceUntil(
         [&]
         {
            crossed = crossed || ball->m_hitBall.m_d.m_pos.y > 1000.f;
            return false;
         },
         400);
      CHECK(!crossed);
   }

   SUBCASE("ball dropped on the wire on the blocked side does not cross")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 1.f); // straight down
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 985.f, 60.f, 0.f, 0.f, 0.f); // dropped on the wire, blocked side
      harness.Start();

      float peakAngle = 0.f;
      bool crossed = false;
      harness.AdvanceUntil(
         [&]
         {
            peakAngle = max(peakAngle, fabsf(GateAngleDeg(gate)));
            crossed = crossed || ball->m_hitBall.m_d.m_pos.y > 1000.f;
            return false;
         },
         1500);
      CHECK(peakAngle < 10.f); // pressing the wire/plate through must not swing it open
      CHECK(!crossed);
   }

   SUBCASE("ball resting against the closed side never creeps through")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(8.f, 4.f); // tilted table: sustained pressure into the gate
      AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 960.f, 0.f, 0.f, 0.f, 0.f); // just short of the wire
      harness.Start();

      int phase = 0;
      bool crossed = false;
      harness.AdvanceUntil(
         [&]
         {
            ++phase;
            ball->m_hitBall.m_d.m_vel.x = (phase % 60 < 30) ? 8.f : -8.f; // table shaken side to side
            crossed = crossed || ball->m_hitBall.m_d.m_pos.y > 1000.f;
            return false;
         },
         2000);
      CHECK(!crossed);
   }

   SUBCASE("plate gate blocks the closed side on its bottom rim")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false, 0.f, 90.f, GatePlate);
      Ball *const ball = harness.AddBall(500.f, 700.f, 0.f, 0.f, 30.f, 0.f);
      harness.Start();

      harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_vel.y < 0.f; }, 500);
      CHECK(ball->m_hitBall.m_d.m_vel.y < 0.f);
      harness.AdvanceMs(100);
      CHECK(ball->m_hitBall.m_d.m_pos.y < 1000.f);
   }

   SUBCASE("plate gate lets the ball through the open side")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false, 0.f, 90.f, GatePlate);
      Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
      harness.Start();

      const float peak = MaxAngleDuring(harness, gate, 160);
      CHECK(peak > 45.f);
      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y < 600.f; }, 300));
   }

   SUBCASE("wire returns to its rest position once the ball leaves")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
      harness.Start();

      harness.AdvanceMs(500); // pass + settle
      CHECK(harness.AdvanceUntil([&] { return fabsf(GateAngleDeg(gate) - 0.f) < 2.f; }, 3000));
   }

   SUBCASE("wire lifted by a ball that falls back returns to its rest position")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 1080.f, 0.f, 0.f, -60.f, 0.f); // pushes the wire up...
      harness.Start();

      CHECK(harness.AdvanceUntil([&] { return fabsf(GateAngleDeg(gate)) > 30.f; }, 300));
      ball->m_hitBall.m_d.m_vel = Vertex3Ds(0.f, 60.f, 0.f); // ...but rolls back before clearing the wire
      harness.AdvanceMs(300); // ball retreats out of the zone
      CHECK(harness.AdvanceUntil([&] { return fabsf(GateAngleDeg(gate) - 0.f) < 2.f; }, 3000)); // wire falls back to its stop
   }
}

TEST_CASE("Gate: one-way gate Hit events (10.9)")
{
   SUBCASE("a ball passing through fires one Hit")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
      harness.Start();
      GateHitCounter counter;
      CountGateHits(gate, counter);

      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y < 800.f; }, 500));
      CHECK(counter.m_hits == 1);
   }

   SUBCASE("a ball rolling back out from under the lifted wire does not fire a second Hit")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
      harness.Start();
      GateHitCounter counter;
      CountGateHits(gate, counter);

      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y < 990.f; }, 500)); // just past the axis, under the wire
      ball->m_hitBall.m_d.m_vel = Vertex3Ds(0.f, 30.f, 0.f); // rolls back out
      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y > 1100.f; }, 500));
      CHECK(counter.m_hits == 1); // the open-direction crossing only, like the legacy collider
   }
}

TEST_CASE("Gate: two-way gate (10.9)")
{
   SUBCASE("ball passes both ways and the wire swings in the travel direction")
   {
      for (const float dir : { -1.f, 1.f })
      {
         PhysicsTestHarness harness;
         harness.SetGravity(0.f, 0.f);
         Gate *const gate = AddTestGate(harness, true);
         Ball *const ball = harness.AddBall(500.f, 1000.f - dir * 300.f, 0.f, 0.f, dir * 30.f, 0.f);
         harness.Start();

         float peak = 0.f;
         for (uint32_t i = 0; i < 160; ++i)
         {
            harness.AdvanceMs(1);
            peak = max(peak, GateAngleDeg(gate) * dir);
         }
         CHECK(peak > 60.f); // wire dragged downstream
         CHECK(harness.AdvanceUntil([&] { return (ball->m_hitBall.m_d.m_pos.y - 1000.f) * dir > 250.f; }, 300));
         CHECK(ball->m_hitBall.m_d.m_vel.y == doctest::Approx(dir * 30.f).epsilon(0.01));
      }
   }

   SUBCASE("wire stays between its limits when pushed to the max angle")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, true, 0.f, 45.f);
      Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
      harness.Start();

      const float peak = MaxAngleDuring(harness, gate, 200);
      CHECK(peak == doctest::Approx(45.f).epsilon(0.1));
      CHECK(ball->m_hitBall.m_d.m_pos.y > 900.f); // a wire clamped at 45 deg does not clear a full size ball: it bounces
   }
}

TEST_CASE("Gate: limits and tracking (10.9)")
{
   SUBCASE("nonzero min angle shifts the rest position but keeps the gate functional")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false, 20.f, 90.f);
      Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
      harness.Start();

      CHECK(GateAngleDeg(gate) == doctest::Approx(20.f).epsilon(0.01)); // rests at min
      const float peak = MaxAngleDuring(harness, gate, 160);
      CHECK(peak > 60.f);
      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y < 600.f; }, 500));
   }

   SUBCASE("several balls in the zone are tracked independently")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, true);
      Ball *const b1 = harness.AddBall(490.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
      Ball *const b2 = harness.AddBall(510.f, 1400.f, 0.f, 0.f, -30.f, 0.f);
      harness.Start();

      CHECK(harness.AdvanceUntil([&] { return b1->m_hitBall.m_d.m_pos.y < 600.f; }, 800));
      CHECK(harness.AdvanceUntil([&] { return b2->m_hitBall.m_d.m_pos.y < 600.f; }, 800));
      CHECK(b1->m_hitBall.m_d.m_vel.y == doctest::Approx(-30.f).epsilon(0.01));
      CHECK(b2->m_hitBall.m_d.m_vel.y == doctest::Approx(-30.f).epsilon(0.01));
   }

   SUBCASE("non-collidable gate lets balls through untouched")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      gate->m_d.m_collidable = false;
      Ball *const ball = harness.AddBall(500.f, 700.f, 0.f, 0.f, 30.f, 0.f); // closed side for a one-way gate
      harness.Start();

      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y > 1400.f; }, 800));
      CHECK(GateAngleDeg(gate) == doctest::Approx(0.f).epsilon(0.01));
   }
}

TEST_CASE("Gate: script control (10.9)")
{
   SUBCASE("a one-way gate made non-collidable at runtime lets balls through its closed side")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 700.f, 0.f, 0.f, 30.f, 0.f); // closed side
      harness.Start();
      gate->put_Collidable(VARIANT_FALSE);

      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y > 1400.f; }, 800));
   }

   SUBCASE("a one-way gate closed by Move does not block (Move turns collision off)")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 400.f, 0.f, 0.f, 30.f, 0.f); // closed side, arrives after the move ended
      harness.Start();
      gate->Move(-1, 0.f, 0.f);

      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y > 1400.f; }, 1000));
   }

   SUBCASE("the bounding box of a one-way gate covers both sides of the axle")
   {
      // Gates are static colliders: the box is not updated when the script makes the gate two-way, so it must already cover
      // the wire swung to the closed side (ball boxes usually overlap it anyway, except for slow balls pushing a long wire there)
      PhysicsTestHarness harness;
      Gate *const gate = AddTestGate(harness, false, 0.f, 60.f);
      harness.Start();
      HitGate *hg = nullptr;
      for (HitObject *const hobj : gate->GetHitObjects(false))
         if (HitGate *const h = dynamic_cast<HitGate *>(hobj); h)
            hg = h;
      REQUIRE(hg != nullptr);
      const float reach = 90.f * Gate::GetReferenceHeight(GateWireW) * sinf(ANGTORAD(60.f)); // wire tip offset at the 60 degree limit, either side of the axle (y = 1000)
      CHECK(hg->m_hitBBox.top < 1000.f - reach);
      CHECK(hg->m_hitBBox.bottom > 1000.f + reach);
   }

   SUBCASE("a one-way gate switched to two-way at runtime lets balls through its former closed side")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      Ball *const ball = harness.AddBall(500.f, 700.f, 0.f, 0.f, 30.f, 0.f); // closed side
      harness.Start();
      gate->put_TwoWay(VARIANT_TRUE);

      const float peak = MaxAngleDuring(harness, gate, 160);
      CHECK(peak > 60.f); // the wire swings with the ball
      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y > 1400.f; }, 800));
   }
}

TEST_CASE("Gate: wire/plate at its limit (10.9)")
{
   SUBCASE("a two-way gate at its limit bounces the ball once, and does not keep it inside the wire")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, true, 0.f, 45.f);
      Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
      harness.Start();
      GateHitCounter counter;
      CountGateHits(gate, counter);

      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_vel.y > 0.f; }, 500)); // bounced
      const float rebound = ball->m_hitBall.m_d.m_vel.y;
      harness.AdvanceMs(50);
      CHECK(ball->m_hitBall.m_d.m_vel.y == doctest::Approx(rebound)); // a single bounce, nothing pushing it again
      CHECK(counter.m_hits <= 2); // axis crossings only, no Hit for the bounce
   }

   SUBCASE("a one-way gate at its open limit bounces the ball")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false, 0.f, 45.f);
      Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f); // open side
      harness.Start();

      const float peak = MaxAngleDuring(harness, gate, 200);
      CHECK(peak == doctest::Approx(45.f).epsilon(0.1));
      CHECK(ball->m_hitBall.m_d.m_vel.y > 0.f);
      CHECK(ball->m_hitBall.m_d.m_pos.y > 900.f); // a wire clamped at 45 deg does not clear a full size ball
   }

   SUBCASE("the bounce uses the gate's elasticity")
   {
      float rebound[2];
      for (int i = 0; i < 2; ++i)
      {
         PhysicsTestHarness harness;
         harness.SetGravity(0.f, 0.f);
         Gate *const gate = AddTestGate(harness, true, 0.f, 45.f);
         gate->m_d.m_elasticity = i == 0 ? 0.2f : 0.8f;
         gate->m_d.m_friction = 0.f;
         Ball *const ball = harness.AddBall(500.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
         harness.Start();
         harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_vel.y > 0.f; }, 500);
         rebound[i] = ball->m_hitBall.m_d.m_vel.Length();
      }
      INFO("rebound speeds ", rebound[0], ' ', rebound[1]);
      CHECK(rebound[1] > 2.f * rebound[0]);
   }
}

TEST_CASE("Gate: geometry (10.9)")
{
   SUBCASE("the hanging depth is the real height independently of the length and gate type")
   {
      for (const GateType type : { GateWireW, GateWireRectangle, GateLongPlate, GatePlate })
      {
         CAPTURE(type);
         PhysicsTestHarness harness;
         harness.SetGravity(0.f, 0.f);
         Gate *const gate = AddTestGate(harness, true, 0.f, 90.f, type);
         gate->m_d.m_heightScale = 45.f;
         harness.Start();

         HitGate *hitGate = nullptr;
         for (HitObject *const hobj : gate->GetHitObjects(false))
            if (HitGate *const candidate = dynamic_cast<HitGate *>(hobj); candidate)
               hitGate = candidate;
         REQUIRE(hitGate != nullptr);
         CHECK(hitGate->m_gateMover.m_lamina.m_alongMax == doctest::Approx(45.f));
      }
   }

   SUBCASE("a one-way gate mounted high lets a playfield ball pass below its closed side")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Gate *const gate = AddTestGate(harness, false);
      gate->m_d.m_zOffset = 120.f; // wire tip at 120 - 0.352 * 90 = 88.32, above the ball top (50)
      Ball *const ball = harness.AddBall(500.f, 700.f, 0.f, 0.f, 30.f, 0.f); // closed side
      harness.Start();
      GateHitCounter counter;
      CountGateHits(gate, counter);

      CHECK(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_pos.y > 1400.f; }, 800));
      CHECK(ball->m_hitBall.m_d.m_vel.y == doctest::Approx(30.f));
      CHECK(counter.m_hits == 0);
   }

   SUBCASE("a ball passing beside the wire hits a bracket side plate")
   {
      // Axle at 40: the side plates (30.2 to 31.4 along the axis: 0.335 / 0.349 * 90) reach down to 40 - 0.05 * 90 = 35.5. A ball
      // 50 along the axis clears the wire (half span 0.24 * 90 = 21.6), but its upper part hits the plate's lower outer edge and
      // is deflected outward (+x). An invisible gate has no bracket collider
      for (const int bracket : { 0, 1, 2 }) // none, shown, shown on an invisible gate
      {
         CAPTURE(bracket);
         PhysicsTestHarness harness;
         harness.SetGravity(0.f, 0.f);
         Gate *const gate = AddTestGate(harness, true);
         gate->m_d.m_zOffset = 40.f;
         gate->m_d.m_showBracket = bracket != 0;
         gate->m_d.m_visible = bracket != 2;
         Ball *const ball = harness.AddBall(550.f, 1300.f, 0.f, 0.f, -30.f, 0.f);
         harness.Start();

         harness.AdvanceMs(300);
         if (bracket == 1)
            CHECK(ball->m_hitBall.m_d.m_vel.x > 1.f); // deflected away from the plate
         else
            CHECK(ball->m_hitBall.m_d.m_vel.y == doctest::Approx(-30.f)); // untouched
      }
   }
}

TEST_CASE("Gate: legacy rigid segments (10.8)")
{
   SUBCASE("one-way gate blocks the closed side and lets the open side through")
   {
      for (const float dir : { -1.f, 1.f })
      {
         PhysicsTestHarness harness;
         harness.SetGravity(0.f, 0.f);
         harness.GetTable()->m_physicProfile = PhysicProfile::V10_8;
         Gate *const gate = AddTestGate(harness, false);
         Ball *const ball = harness.AddBall(500.f, 1000.f - dir * 300.f, 0.f, 0.f, dir * 30.f, 0.f);
         harness.Start();

         harness.AdvanceMs(500);
         if (dir < 0.f) // open side: passes
            CHECK(ball->m_hitBall.m_d.m_pos.y < 800.f);
         else // closed side: bounced back
            CHECK(ball->m_hitBall.m_d.m_pos.y < 1000.f);
      }
   }

   SUBCASE("two-way gate lets the ball through both ways")
   {
      for (const float dir : { -1.f, 1.f })
      {
         PhysicsTestHarness harness;
         harness.SetGravity(0.f, 0.f);
         harness.GetTable()->m_physicProfile = PhysicProfile::V10_8;
         Gate *const gate = AddTestGate(harness, true);
         Ball *const ball = harness.AddBall(500.f, 1000.f - dir * 300.f, 0.f, 0.f, dir * 30.f, 0.f);
         harness.Start();

         harness.AdvanceMs(500);
         CHECK((ball->m_hitBall.m_d.m_pos.y - 1000.f) * dir > 200.f);
      }
   }
}

// Under 10.8 the ball pushes the wire/plate (no more clipping through the ball) while its swing, hence its limit events,
// stays close to the legacy one. Legacy reference (push disabled): a slow ball lifts a one-way wire to 59 deg (now 74,
// as far as the ball needs to pass under it), a ball at 15 VPU/10ms swings a two-way wire to its max angle 9 times in
// 1.2 s (now 9 as well)
TEST_CASE("Gate: the ball push keeps the legacy swing (10.8)")
{
   SUBCASE("a slow ball does not swing a one-way wire open")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      harness.GetTable()->m_physicProfile = PhysicProfile::V10_8;
      Gate *const gate = AddTestGate(harness, false);
      harness.AddBall(500.f, 1150.f, 0.f, 0.f, -3.f, 0.f);
      harness.Start();

      const float peak = MaxAngleDuring(harness, gate, 1500);
      CHECK(peak > 60.f); // lifted as needed for the ball to pass under the wire
      CHECK(peak < 80.f); // but not swung open to its 90 deg limit
   }

   SUBCASE("a two-way wire keeps swinging freely to its limits")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      harness.GetTable()->m_physicProfile = PhysicProfile::V10_8;
      Gate *const gate = AddTestGate(harness, true);
      harness.AddBall(500.f, 1150.f, 0.f, 0.f, -15.f, 0.f);
      harness.Start();

      int atMax = 0;
      bool wasAtMax = false;
      for (uint32_t i = 0; i < 1200; ++i)
      {
         harness.AdvanceMs(1);
         const bool isAtMax = fabsf(GateAngleDeg(gate)) > 89.9f;
         if (isAtMax && !wasAtMax)
            ++atMax;
         wasAtMax = isAtMax;
      }
      CHECK(atMax >= 7);
   }

   SUBCASE("a ball resting against the closed side holds the wire on its stop")
   {
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      harness.GetTable()->m_physicProfile = PhysicProfile::V10_8;
      Gate *const gate = AddTestGate(harness, false);
      harness.AddBall(500.f, 974.f, 0.f, 0.f, 0.f, 0.f); // against the legacy blocking segment, inside the hanging wire
      harness.Start();

      CHECK(MaxAngleDuring(harness, gate, 500) < 5.f);
   }
}

TEST_CASE("Gate: editor picking")
{
   const Vertex3Ds rectRaySource(500.f, 945.f, 100.f);
   const Vertex3Ds rectRayTarget(500.f, 995.f, 60.f); // Inside the fallback rectangle, but away from the wire and bracket meshes

   SUBCASE("a visible gate is picked on its mesh only")
   {
      PhysicsTestHarness harness;
      Gate *const gate = AddTestGate(harness, true);
      harness.Start();

      vector<HitTestResult> hits;
      harness.GetEngine()->RayCast(Vertex3Ds(500.f, 1000.f, 100.f), Vertex3Ds(500.f, 1000.f, 0.f), true, hits); // vertical ray through the axle
      REQUIRE(!hits.empty());
      CHECK(hits[0].m_obj->m_editable == gate);

      hits.clear();
      harness.GetEngine()->RayCast(rectRaySource, rectRayTarget, true, hits);
      CHECK(hits.empty());

      gate->m_d.m_visible = false; // Visibility is live data (also mirrored by the editor): the picker falls back without a rebuild
      harness.GetEngine()->RayCast(rectRaySource, rectRayTarget, true, hits);
      REQUIRE(!hits.empty());
      CHECK(hits[0].m_obj->m_editable == gate);
   }

   SUBCASE("an invisible gate falls back to rectangle picking")
   {
      PhysicsTestHarness harness;
      Gate *const gate = AddTestGate(harness, true);
      gate->m_d.m_visible = false;
      harness.Start();

      vector<HitTestResult> hits;
      harness.GetEngine()->RayCast(rectRaySource, rectRayTarget, true, hits);
      REQUIRE(!hits.empty());
      CHECK(hits[0].m_obj->m_editable == gate);
   }
}
