// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"
#include "physics-harness.h"

#include "parts/ball.h"
#include "parts/pintable.h"
#include "parts/plunger.h"
#include "parts/spinner.h"
#include "parts/trigger.h"
#include "physics/PhysicsEngine.h"
#include "physics/collide.h"
#include "physics/hitball.h"
#include "physics/physconst.h"

#include "doctest.h"

TEST_CASE("PhysicsEngine: engine setup and stepping")
{
   PhysicsTestHarness harness;
   harness.Start();

   PhysicsEngine *const physics = harness.GetEngine();

   SUBCASE("an empty table has the cabinet bounding hit shapes")
   {
      // 4 side walls (the playfield and top glass planes are not in the quadtree)
      CHECK(physics->GetHitObjects().size() == 4);
      CHECK(physics->GetBalls().empty());
   }

   SUBCASE("AdvanceMs steps the simulated clock")
   {
      CHECK(physics->GetTimeMsec() == 0);
      harness.AdvanceMs(250);
      CHECK(physics->GetTimeSec() == doctest::Approx(0.25).epsilon(1e-3));
      harness.Step();
      CHECK(physics->GetTimeSec() == doctest::Approx(0.251).epsilon(1e-3));
   }
}

TEST_CASE("PhysicsEngine: gravity")
{
   PhysicsTestHarness harness;
   harness.SetGravity(0.f, GRAVITYCONST); // straight down, no slope

   SUBCASE("ball free fall")
   {
      harness.SetPlayfieldFloorEnabled(false); // no ground: pure free fall
      Ball *const ball = harness.AddBall(500.f, 1000.f, 800.f);
      harness.Start();

      harness.AdvanceMs(200);

      const BallS &d = ball->m_hitBall.m_d;
      // After n steps: v = -g * (n * PHYS_FACTOR) and p = p0 - g * PHYS_FACTOR^2 * n * (n + 1) / 2
      CHECK(d.m_vel.z == doctest::Approx(-GRAVITYCONST * 200.f * PHYS_FACTOR).epsilon(0.02));
      CHECK(d.m_vel.x == doctest::Approx(0.f));
      CHECK(d.m_vel.y == doctest::Approx(0.f));
      CHECK(d.m_pos.z == doctest::Approx(825.f - GRAVITYCONST * PHYS_FACTOR * PHYS_FACTOR * 200.f * 201.f * 0.5f).epsilon(0.02));
   }

   SUBCASE("ball falls, bounces and comes to rest on the playfield")
   {
      Ball *const ball = harness.AddBall(500.f, 1000.f, 100.f); // center starts at z = 100 + radius
      harness.Start();

      // Let the ball bounce (playfield elasticity is 0.25) until it rests in the contact layer
      harness.AdvanceMs(4000);

      const BallS &d = ball->m_hitBall.m_d;
      CHECK(d.m_pos.z == doctest::Approx(DEFAULT_BALL_SIZE).epsilon(0.1));
      CHECK(d.m_vel.Length() < 1.f);
   }

   SUBCASE("ball rolls down the slope")
   {
      harness.SetGravity(6.5f, GRAVITYCONST); // slope toward the bottom of the table (+y)
      Ball *const ball = harness.AddBall(500.f, 500.f, 0.f);
      harness.Start();

      harness.AdvanceMs(2000);

      const BallS &d = ball->m_hitBall.m_d;
      CHECK(d.m_pos.y > 500.f); // moved down-table
      CHECK(d.m_vel.y > 0.f); // still rolling/sliding down-table
      CHECK(d.m_pos.z == doctest::Approx(DEFAULT_BALL_SIZE).epsilon(0.1)); // stays on the playfield
   }
}

// ---------------------------------------------------------------------------
// Cabinet nudge: the pseudo-force is injected as a per-step delta-v on every free ball
// (HitBall::UpdateVelocities), projected from the cabinet's horizontal acceleration into
// the playfield frame (PhysicsEngine::GetFrameAcceleration). Headless, the cabinet
// acceleration comes from SetCabinetAcceleration (with a player it is the nudge handler's).
// ---------------------------------------------------------------------------

TEST_CASE("PhysicsEngine: cabinet nudge pseudo-force")
{
   PhysicsTestHarness harness;

   SUBCASE("the frame acceleration is the slope-projected cabinet acceleration")
   {
      harness.Start();
      PhysicsEngine *const physics = harness.GetEngine();

      // Flat playfield: the front/back component stays in the playfield plane
      harness.GetTable()->m_angletiltMin = harness.GetTable()->m_angletiltMax = 0.f;
      physics->SetCabinetAcceleration(Vertex2D(2.f, -3.f));
      Vertex3Ds frame = physics->GetFrameAcceleration();
      CHECK(frame.x == doctest::Approx(-MS2TOVPUVPT2(2.f)));
      CHECK(frame.y == doctest::Approx(MS2TOVPUVPT2(3.f)));
      CHECK(fabsf(frame.z) < 1e-6f);

      // Tilted: the front/back component splits between the playfield and its normal
      harness.GetTable()->m_angletiltMin = harness.GetTable()->m_angletiltMax = 30.f;
      frame = physics->GetFrameAcceleration();
      CHECK(frame.y == doctest::Approx(MS2TOVPUVPT2(3.f) * cosf(ANGTORAD(30.f))));
      CHECK(frame.z == doctest::Approx(MS2TOVPUVPT2(3.f) * sinf(ANGTORAD(30.f))));

      physics->SetCabinetAcceleration(Vertex2D(0.f, 0.f));
      CHECK(physics->GetFrameAcceleration().LengthSquared() == doctest::Approx(0.f));
   }

   SUBCASE("a free ball gains the nudge as a per-step delta-v")
   {
      harness.SetPlayfieldFloorEnabled(false);
      harness.SetGravity(0.f, 0.f); // isolate the pseudo-force
      Ball *const ball = harness.AddBall(500.f, 1000.f, 800.f);
      harness.Start();
      harness.GetEngine()->SetCabinetAcceleration(Vertex2D(2.f, 0.f));

      harness.Step();
      CHECK(ball->m_hitBall.m_d.m_vel.x == doctest::Approx(-MS2TOVPUVPT2(2.f) * PHYS_FACTOR));
      CHECK(fabsf(ball->m_hitBall.m_d.m_vel.y) < 1e-6f);

      harness.AdvanceMs(4);
      CHECK(ball->m_hitBall.m_d.m_vel.x == doctest::Approx(-5.f * MS2TOVPUVPT2(2.f) * PHYS_FACTOR));
   }

   SUBCASE("a kicker-captured ball does not feel the nudge")
   {
      // Documented contract: a locked ball is frozen in the cabinet frame, no pseudo-force, no gravity
      Ball *const ball = harness.AddBall(500.f, 1000.f, 0.f);
      harness.Start();
      ball->m_hitBall.m_d.m_lockedInKicker = true;
      harness.GetEngine()->SetCabinetAcceleration(Vertex2D(5.f, 5.f));

      harness.AdvanceMs(200);
      CHECK(ball->m_hitBall.m_d.m_pos == Vertex3Ds(500.f, 1000.f, DEFAULT_BALL_SIZE));
      CHECK(ball->m_hitBall.m_d.m_vel == Vertex3Ds(0.f, 0.f, 0.f));
   }
}

TEST_CASE("PhysicsEngine: wall collisions")
{
   PhysicsTestHarness harness;
   harness.SetGravity(0.f, GRAVITYCONST); // flat playfield: gravity only holds the ball down

   SUBCASE("ball bounces back off a wall")
   {
      // Vertical wall across the whole table at x=800
      harness.AddWallSegment(800.f, 0.f, 800.f, 2000.f, 0.f, 100.f);
      Ball *const ball = harness.AddBall(300.f, 500.f, 0.f, 100.f, 0.f, 0.f); // +100 VPU/T toward the wall
      harness.Start();

      float maxX = 0.f;
      const bool bounced = harness.AdvanceUntil(
         [&]()
         {
            maxX = max(maxX, ball->m_hitBall.m_d.m_pos.x);
            return ball->m_hitBall.m_d.m_vel.x < 0.f;
         },
         2000);

      CHECK(bounced);
      CHECK(maxX < 800.f); // the ball never went through the wall (contact at ~775)
      CHECK(ball->m_hitBall.m_d.m_pos.x < 775.f);
   }

   SUBCASE("ball bounces off a wall with a reversed point order")
   {
      // Same wall outline wound the other way around, like when the drag points get
      // reversed in the editor: the colliders must still face outward
      harness.AddWall({ Vertex2D(700.f, 400.f), Vertex2D(900.f, 400.f), Vertex2D(900.f, 600.f), Vertex2D(700.f, 600.f) }, 0.f, 100.f);
      Ball *const ball = harness.AddBall(300.f, 500.f, 0.f, 100.f, 0.f, 0.f); // +100 VPU/T toward the wall
      harness.Start();

      float maxX = 0.f;
      const bool bounced = harness.AdvanceUntil(
         [&]()
         {
            maxX = max(maxX, ball->m_hitBall.m_d.m_pos.x);
            return ball->m_hitBall.m_d.m_vel.x < 0.f;
         },
         2000);

      CHECK(bounced);
      CHECK(maxX < 700.f); // the ball never entered the wall (contact at ~675)
   }

   SUBCASE("ball lands on a wall top with a reversed point order")
   {
      harness.AddWall({ Vertex2D(700.f, 400.f), Vertex2D(900.f, 400.f), Vertex2D(900.f, 600.f), Vertex2D(700.f, 600.f) }, 0.f, 100.f);
      Ball *const ball = harness.AddBall(800.f, 500.f, 400.f); // dropped above the wall top face
      harness.Start();

      harness.AdvanceMs(2000);

      const BallS &d = ball->m_hitBall.m_d;
      CHECK(d.m_pos.z == doctest::Approx(100.f + DEFAULT_BALL_SIZE).epsilon(0.1)); // rests on the wall top
      CHECK(d.m_vel.Length() < 1.f);
   }

   SUBCASE("ball stays inside a wall with a reversed point order")
   {
      // Backward compatibility for outlines authored clockwise (issue #4149): the
      // colliders are added in both directions, so a ball inside the outline does
      // not escape through the wall's inner face
      harness.AddWall({ Vertex2D(700.f, 400.f), Vertex2D(900.f, 400.f), Vertex2D(900.f, 600.f), Vertex2D(700.f, 600.f) }, 0.f, 100.f);
      Ball *const ball = harness.AddBall(800.f, 500.f, 0.f, 100.f, 0.f, 0.f); // +100 VPU/T toward the right edge
      harness.Start();

      float maxX = 0.f;
      const bool bounced = harness.AdvanceUntil(
         [&]()
         {
            maxX = max(maxX, ball->m_hitBall.m_d.m_pos.x);
            return ball->m_hitBall.m_d.m_vel.x < 0.f;
         },
         2000);

      CHECK(bounced);
      CHECK(maxX < 900.f); // the ball bounced off the inside of the wall (contact at ~875)
   }

   SUBCASE("raw hit object: ball bounces off a circle")
   {
      harness.AddHitObject(std::make_unique<HitCircle>(nullptr, Vertex2D(500.f, 800.f), 50.f, 0.f, 100.f));
      Ball *const ball = harness.AddBall(500.f, 300.f, 0.f, 0.f, 100.f, 0.f);
      harness.Start();

      const bool bounced = harness.AdvanceUntil([&]() { return ball->m_hitBall.m_d.m_vel.y < 0.f; }, 2000);

      CHECK(bounced);
      CHECK(ball->m_hitBall.m_d.m_pos.y < 725.f + 5.f); // contact distance is 50 + 25
   }

   SUBCASE("cabinet bounds keep the ball inside the table")
   {
      // No wall added: the engine adds the table's bounding walls by itself
      Ball *const ball = harness.AddBall(500.f, 1800.f, 0.f, 0.f, 100.f, 0.f); // toward the bottom edge y=2000
      harness.Start();

      float maxY = 0.f;
      const bool bounced = harness.AdvanceUntil(
         [&]()
         {
            maxY = max(maxY, ball->m_hitBall.m_d.m_pos.y);
            return ball->m_hitBall.m_d.m_vel.y < 0.f;
         },
         2000);

      CHECK(bounced);
      CHECK(maxY < 2000.f); // contact at ~1975
   }

   SUBCASE("sloped glass: the side walls seal up to the glass")
   {
      PinTable *const table = harness.GetTable();
      table->m_glassTopHeight = 210.f;
      table->m_glassBottomHeight = 100.f;
      // Flying ball above the low glass end but below the sloped glass plane: flat-topped side
      // walls left the sides open below the glass and the ball escaped from the table
      Ball *const ball = harness.AddBall(500.f, 200.f, 135.f, -400.f, 0.f, 0.f); // center at z=160, toward the left edge
      harness.Start();

      float minX = 500.f;
      const bool bounced = harness.AdvanceUntil(
         [&]()
         {
            minX = min(minX, ball->m_hitBall.m_d.m_pos.x);
            return ball->m_hitBall.m_d.m_vel.x > 0.f;
         },
         2000);

      CHECK(bounced);
      CHECK(minX > 0.f); // the ball never left the table (contact at ~25)
   }
}

TEST_CASE("PhysicsEngine: trigger volume")
{
   PhysicsTestHarness harness;
   harness.SetGravity(0.f, GRAVITYCONST); // flat playfield: gravity only holds the ball down

   const auto checkTriggerCrossing = [&](const vector<Vertex2D> &outline)
   {
      Trigger *const trigger = Trigger::COMCreate();
      trigger->Init(0.f, 0.f, false);
      trigger->SetName("Trigger");
      trigger->m_d.m_shape = TriggerNone; // use the custom outline, not a predefined shape
      trigger->m_curve.ClearPoints();
      for (const Vertex2D &v : outline)
         trigger->m_curve.PushPoint(std::make_unique<DragPoint>(&trigger->m_curve, v.x, v.y, 0.f, false));
      harness.GetTable()->AddPart(trigger);
      trigger->Release(); // owned by the table

      Ball *const ball = harness.AddBall(400.f, 500.f, 0.f, 100.f, 0.f, 0.f); // +x through the [700,900]x[400,600] footprint
      harness.Start();

      // The ball must be registered as inside the trigger volume
      REQUIRE(harness.AdvanceUntil([&]() { return ball->m_hitBall.m_d.m_pos.x > 750.f; }, 2000));
      CHECK(!ball->m_hitBall.m_d.m_vpVolObjs->empty());

      // and unregistered after leaving it
      REQUIRE(harness.AdvanceUntil([&]() { return ball->m_hitBall.m_d.m_pos.x > 925.f; }, 2000));
      CHECK(ball->m_hitBall.m_d.m_vpVolObjs->empty());
   };

   SUBCASE("canonical point order") { checkTriggerCrossing({ Vertex2D(700.f, 400.f), Vertex2D(700.f, 600.f), Vertex2D(900.f, 600.f), Vertex2D(900.f, 400.f) }); }

   SUBCASE("reversed point order")
   {
      // Outline wound the other way around: Hit and UnHit must not be swapped
      checkTriggerCrossing({ Vertex2D(700.f, 400.f), Vertex2D(900.f, 400.f), Vertex2D(900.f, 600.f), Vertex2D(700.f, 600.f) });
   }
}

TEST_CASE("PhysicsEngine: ball to ball collision")
{
   PhysicsTestHarness harness;
   harness.SetGravity(0.f, GRAVITYCONST);

   Ball *const moving = harness.AddBall(300.f, 500.f, 0.f, 100.f, 0.f, 0.f);
   Ball *const still = harness.AddBall(600.f, 500.f, 0.f);
   harness.Start();

   // Contact happens ~25ms in (250 VPU gap at 10 VPU/ms); check shortly after,
   // before the still ball reaches the right cabinet bound.
   harness.AdvanceMs(50);

   const BallS &dMoving = moving->m_hitBall.m_d;
   const BallS &dStill = still->m_hitBall.m_d;
   // Momentum transfer with restitution 0.8 on equal masses: the hit ball takes ~90% of the speed
   CHECK(dStill.m_vel.x == doctest::Approx(90.f).epsilon(0.3));
   CHECK(dMoving.m_vel.x < dStill.m_vel.x);
   CHECK(dMoving.m_vel.x + dStill.m_vel.x == doctest::Approx(100.f).epsilon(0.2)); // momentum conservation
   CHECK((dMoving.m_pos - dStill.m_pos).Length() >= doctest::Approx(50.f).epsilon(0.1)); // balls do not overlap
}

TEST_CASE("PhysicsEngine: stacked balls come to rest")
{
   PhysicsTestHarness harness;
   harness.SetGravity(6.5f, GRAVITYCONST); // slope toward the bottom of the table (+y)

   // A single U-shaped wall (concave outline): a pocket opened up-table, 104 wide
   // inside so two balls fit side by side on the playfield.
   harness.AddWall({ Vertex2D(448.f, 1500.f), Vertex2D(448.f, 1898.f), Vertex2D(552.f, 1898.f), Vertex2D(552.f, 1500.f), Vertex2D(560.f, 1500.f), Vertex2D(560.f, 1910.f),
                      Vertex2D(440.f, 1910.f), Vertex2D(440.f, 1500.f) },
      0.f, 100.f);
   // A front bar closes the pocket, making the box only 55 deep: the third ball
   // can neither pass between the two others nor rest on the playfield in front of
   // them, so it must stack on top of them, wedged by the slope.
   harness.AddWallSegment(444.f, 1837.f, 556.f, 1837.f, 0.f, 100.f, 6.f);

   // Two balls at the bottom of the pocket, the third one dropped on top of them, all spinning
   Ball *const bottomLeft = harness.AddBall(475.f, 1870.f, 0.f);
   Ball *const bottomRight = harness.AddBall(525.f, 1870.f, 0.f);
   Ball *const top = harness.AddBall(500.f, 1870.f, 55.f);
   bottomLeft->m_hitBall.m_angularmomentum = Vertex3Ds(400.f, -500.f, 300.f);
   bottomRight->m_hitBall.m_angularmomentum = Vertex3Ds(-350.f, 600.f, -250.f);
   top->m_hitBall.m_angularmomentum = Vertex3Ds(500.f, -300.f, 450.f);
   harness.Start();

   // Let the pile settle
   harness.AdvanceMs(12000);

   const HitBall *const balls[3] = { &bottomLeft->m_hitBall, &bottomRight->m_hitBall, &top->m_hitBall };
   for (const HitBall *const ball : balls)
   {
      INFO("ball pos ", ball->m_d.m_pos.x, ' ', ball->m_d.m_pos.y, ' ', ball->m_d.m_pos.z, " vel ", ball->m_d.m_vel.x, ' ', ball->m_d.m_vel.y, ' ', ball->m_d.m_vel.z, " angvel ",
         (ball->m_angularmomentum / ball->Inertia()).x, ' ', (ball->m_angularmomentum / ball->Inertia()).y, ' ', (ball->m_angularmomentum / ball->Inertia()).z);

      // the mutual contacts led to a stable situation: the ball lost its speed and its spin
      CHECK(ball->m_d.m_vel.Length() < 0.5f);
      CHECK((ball->m_angularmomentum / ball->Inertia()).Length() < 0.1f);

      // and stayed inside the pocket
      CHECK(ball->m_d.m_pos.x > 460.f);
      CHECK(ball->m_d.m_pos.x < 540.f);
      CHECK(ball->m_d.m_pos.y > 1840.f);
      CHECK(ball->m_d.m_pos.y < 1880.f);
   }

   const BallS &dLeft = bottomLeft->m_hitBall.m_d;
   const BallS &dRight = bottomRight->m_hitBall.m_d;
   const BallS &dTop = top->m_hitBall.m_d;

   // The stack held: two balls rest on the playfield, the third on top of them
   CHECK(dLeft.m_pos.z == doctest::Approx(DEFAULT_BALL_SIZE).epsilon(0.05));
   CHECK(dRight.m_pos.z == doctest::Approx(DEFAULT_BALL_SIZE).epsilon(0.05));
   CHECK(dTop.m_pos.z > DEFAULT_BALL_SIZE + 25.f);

   // Mutual contacts are maintained without interpenetration
   CHECK((dTop.m_pos - dLeft.m_pos).Length() == doctest::Approx(2.f * DEFAULT_BALL_SIZE).epsilon(0.1));
   CHECK((dTop.m_pos - dRight.m_pos).Length() == doctest::Approx(2.f * DEFAULT_BALL_SIZE).epsilon(0.1));
   CHECK((dLeft.m_pos - dRight.m_pos).Length() > 2.f * DEFAULT_BALL_SIZE - 1.f);

   // The pile is stable: positions do not change over time
   const Vertex3Ds posLeft = dLeft.m_pos, posRight = dRight.m_pos, posTop = dTop.m_pos;
   harness.AdvanceMs(1000);
   CHECK((dLeft.m_pos - posLeft).Length() < 0.5f);
   CHECK((dRight.m_pos - posRight).Length() < 0.5f);
   CHECK((dTop.m_pos - posTop).Length() < 0.5f);
}

TEST_CASE("PhysicsEngine: column of 4 stacked balls comes to rest")
{
   // Ghostbusters-like situation: balls resting on the playfield one above the
   // other. A shaft exactly one ball wide keeps the column vertical, so the
   // only thing holding each ball is the ball-ball contact with the one below.
   // Also at 2x gravity: stacked balls get about one step of gravity (|g| dt) as impact every step, above the fixed
   // resting-scale impact speed (0.25) from 1.4x on, and the stack bounced (V10_9 scales the threshold with the gravity)
   for (const float strength : { (float)GRAVITYCONST, 2.f * (float)GRAVITYCONST })
   {
   CAPTURE(strength);
   PhysicsTestHarness harness;
   harness.SetGravity(0.f, strength); // straight down: pure vertical stack

   harness.AddWallSegment(474.f, 450.f, 474.f, 550.f, 0.f, 200.f);
   harness.AddWallSegment(526.f, 450.f, 526.f, 550.f, 0.f, 200.f);
   harness.AddWallSegment(474.f, 474.f, 526.f, 474.f, 0.f, 200.f);
   harness.AddWallSegment(474.f, 526.f, 526.f, 526.f, 0.f, 200.f);

   Ball *const b1 = harness.AddBall(500.f, 500.f, 0.f);
   Ball *const b2 = harness.AddBall(500.f, 500.f, 50.f);
   Ball *const b3 = harness.AddBall(500.f, 500.f, 100.f);
   Ball *const b4 = harness.AddBall(500.f, 500.f, 150.f);
   harness.Start();

   harness.AdvanceMs(4000); // let the column settle

   const HitBall *const balls[4] = { &b1->m_hitBall, &b2->m_hitBall, &b3->m_hitBall, &b4->m_hitBall };
   for (const HitBall *const ball : balls)
   {
      INFO("ball pos ", ball->m_d.m_pos.x, ' ', ball->m_d.m_pos.y, ' ', ball->m_d.m_pos.z, " vel ", ball->m_d.m_vel.x, ' ', ball->m_d.m_vel.y, ' ', ball->m_d.m_vel.z);
      CHECK(ball->m_d.m_vel.Length() < 0.5f);
   }

   // The column held: centers ~50 apart, no interpenetration
   for (int i = 0; i < 3; ++i)
      CHECK((balls[i + 1]->m_d.m_pos - balls[i]->m_d.m_pos).Length() > 2.f * DEFAULT_BALL_SIZE - 1.f);

   // The pile is stable: positions and velocities do not jitter over time.
   // The upper balls, held only by their ball-ball contacts, must be dead
   // quiet; the bottom ball keeps the ~0.18/step z noise every ball resting
   // on the playfield has (the floor is always a micro-collision).
   const Vertex3Ds pos[4] = { balls[0]->m_d.m_pos, balls[1]->m_d.m_pos, balls[2]->m_d.m_pos, balls[3]->m_d.m_pos };
   float maxPerBall[4] = { 0.f, 0.f, 0.f, 0.f };
   for (int i = 0; i < 200; ++i)
   {
      harness.Step();
      for (int b = 0; b < 4; ++b)
         maxPerBall[b] = std::max(maxPerBall[b], balls[b]->m_d.m_vel.Length());
   }
   for (int b = 0; b < 4; ++b)
   {
      INFO("ball ", b, " z=", balls[b]->m_d.m_pos.z, " vz=", balls[b]->m_d.m_vel.z, " maxSpeed=", maxPerBall[b]);
      CHECK(maxPerBall[b] < (b == 0 ? 0.25f * strength / (float)GRAVITYCONST : 0.05f));
   }
   for (int i = 0; i < 4; ++i)
      CHECK((balls[i]->m_d.m_pos - pos[i]).Length() < 0.5f);
   }
}

TEST_CASE("PhysicsEngine: a ball hitting a resting pair passes the impulse on" * doctest::should_fail(!kFixPhysics))
{
   // Newton's cradle: ball C rolls into ball A, which rests against ball B. The
   // C/A collision and the A/B contact (recorded while both were still at rest)
   // are resolved in the same cycle: the contact must not swallow the impact A
   // just received, which then has to reach B through the A/B collision.
   PhysicsTestHarness harness;
   harness.SetGravity(0.f, GRAVITYCONST); // flat: nothing presses the pair together

   Ball *const b = harness.AddBall(500.f, 600.f, 0.f);
   Ball *const a = harness.AddBall(500.f, 550.f, 0.f);           // touching b
   Ball *const c = harness.AddBall(500.f, 480.f, 0.f, 0.f, 5.f); // 20 VPU before a, rolling at 5 VPU/T
   harness.Start();

   harness.AdvanceMs(100);

   const BallS &da = a->m_hitBall.m_d;
   const BallS &db = b->m_hitBall.m_d;
   const BallS &dc = c->m_hitBall.m_d;
   INFO("vel c ", dc.m_vel.y, " a ", da.m_vel.y, " b ", db.m_vel.y);
   // With restitution 0.8 most of the impact ends up in B, A and C nearly stop
   CHECK(db.m_vel.y > 2.f);
   CHECK(db.m_vel.y > da.m_vel.y);
   CHECK(db.m_vel.y > dc.m_vel.y);
}

TEST_CASE("PhysicsEngine: two balls in contact roll down the slope")
{
   // Two touching balls on a slope: the contact must not act as glue — gravity
   // still pulls both balls down-table and the pair rolls away. The inline
   // arrangement puts the contact normal along the travel direction, while the
   // side-by-side one puts it across (friction and spin coupling only).
   PhysicsTestHarness harness;
   harness.SetGravity(6.5f, GRAVITYCONST); // slope toward the bottom of the table (+y)

   Ball *a;
   Ball *b;
   SUBCASE("one ball uphill of the other")
   {
      a = harness.AddBall(500.f, 500.f, 0.f);
      b = harness.AddBall(500.f, 550.f, 0.f); // touching, downhill of rear
   }
   SUBCASE("balls side by side")
   {
      a = harness.AddBall(475.f, 500.f, 0.f);
      b = harness.AddBall(525.f, 500.f, 0.f); // touching, same height
   }
   harness.Start();

   harness.AdvanceMs(600);

   const BallS &da = a->m_hitBall.m_d;
   const BallS &db = b->m_hitBall.m_d;
   INFO("a pos ", da.m_pos.x, ' ', da.m_pos.y, ' ', da.m_pos.z, " vel ", da.m_vel.x, ' ', da.m_vel.y, ' ', da.m_vel.z);
   INFO("b pos ", db.m_pos.x, ' ', db.m_pos.y, ' ', db.m_pos.z, " vel ", db.m_vel.x, ' ', db.m_vel.y, ' ', db.m_vel.z);

   // Both balls are rolling down-table, with a downhill speed far above the
   // per-step gravity increment (0.18): the ball-ball contact did not hold them.
   CHECK(da.m_pos.y > 550.f);
   CHECK(db.m_pos.y > 550.f);
   CHECK(da.m_vel.y > 0.5f);
   CHECK(db.m_vel.y > 0.5f);
   // and they stayed together (no wild separation)
   CHECK((da.m_pos - db.m_pos).Length() < 100.f);
}

TEST_CASE("PhysicsEngine: a row of balls resting against a downhill wall stays put")
{
   // Ghostbusters-like: four balls queued one behind the other on the slope,
   // the lowest leaning on a wall. The ball-ball contacts must hold the row
   // quietly: no slow sink-into-the-neighbor then pop-back cycle.
   PhysicsTestHarness harness;
   harness.SetGravity(6.5f, GRAVITYCONST); // slope toward the bottom of the table (+y)

   // A channel ending in a wall at y=700: the slope presses the row against it
   harness.AddWallSegment(473.f, 400.f, 473.f, 700.f, 0.f, 100.f);
   harness.AddWallSegment(527.f, 400.f, 527.f, 700.f, 0.f, 100.f);
   harness.AddWallSegment(473.f, 700.f, 527.f, 700.f, 0.f, 100.f);

   Ball *const row[4] = { harness.AddBall(500.f, 675.f, 0.f), harness.AddBall(500.f, 625.f, 0.f), harness.AddBall(500.f, 575.f, 0.f), harness.AddBall(500.f, 525.f, 0.f) };
   harness.Start();

   harness.AdvanceMs(3000); // let the row settle

   // Quiet row: no ball makes a visible move in a single step (a displacement-
   // correction pop after slow penetration moves ~0.05, plain contact creep
   // ~0.002/step).
   float maxStepMove[4] = { 0.f, 0.f, 0.f, 0.f };
   float minGap = 1e9f, maxGap = 0.f;
   int popSteps = 0;
   int firstPopStep = -1;
   for (int i = 0; i < 1000; ++i)
   {
      const Vertex3Ds prev[4] = { row[0]->m_hitBall.m_d.m_pos, row[1]->m_hitBall.m_d.m_pos, row[2]->m_hitBall.m_d.m_pos, row[3]->m_hitBall.m_d.m_pos };
      harness.Step();
      for (int p = 0; p < 3; ++p)
      {
         const float gap = (row[p + 1]->m_hitBall.m_d.m_pos - row[p]->m_hitBall.m_d.m_pos).Length();
         minGap = std::min(minGap, gap);
         maxGap = std::max(maxGap, gap);
      }
      for (int b = 0; b < 4; ++b)
      {
         const float move = (row[b]->m_hitBall.m_d.m_pos - prev[b]).Length();
         if (move > 0.02f)
         {
            ++popSteps;
            if (firstPopStep < 0)
               firstPopStep = i;
         }
         maxStepMove[b] = std::max(maxStepMove[b], move);
      }
   }
   INFO("min pair gap ", minGap, " max pair gap ", maxGap, " pop steps ", popSteps, " first at step ", firstPopStep);
   for (int b = 0; b < 4; ++b)
   {
      INFO("ball ", b, " pos ", row[b]->m_hitBall.m_d.m_pos.x, ' ', row[b]->m_hitBall.m_d.m_pos.y, ' ', row[b]->m_hitBall.m_d.m_pos.z, " maxStepMove=", maxStepMove[b]);
      CHECK(maxStepMove[b] < 0.02f);
   }

   // No pair penetrating or separated
   for (int i = 0; i < 3; ++i)
   {
      const float gap = (row[i + 1]->m_hitBall.m_d.m_pos - row[i]->m_hitBall.m_d.m_pos).Length();
      INFO("gap ", i, " ", gap);
      CHECK(gap > 2.f * DEFAULT_BALL_SIZE - 1.f);
      CHECK(gap < 2.f * DEFAULT_BALL_SIZE + 5.f);
   }
}

TEST_CASE("PhysicsEngine: live changes during simulation")
{
   PhysicsTestHarness harness;
   harness.SetGravity(0.f, GRAVITYCONST);
   harness.Start();

   SUBCASE("ball added after Start is simulated")
   {
      Ball *const ball = harness.AddBall(500.f, 1000.f, 500.f);
      CHECK(harness.GetBalls().size() == 1);
      harness.AdvanceMs(200);
      CHECK(ball->m_hitBall.m_d.m_pos.z < 525.f); // fell
   }

   SUBCASE("hit object added after Start collides")
   {
      const size_t hitObjectCount = harness.GetEngine()->GetHitObjects().size();
      harness.AddHitObject(std::make_unique<HitCircle>(nullptr, Vertex2D(500.f, 800.f), 50.f, 0.f, 100.f));
      Ball *const ball = harness.AddBall(500.f, 300.f, 0.f, 0.f, 100.f, 0.f);

      const bool bounced = harness.AdvanceUntil([&]() { return ball->m_hitBall.m_d.m_vel.y < 0.f; }, 2000);

      CHECK(bounced);
      CHECK(harness.GetEngine()->GetHitObjects().size() == hitObjectCount + 1);
   }

   SUBCASE("ball removed from the simulation is no longer stepped")
   {
      Ball *const ball = harness.AddBall(500.f, 1000.f, 500.f);
      harness.RemoveBall(ball);
      CHECK(harness.GetBalls().empty());
      harness.AdvanceMs(100); // stepping a ball-free simulation works
   }
}

TEST_CASE("PhysicsEngine: ray cast")
{
   PhysicsTestHarness harness;
   harness.AddWallSegment(800.f, 0.f, 800.f, 2000.f, 0.f, 100.f);
   harness.Start();

   vector<HitTestResult> hits;

   SUBCASE("ray crossing a wall reports it as the first hit")
   {
      harness.GetEngine()->RayCast(Vertex3Ds(100.f, 100.f, 25.f), Vertex3Ds(900.f, 100.f, 25.f), false, hits);
      REQUIRE(!hits.empty());
      CHECK(hits[0].m_obj->GetType() == eLineSeg);
      CHECK(hits[0].m_time == doctest::Approx(0.875).epsilon(0.05));
   }

   SUBCASE("ray inside the playfield does not hit anything")
   {
      harness.GetEngine()->RayCast(Vertex3Ds(100.f, 100.f, 25.f), Vertex3Ds(700.f, 100.f, 25.f), false, hits);
      CHECK(hits.empty());
   }
}

TEST_CASE("PhysicsEngine: spinner edge hits follow the ball size")
{
   // A ball passing beside the end of the spinner axis hits it when it overlaps it. The axis segments used to be extended
   // by PHYS_SKIN (the default ball radius) whatever the ball size; V10_9 extends them by the actual ball radius
   for (const float radius : { 25.f, 40.f })
   {
      CAPTURE(radius);
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f); // floating ball at constant speed
      harness.SetPlayfieldFloorEnabled(false);

      Spinner *const spinner = Spinner::COMCreate();
      spinner->Init(500.f, 500.f, false);
      spinner->SetName("TestSpinner");
      spinner->m_d.m_length = 80.f; // axis from x = 460 to 540
      spinner->m_d.m_rotation = 0.f;
      spinner->m_d.m_showBracket = false; // its posts stand right past the axis ends
      harness.GetTable()->AddPart(spinner);
      spinner->Release(); // owned by the table

      // Crossing the axis line 30 past its end: overlaps it with a 40 radius ball, misses it by 5 with a 25 one
      Ball *const ball = harness.AddBall(570.f, 400.f, 0.f, 0.f, 50.f, 0.f, radius);
      harness.Start();

      float maxAngle = 0.f;
      harness.AdvanceUntil([&]()
         {
            float angle;
            spinner->get_CurrentAngle(&angle);
            maxAngle = max(maxAngle, fabsf(angle));
            return ball->m_hitBall.m_d.m_pos.y > 600.f;
         }, 1000);
      if (radius > 30.f)
         CHECK(maxAngle > 1.f);
      else
         CHECK(maxAngle == 0.f);
   }
}

// A plunger used as a kickback has no 'mech plunger': once fired, it must still settle instead of drifting to one end
TEST_CASE("PhysicsEngine: a fired plunger comes back to rest")
{
   for (const bool autoPlunger : { false, true })
   {
      CAPTURE(autoPlunger);
      PhysicsTestHarness harness;

      Plunger *const plunger = Plunger::COMCreate();
      plunger->Init(500.f, 1500.f, false);
      plunger->SetName("TestPlunger");
      plunger->m_d.m_width = 25.f;
      plunger->m_d.m_height = 20.f;
      plunger->m_d.m_stroke = 80.f;
      plunger->m_d.m_parkPosition = 0.2f;
      plunger->m_d.m_speedPull = 0.5f;
      plunger->m_d.m_speedFire = 80.f;
      plunger->m_d.m_mechStrength = 85.f;
      plunger->m_d.m_mechPlunger = false;
      plunger->m_d.m_autoPlunger = autoPlunger;
      harness.GetTable()->AddPart(plunger);
      plunger->Release(); // owned by the table
      harness.Start();

      const auto position = [plunger]()
      {
         float pos;
         plunger->Position(&pos); // 0 = fully forward, 25 = fully retracted
         return pos;
      };

      plunger->PullBackandRetract(); // PullBack needs a player
      harness.AdvanceMs(500);
      CHECK(position() == doctest::Approx(25.f));
      plunger->Fire();
      harness.AdvanceMs(3000);
      CHECK(position() == doctest::Approx(autoPlunger ? 25.f * plunger->m_d.m_parkPosition : 0.f).epsilon(0.01));
   }
}
