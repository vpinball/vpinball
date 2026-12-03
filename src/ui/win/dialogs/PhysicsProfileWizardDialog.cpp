// license:GPLv3+

#include "core/stdafx.h"
#include "PhysicsProfileWizardDialog.h"

#include "core/pinundo.h"
#include "parts/pintable.h"
#include "ui/win/PinTableWnd.h"

namespace
{
   using Migration = PhysicsProfileMigration;

   // Button row (dialog units, see IDD_PHYSICS_PROFILE_WIZARD): Copy Report on the left, < Back, Next >, Cancel on the right
   constexpr int kButtonY = 235, kButtonWidth = 50, kButtonHeight = 14, kBackX = 215, kNextX = 269, kCancelX = 323;

   // Edit controls need CR/LF line breaks
   string ToEditText(const string &text)
   {
      string out;
      out.reserve(text.size() + text.size() / 32);
      for (const char c : text)
      {
         if (c == '\n')
            out += '\r';
         out += c;
      }
      return out;
   }

   void CopyToClipboard(const HWND owner, const string &text)
   {
      const wstring wide = MakeWString(ToEditText(text));
      if (!OpenClipboard(owner))
         return;
      EmptyClipboard();
      if (const HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (wide.size() + 1) * sizeof(wchar_t)); mem != nullptr)
      {
         memcpy(GlobalLock(mem), wide.c_str(), (wide.size() + 1) * sizeof(wchar_t));
         GlobalUnlock(mem);
         if (SetClipboardData(CF_UNICODETEXT, mem) == nullptr)
            GlobalFree(mem);
      }
      CloseClipboard();
   }
}

PhysicsProfileWizardDialog::PhysicsProfileWizardDialog(PinTable *table)
   : CDialog(IDD_PHYSICS_PROFILE_WIZARD)
   , m_table(table)
{
}

BOOL PhysicsProfileWizardDialog::OnInitDialog()
{
   AttachItem(IDC_PPW_TITLE, m_title);
   AttachItem(IDC_PPW_TEXT, m_text);
   AttachItem(IDC_PPW_MODE_LEGACY, m_modeLegacy);
   AttachItem(IDC_PPW_MODE_SWING, m_modeSwing);
   AttachItem(IDC_PPW_MODE_NONE, m_modeNone);
   AttachItem(IDC_PPW_RUBBER_CHECK, m_rubberCheck);
   AttachItem(IDC_PPW_GATE_CHECK, m_gateCheck);
   AttachItem(IDC_PPW_BACK, m_back);
   AttachItem(IDC_PPW_NEXT, m_next);
   AttachItem(IDC_PPW_COPY, m_copy);
   AttachItem(IDCANCEL, m_cancel);
   m_modeLegacy.SetWindowText(PhysicsProfileMigration::GetFlipperModeLabel(PhysicsProfileMigration::FlipperMode::KeepLegacy).c_str());
   m_modeSwing.SetWindowText(PhysicsProfileMigration::GetFlipperModeLabel(PhysicsProfileMigration::FlipperMode::KeepSwing).c_str());
   m_modeNone.SetWindowText(PhysicsProfileMigration::GetFlipperModeLabel(PhysicsProfileMigration::FlipperMode::None).c_str());
   SetWindowText(Migration::kWindowTitle);
   m_migration = Migration::Analyze(*m_table);
   ShowStep();
   GotoDlgCtrl(m_next); // Not the text: it would open with its content selected
   return FALSE;
}

void PhysicsProfileWizardDialog::PlaceButton(CButton &button, const int x)
{
   CRect rc(x, kButtonY, x + kButtonWidth, kButtonY + kButtonHeight);
   ::MapDialogRect(GetHwnd(), &rc);
   button.SetWindowPos(HWND_TOP, rc, SWP_NOZORDER | SWP_NOACTIVATE);
}

void PhysicsProfileWizardDialog::SetText(const string &text) { m_text.SetWindowText(ToEditText(text).c_str()); }

void PhysicsProfileWizardDialog::ShowStep()
{
   m_title.SetWindowText(Migration::GetStepHeader(m_step).c_str());
   const bool flippers = m_step == Migration::StepFlippers;
   const bool rubbers = m_step == Migration::StepRubbers;
   const bool gates = m_step == Migration::StepGates;
   m_modeLegacy.ShowWindow(flippers ? SW_SHOW : SW_HIDE);
   m_modeSwing.ShowWindow(flippers ? SW_SHOW : SW_HIDE);
   m_modeNone.ShowWindow(flippers ? SW_SHOW : SW_HIDE);
   m_rubberCheck.ShowWindow(rubbers ? SW_SHOW : SW_HIDE);
   m_gateCheck.ShowWindow(gates ? SW_SHOW : SW_HIDE);
   m_modeLegacy.SetCheck(m_migration.flipperMode == PhysicsProfileMigration::FlipperMode::KeepLegacy ? BST_CHECKED : BST_UNCHECKED);
   m_modeSwing.SetCheck(m_migration.flipperMode == PhysicsProfileMigration::FlipperMode::KeepSwing ? BST_CHECKED : BST_UNCHECKED);
   m_modeNone.SetCheck(m_migration.flipperMode == PhysicsProfileMigration::FlipperMode::None ? BST_CHECKED : BST_UNCHECKED);
   m_rubberCheck.SetCheck(m_migration.compensateRubberFriction ? BST_CHECKED : BST_UNCHECKED);
   m_gateCheck.SetCheck(m_migration.raiseGates ? BST_CHECKED : BST_UNCHECKED);

   // The text fills the space below the options of the step
   CRect rc(7, flippers ? 58 : (rubbers || gates) ? 36 : 22, 373, 230);
   ::MapDialogRect(GetHwnd(), &rc);
   m_text.SetWindowPos(HWND_TOP, rc, SWP_NOZORDER | SWP_NOACTIVATE);

   switch (m_step)
   {
   case Migration::StepIntro: SetText(Migration::GetIntroText()); break;
   case Migration::StepFlippers:
      SetText(PhysicsProfileMigration::GetFlipperModeText(m_migration.flipperMode) + "\n\nPlanned changes:\n" + m_migration.GetFlipperPlanText());
      break;
   case Migration::StepRubbers:
      SetText(PhysicsProfileMigration::GetRubberText() + (m_migration.compensateRubberFriction ? "\n\nPlanned changes:\n" : "\n\nRubbers concerned (not changed):\n")
         + m_migration.GetRubberPlanText());
      break;
   case Migration::StepGates:
      SetText(PhysicsProfileMigration::GetGateText() + (m_migration.raiseGates ? "\n\nPlanned changes:\n" : "\n\nGates concerned (not changed):\n")
         + m_migration.GetGatePlanText());
      break;
   case Migration::StepFindings:
   {
      string text;
      if (m_migration.findings.empty())
         text = "No part or script line needs a manual check.";
      else
      {
         text = "These parts and script lines behave differently under 10.9 and have no automatic conversion. The list is also part of the report on the last page.\n";
         for (const TableAuditItem &item : m_migration.findings)
            text += (item.severity == TableAuditItem::Severity::Warning ? "\nWarning: " : "\nInfo: ") + item.summary + '\n' + item.details + '\n';
      }
      SetText(text);
      break;
   }
   case Migration::StepReview: SetText(m_migration.GetSummaryText() + "\n\n'Apply' makes these changes and selects the 10.9 profile, as one undo step."); break;
   default: SetText(Migration::GetDoneText()); break;
   }

   // Result page: Copy Report and Close only (the conversion is applied, no way back)
   const bool done = m_step == Migration::StepDone;
   m_back.ShowWindow(done ? SW_HIDE : SW_SHOW);
   m_back.EnableWindow(m_step != Migration::StepIntro);
   m_cancel.ShowWindow(done ? SW_HIDE : SW_SHOW);
   m_copy.ShowWindow(done ? SW_SHOW : SW_HIDE);
   m_next.SetWindowText(m_step == Migration::StepReview ? "&Apply" : done ? "&Close" : "&Next >");
   PlaceButton(m_next, done ? kCancelX : kNextX);

   // Keyboard focus never stays on a hidden or disabled control
   if (const HWND focus = ::GetFocus(); focus == nullptr || !::IsWindowVisible(focus) || !::IsWindowEnabled(focus))
      GotoDlgCtrl(m_next);
}

void PhysicsProfileWizardDialog::Apply()
{
   PinTableWnd *const editor = static_cast<PinTableWnd *>(m_table->m_tableEditor);
   editor->BeginUndo();
   m_migration.Apply(*m_table, editor->GetUndo());
   editor->GetUndo().SetLabel(Migration::kUndoLabel);
   editor->EndUndo();
   m_table->SetDirtyDraw();
   m_report = m_migration.FormatReport();
   m_applied = true;
}

BOOL PhysicsProfileWizardDialog::OnCommand(WPARAM wParam, LPARAM lParam)
{
   UNREFERENCED_PARAMETER(lParam);
   if (HIWORD(wParam) != BN_CLICKED)
      return FALSE;
   switch (LOWORD(wParam))
   {
   case IDC_PPW_MODE_LEGACY:
   case IDC_PPW_MODE_SWING:
   case IDC_PPW_MODE_NONE:
      m_migration.flipperMode = LOWORD(wParam) == IDC_PPW_MODE_LEGACY ? PhysicsProfileMigration::FlipperMode::KeepLegacy
         : LOWORD(wParam) == IDC_PPW_MODE_SWING                       ? PhysicsProfileMigration::FlipperMode::KeepSwing
                                                                      : PhysicsProfileMigration::FlipperMode::None;
      ShowStep();
      return TRUE;
   case IDC_PPW_RUBBER_CHECK:
      m_migration.compensateRubberFriction = m_rubberCheck.GetCheck() == BST_CHECKED;
      ShowStep();
      return TRUE;
   case IDC_PPW_GATE_CHECK:
      m_migration.raiseGates = m_gateCheck.GetCheck() == BST_CHECKED;
      ShowStep();
      return TRUE;
   case IDC_PPW_BACK:
      if (m_step > Migration::StepIntro && m_step < Migration::StepDone)
         m_step--;
      ShowStep();
      return TRUE;
   case IDC_PPW_NEXT: OnOK(); return TRUE;
   case IDC_PPW_COPY: CopyToClipboard(GetHwnd(), m_report); return TRUE;
   default: return FALSE;
   }
}

void PhysicsProfileWizardDialog::OnOK()
{
   // Next, Apply on the review step, Close once applied (also Enter)
   if (m_step == Migration::StepDone)
   {
      CDialog::OnOK();
      return;
   }
   if (m_step == Migration::StepReview)
      Apply();
   m_step++;
   ShowStep();
}
