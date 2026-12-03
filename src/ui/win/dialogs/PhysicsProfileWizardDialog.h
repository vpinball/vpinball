// license:GPLv3+

#pragma once

#include "core/PhysicsProfileMigration.h"
#include "ui/win/resource.h"
#include <wxx_dialog.h>
#include <wxx_stdcontrols.h>

class PinTable;

// Wizard opened when the physics profile changes from 10.8 to 10.9 (see PhysicsProfileMigration): conversion options, findings
// to check by hand, then conversion + profile change as one undo step. Live editor counterpart: VPX::EditorUI::PhysicsProfileWizard
class PhysicsProfileWizardDialog final : public CDialog
{
public:
   explicit PhysicsProfileWizardDialog(PinTable *table);
   ~PhysicsProfileWizardDialog() override = default;

   bool IsApplied() const { return m_applied; }

protected:
   BOOL OnInitDialog() override;
   BOOL OnCommand(WPARAM wParam, LPARAM lParam) override;
   void OnOK() override;

private:
   void ShowStep();
   void PlaceButton(CButton &button, int x); // At x (dialog units) on the button row
   void SetText(const string &text);
   void Apply();

   PinTable *const m_table;
   PhysicsProfileMigration m_migration;
   int m_step = PhysicsProfileMigration::StepIntro;
   bool m_applied = false;
   string m_report;

   CStatic m_title;
   CEdit m_text;
   CButton m_modeLegacy;
   CButton m_modeSwing;
   CButton m_modeNone;
   CButton m_rubberCheck;
   CButton m_gateCheck;
   CButton m_back;
   CButton m_next;
   CButton m_copy;
   CButton m_cancel;
};
