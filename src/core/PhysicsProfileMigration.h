// license:GPLv3+

#pragma once

#include "core/TableAudit.h"

class Flipper;
class PinTable;
class PinUndo;
class Rubber;

// 10.8 to 10.9 physics profile conversion (see physconst.h, changelog): table analysis, automatic conversions keeping the 10.8
// behavior where an exact (or close) one exists, and findings to check by hand. UI independent model of the Win32/Live wizards.
class PhysicsProfileMigration final
{
public:
   enum class FlipperMode
   {
      KeepLegacy, // Mass / k: swing and ball response identical to 10.8 (same moment of inertia)
      KeepSwing, // Strength * k: swing identical to 10.8, ball response from the real flipper shape
      None // Full 10.9 flipper: faster swing for tapered flippers, real shape response
   };

   struct FlipperChange
   {
      Flipper *flipper;
      float inertiaRatio; // k = shape inertia / rod inertia (10.9 / 10.8)
      bool overridden; // Uses a global physics set (not stored in the table): not converted
   };

   struct RubberChange
   {
      Rubber *rubber;
      float elasticity;
      float friction; // Current friction (part override or material)
      bool fromMaterial; // Uses its physics material: the conversion gives the part its own copy of the values
   };

   // Wizard steps (both editors). StepDone is the result page after 'Apply', not counted as a step
   enum WizardStep
   {
      StepIntro,
      StepFlippers,
      StepRubbers,
      StepFindings,
      StepReview,
      StepDone
   };
   static constexpr const char *kWindowTitle = "Physics Profile Conversion 10.8 to 10.9";
   static constexpr const char *kUndoLabel = "Physics profile conversion 10.8 to 10.9"; // Also the report heading
   static constexpr const char *kDowngradeTitle = "Physics Profile 10.9 to 10.8";
   static constexpr const char *kDowngradeUndoLabel = "Physics profile 10.9 to 10.8";
   static const char *GetStepTitle(int step);
   static string GetStepHeader(int step); // "Step 2 of 5: Flippers", the result page only its title

   // Rubbers with at least this elasticity are offered the wall friction compensation
   static constexpr float kRubberMinElasticity = 0.5f;

   static PhysicsProfileMigration Analyze(PinTable &table);

   // Options (wizard defaults)
   FlipperMode flipperMode = FlipperMode::KeepLegacy;
   bool compensateRubberFriction = false;

   vector<FlipperChange> flippers;
   vector<RubberChange> rubbers;
   vector<TableAuditItem> findings; // Parts and script lines to check by hand (no fix action)

   // Applies the selected conversions and selects the 10.9 profile. Call inside a PinUndo Begin/End scope.
   void Apply(PinTable &table, PinUndo &undo) const;

   // Flipper.Mass (KeepLegacy) or Flipper.Strength (KeepSwing) values after the conversion
   static float ConvertedMass(const Flipper &flipper, float inertiaRatio);
   static float ConvertedStrength(const Flipper &flipper, float inertiaRatio);
   static float ConvertedRubberFriction(const RubberChange &rubber) { return rubber.friction / (1.f + rubber.elasticity); }
   // k = 3 * shape inertia / length^2, for the flipper geometry as built by Flipper::PhysicSetup (at its maximum length)
   static float FlipperInertiaRatio(const Flipper &flipper);

   // Wizard page texts
   static string GetIntroText();
   static string GetFlipperModeText(FlipperMode mode); // Option description with its trade-offs
   static string GetFlipperModeLabel(FlipperMode mode);
   static string GetRubberText();
   static string GetRetestText(); // What to re-test after the conversion (no automatic compensation exists)
   static string GetDoneText(); // Result page: the table uses 10.9, followed by the re-test list
   static string GetDowngradeWarning(); // 10.9 to 10.8
   string GetFlipperPlanText() const; // Per flipper: planned change for the selected mode
   string GetRubberPlanText() const;
   string GetSummaryText() const; // All changes Apply will do
   string FormatReport() const; // Summary, findings and re-test list (for the clipboard)
};
