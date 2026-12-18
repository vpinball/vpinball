// license:GPLv3+

#include "core/stdafx.h"
#include "BackglassVisualsProperty.h"

#include "parts/pintable.h"
#include "ui/win/resource.h"


BackglassVisualsProperty::BackglassVisualsProperty(const vector<IWinUIPart *> *pvsel)
   : BasePropertyDialog(IDD_PROPBACKGLASS_VISUALS, pvsel)
{
   assert(pvsel->size() == 1);
   assert((*pvsel)[0]->GetItemType() == eItemTable);
    m_dtImageCombo.SetDialog(this);
    m_fsImageCombo.SetDialog(this);
    m_fssImageCombo.SetDialog(this);
    m_colorGradingCombo.SetDialog(this);
}

void BackglassVisualsProperty::UpdateVisuals(const int dispid/*=-1*/)
{
    PinTable *const table = (PinTable *)SelAt(0)->GetEditable();
    if(dispid == IDC_BG_NIGHT_DAY || dispid == -1)
        PropertyDialog::SetCheckboxState(m_hApplyNightDayCheck, table->m_ImageBackdropNightDay);
    if (dispid == DISPID_Image2 || dispid == -1)
       PropertyDialog::UpdateTextureComboBox(table->GetImageList(), m_dtImageCombo, table->GetBackdropImage(ViewSetupID::Desktop));
    if (dispid == DISPID_Image6 || dispid == -1)
       PropertyDialog::UpdateTextureComboBox(table->GetImageList(), m_fsImageCombo, table->GetBackdropImage(ViewSetupID::Cabinet));
    if (dispid == DISPID_Image8 || dispid == -1)
       PropertyDialog::UpdateTextureComboBox(table->GetImageList(), m_fssImageCombo, table->GetBackdropImage(ViewSetupID::FullSingleScreen));
    if (dispid == DISPID_Image5 || dispid == -1)
        PropertyDialog::UpdateTextureComboBox(table->GetImageList(), m_colorGradingCombo, table->m_imageColorGrade);
    if (dispid == IDC_ENABLE_DECAL_CHECK || dispid == -1)
        PropertyDialog::SetCheckboxState(m_hEnableDecal, table->m_renderDecals);
    if (dispid == IDC_ENABLE_EMREEL_CHECK || dispid == -1)
        PropertyDialog::SetCheckboxState(m_hEnableEMReelCheck, table->m_renderEMReels);
    if (dispid == IDC_COLOR_BUTTON1 || dispid == -1)
        m_colorButton1.SetColor(table->m_colorbackdrop);
}

void BackglassVisualsProperty::UpdateProperties(const int dispid)
{
    PinTable *const table = (PinTable *)SelAt(0)->GetEditable();
    switch (dispid)
    {
        case IDC_BG_NIGHT_DAY:
            CHECK_UPDATE_ITEM(table->m_ImageBackdropNightDay, PropertyDialog::GetCheckboxState(m_hApplyNightDayCheck), table);
            break;
        case DISPID_Image2: CHECK_UPDATE_COMBO_TEXT_STRING(table->GetBackdropImage(ViewSetupID::Desktop), m_dtImageCombo, table); break;
        case DISPID_Image6: CHECK_UPDATE_COMBO_TEXT_STRING(table->GetBackdropImage(ViewSetupID::Cabinet), m_fsImageCombo, table); break;
        case DISPID_Image8: CHECK_UPDATE_COMBO_TEXT_STRING(table->GetBackdropImage(ViewSetupID::FullSingleScreen), m_fssImageCombo, table); break;
        case DISPID_Image5:
            CHECK_UPDATE_COMBO_TEXT_STRING(table->m_imageColorGrade, m_colorGradingCombo, table);
            break;
        case IDC_ENABLE_EMREEL_CHECK:
            CHECK_UPDATE_ITEM(table->m_renderEMReels, PropertyDialog::GetCheckboxState(m_hEnableEMReelCheck), table);
            break;
        case IDC_ENABLE_DECAL_CHECK:
            CHECK_UPDATE_ITEM(table->m_renderDecals, PropertyDialog::GetCheckboxState(m_hEnableDecal), table);
            break;
        case IDC_COLOR_BUTTON1:
        {
            CHOOSECOLOR cc = m_colorDialog.GetParameters();
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            m_colorDialog.SetParameters(cc);
            m_colorDialog.SetColor(table->m_colorbackdrop);
            m_colorDialog.SetCustomColors(table->m_rgcolorcustom);
            if (m_colorDialog.DoModal(GetHwnd()) == IDOK)
            {
               const COLORREF color = m_colorDialog.GetColor();
               if (color != table->m_colorbackdrop)
               {
                  PropertyDialog::StartUndo(table);
                  table->m_colorbackdrop = color;
                  PropertyDialog::EndUndo(table);
               }
                m_colorButton1.SetColor(table->m_colorbackdrop);
                memcpy(table->m_rgcolorcustom, m_colorDialog.GetCustomColors(), sizeof(table->m_rgcolorcustom));
            }
            break;
        }
        default:
            break;
    }
    UpdateVisuals(dispid);
}

BOOL BackglassVisualsProperty::OnInitDialog()
{
    m_hApplyNightDayCheck = GetDlgItem(IDC_BG_NIGHT_DAY);
    m_dtImageCombo.AttachItem(DISPID_Image2);
    m_fsImageCombo.AttachItem(DISPID_Image6);
    m_fssImageCombo.AttachItem(DISPID_Image8);
    m_colorGradingCombo.AttachItem(DISPID_Image5);
    m_hEnableEMReelCheck = GetDlgItem(IDC_ENABLE_EMREEL_CHECK);
    m_hEnableDecal = GetDlgItem(IDC_ENABLE_DECAL_CHECK);
    AttachItem(IDC_COLOR_BUTTON1, m_colorButton1);
    UpdateVisuals();

    m_resizer.Initialize(GetHwnd(), CRect(0, 0, 0, 0));
    m_resizer.AddChild(GetDlgItem(IDC_STATIC1).GetHwnd(), CResizer::topleft, 0);
    m_resizer.AddChild(GetDlgItem(IDC_STATIC2).GetHwnd(), CResizer::topleft, 0);
    m_resizer.AddChild(GetDlgItem(IDC_STATIC3).GetHwnd(), CResizer::topleft, 0);
    m_resizer.AddChild(GetDlgItem(IDC_STATIC4).GetHwnd(), CResizer::topleft, 0);
    m_resizer.AddChild(GetDlgItem(IDC_STATIC5).GetHwnd(), CResizer::topleft, 0);
    m_resizer.AddChild(m_hApplyNightDayCheck, CResizer::topleft, 0);
    m_resizer.AddChild(m_dtImageCombo.GetHwnd(), CResizer::topleft, RD_STRETCH_WIDTH);
    m_resizer.AddChild(m_fsImageCombo.GetHwnd(), CResizer::topleft, RD_STRETCH_WIDTH);
    m_resizer.AddChild(m_fssImageCombo.GetHwnd(), CResizer::topleft, RD_STRETCH_WIDTH);
    m_resizer.AddChild(m_colorGradingCombo.GetHwnd(), CResizer::topleft, RD_STRETCH_WIDTH);
    m_resizer.AddChild(m_hEnableEMReelCheck, CResizer::topleft, 0);
    m_resizer.AddChild(m_hEnableDecal, CResizer::topleft, 0);
    m_resizer.AddChild(m_colorButton1.GetHwnd(), CResizer::topleft, 0);

    return TRUE;
}

INT_PTR BackglassVisualsProperty::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
   m_resizer.HandleMessage(uMsg, wParam, lParam);
   switch (uMsg)
    {
        case WM_DRAWITEM:
        {
            const LPDRAWITEMSTRUCT lpDrawItemStruct = reinterpret_cast<LPDRAWITEMSTRUCT>(lParam);
            const UINT nID = static_cast<UINT>(wParam);
            if (nID == IDC_COLOR_BUTTON1)
            {
                m_colorButton1.DrawItem(lpDrawItemStruct);
            }
            return TRUE;
        }
    }
    return DialogProcDefault(uMsg, wParam, lParam);
}
