// license:GPLv3+

// implementation of the VPinball class.

#include "core/stdafx.h"
#include "WinEditor.h"

#include <filesystem>

#include "core/editablereg.h"
#include "core/VPApp.h"
#include "core/vpversion.h"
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
#include "parts/PartGroup.h"
#include "parts/plunger.h"
#include "parts/primitive.h"
#include "parts/ramp.h"
#include "parts/rubber.h"
#include "parts/spinner.h"
#include "parts/surface.h"
#include "parts/textbox.h"
#include "parts/timer.h"
#include "parts/trigger.h"
#include "renderer/Window.h"
#include "renderer/RenderDevice.h"
#include "ui/live/LiveUI.h"
#include "ui/VPXFileFeedback.h"
#include "ui/win/PinTableMDI.h"
#include "ui/win/ProgressDialog.h"
#include "ui/win/resource.h"
#include "ui/win/WinUIPartRegistry.h"
#include "utils/fileio.h"

#include <iostream>
#include "FreeImage.h"
#include "dialogs/DrawingOrderDialog.h"
#include "ui/win/dialogs/Win32ProgressBar.h"

#ifdef __LIBVPINBALL__
#include "lib/src/VPinballLib.h"
#endif

namespace
{
constexpr UINT UWM_UPDATEWINDOWTITLE = WM_USER + 300;
}

#if defined(IMSPANISH)
#define TOOLBAR_WIDTH 152
#elif defined(IMGERMAN)
#define TOOLBAR_WIDTH 152
#else
#define TOOLBAR_WIDTH 102 //98 //102
#endif

#define SCROLL_WIDTH GetSystemMetrics(SM_CXVSCROLL)

#define DOCKER_REGISTRY_KEY     "Visual Pinball\\VP10\\Editor"

#define RECENT_FIRST_MENU_IDM   5000           // ID of the first recent file list filename
#define OPEN_MDI_TABLE_IDM      IDW_FIRSTCHILD // ID of the first open table
#define LAST_MDI_TABLE_IDM      IDW_CHILD9

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
// menu locations
enum {
   FILEMENU = 0,
   EDITMENU,
   VIEWMENU,
   INSERTMENU,
   TABLEMENU,
   LAYERMENU,
   PREFMENU,
   WINDOWMENU,
   HELPMENU,
   NUM_MENUS
};

/*
TBButton:
typedef struct {
int       iBitmap;
int       idCommand;
BYTE      fsState;
BYTE      fsStyle;
DWORD_PTR dwData;
INT_PTR   iString;
} TBBUTTON, *PTBBUTTON, *LPTBBUTTON;
*/

INT_PTR CALLBACK FontManagerProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam);
INT_PTR CALLBACK SecurityOptionsProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam);

typedef struct _tagSORTDATA
{
    HWND hwndList;
    int subItemIndex;
    int sortUpDown;
}SORTDATA;

SORTDATA SortData;

WinEditor::WinEditor(HINSTANCE appInstance)
   : m_instance(appInstance)
   , m_editorOptDialog(this)
{
   // DLL_API void DLL_CALLCONV FreeImage_Initialise(BOOL load_local_plugins_only FI_DEFAULT(FALSE)); // would only be needed if linking statically
   m_closing = false;
   m_unloadingTable = false;
   m_cref = 0;				//inits Reference Count for IUnknown Interface. Every com Object must 
   WinUIPartRegistry::InitRegistry(); 
   //implement this and StdMethods QueryInterface, AddRef and Release

   m_mouseCursorPosition.x = 0.0f;
   m_mouseCursorPosition.y = 0.0f;

   m_NextTableID = 1;

   m_ToolCur = IDC_SELECT;

#ifdef _WIN64
   m_scintillaDll = LoadLibrary("SciLexerVP64.DLL");
#else
   m_scintillaDll = LoadLibrary("SciLexerVP.DLL");
#endif
   if (m_scintillaDll == nullptr)
   {
      assert(!"Could not load SciLexerVP");
   #ifdef _WIN64
       m_scintillaDll = LoadLibrary("SciLexer64.DLL");
   #else
       m_scintillaDll = LoadLibrary("SciLexer.DLL");
   #endif
       if (m_scintillaDll == nullptr)
       #ifdef _WIN64
           ShowError("Unable to load SciLexerVP64.DLL or SciLexer64.DLL");
       #else
           ShowError("Unable to load SciLexerVP.DLL or SciLexer.DLL");
       #endif
   }
}

//Releases Resources for Script editor
WinEditor::~WinEditor()
{
   // DLL_API void DLL_CALLCONV FreeImage_DeInitialise(); // would only be needed if linking statically
   FreeLibrary(m_scintillaDll);
}

string WinEditor::GetWindowTitleText()
{
   string title = LocalString(IDS_PROJNAME).m_szbuffer;
   if (const PinTableWnd *const tableEditor = GetActiveTableEditor(); tableEditor != nullptr)
   {
      const PinTable *const table = tableEditor->m_table;
      string documentTitle = table->GetFileDisplayName();
      if (table->GetDirtyState() > SaveDirtyState::Clean)
         documentTitle += '*';
      title = documentTitle + " - " + title;
   }
   return title;
}

void WinEditor::ApplyWindowTitle()
{
   const wstring title = MakeWString(GetWindowTitleText());
   const HWND hwnd = GetHwnd();
   ::DefWindowProcW(hwnd, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(title.c_str()));
   // Redraw the non-client area (caption) only: without WS_CLIPCHILDREN, invalidating the frame's client area paints over the
   // docked panels and the MDI area, which stay blank until they repaint themselves
   RECT wnd, client;
   ::GetWindowRect(hwnd, &wnd);
   ::MapWindowPoints(HWND_DESKTOP, hwnd, reinterpret_cast<POINT*>(&wnd), 2); // RedrawWindow takes client coordinates
   ::GetClientRect(hwnd, &client);
   const HRGN nonClient = ::CreateRectRgnIndirect(&wnd);
   const HRGN clientRgn = ::CreateRectRgnIndirect(&client);
   ::CombineRgn(nonClient, nonClient, clientRgn, RGN_DIFF);
   ::RedrawWindow(hwnd, nullptr, nonClient, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOCHILDREN);
   ::DeleteObject(clientRgn);
   ::DeleteObject(nonClient);
}

void WinEditor::UpdateWindowTitle() { PostMessage(UWM_UPDATEWINDOWTITLE, 0, 0); }

void WinEditor::SetAutoSaveMinutes(const int minutes)
{
   m_autosaveTime = (minutes <= 0) ? -1 : minutes * (60 * 1000); // convert to milliseconds
}

void WinEditor::InitTools()
{
   m_ToolCur = IDC_SELECT;
}

// Load editor behavior options from the settings
void WinEditor::LoadEditorSetupFromSettings()
{
   m_alwaysDrawDragPoints = g_settingsService.GetAppSettings().GetEditor_ShowDragPoints();
   m_alwaysDrawLightCenters = g_settingsService.GetAppSettings().GetEditor_DrawLightCenters();
   m_gridSize = g_settingsService.GetAppSettings().GetEditor_GridSize();

   const bool autoSave = g_settingsService.GetAppSettings().GetEditor_AutoSaveOn();
   if (autoSave)
   {
      m_autosaveTime = g_settingsService.GetAppSettings().GetEditor_AutoSaveTime();
      SetAutoSaveMinutes(m_autosaveTime);
   }
   else
      m_autosaveTime = -1;

   m_elemSelectColor = g_settingsService.GetAppSettings().GetEditor_ElementSelectColor();
   m_elemSelectLockedColor = g_settingsService.GetAppSettings().GetEditor_ElementSelectLockedColor();
   m_backgroundColor = g_settingsService.GetAppSettings().GetEditor_BackGroundColor();
   m_fillColor = g_settingsService.GetAppSettings().GetEditor_FillColor();

   m_recentTableList = GetMenuRecentTables(ReadRecentTables());

   m_convertToUnit = g_settingsService.GetAppSettings().GetEditor_Units();
}

void WinEditor::SetCursorCur(LPCTSTR lpCursorName)
{
   const HCURSOR hcursor = LoadCursor(NULL, lpCursorName);
   SetCursor(hcursor);
}

void WinEditor::SetActionCur(const string& szaction)
{
   ::SendMessage(m_hwndStatusBar, SB_SETTEXT, 3 | 0, (size_t)szaction.c_str());
}

void WinEditor::SetStatusBarElementInfo(const string& info)
{
   ::SendMessage(m_hwndStatusBar, SB_SETTEXT, 4 | 0, (size_t)info.c_str());
}

bool WinEditor::OpenFileDialog(const string& initDir, vector<string>& filename, const char* const fileFilter, const char* const defaultExt, const DWORD flags, const string& windowTitle) //!! use this all over the place and move to some standard header
{
   CFileDialog fileDlg(
      TRUE, defaultExt, initDir.c_str(), nullptr, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT | OFN_EXPLORER | flags, fileFilter); // OFN_EXPLORER needed, otherwise GetNextPathName buggy
   if (!windowTitle.empty())
      fileDlg.SetTitle(windowTitle.c_str());
   if (fileDlg.DoModal(GetHwnd()) == IDOK)
   {
      if (flags & OFN_ALLOWMULTISELECT)
      {
         // win32xx 10.3 GetNextPathName truncates at the first NUL, so parse lpstrFile
         // directly: "dir\0file1\0file2\0\0" for multiple files, full path otherwise.
         const char *pos = fileDlg.GetParameters().lpstrFile;
         const string dir(pos);
         pos += dir.length() + 1;
         if (*pos == '\0')
            filename.emplace_back(dir);
         else
            while (*pos != '\0')
            {
               const string name(pos);
               filename.emplace_back(dir + (dir.back() == '\\' ? "" : "\\") + name);
               pos += name.length() + 1;
            }
      }
      else
      {
         int pos = 0;
         while (pos != -1)
            filename.emplace_back(fileDlg.GetNextPathName(pos));
      }

      return true;
   }
   else
   {
      filename.emplace_back(string());

      return false;
   }
}

bool WinEditor::SaveFileDialog(const string& initDir, vector<string>& filename, const char* const fileFilter, const char* const defaultExt, const DWORD flags, const string& windowTitle) //!! use this all over the place and move to some standard header
{
   CFileDialog fileDlg(FALSE, defaultExt, initDir.c_str(), nullptr, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT | OFN_EXPLORER | flags, fileFilter); // OFN_EXPLORER needed, otherwise GetNextPathName buggy 
   if (!windowTitle.empty())
      fileDlg.SetTitle(windowTitle.c_str());
   if (fileDlg.DoModal(GetHwnd()) == IDOK)
   {
      int pos = 0;
      while (pos != -1)
         filename.emplace_back(fileDlg.GetNextPathName(pos));

      return true;
   }
   else
   {
      filename.emplace_back(string());

      return false;
   }
}

CDockProperty *WinEditor::GetPropertiesDocker()
{
      if (m_propertyDialog == nullptr || !m_dockProperties->IsWindow())
      {
         constexpr int dockStyle = DS_DOCKED_RIGHT | DS_CLIENTEDGE | DS_NO_CLOSE;
         m_dockProperties = (CDockProperty *)AddDockedChild(new CDockProperty(), dockStyle, 280, IDD_PROPERTY_DIALOG);
         assert(m_dockProperties->GetContainer());
         m_dockProperties->GetContainer()->SetHideSingleTab(TRUE);
         m_propertyDialog = m_dockProperties->GetContainProperties()->GetPropertyDialog();
      }
   return m_dockProperties;
}

CDockToolbar *WinEditor::GetToolbarDocker()
{
      if (m_dockToolbar == nullptr || !m_dockToolbar->IsWindow())
      {
         constexpr int dockStyle = DS_DOCKED_LEFT | DS_CLIENTEDGE | DS_NO_CLOSE;
         m_dockToolbar = (CDockToolbar *)AddDockedChild(new CDockToolbar(this), dockStyle, 110, IDD_TOOLBAR);
         assert(m_dockToolbar->GetContainer());
         m_dockToolbar->GetContainer()->SetHideSingleTab(TRUE);
         m_toolbarDialog = m_dockToolbar->GetContainToolbar()->GetToolbarDialog();
      }
   return m_dockToolbar;
}

void WinEditor::ResetAllDockers()
{
   const bool createNotes = m_dockNotes != nullptr;
   CloseAllDockers();
   // FIXME these are Windows only registry key. Move to g_settingsService.GetAppSettings(). ?
   // DeleteSubKey("Editor\\Dock Windows"s); // Old Win32xx
   // DeleteSubKey("Editor\\Dock Settings"s);// Win32xx 9+
   CreateDocker();
   if (createNotes)
      GetDefaultNotesDocker();
}

CDockNotes* WinEditor::GetDefaultNotesDocker()
{
   constexpr int dockStyle = DS_CLIENTEDGE;
   RECT rc;
   rc.left = 0;
   rc.top = 0;
   rc.right = 480;
   rc.bottom = 380;
   m_dockNotes = (CDockNotes *)AddUndockedChild(new CDockNotes(this), dockStyle, 200, rc, IDD_NOTES_DIALOG);
   assert(m_dockNotes->GetContainer());
   m_dockNotes->GetContainer()->SetHideSingleTab(TRUE);
   m_notesDialog = m_dockNotes->GetContainNotes()->GetNotesDialog();
   return m_dockNotes;
}

CDockNotes* WinEditor::GetNotesDocker()
{
   if (m_dockNotes != nullptr && !m_dockNotes->IsWindowEnabled())
   {
      m_dockNotes->ShowWindow();
      m_dockNotes->Enable();
   }
   return m_dockNotes;
}

CDockLayers *WinEditor::GetLayersDocker()
{
   if (m_dockLayers == nullptr || !m_dockLayers->IsWindow())
   {
      constexpr int dockStyle = DS_DOCKED_BOTTOM | DS_CLIENTEDGE | DS_NO_CLOSE;
      m_dockLayers = (CDockLayers *)GetPropertiesDocker()->AddDockedChild(new CDockLayers, dockStyle, 380, IDD_LAYERS);
      assert(m_dockLayers->GetContainer());
      m_dockLayers->GetContainer()->SetHideSingleTab(TRUE);
   }
   return m_dockLayers;
}

void WinEditor::CreateDocker()
{
   LoadDockRegistrySettings(DOCKER_REGISTRY_KEY);
   GetPropertiesDocker()->GetContainer()->SetHideSingleTab(TRUE);
   GetLayersDocker()->GetContainer()->SetHideSingleTab(TRUE);
   GetToolbarDocker()->GetContainer()->SetHideSingleTab(TRUE);
}

void WinEditor::SetPosCur(float x, float y)
{
   // display position 1st column in VP units
   char szT[256];
   sprintf_s(szT, std::size(szT), "%.4f, %.4f", x, y);
   ::SendMessage(m_hwndStatusBar, SB_SETTEXT, 0 | 0, (size_t)szT);

   // display converted position in separate status
   if (m_convertToUnit != 2) 
   {
       switch (m_convertToUnit)
       {
           case 0:
               sprintf_s(szT, std::size(szT), "%.2f, %.2f %s", ConvertToUnit(x), ConvertToUnit(y), " (inch)");
               break;
           case 1:
               sprintf_s(szT, std::size(szT), "%.2f, %.2f %s", ConvertToUnit(x), ConvertToUnit(y), " (mm)");
               break;
           default:
               assert(!"wrong unit");
               break;
       }
       ::SendMessage(m_hwndStatusBar, SB_SETTEXT, 0 | 2, (size_t)szT);
   }

   m_mouseCursorPosition.x = x;
   m_mouseCursorPosition.y = y;
}

void WinEditor::SetObjectPosCur(float x, float y)
{
   char szT[256];
   sprintf_s(szT, std::size(szT), "%.4f, %.4f", x, y);
   ::SendMessage(m_hwndStatusBar, SB_SETTEXT, 1 | 0, (size_t)szT);
}

void WinEditor::ClearObjectPosCur()
{
   ::SendMessage(m_hwndStatusBar, SB_SETTEXT, 1 | 0, (size_t)"");
}

float WinEditor::ConvertToUnit(const float value) const
{
   switch (m_convertToUnit)
   {
      case 0:
        return vpUnitsToInches(value);
      case 1:
        return vpUnitsToMillimeters(value);
      case 2:
        return value;
   }
   return 0;
}

void WinEditor::ReleasePropSel(const vector<IWinUIPart *> &pvsel)
{
   if (m_propertyDialog && m_propertyDialog->IsWindow())
      m_propertyDialog->ReleaseSelection(pvsel);
}

void WinEditor::SetPropSel(const vector<IWinUIPart *> &pvsel)
{
   if (m_propertyDialog && m_propertyDialog->IsWindow())
      m_propertyDialog->UpdateTabs(pvsel);
   if (const auto pt = GetActiveTableEditor(); pt && !g_pplayer)
      pt->SetFocus();
}

void WinEditor::RenameEditable(IEditable *editable, const string &name)
{
   const string oldName = editable->GetIScriptable()->m_name;
   if (name == oldName)
      return;

   // Mark for undo before changing anything, so that undo restores the old name (and the surface references below)
   PinTable *const pt = editable->GetPTable();
   PinTableWnd *const tableEditor = GetTableEditor(pt);
   tableEditor->BeginUndo();
   tableEditor->MarkForUndo(editable);

   editable->SetName(name);
   const string newName = editable->GetIScriptable()->m_name; // SetName may adjust it (length, uniqueness)
   if (newName == oldName)
   {
      tableEditor->EndUndo();
      tableEditor->DiscardUndo();
      return;
   }

   SetPropSel(tableEditor->GetMultiSelParts());
   GetLayersListDialog()->Update();

   pt->UpdateSurfaceReferences(editable, oldName, [tableEditor](IEditable *part) { tableEditor->MarkForUndo(part); });

   tableEditor->EndUndo();
   pt->SetDirtyDraw();
}

CMenu WinEditor::GetMainMenu(int id)
{
   const CMenu& cm = GetMenu();
   const int count = /*m_mainMenu*/cm.GetMenuItemCount();
   return /*m_mainMenu*/cm.GetSubMenu(id + ((count > NUM_MENUS) ? 1 : 0)); // MDI has added its stuff (table icon for first menu item)
}

class InfoDialog final : public CDialog
{
public:
   InfoDialog(const string &message)
      : CDialog(IDD_INFOTEXT)
      , m_message(message)
   {
   }

   BOOL OnInitDialog() override
   {
      SetDlgItemText(IDC_INFOTEXT_EDIT, m_message.c_str());
      return TRUE;
   }

   string m_message;
};

bool WinEditor::ParseCommand(const size_t code, const bool notify)
{
   // check if it's an Editable tool
   const ItemTypeEnum type = WinUIPartRegistry::TypeFromToolID((int)code);
   if (type != eItemInvalid)
   {
      m_ToolCur = (int)code;

      if (notify) // accelerator - mouse can be over table already
      {
         POINT pt;
         GetCursorPos(&pt);
         SetCursorPos(pt.x, pt.y);
      }
      return true;
   }

   /* a MDI client window starts with ID OPEN_MDI_TABLE_IDM and is incremented by Windows if a new window(table) is loaded 
      if the user switches a table (multiple tables are loaded) support up to MAX_OPEN_TABLES loaded tables here */
   assert(MAX_OPEN_TABLES == (LAST_MDI_TABLE_IDM-OPEN_MDI_TABLE_IDM+1));
   if (code >= OPEN_MDI_TABLE_IDM && code <= LAST_MDI_TABLE_IDM)
   {
      /* close all dialogs if the table is changed to prevent further issues */
      CloseAllDialogs();

      const CMenu mainMenu = GetMenu();
      // mark selected table as checked, all others as unchecked
      for (unsigned int i = OPEN_MDI_TABLE_IDM; i <= LAST_MDI_TABLE_IDM; ++i)
         mainMenu.CheckMenuItem(i, MF_BYCOMMAND | ((i == code) ? MF_CHECKED : MF_UNCHECKED));
   }

   switch (code)
   {
   case IDM_NEW:
   case ID_NEW_BLANKTABLE:
   case ID_NEW_EXAMPLETABLE:
   case ID_NEW_STRIPPEDTABLE:
   case ID_NEW_LIGHTSEQTABLE:
   {
      OpenNewTable(code);
      return true;
   }
   case ID_DELETE:
   {
      ProcessDeleteElement();
      return true;
   }
   case ID_TABLE_CAMERAMODE:
   case ID_TABLE_LIVEEDIT:
   case ID_TABLE_PLAY:
   {
      DoPlay(code == ID_TABLE_PLAY ? 0 : code == ID_TABLE_CAMERAMODE ? 1 : 2);
      return true;
   }
   case ID_TABLE_LOCK:
   {
      CComObject<PinTable> *const ptCur = GetActiveTable();
      if (ptCur)
      {
         PinTableWnd *const tableEditor = GetActiveTableEditor();
         if (ptCur->IsLocked())
         {
            if (IDYES
               == MessageBox("This table is locked to avoid modification.\n\nYou do not need to unlock it to adjust settings like the camera or rendering options.\n\nAre you sure you want "
                             "to unlock the table ?",
                  "Table Unlocking", MB_YESNO | MB_ICONINFORMATION))
            {
               tableEditor->StartUndo();
               ptCur->ToggleLock();
               tableEditor->StopUndo();
            }
         }
         else if (!ptCur->IsLocked())
         {
            if (IDYES == MessageBox("This will lock the table to prevent unexpected modifications.\n\nAre you sure you want to lock the table ?", "Table locking", MB_YESNO | MB_ICONINFORMATION))
            {
               tableEditor->StartUndo();
               ptCur->ToggleLock();
               tableEditor->StopUndo();
               string msg = ptCur->AuditTable(true);
               InfoDialog info(msg);
               info.DoModal();
            }
         }
         tableEditor->ClearMultiSel();
         SetPropSel(tableEditor->GetMultiSelParts());
         GetLayersListDialog()->ResetView();
         ToggleToolbar();
         SetEnableMenuItems();
         ptCur->SetDirtyDraw();
      }
      return true;
   }
   case ID_SCRIPT_SHOWIDE:
   case ID_EDIT_SCRIPT:
   {
      ToggleScriptEditor();
      return true;
   }
   case ID_EDIT_BACKGLASSVIEW:
   {
      ToggleBackglassView();
      return true;
   }
   case ID_EDIT_SEARCH:
   {
      ShowSearchSelect();
      return true;
   }
   case ID_EDIT_SETDEFAULTPHYSICS:
   {
      SetDefaultPhysics();
      break;
   }
   case ID_LOCK:
   {
      if (const auto ptCur = GetActiveTableEditor(); ptCur)
         ptCur->LockElements();
      return true;
   }
   case ID_EDIT_DRAWINGORDER_HIT:
   {
      //DialogBoxParam(m_instance, MAKEINTRESOURCE(IDD_DRAWING_ORDER), m_hwnd, DrawingOrderProc, 0);
      ShowDrawingOrderDialog(false);
      return true;
   }
   case ID_EDIT_DRAWINGORDER_SELECT:
   {
      //DialogBoxParam(m_instance, MAKEINTRESOURCE(IDD_DRAWING_ORDER), m_hwnd, DrawingOrderProc, 0);
      ShowDrawingOrderDialog(true);
      return true;
   }
   case ID_VIEW_SOLID:
   case ID_VIEW_OUTLINE:
   {
      SetViewSolidOutline(code);
      return true;
   }
   case ID_VIEW_GRID:
   {
      ShowGridView();
      return true;
   }
   case ID_VIEW_BACKDROP:
   {
      ShowBackdropView();
      return true;
   }
   case IDC_SELECT:
   case ID_TABLE_MAGNIFY:
   {
      m_ToolCur = (int)code;
      if (notify) // accelerator - mouse can be over table already
      {
         POINT pt;
         GetCursorPos(&pt);
         SetCursorPos(pt.x, pt.y);
      }
      return true;
   }
   case ID_ADD_CTRL_POINT:
   {
      AddControlPoint();
      return true;
   }
   case ID_ADD_SMOOTH_CTRL_POINT:
   {
      AddSmoothControlPoint();
      return true;
   }
   case IDM_SAVE:
   {
      SaveTable(false);
      return true;
   }
   case IDM_SAVEAS:
   {
      SaveTable(true);
      return true;
   }

   case RECENT_FIRST_MENU_IDM:
   case RECENT_FIRST_MENU_IDM + 1:
   case RECENT_FIRST_MENU_IDM + 2:
   case RECENT_FIRST_MENU_IDM + 3:
   case RECENT_FIRST_MENU_IDM + 4:
   case RECENT_FIRST_MENU_IDM + 5:
   case RECENT_FIRST_MENU_IDM + 6:
   case RECENT_FIRST_MENU_IDM + 7:
      OpenRecentFile(code);
      return true;

   case IDM_OPEN: LoadFile(); return true;

   case IDM_CLOSE:
   case SC_CLOSE:
      if (const auto ptCur = GetActiveTableEditor(); ptCur)
         CloseTable(ptCur);
      return true;

   case IDC_COPY:
      CopyPasteElement(COPY);
      return true;

   case IDC_PASTE:
      CopyPasteElement(PASTE);
      return true;

   case IDC_PASTEAT:
      CopyPasteElement(PASTE_AT);
      return true;

   case ID_EDIT_UNDO:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         ptCur->Undo();
      return true;

   case ID_FILE_EXPORT_BLUEPRINT:
      if (const auto pt = GetActiveTableEditor(); pt)
         pt->ExportBlueprint();
      return true;

   case ID_EXPORT_TABLEMESH:
   {
      ExportTableMesh();
      return true;
   }

   case ID_IMPORT_BACKDROPPOV:
      if (const auto ptCur = GetActiveTableEditor(); ptCur)
         ptCur->ImportBackdropPOV();
      return true;

   case ID_EXPORT_BACKDROPPOV:
      if (const auto ptCur = GetActiveTableEditor(); ptCur)
         ptCur->ExportBackdropPOV();
      return true;

   case ID_FILE_EXIT:
      PostMessage(WM_CLOSE, 0, 0);
      return true;

   case ID_EDIT_PHYSICSOPTIONS:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         ptCur->m_physicsOptDialog.DoModal(GetHwnd());
      return true;

   case ID_EDIT_EDITOROPTIONS:
      m_editorOptDialog.DoModal(GetHwnd());
      // refresh editor options that we may have changed
      LoadEditorSetupFromSettings();
      // force a screen refresh (it an active table is loaded)
      if (CComObject<PinTable> *const ptCur = GetActiveTable(); ptCur)
         ptCur->SetDirtyDraw();
      return true;

   case ID_TABLE_TABLEINFO:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         ptCur->m_tableInfoDialog.DoModal(GetHwnd());
      return true;

   case IDM_IMAGE_EDITOR:
   case ID_TABLE_IMAGEMANAGER:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         ShowSubDialog(ptCur->m_imageMngDlg, true);
      return true;

   case IDM_SOUND_EDITOR:
   case ID_TABLE_SOUNDMANAGER:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         ShowSubDialog(ptCur->m_soundMngDlg, true);
      return true;

   case IDM_MATERIAL_EDITOR:
   case ID_TABLE_MATERIALMANAGER:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         ShowSubDialog(ptCur->m_materialDialog, true);
      return true;

   case ID_TABLE_NOTES:
      if (GetNotesDocker() == nullptr || !GetNotesDocker()->IsWindow())
         GetDefaultNotesDocker();
      else
         GetNotesDocker()->ShowWindow();
      return true;

   case ID_TABLE_FONTMANAGER:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         /*const DWORD foo =*/ DialogBoxParam(m_instance, MAKEINTRESOURCE(IDD_FONTDIALOG), GetHwnd(), FontManagerProc, (size_t)ptCur);
      return true;

   case ID_TABLE_DIMENSIONMANAGER:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         ShowSubDialog(ptCur->m_dimensionDialog, true);
      return true;

   case IDM_COLLECTION_EDITOR:
   case ID_TABLE_COLLECTIONMANAGER:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         ShowSubDialog(ptCur->m_collectionMngDlg, true);
      return true;

   case ID_TABLE_RENDERPROBEMANAGER:
      if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
         ShowSubDialog(ptCur->m_renderProbeDialog, true);
      return true;

   case ID_PREFERENCES_SECURITYOPTIONS:
   {
      DialogBoxParam(m_instance, MAKEINTRESOURCE(IDD_SECURITY_OPTIONS), GetHwnd(), SecurityOptionsProc, 0);
      // refresh editor options that we may have changed
      LoadEditorSetupFromSettings();
      return true;
   }

   case ID_HELP_ABOUT:
      ShowSubDialog(m_aboutDialog, true);
      return true;

   case ID_WINDOW_CASCADE:
      MDICascade();
      return true;

   case ID_WINDOW_TILE:
      MDITile();
      return true;

   case ID_WINDOW_ARRANGEICONS:
      MDIIconArrange();
      return true;
   }
   return false;
}

void WinEditor::ToggleToolbar()
{
   if (m_toolbarDialog)
      m_toolbarDialog->EnableButtons();
}

void WinEditor::DoPlay(const int playMode)
{
   if (g_pplayer)
      return; // Can't play twice

   PinTableWnd *const tableEditor = GetActiveTableEditor();
   CComObject<PinTable> *const table = GetActiveTable(); //!! no const here because of CopyForPlay call below that changes some data implicitly inside
   if (tableEditor == nullptr || table == nullptr)
      return;

   if (playMode == 0 && g_settingsService.GetAppSettings().GetGlobal_ResetLogOnPlay())
      Logger::Truncate();

   PLOGI << "Starting Play mode [table: " << table->m_tableName << ", play mode: " << playMode << ']';

   // Create the player on a (shallow) copy of the table, that will be animated by the script, animations, ...
   PinTable *live_table = table->CopyForPlay();
   if (live_table == nullptr)
      return;

   Player::PlayMode sessionMode;
   switch (playMode)
   {
   case 0: sessionMode = Player::PlayMode::Play; break;
   case 1: sessionMode = Player::PlayMode::EditPOV; break;
   case 2: sessionMode = Player::PlayMode::LiveEdit; break;
   default:
      assert(false);
      sessionMode = Player::PlayMode::Play;
      break;
   }

   // The session loop takes a reference on the played table, released when the session ends. The
   // live table's own reference is kept for the settings copy back below.
   PinTable *sessionTable = live_table;
   sessionTable->AddRef();

   // Only show the load progress dialog when the editor window is not minimized
   {
      ProgressDialog loadProgress;
      if (!IsIconic())
      {
         loadProgress.Create(GetHwnd());
         loadProgress.ShowWindow(SW_SHOWNORMAL);
      }
      new Player(sessionTable, sessionMode, loadProgress);
      loadProgress.Destroy();
   }

   if (g_pplayer == nullptr)
   {
      sessionTable->Release();
      return;
   }

   tableEditor->EndAutoSaveCounter();
   GetPropertiesDocker()->EnableWindow(FALSE);
   GetLayersDocker()->EnableWindow(FALSE);
   GetToolbarDocker()->EnableWindow(FALSE);
   if (GetNotesDocker() != nullptr)
      GetNotesDocker()->EnableWindow(FALSE);
   if (const auto pt = GetActiveTableEditor(); pt)
      pt->EnableWindow(FALSE);

   // Switch to Player's main loop (needed to avoid interference between editor's Window Msg loop and player's specific msg loop, also Player has a fairly specific msg loop).
   // Consecutive sessions are run when the player ends on a session switch request (table switch to a
   // different base table, or a session restart like a VR play test from the live editor).
   bool appExitRequested = false;
   while (true)
   {
      g_pplayer->GameLoop();
      appExitRequested |= (g_pplayer->GetCloseState() == Player::CS_CLOSE_APP);
      Player::SessionSwitch sessionSwitch;
      const bool hasNext = g_pplayer->TakeTableSwitch(sessionSwitch);
      delete g_pplayer;
      assert(g_pplayer == nullptr);
      sessionTable->Release();
      if (!hasNext)
         break;
      sessionTable = sessionSwitch.table;
      // Only show the load progress dialog when the editor window is not minimized
      ProgressDialog loadProgress;
      if (!IsIconic())
      {
         loadProgress.Create(GetHwnd());
         loadProgress.ShowWindow(SW_SHOWNORMAL);
      }
      Player *const player = new Player(sessionTable, sessionSwitch.playMode, loadProgress, sessionSwitch.vr);
      loadProgress.Destroy();
      if (g_pplayer == nullptr)
      {
         sessionTable->Release();
         for (Player::StackedTable &stacked : sessionSwitch.suspended)
            stacked.table->Release();
         break;
      }
      player->AdoptSuspendedSessions(std::move(sessionSwitch.suspended));
      if (sessionSwitch.openEditor)
         player->m_liveUI->OpenEditorUI();
   }

   // Output windows are shared across the sessions of a play test, but not with the editor: destroy them, which also
   // restores a changed fullscreen display mode and the screensaver (released with the video subsystem)
#ifdef ENABLE_BGFX
   RenderDevice::ShutdownSharedBackend();
#endif
   VPX::Window::ShutdownSharedWindows();
   SDL_ShowCursor();

   // Play session ended with a request to close the application: go through the normal frame close path
   // (dirty-table prompts, settings persistence). Posted, so it is processed once the message loop resumes.
   if (appExitRequested)
      PostMessage(WM_CLOSE, 0, 0);

   // The table settings may have been edited during play (camera, rendering, ...), so copy them back to the editor table's settings
   table->GetSettings().Load(live_table->GetSettings());
   table->GetSettings().SetModified(live_table->GetSettings().IsModified());
   live_table->Release();

   GetPropertiesDocker()->EnableWindow();
   GetLayersDocker()->EnableWindow();
   GetToolbarDocker()->EnableWindow();
   if (GetNotesDocker() != nullptr)
      GetNotesDocker()->EnableWindow();
   ToggleToolbar();
   ShowWindow(SW_SHOW);
   SetForegroundWindow();

   table->SetDirtyDraw();
   tableEditor->RefreshProperties();
   tableEditor->BeginAutoSaveCounter();
   tableEditor->EnableWindow();
   tableEditor->SetFocus();
   tableEditor->SetActiveWindow();
}

bool WinEditor::LoadFile()
{
   const string& szInitialDir = g_settingsService.GetAppSettings().GetRecentDir_LoadDir();

   vector<string> filename;
   if (!OpenFileDialog(szInitialDir, filename, "Visual Pinball Tables (*.vpx)\0*.vpx\0Old Visual Pinball Tables(*.vpt)\0*.vpt\0", "vpx", 0, string()))
      return false;

   const size_t index = filename[0].find_last_of(PATH_SEPARATOR_CHAR);
   if (index != string::npos)
      g_settingsService.GetAppSettings().SetRecentDir_LoadDir(filename[0].substr(0, index), false);

   LoadFileName(PathFromString(filename[0])); // Native narrow path from the dialog

   return true;
}

void WinEditor::LoadFileName(const std::filesystem::path &filename)
{
   if (m_vtable.size() == MAX_OPEN_TABLES)
   {
      ShowError("Maximum amount of tables already loaded and open.");
      return;
   }

   if (!FileExists(filename))
   {
      ShowError("File not found \"" + PathToUTF8(filename) + '"');
      return;
   }

   CloseAllDialogs();

   PinTableMDI * const mdiTable = new PinTableMDI(this);
   PinTableWnd *const ppt = mdiTable->GetTableWnd();
   Win32ProgressBar feedback(GetApp()->GetInstanceHandle(), m_hwndStatusBar);
   const HRESULT hr = ppt->m_table->LoadGameFromFilename(filename, feedback);

   const bool hashing_error = (hr == APPX_E_BLOCK_HASH_INVALID || hr == APPX_E_CORRUPT_CONTENT);
   if (hashing_error)
      ShowError(LocalString(IDS_CORRUPTFILE).m_szbuffer);

   if (!SUCCEEDED(hr) && !hashing_error)
   {
      ShowError("This file does not exist, or is corrupt and failed to load.");

      delete mdiTable;
   }
   else
   {
      m_vtable.push_back(ppt);


      AddMDIChild(mdiTable);

      // make sure the load directory is the active directory
      const std::filesystem::path tablePath = PathFromFilename(filename);
      std::error_code cwdError; // Ignored, as before
      std::filesystem::current_path(tablePath, cwdError);

      PLOGI << "UI Post Load Start";

      g_settingsService.GetAppSettings().SetRecentDir_LoadDir(PathToString(tablePath), false);
      UpdateRecentFileList(filename);

      ppt->AddMultiSel(ppt->GetUIPart(ppt->m_table), false, true, false);
      GetLayersListDialog()->ResetView();
      ToggleToolbar();
      if (m_dockNotes != nullptr)
         m_dockNotes->Enable();

      SetFocus();

      const string &audit = ppt->m_table->AuditTable(true);
      if (audit.find(". Error:") != std::string::npos)
      {
         InfoDialog info("This table contains error(s) that need to be fixed to ensure correct play.\r\n\r\n" + audit);
         info.DoModal(GetHwnd());
      }

      PLOGI << "UI Post Load End";
   }
}

PinTableWnd* WinEditor::GetActiveTableEditor()
{
   if (const auto mdiTable = (PinTableMDI *)GetActiveMDIChild(); mdiTable && !m_unloadingTable)
      return mdiTable->GetTableWnd();
   return nullptr;
}

PinTableWnd *WinEditor::GetTableEditor(const PinTable *const table) const
{
   for (PinTableWnd *const editor : m_vtable)
      if (editor->m_table == table)
         return editor;
   return nullptr;
}

CComObject<PinTable>* WinEditor::GetActiveTable()
{
   if (const auto mdiTable = (PinTableMDI *)GetActiveMDIChild(); mdiTable && !m_unloadingTable && mdiTable->GetTableWnd())
      return mdiTable->GetTableWnd()->m_table;
   return nullptr;
}

bool WinEditor::CloseWhatIsPossible()
{
   while (!m_vtable.empty())
   {
      if (!CloseTable(m_vtable[0]))
         return false;
   }

   return true;
}

bool WinEditor::CloseTable(PinTableWnd *ppt)
{
   if (!ppt->GetMDITable()->CanClose())
      return false;

   m_unloadingTable = true;
   ppt->GetMDITable()->SendMessage(WM_SYSCOMMAND, SC_CLOSE, 0);
   m_unloadingTable = false;

   if (GetAllMDIChildren().empty())
   {
      ToggleToolbar();
      if (m_propertyDialog && m_propertyDialog->IsWindow())
         m_propertyDialog->DeleteAllTabs();
      if (m_notesDialog && m_notesDialog->IsWindow())
         m_notesDialog->Disable();
   }
   return true;
}

void WinEditor::SetEnableMenuItems()
{
   const auto editor = GetActiveTableEditor();

   // Set menu item to the correct state
   const CMenu mainMenu = GetMenu();

   mainMenu.CheckMenuItem(ID_EDIT_BACKGLASSVIEW, MF_BYCOMMAND | (m_desktopBackdropView ? MF_CHECKED : MF_UNCHECKED));

   // is there a valid table??
   constexpr UINT grayed = MF_BYCOMMAND | MF_GRAYED, enabled = MF_BYCOMMAND | MF_ENABLED;
   if (editor)
   {
      CComObject<PinTable> *const ptCur = editor->m_table;
      mainMenu.CheckMenuItem(ID_EDIT_SCRIPT, MF_BYCOMMAND | (editor->IsScriptEditorVisible() ? MF_CHECKED : MF_UNCHECKED));

      mainMenu.EnableMenuItem(IDM_CLOSE, enabled);
      mainMenu.EnableMenuItem(ID_EDIT_UNDO, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_EDIT_BACKGLASSVIEW, enabled);
      mainMenu.EnableMenuItem(ID_TABLE_PLAY, enabled);
      mainMenu.EnableMenuItem(ID_TABLE_CAMERAMODE, enabled);
      mainMenu.EnableMenuItem(ID_TABLE_LIVEEDIT, enabled);
      mainMenu.EnableMenuItem(ID_TABLE_LOCK, enabled);
      mainMenu.EnableMenuItem(ID_TABLE_MAGNIFY, enabled);
      mainMenu.EnableMenuItem(ID_TABLE_TABLEINFO, enabled);
      mainMenu.EnableMenuItem(ID_TABLE_DIMENSIONMANAGER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_TABLE_RENDERPROBEMANAGER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_EDIT_SEARCH, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_EDIT_DRAWINGORDER_HIT, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_EDIT_DRAWINGORDER_SELECT, ptCur->IsLocked() ? grayed : enabled);
      // enable/disable save options
      mainMenu.EnableMenuItem(IDM_SAVE, enabled);
      mainMenu.EnableMenuItem(IDM_SAVEAS, enabled);
      mainMenu.EnableMenuItem(ID_FILE_EXPORT_BLUEPRINT, enabled);
      mainMenu.EnableMenuItem(ID_EXPORT_TABLEMESH, enabled);
      mainMenu.EnableMenuItem(ID_EXPORT_BACKDROPPOV, enabled);
      mainMenu.EnableMenuItem(ID_IMPORT_BACKDROPPOV, ptCur->IsLocked() ? grayed : enabled);

      // enable/disable script option
      mainMenu.EnableMenuItem(ID_EDIT_SCRIPT, ptCur->IsLocked() ? grayed : enabled);

      // enable/disable managers options
      mainMenu.EnableMenuItem(ID_TABLE_SOUNDMANAGER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_TABLE_IMAGEMANAGER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_TABLE_FONTMANAGER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_TABLE_MATERIALMANAGER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_TABLE_COLLECTIONMANAGER, ptCur->IsLocked() ? grayed : enabled);

      // enable/disable editing options
      mainMenu.EnableMenuItem(ID_LOCK, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(IDC_COPY, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(IDC_PASTE, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(IDC_PASTEAT, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_DELETE, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_TABLE_NOTES, enabled);
      mainMenu.EnableMenuItem(ID_EDIT_SETDEFAULTPHYSICS, ptCur->IsLocked() ? grayed : enabled);

      // enable/disable insert tool
      mainMenu.EnableMenuItem(ID_INSERT_WALL, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_GATE, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_RAMP, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_FLIPPER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_PLUNGER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_BUMPER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_BALL, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_SPINNER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_TIMER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_TRIGGER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_LIGHT, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_KICKER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_TARGET, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_DECAL, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_TEXTBOX, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_DISPREEL, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_LIGHTSEQ, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_PRIMITIVE, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_FLASHER, ptCur->IsLocked() ? grayed : enabled);
      mainMenu.EnableMenuItem(ID_INSERT_RUBBER, ptCur->IsLocked() ? grayed : enabled);

      mainMenu.CheckMenuItem(ID_VIEW_SOLID, MF_BYCOMMAND | (ptCur->RenderSolid() ? MF_CHECKED : MF_UNCHECKED));
      mainMenu.CheckMenuItem(ID_VIEW_OUTLINE, MF_BYCOMMAND | (ptCur->RenderSolid() ? MF_UNCHECKED : MF_CHECKED));

      mainMenu.CheckMenuItem(ID_VIEW_GRID, MF_BYCOMMAND | (editor->GetDisplayGrid() ? MF_CHECKED : MF_UNCHECKED));
      mainMenu.CheckMenuItem(ID_VIEW_BACKDROP, MF_BYCOMMAND | (editor->GetDisplayBackdrop() ? MF_CHECKED : MF_UNCHECKED));

      mainMenu.EnableMenuItem(ID_EDIT_PHYSICSOPTIONS, enabled);
   }
   else
   {
      /* no valid table, disable a few items */
      mainMenu.EnableMenuItem(IDM_CLOSE, grayed);
      mainMenu.EnableMenuItem(IDM_SAVE, grayed);
      mainMenu.EnableMenuItem(IDM_SAVEAS, grayed);
      mainMenu.EnableMenuItem(ID_FILE_EXPORT_BLUEPRINT, grayed);
      mainMenu.EnableMenuItem(ID_EXPORT_TABLEMESH, grayed);
      mainMenu.EnableMenuItem(ID_EXPORT_BACKDROPPOV, grayed);
      mainMenu.EnableMenuItem(ID_IMPORT_BACKDROPPOV, grayed);

      mainMenu.EnableMenuItem(ID_LOCK, grayed);
      mainMenu.EnableMenuItem(ID_EDIT_UNDO, grayed);
      mainMenu.EnableMenuItem(IDC_COPY, grayed);
      mainMenu.EnableMenuItem(IDC_PASTE, grayed);
      mainMenu.EnableMenuItem(IDC_PASTEAT, grayed);
      mainMenu.EnableMenuItem(ID_DELETE, grayed);
      mainMenu.EnableMenuItem(ID_EDIT_SCRIPT, grayed);
      mainMenu.EnableMenuItem(ID_EDIT_BACKGLASSVIEW, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_NOTES, grayed);
      mainMenu.EnableMenuItem(ID_EDIT_SETDEFAULTPHYSICS, grayed);

      mainMenu.EnableMenuItem(ID_TABLE_PLAY, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_CAMERAMODE, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_LIVEEDIT, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_LOCK, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_SOUNDMANAGER, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_IMAGEMANAGER, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_FONTMANAGER, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_MATERIALMANAGER, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_COLLECTIONMANAGER, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_DIMENSIONMANAGER, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_RENDERPROBEMANAGER, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_TABLEINFO, grayed);
      mainMenu.EnableMenuItem(ID_TABLE_MAGNIFY, grayed);
      mainMenu.EnableMenuItem(ID_EDIT_SEARCH, grayed);
      mainMenu.EnableMenuItem(ID_EDIT_DRAWINGORDER_HIT, grayed);
      mainMenu.EnableMenuItem(ID_EDIT_DRAWINGORDER_SELECT, grayed);

      // enable/disable insert tool
      mainMenu.EnableMenuItem(ID_INSERT_WALL, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_GATE, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_RAMP, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_FLIPPER, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_PLUNGER, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_BUMPER, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_BALL, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_SPINNER, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_TIMER, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_TRIGGER, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_LIGHT, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_KICKER, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_TARGET, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_DECAL, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_TEXTBOX, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_DISPREEL, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_LIGHTSEQ, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_PRIMITIVE, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_FLASHER, grayed);
      mainMenu.EnableMenuItem(ID_INSERT_RUBBER, grayed);

      mainMenu.EnableMenuItem(ID_EDIT_PHYSICSOPTIONS, grayed);
   }
}

// The recent table list is shared with the live editor through the RecentDir.TableFileName settings, so it
// is read from them on each update instead of being cached (the live editor may have updated it meanwhile)
vector<std::filesystem::path> WinEditor::ReadRecentTables()
{
   vector<std::filesystem::path> recents;
   for (int i = 0; i < LAST_OPENED_TABLE_COUNT; i++)
   {
      const string& tableName = g_settingsService.GetAppSettings().GetRecentDir_TableFileName(i);
      if (!tableName.empty())
         recents.push_back(PathFromUTF8OrString(tableName)); // UTF-8, older versions stored native narrow paths
   }
   return recents;
}

// The live editor also records folder packs, which this editor can not open: they stay in the shared
// list but are not shown in the menu
vector<std::filesystem::path> WinEditor::GetMenuRecentTables(const vector<std::filesystem::path> &recents)
{
   vector<std::filesystem::path> tables;
   for (const std::filesystem::path &recent : recents)
      if (!DirExists(recent))
         tables.push_back(recent);
   return tables;
}

void WinEditor::UpdateRecentFileList(const std::filesystem::path &filename)
{
   const size_t old_count = m_recentTableList.size(); // Recent file items currently in the menu

   vector<std::filesystem::path> recents = ReadRecentTables();
   // if the loaded file name is a valid one then add it to the top of the list
   if (!filename.empty())
   {
      vector<std::filesystem::path> newList;
      newList.push_back(filename);

      for (const std::filesystem::path &tableName : recents)
      {
         if (tableName != newList[0] && newList.size() < LAST_OPENED_TABLE_COUNT) // does this file name already exist in the list?
            newList.push_back(tableName);
      }

      // write entries to the settings, as UTF-8 so that any path can be stored
      for (size_t i = 0; i < newList.size(); i++)
         g_settingsService.GetAppSettings().SetRecentDir_TableFileName(static_cast<int>(i), PathToUTF8(newList[i]), false);
      recents = std::move(newList);
   }
   m_recentTableList = GetMenuRecentTables(recents);

   // update the file menu to contain the last n recent loaded files
   const CMenu menuFile = GetMainMenu(FILEMENU);

   // delete all the recent file IDM's and the separator from this menu
   if (old_count > 0)
      for (UINT i = RECENT_FIRST_MENU_IDM; i <= RECENT_FIRST_MENU_IDM+(UINT)old_count; i++)
         menuFile.DeleteMenu(i, MF_BYCOMMAND);

   // must be at least 1 recent file in the list
   if (!m_recentTableList.empty())
   {
      // get the number of entries in the file menu
      // insert the items before the EXIT menu (assuming it is the last entry)
      int count = menuFile.GetMenuItemCount() - 1;

      // add in the list of recently accessed files
      for (size_t i = 0; i < m_recentTableList.size(); i++)
      {
         // now search for filenames with & and replace with && so that these display correctly, and add shortcut 1..X in front
         const wstring recentMenuname = MakeWString('&' + std::to_string(i+1) + "  " + string_replace_all(PathToUTF8(m_recentTableList[i]), '&', "&&"s));

         // set the IDM of this menu item
         // set up the menu info block (wide, to show any path)
         MENUITEMINFOW menuInfo = {};
         menuInfo.cbSize = sizeof(MENUITEMINFOW);
         menuInfo.fMask = MIIM_ID | MIIM_STRING | MIIM_STATE;
         menuInfo.fState = MFS_ENABLED;
         menuInfo.wID = RECENT_FIRST_MENU_IDM + (UINT)i;
         menuInfo.dwTypeData = const_cast<LPWSTR>(recentMenuname.c_str());
         menuInfo.cch = (UINT)recentMenuname.length();

         ::InsertMenuItemW(menuFile.GetHandle(), count, TRUE, &menuInfo);
         //or: menuFile.InsertMenu(count, MF_BYPOSITION | MF_ENABLED | MF_STRING, RECENT_FIRST_MENU_IDM + (UINT)i, recentMenuname);
         count++;
      }

      // add a separator onto the end
      MENUITEMINFO menuInfo = {};
      menuInfo.cbSize = sizeof(MENUITEMINFO);
      menuInfo.fMask = MIIM_ID | MIIM_TYPE | MIIM_STATE;
      menuInfo.fState = MFS_ENABLED;
      menuInfo.fType = MFT_SEPARATOR;
      menuInfo.wID = RECENT_FIRST_MENU_IDM + (UINT)m_recentTableList.size();

      menuFile.InsertMenuItem(count, menuInfo, TRUE);

      // update the menu bar
      DrawMenuBar();
   }
}

void WinEditor::PreCreate(CREATESTRUCT& cs)
{
   // do the base class stuff
   CWnd::PreCreate(cs);
   const int screenwidth = GetSystemMetrics(SM_CXSCREEN);  // width of primary monitor
   const int screenheight = GetSystemMetrics(SM_CYSCREEN); // height of primary monitor

   const int x = (screenwidth - MAIN_WINDOW_WIDTH) / 2;
   const int y = (screenheight - MAIN_WINDOW_HEIGHT) / 2;
   constexpr int width = MAIN_WINDOW_WIDTH;
   constexpr int height = MAIN_WINDOW_HEIGHT;

   cs.x = x; // set initial window placement
   cs.y = y;
   cs.cx = width;
   cs.cy = height;
   // specify a title bar and border with a window-menu on the title bar
   cs.style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_SIZEBOX | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
   cs.dwExStyle = WS_EX_CLIENTEDGE
              | WS_EX_CONTROLPARENT   // TAB key navigation
      //      | WS_EX_CONTEXTHELP     // doesn't work if WS_MINIMIZEBOX
                                      // or WS_MAXIMIZEBOX is specified
      ;
}

void WinEditor::PreRegisterClass(WNDCLASS& wc)
{
   wc.hIcon = LoadIcon(m_instance, MAKEINTRESOURCE(IDI_VPINBALL));
   wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
   wc.style = CS_DBLCLKS; //CS_NOCLOSE | CS_OWNDC;
   wc.lpszClassName = _T("VPinball");
   wc.lpszMenuName = _T("IDR_APPMENU");
}

void WinEditor::OnClose()
{
   // Reject close if player was not closed before
   if (g_pplayer)
      return;

   CComObject<PinTable> * const ptable = GetActiveTable();
   m_closing = true;

   if (ptable)
      while (ptable->m_savingActive)
         Sleep(THREADS_PAUSE);

   const bool allClosed = CloseWhatIsPossible();
   if (allClosed)
   {
      WINDOWPLACEMENT winpl;
      winpl.length = sizeof(winpl);

      if (GetWindowPlacement(winpl))
      {
         g_settingsService.GetAppSettings().SetEditor_WindowLeft((int)winpl.rcNormalPosition.left, false);
         g_settingsService.GetAppSettings().SetEditor_WindowTop((int)winpl.rcNormalPosition.top, false);
         g_settingsService.GetAppSettings().SetEditor_WindowRight((int)winpl.rcNormalPosition.right, false);
         g_settingsService.GetAppSettings().SetEditor_WindowBottom((int)winpl.rcNormalPosition.bottom, false);
         g_settingsService.GetAppSettings().SetEditor_WindowMaximized(!!IsZoomed(), false);
      }
      if (!IsIconic()) // otherwise the window/dock settings are screwed up and have to be manually restored each time
         SaveDockRegistrySettings(DOCKER_REGISTRY_KEY);

      CWnd::OnClose();
   }
   else
      m_closing = false;
}

void WinEditor::OnDestroy()
{
    PostMessage(WM_QUIT, 0, 0);
}

void WinEditor::ShowSubDialog(CDialog &dlg, const bool show)
{
   if (!dlg.IsWindow())
   {
      dlg.Create(GetHwnd());
      dlg.ShowWindow(show ? SW_SHOWNORMAL : SW_HIDE);
   }
   else
      dlg.SetForegroundWindow();
}


int WinEditor::OnCreate(CREATESTRUCT& cs)
{
   // OnCreate controls the way the frame is created.
   // Overriding CFrame::OnCreate is optional.
   // Uncomment the lines below to change frame options.

   //     UseIndicatorStatus(FALSE);    // Don't show keyboard indicators in the StatusBar
   //     UseMenuStatus(FALSE);         // Don't show menu descriptions in the StatusBar
   //     UseReBar(FALSE);              // Don't use a ReBar
   //     UseStatusBar(FALSE);          // Don't use a StatusBar
   //     UseThemes(FALSE);             // Don't use themes
   UseToolBar(FALSE);            // Don't use a ToolBar

   //m_mainMenu.LoadMenu(_T("IDR_APPMENU"));

   //SetFrameMenu(m_mainMenu);

   const int result = CMDIDockFrame::OnCreate(cs);

   SetWindowText(LocalString(IDS_PROJNAME).m_szbuffer);

   CreateDocker();

   return result;
}

LRESULT WinEditor::OnPaint(UINT msg, WPARAM wparam, LPARAM lparam)
{
   PAINTSTRUCT ps;
   const HDC hdc = BeginPaint(ps);
   const CRect rc = GetClientRect();
   SelectObject(hdc, GetStockObject(WHITE_BRUSH));
   PatBlt(hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, PATCOPY);
   EndPaint(ps);
   return 0;
}

// Called when window is initially updated to be able to perform initial setup of the window and its children
void WinEditor::OnInitialUpdate()
{
   LoadEditorSetupFromSettings();

   SetAccelerators(IDR_VPACCEL);

   m_hwndStatusBar = CreateStatusWindow(WS_CHILD | WS_VISIBLE, "", GetHwnd(), 1); // Create Status Line at the bottom

   static constexpr int foo[6] = { 120, 240, 400, 600, 800, 1400 };
   ::SendMessage(m_hwndStatusBar, SB_SETPARTS, 6, (size_t)foo); // Initialize Status bar with 6 empty cells

   SendMessage(WM_SIZE, 0, 0);         // Make our window relay itself out

   const int left = g_settingsService.GetAppSettings().GetEditor_WindowLeft();
   const int top = g_settingsService.GetAppSettings().GetEditor_WindowTop();
   const int right = g_settingsService.GetAppSettings().GetEditor_WindowRight();
   const int bottom = g_settingsService.GetAppSettings().GetEditor_WindowBottom();
   const bool maximized = g_settingsService.GetAppSettings().GetEditor_WindowMaximized();
   if (right > left && bottom > top)
   {
      WINDOWPLACEMENT winpl = {};
      winpl.length = sizeof(WINDOWPLACEMENT);

      GetWindowPlacement(winpl);

      winpl.rcNormalPosition.left = left;
      winpl.rcNormalPosition.top = top;
      winpl.rcNormalPosition.right = right;
      winpl.rcNormalPosition.bottom = bottom;

      if (maximized)
         winpl.showCmd |= SW_MAXIMIZE;
      else
         winpl.showCmd |= SW_SHOWNORMAL;

      SetWindowPlacement(winpl);
   }

   ShowWindow(SW_SHOW);

   UpdateRecentFileList(string()); // update the recent loaded file list

   //   InitTools();
   //   SetForegroundWindow();
   SetEnableMenuItems();
}

BOOL WinEditor::OnCommand(WPARAM wparam, LPARAM lparam)
{
   if (!ParseCommand(LOWORD(wparam), HIWORD(wparam) == 1))
   {
      const auto mdiTable = GetActiveMDIChild();
      if (mdiTable)
         mdiTable->SendMessage(WM_COMMAND, wparam, lparam);
      return FALSE;
   }
   return TRUE;
}

BOOL WinEditor::PreTranslateMessage(MSG& msg)
{
   if (msg.message >= WM_KEYFIRST && msg.message <= WM_KEYLAST)
   {
      // Hardcoded F2 accelerator directly handled here, to avoid bypassing F2 as a label edit request in layer list tree view
      // (Win32xx processes accelerators first, then PreTranslateMessage following window hierarchy)
      if (msg.message == WM_KEYDOWN && msg.wParam == VK_F2)
      {
         ParseCommand(IDM_SOUND_EDITOR, false);
         return true;
      }
   }
   return false;
}

LRESULT WinEditor::WndProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
   switch (uMsg)
   {
   case UWM_UPDATEWINDOWTITLE: ApplyWindowTitle(); return 0;

   case WM_ACTIVATE:
      if (LOWORD(wParam) != WA_INACTIVE)
         GetApp()->SetAccelerators(GetFrameAccel(), GetHwnd());
      break;

   case WM_INITMENUPOPUP:
      // Refresh the recent files from the shared settings before showing them (the live editor may have updated them)
      if (reinterpret_cast<HMENU>(wParam) == GetMainMenu(FILEMENU).GetHandle())
         UpdateRecentFileList({});
      break;

   case WM_KEYUP:
   {
      if (wParam == VK_ESCAPE)
      {
         if (m_ToolCur != IDC_SELECT)
            m_ToolCur = IDC_SELECT;
         if (const auto ptCur = GetActiveTableEditor(); ptCur)
            ptCur->SetMouseCursor();
      }
      return FinalWindowProc(uMsg, wParam, lParam);
   }
   case WM_TIMER:
   {
      if (const auto ptCur = GetActiveTableEditor(); ptCur)
      {
         switch (wParam)
         {
         case TIMER_ID_AUTOSAVE:
            ptCur->AutoSave();
            break;

         case TIMER_ID_CLOSE_TABLE:
            KillTimer(TIMER_ID_CLOSE_TABLE);
            CloseTable(ptCur);
            return 0;
         }
         return FinalWindowProc(uMsg, wParam, lParam);
      }
      break;
   }
   case WM_SIZE:
   {
      ::SendMessage(m_hwndStatusBar, WM_SIZE, 0, 0);
      break;
   }
   case WM_HELP:
   {
      ShowSubDialog(m_aboutDialog, true);
      return FinalWindowProc(uMsg, wParam, lParam);
   }

   default:
      break;
   }
   return WndProcDefault(uMsg, wParam, lParam);
}

LRESULT WinEditor::OnMDIActivated(UINT msg, WPARAM wparam, LPARAM lparam)
{
   if (m_dockNotes != nullptr)
      m_dockNotes->Refresh();
   const LRESULT result = CMDIFrameT::OnMDIActivated(msg, wparam, lparam);
   UpdateWindowTitle();
   return result;
}

LRESULT WinEditor::OnMDIDestroyed(UINT msg, WPARAM wparam, LPARAM lparam)
{
   if (GetAllMDIChildren().size() == 1)
      GetLayersListDialog()->SetActiveTable(nullptr);
   const LRESULT result = CMDIFrameT::OnMDIDestroyed(msg, wparam, lparam);
   UpdateWindowTitle();
   return result;
}

Win32xx::DockPtr WinEditor::NewDockerFromID(int id)
{
   switch (id)
   {
   case IDD_PROPERTY_DIALOG:
      assert(m_dockProperties == nullptr);
      m_dockProperties = new CDockProperty();
      m_propertyDialog = m_dockProperties->GetContainProperties()->GetPropertyDialog();
      return DockPtr(m_dockProperties);
   case IDD_TOOLBAR:
      assert(m_dockToolbar == nullptr);
      m_dockToolbar = new CDockToolbar(this);
      m_toolbarDialog = m_dockToolbar->GetContainToolbar()->GetToolbarDialog();
      return DockPtr(m_dockToolbar);
   case IDD_LAYERS:
      assert(m_dockLayers == nullptr);
      m_dockLayers = new CDockLayers();
      return DockPtr(m_dockLayers);
   //   case IDD_NOTES_DIALOG:
   //   {
   //      if (m_dockNotes == nullptr)
   //      {
      //         m_dockNotes = new CDockNotes(this);
      //         m_notesDialog = m_dockNotes->GetContainNotes()->GetNotesDialog();
      //      }
      //      return DockPtr(m_dockNotes);
      //   }
   }
   return nullptr;
}

int CALLBACK MyCompProc(LPARAM lSortParam1, LPARAM lSortParam2, LPARAM lSortOption)
{
   LVFINDINFO lvf;
   const SORTDATA *lpsd = (SORTDATA *)lSortOption;

   lvf.flags = LVFI_PARAM;
   lvf.lParam = lSortParam1;
   const int nItem1 = ListView_FindItem(lpsd->hwndList, -1, &lvf);

   lvf.lParam = lSortParam2;
   const int nItem2 = ListView_FindItem(lpsd->hwndList, -1, &lvf);

   char buf1[MAX_PATH], buf2[MAX_PATH];
   ListView_GetItemText(lpsd->hwndList, nItem1, lpsd->subItemIndex, buf1, std::size(buf1));
   ListView_GetItemText(lpsd->hwndList, nItem2, lpsd->subItemIndex, buf2, std::size(buf2));
   buf1[std::size(buf1)-1] = '\0';
   buf2[std::size(buf2)-1] = '\0';

   if (nItem2 == -1 || nItem1 == -1)
      return 0;
   if (lpsd->sortUpDown == 1)
      return ( lstrcmpi(buf1, buf2));
   else
      return (-lstrcmpi(buf1, buf2));
}

int CALLBACK MyCompProcIntValues(LPARAM lSortParam1, LPARAM lSortParam2, LPARAM lSortOption)
{
   LVFINDINFO lvf;
   const SORTDATA * const lpsd = (SORTDATA *)lSortOption;

   lvf.flags = LVFI_PARAM;
   lvf.lParam = lSortParam1;
   const int nItem1 = ListView_FindItem(lpsd->hwndList, -1, &lvf);
   lvf.lParam = lSortParam2;
   const int nItem2 = ListView_FindItem(lpsd->hwndList, -1, &lvf);

   char buf1[64];
   char buf2[64];
   ListView_GetItemText(lpsd->hwndList, nItem1, lpsd->subItemIndex, buf1, std::size(buf1));
   ListView_GetItemText(lpsd->hwndList, nItem2, lpsd->subItemIndex, buf2, std::size(buf2));
   buf1[std::size(buf1)-1] = '\0';
   buf2[std::size(buf2)-1] = '\0';
   int value1, value2;
   if(!try_parse_int(string(buf1), value1))
      value1 = 0;
   if(!try_parse_int(string(buf2), value2))
      value2 = 0;

   if (lpsd->sortUpDown == 1)
      return (value1 - value2);
   else
      return (value2 - value1);
}

int CALLBACK MyCompProcMemValues(LPARAM lSortParam1, LPARAM lSortParam2, LPARAM lSortOption)
{
   const SORTDATA * const lpsd = (SORTDATA *)lSortOption;
   const Texture * const t1 = (Texture *)lSortParam1;
   const Texture * const t2 = (Texture *)lSortParam2;
   const size_t t1_size = t1->GetEstimatedGPUSize();
   const size_t t2_size = t2->GetEstimatedGPUSize();
   if (lpsd->sortUpDown == 1)
      return (int)(t1_size - t2_size);
   else
      return (int)(t2_size - t1_size);
}

static constexpr int rgDlgIDFromSecurityLevel[] = { IDC_ACTIVEX0, IDC_ACTIVEX1, IDC_ACTIVEX2, IDC_ACTIVEX3, IDC_ACTIVEX4 };

INT_PTR CALLBACK SecurityOptionsProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
   switch (uMsg)
   {
   case WM_INITDIALOG:
   {
      const HWND hwndParent = GetParent(hwndDlg);
      RECT rcDlg;
      RECT rcMain;
      GetWindowRect(hwndParent, &rcMain);
      GetWindowRect(hwndDlg, &rcDlg);

      SetWindowPos(hwndDlg, nullptr,
         (rcMain.right + rcMain.left) / 2 - (rcDlg.right - rcDlg.left) / 2,
         (rcMain.bottom + rcMain.top) / 2 - (rcDlg.bottom - rcDlg.top) / 2,
         0, 0, SWP_NOOWNERZORDER | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE/* | SWP_NOMOVE*/);

      int security = g_settingsService.GetAppSettings().GetPlayer_SecurityLevel();
      if (security < 0 || security > 4)
         security = 0;

      const int buttonid = rgDlgIDFromSecurityLevel[security];

      SendMessage(GetDlgItem(hwndDlg, buttonid), BM_SETCHECK, BST_CHECKED, 0);

      const bool hangdetect = g_settingsService.GetAppSettings().GetPlayer_DetectHang();
      SendMessage(GetDlgItem(hwndDlg, IDC_HANGDETECT), BM_SETCHECK, hangdetect ? BST_CHECKED : BST_UNCHECKED, 0);

      return TRUE;
   }
   break;

   case WM_COMMAND:
   {
      switch (HIWORD(wParam))
      {
      case BN_CLICKED:
         switch (LOWORD(wParam))
         {
         case IDOK:
         {
            for (int i = 0; i < 5; i++)
            {
               const size_t checked = SendMessage(GetDlgItem(hwndDlg, rgDlgIDFromSecurityLevel[i]), BM_GETCHECK, 0, 0);
               if (checked == BST_CHECKED)
                  g_settingsService.GetAppSettings().SetPlayer_SecurityLevel(i, false);
            }

            const bool hangdetect = (SendMessage(GetDlgItem(hwndDlg, IDC_HANGDETECT), BM_GETCHECK, 0, 0) != 0);
            g_settingsService.GetAppSettings().SetPlayer_DetectHang(hangdetect, false);

            EndDialog(hwndDlg, TRUE);
         }
         break;

         case IDCANCEL:
            EndDialog(hwndDlg, FALSE);
            break;
         }
      }
   }
   break;

   case WM_CLOSE:
      EndDialog(hwndDlg, FALSE);
      break;
   }

   return FALSE;
}

INT_PTR CALLBACK FontManagerProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
   PinTableWnd *pt = (PinTableWnd *)GetWindowLongPtr(hwndDlg, GWLP_USERDATA);

   switch (uMsg)
   {
   case WM_INITDIALOG:
   {
      SetWindowLongPtr(hwndDlg, GWLP_USERDATA, lParam);

      LVCOLUMN lvcol = {};
      lvcol.mask = LVCF_TEXT | LVCF_WIDTH;
      const LocalString ls(IDS_NAME);
      lvcol.pszText = (LPSTR)ls.m_szbuffer; // = "Name";
      lvcol.cx = 100;
      ListView_InsertColumn(GetDlgItem(hwndDlg, IDC_SOUNDLIST), 0, &lvcol);

      const LocalString ls2(IDS_IMPORTPATH);
      lvcol.pszText = (LPSTR)ls2.m_szbuffer; // = "Import Path";
      lvcol.cx = 200;
      ListView_InsertColumn(GetDlgItem(hwndDlg, IDC_SOUNDLIST), 1, &lvcol);

      pt = (PinTableWnd *)GetWindowLongPtr(hwndDlg, GWLP_USERDATA);

      pt->ListFonts(GetDlgItem(hwndDlg, IDC_SOUNDLIST));

      return TRUE;
   }
   break;

   case WM_CLOSE:
      EndDialog(hwndDlg, FALSE);
      break;

   case WM_COMMAND:
      switch (HIWORD(wParam))
      {
      case BN_CLICKED:
         switch (LOWORD(wParam))
         {
         case IDOK:
            EndDialog(hwndDlg, TRUE);
            break;

         case IDCANCEL:
            EndDialog(hwndDlg, FALSE);
            break;

         case IDC_IMPORT:
         {
            const string& szInitialDir = g_settingsService.GetAppSettings().GetRecentDir_FontDir();
            vector<string> filename;
            if (pt->m_vpxEditor->OpenFileDialog(szInitialDir, filename, "Font Files (*.ttf)\0*.ttf\0", "ttf", 0))
            {
               const size_t index = filename[0].find_last_of(PATH_SEPARATOR_CHAR);
               if (index != string::npos)
                  g_settingsService.GetAppSettings().SetRecentDir_FontDir(filename[0].substr(0, index), false);

               pt->ImportFont(GetDlgItem(hwndDlg, IDC_SOUNDLIST), filename[0]);
            }
         }
         break;

         /*case IDC_RENAME:
         {
         int sel = ListView_GetNextItem(GetDlgItem(hwndDlg, IDC_SOUNDLIST), -1, LVNI_SELECTED);
         if (sel != -1)
         {
         SetFocus(GetDlgItem(hwndDlg, IDC_SOUNDLIST));
         HWND hwndFoo = ListView_EditLabel(GetDlgItem(hwndDlg, IDC_SOUNDLIST), sel);
         }
         }
         break;*/

         case IDC_DELETE:
         {
            const int sel = ListView_GetNextItem(GetDlgItem(hwndDlg, IDC_SOUNDLIST), -1, LVNI_SELECTED);
            if (sel != -1)
            {
               // TEXT
               const int ans = MessageBox(hwndDlg, "Are you sure you want to remove this font?", "Confirm Deletion", MB_YESNO | MB_DEFBUTTON2);
               if (ans == IDYES)
               {
                  LVITEM lvitem;
                  lvitem.mask = LVIF_PARAM;
                  lvitem.iItem = sel;
                  lvitem.iSubItem = 0;
                  ListView_GetItem(GetDlgItem(hwndDlg, IDC_SOUNDLIST), &lvitem);
                  PinFont * const ppf = (PinFont *)lvitem.lParam;
                  ListView_DeleteItem(GetDlgItem(hwndDlg, IDC_SOUNDLIST), sel);
                  pt->m_table->RemoveFont(ppf);
               }
            }
         }
         break;
         }
         break;
      }
      break;
   }

   return FALSE;
}


void WinEditor::ShowDrawingOrderDialog(bool select)
{
   if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
   {
      DrawingOrderDialog orderDlg(ptCur, select);
      orderDlg.DoModal();
   }
}

void WinEditor::CloseAllDialogs()
{
   for (PinTableWnd *const tableEditor : m_vtable)
      tableEditor->CloseAllDialogs();
   if (m_editorOptDialog.IsWindow())
      m_editorOptDialog.Destroy();
   if (m_aboutDialog.IsWindow())
      m_aboutDialog.Destroy();
}

void WinEditor::ToggleBackglassView()
{
   const bool show = !m_desktopBackdropView;
   m_desktopBackdropView = show;

   for (const auto ptT : m_vtable)
   {
      ptT->SetDefaultView();
      ptT->m_table->SetDirtyDraw();
   }

   if (PinTableWnd *const tableEditor = GetActiveTableEditor(); tableEditor)
      // Set selection to something in the new view (unless hiding table elements)
      tableEditor->AddMultiSel(tableEditor->GetUIPart(tableEditor->m_table), false, true, false);

   ToggleToolbar();
}

void WinEditor::ToggleScriptEditor()
{
   const auto editor = GetActiveTableEditor();
   if (editor)
   {
      const bool alwaysViewScript = g_settingsService.GetAppSettings().GetEditor_AlwaysViewScript();
      editor->SetScriptEditorVisible(alwaysViewScript || !editor->IsScriptEditorVisible());
   }
}

void WinEditor::ShowSearchSelect()
{
   if (PinTableWnd *const ptCur = GetActiveTableEditor(); ptCur)
      ptCur->ShowSearchSelectDlg();
}

void WinEditor::SetDefaultPhysics()
{
   PinTableWnd *const ptCur = GetActiveTableEditor();
   if (ptCur)
   {
      const int answ = MessageBox(LocalString(IDS_DEFAULTPHYSICS).m_szbuffer, "Continue?", MB_YESNO | MB_ICONWARNING);
      if (answ == IDYES)
      {
         ptCur->BeginUndo();
         for (IWinUIPart *const uiPart : ptCur->GetMultiSelParts())
            if (IEditable *const editable = uiPart->GetEditable(); editable)
               editable->SetDefaultPhysics(true);
         ptCur->EndUndo();
      }
   }
}

void WinEditor::SetViewSolidOutline(size_t viewId)
{
   CComObject<PinTable> * const ptCur = GetActiveTable();
   if (ptCur)
   {
      ptCur->m_renderSolid = (viewId == ID_VIEW_SOLID);
      GetMenu().CheckMenuItem(ID_VIEW_SOLID, MF_BYCOMMAND | (ptCur->RenderSolid() ? MF_CHECKED : MF_UNCHECKED));
      GetMenu().CheckMenuItem(ID_VIEW_OUTLINE, MF_BYCOMMAND | (ptCur->RenderSolid() ? MF_UNCHECKED : MF_CHECKED));

      ptCur->SetDirtyDraw();
      g_settingsService.GetAppSettings().SetEditor_RenderSolid(ptCur->m_renderSolid, false);
   }
}

void WinEditor::ShowGridView()
{
   auto ptCur = GetActiveTableEditor();
   if (ptCur)
   {
      ptCur->SetDisplayGrid(!ptCur->GetDisplayGrid());
      GetMenu().CheckMenuItem(ID_VIEW_GRID, MF_BYCOMMAND | (ptCur->GetDisplayGrid() ? MF_CHECKED : MF_UNCHECKED));
   }
}

void WinEditor::ShowBackdropView()
{
   if (const auto ptCur = GetActiveTableEditor(); ptCur)
   {
      ptCur->SetDisplayBackdrop(!ptCur->GetDisplayBackdrop());
      GetMenu().CheckMenuItem(ID_VIEW_BACKDROP, MF_BYCOMMAND | (ptCur->GetDisplayBackdrop() ? MF_CHECKED : MF_UNCHECKED));
   }
}

void WinEditor::AddControlPoint()
{
   const auto ptCur = GetActiveTableEditor();
   if (ptCur == nullptr)
      return;

   if (IWinUIPart *const psel = ptCur->GetSelectedItem(); psel != nullptr)
   {
      const POINT pt = ptCur->GetScreenPoint();
      const Vertex2D v = ptCur->TransformPoint(pt.x, pt.y);
      switch (psel->GetItemType())
      {
      case eItemRamp:
      {
         Ramp *const pRamp = (Ramp *)psel->GetEditable();
         ptCur->BeginUndo();
         ptCur->MarkForUndo(pRamp);
         pRamp->AddPoint(v, false);
         ptCur->EndUndo();
         if (pRamp->GetPTable())
            pRamp->GetPTable()->SetDirtyDraw();
         break;
      }
      case eItemLight:
      {
         Light *const pLight = (Light *)psel->GetEditable();
         ptCur->BeginUndo();
         ptCur->MarkForUndo(pLight);
         pLight->AddPoint(v, false);
         ptCur->EndUndo();
         if (pLight->GetPTable())
            pLight->GetPTable()->SetDirtyDraw();
         break;
      }
      case eItemSurface:
      {
         Surface *const pSurf = (Surface *)psel->GetEditable();
         ptCur->BeginUndo();
         ptCur->MarkForUndo(pSurf);
         pSurf->AddPoint(v, false);
         ptCur->EndUndo();
         if (pSurf->GetPTable())
            pSurf->GetPTable()->SetDirtyDraw();
         break;
      }
      case eItemRubber:
      {
         Rubber *const pRub = (Rubber *)psel->GetEditable();
         ptCur->BeginUndo();
         ptCur->MarkForUndo(pRub);
         pRub->AddPoint(v, false);
         ptCur->EndUndo();
         if (pRub->GetPTable())
            pRub->GetPTable()->SetDirtyDraw();
         break;
      }
      default:
         break;
      }
   }
}

void WinEditor::AddSmoothControlPoint()
{
   const auto ptCur = GetActiveTableEditor();
   if (ptCur == nullptr)
      return;

   if (IWinUIPart *const psel = ptCur->GetSelectedItem(); psel != nullptr)
   {
      const POINT pt = ptCur->GetScreenPoint();
      const Vertex2D v = ptCur->TransformPoint(pt.x, pt.y);
      switch (psel->GetItemType())
      {
      case eItemRamp:
      {
         Ramp *const pRamp = (Ramp *)psel->GetEditable();
         ptCur->BeginUndo();
         ptCur->MarkForUndo(pRamp);
         pRamp->AddPoint(v, true);
            ptCur->EndUndo();
            if (pRamp->GetPTable())
               pRamp->GetPTable()->SetDirtyDraw();
            break;
         }
         case eItemLight:
         {
            Light *const pLight = (Light *)psel->GetEditable();
            ptCur->BeginUndo();
            ptCur->MarkForUndo(pLight);
            pLight->AddPoint(v, true);
            ptCur->EndUndo();
            if (pLight->GetPTable())
               pLight->GetPTable()->SetDirtyDraw();
            break;
         }
         case eItemSurface:
         {
            Surface *const pSurf = (Surface *)psel->GetEditable();
            ptCur->BeginUndo();
            ptCur->MarkForUndo(pSurf);
            pSurf->AddPoint(v, true);
            ptCur->EndUndo();
            if (pSurf->GetPTable())
               pSurf->GetPTable()->SetDirtyDraw();
            break;
         }
         case eItemRubber:
         {
            Rubber *const pRub = (Rubber *)psel->GetEditable();
            ptCur->BeginUndo();
            ptCur->MarkForUndo(pRub);
         pRub->AddPoint(v, true);
         ptCur->EndUndo();
         if (pRub->GetPTable())
            pRub->GetPTable()->SetDirtyDraw();
         break;
      }
      default:
         break;
      }
   }
}

void WinEditor::ExportTableMesh()
{
   CComObject<PinTable> *const ptCur = GetActiveTable();
   if (ptCur == nullptr)
      return;

   //need to get a file name
   OPENFILENAME ofn = {};
   ofn.lStructSize = sizeof(OPENFILENAME);
   ofn.hInstance = GetApp()->GetInstanceHandle();
   ofn.hwndOwner = GetHwnd();
   // TEXT
   ofn.lpstrFilter = "Wavefront obj(*.obj)\0*.obj\0";

   std::filesystem::path objPath = ptCur->m_filename;
   objPath.replace_extension(".obj");
   char szObjFileName[MAXSTRING];
   strncpy_s(szObjFileName, std::size(szObjFileName), PathToString(objPath).c_str());
   ofn.lpstrFile = szObjFileName;
   ofn.nMaxFile = std::size(szObjFileName);
   ofn.lpstrDefExt = "obj";
   ofn.Flags = OFN_NOREADONLYRETURN | OFN_CREATEPROMPT | OFN_OVERWRITEPROMPT | OFN_EXPLORER;

   const int ret = GetSaveFileName(&ofn);

   // user cancelled
   if (ret == 0)
      return;

   if (!ptCur->ExportTableMesh(PathFromString(szObjFileName), m_desktopBackdropView)) // Native narrow path from the dialog
   {
      ShowError("The file \"" + PathToUTF8(PathFromString(szObjFileName)) + "\" could not be written.");
      return;
   }

   MessageBox("Export finished!", "Info", MB_OK | MB_ICONEXCLAMATION);
}

void WinEditor::SaveTable(const bool saveAs)
{
   if (CComObject<PinTable> *const ptCur = GetActiveTable(); ptCur != nullptr)
      SaveTable(ptCur, saveAs);
}

bool WinEditor::SaveTable(CComObject<PinTable> *const ptCur, const bool saveAs)
{
   // The table only takes the picked file as its file once saved (see PinTable::SaveAs)
   std::filesystem::path target = ptCur->m_filename;
   bool renamed = false;
   if (saveAs || ptCur->m_filename.empty())
   {
      // Need to get a file name: wide dialog, so that any file name can be used
      OPENFILENAMEW ofn = {};
      ofn.lStructSize = sizeof(OPENFILENAMEW);
      ofn.hInstance = GetApp()->GetInstanceHandle();
      ofn.hwndOwner = GetHwnd();
      ofn.lpstrFilter = L"Visual Pinball Tables (*.vpx)\0*.vpx\0";

      std::filesystem::path vpxPath = ptCur->m_filename;
      vpxPath.replace_extension(".vpx");
      wchar_t fileName[MAXSTRING];
      wcsncpy_s(fileName, std::size(fileName), vpxPath.c_str(), _TRUNCATE);
      ofn.lpstrFile = fileName;
      ofn.nMaxFile = static_cast<DWORD>(std::size(fileName));
      ofn.lpstrDefExt = L"vpx";
      ofn.Flags = OFN_NOREADONLYRETURN | OFN_CREATEPROMPT | OFN_OVERWRITEPROMPT | OFN_EXPLORER;

      {
         // First, use dir of current table
         std::filesystem::path initialDir = ptCur->m_filename.parent_path();
         // Or try with the standard last-used dir
         if (initialDir.empty())
         {
            Settings::SetRecentDir_LoadDir_Default(PathToString(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Tables)) + PATH_SEPARATOR_CHAR);
            initialDir = PathFromString(ptCur->GetSettings().GetRecentDir_LoadDir());
         }
         const std::wstring initialDirW = initialDir.wstring();
         ofn.lpstrInitialDir = initialDirW.c_str();

         const int ret = GetSaveFileNameW(&ofn);
         // user cancelled
         if (ret == 0)
            return false;
      }

      target = std::filesystem::path(fileName);
      renamed = true;
   }

   Win32ProgressBar feedback(GetApp()->GetInstanceHandle(), m_hwndStatusBar);
   SetActionCur(LocalString(IDS_SAVING).m_szbuffer);
   SetCursorCur(IDC_WAIT);
   const HRESULT hr = ptCur->SaveAs(target, feedback); // Reports its failures
   SetActionCur(string());
   SetCursorCur(IDC_ARROW);
   if (hr != S_OK)
      return false;
   if (PinTableWnd *const tableEditor = GetTableEditor(ptCur); tableEditor != nullptr)
      tableEditor->UpdateCaption(); // Changed by 'Save As', or by saving a .vpt table as .vpx
   if (ptCur == GetActiveTable())
      UpdateWindowTitle();
   UpdateRecentFileList(ptCur->m_filename);
   if (renamed)
      g_settingsService.GetAppSettings().SetRecentDir_LoadDir(PathToString(ptCur->m_filename.parent_path()), false); // save as new default, truncated after folder(s)
   return true;
}

void WinEditor::OpenNewTable(size_t tableId)
{
   if (m_vtable.size() == MAX_OPEN_TABLES)
   {
      ShowError("Maximum amount of tables already loaded and open.");
      return;
   }

   PinTableMDI * const mdiTable = new PinTableMDI(this);
   CComObject<PinTable> *const ppt = mdiTable->GetTable();
   string path;
   switch (tableId)
   {
   case ID_NEW_EXAMPLETABLE: path = "exampleTable.vpz"sv; break;
   case ID_NEW_STRIPPEDTABLE: path = "strippedTable.vpz"sv; break;
   case ID_NEW_LIGHTSEQTABLE: path = "lightSeqTable.vpz"sv; break;
   case ID_NEW_BLANKTABLE:
   default: path = "blankTable.vpz"sv;
   }
   ppt->m_glassTopHeight = ppt->m_glassBottomHeight = 210;
   for (int i = 0; i < 16; i++)
      ppt->m_rgcolorcustom[i] = RGB(0, 0, 0);
   Win32ProgressBar feedback(GetApp()->GetInstanceHandle(), m_hwndStatusBar);
   ppt->LoadGameFromFilename(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, path), feedback);
   ppt->m_title = LocalString(IDS_TABLE).m_szbuffer /*"Table"*/ + std::to_string(m_NextTableID);
   m_NextTableID++;
   ppt->GetSettings().SetIniPath(std::filesystem::path());
   ppt->m_filename.clear();

   m_vtable.push_back(mdiTable->GetTableWnd());
   AddMDIChild(mdiTable);
   mdiTable->GetTableWnd()->AddMultiSel(mdiTable->GetTableWnd()->GetUIPart(mdiTable->GetTable()), false, true, false);
   GetLayersListDialog()->ResetView();
   ToggleToolbar();
   if (m_dockNotes != nullptr)
      m_dockNotes->Enable();

   SetFocus();
}

void WinEditor::ProcessDeleteElement()
{
   if (const auto ptCur = GetActiveTableEditor(); ptCur)
      ptCur->DeleteSelection();
}

void WinEditor::OpenRecentFile(const size_t menuId)
{
   // get the index into the recent list menu
   const size_t Index = menuId - RECENT_FIRST_MENU_IDM;
   if (Index >= m_recentTableList.size())
      return;
   const std::filesystem::path filename = m_recentTableList[Index]; // A copy, as loading updates the list
   LoadFileName(filename);
}

void WinEditor::CopyPasteElement(const CopyPasteModes mode)
{
   const auto ptCur = GetActiveTableEditor();
   if (ptCur && !ptCur->m_table->IsLocked())
   {
      const POINT ptCursor = ptCur->GetScreenPoint();
      switch (mode)
      {
      case COPY:
      {
         ptCur->Copy(ptCursor.x, ptCursor.y);
         break;
      }
      case PASTE:
      {
         ptCur->Paste(false, ptCursor.x, ptCursor.y);
         break;
      }
      case PASTE_AT:
      {
         ptCur->Paste(true, ptCursor.x, ptCursor.y);
         break;
      }
      default:
         break;
      }
   }
}
