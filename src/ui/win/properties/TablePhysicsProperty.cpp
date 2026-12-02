// license:GPLv3+

#include "core/stdafx.h"
#include "TablePhysicsProperty.h"

#include "parts/pintable.h"
#include "core/PhysicsProfileMigration.h"
#include "ui/win/dialogs/PhysicsProfileWizardDialog.h"
#include "ui/win/PinTableWnd.h"
#include "ui/win/resource.h"


TablePhysicsProperty::TablePhysicsProperty(const vector<IWinUIPart *> *pvsel)
   : BasePropertyDialog(IDD_PROPTABLE_PHYSICS, pvsel)
{
   assert(pvsel->size() == 1);
   assert((*pvsel)[0]->GetItemType() == eItemTable);
   m_gravityConstantEdit.SetDialog(this);
   m_playfieldFrictionEdit.SetDialog(this);
   m_playfieldElasticityEdit.SetDialog(this);
   m_playfieldElasticityFalloffEdit.SetDialog(this);
   m_playfieldScatterEdit.SetDialog(this);
   m_defaultScatterEdit.SetDialog(this);
   m_nudgeTimeEdit.SetDialog(this);
   m_physicsLoopEdit.SetDialog(this);
   m_tableWidthEdit.SetDialog(this);
   m_tableHeightEdit.SetDialog(this);
   m_bottomGlassHeightEdit.SetDialog(this);
   m_topGlassHeightEdit.SetDialog(this);
   m_minSlopeEdit.SetDialog(this);
   m_maxSlopeEdit.SetDialog(this);
   m_gameplayDifficultyEdit.SetDialog(this);
   m_overwritePhysicsSetCombo.SetDialog(this);
   m_physicProfileCombo.SetDialog(this);
   m_groundToLockbarHeightEdit.SetDialog(this);

   m_physicSetList.push_back("Disable"s);
   m_physicSetList.push_back("Set1"s);
   m_physicSetList.push_back("Set2"s);
   m_physicSetList.push_back("Set3"s);
   m_physicSetList.push_back("Set4"s);
   m_physicSetList.push_back("Set5"s);
   m_physicSetList.push_back("Set6"s);
   m_physicSetList.push_back("Set7"s);
   m_physicSetList.push_back("Set8"s);

   m_physicProfileList.push_back("10.8"s);
   m_physicProfileList.push_back("10.9"s);
}

void TablePhysicsProperty::UpdateVisuals(const int dispid /*=-1*/)
{
   PinTable *const table = (PinTable *)SelAt(0)->GetEditable();
   if (dispid == IDC_GRAVITY_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_gravityConstantEdit, table->GetGravity());
   if (dispid == IDC_PLAYFIELD_FRICTION_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_playfieldFrictionEdit, table->m_friction);
   if (dispid == IDC_PLAYFIELD_ELASTICITY_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_playfieldElasticityEdit, table->m_elasticity);
   if (dispid == IDC_PLAYFIELD_FALLOFF_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_playfieldElasticityFalloffEdit, table->m_elasticityFalloff);
   if (dispid == IDC_PLAYFIELD_SCATTER_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_playfieldScatterEdit, table->m_scatter);
   if (dispid == IDC_DEFAULT_SCATTER_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_defaultScatterEdit, table->m_defaultScatter);
   if (dispid == IDC_NUDGE_TIME_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_nudgeTimeEdit, table->m_nudgeTime);
   if (dispid == IDC_PHYSICS_MAX_LOOPS_EDIT || dispid == -1)
      PropertyDialog::SetIntTextbox(m_physicsLoopEdit, table->m_PhysicsMaxLoops);
   if (dispid == IDC_TABLE_WIDTH_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_tableWidthEdit, VPUTOINCHES(table->GetTableWidth()));
   if (dispid == IDC_TABLE_HEIGHT_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_tableHeightEdit, VPUTOINCHES(table->GetHeight()));
   if (dispid == IDC_TABLE_GLASS_BOTTOM_HEIGHT_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_bottomGlassHeightEdit, VPUTOINCHES(table->m_glassBottomHeight));
   if (dispid == IDC_TABLE_GLASS_TOP_HEIGHT_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_topGlassHeightEdit, VPUTOINCHES(table->m_glassTopHeight));
   if (dispid == IDC_TABLE_GROUND_TO_LOCKBAR_HEIGHT_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_groundToLockbarHeightEdit, VPUTOINCHES(table->m_groundToLockbarHeight));
   if (dispid == IDC_MIN_DIFFICULTY_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_minSlopeEdit, table->m_angletiltMin);
   if (dispid == IDC_MAX_DIFFICULTY_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_maxSlopeEdit, table->m_angletiltMax);
   if (dispid == IDC_GAME_DIFFICULTY_EDIT || dispid == -1)
      PropertyDialog::SetFloatTextbox(m_gameplayDifficultyEdit, table->m_difficulty * 100.f);
   if (dispid == IDC_OVERWRITE_PHYSICS_COMBO || dispid == -1)
      PropertyDialog::UpdateComboBox(m_physicSetList, m_overwritePhysicsSetCombo, m_physicSetList[table->m_overridePhysics]);
   if (dispid == IDC_PHYSIC_PROFILE_COMBO || dispid == -1)
      PropertyDialog::UpdateComboBox(m_physicProfileList, m_physicProfileCombo, m_physicProfileList[(int)table->m_physicProfile]);
   if (dispid == IDC_OVERRIDEPHYSICS_FLIPPERS || dispid == -1)
      PropertyDialog::SetCheckboxState(m_hOverwriteFlipperCheck, table->m_overridePhysicsFlipper);
}

void TablePhysicsProperty::UpdateProperties(const int dispid)
{
   PinTable *const table = (PinTable *)SelAt(0)->GetEditable();
   switch (dispid)
   {
   case IDC_GRAVITY_EDIT: CHECK_UPDATE_VALUE_SETTER(table->SetGravity, table->GetGravity, PropertyDialog::GetFloatTextbox, m_gravityConstantEdit, table); break;
   case IDC_PLAYFIELD_FRICTION_EDIT: CHECK_UPDATE_ITEM(table->m_friction, max(PropertyDialog::GetFloatTextbox(m_playfieldFrictionEdit), 0.f), table); break;
   case IDC_PLAYFIELD_ELASTICITY_EDIT: CHECK_UPDATE_ITEM(table->m_elasticity, PropertyDialog::GetFloatTextbox(m_playfieldElasticityEdit), table); break;
   case IDC_PLAYFIELD_FALLOFF_EDIT: CHECK_UPDATE_ITEM(table->m_elasticityFalloff, PropertyDialog::GetFloatTextbox(m_playfieldElasticityFalloffEdit), table); break;
   case IDC_PLAYFIELD_SCATTER_EDIT: CHECK_UPDATE_ITEM(table->m_scatter, PropertyDialog::GetFloatTextbox(m_playfieldScatterEdit), table); break;
   case IDC_DEFAULT_SCATTER_EDIT: CHECK_UPDATE_ITEM(table->m_defaultScatter, PropertyDialog::GetFloatTextbox(m_defaultScatterEdit), table); break;
   case IDC_NUDGE_TIME_EDIT: CHECK_UPDATE_ITEM(table->m_nudgeTime, PropertyDialog::GetFloatTextbox(m_nudgeTimeEdit), table); break;
   case IDC_PHYSICS_MAX_LOOPS_EDIT: CHECK_UPDATE_ITEM(table->m_PhysicsMaxLoops, PropertyDialog::GetIntTextbox(m_physicsLoopEdit), table); break;
   case IDC_TABLE_WIDTH_EDIT: CHECK_UPDATE_VALUE_SETTER(table->SetTableWidth, table->GetTableWidth, PropertyDialog::GetFloatTextboxInchesToVPU, m_tableWidthEdit, table); break;
   case IDC_TABLE_HEIGHT_EDIT: CHECK_UPDATE_VALUE_SETTER(table->SetHeight, table->GetHeight, PropertyDialog::GetFloatTextboxInchesToVPU, m_tableHeightEdit, table); break;
   case IDC_TABLE_GLASS_BOTTOM_HEIGHT_EDIT: CHECK_UPDATE_ITEM(table->m_glassBottomHeight, PropertyDialog::GetFloatTextboxInchesToVPU(m_bottomGlassHeightEdit), table); break;
   case IDC_TABLE_GLASS_TOP_HEIGHT_EDIT: CHECK_UPDATE_ITEM(table->m_glassTopHeight, PropertyDialog::GetFloatTextboxInchesToVPU(m_topGlassHeightEdit), table); break;
   case IDC_TABLE_GROUND_TO_LOCKBAR_HEIGHT_EDIT: CHECK_UPDATE_ITEM(table->m_groundToLockbarHeight, PropertyDialog::GetFloatTextboxInchesToVPU(m_groundToLockbarHeightEdit), table); break;
   case IDC_MIN_DIFFICULTY_EDIT: CHECK_UPDATE_ITEM(table->m_angletiltMin, PropertyDialog::GetFloatTextbox(m_minSlopeEdit), table); break;
   case IDC_MAX_DIFFICULTY_EDIT: CHECK_UPDATE_ITEM(table->m_angletiltMax, PropertyDialog::GetFloatTextbox(m_maxSlopeEdit), table); break;
   case IDC_GAME_DIFFICULTY_EDIT: CHECK_UPDATE_ITEM(table->m_difficulty, PropertyDialog::GetFloatTextbox(m_gameplayDifficultyEdit) / 100.f, table); break;
   case IDC_OVERWRITE_PHYSICS_COMBO: CHECK_UPDATE_ITEM(table->m_overridePhysics, (PropertyDialog::GetComboBoxIndex(m_overwritePhysicsSetCombo, m_physicSetList)), table); break;
   case IDC_PHYSIC_PROFILE_COMBO:
   {
      // 10.8 to 10.9 through the conversion wizard, 10.9 to 10.8 after a warning, each one undo step. UpdateVisuals below resyncs
      // the combo (previous profile if cancelled)
      const PhysicProfile profile = (PhysicProfile)PropertyDialog::GetComboBoxIndex(m_physicProfileCombo, m_physicProfileList);
      if (profile == table->m_physicProfile)
         break;
      if (profile == PhysicProfile::V10_9)
      {
         PhysicsProfileWizardDialog wizard(table);
         wizard.DoModal(GetHwnd());
      }
      else if (MessageBox(PhysicsProfileMigration::GetDowngradeWarning().c_str(), PhysicsProfileMigration::kDowngradeTitle, MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) == IDOK)
         CHECK_UPDATE_ITEM(table->m_physicProfile, profile, table);
      break;
   }
   case IDC_OVERRIDEPHYSICS_FLIPPERS: CHECK_UPDATE_ITEM(table->m_overridePhysicsFlipper, PropertyDialog::GetCheckboxState(m_hOverwriteFlipperCheck), table); break;
   default: break;
   }
   UpdateVisuals(dispid);
}

BOOL TablePhysicsProperty::OnInitDialog()
{
   AttachItem(IDC_IMPORT_PHYSICS_BUTTON, m_importSetButton);
   AttachItem(IDC_EXPORT_PHYSICS_BUTTON, m_exportSetButton);

   m_gravityConstantEdit.AttachItem(IDC_GRAVITY_EDIT);
   m_playfieldFrictionEdit.AttachItem(IDC_PLAYFIELD_FRICTION_EDIT);
   m_playfieldElasticityEdit.AttachItem(IDC_PLAYFIELD_ELASTICITY_EDIT);
   m_playfieldElasticityFalloffEdit.AttachItem(IDC_PLAYFIELD_FALLOFF_EDIT);
   m_playfieldScatterEdit.AttachItem(IDC_PLAYFIELD_SCATTER_EDIT);
   m_defaultScatterEdit.AttachItem(IDC_DEFAULT_SCATTER_EDIT);
   m_nudgeTimeEdit.AttachItem(IDC_NUDGE_TIME_EDIT);
   m_physicsLoopEdit.AttachItem(IDC_PHYSICS_MAX_LOOPS_EDIT);
   m_tableWidthEdit.AttachItem(IDC_TABLE_WIDTH_EDIT);
   m_tableHeightEdit.AttachItem(IDC_TABLE_HEIGHT_EDIT);
   m_bottomGlassHeightEdit.AttachItem(IDC_TABLE_GLASS_BOTTOM_HEIGHT_EDIT);
   m_topGlassHeightEdit.AttachItem(IDC_TABLE_GLASS_TOP_HEIGHT_EDIT);
   m_groundToLockbarHeightEdit.AttachItem(IDC_TABLE_GROUND_TO_LOCKBAR_HEIGHT_EDIT);
   m_minSlopeEdit.AttachItem(IDC_MIN_DIFFICULTY_EDIT);
   m_maxSlopeEdit.AttachItem(IDC_MAX_DIFFICULTY_EDIT);
   m_gameplayDifficultyEdit.AttachItem(IDC_GAME_DIFFICULTY_EDIT);
   m_overwritePhysicsSetCombo.AttachItem(IDC_OVERWRITE_PHYSICS_COMBO);
   m_physicProfileCombo.AttachItem(IDC_PHYSIC_PROFILE_COMBO);
   m_hOverwriteFlipperCheck = GetDlgItem(IDC_OVERRIDEPHYSICS_FLIPPERS);

   UpdateVisuals();

   m_resizer.Initialize(GetHwnd(), CRect(0, 0, 0, 0));
   m_resizer.AddChild(GetDlgItem(IDC_STATIC1), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC2), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC3), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC4), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC5), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC6), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC7), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC8), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC10), CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC11), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC12), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC13), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC14), CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC15), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC16), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC17), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC18), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC19), CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC20), CResizer::topleft, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC23), CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_importSetButton, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_exportSetButton, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_gravityConstantEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_playfieldFrictionEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_playfieldElasticityFalloffEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_playfieldScatterEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_defaultScatterEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_nudgeTimeEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_physicsLoopEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_tableWidthEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_tableHeightEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_bottomGlassHeightEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_topGlassHeightEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_groundToLockbarHeightEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_minSlopeEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_maxSlopeEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_gameplayDifficultyEdit, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_overwritePhysicsSetCombo, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_physicProfileCombo, CResizer::topleft, RD_STRETCH_WIDTH);
   m_resizer.AddChild(m_hOverwriteFlipperCheck, CResizer::topleft, 0);

   return TRUE;
}

BOOL TablePhysicsProperty::OnCommand(WPARAM wParam, LPARAM lParam)
{
   UNREFERENCED_PARAMETER(lParam);
   const int dispID = LOWORD(wParam);

   switch (dispID)
   {
   case IDC_IMPORT_PHYSICS_BUTTON:
   {
      GetTableEditor()->ImportPhysics();
      return TRUE;
   }
   case IDC_EXPORT_PHYSICS_BUTTON:
   {
      GetTableEditor()->ExportPhysics();
      return TRUE;
   }
   default: break;
   }
   return BasePropertyDialog::OnCommand(wParam, lParam);
}

INT_PTR TablePhysicsProperty::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
   m_resizer.HandleMessage(uMsg, wParam, lParam);
   return DialogProcDefault(uMsg, wParam, lParam);
}
