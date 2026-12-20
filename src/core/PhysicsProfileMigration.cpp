// license:GPLv3+

#include "core/stdafx.h"
#include "core/PhysicsProfileMigration.h"

#include "core/pinundo.h"
#include "parts/flipper.h"
#include "parts/gate.h"
#include "parts/kicker.h"
#include "parts/Material.h"
#include "parts/pintable.h"
#include "parts/rubber.h"
#include "parts/spinner.h"
#include "physics/collideex.h"
#include "physics/hitflipper.h"

#include <regex>
#include <sstream>

namespace
{
   string Fmt(const char *format, ...)
   {
      char buffer[1024];
      va_list args;
      va_start(args, format);
      vsnprintf(buffer, sizeof(buffer), format, args);
      va_end(args);
      return buffer;
   }

   // Default ball, assumed by the height checks (other sizes come from the script)
   constexpr float kBallRadius = (float)PHYS_SKIN;

   bool IsFlipperOverridden(const Flipper &flipper)
   {
      return flipper.m_d.m_OverridePhysics != 0 || (flipper.m_ptable->m_overridePhysicsFlipper && flipper.m_ptable->m_overridePhysics != 0);
   }

   TableAuditItem &AddFinding(vector<TableAuditItem> &findings, TableAuditItem::Severity severity, const string &summary, const string &details)
   {
      TableAuditItem &item = findings.emplace_back();
      item.severity = severity;
      item.summary = summary;
      item.details = details;
      return item;
   }

   void AnalyzeGate(PinTable &table, Gate &gate, vector<TableAuditItem> &findings, vector<PhysicsProfileMigration::GateChange> &gates)
   {
      const float surface = table.GetSurfaceHeight(gate.m_d.m_szSurface, gate.m_d.m_vCenter.x, gate.m_d.m_vCenter.y);
      float halfSpan, depth, halfThick;
      HitGate::GetLaminaShape(gate.m_d.m_type, halfSpan, depth, halfThick);
      const float length = gate.m_d.m_length;
      const float heightScale = gate.m_d.m_heightScale;
      const float pivotZ = surface + gate.m_d.m_zOffset;
      const float angleMin = min(gate.m_d.m_angleMin, gate.m_d.m_angleMax);
      const float angleMax = max(gate.m_d.m_angleMin, gate.m_d.m_angleMax);
      const float restBottom = pivotZ - heightScale * cosf(angleMin) - halfThick * length; // Lowest point of the resting wire/plate
      const string name = gate.GetName();

      // Also invisible gates and gates without a shown bracket: their plates collide once shown
      if (const float raised = PhysicsProfileMigration::GateClearanceHeight(gate); raised > 0.f)
         gates.push_back({ &gate, gate.m_d.m_zOffset, raised, gate.m_d.m_showBracket && gate.m_d.m_visible });

      if (restBottom >= surface + 2.f * kBallRadius)
      {
         TableAuditItem &item = AddFinding(findings, TableAuditItem::Severity::Warning, "Gate '" + name + "' is mounted above the ball: balls now pass below it",
            Fmt("The lowest point of its resting wire/plate is %.1f VPU above its surface, higher than a ball (%.0f VPU). 10.9 uses the actual wire/plate height, "
                "so balls pass below it without touching it or firing its Hit event. 10.8 used a fixed window from the surface up to the ball height: "
                "%s. Lower the gate (Z Offset) if balls must still hit it.",
               restBottom - surface, 2.f * kBallRadius, gate.m_d.m_twoWay ? "such balls fired its Hit event" : "such balls were blocked by its closed side or fired its Hit event"));
         item.part = &gate;
      }
      else
      {
         // The wire/plate end at the open limit must clear the ball top. From 90 degrees on it lies flat (or rises) over the ball:
         // a touch only presses the ball onto the surface, it passes (also with the axle well below the ball top, e.g. a gate at
         // the former default height: axle at 50, wire bottom at 49.4)
         const float limitBottom = pivotZ - heightScale * cosf(angleMax) - halfThick * length;
         if (angleMax < (float)(M_PI / 2.0) - ANGTORAD(0.5f) && limitBottom < surface + 2.f * kBallRadius)
         {
            TableAuditItem &item = AddFinding(findings, TableAuditItem::Severity::Warning, "Gate '" + name + "': its angle limit keeps the wire/plate from clearing the ball",
               Fmt("At its maximum angle (%.0f degrees) the end of the wire/plate is %.1f VPU above its surface, lower than the top of a ball (%.0f VPU). "
                   "10.8 let the ball pass through the wire/plate pushed against its limit, 10.9 stops it there: the ball wedges under the end of the "
                   "wire/plate or rebounds only slightly, using the gate's own Elasticity (%.2f), Friction (%.2f) and Scatter (%.1f degrees), which 10.8 did not use there. "
                   "Raise the maximum angle (90 degrees lets the ball pass) if balls must pass.",
                  RADTOANG(angleMax), limitBottom - surface, 2.f * kBallRadius, gate.m_d.m_elasticity, gate.m_d.m_friction, gate.m_d.m_scatter));
            item.part = &gate;
         }
      }
      if (gate.m_d.m_showBracket && !gate.m_d.m_visible)
      {
         TableAuditItem &item = AddFinding(findings, TableAuditItem::Severity::Warning, "Gate '" + name + "' is invisible: it loses its bracket posts",
            "10.8 had a thin post at each end of the axis (from the surface to the axle) for gates with 'Show Bracket'. 10.9 models the bracket side plates "
            "of visible gates only: invisible gates (often used as one-way logic) have no bracket collider. A ball can now pass beside the wire where a post "
            "stopped it: add a wall or post there if the lane relied on it.");
         item.part = &gate;
      }
   }

   void AnalyzeSpinner(PinTable &table, Spinner &spinner, vector<TableAuditItem> &findings)
   {
      const float surface = table.GetSurfaceHeight(spinner.m_d.m_szSurface, spinner.m_d.m_vCenter.x, spinner.m_d.m_vCenter.y);
      // Plate extent below the axle and half thickness, as HitSpinner (units of the spinner length)
      const float restBottom = surface + spinner.m_d.m_height - (0.2813f + 0.0275f) * spinner.m_d.m_length;
      if (restBottom >= surface + 2.f * kBallRadius)
      {
         TableAuditItem &item = AddFinding(findings, TableAuditItem::Severity::Warning, "Spinner '" + spinner.GetName() + "' is mounted above the ball: balls now pass below it",
            Fmt("The lowest point of its resting plate is %.1f VPU above its surface, higher than a ball (%.0f VPU). 10.9 uses the actual plate height, so balls "
                "pass below it; 10.8 used a fixed window from the surface up to the ball height, so such balls hit its axis. Lower the spinner (Height) if balls must still hit it.",
               restBottom - surface, 2.f * kBallRadius));
         item.part = &spinner;
      }
   }

   void AnalyzeKicker(PinTable &table, Kicker &kicker, vector<TableAuditItem> &findings)
   {
      if (kicker.m_d.m_legacyMode || !kicker.m_d.m_enabled || kicker.m_d.m_hitAccuracy >= 1.f)
         return;
      const float surface = table.GetSurfaceHeight(kicker.m_d.m_szSurface, kicker.m_d.m_vCenter.x, kicker.m_d.m_vCenter.y);
      if (surface == 0.f)
         return; // Same capture height under both profiles
      const float before = (surface + kBallRadius) * kicker.m_d.m_hitAccuracy;
      const float after = surface + kBallRadius * kicker.m_d.m_hitAccuracy;
      TableAuditItem &item = surface > 0.f
         ? AddFinding(findings, TableAuditItem::Severity::Warning, "Kicker '" + kicker.GetName() + "' on a raised surface now captures slow balls",
              Fmt("10.8 scaled the surface height with the Hit Accuracy (%.2f): the capture height was %.1f VPU, %s the kicker surface (%.1f VPU), so slow balls "
                  "often circled in the kicker without being captured. 10.9 captures them below %.1f VPU. Re-check its Hit Accuracy, and remove script workarounds "
                  "for missed captures (timers, helper triggers).",
                 kicker.m_d.m_hitAccuracy, before, before < surface ? "below" : "near", surface, after))
         : AddFinding(findings, TableAuditItem::Severity::Warning, "Kicker '" + kicker.GetName() + "' below the playfield captures balls later",
              Fmt("10.8 scaled the surface height with the Hit Accuracy (%.2f): the capture height was %.1f VPU, %s. 10.9 captures balls below %.1f VPU, "
                  "once they sank into the kicker as on the playfield. Re-check its Hit Accuracy.",
                 kicker.m_d.m_hitAccuracy, before, before >= surface + kBallRadius ? "above a ball resting on its surface: balls were captured on contact" : "higher than on the playfield",
                 after));
      item.part = &kicker;
   }

   // VBScript line without its comment (a quote outside of a string literal)
   string StripComment(const string &line)
   {
      bool inString = false;
      for (size_t i = 0; i < line.size(); i++)
      {
         if (line[i] == '"')
            inString = !inString;
         else if (line[i] == '\'' && !inString)
            return line.substr(0, i);
      }
      return line;
   }

   void AnalyzeScript(PinTable &table, const vector<PhysicsProfileMigration::FlipperChange> &flippers, vector<TableAuditItem> &findings)
   {
      // Assignments at statement start (also after ':', a single line If's Then/Else, and in With blocks): object[.member][(index)].property = value
      static const std::regex assignment(R"((?:^|:|\bthen\b|\belse\b)\s*(?:set\s+)?([a-z_][\w]*(?:\([^)]*\))?(?:\.[a-z_]\w*(?:\([^)]*\))?)*)?\.(mass|strength|twoway|hitaccuracy)\s*=[^=])",
         std::regex::icase | std::regex::optimize);
      std::istringstream stream(table.m_script_text);
      string line;
      int lineNumber = 0;
      bool nFozzyReported = false, jpReported = false;
      while (std::getline(stream, line))
      {
         lineNumber++;
         const string code = lowerCase(StripComment(line));
         if (!nFozzyReported
            && (code.find("class flipperpolarity") != string::npos || code.find("flippertricks") != string::npos || code.find("class dampener") != string::npos
               || code.find("cortracker") != string::npos))
         {
            nFozzyReported = true;
            TableAuditItem &item = AddFinding(findings, TableAuditItem::Severity::Info, "Script physics routines (nFozzy/Roth) tuned on 10.8",
               "The script contains physics routines (flipper polarity/tricks, rubber dampeners, CoR tracking) tuned on the 10.8 collision results. With "
               "'Keep the 10.8 flipper' their flipper part should still fit; with the other flipper options, re-tune them. The rubber dampeners act on the "
               "collision results, which change with the rubber friction compensation.");
            item.scriptLine = lineNumber;
         }
         // JP's VPX Physics: flipper EOS timer and ball speed cap (in his rolling sound timer)
         if (!jpReported
            && (code.find("fullstrokeeos_torque") != string::npos || code.find("livestrokeeos_torque") != string::npos || code.find("speedfactorx") != string::npos))
         {
            jpReported = true;
            TableAuditItem &item = AddFinding(findings, TableAuditItem::Severity::Info, "Script physics routines (JP) tuned on 10.8",
               "The script contains JP's physics routines (flipper EOS torque switched while held, ball speed cap) tuned on 10.8. With 'Keep the 10.8 "
               "flipper' they should still fit; with the other flipper options, re-check holding the ball and catches. The speed cap still limits the "
               "fastest balls under 10.9.");
            item.scriptLine = lineNumber;
         }
         if (code.size() > 4096)
            continue; // Embedded data: std::regex recurses per character (stack)
         try
         {
            for (std::sregex_iterator it(code.begin(), code.end(), assignment), end; it != end; ++it)
            {
               string object = (*it)[1].str();
               if (const size_t paren = object.find('('); paren != string::npos)
                  object.resize(paren);
               if (const size_t dot = object.rfind('.'); dot != string::npos)
                  object = object.substr(dot + 1);
               const string property = (*it)[2].str();
               const auto flipper = std::ranges::find_if(flippers, [&object](const PhysicsProfileMigration::FlipperChange &f) { return lowerCase(f.flipper->GetName()) == object; });
               const bool isFlipper = flipper != flippers.end();
               TableAuditItem *item = nullptr;
               if (property == "mass" && isFlipper)
                  item = &AddFinding(findings, TableAuditItem::Severity::Warning, "Script sets " + flipper->flipper->GetName() + ".Mass (line " + std::to_string(lineNumber) + ')',
                     Fmt("With 'Keep the 10.8 flipper', divide the value by k = %.3f, as the wizard does for the editor value, or the flipper swings and responds "
                         "differently from 10.8.", flipper->inertiaRatio));
               else if (property == "mass")
                  item = &AddFinding(findings, TableAuditItem::Severity::Info, "Script sets a Mass (line " + std::to_string(lineNumber) + ')',
                     "For a ball: 10.8 handled a non-default ball mass wrongly in contacts (heavy/light balls rested and rolled differently), 10.9 fixed it: script "
                     "code compensating for it may be obsolete. For a flipper (e.g. through an array): with 'Keep the 10.8 flipper', divide the value by the "
                     "flipper's k, see the flipper page.");
               else if (property == "strength" && isFlipper)
                  item = &AddFinding(findings, TableAuditItem::Severity::Info, "Script sets " + flipper->flipper->GetName() + ".Strength (line " + std::to_string(lineNumber) + ')',
                     Fmt("With 'Keep the 10.8 swing only', multiply the value by k = %.3f, as the wizard does for the editor value. No change is needed with 'Keep the 10.8 flipper'.",
                        flipper->inertiaRatio));
               else if (property == "strength")
                  item = &AddFinding(findings, TableAuditItem::Severity::Info, "Script sets a Strength (line " + std::to_string(lineNumber) + ')',
                     "For a flipper (e.g. through an array or a variable): with 'Keep the 10.8 swing only', multiply the value by the flipper's k, see the "
                     "flipper page. No change is needed with 'Keep the 10.8 flipper', nor for other objects (e.g. a plunger).");
               else if (property == "twoway")
                  item = &AddFinding(findings, TableAuditItem::Severity::Info, "Script sets a gate TwoWay (line " + std::to_string(lineNumber) + ')',
                     "10.8 only changed the side firing the Hit event. 10.9 also opens/closes the closed side of a one-way gate (when it is collidable).");
               else if (property == "hitaccuracy")
                  item = &AddFinding(findings, TableAuditItem::Severity::Info, "Script sets a kicker HitAccuracy (line " + std::to_string(lineNumber) + ')',
                     "On a raised surface, 10.9 captures slow balls at a different height for the same Hit Accuracy (see the kicker findings).");
               if (item)
                  item->scriptLine = lineNumber;
            }
         }
         catch (const std::regex_error &)
         {
         }
      }
   }
}

float PhysicsProfileMigration::FlipperInertiaRatio(const Flipper &flipper)
{
   // Same geometry as Flipper::PhysicSetup builds (the length varies a little with the difficulty: k by less than 1%)
   const float baser = max(flipper.m_d.m_BaseRadius, 0.01f);
   const float endr = max(flipper.m_d.m_EndRadius, 0.01f);
   float flipr = flipper.m_d.m_FlipperRadiusMax;
   if (fabsf(baser - endr) >= flipr)
      flipr = fabsf(baser - endr) + 0.05f;
   return 3.f * FlipperMoverObject::ComputeInertiaShape(baser, endr, flipr) / (flipr * flipr);
}

float PhysicsProfileMigration::GateClearanceHeight(const Gate &gate)
{
   // Relative to the gate surface: bracket side plates as Gate::AddBracketColliders, resting wire/plate as HitGate
   const float length = gate.m_d.m_length;
   const float heightScale = gate.m_d.m_heightScale;
   const float verticalScale = heightScale / Gate::GetReferenceHeight(gate.m_d.m_type);
   const float bracketBottom = gate.m_d.m_zOffset - Gate::kBracketBelowAxle * verticalScale;
   const float bracketTop = gate.m_d.m_zOffset + Gate::kBracketAboveAxle * verticalScale;
   if (bracketBottom >= 2.f * kBallRadius || bracketTop <= 0.f)
      return 0.f;
   const float raised = ceilf((2.f * kBallRadius + Gate::kBracketBelowAxle * verticalScale + kGateBracketClearance) * 10.f) / 10.f;
   float halfSpan, depth, halfThick;
   HitGate::GetLaminaShape(gate.m_d.m_type, halfSpan, depth, halfThick);
   const float angleMin = min(gate.m_d.m_angleMin, gate.m_d.m_angleMax);
   const float raisedRestBottom = raised - heightScale * cosf(angleMin) - halfThick * length;
   return raisedRestBottom < 2.f * kBallRadius ? raised : 0.f;
}

float PhysicsProfileMigration::ConvertedMass(const Flipper &flipper, const float inertiaRatio)
{
   return roundf(flipper.m_d.m_mass / inertiaRatio * 10000.f) / 10000.f;
}

float PhysicsProfileMigration::ConvertedStrength(const Flipper &flipper, const float inertiaRatio)
{
   return roundf(flipper.m_d.m_strength * inertiaRatio * 10.f) / 10.f;
}

PhysicsProfileMigration PhysicsProfileMigration::Analyze(PinTable &table)
{
   PhysicsProfileMigration migration;
   for (IEditable *const part : table.GetParts())
   {
      if (part->GetReferenceSpace() != VPX::SpaceReference::Playfield)
         continue; // No physics outside of the playfield space (e.g. VR room)
      switch (part->GetItemType())
      {
      case eItemFlipper:
      {
         Flipper *const flipper = static_cast<Flipper *>(part);
         migration.flippers.push_back({ flipper, FlipperInertiaRatio(*flipper), IsFlipperOverridden(*flipper) });
         break;
      }
      case eItemRubber:
      {
         Rubber *const rubber = static_cast<Rubber *>(part);
         if (!rubber->m_d.m_collidable)
            break;
         const Material *const mat = rubber->m_d.m_overwritePhysics ? nullptr : table.GetMaterial(rubber->m_d.m_szPhysicsMaterial);
         const float elasticity = mat ? mat->m_fElasticity : rubber->m_d.m_elasticity;
         const float friction = mat ? mat->m_fFriction : rubber->m_d.m_friction;
         if (elasticity >= kRubberMinElasticity && friction > 0.f)
            migration.rubbers.push_back({ rubber, elasticity, friction, mat != nullptr });
         break;
      }
      case eItemGate: AnalyzeGate(table, *static_cast<Gate *>(part), migration.findings, migration.gates); break;
      case eItemSpinner: AnalyzeSpinner(table, *static_cast<Spinner *>(part), migration.findings); break;
      case eItemKicker: AnalyzeKicker(table, *static_cast<Kicker *>(part), migration.findings); break;
      default: break;
      }
   }

   if (table.m_overridePhysicsFlipper && table.m_overridePhysics != 0)
   {
      TableAuditItem &item = AddFinding(migration.findings, TableAuditItem::Severity::Warning, "The flippers use a global physics set: they can not be converted",
         Fmt("The table overrides the flipper physics with the global physics set %d, stored in the application settings, not in the table. Its Mass/Strength "
             "are not converted: adjust that set, or disable the override and convert the table's own flipper values.",
            table.m_overridePhysics));
      item.part = &table;
   }
   else
      for (const FlipperChange &flipper : migration.flippers)
         if (flipper.overridden)
         {
            TableAuditItem &item = AddFinding(migration.findings, TableAuditItem::Severity::Warning,
               "Flipper '" + flipper.flipper->GetName() + "' uses a global physics set: it can not be converted",
               Fmt("Its physics are overridden by the global physics set %d, stored in the application settings, not in the table. Its Mass/Strength are not "
                   "converted: adjust that set (k = %.3f), or disable the override.",
                  flipper.flipper->m_d.m_OverridePhysics, flipper.inertiaRatio));
            item.part = flipper.flipper;
         }

   AnalyzeScript(table, migration.flippers, migration.findings);
   return migration;
}

void PhysicsProfileMigration::Apply(PinTable &table, PinUndo &undo) const
{
   if (flipperMode != FlipperMode::None)
      for (const FlipperChange &change : flippers)
      {
         if (change.overridden)
            continue;
         undo.MarkForUndo(change.flipper);
         if (flipperMode == FlipperMode::KeepLegacy)
            change.flipper->m_d.m_mass = ConvertedMass(*change.flipper, change.inertiaRatio);
         else
            change.flipper->m_d.m_strength = ConvertedStrength(*change.flipper, change.inertiaRatio);
      }

   if (compensateRubberFriction)
      for (const RubberChange &change : rubbers)
      {
         Rubber *const rubber = change.rubber;
         undo.MarkForUndo(rubber);
         if (change.fromMaterial)
         {
            // Own copy of the material values: the material may be shared with unconverted parts
            const Material *const mat = table.GetMaterial(rubber->m_d.m_szPhysicsMaterial);
            rubber->m_d.m_elasticity = mat->m_fElasticity;
            rubber->m_d.m_elasticityFalloff = mat->m_fElasticityFalloff;
            rubber->m_d.m_scatter = mat->m_fScatterAngle;
            rubber->m_d.m_overwritePhysics = true;
         }
         rubber->m_d.m_friction = ConvertedRubberFriction(change);
      }

   if (raiseGates)
      for (const GateChange &change : gates)
      {
         undo.MarkForUndo(change.gate);
         change.gate->m_d.m_zOffset = change.raisedHeight;
      }

   PinTable *const pt = &table;
   const PhysicProfile before = table.m_physicProfile;
   undo.MarkForAction([pt, before]() { pt->m_physicProfile = before; },
      [pt]()
      {
         const PhysicProfile current = pt->m_physicProfile;
         return std::function<void()>([pt, current]() { pt->m_physicProfile = current; });
      });
   table.m_physicProfile = PhysicProfile::V10_9;
}

const char *PhysicsProfileMigration::GetStepTitle(const int step)
{
   switch (step)
   {
   case StepIntro: return "Introduction";
   case StepFlippers: return "Flippers";
   case StepRubbers: return "Rubbers";
   case StepGates: return "Gates";
   case StepFindings: return "Manual Checks";
   case StepReview: return "Review";
   default: return "Re-test";
   }
}

string PhysicsProfileMigration::GetStepHeader(const int step)
{
   if (step >= StepDone)
      return GetStepTitle(step);
   return Fmt("Step %d of %d: %s", step + 1, (int)StepDone, GetStepTitle(step));
}

string PhysicsProfileMigration::GetIntroText()
{
   return "The 10.9 physics profile fixes the bugs of the 10.8 physics engine listed in the changelog. Most fixes need no change to the table, but some "
          "change the behavior the table was tuned for. This wizard:\n"
          "- converts the flippers so that they behave as with 10.8 (default), or only keep their swing\n"
          "- optionally restores the 10.8 collision friction of elastic rubbers\n"
          "- raises gates whose bracket plates would catch passing balls (default)\n"
          "- lists the parts and script lines to check by hand\n"
          "- lists what to re-test after the conversion\n\n"
          "Nothing is changed before 'Apply'. The conversion is a single undo step. Cancel keeps the 10.8 profile.";
}

string PhysicsProfileMigration::GetFlipperModeLabel(const FlipperMode mode)
{
   switch (mode)
   {
   case FlipperMode::KeepLegacy: return "Keep the 10.8 flipper (recommended)";
   case FlipperMode::KeepSwing: return "Keep the 10.8 swing only";
   default: return "Use the 10.9 flipper as is";
   }
}

string PhysicsProfileMigration::GetFlipperModeText(const FlipperMode mode)
{
   switch (mode)
   {
   case FlipperMode::KeepLegacy:
      return "10.9 computes the flipper's moment of inertia from its real shape instead of a rod (k = shape inertia / rod inertia: 0.90 for the default "
             "flipper, less for thin tapered ones, more than 1 for flippers as wide at the end as at the base).\n\n"
             "This option divides each flipper's Mass by k: the moment of inertia, hence the swing and the ball response, stay identical to 10.8. "
             "Only the 10.9 flipper contact fixes apply (friction and support of a ball rolling on or resting against the flipper).\n\n"
             "Trade-off: the flipper keeps the 10.8 rod inertia instead of its real shape. Script writes to Flipper.Mass must be divided by k too "
             "(listed later); Flipper.Strength values stay valid.";
   case FlipperMode::KeepSwing:
      return "This option multiplies each flipper's Strength by k: the swing (speed, timing, coil ramp-up, end-of-stroke and return) stays identical "
             "to 10.8, while the ball response uses the real flipper shape.\n\n"
             "Trade-off: tapered flippers have less inertia than the rod model, so a hit gives the ball less speed (default flipper: up to about 7% at the "
             "tip) and the ball bounces more off a resting flipper. Script writes to Flipper.Strength must be multiplied by k too (listed later). "
             "Re-check shot speeds and the flipper elasticity.";
   default:
      return "No change: the swing and the ball response follow the real flipper shape. Tapered flippers swing faster (default flipper: about 5% "
             "shorter swing time), flippers as wide at the end as at the base slower.\n\n"
             "Trade-off: the flipper Strength and the other flipper tuning (including script physics like flipper tricks) need re-tuning.";
   }
}

string PhysicsProfileMigration::GetRubberText()
{
   return "10.9 bounds the friction of a wall collision by the whole bounce impulse (1 + elasticity times the 10.8 bound), as for flipper collisions: "
          "friction also acts during the rebound. Shallow hits on elastic, grippy parts lose more speed along them (a 10 degree hit on elasticity 0.8 / "
          "friction 0.6 keeps 0.86 instead of 0.91 of its speed), steep hits on high friction rubbers do not change.\n\n"
          "This option divides the friction of the collidable rubbers with an elasticity of at least 0.5 by (1 + elasticity), which gives the 10.8 "
          "collision friction back (exact without elasticity falloff). Rubbers using a physics material get their own copy of its values (Overwrite "
          "Physics): the material and the other parts using it do not change.\n\n"
          "Trade-off: the 10.9 bound is the physically correct one, and the lower friction also applies to balls resting or rolling against these "
          "rubbers. Walls, ramps and primitives are not changed: their material also drives the rolling and sliding on their tops and floors.";
}

string PhysicsProfileMigration::GetGateText()
{
   return Fmt("10.8 reduced the bracket of a gate ('Show Bracket') to a thin post at each end of its axis. 10.9 models the side plates holding the "
              "axle (visible gates only), down to %.0f%% of the gate length below the axle. With the axle at about the ball height (the default "
              "gate before 10.9: Height 50), the plates reach into the ball: a ball passing near an end of the gate, e.g. along an orbit wall, catches a plate "
              "with its upper half and loses much of its speed (an orbit shot may no longer make it).\n\n"
              "This option raises these gates so that their plates are %.0f VPU above the ball (Height 50 to 56 for a length of 100), including invisible "
              "gates and gates without a shown bracket: their plates would collide once made visible or given a bracket (for them, only the ball "
              "touches the wire a bit closer to its end). This also matches "
              "real gates: their axle sits above the ball, so that it passes below the swung wire (at least ball + wire radius, about 28 mm = 52 VPU), "
              "and the wire still hangs well below the ball center.\n\n"
              "Trade-off: the gate is drawn a few VPU higher. A real bracket reaches down to its mounting feet outside the lane, which is not modeled: "
              "a ball in a lane wider than the gate passes below the raised plates.",
      Gate::kBracketBelowAxle * 100.f, kGateBracketClearance);
}

string PhysicsProfileMigration::GetRetestText()
{
   return "No setting restores these 10.8 behaviors. Re-test them after the conversion:\n"
          "- Contact friction on walls: a ball pressed against a wall (orbits, curved ramp walls, wire ramp side wires, guide rails) now gets its "
          "friction (10.8: almost none). Re-test ramps and orbits that balls barely made, and lower that wall's or ramp's friction if needed.\n"
          "- Sliding friction no longer depends on the physics step: skidding balls (after a launch, a kickout or a flipper pass) start rolling sooner.\n"
          "- Flipper contacts: a ball rolling on a flipper gets its full friction (10.8: about a tenth), a ball resting on it its full support, and a "
          "ball on a swinging flipper is carried instead of bouncing off. Re-test cradles, post passes, live catches and drop catches.\n"
          "- Ball vs ball collisions: restitution 0.9 instead of 0.8, friction (spin exchange) and a fixed overlap correction. Re-test captive balls, "
          "Newton balls, ball locks and troughs.\n"
          "- The resting ball spin damping is gone: a spinning ball can roll off posts or scoop edges where 10.8 stopped it.\n"
          "- Ramp side walls are exact: re-test steep ramp sections and balls rolling below raised ramps.\n"
          "- Gates: the wire/plate is modeled (pass-through, the ball is stopped at an angle limit, the closed side of one-way gates only blocks at rest), and the "
          "side plates of the brackets replace the posts at the axis ends. Re-check lanes passing beside or near the ends of gates (gates not raised by this "
          "wizard).\n"
          "- Trigger and kicker Hit/Unhit events no longer move the ball forward: re-check script logic depending on trigger timing.\n"
          "- Without the rubber friction compensation, shallow hits on rubbers and walls lose a bit more speed.";
}

string PhysicsProfileMigration::GetDoneText()
{
   return "The table now uses the 10.9 physics profile (Undo reverts the whole conversion).\n\n" + GetRetestText();
}

string PhysicsProfileMigration::GetDowngradeWarning()
{
   return "The 10.8 profile restores the 10.8 physics, including its bugs (see the changelog). Elements tuned with the 10.9 profile need re-tweaking:\n"
          "- flippers: 10.8 uses a rod model for their inertia (a table converted with the wizard has its flipper Mass divided or Strength "
          "multiplied by k: revert it)\n"
          "- the friction of walls, rubbers, ramps and flippers (contact and collision friction)\n"
          "- gates and spinners (rigid segments, axis end posts, fixed height window; gates raised by the wizard can be lowered back), kickers on "
          "raised surfaces\n"
          "- ball vs ball collisions (restitution 0.8, no friction), and script code relying on the 10.9 behavior";
}

string PhysicsProfileMigration::GetFlipperPlanText() const
{
   if (flippers.empty())
      return "The table has no flipper.";
   string text;
   for (const FlipperChange &change : flippers)
   {
      const Flipper &f = *change.flipper;
      text += Fmt("%s (base %.1f, end %.1f, length %.1f): k = %.3f, ", f.GetName().c_str(), f.m_d.m_BaseRadius, f.m_d.m_EndRadius, f.m_d.m_FlipperRadiusMax, change.inertiaRatio);
      if (change.overridden)
         text += "uses a global physics set: not changed";
      else if (flipperMode == FlipperMode::KeepLegacy)
         text += Fmt("Mass %.4g -> %.4g", f.m_d.m_mass, ConvertedMass(f, change.inertiaRatio));
      else if (flipperMode == FlipperMode::KeepSwing)
         text += Fmt("Strength %.1f -> %.1f", f.m_d.m_strength, ConvertedStrength(f, change.inertiaRatio));
      else
         text += "not changed";
      text += '\n';
   }
   return text;
}

string PhysicsProfileMigration::GetRubberPlanText() const
{
   if (rubbers.empty())
      return "The table has no collidable rubber with an elasticity of at least 0.5.";
   string text;
   for (const RubberChange &change : rubbers)
   {
      text += Fmt("%s (elasticity %.2f%s): friction %.3f", change.rubber->GetName().c_str(), change.elasticity,
         change.fromMaterial ? (", material '" + change.rubber->m_d.m_szPhysicsMaterial + '\'').c_str() : "", change.friction);
      if (compensateRubberFriction)
         text += Fmt(" -> %.3f", ConvertedRubberFriction(change));
      text += '\n';
   }
   return text;
}

string PhysicsProfileMigration::GetGatePlanText() const
{
   if (gates.empty())
      return "No gate has bracket plates reaching into the ball.";
   string text;
   for (const GateChange &change : gates)
   {
      text += Fmt("%s (length %.1f): height %.1f", change.gate->GetName().c_str(), change.gate->m_d.m_length, change.height);
      if (raiseGates)
         text += Fmt(" -> %.1f", change.raisedHeight);
      if (!change.bracketCollides)
         text += change.gate->m_d.m_visible ? " (bracket hidden)" : " (invisible)";
      text += '\n';
   }
   return text;
}

string PhysicsProfileMigration::GetSummaryText() const
{
   int converted = 0;
   for (const FlipperChange &change : flippers)
      converted += change.overridden ? 0 : 1;
   string text = "Physics profile: 10.8 -> 10.9\n\nFlippers: " + GetFlipperModeLabel(flipperMode) + '\n';
   if (flipperMode != FlipperMode::None && converted > 0)
      text += GetFlipperPlanText();
   text += "\nRubber friction compensation: ";
   if (!compensateRubberFriction)
      text += "not applied\n";
   else if (rubbers.empty())
      text += "no rubber to convert\n";
   else
      text += "applied\n" + GetRubberPlanText();
   text += "\nGate bracket clearance: ";
   if (!raiseGates)
      text += "not applied\n";
   else if (gates.empty())
      text += "no gate to raise\n";
   else
      text += "applied\n" + GetGatePlanText();
   text += Fmt("\n%d manual check(s) (previous page).", (int)findings.size());
   return text;
}

string PhysicsProfileMigration::FormatReport() const
{
   string text = kUndoLabel + ("\n\n" + GetSummaryText()) + "\n\nManual checks:\n";
   if (findings.empty())
      text += "- nothing found\n";
   for (const TableAuditItem &item : findings)
      text += "- " + item.summary + ": " + item.details + '\n';
   return text + '\n' + GetRetestText() + '\n';
}
