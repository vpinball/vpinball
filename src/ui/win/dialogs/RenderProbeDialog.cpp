// license:GPLv3+

#include "core/stdafx.h"
#include "RenderProbeDialog.h"

#include "core/VPApp.h"
#include "parts/pintable.h"
#include "renderer/RenderProbe.h"
#include "ui/win/PinTableWnd.h"
#include "ui/win/resource.h"
#include "ui/win/WinEditor.h"

RenderProbeDialog::RenderProbeDialog(PinTableWnd *tableEditor)
   : CDialog(IDD_RENDERPROBE)
   , m_tableEditor(tableEditor)
   , hListHwnd(nullptr)
{
}

BOOL RenderProbeDialog::OnInitDialog()
{
   hListHwnd = GetDlgItem(IDC_RENDERPROBE_LIST).GetHwnd();

   ListView_SetExtendedListViewStyle(hListHwnd, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

   LVCOLUMN lvcol = {};
   lvcol.mask = LVCF_TEXT | LVCF_WIDTH;
   const LocalString ls(IDS_NAME);
   lvcol.pszText = (LPSTR)ls.m_szbuffer; // = "Name";
   lvcol.cx = 200;
   ListView_InsertColumn(hListHwnd, 0, &lvcol);

   /* lvcol.mask = LVCF_TEXT | LVCF_WIDTH;
   lvcol.fmt = LVCFMT_CENTER;
   const LocalString ls2(IDS_TYPE);
   lvcol.pszText = (LPSTR)ls2.m_szbuffer; // = "Type";
   lvcol.cx = 200;
   ListView_InsertColumn(hListHwnd, 1, &lvcol); */

   const HWND hwnd = GetDlgItem(IDC_REFLECTION_MAX_LEVEL).GetHwnd();
   ::SendMessage(hwnd, WM_SETREDRAW, FALSE, 0); // to speed up adding the entries :/
   ::SendMessage(hwnd, CB_ADDSTRING, 0, (LPARAM) "Disabled");
   ::SendMessage(hwnd, CB_ADDSTRING, 0, (LPARAM) "Balls Only");
   ::SendMessage(hwnd, CB_ADDSTRING, 0, (LPARAM) "Static Only");
   ::SendMessage(hwnd, CB_ADDSTRING, 0, (LPARAM) "Static & Balls");
   ::SendMessage(hwnd, CB_ADDSTRING, 0, (LPARAM) "Static & Unsynced Dynamic");
   ::SendMessage(hwnd, CB_ADDSTRING, 0, (LPARAM) "Dynamic");
   ::SendMessage(hwnd, WM_SETREDRAW, TRUE, 0);

   UpdateList();

   ListView_SetItemState(hListHwnd, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
   GotoDlgCtrl(hListHwnd);
   return FALSE;
}

void RenderProbeDialog::UpdateList()
{
   CCO(PinTable) *const pt = m_tableEditor->m_table;
   ListView_DeleteAllItems(hListHwnd);
   for (size_t i = 0; i < pt->GetRenderProbeList().size(); i++)
   {
      RenderProbe *const prp = pt->GetRenderProbeList()[i];

      LVITEM lvitem;
      lvitem.mask = LVIF_DI_SETITEM | LVIF_TEXT | LVIF_PARAM;
      lvitem.iItem = 0;
      lvitem.iSubItem = 0;
      lvitem.pszText = (LPSTR)prp->GetName().c_str();
      lvitem.lParam = (size_t)prp;

      const int index = ListView_InsertItem(hListHwnd, &lvitem);
      /* switch (prp->GetType())
      {
      case RenderProbe::PLANE_REFLECTION: ListView_SetItemText_Safe(hListHwnd, index, 1, "Plane Reflection"); break;
      case RenderProbe::SCREEN_SPACE_TRANSPARENCY: ListView_SetItemText_Safe(hListHwnd, index, 1, "ScreenSpace Refraction"); break;
      }*/
   }
}

INT_PTR RenderProbeDialog::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
   switch (uMsg)
   {
   case WM_NOTIFY:
   {
      const LPNMHDR pnmhdr = (LPNMHDR)lParam;
      switch (pnmhdr->code)
      {
      case LVN_ENDLABELEDIT:
      {
         NMLVDISPINFO *pinfo = (NMLVDISPINFO *)lParam;
         if (pinfo->item.pszText == nullptr || pinfo->item.pszText[0] == '\0')
            return FALSE;
         const string new_name(pinfo->item.pszText);
         LVITEM lvitem;
         lvitem.mask = LVIF_PARAM;
         lvitem.iItem = pinfo->item.iItem;
         lvitem.iSubItem = 0;
         ListView_GetItem(hListHwnd, &lvitem);
         RenderProbe *const pb = (RenderProbe *)lvitem.lParam;
         // prohibit editing core playfield reflection probe name (or creating a duplicate)
         if (StrCompareNoCase(pb->GetName(), RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME) || StrCompareNoCase(new_name, RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME))
            return FALSE;
         if (!m_tableEditor->m_table->RenameRenderProbe(pb, new_name)) // e.g. the name of another probe
            return FALSE;
         lvitem.mask = LVIF_TEXT;
         lvitem.pszText = pinfo->item.pszText;
         ListView_SetItem(hListHwnd, &lvitem);
         SaveProbeFromUI(pb);
         LoadProbeToUI(pb);
         return TRUE;
      }
      break;

      case LVN_ITEMCHANGING:
      {
         NMLISTVIEW *const plistview = (LPNMLISTVIEW)lParam;
         if ((plistview->uNewState & LVIS_SELECTED) != (plistview->uOldState & LVIS_SELECTED))
         {
            if (plistview->uNewState & LVIS_SELECTED)
            {
               const int sel = plistview->iItem;
               LVITEM lvitem;
               lvitem.mask = LVIF_PARAM;
               lvitem.iItem = sel;
               lvitem.iSubItem = 0;
               ListView_GetItem(hListHwnd, &lvitem);
               RenderProbe *const pb = (RenderProbe *)lvitem.lParam;
               LoadProbeToUI(pb);
            }
         }
      }
      break;

      case LVN_ITEMCHANGED:
      {
         NMLISTVIEW *const plistview = (LPNMLISTVIEW)lParam;
         if ((plistview->uChanged & LVIF_STATE) != 0 && plistview->uOldState == LVIS_SELECTED)
         {
            LVITEM lvitem;
            lvitem.mask = LVIF_PARAM;
            lvitem.iItem = plistview->iItem;
            lvitem.iSubItem = 0;
            ListView_GetItem(hListHwnd, &lvitem);
            RenderProbe *const pb = (RenderProbe *)lvitem.lParam;
            SaveProbeFromUI(pb);
         }
      }
      break;
      
      }
   }
   break;

   case WM_HSCROLL:
   {
      if ((HWND)lParam == GetDlgItem(IDC_ROUGHNESS).GetHwnd())
      {
         auto sel = ListView_GetSelectionMark(hListHwnd);
         if (sel >= 0)
         {
            LVITEM lvitem;
            lvitem.mask = LVIF_PARAM;
            lvitem.iItem = sel;
            lvitem.iSubItem = 0;
            ListView_GetItem(hListHwnd, &lvitem);
            RenderProbe *const pb = (RenderProbe *)lvitem.lParam;
            if (pb != nullptr)
            {
               SaveProbeFromUI(pb);
               LoadProbeToUI(pb);
            }
         }
      }
   }
   break;

   }

   return DialogProcDefault(uMsg, wParam, lParam);
}

void RenderProbeDialog::LoadProbeToUI(RenderProbe *const pb)
{
   const bool isPfReflections = StrCompareNoCase(pb->GetName(), RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME);
   GetDlgItem(IDC_RENDER_PROBE_NAME_LABEL).SetWindowText(pb->GetName().c_str());
   SendDlgItemMessage(IDC_REFLECTION_MAX_LEVEL, CB_SETCURSEL, pb->GetReflectionMode(), 0);
   RenderProbe::ProbeType type = pb->GetType();
   CheckRadioButton(IDC_REFLECTION_PROBE, IDC_REFRACTION_PROBE, type == RenderProbe::PLANE_REFLECTION ? IDC_REFLECTION_PROBE : IDC_REFRACTION_PROBE);
   vec4 plane;
   pb->GetReflectionPlane(plane);
   GetDlgItem(IDC_REFLECTION_PROBE).EnableWindow(!isPfReflections);
   GetDlgItem(IDC_REFRACTION_PROBE).EnableWindow(!isPfReflections);
   GetDlgItem(IDC_RENAME).EnableWindow(!isPfReflections);
   GetDlgItem(IDC_DELETE).EnableWindow(!isPfReflections);
   GetDlgItem(IDC_REFLECTION_PLANE_NX).SetWindowText(f2sz(plane.x).c_str());
   GetDlgItem(IDC_REFLECTION_PLANE_NY).SetWindowText(f2sz(plane.y).c_str());
   GetDlgItem(IDC_REFLECTION_PLANE_NZ).SetWindowText(f2sz(plane.z).c_str());
   GetDlgItem(IDC_REFLECTION_PLANE_DIST).SetWindowText(f2sz(plane.w).c_str());
   GetDlgItem(IDC_REFLECTION_PLANE_NX).EnableWindow(type == RenderProbe::PLANE_REFLECTION && !isPfReflections);
   GetDlgItem(IDC_REFLECTION_PLANE_NY).EnableWindow(type == RenderProbe::PLANE_REFLECTION && !isPfReflections);
   GetDlgItem(IDC_REFLECTION_PLANE_NZ).EnableWindow(type == RenderProbe::PLANE_REFLECTION && !isPfReflections);
   GetDlgItem(IDC_REFLECTION_PLANE_DIST).EnableWindow(type == RenderProbe::PLANE_REFLECTION && !isPfReflections);
   GetDlgItem(IDC_REFLECTION_MAX_LEVEL).EnableWindow(type == RenderProbe::PLANE_REFLECTION);
   GetDlgItem(IDC_REFLECTION_NO_LIGHTMAPS).EnableWindow(type == RenderProbe::PLANE_REFLECTION && !isPfReflections);
   CheckDlgButton(IDC_REFLECTION_NO_LIGHTMAPS, pb->GetReflectionNoLightmaps() ? 1 : 0);
   const HWND hwnd = GetDlgItem(IDC_ROUGHNESS).GetHwnd();
   ::SendMessage(hwnd, TBM_SETRANGE, TRUE, MAKELONG(0, 13 - 1));
   ::SendMessage(hwnd, TBM_SETTICFREQ, 1, 0);
   ::SendMessage(hwnd, TBM_SETLINESIZE, 0, 1);
   ::SendMessage(hwnd, TBM_SETPAGESIZE, 0, 1);
   ::SendMessage(hwnd, TBM_SETTHUMBLENGTH, 10, 0);
   ::SendMessage(hwnd, TBM_SETPOS, TRUE, pb->GetRoughness());
   GetDlgItem(IDC_ROUGHNESS_LABEL).SetWindowText(("Level: " + std::to_string(pb->GetRoughness())).c_str());
}

void RenderProbeDialog::SaveProbeFromUI(RenderProbe *const pb)
{
   const size_t isReflection = IsDlgButtonChecked(IDC_REFLECTION_PROBE);
   RenderProbe::ProbeType type = isReflection ? RenderProbe::PLANE_REFLECTION : RenderProbe::SCREEN_SPACE_TRANSPARENCY;
   vec4 plane;
   pb->GetReflectionPlane(plane);
   const float vx = sz2f(GetDlgItemText(IDC_REFLECTION_PLANE_NX).GetString());
   const float vy = sz2f(GetDlgItemText(IDC_REFLECTION_PLANE_NY).GetString());
   const float vz = sz2f(GetDlgItemText(IDC_REFLECTION_PLANE_NZ).GetString());
   const float vw = sz2f(GetDlgItemText(IDC_REFLECTION_PLANE_DIST).GetString());
   LRESULT reflectionMode = SendDlgItemMessage(IDC_REFLECTION_MAX_LEVEL, CB_GETCURSEL, 0, 0);
   if (reflectionMode == LB_ERR)
      reflectionMode = RenderProbe::REFL_STATIC;
   const int roughness = (int)SendDlgItemMessage(IDC_ROUGHNESS, TBM_GETPOS, 0, 0);
   pb->SetReflectionNoLightmaps(IsDlgButtonChecked(IDC_REFLECTION_NO_LIGHTMAPS) == BST_CHECKED);

   if (pb->GetType() != type || pb->GetReflectionMode() != reflectionMode || plane.x != vx || plane.y != vy || plane.z != vz || plane.w != vw || roughness != pb->GetRoughness())
   {
      plane.x = vx;
      plane.y = vy;
      plane.z = vz;
      plane.w = vw;
      pb->SetType(type);
      pb->SetRoughness(roughness);
      pb->SetReflectionPlane(plane);
      pb->SetReflectionMode((RenderProbe::ReflectionMode)reflectionMode);
      CCO(PinTable) *const pt = m_tableEditor->m_table;
      pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
   }
}

BOOL RenderProbeDialog::OnCommand(WPARAM wParam, LPARAM lParam)
{
   CCO(PinTable) *const pt = m_tableEditor->m_table;
   UNREFERENCED_PARAMETER(lParam);

   switch (LOWORD(wParam))
   {
   case IDC_NEW:
   {
      RenderProbe* rp = pt->NewRenderProbe();
      pt->RenameRenderProbe(rp, pt->GetUniqueRenderProbeName("New Render Probe"s));
      pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
      UpdateList();
      break;
   }
   case IDC_RENAME:
   {
      const int count = ListView_GetSelectedCount(hListHwnd);
      const int sel = ListView_GetNextItem(hListHwnd, -1, LVNI_SELECTED);
      if (count == 1 && sel != -1)
      {
         ::SetFocus(hListHwnd);
         ListView_EditLabel(hListHwnd, sel);
      }
      break;
   }
   case IDC_DELETE:
   {
      const int sel = ListView_GetNextItem(hListHwnd, -1, LVNI_SELECTED);
      if (sel != -1)
      {
         LVITEM lvitem;
         lvitem.mask = LVIF_PARAM;
         lvitem.iItem = sel;
         lvitem.iSubItem = 0;
         ListView_GetItem(hListHwnd, &lvitem);
         RenderProbe *const pcol = (RenderProbe *)lvitem.lParam;
         // prohibit deleting core playfield reflection probe
         if (!StrCompareNoCase(pcol->GetName(), RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME))
         {
            // TEXT
            const int ans = MessageBox("Are you sure you want to remove this render probe?", "Confirm Deletion", MB_YESNO | MB_DEFBUTTON2);
            if (ans == IDYES)
            {
               pt->RemoveRenderProbe(pcol);
               ListView_DeleteItem(hListHwnd, sel);
               pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
               UpdateList();
            }
         }
      }
      break;
   }
   case IDC_REFLECTION_PROBE:
   case IDC_REFRACTION_PROBE:
   {
      auto sel = ListView_GetSelectionMark(hListHwnd);
      if (sel >= 0)
      {
         LVITEM lvitem;
         lvitem.mask = LVIF_PARAM;
         lvitem.iItem = sel;
         lvitem.iSubItem = 0;
         ListView_GetItem(hListHwnd, &lvitem);
         RenderProbe *const pb = (RenderProbe *)lvitem.lParam;
         if (pb != nullptr)
         {
            SaveProbeFromUI(pb);
            LoadProbeToUI(pb);
         }
      }
      break;
   }

   default: return FALSE;
   }
   return TRUE;
}

void RenderProbeDialog::OnOK()
{
   auto sel = ListView_GetSelectionMark(hListHwnd);
   if (sel >= 0)
   {
      LVITEM lvitem;
      lvitem.mask = LVIF_PARAM;
      lvitem.iItem = sel;
      lvitem.iSubItem = 0;
      ListView_GetItem(hListHwnd, &lvitem);
      RenderProbe *const pb = (RenderProbe *)lvitem.lParam;
      if (pb != nullptr)
      {
         SaveProbeFromUI(pb);
      }
   }
   SavePosition();
   CDialog::OnOK();
}

void RenderProbeDialog::OnClose()
{
   SavePosition();
   CDialog::OnCancel();
}

void RenderProbeDialog::LoadPosition()
{
   const int x = g_settingsService.GetAppSettings().GetEditor_RenderProbePosX();
   const int y = g_settingsService.GetAppSettings().GetEditor_RenderProbePosY();
   const int w = g_settingsService.GetAppSettings().GetEditor_RenderProbeWidth();
   const int h = g_settingsService.GetAppSettings().GetEditor_RenderProbeHeight();
   POINT p { x, y };
   if (MonitorFromPoint(p, MONITOR_DEFAULTTONULL) != NULL) // Do not apply if point is offscreen
      SetWindowPos(nullptr, x, y, w, h, SWP_NOOWNERZORDER | SWP_NOZORDER | SWP_NOACTIVATE);
}

void RenderProbeDialog::SavePosition()
{
   const CRect rect = GetWindowRect();
   g_settingsService.GetAppSettings().SetEditor_RenderProbePosX((int)rect.left, false);
   g_settingsService.GetAppSettings().SetEditor_RenderProbePosY((int)rect.top, false);
   g_settingsService.GetAppSettings().SetEditor_RenderProbeWidth(rect.right - rect.left, false);
   g_settingsService.GetAppSettings().SetEditor_RenderProbeHeight(rect.bottom - rect.top, false);
}
