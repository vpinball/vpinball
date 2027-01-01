// license:GPLv3+

#include "core/stdafx.h"
#include "ScriptGlobalTable.h"

#include "audio/AudioPlayer.h"
#include "core/ScriptInterpreter.h"
#include "core/TournamentFile.h"
#include "core/VPApp.h"
#include "core/vpversion.h"
#include "core/VPXPluginAPIImpl.h"
#include "parts/ball.h"
#include "physics/cabinet/NudgeHandler.h"
#include "pole/pole.h"
#include "renderer/Renderer.h"
#include "ui/live/LiveUI.h"
#include "utils/color.h"

#include <atlsafe.h>

#ifdef VPX_HAS_WIN32_SDK
#include "serial.h"
static serial Serial;
#endif

ScriptGlobalTable::~ScriptGlobalTable()
{
}

void ScriptGlobalTable::Init(PinTable *pt)
{
   m_table = pt;
}

STDMETHODIMP ScriptGlobalTable::BeginModal()
{
   if (g_pplayer && g_pplayer->m_scriptInterpreter)
      g_pplayer->m_scriptInterpreter->EnterScriptModal();

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::EndModal()
{
   if (g_pplayer && g_pplayer->m_scriptInterpreter)
      g_pplayer->m_scriptInterpreter->ExitScriptModal();

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::Nudge(float Angle, float Force)
{
   if (g_pplayer)
      g_pplayer->m_pininput.m_nudgeHandler->ApplyKeyboardImpulse(Angle, Force);
   return S_OK;
}


STDMETHODIMP ScriptGlobalTable::NudgeGetCalibration(VARIANT *XMax, VARIANT *YMax, VARIANT *XGain, VARIANT *YGain, VARIANT *DeadZone, VARIANT *TiltSensitivity)
{
   // Deprecated
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::NudgeSetCalibration(int XMax, int YMax, int XGain, int YGain, int DeadZone, int TiltSensitivity)
{
   // Deprecated
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::NudgeSensorStatus(VARIANT *XNudge, VARIANT *YNudge)
{
   CComVariant(m_table->m_tblNudgeRead.x).Detach(XNudge);
   CComVariant(m_table->m_tblNudgeRead.y).Detach(YNudge);
   m_table->m_tblNudgeRead = Vertex2D(0.f,0.f);

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::NudgeTiltStatus(VARIANT *XPlumb, VARIANT *YPlumb, VARIANT *Tilt)
{
   CComVariant(m_table->m_tblNudgePlumb.x).Detach(XPlumb);
   CComVariant(m_table->m_tblNudgePlumb.y).Detach(YPlumb);
   m_table->m_tblNudgePlumb = Vertex2D(0.f,0.f);
   CComVariant(m_table->m_tblNudgeReadTilt).Detach(Tilt);
   m_table->m_tblNudgeReadTilt = 0.0f;

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::PlaySound(BSTR bstr, LONG LoopCount, float volume, float pan, float randompitch, LONG pitch, VARIANT_BOOL usesame, VARIANT_BOOL restart, float front_rear_fade)
{
   m_table->PlaySound(bstr, LoopCount, volume, pan, randompitch, pitch, usesame, restart, front_rear_fade);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::PlaySoundAt(BSTR bstr, float x, float y, float z, LONG LoopCount, float volume, float randompitch, LONG pitch, VARIANT_BOOL usesame, VARIANT_BOOL restart)
{
   m_table->PlaySoundAt(bstr, x, y, z, LoopCount, volume, randompitch, pitch, usesame, restart);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::FireKnocker(int Count)
{
   m_table->FireKnocker(Count);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::QuitPlayer(int CloseType)
{
   m_table->QuitPlayer(CloseType);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::StopSound(BSTR soundName)
{
   m_table->StopSound(soundName);
   return S_OK;
}

// Versions up to 10.8.x resolved music files against a fixed set of folders, which some tables still rely on:
// 1. the absolute file (implemented by searching for the file if the path is absolute, so not here)
// 2. the 'music' folder along the application,
// 3. the table folder,
// 4. the 'music' subfolder of the table folder,
// 5. the 'music' folder of a default install ('C:\Visual Pinball' on Windows, '~/.vpinball' on the other platforms),
// 6. on Windows, the 'music' folder of the unversioned preference folder ('%APPDATA%\VPinballX'), used by later 10.8.x.
static std::vector<std::filesystem::path> GetLegacyMusicFolders(const PinTable *table)
{
   std::vector<std::filesystem::path> folders { g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Root) / "music"sv };
   if (table != nullptr && !table->m_filename.empty())
   {
      const std::filesystem::path tablePath = table->m_filename.parent_path();
      folders.push_back(tablePath);
      folders.push_back(tablePath / "music"sv);
   }
#ifdef _WIN32
   folders.push_back("C:\\Visual Pinball\\music\\"s);
   if (char *const prefPath = SDL_GetPrefPath(nullptr, "VPinballX"); prefPath != nullptr)
   {
      folders.push_back(PathFromUTF8(prefPath) / "music"sv);
      SDL_free(prefPath);
   }
#else
   if (const char *const home = getenv("HOME"); home != nullptr)
      folders.emplace_back(std::filesystem::path(home) / ".vpinball" / "music"sv);
#endif
   return folders;
}

STDMETHODIMP ScriptGlobalTable::PlayMusic(BSTR str, float volume)
{
   if (g_pplayer && g_pplayer->m_audioPlayer)
   {
      EndMusic();

      const string musicNameStr = MakeString(str);
      if (musicNameStr.empty())
         return S_OK;

      const std::filesystem::path musicPath = PathFromUTF8(normalize_path_separators(musicNameStr));

      const std::filesystem::path musicDir = g_app->m_fileLocator.GetTablePath(m_table, FileLocator::TableSubFolder::Music, false);
      std::filesystem::path path;
      if (musicPath.is_absolute())
         path = find_case_insensitive_file_path(musicPath);
      if (path.empty())
         path = find_case_insensitive_file_path(musicDir / musicPath.relative_path());
      if (path.empty())
      {
         const std::filesystem::path relativePath = musicPath.relative_path();
         for (const std::filesystem::path &base : GetLegacyMusicFolders(m_table))
         {
            path = find_case_insensitive_file_path(base / relativePath);
            if (!path.empty())
               break;
         }
         if (path.empty())
            path = find_case_insensitive_file_path(musicPath);
      }
      if (!path.empty() && g_pplayer->m_audioPlayer->PlayMusic(path))
      {
         g_pplayer->m_audioPlayer->SetMusicVolume(m_table->m_TableMusicVolume * volume);
      }
      else
      {
         PLOGE << "Failed to stream music: " << musicNameStr;
      }
   }
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::EndMusic()
{
   if (g_pplayer && g_pplayer->m_audioPlayer)
      g_pplayer->m_audioPlayer->PauseMusic();
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::put_MusicVolume(float volume)
{
   if (g_pplayer && g_pplayer->m_audioPlayer)
      g_pplayer->m_audioPlayer->SetMusicVolume(m_table->m_TableMusicVolume * volume);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_Name(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_name);
   return S_OK;
}

// Without a player (editor Compile runs the top-level script code), the input actions do not exist: the key getters then return
// an action code matching no action. It keeps the 0x10000 flag, as 0 breaks core.vbs vpmKeyName, called at top level by machine scripts
static bool NoInputActions(LONG *pVal)
{
   if (g_pplayer != nullptr)
      return false;
   *pVal = (LONG)0x10000 | 0xFFFF;
   return true;
}

STDMETHODIMP ScriptGlobalTable::get_LeftFlipperKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | (g_pplayer->m_tblMirrorEnabled ? g_pplayer->m_pininput.GetRightFlipperActionId() :  g_pplayer->m_pininput.GetLeftFlipperActionId());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_RightFlipperKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | (g_pplayer->m_tblMirrorEnabled ? g_pplayer->m_pininput.GetLeftFlipperActionId() : g_pplayer->m_pininput.GetRightFlipperActionId());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_StagedLeftFlipperKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | (g_pplayer->m_tblMirrorEnabled ? g_pplayer->m_pininput.GetStagedRightFlipperActionId() : g_pplayer->m_pininput.GetStagedLeftFlipperActionId());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_StagedRightFlipperKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | (g_pplayer->m_tblMirrorEnabled ? g_pplayer->m_pininput.GetStagedLeftFlipperActionId() : g_pplayer->m_pininput.GetStagedRightFlipperActionId());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_LeftTiltKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | (g_pplayer->m_tblMirrorEnabled ? g_pplayer->m_pininput.GetRightNudgeActionId() : g_pplayer->m_pininput.GetLeftNudgeActionId());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_RightTiltKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | (g_pplayer->m_tblMirrorEnabled ? g_pplayer->m_pininput.GetLeftNudgeActionId() : g_pplayer->m_pininput.GetRightNudgeActionId());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_CenterTiltKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetCenterNudgeActionId();
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_PlungerKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetLaunchBallActionId();
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_StartGameKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetStartActionId();
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_AddCreditKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetAddCreditActionId(0);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_AddCreditKey2(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetAddCreditActionId(1);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_MechanicalTilt(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetTiltActionId();
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_LeftMagnaSave(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | (g_pplayer->m_tblMirrorEnabled ? g_pplayer->m_pininput.GetRightMagnaActionId() : g_pplayer->m_pininput.GetLeftMagnaActionId());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_RightMagnaSave(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | (g_pplayer->m_tblMirrorEnabled ? g_pplayer->m_pininput.GetLeftMagnaActionId() : g_pplayer->m_pininput.GetRightMagnaActionId());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_ExitGame(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetExitGameActionId();
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_LockbarKey(LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetLockbarActionId();
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_JoyCustomKey(LONG index, LONG *pVal)
{
   if (index < 1 || index > 4)
      return E_FAIL;
   if (NoInputActions(pVal))
      return S_OK;
   *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetJoyCustomActionId(index - 1);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_VPXActionKey(LONG index, LONG *pVal)
{
   if (NoInputActions(pVal))
      return S_OK;
   switch (index)
   {
   case 0: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetLeftFlipperActionId(); break;
   case 1: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetRightFlipperActionId(); break;
   case 2: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetStagedLeftFlipperActionId(); break;
   case 3: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetStagedRightFlipperActionId(); break;
   case 4: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetLeftNudgeActionId(); break;
   case 5: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetRightNudgeActionId(); break;
   case 6: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetCenterNudgeActionId(); break;
   case 7: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetLaunchBallActionId(); break;
   case 8: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetStartActionId(); break;
   case 9: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetAddCreditActionId(0); break;
   case 10: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetAddCreditActionId(1); break;
   case 11: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetAddCreditActionId(2); break;
   case 12: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetAddCreditActionId(3); break;
   case 13: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetTiltActionId(); break;
   case 14: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetLeftMagnaActionId(); break;
   case 15: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetRightMagnaActionId(); break;
   case 16: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetExitGameActionId(); break;
   case 17: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetOpenInGameUIActionId(); break;
   case 18: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetLockbarActionId(); break;
   case 19: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetResetActionId(); break;
   case 20: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetVolumeDownActionId(); break;
   case 21: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetVolumeUpActionId(); break;
   case 22: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetExtraBallActionId(); break;
   case 23: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetSlamTiltActionId(); break;
   case 24: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetCoinDoorActionId(); break;
   case 25: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetServiceActionId(0); break;
   case 26: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetServiceActionId(1); break;
   case 27: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetServiceActionId(2); break;
   case 28: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetServiceActionId(3); break;
   case 29: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetServiceActionId(4); break;
   case 30: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetServiceActionId(5); break;
   case 31: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetServiceActionId(6); break;
   case 32: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetServiceActionId(7); break;
   // 33-63 reserved for future use
   case 64: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetJoyCustomActionId(0); break;
   case 65: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetJoyCustomActionId(1); break;
   case 66: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetJoyCustomActionId(2); break;
   case 67: *pVal = (LONG)0x10000 | g_pplayer->m_pininput.GetJoyCustomActionId(3); break;
   default: return E_FAIL;
   }
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::GetCustomParam(LONG index, BSTR *param)
{
   if (index <= 0 || index > MAX_CUSTOM_PARAM_INDEX)
      return E_FAIL;

   *param = SysAllocStringLen(g_app->m_customParameters[index - 1].c_str(), static_cast<UINT>(g_app->m_customParameters[index - 1].length()));
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_Setting(BSTR Section, BSTR SettingName, BSTR *param)
{
   const string sectionSz = MakeString(Section);
   const string settingSz = MakeString(SettingName);
   Settings &settings = m_table->GetSettings();
   const auto propId = Settings::GetRegistry().GetPropertyId(sectionSz, settingSz);
   if (propId.has_value())
   {
      wstring value;
      switch (Settings::GetRegistry().GetProperty(propId.value())->m_type)
      {
      case VPX::Properties::PropertyDef::Type::Float: value = f2wz(settings.GetFloat(propId.value()), false); break;
      case VPX::Properties::PropertyDef::Type::Int: value = std::to_wstring(settings.GetInt(propId.value())); break;
      case VPX::Properties::PropertyDef::Type::Bool: value = settings.GetBool(propId.value()) ? L"1"sv : L"0"sv; break;
      case VPX::Properties::PropertyDef::Type::Enum: value = std::to_wstring(settings.GetInt(propId.value())); break;
      case VPX::Properties::PropertyDef::Type::String: value = MakeWString(settings.GetString(propId.value())); break;
      default: return E_FAIL;
      }
      *param = MakeWideBSTR(value);
      return S_OK;
   }
   return E_FAIL;
}

STDMETHODIMP ScriptGlobalTable::GetTextFile(BSTR FileName, BSTR *pContents)
{
   const string szFileName = MakeString(FileName);
   const std::filesystem::path filepath = PathFromUTF8(normalize_path_separators(szFileName));
   if (std::filesystem::path file = g_app->m_fileLocator.SearchScript(m_table, filepath); !file.empty())
   {
      std::ifstream scriptFile;
      scriptFile.open(file, std::ifstream::in);
      if (scriptFile.is_open())
      {
         std::stringstream buffer;
         buffer << scriptFile.rdbuf();
         string content = buffer.str();
         if (content.starts_with("\xEF\xBB\xBF"sv)) // UTF-8 BOM
            content.erase(0, 3);
         content = string_from_utf8_or_cp1252(std::move(content)); // Script files are UTF-8, or legacy ANSI
         if (path_has_extension(szFileName, "vbs"s)) // Ignoring case
         {
            PLOGI << "Reading script: " << PathToUTF8(file);
            if (g_pplayer)
            {
               VPX::TournamentFile::OnScriptLoaded(m_table, file);
               content = g_pplayer->m_pluginAPI.ApplyScriptCOMObjectOverrides(content);
            }
         }
         *pContents = MakeWideBSTR(content);
         return S_OK;
      }
   }
   PLOGE << "Unable to load file: " << szFileName;
   return E_FAIL;
}

STDMETHODIMP ScriptGlobalTable::get_UserDirectory(BSTR *pVal)
{
   const std::filesystem::path path = g_app->m_fileLocator.GetTablePath(m_table, FileLocator::TableSubFolder::User, true) / ""sv;
   if (!DirExists(path))
      return E_FAIL;
   *pVal = MakeWideBSTR(path.native());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_TablesDirectory(BSTR *pVal)
{
   std::filesystem::path path = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Tables) / ""sv;
   if (!DirExists(path))
      return E_FAIL;
   *pVal = MakeWideBSTR(path.native());

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_MusicDirectory(VARIANT pSubDir, BSTR *pVal)
{
   // Optional sub directory parameter must be either missing or a string
   if (V_VT(&pSubDir) != VT_ERROR && V_VT(&pSubDir) != VT_EMPTY && V_VT(&pSubDir) != VT_BSTR)
      return E_FAIL;
   const std::filesystem::path subDir = V_VT(&pSubDir) == VT_BSTR ? PathFromUTF8(MakeString(V_BSTR(&pSubDir))) : std::filesystem::path(); // MakeString accepts a null BSTR
   std::filesystem::path path = g_app->m_fileLocator.GetTablePath(m_table, FileLocator::TableSubFolder::Music, false) / subDir;
   if (!DirExists(path))
   {
      // Fallback for tables still relying on the folders searched by versions up to 10.8.x (see GetLegacyMusicFolders above)
      path.clear();
      for (const std::filesystem::path &base : GetLegacyMusicFolders(m_table))
      {
         if (const std::filesystem::path candidate = find_case_insensitive_file_path(base / subDir); !candidate.empty() && DirExists(candidate))
         {
            path = candidate;
            break;
         }
      }
      if (path.empty())
         return E_FAIL;
   }
   path /= "";
   *pVal = MakeWideBSTR(path.native());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_ScriptsDirectory(BSTR *pVal)
{
   const std::filesystem::path path = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Scripts) / ""sv;
   if (!DirExists(path))
      return E_FAIL;
   *pVal = MakeWideBSTR(path.native());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_PlatformOS(BSTR *pVal)
{
   *pVal = MakeWideBSTR(GET_PLATFORM_OS);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_PlatformCPU(BSTR *pVal)
{
   *pVal = MakeWideBSTR(GET_PLATFORM_CPU);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_PlatformBits(BSTR *pVal)
{
   *pVal = MakeWideBSTR(GET_PLATFORM_BITS);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::put_ShowCursor(VARIANT_BOOL enable)
{
   // Deprecated: cursor state is entirely managed by the app
   PLOGI << "The ShowCursor property is deprecated: the cursor is managed by VPX and automatically shown/hidden when playing/paused";
   return S_OK;
}

#if defined(_WIN64) || defined(__STANDALONE__)
STDMETHODIMP ScriptGlobalTable::get_GetPlayerHWnd(SIZE_T *pVal)
#else
STDMETHODIMP ScriptGlobalTable::get_GetPlayerHWnd(LONG *pVal)
#endif
{
   if (!g_pplayer)
   {
      *pVal = 0;
      return S_OK;
   }
   #ifdef _WIN32
   if (g_pplayer->IsVR() || g_pplayer->m_playfieldWnd == nullptr)
      *pVal = 0;
   else
      *pVal = (size_t)g_pplayer->m_playfieldWnd->GetNativeHWND();
   #else
      *pVal = 0;
   #endif
   return S_OK; // returning E_FAIL would break all PinMAME tables that starts PinMAME through 'Controller.Run GetPlayerHWnd'
}

STDMETHODIMP ScriptGlobalTable::AddObject(BSTR Name, IDispatch *pdisp)
{
   if (!g_pplayer || g_pplayer->m_scriptInterpreter == nullptr)
      return E_FAIL;
   if (SysStringLen(Name) == 0) // Also a null BSTR
      return E_INVALIDARG;

   g_pplayer->m_scriptInterpreter->AddItem(Name, pdisp, false);

   return S_OK;
}

// Variant helpers
#define SetVarBstr(_pvar,_bstr) {VariantClear(_pvar);V_VT(_pvar)=VT_BSTR;V_BSTR(_pvar)=(_bstr);}

static BSTR BstrFromVariant(VARIANT *pvar, LCID lcid)
{
   VARIANT var;
   VariantInit(&var);

   if (V_VT(pvar) == VT_BOOL)
   {
      const OLECHAR *pszBool = (V_BOOL(pvar)) ? L"True" : L"False";
      V_BSTR(&var) = SysAllocString(pszBool);

      return V_BSTR(&var);
   }
   else
   {
      // Ask OLEAUT32 to handle this.
      const HRESULT hr = ::VariantChangeTypeEx(&var, pvar, lcid, 0, VT_BSTR);
      if (hr == S_OK)
      {
         assert(V_VT(&var) == VT_BSTR);
         return V_BSTR(&var);
      }
      else
         return nullptr;
   }
}

// Table and value names ignore (ASCII) case like VBScript: an existing entry keeps its spelling, exact match first
// (the INI library is built case sensitive for the settings file, see MINI_CASE_SENSITIVE)
template <class Map> static string FindNameNoCase(const Map& map, const string& name)
{
   if (map.has(name))
      return name;
   const string trimmed = trim_string(name); // Names are stored trimmed
   for (const auto& [key, value] : map)
      if (StrCompareNoCase(key, trimmed))
         return key;
   return name;
}

STDMETHODIMP ScriptGlobalTable::SaveValue(BSTR TableName, BSTR ValueName, VARIANT Value)
{
   const std::filesystem::path dir = g_app->m_fileLocator.GetTablePath(m_table, FileLocator::TableSubFolder::User, true);
   if (dir.empty())
      return E_FAIL;
   mINI::INIStructure ini;
   mINI::INIFile file(dir / "VPReg.ini"sv);
   file.read(ini);

   string szTableName = MakeString(TableName);
   string szValueName = MakeString(ValueName);
   string szValue;
   if (BSTR bstr = BstrFromVariant(&Value, 0x409); bstr)
   {
      szValue = MakeString(bstr);
      SysFreeString(bstr);
   }

   auto &values = ini[FindNameNoCase(ini, szTableName)];
   values[FindNameNoCase(values, szValueName)] = szValue;

   file.write(ini);

   PLOGD << "TableName=" << szTableName << ", ValueName=" << szValueName << ", Value=" << szValue;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::LoadValue(BSTR TableName, BSTR ValueName, VARIANT *Value)
{
   Settings *const pSettings = &m_table->GetSettings();

   mINI::INIStructure ini;
   mINI::INIFile file(g_app->m_fileLocator.GetTablePath(m_table, FileLocator::TableSubFolder::User, false) / "VPReg.ini"sv);
   file.read(ini);

   string szTableName = MakeString(TableName);
   string szValueName = MakeString(ValueName);

   const string section = FindNameNoCase(ini, szTableName);
   const string key = ini.has(section) ? FindNameNoCase(ini[section], szValueName) : szValueName;
   if (ini.has(section) && ini[section].has(key))
   {
      SetVarBstr(Value, MakeWideBSTR(ini[section][key]));
   }
   else
   {
      SetVarBstr(Value, SysAllocString(L""));
      // VPX used to save table persisted values in a OLE container. When the value is missing, try to locate & load from a legacy file.
      {
         const std::filesystem::path path = g_app->m_fileLocator.GetTablePath(m_table, FileLocator::TableSubFolder::User, false) / "VPReg.stg"sv;

         POLE::Storage storage(POLE::PathToFilename(path).c_str());
         if (!storage.open() || storage.result() != POLE::Storage::Ok)
         {
            SetVarBstr(Value, SysAllocString(L""));
            return S_OK;
         }

         // Same name matching as for the INI file (Windows OLE ignored case, POLE compares names exactly)
         const auto findEntry = [&storage](const string& dir, const string& name)
         {
            string match = name;
            for (const string& entry : storage.entries(dir))
            {
               if (entry == name)
                  return entry;
               if (match == name && StrCompareNoCase(entry, name))
                  match = entry;
            }
            return match;
         };
         const string tableEntry = findEntry("/"s, szTableName);
         const string streamName = tableEntry + '/' + findEntry('/' + tableEntry, szValueName);
         if (!storage.exists(streamName))
         {
            SetVarBstr(Value, SysAllocString(L""));
            storage.close();
            return S_OK;
         }

         POLE::Stream stream(&storage, streamName);
         const unsigned int size = static_cast<unsigned int>(stream.size()) / sizeof(WCHAR);

         BSTR wzT = SysAllocStringLen(nullptr, size);
         stream.read(reinterpret_cast<unsigned char *>(wzT), size * sizeof(WCHAR));
         wzT[size] = L'\0';

         storage.close();

         SetVarBstr(Value, wzT);
      }
   }

   PLOGD << "TableName=" << szTableName << ", ValueName=" << szValueName << ", Value=" << MakeString(V_BSTR(Value));

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_ActiveBall(IBall **pVal)
{
   if (!pVal || !g_pplayer || !g_pplayer->m_pactiveball)
      return E_POINTER;

   Ball *pBall = g_pplayer->m_pactiveball;

   if (!pBall)
      return E_POINTER;

   pBall->QueryInterface(IID_IBall, (void **)pVal);

   return S_OK;
}

// Without a player (editor Compile), return 0: core.vbs probes FrameIndex and PreciseGameTime at top level
STDMETHODIMP ScriptGlobalTable::get_FrameIndex(LONG *pVal)
{
   if (!g_pplayer)
   {
      *pVal = 0;
      return S_OK;
   }

   *pVal = g_pplayer->m_overall_frames;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_GameTime(LONG *pVal)
{
   if (!g_pplayer)
   {
      *pVal = 0;
      return S_OK;
   }

   *pVal = g_pplayer->m_time_msec;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_PreciseGameTime(double *pVal)
{
   if (!g_pplayer)
   {
      *pVal = 0.0;
      return S_OK;
   }

   *pVal = g_pplayer->m_time_sec;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_SystemTime(LONG *pVal)
{
   *pVal = static_cast<LONG>(static_cast<uint32_t>(SDL_GetTicks()));
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_NightDay(int *pVal)
{
   *pVal = (g_pplayer && g_pplayer->m_renderer) ? quantizeUnsignedPercent(g_pplayer->m_renderer->m_sceneLighting.GetGlobalEmissionScale()) : 100;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_ShowDT(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_table->GetViewMode() == ViewSetupID::Desktop || m_table->GetViewMode() == ViewSetupID::FullSingleScreen); // DT & FSS
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_ShowFSS(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_table->GetViewMode() == ViewSetupID::FullSingleScreen);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::UpdateMaterial(BSTR pVal, float wrapLighting, float roughness, float glossyImageLerp, float thickness, float edge, float edgeAlpha, float opacity,
   OLE_COLOR base, OLE_COLOR glossy, OLE_COLOR clearcoat, VARIANT_BOOL isMetal, VARIANT_BOOL opacityActive,
   float elasticity, float elasticityFalloff, float friction, float scatterAngle)
{
   Material *const pMat = m_table->GetMaterial(MakeString(pVal));
   if (!m_table->IsDummyMaterial(pMat))
   {
      pMat->m_fWrapLighting = wrapLighting;
      pMat->m_fRoughness = roughness;
      pMat->m_fGlossyImageLerp = glossyImageLerp;
      pMat->m_fThickness = thickness;
      pMat->m_fEdge = edge;
      pMat->m_fEdgeAlpha = edgeAlpha;
      pMat->m_fOpacity = opacity;
      pMat->m_cBase = base;
      pMat->m_cGlossy = glossy;
      pMat->m_cClearcoat = clearcoat;
      pMat->m_type = VBTOb(isMetal) ? Material::MaterialType::METAL : Material::MaterialType::BASIC;
      pMat->m_bOpacityActive = VBTOb(opacityActive);
      pMat->m_fElasticity = elasticity;
      pMat->m_fElasticityFalloff = elasticityFalloff;
      pMat->m_fFriction = max(friction, 0.f); // Friction can not be negative
      pMat->m_fScatterAngle = scatterAngle;
      return S_OK;
   }
   else
      return E_FAIL;
}

STDMETHODIMP ScriptGlobalTable::GetMaterial(BSTR pVal, VARIANT *wrapLighting, VARIANT *roughness, VARIANT *glossyImageLerp, VARIANT *thickness, VARIANT *edge, VARIANT *edgeAlpha, VARIANT *opacity,
   VARIANT *base, VARIANT *glossy, VARIANT *clearcoat, VARIANT *isMetal, VARIANT *opacityActive,
   VARIANT *elasticity, VARIANT *elasticityFalloff, VARIANT *friction, VARIANT *scatterAngle)
{
   const Material *const pMat = m_table->GetMaterial(MakeString(pVal));
   if (!m_table->IsDummyMaterial(pMat))
   {
      CComVariant(pMat->m_fWrapLighting).Detach(wrapLighting);
      CComVariant(pMat->m_fRoughness).Detach(roughness);
      CComVariant(pMat->m_fGlossyImageLerp).Detach(glossyImageLerp);
      CComVariant(pMat->m_fThickness).Detach(thickness);
      CComVariant(pMat->m_fEdge).Detach(edge);
      CComVariant(pMat->m_fEdgeAlpha).Detach(edgeAlpha);
      CComVariant(pMat->m_fOpacity).Detach(opacity);
      CComVariant(pMat->m_cBase).Detach(base);
      CComVariant(pMat->m_cGlossy).Detach(glossy);
      CComVariant(pMat->m_cClearcoat).Detach(clearcoat);
      CComVariant(pMat->m_type == Material::MaterialType::METAL).Detach(isMetal);
      CComVariant(pMat->m_bOpacityActive).Detach(opacityActive);
      CComVariant(pMat->m_fElasticity).Detach(elasticity);
      CComVariant(pMat->m_fElasticityFalloff).Detach(elasticityFalloff);
      CComVariant(pMat->m_fFriction).Detach(friction);
      CComVariant(pMat->m_fScatterAngle).Detach(scatterAngle);
      return S_OK;
   }
   else
      return E_FAIL;
}

STDMETHODIMP ScriptGlobalTable::UpdateMaterialPhysics(BSTR pVal, float elasticity, float elasticityFalloff, float friction, float scatterAngle)
{
   Material *const pMat = m_table->GetMaterial(MakeString(pVal));
   if (!m_table->IsDummyMaterial(pMat))
   {
      pMat->m_fElasticity = elasticity;
      pMat->m_fElasticityFalloff = elasticityFalloff;
      pMat->m_fFriction = max(friction, 0.f); // Friction can not be negative
      pMat->m_fScatterAngle = scatterAngle;
      return S_OK;
   }
   else
      return E_FAIL;
}

STDMETHODIMP ScriptGlobalTable::GetMaterialPhysics(BSTR pVal, VARIANT *elasticity, VARIANT *elasticityFalloff, VARIANT *friction, VARIANT *scatterAngle)
{
   const Material *const pMat = m_table->GetMaterial(MakeString(pVal));
   if (!m_table->IsDummyMaterial(pMat))
   {
      CComVariant(pMat->m_fElasticity).Detach(elasticity);
      CComVariant(pMat->m_fElasticityFalloff).Detach(elasticityFalloff);
      CComVariant(pMat->m_fFriction).Detach(friction);
      CComVariant(pMat->m_fScatterAngle).Detach(scatterAngle);
      return S_OK;
   }
   else
      return E_FAIL;
}

// only sets the base color
STDMETHODIMP ScriptGlobalTable::MaterialColor(BSTR pVal, OLE_COLOR newVal)
{
   Material * const pMat = m_table->GetMaterial(MakeString(pVal));
   if (!m_table->IsDummyMaterial(pMat))
      pMat->m_cBase = newVal;
   else
      return E_FAIL;

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::CreatePluginObject(/*[in]*/ BSTR classId, /*[out, retval]*/ IDispatch** pVal)
{
   if (g_pplayer == nullptr) // Plugins are only loaded while playing, not when the editor compiles (so runs) the script
   {
      *pVal = nullptr;
      return E_FAIL;
   }
   VPXPluginAPIImpl &pi = g_pplayer->m_pluginAPI;
   *pVal = pi.CreateCOMPluginObject(MakeString(classId));
   return (*pVal != nullptr) ? S_OK : E_FAIL;
}

STDMETHODIMP ScriptGlobalTable::PushNotification(/*[in]*/ BSTR message, /*[in]*/ LONG durationMs, /*[in]*/ LONG reuseId, /*[out, retval]*/ LONG *pVal)
{
   if (!pVal)
      return E_POINTER;
   *pVal = (g_pplayer && g_pplayer->m_liveUI) ? (LONG)g_pplayer->m_liveUI->PushNotification(MakeString(message), (int)durationMs, (unsigned int)reuseId) : 0;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::LoadTexture(BSTR imageName, BSTR fileName)
{
   const string szImageName = MakeString(imageName);
   // Do not allow to load an image with the same name as one of the edited table as they would conflict
   if (m_table->GetImage(szImageName))
      return E_FAIL;

   if (SysStringLen(fileName) == 0) // Also a null BSTR
      return E_INVALIDARG;
   Texture *image = m_table->ImportImage(PathFromUTF8(MakeString(fileName)), szImageName);
   return image == nullptr ? E_FAIL : S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_WindowWidth(int *pVal)
{
   *pVal = (g_pplayer && g_pplayer->m_playfieldWnd) ? g_pplayer->m_playfieldWnd->GetWidth() : 0;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_WindowHeight(int *pVal)
{
   *pVal = (g_pplayer && g_pplayer->m_playfieldWnd) ? g_pplayer->m_playfieldWnd->GetHeight() : 0;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::put_DMDWidth(int pVal)
{
   if (g_pplayer)
      g_pplayer->m_dmdSize.x = pVal;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::put_DMDHeight(int pVal)
{
   if (g_pplayer)
      g_pplayer->m_dmdSize.y = pVal;
   return S_OK;
}

// The setters below take their element count from DMDWidth/DMDHeight, which a script can assign separately from the array, so the two can disagree.
// Counted over every dimension: a script may pass a rectangular array, and the flat read below also accepts one
static bool SafeArrayHasAtLeast(SAFEARRAY* const psa, const int count)
{
   const UINT dims = SafeArrayGetDim(psa);
   if (dims == 0)
      return false;
   int64_t total = 1; // Widened: a bounds check must not be defeated by its own overflow
   for (UINT dim = 1; dim <= dims; ++dim)
   {
      LONG lbound, ubound;
      if (FAILED(SafeArrayGetLBound(psa, dim, &lbound)) || FAILED(SafeArrayGetUBound(psa, dim, &ubound)))
         return false;
      total *= static_cast<int64_t>(ubound) - lbound + 1;
   }
   return total >= count;
}

STDMETHODIMP ScriptGlobalTable::put_DMDPixels(VARIANT pVal) // assumes VT_UI1 as input //!! use 64bit instead of 8bit to reduce overhead??
{
   SAFEARRAY *psa = V_ARRAY(&pVal);
   if (psa == nullptr || g_pplayer ==nullptr || g_pplayer->m_dmdSize.x <= 0 || g_pplayer->m_dmdSize.y <= 0)
      return E_FAIL;

   const int size = g_pplayer->m_dmdSize.x * g_pplayer->m_dmdSize.y;
   if (!SafeArrayHasAtLeast(psa, size))
      return E_FAIL;

   const bool unAdvertise = g_pplayer->m_dmdFrame != nullptr
      && (g_pplayer->m_dmdFrame->width() != g_pplayer->m_dmdSize.x || g_pplayer->m_dmdFrame->height() != g_pplayer->m_dmdSize.y || g_pplayer->m_dmdFrame->m_format != BaseTexture::BW_FP32);
   if (unAdvertise)
      g_pplayer->m_pluginAPI.OnDMDUpdated(nullptr, nullptr);
   const BaseTexture * const prev = g_pplayer->m_dmdFrame.get();
   BaseTexture::Update(g_pplayer->m_dmdFrame, g_pplayer->m_dmdSize.x, g_pplayer->m_dmdSize.y, BaseTexture::BW_FP32, nullptr);
   assert(unAdvertise || prev == nullptr || prev == g_pplayer->m_dmdFrame.get()); // Update() must not change the pointer as it would break async requests from Pinball Plugin API
   // Convert from VPinMAME's [0..100] legacy brightness percentage, which is gamma encoded: it is
   // built from the same dmd_perc0/33/66 settings that core_dmd_send_vpm turns into the sRGB
   // components of RawDmdColoredPixels and of its own output window, so it decodes the same way
   VARIANT *p;
   SafeArrayAccessData(psa, (void **)&p);
   float *const __restrict data = static_cast<float*>(g_pplayer->m_dmdFrame->data());
   for (int ofs = 0; ofs < size; ++ofs) // To be lock free, we accept a minor race condition here as we are writing the new frame while it may be read through the plugin API
      data[ofs] = InvsRGBPercent(V_UI1(&p[ofs]));
   SafeArrayUnaccessData(psa);
   g_pplayer->m_dmdFrameId++;
   g_pplayer->m_pluginAPI.OnDMDUpdated(nullptr, g_pplayer->m_dmdFrame);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::put_DMDColoredPixels(VARIANT pVal) //!! assumes VT_UI4 as input //!! use 64bit instead of 32bit to reduce overhead??
{
   SAFEARRAY *psa = V_ARRAY(&pVal);
   if (psa == nullptr || g_pplayer ==nullptr || g_pplayer->m_dmdSize.x <= 0 || g_pplayer->m_dmdSize.y <= 0)
      return E_FAIL;

   const int size = g_pplayer->m_dmdSize.x * g_pplayer->m_dmdSize.y;
   if (!SafeArrayHasAtLeast(psa, size))
      return E_FAIL;

   const bool unAdvertise = g_pplayer->m_dmdFrame != nullptr
      && (g_pplayer->m_dmdFrame->width() != g_pplayer->m_dmdSize.x || g_pplayer->m_dmdFrame->height() != g_pplayer->m_dmdSize.y || g_pplayer->m_dmdFrame->m_format != BaseTexture::SRGBA);
   if (unAdvertise)
      g_pplayer->m_pluginAPI.OnDMDUpdated(nullptr, nullptr);
   const BaseTexture *const prev = g_pplayer->m_dmdFrame.get();
   BaseTexture::Update(g_pplayer->m_dmdFrame, g_pplayer->m_dmdSize.x, g_pplayer->m_dmdSize.y, BaseTexture::SRGBA, nullptr);
   assert(unAdvertise || prev == nullptr || prev == g_pplayer->m_dmdFrame.get()); // Update() must not change the pointer as it would break async requests from Pinball Plugin API
   uint32_t *const __restrict data = reinterpret_cast<uint32_t *>(g_pplayer->m_dmdFrame->data());
   // gamma compressed [0..255] sRGB
   VARIANT *p;
   SafeArrayAccessData(psa, (void **)&p);
   for (int ofs = 0; ofs < size; ++ofs) // To be lock free, we accept a minor race condition here as we are writing the new frame while it may be read through the plugin API
      data[ofs] = V_UI4(&p[ofs]) | 0xFF000000u;
   SafeArrayUnaccessData(psa);
   g_pplayer->m_dmdFrameId++;
   g_pplayer->m_pluginAPI.OnDMDUpdated(nullptr, g_pplayer->m_dmdFrame);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_DisableStaticPrerendering(VARIANT_BOOL *pVal)
{
   if (g_pplayer == nullptr || g_pplayer->m_renderer == nullptr)
   {
      *pVal = VARIANT_FALSE;
      return S_OK;
   }

   *pVal = FTOVB(!g_pplayer->m_renderer->IsUsingStaticPrepass());
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::put_DisableStaticPrerendering(VARIANT_BOOL newVal)
{
   if (g_pplayer == nullptr || g_pplayer->m_renderer == nullptr)
      return S_OK;

   // Renderer disable is refCounted while script is binary
   if (m_scriptDisableStaticPrerendering != VBTOb(newVal))
   {
      m_scriptDisableStaticPrerendering = VBTOb(newVal);
      g_pplayer->m_renderer->DisableStaticPrePass(VBTOb(newVal));
   }

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::GetBalls(LPSAFEARRAY *pVal)
{
   if (!pVal)
      return E_POINTER;

   if (!g_pplayer)
   {
      CComSafeArray<VARIANT> balls((ULONG)0);
      *pVal = balls.Detach();
      return S_OK;
   }

   CComSafeArray<VARIANT> balls((ULONG)g_pplayer->m_vball.size());

   for (size_t i = 0; i < g_pplayer->m_vball.size(); ++i)
   {
      Ball *pBall = g_pplayer->m_vball[i];

      if (!pBall)
         return E_POINTER;

      CComVariant v = static_cast<IDispatch*>(pBall);
      v.Detach(&balls[(int)i]);
   }

   *pVal = balls.Detach();
   return S_OK;
}

// GetElements, GetElementByName and ActiveTable also work without a player (editor Compile) on the edited table
STDMETHODIMP ScriptGlobalTable::GetElements(LPSAFEARRAY *pVal)
{
   if (!pVal)
      return E_POINTER;

   CComSafeArray<VARIANT> objs((ULONG)m_table->GetParts().size());

   for (size_t i = 0; i < m_table->GetParts().size(); ++i)
   {
      IEditable *const pie = m_table->GetParts()[i];
      assert(pie->GetIScriptable());
      CComVariant v = pie->GetIScriptable()->GetIDispatch();
      v.Detach(&objs[(LONG)i]);
   }

   *pVal = objs.Detach();
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::GetElementByName(BSTR name, IDispatch* *pVal)
{
   if (!pVal)
      return E_POINTER;

   const string sname = MakeString(name);
   for (IEditable *const pie : m_table->GetParts())
   {
      if (StrCompareNoCase(pie->GetIScriptable()->m_name, sname))
      {
         IDispatch * const id = pie->GetIScriptable()->GetIDispatch();
         id->AddRef();
         *pVal = id;

         return S_OK;
      }
   }

   *pVal = nullptr;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_ActiveTable(ITable **pVal)
{
   if (!pVal)
      return E_POINTER;

   m_table->QueryInterface(IID_ITable, (void**)pVal);
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_Version(int *pVal)
{
   *pVal = VP_VERSION_MAJOR * 1000 + VP_VERSION_MINOR * 100 + VP_VERSION_REV;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_VPBuildVersion(double *pVal)
{
   *pVal = VP_VERSION_MAJOR * 1000 + VP_VERSION_MINOR * 100 + VP_VERSION_REV + GIT_REVISION / 10000.0;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_VersionMajor(int *pVal)
{
   *pVal = VP_VERSION_MAJOR;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_VersionMinor(int *pVal)
{
   *pVal = VP_VERSION_MINOR;
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_VersionRevision(int *pVal)
{
   *pVal = VP_VERSION_REV;
   return S_OK;
}

// Serial/RS232 stuff

STDMETHODIMP ScriptGlobalTable::OpenSerial(BSTR device)
{
#ifdef VPX_HAS_WIN32_SDK
   return Serial.open(MakeString(device)) ? S_OK : E_FAIL;
#else
   return E_FAIL;
#endif
}

STDMETHODIMP ScriptGlobalTable::CloseSerial()
{
#ifdef VPX_HAS_WIN32_SDK
   Serial.close();
#endif
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::FlushSerial()
{
#ifdef VPX_HAS_WIN32_SDK
   Serial.flush();
#endif
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::SetupSerial(int baud, int bits, int parity, int stopbit, VARIANT_BOOL rts, VARIANT_BOOL dtr)
{
#ifdef VPX_HAS_WIN32_SDK
   Serial.setup(serial::get_baud(baud),serial::get_bits(bits),parity == 0 ? SERIAL_PARITY_NONE : (parity == 1 ? SERIAL_PARITY_EVEN : SERIAL_PARITY_ODD),serial::get_stopbit(stopbit));
   Serial.set_rts(VBTOb(rts));
   Serial.set_dtr(VBTOb(dtr));
#endif

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::ReadSerial(int size, VARIANT *pVal)
{
#ifdef VPX_HAS_WIN32_SDK
   SAFEARRAY *psa = SafeArrayCreateVector(VT_VARIANT, 0, size);

   VARIANT *pData;
   SafeArrayAccessData(psa, (void **)&pData);
   vector<char> data(size,0);
   Serial.read(data);
   for (int i = 0; i < size; ++i)
   {
      pData[i].vt = VT_UI1;
      pData[i].cVal = data[i];
   }
   SafeArrayUnaccessData(psa);

   pVal->vt = VT_ARRAY | VT_VARIANT;
   pVal->parray = psa;
#endif

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::WriteSerial(VARIANT pVal)
{
#ifdef VPX_HAS_WIN32_SDK
   SAFEARRAY *psa = pVal.parray;
   SAFEARRAYBOUND *psafearraybound = &((psa->rgsabound)[0]);
   const LONG size = (LONG)psafearraybound->cElements;

   vector<char> data(size);

   VARIANT state;
   state.vt = VT_UI1;

   for (LONG ofs = 0; ofs < size; ++ofs)
   {
      SafeArrayGetElement(psa, &ofs, &state);
      data[ofs] = state.cVal;
   }

   Serial.write(data);
#endif
   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::GetSerialDevices(VARIANT *pVal)
{
#ifdef VPX_HAS_WIN32_SDK
   static vector<string> availablePorts;
   serial::list_ports(availablePorts);

   SAFEARRAY *psa = SafeArrayCreateVector(VT_VARIANT, 0, (ULONG)availablePorts.size());
   CComVariant varDevice;
   for (LONG i = 0; i < (LONG)availablePorts.size(); ++i)
   {
      varDevice = availablePorts[i].c_str();
      SafeArrayPutElement(psa, &i, &varDevice);
   }

   pVal->vt = VT_ARRAY | VT_VARIANT;
   pVal->parray = psa;
#endif

   return S_OK;
}

STDMETHODIMP ScriptGlobalTable::get_RenderingMode(int *pVal)
{
   // No player when the editor compiles (so runs) the script: 2D then
   if (g_pplayer && g_pplayer->m_renderer && g_pplayer->m_renderer->m_stereo3D == STEREO_VR)
      *pVal = 2; // VR
   else if (g_pplayer && g_pplayer->m_renderer && (g_pplayer->m_renderer->m_stereo3D != STEREO_OFF) && g_pplayer->m_renderer->m_stereo3Denabled)
      *pVal = 1; // Stereo 3D (3DTV or anaglyph)
   else {
      const int val = m_table->GetSettings().GetPlayer_RenderingModeOverride();
      *pVal = (val == -1) ? 0 : val;
   }

   return S_OK;
}
