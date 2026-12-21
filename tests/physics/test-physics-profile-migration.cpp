// license:GPLv3+
//
// 10.8 to 10.9 physics profile conversion (PhysicsProfileMigration, model of the editor wizards)

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/PhysicsProfileMigration.h"
#include "core/pinundo.h"
#include "parts/flipper.h"
#include "parts/gate.h"
#include "parts/pintable.h"
#include "parts/rubber.h"
#include "physics/hitflipper.h"

#include "doctest.h"

namespace
{

Flipper *AddFlipper(PinTable *table, const char *name)
{
   Flipper *const flipper = Flipper::COMCreate();
   flipper->Init(400.f, 1600.f, false);
   flipper->SetName(name);
   table->AddPart(flipper);
   flipper->Release(); // Owned by the table
   return flipper;
}

float RodInertia(const Flipper &flipper) { return flipper.m_d.m_mass * flipper.m_d.m_FlipperRadiusMax * flipper.m_d.m_FlipperRadiusMax / 3.f; }

float ShapeInertia(const Flipper &flipper)
{
   return flipper.m_d.m_mass * FlipperMoverObject::ComputeInertiaShape(flipper.m_d.m_BaseRadius, flipper.m_d.m_EndRadius, flipper.m_d.m_FlipperRadiusMax);
}

} // namespace

TEST_CASE("PhysicsProfileMigration: flipper conversions keep the 10.8 inertia or swing")
{
   PinTable *const table = CreateTestTable();
   table->m_physicProfile = PhysicProfile::V10_8;
   Flipper *const flipper = AddFlipper(table, "LeftFlipper");
   flipper->m_d.m_BaseRadius = 21.5f;
   flipper->m_d.m_EndRadius = 13.f;
   flipper->m_d.m_FlipperRadiusMax = 130.f;
   flipper->m_d.m_mass = 1.f;
   flipper->m_d.m_strength = 2200.f;
   const float rodInertia = RodInertia(*flipper);

   PhysicsProfileMigration migration = PhysicsProfileMigration::Analyze(*table);
   REQUIRE(migration.flippers.size() == 1);
   CHECK(migration.flippers[0].inertiaRatio == doctest::Approx(0.897f).epsilon(0.002));
   CHECK_FALSE(migration.flippers[0].overridden);
   CHECK(migration.flipperMode == PhysicsProfileMigration::FlipperMode::KeepLegacy); // Wizard default

   SUBCASE("keep the 10.8 flipper: same moment of inertia, undo restores everything")
   {
      PinUndo undo(table);
      undo.BeginUndo();
      migration.Apply(*table, undo);
      undo.EndUndo();
      CHECK(table->m_physicProfile == PhysicProfile::V10_9);
      CHECK(flipper->m_d.m_strength == 2200.f);
      CHECK(ShapeInertia(*flipper) == doctest::Approx(rodInertia).epsilon(0.0002));

      undo.Undo();
      const auto restored = std::ranges::find_if(table->GetParts(), [](IEditable *part) { return part->GetItemType() == eItemFlipper; });
      REQUIRE(restored != table->GetParts().end());
      CHECK(table->m_physicProfile == PhysicProfile::V10_8);
      CHECK(static_cast<Flipper *>(*restored)->m_d.m_mass == 1.f);
      undo.Redo();
      CHECK(table->m_physicProfile == PhysicProfile::V10_9);
   }

   SUBCASE("keep the 10.8 swing: same torque / inertia")
   {
      migration.flipperMode = PhysicsProfileMigration::FlipperMode::KeepSwing;
      PinUndo undo(table);
      undo.BeginUndo();
      migration.Apply(*table, undo);
      undo.EndUndo();
      CHECK(flipper->m_d.m_mass == 1.f);
      CHECK(flipper->m_d.m_strength / ShapeInertia(*flipper) == doctest::Approx(2200.f / rodInertia).epsilon(0.0002));
   }

   SUBCASE("a flipper using a global physics set is not converted")
   {
      flipper->m_d.m_OverridePhysics = 1;
      migration = PhysicsProfileMigration::Analyze(*table);
      CHECK(migration.flippers[0].overridden);
      CHECK(std::ranges::any_of(migration.findings, [flipper](const TableAuditItem &item) { return item.part == flipper; }));
      PinUndo undo(table);
      undo.BeginUndo();
      migration.Apply(*table, undo);
      undo.EndUndo();
      CHECK(flipper->m_d.m_mass == 1.f);
      CHECK(table->m_physicProfile == PhysicProfile::V10_9);
   }

   table->Release();
}

TEST_CASE("PhysicsProfileMigration: rubber friction compensation")
{
   PinTable *const table = CreateTestTable();
   Rubber *const rubber = Rubber::COMCreate();
   rubber->Init(500.f, 500.f, false);
   rubber->SetName("Rubber1");
   table->AddPart(rubber);
   rubber->Release();
   rubber->m_d.m_collidable = true;
   rubber->m_d.m_overwritePhysics = true;
   rubber->m_d.m_elasticity = 0.8f;
   rubber->m_d.m_friction = 0.6f;

   PhysicsProfileMigration migration = PhysicsProfileMigration::Analyze(*table);
   REQUIRE(migration.rubbers.size() == 1);
   PinUndo undo(table);
   undo.BeginUndo();
   migration.Apply(*table, undo); // Off by default
   undo.EndUndo();
   CHECK(rubber->m_d.m_friction == 0.6f);

   migration.compensateRubberFriction = true;
   undo.BeginUndo();
   migration.Apply(*table, undo);
   undo.EndUndo();
   CHECK(rubber->m_d.m_friction == doctest::Approx(0.6f / 1.8f));

   // Not elastic enough: not offered
   rubber->m_d.m_elasticity = 0.3f;
   CHECK(PhysicsProfileMigration::Analyze(*table).rubbers.empty());
   table->Release();
}

TEST_CASE("PhysicsProfileMigration: script findings")
{
   PinTable *const table = CreateTestTable();
   AddFlipper(table, "LeftFlipper");
   table->m_script_text = "Sub Table1_Init\n"
                          "   LeftFlipper.Mass = 2 ' heavier\n"
                          "   If x.Mass = 1 Then Gate1.TwoWay = True\n"
                          "   ' LeftFlipper.Strength = 3000\n"
                          "   LeftFlipper.Strength = 3000 : Kicker1.HitAccuracy = 0.5\n"
                          "   Flippers(1).Strength = 2000\n"
                          "   x = \"" + string(5000, 'a') + "\" : LeftFlipper.Mass = 3\n" // Too long for the regex scan: skipped
                          "End Sub\n";
   const PhysicsProfileMigration migration = PhysicsProfileMigration::Analyze(*table);
   vector<int> lines;
   for (const TableAuditItem &item : migration.findings)
      if (item.scriptLine >= 0)
         lines.push_back(item.scriptLine);
   // Line 2: flipper Mass, line 3: TwoWay (the comparison 'x.Mass = 1' is not an assignment), line 4: commented out,
   // line 5: flipper Strength and kicker HitAccuracy, line 6: Strength through an array (generic note)
   CHECK(lines == vector<int> { 2, 3, 5, 5, 6 });
   CHECK(PhysicsProfileMigration::GetStepHeader(PhysicsProfileMigration::StepFlippers) == "Step 2 of 6: Flippers");
   CHECK(PhysicsProfileMigration::GetStepHeader(PhysicsProfileMigration::StepDone) == "Re-test");
   table->Release();
}

TEST_CASE("PhysicsProfileMigration: script physics routines")
{
   // nFozzy/VPW and JP routines are each reported once, at their first line; a commented out one is not
   PinTable *const table = CreateTestTable();
   table->m_script_text = "' Const FullStrokeEOS_Torque = 0.9\n"
                          "Class FlipperPolarity\n"
                          "End Class\n"
                          "Sub FlipperTricks (Flipper, FlipperPress, FCount, FEndAngle, FState)\n"
                          "End Sub\n"
                          "Const FullStrokeEOS_Torque = 0.9\n"
                          "Const LiveStrokeEOS_Torque = 0.2\n"
                          "speedfactorx = ABS(maxvel / BOT(b).VelX)\n";
   const PhysicsProfileMigration migration = PhysicsProfileMigration::Analyze(*table);
   vector<std::pair<string, int>> routines;
   for (const TableAuditItem &item : migration.findings)
      if (item.summary.find("Script physics routines") != string::npos)
         routines.emplace_back(item.summary, item.scriptLine);
   REQUIRE(routines.size() == 2);
   CHECK(routines[0].first.find("nFozzy") != string::npos);
   CHECK(routines[0].second == 2);
   CHECK(routines[1].first.find("JP") != string::npos);
   CHECK(routines[1].second == 6);
   table->Release();
}

TEST_CASE("PhysicsProfileMigration: gate angle limit finding")
{
   // The former default gate (axle at 50, length 100, 0..90 degrees) passes balls under 10.9 (its flat wire only presses a touching ball
   // onto the playfield): no finding. A limit below 90 degrees leaving the wire end below the ball top stops balls
   for (const float maxDeg : { 90.f, 80.f })
   {
      CAPTURE(maxDeg);
      PinTable *const table = CreateTestTable();
      Gate *const gate = Gate::COMCreate();
      gate->Init(500.f, 1000.f, false);
      gate->SetName("Gate1");
      table->AddPart(gate);
      gate->Release();
      gate->m_d.m_type = GateWireW;
      gate->m_d.m_zOffset = 50.f;
      gate->m_d.m_length = 100.f;
      gate->m_d.m_heightScale = 100.f * Gate::GetReferenceHeight(GateWireW);
      gate->m_d.m_angleMin = 0.f;
      gate->m_d.m_angleMax = ANGTORAD(maxDeg);
      gate->m_d.m_showBracket = true;
      gate->m_d.m_visible = true;
      const PhysicsProfileMigration migration = PhysicsProfileMigration::Analyze(*table);
      const bool found = std::ranges::any_of(migration.findings, [gate](const TableAuditItem &item) { return item.part == gate; });
      CHECK(found == (maxDeg < 90.f));
      table->Release();
   }
}

TEST_CASE("PhysicsProfileMigration: the gate bracket clearance only depends on the gate length")
{
   // The bracket is the same hardware for every wire/plate type and height: it scales with the length only, exactly as
   // before the gate height scale existed
   PinTable *const table = CreateTestTable();
   Gate *const gate = Gate::COMCreate();
   gate->Init(500.f, 1000.f, false);
   gate->SetName("Gate1");
   table->AddPart(gate);
   gate->Release();
   gate->m_d.m_zOffset = 30.f;
   gate->m_d.m_length = 100.f;
   gate->m_d.m_type = GateWireW;
   gate->m_d.m_heightScale = 100.f * Gate::GetReferenceHeight(GateWireW);
   const float reference = PhysicsProfileMigration::GateClearanceHeight(*gate);
   CHECK(reference == ceilf((2.f * (float)PHYS_SKIN + Gate::kBracketBelowAxle * 100.f + PhysicsProfileMigration::kGateBracketClearance) * 10.f) / 10.f);
   for (const GateType type : { GateWireRectangle, GateLongPlate, GatePlate })
   {
      CAPTURE(static_cast<int>(type));
      gate->m_d.m_type = type;
      CHECK(PhysicsProfileMigration::GateClearanceHeight(*gate) == reference);
   }
   gate->m_d.m_type = GateWireW;
   gate->m_d.m_heightScale = 60.f;
   CHECK(PhysicsProfileMigration::GateClearanceHeight(*gate) == reference);
   table->Release();
}

TEST_CASE("PhysicsProfileMigration: gates raised so that their bracket plates clear the ball")
{
   PinTable *const table = CreateTestTable();
   const auto addGate = [table](const char *name, const float height, const bool visible)
   {
      Gate *const gate = Gate::COMCreate();
      gate->Init(500.f, 1000.f, false);
      gate->SetName(name);
      table->AddPart(gate);
      gate->Release();
      gate->m_d.m_type = GateWireW;
      gate->m_d.m_zOffset = height;
      gate->m_d.m_length = 100.f;
      gate->m_d.m_heightScale = 100.f * Gate::GetReferenceHeight(GateWireW);
      gate->m_d.m_showBracket = true;
      gate->m_d.m_visible = visible;
      return gate;
   };
   Gate *const lane = addGate("LaneGate", 50.f, true); // Former default mounting: plates from 45 to 58.8, into the ball (0..50)
   addGate("HighGate", 60.f, true); // Plates from 55: clear
   Gate *const invisible = addGate("Invisible", 50.f, false); // No bracket collider now, but once made visible

   PhysicsProfileMigration migration = PhysicsProfileMigration::Analyze(*table);
   REQUIRE(migration.gates.size() == 2);
   CHECK(migration.gates[0].gate == lane);
   CHECK(migration.gates[0].bracketCollides);
   CHECK(migration.gates[0].raisedHeight == doctest::Approx(56.f)); // Ball 50 + plates 5 below the axle + 1 clearance
   CHECK(migration.gates[1].gate == invisible);
   CHECK(!migration.gates[1].bracketCollides);
   CHECK(migration.raiseGates); // On by default

   PinUndo undo(table);
   migration.raiseGates = false;
   undo.BeginUndo();
   migration.Apply(*table, undo);
   undo.EndUndo();
   CHECK(lane->m_d.m_zOffset == 50.f);

   migration.raiseGates = true;
   undo.BeginUndo();
   migration.Apply(*table, undo);
   undo.EndUndo();
   CHECK(lane->m_d.m_zOffset == 56.f);
   CHECK(invisible->m_d.m_zOffset == 56.f);
   CHECK(PhysicsProfileMigration::Analyze(*table).gates.empty()); // Converted: nothing left to raise

   // Table audit of a 10.9 table: flags the visible gates with colliding plates only, its fix raises the gate
   lane->m_d.m_zOffset = 50.f;
   invisible->m_d.m_zOffset = 50.f;
   REQUIRE(table->m_physicProfile == PhysicProfile::V10_9);
   TableAudit audit = TableAudit::Run(*table);
   const auto findGate = [&audit](const Gate *gate) { return std::ranges::find_if(audit.items, [gate](const TableAuditItem &item) { return item.part == gate && item.fix; }); };
   CHECK(findGate(invisible) == audit.items.end());
   const auto item = findGate(lane);
   REQUIRE(item != audit.items.end());
   CHECK(item->fixLabel == "Raise gate to 56.0");
   undo.BeginUndo();
   item->fix(*table, undo);
   undo.EndUndo();
   CHECK(lane->m_d.m_zOffset == 56.f);
   table->m_physicProfile = PhysicProfile::V10_8;
   lane->m_d.m_zOffset = 50.f;
   audit = TableAudit::Run(*table);
   CHECK(findGate(lane) == audit.items.end()); // 10.8 tables: not flagged
   table->Release();
}
