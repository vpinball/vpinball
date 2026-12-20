// license:GPLv3+

#include "core/stdafx.h"
#include "SoundDialog.h"

#include "core/VPApp.h"
#include "parts/pintable.h"
#include "ui/win/PinTableWnd.h"
#include "ui/win/resource.h"
#include "ui/win/WinEditor.h"


typedef struct _tagSORTDATA
{
   HWND hwndList;
   int subItemIndex;
   int sortUpDown;
} SORTDATA;

extern SORTDATA SortData;
extern int CALLBACK MyCompProc( LPARAM lSortParam1, LPARAM lSortParam2, LPARAM lSortOption );
int SoundDialog::m_columnSortOrder;

SoundDialog::SoundDialog(PinTableWnd *tableEditor)
   : CDialog(IDD_SOUNDDIALOG)
   , m_tableEditor(tableEditor)
   , hSoundList(nullptr)
{
   m_columnSortOrder = 1;
}

SoundDialog::~SoundDialog()
{
}

void SoundDialog::OnDestroy()
{
   CDialog::OnDestroy();
}

void SoundDialog::OnClose()
{
   m_audioPlayer = nullptr;
   SavePosition();
   CDialog::OnClose();
}

static int GetSystemDPI()
{
	const CClientDC clientDC(nullptr);
	const int ret = clientDC.GetDeviceCaps(LOGPIXELSX);// clientDC.GetDeviceCaps(LOGPIXELSY)
	return ret;
}

static int GetDPI()
{
	static const int dpi = GetSystemDPI();
	return dpi;
}

static int DPIValue(int value)
{
	return MulDiv(value, GetDPI(), 96);
}

BOOL SoundDialog::OnInitDialog()
{
   m_audioPlayer = std::make_unique<VPX::AudioPlayer>(g_settingsService.GetAppSettings().GetPlayer_SoundDeviceBG(), g_settingsService.GetAppSettings().GetPlayer_SoundDevice(),
      static_cast<VPX::SoundConfigTypes>(g_settingsService.GetAppSettings().GetPlayer_Sound3D()),
      static_cast<VPX::BackglassConfigTypes>(g_settingsService.GetAppSettings().GetPlayer_Sound3DBackglass()), g_settingsService.GetAppSettings().GetPlayer_SoundDeviceHaptic(),
      static_cast<VPX::SoundConfigTypes>(g_settingsService.GetAppSettings().GetPlayer_Sound3DHaptic()));

   const HWND toolTipHwnd = CreateWindowEx(0, TOOLTIPS_CLASS, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_BALLOON, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, GetHwnd(), nullptr,
      GetApp()->GetInstanceHandle(), nullptr);
   hSoundList = GetDlgItem(IDC_SOUNDLIST).GetHwnd();
   AddToolTip("Import a new sound from a file.", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_IMPORT).GetHwnd());
   AddToolTip("ReImport selected sound(s) using the existing file path(s).", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_REIMPORT).GetHwnd());
   AddToolTip("ReImport selected sound (using a different file path).", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_REIMPORTFROM).GetHwnd());
   AddToolTip("Delete the selected sound(s).", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_DELETE_SOUND).GetHwnd());
   AddToolTip("Rename the selected sound.", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_RENAME).GetHwnd());
   AddToolTip("Play the selected sound to preview it.", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_PLAY).GetHwnd());
   AddToolTip("Stop playing the selected sound.", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_STOP).GetHwnd());
   AddToolTip("Export the selected sound(s).", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_SNDEXPORT).GetHwnd());
   AddToolTip("Toggle the sound to play through Table vs Backglass speakers for the selected sound(s).", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_SNDTOBG).GetHwnd());
   AddToolTip("Set the volume, left/right (pan) and front/back (fade) sound position for the selected sound(s).", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_SNDPOSITION).GetHwnd());
   AddToolTip("The 'Name' value from the list will be used when exporting instead of the file name from the 'Import Path'.", GetHwnd(), toolTipHwnd,
      GetDlgItem(IDC_CHECK_RENAME_ON_EXPORT).GetHwnd());
   AddToolTip("Click 'OK' to close this window.", GetHwnd(), toolTipHwnd, GetDlgItem(IDC_OK).GetHwnd());
   m_resizer.Initialize(GetHwnd(), CRect(0, 0, 514, 231));
   m_resizer.AddChild(hSoundList, CResizer::topleft, RD_STRETCH_WIDTH | RD_STRETCH_HEIGHT);
   m_resizer.AddChild(GetDlgItem(IDC_IMPORT).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_REIMPORT).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_REIMPORTFROM).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_DELETE_SOUND).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_RENAME).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_PLAY).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STOP).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_SNDEXPORT).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_SNDTOBG).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_SNDPOSITION).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_CHECK_RENAME_ON_EXPORT).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_STATIC).GetHwnd(), CResizer::topright, 0);
   m_resizer.AddChild(GetDlgItem(IDC_OK).GetHwnd(), CResizer::topright, 0);

   LoadPosition();

   m_columnSortOrder = 1;

   ListView_SetExtendedListViewStyle(hSoundList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
   LVCOLUMN lvcol = { };
   lvcol.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
   const LocalString ls(IDS_NAME);
   lvcol.pszText = (LPSTR)ls.m_szbuffer; // = "Name";
   lvcol.cx = DPIValue(150);
   ListView_InsertColumn(hSoundList, 0, &lvcol);

   const LocalString ls2(IDS_IMPORTPATH);
   lvcol.pszText = (LPSTR)ls2.m_szbuffer; // = "Import Path";
   lvcol.cx = DPIValue(200);
   ListView_InsertColumn(hSoundList, 1, &lvcol);

   lvcol.pszText = (LPSTR) "Output"; //!! use LocalString
   lvcol.cx = DPIValue(80);
   ListView_InsertColumn(hSoundList, 2, &lvcol);

   lvcol.pszText = (LPSTR) "Pan"; //!! use LocalString
   lvcol.cx = DPIValue(40);
   ListView_InsertColumn(hSoundList, 3, &lvcol);

   lvcol.pszText = (LPSTR) "Fade"; //!! use LocalString
   lvcol.cx = DPIValue(40);
   ListView_InsertColumn(hSoundList, 4, &lvcol);

   lvcol.pszText = (LPSTR) "Vol"; //!! use LocalString
   lvcol.cx = DPIValue(40);
   ListView_InsertColumn(hSoundList, 5, &lvcol);

   lvcol.pszText = (LPSTR) "Freq"; //!! use LocalString
   lvcol.cx = DPIValue(50);
   ListView_InsertColumn(hSoundList, 6, &lvcol);

   lvcol.pszText = (LPSTR) "Chan."; //!! use LocalString
   lvcol.cx = DPIValue(30);
   ListView_InsertColumn(hSoundList, 7, &lvcol);

   lvcol.pszText = (LPSTR) "Length"; //!! use LocalString
   lvcol.cx = DPIValue(70);
   ListView_InsertColumn(hSoundList, 8, &lvcol);

   ListSounds();

   ListView_SetItemState(hSoundList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
   GotoDlgCtrl(hSoundList);

   return FALSE;
}

void SoundDialog::ListSounds()
{
   ListView_DeleteAllItems(hSoundList);
   if (CCO(PinTable) *const pt = m_tableEditor->m_table)
      for (const auto sound : pt->m_vsound)
         AddListSound(sound);
}

int SoundDialog::AddListSound(const VPX::Sound *const pps)
{
   LVITEM lvitem;
   lvitem.mask = LVIF_DI_SETITEM | LVIF_TEXT | LVIF_PARAM;
   lvitem.iItem = 0;
   lvitem.iSubItem = 0;
   lvitem.pszText = (LPSTR)pps->GetName().c_str();
   lvitem.lParam = (size_t)pps;

   const int index = ListView_InsertItem(hSoundList, &lvitem);

   ListView_SetItemText_Safe(hSoundList, index, 1, PathToString(pps->GetImportPath()).c_str());

   const string pan = f2sz(dequantizeSignedPercent(pps->GetPan()));
   ListView_SetItemText_Safe(hSoundList, index, 3, pan.c_str());
   const string frontRear = f2sz(dequantizeSignedPercent(pps->GetFrontRearFade()));
   ListView_SetItemText_Safe(hSoundList, index, 4, frontRear.c_str());
   const string volume = f2sz(dequantizeSignedPercent(pps->GetVolume()));
   ListView_SetItemText_Safe(hSoundList, index, 5, volume.c_str());

   auto infos = m_audioPlayer->GetSoundInformations(pps);
   ListView_SetItemText_Safe(hSoundList, index, 6, std::to_string(infos.sampleFrequency).c_str());
   ListView_SetItemText_Safe(hSoundList, index, 7, std::to_string(infos.nChannels).c_str());
   ListView_SetItemText_Safe(hSoundList, index, 8, f2sz(infos.lengthInSeconds).c_str());

   switch (pps->GetOutputTarget())
   {
   case VPX::SNDOUT_BACKGLASS:
      ListView_SetItemText_Safe(hSoundList, index, 2, "Backglass");
      break;
   case VPX::SNDOUT_TABLE:
      ListView_SetItemText_Safe(hSoundList, index, 2, infos.nChannels != 1 ? "** Table **" : "Table");
      break;
   default:
      assert(false);
      ListView_SetItemText_Safe(hSoundList, index, 2, "Table");
      break;
   }

   return index;
}

INT_PTR SoundDialog::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    m_resizer.HandleMessage(uMsg, wParam, lParam);
    CCO(PinTable) *const pt = m_tableEditor->m_table;

    switch(uMsg)
    {
        case WM_NOTIFY:
        {
            const LPNMHDR pnmhdr = (LPNMHDR)lParam;
            if (wParam == IDC_SOUNDLIST)
            {
                const LPNMLISTVIEW lpnmListView = (LPNMLISTVIEW)lParam;
                if (lpnmListView->hdr.code == LVN_COLUMNCLICK)
                {
                    const int columnNumber = lpnmListView->iSubItem;
                    if (m_columnSortOrder == 1)
                       m_columnSortOrder = 0;
                    else
                       m_columnSortOrder = 1;
                    SortData.hwndList = hSoundList;
                    SortData.subItemIndex = columnNumber;
                    SortData.sortUpDown = m_columnSortOrder;
                    ListView_SortItems( SortData.hwndList, MyCompProc, &SortData );
                }
            }
            switch(pnmhdr->code)
            {
                case LVN_ENDLABELEDIT:
                {
                    NMLVDISPINFO *const pinfo = (NMLVDISPINFO *)lParam;
                    if (pinfo->item.pszText == nullptr || pinfo->item.pszText[0] == '\0')
                        return FALSE;
                    ListView_SetItemText_Safe(hSoundList, pinfo->item.iItem, 0, pinfo->item.pszText);
                    LVITEM lvitem;
                    lvitem.mask = LVIF_PARAM;
                    lvitem.iItem = pinfo->item.iItem;
                    lvitem.iSubItem = 0;
                    ListView_GetItem( hSoundList, &lvitem );
                    VPX::Sound *const pps = (VPX::Sound *)lvitem.lParam;
                    pps->SetName(pinfo->item.pszText);
                    if (pt)
                       pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
                    return TRUE;
                }
                break;

                case LVN_ITEMCHANGING:
                {
                   NMLVDISPINFO *const pinfo = (NMLVDISPINFO *)lParam;
                   LVITEM lvitem;
                   lvitem.mask = LVIF_PARAM;
                   lvitem.iItem = pinfo->item.iItem;
                   lvitem.iSubItem = 0;
                   ListView_GetItem(hSoundList, &lvitem);
                   m_audioPlayer->StopSound((VPX::Sound *)lvitem.lParam);
                   return TRUE;
                }

                case LVN_ITEMCHANGED:
                {
                    const int count = ListView_GetSelectedCount( hSoundList );
                    const BOOL enable = !(count > 1);
                    GetDlgItem(IDC_REIMPORTFROM).EnableWindow( enable );
                    GetDlgItem(IDC_RENAME).EnableWindow( enable );
                    GetDlgItem(IDC_PLAY).EnableWindow( enable );
                    GetDlgItem(IDC_STOP).EnableWindow( false );
                }
                break;
            }
        }
        break;
    }
    return DialogProcDefault( uMsg, wParam, lParam );
}

BOOL SoundDialog::OnCommand( WPARAM wParam, LPARAM lParam )
{
    UNREFERENCED_PARAMETER( lParam );

    switch(LOWORD( wParam ))
    {
        case IDC_IMPORT: Import(); break;
        case IDC_REIMPORT: ReImport(); break;
        case IDC_REIMPORTFROM: ReImportFrom(); break;
        case IDC_SNDEXPORT: Export(); break;
        case IDC_SNDTOBG: SoundToBG(); break;
        case IDC_SNDPOSITION: SoundPosition(); break;
        case IDC_DELETE_SOUND: DeleteSound(); break;
        case IDC_OK: SavePosition(); CDialog::OnOK(); break;
        case IDC_STOP:
        {
            const int sel = ListView_GetNextItem(hSoundList, -1, LVNI_SELECTED);
            if (sel != -1)
            {
                LVITEM lvitem;
                lvitem.mask = LVIF_PARAM;
                lvitem.iItem = sel;
                lvitem.iSubItem = 0;
                ListView_GetItem( hSoundList, &lvitem );
                m_audioPlayer->StopSound((VPX::Sound *)lvitem.lParam);
                GetDlgItem(IDC_STOP).EnableWindow(false);
            }
            break;
        }
        case IDC_PLAY:
        {
            const int sel = ListView_GetNextItem(hSoundList, -1, LVNI_SELECTED);
            if (sel != -1)
            {
                LVITEM lvitem;
                lvitem.mask = LVIF_PARAM;
                lvitem.iItem = sel;
                lvitem.iSubItem = 0;
                ListView_GetItem( hSoundList, &lvitem );
                m_audioPlayer->PlaySound((VPX::Sound *)lvitem.lParam, 1.0f, 0.0f, 0, 0.f, 0.f, 0, false, false);
                GetDlgItem(IDC_STOP).EnableWindow(TRUE);
            }
            break;
        }
        case IDC_RENAME:
        {
            const int sel = ListView_GetNextItem( hSoundList, -1, LVNI_SELECTED );
            if (sel != -1)
            {
                ::SetFocus( hSoundList );
                ListView_EditLabel( hSoundList, sel );
            }
            break;
        }
        default: return FALSE;
    }

    return TRUE;
}

void SoundDialog::OnOK()
{
   // do not call CDialog::OnOk() here because if you rename sounds keys like backspace or escape in rename mode cause an IDOK message and this function is called
}

void SoundDialog::OnCancel()
{
   SavePosition();
   CDialog::OnCancel();
}

void SoundDialog::Import()
{
   CCO(PinTable) *const pt = m_tableEditor->m_table;

   if (pt == nullptr)
      return;

   const string& szInitialDir = g_settingsService.GetAppSettings().GetRecentDir_SoundDir();

   vector<string> szFileName;
   if (m_tableEditor->m_vpxEditor->OpenFileDialog(szInitialDir, szFileName, "Sound Files (.wav/.ogg/.opus/.mp3/.flac)\0*.wav;*.ogg;*.opus;*.mp3;*.flac\0", "mp3", OFN_EXPLORER | OFN_ALLOWMULTISELECT))
   {
      g_settingsService.GetAppSettings().SetRecentDir_SoundDir(PathToString(std::filesystem::path(szFileName[0]).parent_path()), false);
      for (const string &file : szFileName)
         if (VPX::Sound* sound = pt->ImportSound(file))
            ListView_SetItemState(hSoundList, AddListSound(sound), LVIS_SELECTED, LVIS_SELECTED);

      pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
   }

   SetFocus();
}

void SoundDialog::ReImport()
{
   CCO(PinTable) *const pt = m_tableEditor->m_table;
   const int count = ListView_GetSelectedCount(hSoundList);
   if (count > 0)
   {
      const int ans = MessageBox(LocalString(IDS_REPLACESOUND).m_szbuffer /*"Are you sure you want to remove this image?"*/, "Confirm Reimport", MB_YESNO | MB_DEFBUTTON2);
      if (ans == IDYES)
      {
         int sel = ListView_GetNextItem(hSoundList, -1, LVNI_SELECTED);
         while (sel != -1)
         {
            LVITEM lvitem;
            lvitem.mask = LVIF_PARAM;
            lvitem.iItem = sel;
            lvitem.iSubItem = 0;
            ListView_GetItem(hSoundList, &lvitem);
            VPX::Sound *const pps = (VPX::Sound *)lvitem.lParam;

            const auto &importPath = pps->GetImportPath();
            if (std::filesystem::exists(importPath))
            {
               m_audioPlayer->ReleaseSound(pps); // The dialog's own players decode the data replaced below
               pt->ReImportSound(pps, importPath);
               pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
            }
            else
               MessageBox(PathToString(importPath).c_str(), "FILE NOT FOUND!", MB_OK);

            sel = ListView_GetNextItem(hSoundList, sel, LVNI_SELECTED);
         }
      }
      //pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
   }
    SetFocus();
}

void SoundDialog::ReImportFrom()
{
   CCO(PinTable) *const pt = m_tableEditor->m_table;
   const int sel = ListView_GetNextItem(hSoundList, -1, LVNI_SELECTED);
   if (sel != -1)
   {
      const int ans = MessageBox(LocalString(IDS_REPLACESOUND).m_szbuffer /*"Are you sure you want to replace this sound with a new one?"*/, "Confirm Reimport", MB_YESNO | MB_DEFBUTTON2);
      if (ans == IDYES)
      {
         const string &szInitialDir = g_settingsService.GetAppSettings().GetRecentDir_SoundDir();

         vector<string> szFileName;
         if (m_tableEditor->m_vpxEditor->OpenFileDialog(szInitialDir, szFileName, "Sound Files (.wav/.ogg/.opus/.mp3/.flac)\0*.wav;*.ogg;*.opus;*.mp3;*.flac\0", "mp3", 0))
         {
            LVITEM lvitem;
            lvitem.mask = LVIF_PARAM;
            lvitem.iItem = sel;
            lvitem.iSubItem = 0;
            ListView_GetItem(hSoundList, &lvitem);
            VPX::Sound *const pps = (VPX::Sound *)lvitem.lParam;

            m_audioPlayer->ReleaseSound(pps); // The dialog's own players decode the data replaced below
            pt->ReImportSound(pps, szFileName[0]);
            ListView_SetItemText_Safe(hSoundList, sel, 1, szFileName[0].c_str());

            const size_t index = szFileName[0].find_last_of(PATH_SEPARATOR_CHAR);
            if (index != string::npos)
               g_settingsService.GetAppSettings().SetRecentDir_SoundDir(szFileName[0].substr(0, index), false);

            pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
         }
      }
   }
    SetFocus();
}

void SoundDialog::Export()
{
   CCO(PinTable) *const pt = m_tableEditor->m_table;
   const int selectedItemsCount = ListView_GetSelectedCount(hSoundList);
   const size_t renameOnExport = IsDlgButtonChecked(IDC_CHECK_RENAME_ON_EXPORT);

   if (selectedItemsCount)
   {
      int sel = ListView_GetNextItem(hSoundList, -1, LVNI_SELECTED); //next selected item
      if (sel != -1)
      {
         LVITEM lvitem;
         lvitem.mask = LVIF_PARAM;
         lvitem.iItem = sel;
         lvitem.iSubItem = 0;
         ListView_GetItem(hSoundList, &lvitem);
         VPX::Sound *pps = (VPX::Sound *)lvitem.lParam;

         OPENFILENAME ofn = {};
         ofn.lStructSize = sizeof(OPENFILENAME);
         ofn.hInstance = GetApp()->GetInstanceHandle();
         ofn.hwndOwner = m_tableEditor->m_vpxEditor->GetHwnd();
         ofn.lpstrFilter = "Sound Files (.wav/.ogg/.opus/.mp3/.flac)\0*.wav;*.ogg;*.opus;*.mp3;*.flac\0";

         char filename[MAXSTRING];
         if (!renameOnExport)
            strncpy_s(filename, std::size(filename), PathToString(pps->GetImportPath().filename()).c_str());
         else
         {
            const auto ext = pps->GetImportPath().extension();
            const string filename2 = pps->GetName() + (ext.empty() ? ".ogg"s : PathToString(ext));
            strncpy_s(filename, std::size(filename), filename2.c_str());
         }
         ofn.lpstrFile = filename;
         ofn.nMaxFile = std::size(filename);
         const string defExt = extension_from_path(filename);
         ofn.lpstrDefExt = defExt.empty() ? "ogg" : defExt.c_str();

         string initDir = g_settingsService.GetAppSettings().GetRecentDir_SoundDir();

         ofn.lpstrInitialDir = initDir.c_str();
         //ofn.lpstrTitle = "SAVE AS";
         ofn.Flags = OFN_NOREADONLYRETURN | OFN_CREATEPROMPT | OFN_OVERWRITEPROMPT | OFN_EXPLORER;

         if (GetSaveFileName(&ofn)) //Get filename from user
         {
            string pathName = ofn.lpstrFile;
            const size_t pos = pathName.find_last_of(PATH_SEPARATOR_CHAR);
            if (pos != string::npos)
               pathName.resize(pos + 1);

            while (sel != -1 && pps != nullptr)
            {
               string filen;
               if (selectedItemsCount > 1)
               {
                  filen = pathName;
                  if (!renameOnExport)
                  {
                     filen += PathToString(pps->GetImportPath().filename());
                  }
                  else
                  {
                     filen += pps->GetName();
                     filen += PathToString(pps->GetImportPath().extension());
                  }
               }

               if (!pt->ExportSound(pps, (selectedItemsCount > 1) ? filen : filename))
                  ShowError("Could not export Sound");
               sel = ListView_GetNextItem(hSoundList, sel, LVNI_SELECTED); //next selected item
               lvitem.iItem = sel;
               lvitem.iSubItem = 0;
               ListView_GetItem(hSoundList, &lvitem);
               pps = (VPX::Sound *)lvitem.lParam;
            }

            g_settingsService.GetAppSettings().SetRecentDir_SoundDir(pathName, false);
         }
      }
   }

    SetFocus();
}

void SoundDialog::SoundToBG()
{
   CCO(PinTable) *const pt = m_tableEditor->m_table;

   if (ListView_GetSelectedCount(hSoundList))
   {
      LVITEM lvitem;
      int sel = ListView_GetNextItem(hSoundList, -1, LVNI_SELECTED); //next selected item
      while (sel != -1)
      {
         lvitem.mask = LVIF_PARAM;
         lvitem.iItem = sel;
         lvitem.iSubItem = 0;
         ListView_GetItem(hSoundList, &lvitem);
         VPX::Sound *const pps = (VPX::Sound *)lvitem.lParam;
         pps->SetOutputTarget((pps->GetOutputTarget() != VPX::SNDOUT_BACKGLASS) ? VPX::SNDOUT_BACKGLASS : VPX::SNDOUT_TABLE);
         switch (pps->GetOutputTarget())
         {
         case VPX::SNDOUT_BACKGLASS: ListView_SetItemText_Safe(hSoundList, sel, 2, "Backglass"); break;
         case VPX::SNDOUT_TABLE:
         default: ListView_SetItemText_Safe(hSoundList, sel, 2, "Table"); break;
         }
         pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
         sel = ListView_GetNextItem(hSoundList, sel, LVNI_SELECTED); //next selected item
      }
   }
    SetFocus();
}

void SoundDialog::SoundPosition()
{
   CCO(PinTable) *const pt = m_tableEditor->m_table;

   if (ListView_GetSelectedCount(hSoundList))
   {
      LVITEM lvitem;
      int sel = ListView_GetNextItem(hSoundList, -1, LVNI_SELECTED); //next selected item 	

		lvitem.mask = LVIF_PARAM;
		lvitem.iItem = sel;
		lvitem.iSubItem = 0;
		ListView_GetItem(hSoundList, &lvitem);
		VPX::Sound *pps = (VPX::Sound *)lvitem.lParam;
		SoundPositionDialog spd(m_audioPlayer.get(), pps);

		if (spd.DoModal() == IDOK)
		{
			while (sel != -1)
			{
				lvitem.mask = LVIF_PARAM;
				lvitem.iItem = sel;
				lvitem.iSubItem = 0;
				ListView_GetItem(hSoundList, &lvitem);
				pps = (VPX::Sound *)lvitem.lParam;
				pps->SetOutputTarget(spd.m_cOutputTarget);
				pps->SetPan(spd.m_balance);
				pps->SetFrontRearFade(spd.m_fade);
				pps->SetVolume(spd.m_volume);

            pt->SetNonUndoableDirty(SaveDirtyState::Dirty);

            sel = ListView_GetNextItem(hSoundList, sel, LVNI_SELECTED); //next selected item
         }
         ListSounds();
         SetFocus();
      }
   }
}


void SoundDialog::DeleteSound()
{
   CCO(PinTable) *const pt = m_tableEditor->m_table;

   const int count = ListView_GetSelectedCount(hSoundList);
   if (count > 0)
   {
      const int ans = MessageBox(LocalString(IDS_REMOVESOUND).m_szbuffer /*"Are you sure you want to remove this image?"*/, "Confirm Deletion", MB_YESNO | MB_DEFBUTTON2);
      if (ans == IDYES)
      {
         int sel = ListView_GetNextItem(hSoundList, -1, LVNI_SELECTED);
         while (sel != -1)
         {
            LVITEM lvitem;
            lvitem.mask = LVIF_PARAM;
            lvitem.iItem = sel;
            lvitem.iSubItem = 0;
            ListView_GetItem(hSoundList, &lvitem);
            VPX::Sound *const pps = (VPX::Sound *)lvitem.lParam;
            ListView_DeleteItem(hSoundList, sel);
            m_audioPlayer->ReleaseSound(pps); // The dialog's own players decode the sound's data
            pt->RemoveSound(pps);

            // The previous selection is now deleted, so look again from the top of the list
            sel = ListView_GetNextItem(hSoundList, -1, LVNI_SELECTED);
         }
      }
      pt->SetNonUndoableDirty(SaveDirtyState::Dirty);
   }
    SetFocus();
}

void SoundDialog::LoadPosition()
{
   const int x = g_settingsService.GetAppSettings().GetEditor_SoundMngPosX();
   const int y = g_settingsService.GetAppSettings().GetEditor_SoundMngPosY();
   const int w = g_settingsService.GetAppSettings().GetEditor_SoundMngWidth();
   const int h = g_settingsService.GetAppSettings().GetEditor_SoundMngHeight();
   POINT p { x, y };
   if (MonitorFromPoint(p, MONITOR_DEFAULTTONULL) != nullptr) // Do not apply if point is offscreen
      SetWindowPos( nullptr, x, y, w, h, SWP_NOOWNERZORDER | SWP_NOZORDER | SWP_NOACTIVATE );
}

void SoundDialog::SavePosition()
{
    const CRect rect = GetWindowRect();
    g_settingsService.GetAppSettings().SetEditor_SoundMngPosX((int)rect.left, false);
    g_settingsService.GetAppSettings().SetEditor_SoundMngPosY((int)rect.top, false);
    g_settingsService.GetAppSettings().SetEditor_SoundMngWidth(rect.right - rect.left, false);
    g_settingsService.GetAppSettings().SetEditor_SoundMngHeight(rect.bottom - rect.top, false);
}

void SoundDialog::AddToolTip(const char *const text, HWND parentHwnd, HWND toolTipHwnd, HWND controlHwnd)
{
   TOOLINFO toolInfo = {};
   toolInfo.cbSize = sizeof(toolInfo);
   toolInfo.hwnd = parentHwnd;
   toolInfo.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
   toolInfo.uId = (UINT_PTR)controlHwnd;
   toolInfo.lpszText = (char *)text;
   ::SendMessage(toolTipHwnd, TTM_ADDTOOL, 0, (LPARAM)&toolInfo);
}

SoundPositionDialog::SoundPositionDialog(VPX::AudioPlayer *const AudioPlayer, VPX::Sound *const pps)
   : CDialog(IDD_SOUND_POSITION_DIALOG)
   , m_audioPlayer(AudioPlayer)
   , m_volume(pps->GetVolume())
   , m_fade(pps->GetFrontRearFade())
   , m_balance(pps->GetPan())
   , m_cOutputTarget(pps->GetOutputTarget())
   , m_pSound(pps)
{
}

SoundPositionDialog::~SoundPositionDialog()
{
   m_audioPlayer->StopSound(m_pSound);
}

void SoundPositionDialog::OnDestroy()
{
	CDialog::OnDestroy();
}

void SoundPositionDialog::OnClose()
{
	CDialog::OnClose();
}

BOOL SoundPositionDialog::OnInitDialog()
{
	m_Volume.Attach(GetDlgItem(IDC_AUD_VOLUME).GetHwnd());
	m_Volume.SetRangeMin(-100);
	m_Volume.SetRangeMax(100);
	m_Volume.SetTicFreq(25);
	m_Balance.Attach(GetDlgItem(IDC_AUD_BALANCE).GetHwnd());
	m_Balance.SetRangeMin(-100);
	m_Balance.SetRangeMax(100);
	m_Balance.SetTicFreq(25);
	m_Fader.Attach(GetDlgItem(IDC_AUD_FADER).GetHwnd());
	m_Fader.SetRangeMin(-100);
	m_Fader.SetRangeMax(100);
	m_Fader.SetTicFreq(25);
	SetSliderValues();
	SetTextValues();

	switch (m_cOutputTarget)
	{
	case VPX::SNDOUT_BACKGLASS:
		SendDlgItemMessage(IDC_SPT_BACKGLASS, BM_SETCHECK, BST_CHECKED, 0);
		break;
	default:
		assert(false);
	case VPX::SNDOUT_TABLE:
		SendDlgItemMessage(IDC_SPT_TABLE, BM_SETCHECK, BST_CHECKED, 0);
		break;
	}

	return TRUE;
}

void SoundPositionDialog::SetSliderValues()
{
	m_Volume.SetPos(m_volume, 1);
	m_Balance.SetPos(m_balance, 1);
	m_Fader.SetPos(m_fade, 1);
}

INT_PTR SoundPositionDialog::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	//const HWND hwndDlg = GetHwnd();

   switch (uMsg)
   {
   case WM_HSCROLL:
   case WM_VSCROLL:
		switch (LOWORD(wParam))
		{
		case TB_ENDTRACK:
			ReadValuesFromSliders();
			SetTextValues();
			break;
		default:
			break;
		}
		break;
	case WM_COMMAND:
		switch (HIWORD(wParam))
		{
		case EN_KILLFOCUS:
			ReadTextValue(IDC_EDIT_BALANCE, m_balance);
			ReadTextValue(IDC_EDIT_FADER, m_fade);
			ReadTextValue(IDC_EDIT_VOL, m_volume);
			SetSliderValues();
			SetTextValues();
			break;
		}
		break;
   }
   return DialogProcDefault(uMsg, wParam, lParam);
}

void SoundPositionDialog::ReadTextValue(int item, int &oValue)
{
	float fval = sz2f(GetDlgItemText(item).GetString());
	if (fval >= -1.0f && fval <= 1.0f)
		oValue = quantizeSignedPercent(fval);
}

void SoundPositionDialog::SetTextValues()
{
	SetTextValue(IDC_EDIT_BALANCE, m_balance);
	SetTextValue(IDC_EDIT_FADER, m_fade);
	SetTextValue(IDC_EDIT_VOL, m_volume);
}

void SoundPositionDialog::SetTextValue(int ctl, int val)
{
	SetDlgItemText(ctl, f2sz(dequantizeSignedPercent(val)).c_str());
}


void SoundPositionDialog::GetDialogValues()
{
	m_cOutputTarget = IsDlgButtonChecked(IDC_SPT_BACKGLASS) ? VPX::SNDOUT_BACKGLASS : VPX::SNDOUT_TABLE;
}

void SoundPositionDialog::ReadValuesFromSliders()
{
	m_volume = m_Volume.GetPos();
	m_fade = m_Fader.GetPos();
	m_balance = m_Balance.GetPos();
}

BOOL SoundPositionDialog::OnCommand(WPARAM wParam, LPARAM lParam)
{
	UNREFERENCED_PARAMETER(lParam);

	switch (LOWORD(wParam))
	{
	case IDC_TEST:
		TestSound();
		break;
	case IDC_OK:
		GetDialogValues();
		CDialog::OnOK(); 
		break;
	default:
		return FALSE;
	}

	return TRUE;
}

void SoundPositionDialog::TestSound()
{
	GetDialogValues();

	// Hold the actual settings temporarily and reinitialize, as it could be reset if dialog is cancelled.
	const VPX::SoundOutTypes iOutputTargetTmp = m_pSound->GetOutputTarget();
   const int iVolume = m_pSound->GetVolume();
   const int iPan = m_pSound->GetPan();
   const int iFrontRearFade = m_pSound->GetFrontRearFade();

   m_pSound->SetOutputTarget(m_cOutputTarget);
   m_pSound->SetVolume(m_volume);
   m_pSound->SetPan(m_balance);
   m_pSound->SetFrontRearFade(m_fade);

   m_audioPlayer->PlaySound(m_pSound, 1.0f, 0.0f, 0, 0.f, 0.f, 0, false, true);

   m_pSound->SetOutputTarget(iOutputTargetTmp);
   m_pSound->SetVolume(iVolume);
   m_pSound->SetPan(iPan);
   m_pSound->SetFrontRearFade(iFrontRearFade);
}

void SoundPositionDialog::OnOK()
{
	// do not call CDialog::OnOk() here because if you rename sounds keys like backspace or escape in rename mode cause an IDOK message and this function is called
}

void SoundPositionDialog::OnCancel()
{
	CDialog::OnCancel();
}

/*int SoundPositionDialog::SliderToValue(const int Slider)
{
	return quantizeSignedPercent(powf(dequantizeSignedPercent(Slider), 10.0f));
}

int SoundPositionDialog::ValueToSlider(const int Value)
{
	return quantizeSignedPercent(powf(dequantizeSignedPercent(Value), (float)(1.0/10.0)));
}*/
