// license:GPLv3+

#pragma once

#include "core/PhysicsProfileMigration.h"

namespace VPX::EditorUI
{

class EditorUI;

// Wizard opened when the physics profile changes from 10.8 to 10.9 (see PhysicsProfileMigration): conversion options, findings
// to check by hand, then conversion + profile change as one undo step. 10.9 to 10.8 only asks for confirmation (ShowDowngradeWarning).
class PhysicsProfileWizard
{
public:
   explicit PhysicsProfileWizard(EditorUI &editor);

   void Show(); // Analyzes the edited table and opens the wizard on its first step (only focuses it when already open)
   void ShowDowngradeWarning();
   void Close();
   bool IsVisible() const { return m_visible; }
   void Render(); // Every frame while the editor UI runs
   void OnTableSwitch(); // The edited table changed: the wizard is closed (its analysis references the previous table)

private:
   void Analyze(); // Keeps the selected options
   void RenderStep();
   void RenderFindings();
   void SelectFinding(int index);
   void Apply();
   void RenderDowngradeWarning();

   EditorUI &m_editor;
   bool m_visible = false;
   bool m_openDowngradePopup = false;
   bool m_focusRequested = false;
   int m_step = PhysicsProfileMigration::StepIntro;
   int m_selected = -1;
   bool m_scrollToSelected = false;
   uint64_t m_analysisUndoId = 0; // PinUndo::TopRecordId() at analysis time: the part handles are stale once it changes
   PhysicsProfileMigration m_migration;
   string m_report; // Kept after Apply (the parts may change afterwards)
};

}
