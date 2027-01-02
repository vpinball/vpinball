// license:GPLv3+

#include "core/stdafx.h"
#include "AppCommands.h"

#include "extern.h"
#include "core/CaptureSpec.h"
#include "core/HeadlessSim.h"
#include "core/HeadlessSimSpec.h"
#include "core/TournamentFile.h"
#include "core/VPApp.h"
#include "parts/Material.h"
#include "parts/pintable.h"
#include "ui/LoadProgress.h"
#include "ui/VPXFileFeedback.h"
#include "ui/live/LiveUI.h"
#ifdef VPX_ENABLE_WIN32_EDITOR
#include "ui/win/Win32DialogSink.h"
#include "ui/win/WinApp.h"
#include "ui/win/WinEditor.h"
#endif
#include "utils/BiffReader.h"
#include "utils/JSONSerializer.h"
#include "utils/color.h"

#include "pole/pole.h"

#include <cmath>
#include <iostream>
#include <fstream>
#include <nlohmann/json.hpp>


// A Visual Pinball table is an OLE compound file (CFB) or a VPZ pack (a folder holding a
// manifest.json, or a ".vpz" zip archive). Validate the signature so passing a non-table file
// (wrong type, or a path typo resolving to something else) reports a clear error instead of
// loading into a black screen.
static bool IsTableFile(const std::filesystem::path& path)
{
   if (std::filesystem::is_directory(path))
      return FileExists(path / "manifest.json");
   std::ifstream f(path, std::ios::binary);
   if (!f.is_open())
      return false;
   unsigned char sig[8] = {};
   f.read(reinterpret_cast<char*>(sig), sizeof(sig));
   if (lowerCase(PathToUTF8(path.extension())) == ".vpz")
      return f.gcount() >= 2 && sig[0] == 'P' && sig[1] == 'K'; // zip archive
   static constexpr unsigned char cfb[8] = { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 };
   if (f.gcount() != static_cast<std::streamsize>(sizeof(sig)))
      return false;
   for (size_t k = 0; k < sizeof(sig); ++k)
      if (sig[k] != cfb[k])
         return false;
   return true;
}


ShowInfoAndExitCommand::ShowInfoAndExitCommand(const string& title, const string& message, int exitCode)
   : m_title(title)
   , m_message(message)
   , m_exitCode(exitCode)
{
}

void ShowInfoAndExitCommand::Execute()
{
   if (!m_title.empty())
      std::cout << m_title << "\n\n";
   if (!m_message.empty())
      std::cout << m_message << "\n\n";
   ShowMessage(MsgSeverity::Info, m_message, m_title);
   exit(m_exitCode);
}


TableBasedCommand::TableBasedCommand(const std::filesystem::path& tableFilename)
   : m_tableFilename(tableFilename)
{
}

CComObject<PinTable>* TableBasedCommand::LoadTable()
{
   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef();
   VPXFileFeedback feedback;
   table->LoadGameFromFilename(m_tableFilename, feedback);
   if (!m_tableIniFileName.empty() && FileExists(m_tableIniFileName))
      table->SetSettingsFileName(m_tableIniFileName);
   return table;
}


// Runs consecutive player sessions on the given table, following the table switch requests made
// through Player::SetTable with a table of a different base table (each switch ends the session and
// restarts a new player on the requested table). The given reference on the table is adopted and
// released by this function.
static void RunPlayerSessions(PinTable* table, Player::PlayMode playMode, const std::function<void(Player*)>& onSessionStart = nullptr)
{
   Player::SessionSwitch sessionSwitch;
   sessionSwitch.table = table;
   sessionSwitch.playMode = playMode;
   while (sessionSwitch.table != nullptr)
   {
      table = sessionSwitch.table;
      const Player::PlayMode sessionMode = sessionSwitch.playMode;
      const Player::VROverride sessionVR = sessionSwitch.vr;
      const bool openEditor = sessionSwitch.openEditor;
      vector<Player::StackedTable> suspended = std::move(sessionSwitch.suspended);
      sessionSwitch = Player::SessionSwitch();
      {
         LoadProgress loadProgress;
         auto player = std::make_unique<Player>(table, sessionMode, loadProgress, sessionVR);
         player->AdoptSuspendedSessions(std::move(suspended));
         {
            ScopedUserMessageSink msgSink(player->m_liveUI);
            if (openEditor)
               player->m_liveUI->OpenEditorUI();
            if (onSessionStart)
               onSessionStart(player.get());
            player->GameLoop();
         }
         player->TakeTableSwitch(sessionSwitch);
      }
      table->Release();
   }
}


ExportVBSCommand::ExportVBSCommand(const std::filesystem::path& tableFilename)
   : TableBasedCommand(tableFilename)
{
}

void ExportVBSCommand::Execute()
{
   string script;
   if (JSONSerializer::IsPack(m_tableFilename))
   {
      // VPZ pack: the script is the pack's script.vbs file
      if (const auto pack = JSONSerializer::CreateReader(m_tableFilename))
         pack->ReadTextFile("script.vbs", script);
   }
   else
   {
      POLE::Storage rootStorage(POLE::PathToFilename(m_tableFilename).c_str());
      rootStorage.open();
      if (rootStorage.result() == POLE::Storage::Ok && rootStorage.exists("GameStg/Version") && rootStorage.exists("GameStg/GameData"))
      {
         int loadfileversion = 0;
         POLE::Stream versionStream(&rootStorage, "GameStg/Version");
         versionStream.read(reinterpret_cast<unsigned char*>(&loadfileversion), sizeof(int));
         bool isProtected = false;
         POLE::Stream gameStream(&rootStorage, "GameStg/GameData");
         BiffReader reader(&gameStream, loadfileversion, nullptr, 0);
         reader.AsObject(
            [&script, &isProtected](int tag, IObjectReader& reader)
            {
               switch (tag)
               {
               case FID(SECB): // old protection/encryption data
               {
                  struct ProtectionData
                  {
                     int32_t fileversion;
                     int32_t size;
                     uint8_t paraphrase[16 + 8];
                     uint32_t flags;
                     int32_t keyversion;
                     int32_t spare1;
                     int32_t spare2;
                  } protectionData;
                  reader.AsRaw(&protectionData, sizeof(ProtectionData));
                  isProtected = ((protectionData.flags & DISABLE_EVERYTHING) == DISABLE_EVERYTHING) || ((protectionData.flags & DISABLE_SCRIPT_EDITING) == DISABLE_SCRIPT_EDITING);
                  break;
               }
               case FID(CODE): script = reader.AsScript(isProtected); break;
               }
               return true;
            });
      }
   }

   //CComObject<PinTable>* table = LoadTable();
   std::filesystem::path scriptFilename = m_tableFilename;
   scriptFilename.replace_extension(".vbs");
   if (std::ofstream outFile(scriptFilename, std::ios::binary); outFile)
   {
      //outFile.write(table->m_original_table_script.data(), table->m_original_table_script.size());
      outFile << script;
      outFile.close();
   }
   //table->Release();
}


ExportPOVCommand::ExportPOVCommand(const std::filesystem::path& tableFilename)
   : TableBasedCommand(tableFilename)
{
}

void ExportPOVCommand::Execute()
{
   CComObject<PinTable>* table = LoadTable();
   table->ExportBackdropPOV(table->GetSettingsFileName());
   table->Release();
}


PlayTableCommand::PlayTableCommand(const std::filesystem::path& tableFilename)
   : TableBasedCommand(tableFilename)
{
}

void PlayTableCommand::Execute()
{
   PinTable* table = LoadTable();
   PinTable* liveTable = table->CopyForPlay();
   table->Release(); // The live copy keeps the startup table alive
   RunPlayerSessions(liveTable, Player::PlayMode::Play, [this](Player* player) { player->m_disablePauseMenu = m_disablePauseMenu; });
}


AuditTableCommand::AuditTableCommand(const std::filesystem::path& tableFilename)
   : TableBasedCommand(tableFilename)
{
}

void AuditTableCommand::Execute()
{
   CComObject<PinTable>* table = LoadTable();
   table->AuditTable(true);
   table->Release();
}


PovEditCommand::PovEditCommand(const std::filesystem::path& tableFilename)
   : TableBasedCommand(tableFilename)
{
}

void PovEditCommand::Execute() { RunPlayerSessions(LoadTable(), Player::PlayMode::EditPOV); }


#ifdef VPX_ENABLE_WIN32_EDITOR
Win32EditCommand::Win32EditCommand(const std::filesystem::path& tableFilename)
   : TableBasedCommand(tableFilename)
{
}

void Win32EditCommand::Execute()
{
   // win32xx exceptions are reported as a fatal error, others are left to the crash handler (stack trace, minidump)
   try
   {
      WinApp winApp; // win32++ application object: must exist before any wxx window is created
      WinEditor vpxEditor(winApp.GetInstanceHandle());
      vpxEditor.Create(nullptr);
      Win32DialogSink msgSink(vpxEditor.GetHwnd());
      ScopedUserMessageSink scopedMsgSink(&msgSink);
      vpxEditor.LoadEditorSetupFromSettings();
      // A file that fails to load (missing, corrupt, not a table) is reported by the editor, which then simply starts without a table
      if (!m_tableFilename.empty())
      {
         vpxEditor.LoadFileName(m_tableFilename);
         if (!m_tableIniFileName.empty() && FileExists(m_tableIniFileName) && vpxEditor.GetActiveTable())
            vpxEditor.GetActiveTable()->SetSettingsFileName(m_tableIniFileName);
      }
      winApp.Run();
   }
   catch (const CException &e)
   {
      ShowMessage(MsgSeverity::Fatal, e.GetText(), e.what());
      m_exitCode = -1;
   }
}
#endif


LiveEditCommand::LiveEditCommand(const std::filesystem::path& tableFilename)
   : TableBasedCommand(tableFilename)
{
}

void LiveEditCommand::Execute()
{
   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef();
   VPXFileFeedback feedback;

   // Try to load the requested table, if a filename was provided
   bool loadFailed = false;
   if (!m_tableFilename.empty())
   {
      HRESULT hr = E_FAIL;
      if (IsTableFile(m_tableFilename))
         hr = table->LoadGameFromFilename(m_tableFilename, feedback);
      // Same as the Win32 editor: hash/corrupt content errors still keep the loaded table
      loadFailed = FAILED(hr) && (hr != APPX_E_BLOCK_HASH_INVALID) && (hr != APPX_E_CORRUPT_CONTENT);
   }

   if (m_tableFilename.empty() || loadFailed)
   {
      // No table was provided, or loading it failed: fall back to the default table (same as 'New Table' in the editor)
      table->m_glassTopHeight = table->m_glassBottomHeight = 210;
      for (int i = 0; i < 16; i++)
         table->m_rgcolorcustom[i] = RGB(0, 0, 0);
      const std::filesystem::path blankTable = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, "blankTable.vpz");
      g_app->m_fileLocator.FetchAppFile(blankTable, feedback);
      table->LoadGameFromFilename(blankTable, feedback);
      table->m_title = "Table1";
      table->GetSettings().SetIniPath(std::filesystem::path());
      table->m_filename.clear();
   }

   if (!m_tableIniFileName.empty() && FileExists(m_tableIniFileName))
      table->SetSettingsFileName(m_tableIniFileName);

   bool notifyLoadFailed = loadFailed;
   RunPlayerSessions(table, Player::PlayMode::FullEdit,
      [&](Player* player)
      {
         if (std::exchange(notifyLoadFailed, false))
            player->m_liveUI->PushNotification("Failed to load table '" + PathToUTF8(m_tableFilename) + "', starting with a new table", 10000);
      });
}


void FrontendCommand::Execute()
{
   // The frontend's next session starts in the VR state the last ended session was actually in
   Player::VROverride resumeVR = Player::VROverride::Auto;
   Player::VROverride captureReturnVR = Player::VROverride::Auto;
   string captureFeedback;
   for (;;)
   {
      // Host a frontend session on a synthetic empty table, then follow the session switches it
      // requests (playing or editing a table). When a session started from the frontend ends, loop
      // back to a new frontend session; when the frontend session itself ends, leave the app.
      CComObject<PinTable>* table;
      CComObject<PinTable>::CreateInstance(&table);
      table->AddRef();
      table->m_title = "Visual Pinball";
      table->GetSettings().SetIniPath(std::filesystem::path()); // No per-table settings file on the frontend table

      Player::SessionSwitch sessionSwitch;
      sessionSwitch.table = table;
      sessionSwitch.playMode = Player::PlayMode::Frontend;
      sessionSwitch.vr = resumeVR;
      bool lastSessionWasFrontend = false;
      while (sessionSwitch.table != nullptr)
      {
         PinTable* sessionTable = sessionSwitch.table;
         const Player::PlayMode sessionMode = sessionSwitch.playMode;
         const Player::VROverride sessionVR = sessionSwitch.vr;
         const bool openEditor = sessionSwitch.openEditor;
         const Player::CaptureRuntimeOptions captureOptions = sessionSwitch.captureOptions;
         const std::shared_ptr<CaptureSpec> captureSpec = sessionSwitch.captureSpec;
         vector<Player::StackedTable> suspended = std::move(sessionSwitch.suspended);
         sessionSwitch = Player::SessionSwitch();
         {
            LoadProgress loadProgress;
            auto player = std::make_unique<Player>(sessionTable, sessionMode, loadProgress, sessionVR, captureSpec ? &captureOptions : nullptr);
            if (captureSpec)
            {
               player->m_captureSpec = std::make_unique<CaptureSpec>(*captureSpec);
               player->m_nFrameToCapture = captureSpec->mode == CaptureSpec::Mode::Still ? 1 : captureSpec->video.maxFrames;
               player->m_frameCaptureFPS = captureSpec->video.fps;
            }
            player->AdoptSuspendedSessions(std::move(suspended));
            {
               ScopedUserMessageSink msgSink(player->m_liveUI);
               if (openEditor)
                  player->m_liveUI->OpenEditorUI();
               if (sessionMode == Player::PlayMode::Frontend && !captureFeedback.empty())
               {
                  player->m_liveUI->PushNotification(captureFeedback, 6000);
                  captureFeedback.clear();
               }
               player->GameLoop();
            }
            player->TakeTableSwitch(sessionSwitch);
            // The mode the player ended in, not the one it was created in (in-place switches): ending a play session goes back to the frontend
            lastSessionWasFrontend = (player->m_playMode == Player::PlayMode::Frontend);
            if (sessionMode == Player::PlayMode::Frontend)
               captureReturnVR = player->IsVR() ? Player::VROverride::ForceOn : Player::VROverride::Auto;
            if (sessionMode == Player::PlayMode::CaptureAttract)
            {
               // Closed without result nor failure: cancelled (Exit Game on the progress screen)
               const bool cancelled = player->m_captureResults.empty() && !player->m_captureFailed;
               if (player->m_captureResults.empty())
                  player->m_captureFailed = true;
               if (captureSpec != nullptr && captureSpec->batchState != nullptr)
               {
                  captureSpec->batchState->completed++;
                  if (player->m_captureFailed)
                     captureSpec->batchState->failed++;
               }
               if (cancelled)
                  captureFeedback = "Table media capture cancelled";
               else if (player->m_captureFailed)
               {
                  captureFeedback = "Table media capture failed";
                  for (const Player::CaptureResult &result : player->m_captureResults)
                     if (!result.error.empty())
                     {
                        captureFeedback = "Table media capture failed: " + result.error;
                        break;
                     }
               }
               else
                  captureFeedback = "Table media capture complete";
            }
            // A session that ends without a switch sends the host back to the frontend, which
            // resumes in the VR state the ended session was actually in (XR frontend round trip)
            if (sessionSwitch.table == nullptr)
               resumeVR = sessionMode == Player::PlayMode::CaptureAttract ? captureReturnVR : player->IsVR() ? Player::VROverride::ForceOn : Player::VROverride::Auto;
         }
         sessionTable->Release();
      }
      if (lastSessionWasFrontend)
         return;
   }
}


CaptureAttractCommand::CaptureAttractCommand(const std::filesystem::path& tableFilename, int nFrames, int framesPerSecond, bool cutToLoop)
   : TableBasedCommand(tableFilename)
   , m_nFrames(nFrames)
   , m_framesPerSecond(framesPerSecond)
   , m_cutToLoop(cutToLoop)
{
}

CaptureAttractCommand::CaptureAttractCommand(const std::filesystem::path& specFilename)
   : TableBasedCommand(std::filesystem::path())
   , m_specFilename(specFilename)
{
}

static void EmitCaptureProtocolError(const string& message)
{
   nlohmann::ordered_json event;
   event["event"] = "error";
   event["message"] = message;
   std::cout << "VPXCAPTURE " << event.dump() << std::endl;
}

void CaptureAttractCommand::Execute()
{
   CaptureSpec spec;
   const bool specDriven = !m_specFilename.empty();
   if (specDriven)
   {
      try
      {
         spec = CaptureSpec::Load(m_specFilename);
      }
      catch (const std::exception& e)
      {
         EmitCaptureProtocolError(e.what());
         PLOGE << "Invalid capture specification: " << e.what();
         m_exitCode = 1;
         return;
      }
      m_tableFilename = spec.table;
   }
   else
   {
      spec = CaptureSpec::CreateLegacy(m_tableFilename, m_nFrames, m_framesPerSecond, m_cutToLoop);
   }

   if (!std::filesystem::exists(m_tableFilename) || !IsTableFile(m_tableFilename))
   {
      const string message = "Capture table file '" + PathToUTF8(m_tableFilename) + "' was not found or is not a Visual Pinball table";
      if (spec.progressEvents)
         EmitCaptureProtocolError(message);
      PLOGE << message;
      m_exitCode = 1;
      return;
   }

   PLOGI << "Capture mode requested for " << spec.video.maxFrames << " frames at " << spec.video.fps << "FPS from table '" << m_tableFilename << "' "
         << (spec.video.trimToLoop ? "with " : "without ") << "loop truncation";

   CComObject<PinTable>* table = LoadTable();
   if (specDriven)
      spec.ApplyToTable(table);

   LoadProgress loadProgress;
   Player::CaptureRuntimeOptions captureOptions;
   captureOptions.hideWindows = spec.hide;
   if (specDriven)
      for (const CaptureSpec::Display& display : spec.displays)
         if (display.id == CaptureSpec::DisplayId::Playfield)
         {
            captureOptions.playfieldWidth = display.width;
            captureOptions.playfieldHeight = display.height;
            break;
         }
   auto player = std::make_unique<Player>(table, Player::PlayMode::CaptureAttract, loadProgress, specDriven ? Player::VROverride::ForceOff : Player::VROverride::Auto, &captureOptions);
   ScopedUserMessageSink msgSink(nullptr); // Batch capture: report user messages to the log only
   player->m_captureSpec = std::make_unique<CaptureSpec>(spec);
   player->m_nFrameToCapture = spec.mode == CaptureSpec::Mode::Still ? 1 : spec.video.maxFrames;
   player->m_frameCaptureFPS = spec.video.fps;
   player->GameLoop();
   if (player->m_captureResults.empty())
      player->m_captureFailed = true;

   string captureError;
   for (const Player::CaptureResult& result : player->m_captureResults)
      if (!result.error.empty())
      {
         captureError = result.error;
         break;
      }
   if (player->m_captureFailed && captureError.empty())
      captureError = "Capture failed";

   if (spec.progressEvents)
   {
      nlohmann::ordered_json event;
      if (player->m_captureFailed)
      {
         event["event"] = "error";
         event["message"] = captureError.empty() ? "Capture failed"s : captureError;
      }
      else
      {
         event["event"] = "done";
         event["outputs"] = nlohmann::ordered_json::array();
         for (const Player::CaptureResult& result : player->m_captureResults)
         {
            if (result.skipped)
               continue;
            nlohmann::ordered_json output;
            output["display"] = CaptureSpec::GetDisplayId(result.display);
            std::filesystem::path path = result.outputFile;
            if (path.empty())
               for (const CaptureSpec::Display& display : spec.displays)
                  if (display.id == result.display)
                  {
                     path = display.sequencePrefix;
                     break;
                  }
            output["path"] = PathToUTF8(path);
            output["width"] = result.width;
            output["height"] = result.height;
            event["outputs"].push_back(output);
         }
      }
      std::cout << "VPXCAPTURE " << event.dump() << std::endl;
   }
   if (player->m_captureFailed)
      m_exitCode = 1;

   player = nullptr;
   table->Release();
}

HeadlessSimCommand::HeadlessSimCommand(const std::filesystem::path& specFilename)
   : TableBasedCommand(std::filesystem::path())
   , m_specFilename(specFilename)
{
}

static void EmitHeadlessSimProtocolError(const string& message, const int exitCode)
{
   nlohmann::ordered_json event;
   event["protocol"] = "vpxsim/1";
   event["seq"] = 0;
   event["tMs"] = 0;
   event["event"] = "error";
   event["message"] = message;
   event["exitCode"] = exitCode;
   std::cout << "VPXSIM " << event.dump() << std::endl;
}

void HeadlessSimCommand::Execute()
{
   HeadlessSimSpec spec;
   try
   {
      spec = HeadlessSimSpec::Load(m_specFilename);
   }
   catch (const std::exception& e)
   {
      EmitHeadlessSimProtocolError(e.what(), 2);
      PLOGE << "Invalid headless simulation specification: " << e.what();
      m_exitCode = 2;
      return;
   }
   if (!std::filesystem::exists(spec.table) || !IsTableFile(spec.table))
   {
      const string message = "HeadlessSim table file '" + PathToUTF8(spec.table) + "' was not found or is not a Visual Pinball table";
      EmitHeadlessSimProtocolError(message, 2);
      PLOGE << message;
      m_exitCode = 2;
      return;
   }
   if (std::abs(spec.simulation.physicsStepMs - 1.0) > 1e-9)
   {
      const string message = "HeadlessSim currently supports only physicsStepMs=1";
      EmitHeadlessSimProtocolError(message, 2);
      PLOGE << message;
      m_exitCode = 2;
      return;
   }
   if (!spec.simulation.plugins.empty())
   {
      const string message = "HeadlessSim plugins are not supported in this build: simulation.plugins must be empty";
      EmitHeadlessSimProtocolError(message, 2);
      PLOGE << message;
      m_exitCode = 2;
      return;
   }

   m_tableFilename = spec.table;
   if (!spec.tableIni.empty())
   {
      if (!FileExists(spec.tableIni))
      {
         const string message = "HeadlessSim table ini file '" + PathToUTF8(spec.tableIni) + "' was not found";
         EmitHeadlessSimProtocolError(message, 2);
         PLOGE << message;
         m_exitCode = 2;
         return;
      }
      if (m_tableIniFileName.empty())
         m_tableIniFileName = spec.tableIni;
   }
   if (!spec.ini.empty() && !FileExists(spec.ini))
   {
      const string message = "HeadlessSim settings ini file '" + PathToUTF8(spec.ini) + "' was not found";
      EmitHeadlessSimProtocolError(message, 2);
      PLOGE << message;
      m_exitCode = 2;
      return;
   }

   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef();
   VPXFileFeedback feedback;
   const HRESULT loadResult = table->LoadGameFromFilename(m_tableFilename, feedback);
   if (FAILED(loadResult))
   {
      const string message = "HeadlessSim failed to load table '" + PathToUTF8(m_tableFilename) + "'";
      EmitHeadlessSimProtocolError(message, 2);
      PLOGE << message;
      table->Release();
      m_exitCode = 2;
      return;
   }
   if (!m_tableIniFileName.empty() && FileExists(m_tableIniFileName))
      table->SetSettingsFileName(m_tableIniFileName);
   if (!spec.scripts.empty())
   {
      string script = table->GetScript();
      for (const std::filesystem::path& scriptPath : spec.scripts)
      {
         if (!FileExists(scriptPath))
         {
            const string message = "HeadlessSim script file '" + PathToUTF8(scriptPath) + "' was not found";
            EmitHeadlessSimProtocolError(message, 2);
            PLOGE << message;
            table->Release();
            m_exitCode = 2;
            return;
         }
         std::ifstream input(scriptPath, std::ios::binary);
         if (!input.is_open())
         {
            const string message = "HeadlessSim script file '" + PathToUTF8(scriptPath) + "' could not be opened";
            EmitHeadlessSimProtocolError(message, 2);
            PLOGE << message;
            table->Release();
            m_exitCode = 2;
            return;
         }
         std::stringstream buffer;
         buffer << input.rdbuf();
         script += "\r\n";
         script += buffer.str();
      }
      table->SetScript(script);
   }

   ScopedUserMessageSink msgSink(nullptr); // Headless: report user messages to the log only
   try
   {
      HeadlessSim sim(spec);
      m_exitCode = sim.Run(table);
   }
   catch (const std::exception& e)
   {
      const string message = "HeadlessSim failed: "s + e.what();
      EmitHeadlessSimProtocolError(message, 1);
      PLOGE << message;
      m_exitCode = 1;
   }
   table->Release();
}


ValidateTournamentCommand::ValidateTournamentCommand(const std::filesystem::path& tableFilename, const std::filesystem::path& tournamentFilename)
   : TableBasedCommand(tableFilename)
   , m_tournamentFilename(tournamentFilename)
{
}

void ValidateTournamentCommand::Execute()
{
   CComObject<PinTable>* table = LoadTable();
   VPX::TournamentFile::GenerateImageFromTournamentFile(table, m_tournamentFilename);
   table->Release();
}


ConvertTableCommand::ConvertTableCommand(const std::filesystem::path& tableFilename, const std::filesystem::path& targetFilename)
   : TableBasedCommand(tableFilename)
   , m_targetFilename(targetFilename)
{
}

// The format a -Convert path selects: a ".vpx" table file, or a VPZ pack (an existing
// folder selects folder pack mode, a ".vpz" path selects the zip archive file mode)
enum class ConvertPathKind
{
   Invalid,
   Vpx,
   Vpz
};
static ConvertPathKind ClassifyConvertPath(const std::filesystem::path& path)
{
   std::error_code ec;
   if (std::filesystem::is_directory(path, ec))
      return ConvertPathKind::Vpz;
   const string extension = lowerCase(PathToUTF8(path.extension()));
   if (extension == ".vpx")
      return ConvertPathKind::Vpx;
   if (extension == ".vpz")
      return ConvertPathKind::Vpz;
   return ConvertPathKind::Invalid;
}

void ConvertTableCommand::Execute()
{
   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef();
   VPXFileFeedback feedback;
   // Same as the Win32 editor: hash/corrupt content errors still keep the loaded table
   const HRESULT hr = table->LoadGameFromFilename(m_tableFilename, feedback);
   if (FAILED(hr) && (hr != APPX_E_BLOCK_HASH_INVALID) && (hr != APPX_E_CORRUPT_CONTENT))
   {
      ShowMessage(MsgSeverity::Error, "Failed to load table '" + PathToUTF8(m_tableFilename) + '\'', "Table Conversion Error"s);
      table->Release();
      m_exitCode = 1;
      return;
   }
   if (!m_tableIniFileName.empty() && FileExists(m_tableIniFileName))
      table->SetSettingsFileName(m_tableIniFileName);

   // The save format derives from the target path: a folder or a ".vpz" path saves a VPZ
   // pack (an existing folder selects folder pack mode), a ".vpx" path the VPX format
   const HRESULT saveResult = table->SaveAs(m_targetFilename, feedback);
   table->Release();
   if (FAILED(saveResult))
   {
      ShowMessage(MsgSeverity::Error, "Failed to save table to '" + PathToUTF8(m_targetFilename) + '\'', "Table Conversion Error"s);
      m_exitCode = 1;
      return;
   }
   std::cout << "Table converted to '" << PathToUTF8(m_targetFilename) << "'\n";
}


#ifdef __STANDALONE__
int g_argc;
const char **g_argv;
#endif

enum option_names
{
   OPTION_H,
   OPTION_HELP,
   OPTION_QMARK,
#ifdef VPX_HAS_REGISTERED_TYPELIB
   OPTION_UNREGSERVER,
   OPTION_REGSERVER,
#endif
   OPTION_MINIMIZED,
   OPTION_EXTMINIMIZED,
   OPTION_EDIT,
   OPTION_LIVE_EDIT,
#ifdef VPX_ENABLE_WIN32_EDITOR
   OPTION_WIN_EDIT,
#endif
   OPTION_PLAY,
   OPTION_POVEDIT,
   OPTION_POV,
   OPTION_EXTRACTVBS,
   OPTION_INI,
   OPTION_TABLE_INI,
   OPTION_TOURNAMENT,
   OPTION_VERSION,
   OPTION_FRONTEND_EXIT,
   OPTION_AUDIT,
   OPTION_CONVERT,
   OPTION_CAPTURE_ATTRACT,
   OPTION_HEADLESS_SIM,
   OPTION_CUSTOM1,
   OPTION_CUSTOM2,
   OPTION_CUSTOM3,
   OPTION_CUSTOM4,
   OPTION_CUSTOM5,
   OPTION_CUSTOM6,
   OPTION_CUSTOM7,
   OPTION_CUSTOM8,
   OPTION_CUSTOM9,
   OPTION_PREFPATH,
   OPTION_LESSCPUTHREADS,
   OPTION_INVALID,
};
struct CommandLineOption
{
   option_names name;
   string arg;
   string desc;
};

static const CommandLineOption options[] = {
   { OPTION_H, "h"s, string() },
   { OPTION_HELP, "help"s, string() },
   { OPTION_QMARK, "?"s, string() },
#ifdef VPX_HAS_REGISTERED_TYPELIB
   { OPTION_UNREGSERVER, "UnregServer"s, "Unregister VP functions"s },
   { OPTION_REGSERVER, "RegServer"s, "Register VP functions"s },
#endif
   { OPTION_MINIMIZED, "Minimized"s, "[Deprecated] With Play: disable the debugger"s },
   { OPTION_EXTMINIMIZED, "ExtMinimized"s, "[Deprecated, no effect: silently ignored]"s },
   { OPTION_EDIT, "Edit"s, "[opt filename]  Start the table editor (the Win32 editor on Windows editor builds, the live editor elsewhere), optionally loading the given file"s },
   { OPTION_LIVE_EDIT, "LiveEdit"s, "[opt filename]  Start in live editor mode. if a filename is provided, loads it as the table to edit"s },
#ifdef VPX_ENABLE_WIN32_EDITOR
   { OPTION_WIN_EDIT, "WinEdit"s, "[opt filename]  Start the Win32 editor, optionally loading the given file"s },
#endif
   { OPTION_PLAY, "Play"s, "[filename]  Load and play file"s },
   { OPTION_POVEDIT, "PovEdit"s, "[filename]  Load and run file in live editing mode, then export new pov on exit"s },
   { OPTION_POV, "Pov"s, "[filename]  Load, export pov and close"s },
   { OPTION_EXTRACTVBS, "ExtractVBS"s, "[filename]  Load, export table script and close"s },
   { OPTION_INI, "Ini"s, "[filename]  Use a custom settings file instead of loading it from the default location"s },
   { OPTION_TABLE_INI, "TableIni"s,
      "[filename]  Use a custom table settings file. This option is only available in conjunction with a command which specifies a table filename like Play, Edit,..."s },
   { OPTION_TOURNAMENT, "TournamentFile"s, "[table filename] [tournament filename]  Load a table and tournament file and convert to .png"s },
   { OPTION_VERSION, "v"s, "Displays the version"s },
   { OPTION_FRONTEND_EXIT, "exit"s, ""s }, // (ab)used by frontend, not handled by us
   { OPTION_AUDIT, "Audit"s, "[table filename] Audit the table"s },
   { OPTION_CONVERT, "Convert"s, "[source path] [target path]  Convert a table between the .vpx and VPZ pack formats (a folder path selects folder pack mode)"s },
   { OPTION_CAPTURE_ATTRACT, "CaptureAttract"s, "Capture attract mode media (<frames> <fps> <table> [noloop], or <spec.json>)"s },
   { OPTION_HEADLESS_SIM, "HeadlessSim"s, "[spec.json]  Run a table in a display-less simulation session and emit vpxsim/1 JSON lines"s },
   { OPTION_CUSTOM1, "c1"s, "Custom value 1"s },
   { OPTION_CUSTOM2, "c2"s, "Custom value 2"s },
   { OPTION_CUSTOM3, "c3"s, "Custom value 3"s },
   { OPTION_CUSTOM4, "c4"s, "Custom value 4"s },
   { OPTION_CUSTOM5, "c5"s, "Custom value 5"s },
   { OPTION_CUSTOM6, "c6"s, "Custom value 6"s },
   { OPTION_CUSTOM7, "c7"s, "Custom value 7"s },
   { OPTION_CUSTOM8, "c8"s, "Custom value 8"s },
   { OPTION_CUSTOM9, "c9"s, "Custom value 9"s },
   { OPTION_PREFPATH, "PrefPath"s, "[path]  Use a custom preferences path instead of default"s },
   { OPTION_LESSCPUTHREADS, "LessCPUthreads"s, "Limit the amount of parallel execution"s },
};

std::filesystem::path CommandLineProcessor::GetPathFromArg(const string& arg)
{
   string pathString = trim_string(arg);

   // On Windows only, we used to remove leading - or /. This is removed as this is not cross platform and is a bug on the front end side
   //if (!pathString.empty() && ((pathString[0] == '-') || (pathString[0] == '/')))
   //   pathString = pathString.substr(1);

   if (pathString.length() >= 2 && pathString[0] == '"') // Remove " "
      pathString = pathString.substr(1, pathString.size() - 2);

   std::filesystem::path path = PathFromUTF8(pathString);
   path = std::filesystem::absolute(path);
   path = std::filesystem::weakly_canonical(path);
   return path;
}

string CommandLineProcessor::GetCommandLineHelp()
{
   std::stringstream ss;
   for (const auto& opt : options)
   {
      if (opt.name >= OPTION_CUSTOM1 && opt.name <= OPTION_CUSTOM9)
         continue;
      ss << '-' << opt.arg << "  " << opt.desc << '\n';
   }
   ss << "\n\n-c1 [customparam] .. -c9 [customparam]  Custom user parameters that can be accessed in the script via GetCustomParam(X)";
   return ss.str();
}

void CommandLineProcessor::OnCommandLineError(const string& title, const string& message) { ShowMessage(MsgSeverity::Error, message, title); }

void CommandLineProcessor::ProcessCommandLine()
{
#ifndef __STANDALONE__
   int nArgs;
   const string commandLine = MakeString(GetCommandLineW()); // UTF-8 like all strings (the narrow command line is in the ANSI code page)
   const char** szArglist = CommandLineToArgvA(commandLine.c_str(), &nArgs);
   ProcessCommandLine(nArgs, szArglist);
   free(szArglist);
#else
   ProcessCommandLine(g_argc, g_argv);
#endif
}

void CommandLineProcessor::ProcessCommandLine(int nArgs, const char* szArglist[])
{
   g_app->SetCommandLineCustomSettingsFileName(""s);

   const auto findOption = [](const char* arg)
   {
      for (size_t i2 = 0; i2 < std::size(options); ++i2)
         if (StrCompareNoCase(arg, '-' + options[i2].arg) || StrCompareNoCase(arg, '/' + options[i2].arg))
            return static_cast<option_names>(i2);
      return option_names::OPTION_INVALID;
   };

   std::filesystem::path tableIniFileName;
   std::filesystem::path headlessSimIniFileName;
   bool hasExplicitIni = false;
   bool disablePauseMenu = false;
   std::vector<std::unique_ptr<AppCommand>> commands;
   for (int i = 1; i < nArgs; ++i) // skip szArglist[0], contains executable name
   {
      const option_names opt = findOption(szArglist[i]);
      switch (opt)
      {
      case OPTION_INVALID:
         // If the only parameter passed is a table, consider it a /play command. Play or fail the
         // same on every platform: a missing, directory or non-table argument is an error rather
         // than falling back to the editor.
         if ((nArgs == 2) && (i == 1))
         {
            std::filesystem::path filename = GetPathFromArg(szArglist[i]);
            if (!std::filesystem::exists(filename))
            {
               OnCommandLineError("Command Line Error"s, "Table file '" + PathToUTF8(filename) + "' was not found");
               exit(1);
            }
            if (!IsTableFile(filename))
            {
               OnCommandLineError("Command Line Error"s, '\'' + PathToUTF8(filename) + "' is not a Visual Pinball table (.vpx/.vpz)");
               exit(1);
            }
            commands.push_back(std::make_unique<PlayTableCommand>(filename));
            i++;
            break;
         }
         // ignore stuff (directories) that is passed in via frontends (not considered as invalid)
         if ((szArglist[i][0] != '-') && (szArglist[i][0] != '/'))
            break;
         // Really an invalid parameter, show help and exit
         OnCommandLineError("Visual Pinball Usage"s, "Invalid Parameter "s + szArglist[i] + "\n\nValid Parameters are:\n\n" + GetCommandLineHelp());
         exit(1);
         break;

      case OPTION_INI:
         if (i + 1 >= nArgs)
         {
            OnCommandLineError("Command Line Error"s, "Option '"s + szArglist[i] + "' must be followed by a valid setting file path");
            exit(1);
         }
         g_app->SetCommandLineCustomSettingsFileName(GetPathFromArg(szArglist[i + 1]));
         hasExplicitIni = true;
         i++;
         break;

      case OPTION_LESSCPUTHREADS:
         g_app->LimitMultiThreading();
         break;

      case OPTION_CUSTOM1:
      case OPTION_CUSTOM2:
      case OPTION_CUSTOM3:
      case OPTION_CUSTOM4:
      case OPTION_CUSTOM5:
      case OPTION_CUSTOM6:
      case OPTION_CUSTOM7:
      case OPTION_CUSTOM8:
      case OPTION_CUSTOM9:
         if ((i + 1 < nArgs) && (opt - OPTION_CUSTOM1) <= 9)
         {
            g_app->m_customParameters[opt - OPTION_CUSTOM1] = MakeWString(szArglist[i + 1]);
            ++i; // two params processed
         }
         else
         {
            OnCommandLineError("Command Line Error"s, "Missing custom option value after /c..."s);
         }
         break;

      #ifdef VPX_HAS_REGISTERED_TYPELIB
      case OPTION_UNREGSERVER:
         VPApp::m_module.UpdateRegistryFromResource(IDR_VPINBALL, FALSE);
         if (VPApp::m_module.UnregisterServer(TRUE) != S_OK)
            ShowError("Unregister VP functions failed");
         exit(0);
         break;

      case OPTION_REGSERVER:
         VPApp::m_module.UpdateRegistryFromResource(IDR_VPINBALL, TRUE);
         if (VPApp::m_module.RegisterServer(TRUE) != S_OK)
            ShowError("Register VP functions failed");
         exit(0);
         break;
      #endif

      // Deprecated, still accepted for frontend launchers: -Minimized keeps disabling the debugger with -Play
      case OPTION_MINIMIZED:
         disablePauseMenu = true;
         break;
      case OPTION_EXTMINIMIZED:
         break;

      case OPTION_PREFPATH:
      {
         if (i + 1 >= nArgs)
         {
            OnCommandLineError("Command Line Error"s, "Option '"s + szArglist[i] + "' must be followed by a valid folder path");
            exit(1);
         }
         std::filesystem::path path = GetPathFromArg(szArglist[i + 1]);
         if (!DirExists(path))
         {
            std::error_code ec;
            if (std::filesystem::create_directories(path, ec))
            {
               PLOGI << "Pref path created: " << path;
            }
            else
            {
               PLOGE << "Unable to create pref path: " << path;
            }
         }
         g_app->m_fileLocator.SetPrefPath(path);
         i++;
         break;
      }

      case OPTION_H:
      case OPTION_HELP:
      case OPTION_QMARK:
         commands.push_back(std::make_unique<ShowInfoAndExitCommand>("Visual Pinball Usage"s, GetCommandLineHelp(), 0));
         break;

      case OPTION_VERSION:
         commands.push_back(std::make_unique<ShowInfoAndExitCommand>("", "Visual Pinball "s + VP_VERSION_STRING_FULL_LITERAL, 0));
         break;

      case OPTION_EDIT:
      case OPTION_LIVE_EDIT:
#ifdef VPX_ENABLE_WIN32_EDITOR
      case OPTION_WIN_EDIT:
#endif
      {
         // The edit commands take an optional table filename: the next argument is taken as the
         // table filename unless it is another option. A missing or invalid file is still passed
         // along so the command can report the load failure and start without a table instead
         // (only known option names are excluded, as absolute POSIX paths start with '/').
         std::filesystem::path tableFileName;
         if (i + 1 < nArgs)
         {
            const std::filesystem::path candidate = GetPathFromArg(szArglist[i + 1]);
            if (FileExists(candidate) || DirExists(candidate) || (szArglist[i + 1][0] != '-' && findOption(szArglist[i + 1]) == option_names::OPTION_INVALID))
            {
               tableFileName = candidate;
               i++;
            }
         }
         switch (opt)
         {
         case OPTION_LIVE_EDIT: commands.push_back(std::make_unique<LiveEditCommand>(tableFileName)); break;
#ifdef VPX_ENABLE_WIN32_EDITOR
         case OPTION_WIN_EDIT:
         case OPTION_EDIT: commands.push_back(std::make_unique<Win32EditCommand>(tableFileName)); break;
#else
         case OPTION_EDIT: commands.push_back(std::make_unique<LiveEditCommand>(tableFileName)); break;
#endif
         default: break;
         }
         break;
      }

      case OPTION_POVEDIT:
      case OPTION_PLAY:
      case OPTION_AUDIT:
      case OPTION_POV:
      case OPTION_EXTRACTVBS:
      {
         if (i + 1 >= nArgs)
         {
            OnCommandLineError("Command Line Error"s, "Option '"s + szArglist[i] + "' must be followed by a valid table file path");
            exit(1);
         }
         const std::filesystem::path tableFileName = GetPathFromArg(szArglist[i + 1]);
         i++;

         if (!std::filesystem::exists(tableFileName))
         {
            OnCommandLineError("Command Line Error"s, "Table file '" + PathToUTF8(tableFileName) + "' was not found");
            exit(1);
         }
         else if (!IsTableFile(tableFileName))
         {
            OnCommandLineError("Command Line Error"s, '\'' + PathToUTF8(tableFileName) + "' is not a Visual Pinball table (.vpx/.vpz)");
            exit(1);
         }
         else
         {
            switch (opt)
            {
            case OPTION_POVEDIT: commands.push_back(std::make_unique<PovEditCommand>(tableFileName)); break;
            case OPTION_PLAY: commands.push_back(std::make_unique<PlayTableCommand>(tableFileName)); break;
            case OPTION_AUDIT: commands.push_back(std::make_unique<AuditTableCommand>(tableFileName)); break;
            case OPTION_POV: commands.push_back(std::make_unique<ExportPOVCommand>(tableFileName)); break;
            case OPTION_EXTRACTVBS: commands.push_back(std::make_unique<ExportVBSCommand>(tableFileName)); break;
            default: break;
            }
         }
         break;
      }

      case OPTION_HEADLESS_SIM:
      {
         if (i + 1 >= nArgs)
         {
            OnCommandLineError("Command Line Error"s, "Option '"s + szArglist[i] + "' must be followed by a valid headless simulation specification path");
            exit(1);
         }
         const std::filesystem::path specFileName = GetPathFromArg(szArglist[i + 1]);
         if (!FileExists(specFileName))
         {
            OnCommandLineError("Command Line Error"s, "Headless simulation specification file '" + PathToUTF8(specFileName) + "' was not found");
            exit(1);
         }
         try
         {
            const HeadlessSimSpec spec = HeadlessSimSpec::Load(specFileName);
            if (!spec.ini.empty())
               headlessSimIniFileName = spec.ini;
         }
         catch (const std::exception& e)
         {
            // Invalid specifications are reported by HeadlessSimCommand::Execute with exit code 2
            PLOGD << "Unable to load headless simulation specification '" << PathToUTF8(specFileName) << "': " << e.what();
         }
         commands.push_back(std::make_unique<HeadlessSimCommand>(specFileName));
         i++;
         break;
      }
      case OPTION_CAPTURE_ATTRACT:
      {
         if (i + 1 < nArgs)
         {
            const std::filesystem::path specFileName = GetPathFromArg(szArglist[i + 1]);
            if (lowerCase(PathToUTF8(specFileName.extension())) == ".json")
            {
               if (!FileExists(specFileName))
               {
                  OnCommandLineError("Command Line Error"s, "Capture specification file '" + PathToUTF8(specFileName) + "' was not found");
                  exit(1);
               }
               commands.push_back(std::make_unique<CaptureAttractCommand>(specFileName));
               i++;
               break;
            }
         }
         if (i + 3 >= nArgs)
         {
            OnCommandLineError("Command Line Error"s, "Option '"s + szArglist[i] + "' must be followed by the number of frames to capture, the framerate and a valid table file path");
            exit(1);
         }
         int captureAttract = 0;
         if (!try_parse_int(szArglist[i + 1], captureAttract) || captureAttract <= 0)
         {
            OnCommandLineError("Command Line Error"s, "Invalid number of frames"s);
            exit(1);
         }
         int captureAttractFPS = 0;
         if (!try_parse_int(szArglist[i + 2], captureAttractFPS) || captureAttractFPS <= 0)
         {
            OnCommandLineError("Command Line Error"s, "Invalid framerate"s);
            exit(1);
         }
         const std::filesystem::path tableFileName = GetPathFromArg(szArglist[i + 3]);
         if (!std::filesystem::exists(tableFileName))
         {
            OnCommandLineError("Command Line Error"s, "Table file '" + PathToUTF8(tableFileName) + "' was not found");
            exit(1);
         }
         if (!IsTableFile(tableFileName))
         {
            OnCommandLineError("Command Line Error"s, '\'' + PathToUTF8(tableFileName) + "' is not a Visual Pinball table (.vpx/.vpz)");
            exit(1);
         }
         bool captureAttractLoop = true;
         if (i + 4 < nArgs && StrCompareNoCase("noloop"s, szArglist[i + 4]))
         {
            captureAttractLoop = false;
            i += 4;
         }
         else
         {
            captureAttractLoop = true;
            i += 3;
         }
         commands.push_back(std::make_unique<CaptureAttractCommand>(tableFileName, captureAttract, captureAttractFPS, captureAttractLoop));
         break;
      }

      case OPTION_TOURNAMENT:
      {
         if (i + 2 >= nArgs)
         {
            OnCommandLineError("Command Line Error"s, "Option '"s + szArglist[i] + "' must be followed by a valid table file path and a valid tournament file path");
            exit(1);
         }
         const std::filesystem::path tableFileName = GetPathFromArg(szArglist[i + 1]);
         i++;
         if (!std::filesystem::exists(tableFileName))
         {
            OnCommandLineError("Command Line Error"s, "Table file '" + PathToUTF8(tableFileName) + "' was not found");
            exit(1);
         }
         if (!IsTableFile(tableFileName))
         {
            OnCommandLineError("Command Line Error"s, '\'' + PathToUTF8(tableFileName) + "' is not a Visual Pinball table (.vpx/.vpz)");
            exit(1);
         }
         const std::filesystem::path tournamentFileName = GetPathFromArg(szArglist[i + 1]);
         i++;
         if (!FileExists(tournamentFileName))
         {
            OnCommandLineError("Command Line Error"s, "Tournament file '" + PathToUTF8(tournamentFileName) + "' was not found");
            exit(1);
         }
         commands.push_back(std::make_unique<ValidateTournamentCommand>(tableFileName, tournamentFileName));
         break;
      }

      case OPTION_CONVERT:
      {
         if (i + 2 >= nArgs)
         {
            OnCommandLineError(
               "Command Line Error"s, "Option '"s + szArglist[i] + "' must be followed by the source and target table paths: one .vpx file and one VPZ pack (.vpz file or folder)");
            exit(1);
         }
         const std::filesystem::path sourceFileName = GetPathFromArg(szArglist[i + 1]);
         const std::filesystem::path targetFileName = GetPathFromArg(szArglist[i + 2]);
         i += 2;
         const ConvertPathKind sourceKind = ClassifyConvertPath(sourceFileName);
         const ConvertPathKind targetKind = ClassifyConvertPath(targetFileName);
         if (sourceKind == ConvertPathKind::Invalid || targetKind == ConvertPathKind::Invalid || sourceKind == targetKind)
         {
            OnCommandLineError("Command Line Error"s, "Option '" + options[OPTION_CONVERT].arg + "' expects a .vpx path and a VPZ pack path (.vpz file or folder)");
            exit(1);
         }
         if (!std::filesystem::exists(sourceFileName))
         {
            OnCommandLineError("Command Line Error"s, "Table file '" + PathToUTF8(sourceFileName) + "' was not found");
            exit(1);
         }
         if (!IsTableFile(sourceFileName))
         {
            OnCommandLineError("Command Line Error"s, '\'' + PathToUTF8(sourceFileName) + "' is not a Visual Pinball table (.vpx/.vpz)");
            exit(1);
         }
         commands.push_back(std::make_unique<ConvertTableCommand>(sourceFileName, targetFileName));
         break;
      }

      case OPTION_TABLE_INI:
         if (i + 1 >= nArgs)
         {
            OnCommandLineError("Command Line Error"s, "Option '"s + szArglist[i] + "' must be followed by a valid setting file path");
            exit(1);
         }
         tableIniFileName = GetPathFromArg(szArglist[i + 1]);
         i++;
         break;

      default:
         assert(false);
         break;
      }
   }

   if (commands.size() > 1)
   {
      OnCommandLineError("Command Line Error"s, "Multiple command options specified. Please specify only one");
      exit(1);
   }
   // Without an explicit command, start the frontend
   if (commands.empty())
      commands.push_back(std::make_unique<FrontendCommand>());
   m_command = std::move(commands[0]);

   if (disablePauseMenu)
      if (auto playCmd = dynamic_cast<PlayTableCommand*>(m_command.get()); playCmd)
         playCmd->m_disablePauseMenu = true;

   if (!tableIniFileName.empty())
   {
      auto tableCmd = dynamic_cast<TableBasedCommand*>(m_command.get());
      if (tableCmd == nullptr)
      {
         OnCommandLineError("Command Line Error"s, "Option '" + options[OPTION_TABLE_INI].arg + "' must be used in conjunction with a command that specifies a table filename");
         exit(1);
      }
      if (!FileExists(tableIniFileName))
      {
         OnCommandLineError("Command Line Error"s, "Table ini file '" + PathToUTF8(tableIniFileName) + "' was not found");
         exit(1);
      }
      tableCmd->SetTableIniFileName(tableIniFileName);
   }

   // A specification settings file must not override an explicit -Ini option
   if (!hasExplicitIni && !headlessSimIniFileName.empty())
      g_app->SetCommandLineCustomSettingsFileName(GetPathFromArg(PathToUTF8(headlessSimIniFileName)));
}

#ifndef __STANDALONE__
const char** CommandLineProcessor::CommandLineToArgvA(const char* const CmdLine, int* const _argc)
{
   const size_t len = strlen(CmdLine);
   size_t i = ((len + 2) / 2) * sizeof(void*) + sizeof(void*);

   const char** argv = (const char**)malloc(i + (len + 2) * sizeof(char));
   char* _argv = (char*)(((unsigned char*)argv) + i);

   int argc = 0;
   argv[argc] = _argv;
   bool in_QM = false;
   bool in_TEXT = false;
   bool in_SPACE = true;
   i = 0;
   size_t j = 0;

   char a;
   while ((a = CmdLine[i])) {
      if (in_QM) {
         if (a == '\"') {
            in_QM = false;
         }
         else {
            _argv[j] = a;
            j++;
         }
      }
      else {
         switch (a) {
         case '\"':
            in_QM = true;
            in_TEXT = true;
            if (in_SPACE) {
               argv[argc] = _argv + j;
               argc++;
            }
            in_SPACE = false;
            break;
         case ' ':
         case '\t':
         case '\n':
         case '\r':
            if (in_TEXT) {
               _argv[j] = '\0';
               j++;
            }
            in_TEXT = false;
            in_SPACE = true;
            break;
         default:
            in_TEXT = true;
            if (in_SPACE) {
               argv[argc] = _argv + j;
               argc++;
            }
            _argv[j] = a;
            j++;
            in_SPACE = false;
            break;
         }
      }
      i++;
   }
   _argv[j] = '\0';
   argv[argc] = nullptr;

   (*_argc) = argc;
   return argv;
}
#endif
