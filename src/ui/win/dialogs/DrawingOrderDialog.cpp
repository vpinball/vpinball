// license:GPLv3+

#include "core/stdafx.h"
#include "DrawingOrderDialog.h"

#include "parts/bumper.h"
#include "parts/decal.h"
#include "parts/dispreel.h"
#include "parts/flasher.h"
#include "parts/flipper.h"
#include "parts/gate.h"
#include "parts/hittarget.h"
#include "parts/kicker.h"
#include "parts/light.h"
#include "parts/lightseq.h"
#include "parts/plunger.h"
#include "parts/primitive.h"
#include "parts/ramp.h"
#include "parts/rubber.h"
#include "parts/spinner.h"
#include "parts/surface.h"
#include "parts/textbox.h"
#include "parts/timer.h"
#include "parts/trigger.h"
#include "ui/win/PinTableWnd.h"
#include "ui/win/resource.h"
#include "ui/win/WinEditor.h"


// The parts the dialog operates on, in dialog order: either the current selection or all hit elements
static vector<IEditable *> GetDrawingOrderParts(const PinTableWnd *const ptw, const bool drawingOrderSelect)
{
   const vector<IWinUIPart *> &uiParts = drawingOrderSelect ? ptw->GetMultiSelParts() : ptw->m_allHitElements;
   vector<IEditable *> parts;
   parts.reserve(uiParts.size());
   for (IWinUIPart *const uiPart : uiParts)
      parts.push_back(uiPart->GetEditable());
   return parts;
}


DrawingOrderDialog::DrawingOrderDialog(PinTableWnd *tableEditor, bool select)
   : CDialog(IDD_DRAWING_ORDER)
   , m_tableEditor(tableEditor)
   , m_drawingOrderSelect(select)
   , hOrderList(nullptr)
{
}

DrawingOrderDialog::~DrawingOrderDialog()
{
}

void DrawingOrderDialog::OnClose()
{
   CDialog::OnClose();
}

BOOL DrawingOrderDialog::OnInitDialog()
{
   PinTableWnd *const ptw = m_tableEditor;
   CComObject<PinTable> *const pt = ptw->m_table;
   hOrderList = GetDlgItem(IDC_DRAWING_ORDER_LIST).GetHwnd();
   LVITEM lv;

   ListView_SetExtendedListViewStyle(hOrderList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
   LVCOLUMN lvc = {};
   lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
   lvc.cx = 200;
   lvc.pszText = (LPSTR)TEXT("Name");
   ListView_InsertColumn(hOrderList, 0, &lvc);
   lvc.cx = 100;
   lvc.pszText = (LPSTR)TEXT("Height/Z");
   ListView_InsertColumn(hOrderList, 1, &lvc);
   lvc.cx = 100;
   lvc.pszText = (LPSTR)TEXT("Type");
   ListView_InsertColumn(hOrderList, 2, &lvc);

   if (hOrderList != nullptr)
      ListView_DeleteAllItems(hOrderList);
   lv.mask = LVIF_TEXT;

   // create a selection in the same drawing order as the selected elements are stored in the main vector
   vector<IWinUIPart *> selection;
   if (m_drawingOrderSelect)
   {
      const vector<IWinUIPart *> selParts = ptw->GetSelectedParts();
      for (SSIZE_T i = pt->GetParts().size() - 1; i >= 0; i--)
         for (IWinUIPart *const sel : selParts)
         {
            if (sel->GetEditable() == pt->GetParts()[i])
               selection.push_back(sel);
         }
   }
   for (size_t i = 0; i < (m_drawingOrderSelect ? selection.size() : ptw->m_allHitElements.size()); i++)
   {
      IEditable *const pedit = m_drawingOrderSelect ? selection[i]->GetEditable() : ptw->m_allHitElements[i]->GetEditable();
      if (pedit)
      {
         const string szTemp = pedit->GetName();
         if (!szTemp.empty())
         {
            lv.iItem = (int)i;
            lv.iSubItem = 0;
            lv.pszText = (char*)szTemp.c_str();
            ListView_InsertItem(hOrderList, &lv);
            if (pedit->GetItemType() == eItemSurface)
            {
               const Surface * const sur = (Surface*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(sur->m_d.m_heighttop).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Wall");
            }
            else if (pedit->GetItemType() == eItemPrimitive)
            {
               const Primitive * const prim = (Primitive*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(prim->m_d.m_vPosition.z).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Primitive");
            }
            else if (pedit->GetItemType() == eItemRamp)
            {
               const Ramp * const ramp = (Ramp*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(ramp->m_d.m_heighttop).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Ramp");
            }
            else if (pedit->GetItemType() == eItemFlasher)
            {
               const Flasher * const flasher = (Flasher*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(flasher->m_d.m_height).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Flasher");
            }
            else if (pedit->GetItemType() == eItemRubber)
            {
               const Rubber * const rubber = (Rubber*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(rubber->m_d.m_height).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Rubber");
            }
            else if (pedit->GetItemType() == eItemSpinner)
            {
               const Spinner * const spin = (Spinner*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(spin->m_d.m_height).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Spinner");
            }
            else if (pedit->GetItemType() == eItemKicker)
            {
               const Kicker * const kick = (Kicker*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(kick->m_d.m_hitAccuracy).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Kicker");
            }
            else if (pedit->GetItemType() == eItemLight)
            {
               //const Light * const light = (Light*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, "N/A");
               ListView_SetItemText_Safe(hOrderList, i, 2, "Light");
            }
            else if (pedit->GetItemType() == eItemBumper)
            {
               //const Bumper * const bump = (Bumper*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, "N/A");
               ListView_SetItemText_Safe(hOrderList, i, 2, "Bumper");
            }
            else if (pedit->GetItemType() == eItemFlipper)
            {
               const Flipper * const flip = (Flipper*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(flip->m_d.m_height).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Flipper");
            }
            else if (pedit->GetItemType() == eItemGate)
            {
               const Gate * const gate = (Gate*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(gate->m_d.m_zOffset).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Gate");
            }
            else if (pedit->GetItemType() == eItemPlunger)
            {
               const Plunger * const plung = (Plunger*)pedit;
               ListView_SetItemText_Safe(hOrderList, i, 1, f2sz(plung->m_d.m_height).c_str());
               ListView_SetItemText_Safe(hOrderList, i, 2, "Plunger");
            }
         }
      }
   }
   return TRUE;
}

BOOL DrawingOrderDialog::OnCommand(WPARAM wParam, LPARAM lParam)
{
   UNREFERENCED_PARAMETER(lParam);

   switch (LOWORD(wParam))
   {
      case IDC_DRAWING_ORDER_UP:
      {
         UpdateDrawingOrder(nullptr, true);
         break;
      }
      case IDC_DRAWING_ORDER_DOWN:
      {
         UpdateDrawingOrder(nullptr, false);
         break;
      }
      default:
         return FALSE;
   }
   return TRUE;
}

void DrawingOrderDialog::OnOK()
{
   CDialog::OnOK();
}

void DrawingOrderDialog::UpdateDrawingOrder(IEditable *ptr, bool up)
{
   PinTableWnd *const ptw = m_tableEditor;
   CComObject<PinTable> *const pt = ptw->m_table;
   char text0[256], text1[256], text2[256];
   LVITEM lv;
   lv.mask = LVIF_TEXT;
   int idx = ListView_GetNextItem(hOrderList, -1, LVNI_FOCUSED);
   if (idx == -1)
      return;

   if (up)
   {
      if (idx > 0)
      {
         ListView_GetItemText(hOrderList, idx, 0, text0, std::size(text0));
         ListView_GetItemText(hOrderList, idx, 1, text1, std::size(text1));
         ListView_GetItemText(hOrderList, idx, 2, text2, std::size(text2));
         text0[std::size(text0)-1] = '\0';
         text1[std::size(text1)-1] = '\0';
         text2[std::size(text2)-1] = '\0';
         ListView_DeleteItem(hOrderList, idx);
         lv.iItem = idx - 1;
         lv.iSubItem = 0;
         lv.pszText = text0;
         ListView_InsertItem(hOrderList, &lv);
         ListView_SetItemText_Safe(hOrderList, idx - 1, 1, text1);
         ListView_SetItemText_Safe(hOrderList, idx - 1, 2, text2);
         ListView_SetItemState(hOrderList, -1, 0, LVIS_SELECTED);
         ListView_SetItemState(hOrderList, idx - 1, LVIS_SELECTED, LVIS_SELECTED);
         ListView_SetItemState(hOrderList, idx - 1, LVIS_FOCUSED, LVIS_FOCUSED);
         ::SetFocus(hOrderList);
         if (m_drawingOrderSelect)
         {
            ptw->MoveSelection(idx, idx - 1);
            pt->ReorderParts(GetDrawingOrderParts(ptw, m_drawingOrderSelect));
         }
         else
         {
            IWinUIPart * const psel = ptw->m_allHitElements[idx];
            ptw->m_allHitElements.erase(ptw->m_allHitElements.begin() + idx);
            ptw->m_allHitElements.insert(ptw->m_allHitElements.begin() + (idx - 1), psel);
            pt->ReorderParts(GetDrawingOrderParts(ptw, m_drawingOrderSelect));
         }
      }
   }
   else
   {
      pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
      if (m_drawingOrderSelect)
      {
         if (idx < ptw->GetMultiSelCount() - 1)
         {
            ListView_GetItemText(hOrderList, idx, 0, text0, std::size(text0));
            ListView_GetItemText(hOrderList, idx, 1, text1, std::size(text1));
            ListView_GetItemText(hOrderList, idx, 2, text2, std::size(text2));
            text0[std::size(text0)-1] = '\0';
            text1[std::size(text1)-1] = '\0';
            text2[std::size(text2)-1] = '\0';
            ListView_DeleteItem(hOrderList, idx);
            lv.iItem = idx + 1;
            lv.iSubItem = 0;
            lv.pszText = text0;
            ListView_InsertItem(hOrderList, &lv);
            ListView_SetItemText_Safe(hOrderList, idx + 1, 1, text1);
            ListView_SetItemText_Safe(hOrderList, idx + 1, 2, text2);
            ListView_SetItemState(hOrderList, -1, 0, LVIS_SELECTED);
            ListView_SetItemState(hOrderList, idx + 1, LVIS_SELECTED, LVIS_SELECTED);
            ListView_SetItemState(hOrderList, idx + 1, LVIS_FOCUSED, LVIS_FOCUSED);
            ::SetFocus(hOrderList);
            ptw->MoveSelection(idx, idx + 1);
            pt->ReorderParts(GetDrawingOrderParts(ptw, m_drawingOrderSelect));
         }
      }
      else
      {
         if (idx < (int)ptw->m_allHitElements.size() - 1)
         {
            ListView_GetItemText(hOrderList, idx, 0, text0, std::size(text0));
            ListView_GetItemText(hOrderList, idx, 1, text1, std::size(text1));
            ListView_GetItemText(hOrderList, idx, 2, text2, std::size(text2));
            text0[std::size(text0)-1] = '\0';
            text1[std::size(text1)-1] = '\0';
            text2[std::size(text2)-1] = '\0';
            ListView_DeleteItem(hOrderList, idx);
            lv.iItem = idx + 1;
            lv.iSubItem = 0;
            lv.pszText = text0;
            ListView_InsertItem(hOrderList, &lv);
            ListView_SetItemText_Safe(hOrderList, idx + 1, 1, text1);
            ListView_SetItemText_Safe(hOrderList, idx + 1, 2, text2);
            ListView_SetItemState(hOrderList, -1, 0, LVIS_SELECTED);
            ListView_SetItemState(hOrderList, idx + 1, LVIS_SELECTED, LVIS_SELECTED);
            ListView_SetItemState(hOrderList, idx + 1, LVIS_FOCUSED, LVIS_FOCUSED);
            ::SetFocus(hOrderList);

            IWinUIPart * const psel = ptw->m_allHitElements[idx];
            ptw->m_allHitElements.erase(ptw->m_allHitElements.begin() + idx);

            if (idx + 1 >= (int)ptw->m_allHitElements.size())
               ptw->m_allHitElements.push_back(psel);
            else
               ptw->m_allHitElements.insert(ptw->m_allHitElements.begin() + (idx+1), psel);

            pt->ReorderParts(GetDrawingOrderParts(ptw, m_drawingOrderSelect));
         }
      }
   }
}
