// license:GPLv3+

// Behavior of the nFozzy/VPW script physics routines built into the core (NEW_PHYSICS only, see physconst.h): flipper coil
// (FlipperTricks), live catch (CheckLiveCatch), flipper nudge (FlipperNudge), flipper polarity (FlipperPolarity) and the
// slingshot direction (SlingshotCorrection)

#include "core/stdafx.h"
#include "../vpx-test.h"
#include "physics-harness.h"

#include "parts/ball.h"
#include "parts/flipper.h"
#include "parts/pintable.h"
#include "parts/surface.h"
#include "physics/PhysicsEngine.h"
#include "physics/collide.h"
#include "physics/collideex.h"
#include "physics/hitball.h"
#include "physics/hitflipper.h"
#include "physics/physconst.h"

#include "doctest.h"

#ifdef NEW_PHYSICS

namespace
{
// Left flipper of a real table: pivot (400, 1600), up from 121 deg to 70 deg, length 130
Flipper *AddFlipper(PhysicsTestHarness &harness, const char *name, float x, float startAngle, float endAngle)
{
   Flipper *const part = Flipper::COMCreate();
   part->Init(x, 1600.f, false);
   part->SetName(name);
   FlipperData &d = part->m_d;
   d.m_BaseRadius = 13.f; d.m_EndRadius = 6.5f; d.m_FlipperRadiusMax = d.m_FlipperRadius = 130.f;
   d.m_StartAngle = startAngle; d.m_EndAngle = endAngle;
   harness.GetTable()->AddPart(part);
   part->Release(); // owned by the table
   return part;
}

FlipperMoverObject &Mover(Flipper *part)
{
   for (HitObject *const ho : part->GetHitObjects(false))
      if (ho->GetType() == eFlipper)
         return static_cast<HitFlipper *>(ho)->m_flipperMover;
   FAIL("no flipper collider");
   throw std::runtime_error("unreachable");
}

// A point beside the bat at angleDeg: along it from the pivot, then off its axis by offAxis, on its upper side (-y) or lower side
Vertex2D BesideBat(const FlipperMoverObject &mover, float angleDeg, float along, float offAxis, bool upperSide)
{
   const float a = ANGTORAD(angleDeg);
   Vertex2D perp(cosf(a), sinf(a)); // perpendicular to the bat direction (sin a, -cos a)
   if ((perp.y < 0.f) != upperSide)
      perp = Vertex2D(-perp.x, -perp.y);
   return Vertex2D(mover.m_hitcircleBase.center.x + along * sinf(a) + offAxis * perp.x, mover.m_hitcircleBase.center.y - along * cosf(a) + offAxis * perp.y);
}

float Envelope(float x, const vector<Vertex2D> &curve)
{
   if (x <= curve.front().x)
      return curve.front().y;
   for (size_t i = 1; i < curve.size(); ++i)
      if (x <= curve[i].x)
         return curve[i - 1].y + (x - curve[i - 1].x) * (curve[i].y - curve[i - 1].y) / (curve[i].x - curve[i - 1].x);
   return curve.back().y;
}
} // namespace

TEST_CASE("Script physics: a flipper stroke from rest overtravels, then holds on its end angle with the hold torque")
{
   PhysicsTestHarness harness;
   Flipper *const part = AddFlipper(harness, "LeftFlipper", 400.f, 121.f, 70.f);
   harness.Start();
   FlipperMoverObject &mover = Mover(part);
   mover.SetSolenoidState(true);
   float minAngle = mover.m_angleCur;
   for (int i = 0; i < 200; ++i)
   {
      harness.Step();
      minAngle = min(minAngle, mover.m_angleCur);
   }
   CHECK(RADTOANG(minAngle) == doctest::Approx(70.f - C_FLIPPER_OVERTRAVEL).epsilon(0.001));
   CHECK(RADTOANG(mover.m_angleCur) == doctest::Approx(70.f));
   CHECK(mover.m_coilState == FlipperMoverObject::CoilState::Hold);
   CHECK(fabsf(mover.m_contactTorque) == doctest::Approx(C_FLIPPER_HOLD_TORQUE * part->m_d.m_strength));

   // Released: back to rest, the next stroke overtravels again
   mover.SetSolenoidState(false);
   harness.AdvanceMs(500);
   CHECK(mover.m_coilState == FlipperMoverObject::CoilState::Rest);
   CHECK(RADTOANG(mover.m_angleEnd) == doctest::Approx(70.f - C_FLIPPER_OVERTRAVEL));
   CHECK(mover.m_restElasticity);
}

TEST_CASE("Script physics: live catch")
{
   // A ball falling onto the held bat: caught right after the bat reached its stop, it bounces off when hitting it later
   for (const bool justReached : { true, false })
   {
      CAPTURE(justReached);
      PhysicsTestHarness harness;
      Flipper *const part = AddFlipper(harness, "LeftFlipper", 400.f, 121.f, 70.f);
      harness.Start();
      FlipperMoverObject &mover = Mover(part);
      mover.SetSolenoidState(true);
      harness.AdvanceMs(400); // past the 250 ms collision event rate limit too
      // Coming down toward the tip side (the caught ball loses that motion, the scripts keep a motion toward the pivot)
      const Vertex2D p = BesideBat(mover, 70.f, 70.f, 37.f, true) - Vertex2D(15.f, 10.f) * 0.3f; // hits within ~4 ms (velocities are per 10 ms)
      Ball *const ball = harness.AddBall(p.x, p.y, 0.f, 15.f, 10.f, 0.f);
      mover.m_eosTimeMs = justReached ? harness.GetEngine()->GetTimeMsec() : 1; // when the bat reached its stop
      REQUIRE(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_vel.y < 5.f; }, 50));
      // Speed away from the bat face (its upper side at 70 deg): a caught ball keeps sliding along the bat, but does not leave it
      const Vertex2D up = BesideBat(mover, 70.f, 0.f, 1.f, true) - mover.m_hitcircleBase.center;
      const float away = ball->m_hitBall.m_d.m_vel.x * up.x + ball->m_hitBall.m_d.m_vel.y * up.y;
      INFO("velocity after the hit ", ball->m_hitBall.m_d.m_vel.x, ", ", ball->m_hitBall.m_d.m_vel.y, ", away from the bat ", away);
      if (justReached)
         CHECK(fabsf(away) < 0.5f);
      else
         CHECK(away > 3.f);
   }
}

TEST_CASE("Script physics: a flipper hitting its stop jolts the balls near it")
{
   // A default flipper (the reference of C_FLIPPER_JOLT_MOMENTUM): balls near its pivot get C_FLIPPER_JOLT_VEL up the playfield when
   // its stroke hits the end stop, less farther away, none beyond C_FLIPPER_JOLT_FAR (no gravity: no friction holding them)
   PhysicsTestHarness harness;
   harness.SetGravity(0.f, 0.f);
   Flipper *const part = Flipper::COMCreate();
   part->Init(650.f, 1600.f, false);
   part->SetName("RightFlipper");
   part->m_d.m_StartAngle = -121.f;
   part->m_d.m_EndAngle = -70.f;
   harness.GetTable()->AddPart(part);
   part->Release();
   const float mid = 0.5f * (C_FLIPPER_JOLT_NEAR + C_FLIPPER_JOLT_FAR);
   Ball *const nearBall = harness.AddBall(400.f, 1600.f, 0.f); // 250 from the pivot (the other flipper)
   Ball *const midBall = harness.AddBall(650.f, 1600.f - mid, 0.f);
   Ball *const farBall = harness.AddBall(650.f, 1600.f - C_FLIPPER_JOLT_FAR - 50.f, 0.f);
   harness.Start();
   Mover(part).SetSolenoidState(true);
   REQUIRE(harness.AdvanceUntil([&] { return nearBall->m_hitBall.m_d.m_vel.y != 0.f; }, 200));
   INFO("jolt velocity ", nearBall->m_hitBall.m_d.m_vel.y, " (angular momentum ", -nearBall->m_hitBall.m_d.m_vel.y / C_FLIPPER_JOLT_VEL * C_FLIPPER_JOLT_MOMENTUM, ")");
   CHECK(nearBall->m_hitBall.m_d.m_vel.y == doctest::Approx(-C_FLIPPER_JOLT_VEL).epsilon(0.01));
   CHECK(nearBall->m_hitBall.m_d.m_vel.x == 0.f);
   CHECK(midBall->m_hitBall.m_d.m_vel.y == doctest::Approx(0.5f * nearBall->m_hitBall.m_d.m_vel.y));
   CHECK(farBall->m_hitBall.m_d.m_vel.y == 0.f);
}

TEST_CASE("Script physics: flipper polarity")
{
   // A ball by the resting bat at the press (below it: out of its sweep), leaving the flipper zone up the playfield within the
   // polarity time: its velocity gets the velocity factor and the polarity (times 1 for a left flipper) of its position at the press
   const vector<Vertex2D> polarity { { 0.f, 0.f }, { 0.05f, -5.5f }, { 0.4f, -5.5f }, { 0.6f, -5.0f } };
   const vector<Vertex2D> velocity { { 0.f, 1.f }, { 0.16f, 1.06f }, { 0.41f, 1.05f }, { 0.53f, 1.f } };
   PhysicsTestHarness harness;
   harness.SetGravity(0.f, 0.f);
   Flipper *const part = AddFlipper(harness, "LeftFlipper", 400.f, 121.f, 70.f);
   harness.Start();
   FlipperMoverObject &mover = Mover(part);
   const Vertex2D p = BesideBat(mover, 121.f, 60.f, 37.f, false); // touching the bat (radius 10 there), in the zone (margin 13 + 25)
   Ball *const ball = harness.AddBall(p.x, p.y, 0.f);
   harness.Step(); // the ball enters the zone
   REQUIRE(mover.m_polarityBalls.size() == 1);
   mover.SetSolenoidState(true);
   ball->m_hitBall.m_d.m_pos = Vertex3Ds(400.f, 1000.f, ball->m_hitBall.m_d.m_pos.z); // shot away: leaves the zone
   ball->m_hitBall.m_d.m_vel = Vertex3Ds(0.f, -20.f, 0.f);
   harness.Step();
   CHECK(mover.m_polarityBalls.empty());
   const float pos = (p.x - 400.f) / (130.f * sinf(ANGTORAD(121.f)));
   CAPTURE(pos);
   const float velCoef = Envelope(pos, velocity);
   CHECK(ball->m_hitBall.m_d.m_vel.y == doctest::Approx(-20.f * velCoef).epsilon(0.001));
   CHECK(ball->m_hitBall.m_d.m_vel.x == doctest::Approx(Envelope(pos, polarity) * velCoef).epsilon(0.001));

   // Leaving after the polarity time: untouched
   mover.SetSolenoidState(false);
   harness.AdvanceMs(500);
   Ball *const late = harness.AddBall(p.x, p.y, 0.f);
   harness.Step();
   REQUIRE(mover.m_polarityBalls.size() == 1);
   mover.SetSolenoidState(true);
   harness.AdvanceMs(C_FLIPPER_POLARITY_TIME + 10);
   late->m_hitBall.m_d.m_pos = Vertex3Ds(400.f, 1000.f, late->m_hitBall.m_d.m_pos.z);
   late->m_hitBall.m_d.m_vel = Vertex3Ds(0.f, -20.f, 0.f);
   harness.Step();
   CHECK(late->m_hitBall.m_d.m_vel.x == 0.f);
   CHECK(late->m_hitBall.m_d.m_vel.y == -20.f);
}

TEST_CASE("Script physics: the slingshot kick is rotated by the hit position")
{
   // Horizontal slingshot from x 400 to 600 facing +y, hit head-on: straight back in the middle, rotated toward the ends
   for (const float x : { 430.f, 500.f, 570.f })
   {
      CAPTURE(x);
      PhysicsTestHarness harness;
      harness.SetGravity(0.f, 0.f);
      Surface *const surface = harness.AddWallSegment(0.f, 100.f, 10.f, 100.f); // owner of the slingshot segment (farBall away)
      surface->m_d.m_slingshot_threshold = 1.f;
      auto sling = std::make_unique<LineSegSlingshot>(surface, Vertex2D(400.f, 1000.f), Vertex2D(600.f, 1000.f), 0.f, 50.f);
      sling->m_force = 40.f;
      sling->m_elasticity = 0.5f;
      sling->m_friction = 0.f;
      harness.AddHitObject(std::move(sling));
      Ball *const ball = harness.AddBall(x, 1100.f, 0.f, 0.f, -10.f, 0.f);
      harness.Start();
      REQUIRE(harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_vel.y > 0.f; }, 100));
      const Vertex3Ds &v = ball->m_hitBall.m_d.m_vel;
      const float angle = RADTOANG(atan2f(v.x, v.y)); // from +y, toward +x
      // Expected rotation: -5 deg at 0.15 (rx = -vy sin(-5)), 0 in the middle, +5 deg at 0.85
      const float expected = x < 450.f ? 5.f : (x > 550.f ? -5.f : 0.f);
      CHECK(angle == doctest::Approx(expected).epsilon(0.02));
   }
}

// ---------------------------------------------------------------------------
// Measurements (skipped by default, run with --no-skip): references for the physical models replacing the script routines.
// Expert setups, each on the 10.8 profile with its script routines (what such tables do today) and on the 10.9 profile without
// them: VPW (nFozzy settings for the mid '90s and later, with the routines ported from their scripts) and JP's VPX Physics 2026 SS
// (with his EOS script). A left flipper of a 3" bat (radii 20.59 / 11.77, reach 147 VPU), 120.5 to 70 deg.
// Real reference: up-the-table shots up to ~2.2 m/s = ~41 VPU/VPT (video estimate, tiltforums "Maximum ball speed?").
// On the 10.8 profile the other NEW_PHYSICS changes (spin and rolling friction) still apply.
// ---------------------------------------------------------------------------

namespace
{
struct Config
{
   const char *name;
   PhysicProfile profile;
   float strength, mass, elasticity, falloff, friction, returnRatio, rampUp, eosTorque, eosAngle; // flipper
   float gravity, pfFriction, pfElasticity, pfFalloff, slope; // table
   ScriptPhysics routines;
};

ScriptPhysics NoRoutines()
{
   ScriptPhysics s;
   s.coil = s.restElasticity = s.liveCatch = s.jolt = s.polarity = s.sling = s.jpEos = false;
   return s;
}

ScriptPhysics VpwRoutines()
{
   ScriptPhysics s; // all ported routines
   s.jpEos = false;
   return s;
}

ScriptPhysics JpRoutines()
{
   ScriptPhysics s = NoRoutines();
   s.jpEos = true;
   return s;
}

vector<Config> Configs()
{
   // VPW gives no table settings: those of the shipped 10.9 tables (gravity 0.97, playfield friction 0.075, elasticity 0.25)
   const Config vpw { "VPW, 10.8 + routines", PhysicProfile::V10_8, 3250.f, 1.f, 0.88f, 0.15f, 0.9f, 0.055f, 2.5f, 0.275f, 6.f, 0.97f, 0.075f, 0.25f, 0.f, 6.5f, VpwRoutines() };
   const Config jp { "JP 2026 SS, 10.8 + EOS script", PhysicProfile::V10_8, 3600.f, 1.f, 0.8f, 0.1f, 0.9f, 0.04f, 0.f, 0.6f, 10.f, 0.9f, 0.25f, 0.25f, 0.1f, 6.f, JpRoutines() };
   Config vpw109 = vpw, jp109 = jp;
   vpw109.name = "VPW, 10.9";
   jp109.name = "JP 2026 SS, 10.9";
   vpw109.profile = jp109.profile = PhysicProfile::V10_9;
   vpw109.routines = jp109.routines = NoRoutines();
   return { vpw, jp, vpw109, jp109 };
}

Flipper *SetUp(PhysicsTestHarness &harness, const Config &c)
{
   PinTable *const table = harness.GetTable();
   table->m_physicProfile = c.profile;
   table->m_friction = c.pfFriction;
   table->m_elasticity = c.pfElasticity;
   table->m_elasticityFalloff = c.pfFalloff;
   table->m_scatter = 0.f;
   table->m_defaultScatter = 0.f;
   harness.SetGravity(c.slope, c.gravity * GRAVITYCONST);
   Flipper *const part = Flipper::COMCreate();
   part->Init(400.f, 1600.f, false);
   part->SetName("LeftFlipper");
   FlipperData &d = part->m_d;
   d.m_BaseRadius = 20.59f;
   d.m_EndRadius = 11.765f;
   d.m_FlipperRadiusMax = d.m_FlipperRadius = 147.f - d.m_BaseRadius - d.m_EndRadius;
   d.m_FlipperRadiusMin = 0.f;
   d.m_StartAngle = 120.5f;
   d.m_EndAngle = 70.f;
   d.m_strength = c.strength;
   d.m_mass = c.mass;
   d.m_elasticity = c.elasticity;
   d.m_elasticityFalloff = c.falloff;
   d.m_friction = c.friction;
   d.m_return = c.returnRatio;
   d.m_rampUp = c.rampUp;
   d.m_torqueDamping = c.eosTorque;
   d.m_torqueDampingAngle = c.eosAngle;
   d.m_scatter = 0.f; // unused by the flipper physics anyway
   d.m_OverridePhysics = 0;
   table->AddPart(part);
   part->Release();
   return part;
}

void Start(PhysicsTestHarness &harness, const Config &c)
{
   PhysicsEngine::s_testTableProfile = true;
   harness.Start();
   PhysicsEngine::s_testTableProfile = false;
   REQUIRE(harness.GetEngine()->GetPhysicProfile() == c.profile);
   harness.GetEngine()->m_scriptPhysics = c.routines;
}

// Bat half thickness (collision radius) at a distance along it
float BatRadius(const FlipperMoverObject &m, float along) { return m.m_hitcircleBase.radius + (m.m_endradius - m.m_hitcircleBase.radius) * along / m.m_flipperradius; }

// Gap between the ball and the upper side of the bat at angleDeg (negative: below the axis)
float GapAboveBat(const FlipperMoverObject &m, const HitBall &ball, float angleDeg)
{
   const Vertex2D up = BesideBat(m, angleDeg, 0.f, 1.f, true) - m.m_hitcircleBase.center;
   const Vertex2D d(ball.m_d.m_pos.x - m.m_hitcircleBase.center.x, ball.m_d.m_pos.y - m.m_hitcircleBase.center.y);
   const float a = ANGTORAD(angleDeg);
   const float along = d.x * sinf(a) - d.y * cosf(a);
   return d.x * up.x + d.y * up.y - ball.m_d.m_radius - BatRadius(m, along);
}

float DistanceFromPivot(const FlipperMoverObject &m, const HitBall &ball) { return (Vertex2D(ball.m_d.m_pos.x, ball.m_d.m_pos.y) - m.m_hitcircleBase.center).Length(); }

// Exit speed (VPU/VPT) and direction (deg from straight up, + to the right) once 300 VPU from the pivot
std::string ShotResult(PhysicsTestHarness &harness, const FlipperMoverObject &mover, const Ball *ball)
{
   const bool out = harness.AdvanceUntil([&] { return DistanceFromPivot(mover, ball->m_hitBall) > 300.f; }, 400);
   const Vertex3Ds &v = ball->m_hitBall.m_d.m_vel;
   char line[64];
   snprintf(line, sizeof(line), "%5.1f  %6.1f%s", Vertex2D(v.x, v.y).Length(), RADTOANG(atan2f(v.x, -v.y)), out ? "" : "  (not out)");
   return line;
}
} // namespace

TEST_CASE("Script physics measurement: flipper shot of a ball resting on the bat" * doctest::skip())
{
   // Ball resting on the resting bat at a position along it (fraction of the length), flipped: exit speed and direction
   for (const Config &c : Configs())
   {
      std::string table = std::string(c.name) + "\n  pos  speed  angle";
      for (int i = 1; i <= 10; ++i)
      {
         PhysicsTestHarness harness;
         Flipper *const part = SetUp(harness, c);
         Start(harness, c);
         FlipperMoverObject &mover = Mover(part);
         const float along = 0.1f * (float)i * mover.m_flipperradius;
         const Vertex2D p = BesideBat(mover, 120.5f, along, 25.f + BatRadius(mover, along) + 0.1f, true);
         Ball *const ball = harness.AddBall(p.x, p.y, 0.f);
         harness.Step(); // on the bat at the press (in the polarity zone)
         mover.SetSolenoidState(true);
         char pos[16];
         snprintf(pos, sizeof(pos), "\n  %.1f  ", 0.1f * (float)i);
         table += pos + ShotResult(harness, mover, ball);
      }
      MESSAGE(table);
   }
}

TEST_CASE("Script physics measurement: flipper shot of a ball rolling down the inlane" * doctest::skip())
{
   // Ball rolling down an inlane guide onto the resting bat and along it, flipped at a varying time: where it was hit (fraction of
   // the length along the bat), exit speed and direction
   for (const Config &c : Configs())
   {
      std::string table = std::string(c.name) + "\n  flip(ms)  hit at  speed  angle";
      for (int delay = 0; delay <= 300; delay += 15)
      {
         PhysicsTestHarness harness;
         Flipper *const part = SetUp(harness, c);
         harness.AddWallSegment(282.7f, 1457.1f, 404.7f, 1579.1f, 0.f, 50.f); // inlane guide (45 deg): the ball reaches the top of the bat at its base
         Start(harness, c);
         FlipperMoverObject &mover = Mover(part);
         const Vertex2D u(0.7071f, 0.7071f); // down the guide
         const Vertex2D start = Vertex2D(352.4f, 1490.f); // on the guide, 26 VPU off it
         Ball *const ball = harness.AddBall(start.x, start.y, 0.f, u.x * 8.f, u.y * 8.f, 0.f);
         harness.AdvanceMs(delay);
         if (ball->m_hitBall.m_d.m_pos.y > 1750.f)
            break; // drained past the tip
         mover.SetSolenoidState(true);
         float hitAt = -1.f, lastSpeed = Vertex2D(ball->m_hitBall.m_d.m_vel.x, ball->m_hitBall.m_d.m_vel.y).Length();
         for (int i = 0; i < 80 && hitAt < 0.f; ++i)
         {
            harness.Step();
            const float speed = Vertex2D(ball->m_hitBall.m_d.m_vel.x, ball->m_hitBall.m_d.m_vel.y).Length();
            if (speed > lastSpeed + 4.f) // struck by the bat
            {
               const float a = mover.m_angleCur;
               const Vertex2D d(ball->m_hitBall.m_d.m_pos.x - mover.m_hitcircleBase.center.x, ball->m_hitBall.m_d.m_pos.y - mover.m_hitcircleBase.center.y);
               hitAt = (d.x * sinf(a) - d.y * cosf(a)) / mover.m_flipperradius;
            }
            lastSpeed = speed;
         }
         char line[48];
         snprintf(line, sizeof(line), "\n  %4d    %5.2f   ", delay, hitAt);
         table += line + ShotResult(harness, mover, ball);
      }
      MESSAGE(table);
   }
}

TEST_CASE("Script physics measurement: live catch by arrival time" * doctest::skip())
{
   // Flipper pressed at 0, a ball arriving at the middle of the raised bat at a varying time: arrival relative to the bat settling on its
   // stop (none: hit before), impact and rebound speed normal to the bat (rebound: highest within 15 ms)
   for (const Config &c : Configs())
   {
      std::string table = std::string(c.name) + "\n  catch(ms)  impact  rebound";
      for (int launch = 0; launch <= 60; launch += 3)
      {
         PhysicsTestHarness harness;
         Flipper *const part = SetUp(harness, c);
         Start(harness, c);
         FlipperMoverObject &mover = Mover(part);
         harness.AdvanceMs(400); // past the collision event rate limit
         const uint32_t t0 = harness.GetEngine()->GetTimeMsec();
         mover.SetSolenoidState(true);
         harness.AdvanceMs(launch);
         const float along = 0.5f * mover.m_flipperradius;
         const Vertex2D target = BesideBat(mover, 70.f, along, 25.f + BatRadius(mover, along), true);
         const Vertex2D vel(6.f, 20.f); // VPU/VPT, down onto the bat toward its tip
         const Vertex2D start = target - vel * 3.f; // arrives in 30 ms
         Ball *const ball = harness.AddBall(start.x, start.y, 0.f, vel.x, vel.y, 0.f);
         const Vertex2D up = BesideBat(mover, 70.f, 0.f, 1.f, true) - mover.m_hitcircleBase.center;
         const auto normalSpeed = [&] { return ball->m_hitBall.m_d.m_vel.x * up.x + ball->m_hitBall.m_d.m_vel.y * up.y; };
         if (!harness.AdvanceUntil([&] { return normalSpeed() > -5.f; }, 80))
            continue;
         // When the bat settled on its stop: the live catch time of the scripts (m_eosTimeMs), else the first step on the stop
         const int catchTime = mover.m_eosTimeMs ? (int)harness.GetEngine()->GetTimeMsec() - (int)mover.m_eosTimeMs : -999;
         float rebound = normalSpeed();
         for (int i = 0; i < 15; ++i)
         {
            harness.Step();
            rebound = max(rebound, normalSpeed());
         }
         char line[96];
         const float impact = vel.x * up.x + vel.y * up.y;
         if (catchTime == -999)
            snprintf(line, sizeof(line), "\n   none  %6.1f  %6.1f   (launch %d ms)", impact, rebound, launch);
         else
            snprintf(line, sizeof(line), "\n  %5d  %6.1f  %6.1f   (bat settled at %d ms)", catchTime, impact, rebound, (int)(mover.m_eosTimeMs - t0));
         table += line;
      }
      MESSAGE(table);
   }
}

TEST_CASE("Script physics measurement: rebound off the resting bat" * doctest::skip())
{
   // Ball hitting the middle of the resting bat perpendicularly: rebound / impact normal speed
   for (const Config &c : Configs())
   {
      std::string table = std::string(c.name) + "\n  impact  ratio";
      for (const float speed : { 2.f, 5.f, 10.f, 20.f, 40.f })
      {
         PhysicsTestHarness harness;
         Flipper *const part = SetUp(harness, c);
         harness.SetGravity(0.f, 0.f);
         Start(harness, c);
         FlipperMoverObject &mover = Mover(part);
         harness.AdvanceMs(10);
         mover.m_restElasticity = true; // resting since a release (FlipperTricks)
         const float along = 0.5f * mover.m_flipperradius;
         const Vertex2D up = BesideBat(mover, 120.5f, 0.f, 1.f, true) - mover.m_hitcircleBase.center;
         const Vertex2D target = BesideBat(mover, 120.5f, along, 25.f + BatRadius(mover, along), true);
         const Vertex2D start = target + up * (speed * 0.5f + 2.f);
         Ball *const ball = harness.AddBall(start.x, start.y, 0.f, -up.x * speed, -up.y * speed, 0.f);
         const auto normalSpeed = [&] { return ball->m_hitBall.m_d.m_vel.x * up.x + ball->m_hitBall.m_d.m_vel.y * up.y; };
         if (!harness.AdvanceUntil([&] { return normalSpeed() > 0.f; }, 50))
            continue;
         char line[64];
         snprintf(line, sizeof(line), "\n  %5.1f  %.3f", speed, normalSpeed() / speed);
         table += line;
      }
      MESSAGE(table);
   }
}

TEST_CASE("Script physics measurement: slingshot direction by hit position" * doctest::skip())
{
   // Horizontal slingshot (x 400 to 600), hit head-on at 10 VPU/VPT: exit direction (deg from straight back, + to the right) and speed
   for (const bool sling : { false, true })
   {
      std::string table = std::string("sling correction ") + (sling ? "on" : "off") + "\n  pos  angle  speed";
      for (int i = 0; i <= 10; ++i)
      {
         const float pos = 0.05f + 0.09f * (float)i;
         PhysicsTestHarness harness;
         harness.SetGravity(0.f, 0.f);
         Surface *const surface = harness.AddWallSegment(0.f, 100.f, 10.f, 100.f);
         surface->m_d.m_slingshot_threshold = 1.f;
         auto seg = std::make_unique<LineSegSlingshot>(surface, Vertex2D(400.f, 1000.f), Vertex2D(600.f, 1000.f), 0.f, 50.f);
         seg->m_force = 80.f;
         seg->m_elasticity = 0.8f;
         seg->m_friction = 0.3f;
         harness.AddHitObject(std::move(seg));
         Ball *const ball = harness.AddBall(400.f + 200.f * pos, 1100.f, 0.f, 0.f, -10.f, 0.f);
         harness.Start();
         harness.GetEngine()->m_scriptPhysics.sling = sling;
         if (!harness.AdvanceUntil([&] { return ball->m_hitBall.m_d.m_vel.y > 0.f; }, 100))
            continue;
         const Vertex3Ds &v = ball->m_hitBall.m_d.m_vel;
         char line[64];
         snprintf(line, sizeof(line), "\n  %.2f  %5.1f  %5.1f", pos, RADTOANG(atan2f(v.x, v.y)), Vertex2D(v.x, v.y).Length());
         table += line;
      }
      MESSAGE(table);
   }
}

TEST_CASE("Script physics measurement: cradled ball when the flipper is released" * doctest::skip())
{
   // Ball cradled on the held bat against an inlane guide, then released: gap to the bat and ball velocity over the drop (the ball
   // rests on the dropping bat: no push needed, see physconst.h)
   for (const Config &c : Configs())
   {
      PhysicsTestHarness harness;
      Flipper *const part = SetUp(harness, c);
      harness.AddWallSegment(282.7f, 1457.1f, 404.7f, 1579.1f, 0.f, 50.f); // inlane guide ending at the flipper base
      Start(harness, c);
      FlipperMoverObject &mover = Mover(part);
      mover.SetSolenoidState(true);
      harness.AdvanceMs(300);
      const Vertex2D p = BesideBat(mover, 70.f, 50.f, 25.f + BatRadius(mover, 50.f) + 1.f, true);
      Ball *const ball = harness.AddBall(p.x, p.y, 0.f);
      harness.AdvanceMs(2000); // cradled
      std::string table = c.name;
      char line[128];
      snprintf(line, sizeof(line), "\n  cradled at %.0f from the pivot", DistanceFromPivot(mover, ball->m_hitBall));
      table += line;
      table += "\n  ms  bat(deg)  gap   vx     vy";
      mover.SetSolenoidState(false);
      for (int t = 0; t <= 40; ++t)
      {
         if (t % 8 == 0)
         {
            const float a = RADTOANG(mover.m_angleCur);
            snprintf(line, sizeof(line), "\n  %2d  %6.1f  %5.2f  %5.2f  %5.2f", t, a, GapAboveBat(mover, ball->m_hitBall, a), ball->m_hitBall.m_d.m_vel.x, ball->m_hitBall.m_d.m_vel.y);
            table += line;
         }
         harness.Step();
      }
      MESSAGE(table);
   }
}

#endif
