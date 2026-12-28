// license:GPLv3+

#include "Controller.h"
#include "Game.h"
#include "Settings.h"
#include "pinmame/PinMAMEPlugin.h"

#include "nlohmann/json.hpp"

#include <thread>
#include <format>
#include <fstream>

#include "plugins/ColorSpace.h"
#include "plugins/VPXPlugin.h" // Only used for optional feature (visual feedback on error)
#include <climits>

#include "plugins/PluginStrings.h"

using json = nlohmann::json;

namespace PinMAME
{

// [0..1] scaled to [0..scale], saturated and rounded. LUM32F is specified as [0..1] but
// nothing stops a producer overshooting, and truncating would bias every shade down
static __forceinline uint8_t saturatedScale(const float v, const float scale) { return (uint8_t)(scale * (v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v) + 0.5f); }

// VPinMAME (see core_dmd_send_vpm) lifts the unlit dots of 4 shade DMDs to dmd_perc0 (20 by default) and interpolates the PWM shades up to
// dmd_perc33 from there, while 16 shade DMDs keep them at 0. 4 shade DMDs have 2 bitplane identify frames, and sources overriding a display
// (e.g. AlphaDMD) are not PinMAME DMDs. Scripts reading the raw pixels get that lift whatever renders them, like with VPinMAME (VPX does the
// same for textboxes and DMD flashers, but only for its legacy renderer, see Flasher::AddLegacyUnlitDots)
static bool HasLegacyUnlitLift(const DisplaySrcId& src)
{
   return src.frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F && src.identifyFormat == CTLPI_DISPLAY_ID_FORMAT_BITPLANE2 && src.overrideId.id == 0;
}
static __forceinline float legacyPercent(const float lum) // [0..1] luminance to VPinMAME's [0..1] percentage, at its default levels
{
   const float v = lum < 0.0f ? 0.0f : lum > 1.0f ? 1.0f : lum;
   return v < (float)(1.0 / 3.0) ? 0.20f + v * (3.f * 0.13f) : v;
}

Controller::Controller(const MsgPluginAPI* api, unsigned int endpointId, const PinmameConfig& config, const std::filesystem::path& memmapPath, const std::filesystem::path& gamedefPath)
   : m_vpmPath(config.vpmPath)
   , m_memmapPath(memmapPath)
   , m_gamedefPath(gamedefPath)
   , m_msgApi(api)
   , m_endpointId(endpointId)
   , m_threadLock(std::this_thread::get_id())
   , m_pinmameConfig({})
   , m_stateSources(
        api, endpointId, CTLPI_STATE_GET_SRC_MSG, CTLPI_STATE_ON_SRC_CHG_MSG,
        [this](std::vector<StateSrcId>& stateSources) { std::erase_if(stateSources, [this](const StateSrcId& src) { return src.id.endpointId != m_endpointId; }); },
        [this]() { m_stateSources.With([this](const std::vector<StateSrcId>& stateSources) { OnStateSrcChanged({}); }); },
        [this]() { m_stateSources.With([this](const std::vector<StateSrcId>& stateSources) { OnStateSrcChanged(stateSources); }); })
{
   memcpy(&m_pinmameConfig, &config, sizeof(m_pinmameConfig));
   memcpy(const_cast<char*>(m_pinmameConfig.vpmPath), config.vpmPath, sizeof(m_pinmameConfig.vpmPath));

   PinmameSetConfig(&m_pinmameConfig);
   PinmameSetHandleKeyboard(0);
   PinmameSetHandleMechanics(0xFF);

   m_getDmdSrcMsgId = m_msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_DISPLAY_GET_SRC_MSG);
   m_onDmdChangedMsgId = m_msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_DISPLAY_ON_SRC_CHG_MSG);
   m_msgApi->SubscribeMsg(m_endpointId, m_onDmdChangedMsgId, OnDmdSrcChanged, this);

   m_stateSources.Subscribe();
}

Controller::~Controller()
{
   assert(m_threadLock == std::this_thread::get_id());

   Stop();

   m_stateSources.Unsubscribe();

   m_msgApi->UnsubscribeMsg(m_onDmdChangedMsgId, OnDmdSrcChanged, this);
   m_msgApi->ReleaseMsgID(m_onDmdChangedMsgId);
   m_msgApi->ReleaseMsgID(m_getDmdSrcMsgId);

   if (m_onDestroyHandler)
      m_onDestroyHandler(this);
   for (const auto& settings : m_gameSettings)
      settings.second->Release();
   for (const auto& roms : m_gameRoms)
      roms.second->Release();
   if (m_settings)
      m_settings->Release();
   delete m_pPinmameMechConfig;
}

string Controller::GetVersion() const
{
   // TODO libpinmame should report its version
   constexpr int nVersionNo0 = 03;
   constexpr int nVersionNo1 = 07;
   constexpr int nVersionNo2 = 00;
   constexpr int nVersionNo3 = 00;
   static const string version = std::format("{:02d}{:02d}{:02d}{:02d}", nVersionNo0, nVersionNo1, nVersionNo2, nVersionNo3);
   return version;
}

Game* Controller::GetGames(const string& name) const
{
   // Game names are case insensitive (PinMAME looks them up ignoring case), so are their settings
   const string key = string_to_lower(name);
   GameSettings* settings;
   if (const auto it = m_gameSettings.find(key); it != m_gameSettings.end())
      settings = it->second;
   else
   {
      // shared settings instance so values written through one Game object
      // are seen by later Games(name) accesses
      settings = new GameSettings();
      m_gameSettings[key] = settings;
   }
   // Same for the ROM list, so that its audit state survives too (VPinMAME also keeps one game list per Controller)
   const auto romsIt = m_gameRoms.find(key);
   Roms* const roms = romsIt != m_gameRoms.end() ? romsIt->second : nullptr;
   struct GameCBData
   {
      const Controller* controller;
      GameSettings* settings;
      Roms* roms;
      Game* game;
   };
   GameCBData cbData { this, settings, roms, nullptr };
   PinmameGetGame(
      name.c_str(),
      [](PinmameGame* pPinmameGame, void* const pUserData)
      {
         GameCBData* pGame = static_cast<GameCBData*>(pUserData);
         pGame->game = new Game(const_cast<Controller*>(pGame->controller), *pPinmameGame, pGame->settings, pGame->roms);
      },
      &cbData);
   if (cbData.game == nullptr)
      cbData.game = new Game(const_cast<Controller*>(this), name, settings, roms);
   if (roms == nullptr)
      m_gameRoms[key] = cbData.game->GetRoms(); // Keeps a reference
   return cbData.game;
}

Settings* Controller::GetSettings()
{
   if (m_settings == nullptr)
      m_settings = new Settings();
   m_settings->AddRef();
   return m_settings;
}

void Controller::SetGameName(const string& name)
{
   m_szGameName = name;
   m_szRomName.clear();
   PINMAME_STATUS status = PinmameGetGame(
      name.c_str(),
      [](PinmameGame* pPinmameGame, void* const pUserData)
      {
         Controller* me = static_cast<Controller*>(pUserData);
         me->m_szRomName = pPinmameGame->name;
         LOGI(std::format("Game found: name={}, description={}, manufacturer={}, year={}", pPinmameGame->name, pPinmameGame->description, pPinmameGame->manufacturer, pPinmameGame->year));
      },
      this);
   if (status == PINMAME_STATUS_OK)
   {
      //m_hidden = false;
   }
   else if (status == PINMAME_STATUS_GAME_ALREADY_RUNNING)
   {
      PSC_FAIL("Game already running.");
   }
   else if (status == PINMAME_STATUS_GAME_NOT_FOUND)
   {
      PSC_FAIL("Game name not found: '%s'.", name.c_str());
   }
   else if (status == PINMAME_STATUS_CONFIG_NOT_SET)
   {
      PSC_FAIL("Config is not set.");
   }
}

void Controller::Run(int32_t hParentWnd, int nMinVersion)
{
   if (m_szRomName.empty())
      return;

   // Disable sound if requested through game's settings object
   Game* game = GetGames(m_szGameName);
   if (game)
   {
      GameSettings* settings = game->GetSettings();
      int sound = settings->GetValue("sound");
      if (sound == 0)
      {
         PinmameConfig* pinmameConfig = new PinmameConfig({ });
         memcpy(pinmameConfig, &m_pinmameConfig, sizeof(m_pinmameConfig));
         memcpy(const_cast<char*>(pinmameConfig->vpmPath), m_pinmameConfig.vpmPath, sizeof(m_pinmameConfig.vpmPath));
         *const_cast<int*>(&pinmameConfig->sampleRate) = 0;
         PinmameSetConfig(pinmameConfig);
         delete pinmameConfig;
      }
      settings->Release();
      game->Release();
   }

   // Apply after PinmameSetConfig: it clears the whole options struct, with it the device mode the table's script set (SolMask(2))
   PinmameSetCheat(m_cheat);
   PinmameSetSolenoidMask(2, m_deviceMode);

   // Search and load a memory map with its platform if provided (see https://github.com/tomlogic/pinmame-nvram-maps)
   if (std::error_code ec; std::filesystem::exists(m_memmapPath, ec))
   {
      std::filesystem::recursive_directory_iterator it(m_memmapPath, std::filesystem::directory_options::skip_permission_denied);
      std::filesystem::recursive_directory_iterator end;
      for (; it != end; ++it)
      {
         if (!it->is_regular_file(ec) || ec)
            continue;
         if (it->path().filename() == "index.json")
         {
            std::ifstream indexFile(it->path());
            if (indexFile.is_open())
            {
               json index;
               try
               {
                  indexFile >> index;
                  if (index.is_object() && index.contains(m_szRomName) && index[m_szRomName].is_string())
                  {
                     // Load memmap
                     const std::filesystem::path subPath = PluginStrings::PathFromUTF8(index[m_szRomName].get<string>());
                     std::ifstream memmapFile(m_memmapPath / subPath, std::ios::binary | std::ios::ate);
                     std::streamsize memmapSize = memmapFile.tellg();
                     memmapFile.seekg(0, std::ios::beg);
                     vector<uint8_t> memmap(memmapSize);
                     memmapFile.read(reinterpret_cast<char*>(memmap.data()), memmapSize);

                     // Find platform reference and loads it (if any)
                     vector<uint8_t> platform;
                     string memmapString(memmap.data(), memmap.data() + memmapSize);
                     json memMapDef = json::parse(memmapString);
                     if (memMapDef.is_object() && memMapDef.contains("_metadata") && memMapDef["_metadata"].is_object() && memMapDef["_metadata"].contains("platform")
                        && memMapDef["_metadata"]["platform"].is_string())
                     {
                        string platformFilename = memMapDef["_metadata"]["platform"].get<string>() + ".json";
                        const std::filesystem::path platformPath = m_memmapPath / "platforms" / PluginStrings::PathFromUTF8(platformFilename);
                        if (!platformFilename.empty() && std::filesystem::exists(platformPath, ec))
                        {
                           std::ifstream platformFile(platformPath, std::ios::binary | std::ios::ate);
                           std::streamsize platformSize = platformFile.tellg();
                           platformFile.seekg(0, std::ios::beg);
                           platform.resize(platformSize);
                           platformFile.read(reinterpret_cast<char*>(platform.data()), platformSize);
                        }
                     }

                     PinmameSetMemMap(platform.data(), platform.size(), memmap.data(), memmap.size());
                  }
               }
               catch (const json::parse_error& e)
               {
                  LOGE("JSON parse error while parsing memmap in " + PluginStrings::PathToUTF8(it->path()) + ": " + e.what());
               }
            }
            break;
         }
      }
   }

   // Search and load a game definition providing user friendly names for the machine's inputs and outputs
   // (see https://github.com/vpinball/pinmame-game-defs), resolving the running driver through the catalog
   vector<uint8_t> gameDef;
   const std::filesystem::path catalogPath = m_gamedefPath / "catalog"sv / "pinmame.json"sv;
   if (std::error_code ec; std::filesystem::exists(m_gamedefPath, ec) && std::filesystem::exists(catalogPath, ec))
   {
      std::ifstream catalogFile(catalogPath);
      if (catalogFile.is_open())
      {
         try
         {
            json catalog;
            catalogFile >> catalog;
            if (catalog.is_object() && catalog.contains("drivers") && catalog["drivers"].is_array())
            {
               for (const json& driver : catalog["drivers"])
               {
                  if (driver.is_object() && driver.contains("id") && driver["id"].is_string() && driver["id"].get<string>() == m_szRomName && driver.contains("definition")
                     && driver["definition"].is_string())
                  {
                     const std::filesystem::path defPath = m_gamedefPath / PluginStrings::PathFromUTF8(driver["definition"].get<string>());
                     std::ifstream defFile(defPath, std::ios::binary | std::ios::ate);
                     if (defFile.is_open())
                     {
                        std::streamsize defSize = defFile.tellg();
                        defFile.seekg(0, std::ios::beg);
                        gameDef.resize(defSize);
                        defFile.read(reinterpret_cast<char*>(gameDef.data()), defSize);
                     }
                     break;
                  }
               }
            }
         }
         catch (const json::parse_error& e)
         {
            LOGE("JSON parse error while parsing gamedef catalog in " + PluginStrings::PathToUTF8(catalogPath) + ": " + e.what());
         }
      }
   }
   PinmameSetGameDef(gameDef.data(), gameDef.size());

   // Trigger startup, status will be either 2 (starting), 1 (running), 0 (stopped, likely after failure)
   PINMAME_STATUS status = PinmameRun(m_szGameName.c_str());
   while (PinmameIsRunning() == 2) // Wait until the machine is either running or stopped
      std::this_thread::sleep_for(std::chrono::milliseconds(75));

   // libpinmame queues its game start notification (which registers all the state sources) to this
   // thread through RunOnMainThread. Dispatch it now so that when Run returns, the state mappings
   // are available and script access to switches/dips/lamps/... reads real emulation states
   m_msgApi->FlushPendingCallbacks(m_endpointId);

   if ((PinmameIsRunning() == 1) && status == PINMAME_STATUS_OK)
   {
      if (m_onGameStartHandler)
         m_onGameStartHandler(this);
   }
   else
   {
      LOGE("Failed to start emulation of rom '"s + m_szRomName + '\'');
      VPXPluginAPI* vpxApi = nullptr;
      unsigned int getVpxApiId = m_msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
      m_msgApi->BroadcastMsg(m_endpointId, getVpxApiId, &vpxApi);
      m_msgApi->ReleaseMsgID(getVpxApiId);
      if (vpxApi)
         vpxApi->PushNotification(("Failed to start emulation of rom '"s + m_szRomName + '\'').c_str(), 10000);
   }
   if (status == PINMAME_STATUS_GAME_ALREADY_RUNNING)
   {
      LOGE("Game already running."s);
   }
}

void Controller::Stop()
{
   PinmameSetTimeFence(0.0);

   // libpinmame defers message dispatch to the main thread through RunOnMainThread, queueing callbacks from its game thread.
   // Flush them so that a queued game start notification is applied before the game end one triggered by PinmameStop.
   m_msgApi->FlushPendingCallbacks(m_endpointId);

   // Always request PinMAME to stop (even if not running) as it also performs memory cleanup
   const bool wasRunning = PinmameIsRunning() != 0;
   PinmameStop();
   while (PinmameIsRunning() != 0) // Wait until the machine is stopped
      std::this_thread::sleep_for(std::chrono::milliseconds(75));
   if (wasRunning && m_onGameEndHandler)
      m_onGameEndHandler(this);

   // The game thread may have queued deferred callbacks while it was shutting down (audio buffers, sound commands, a late game start notification).
   // Dispatch them now, while host side references still keep the released message ids alive.
   m_msgApi->FlushPendingCallbacks(m_endpointId);
}

void Controller::SetMech(int mechNo, int newVal)
{
   if (!m_pPinmameMechConfig)
      m_pPinmameMechConfig = new PinmameMechConfig();

   switch (mechNo)
   {
   case 0:
      PinmameSetMech(newVal, m_pPinmameMechConfig);
      delete m_pPinmameMechConfig;
      m_pPinmameMechConfig = nullptr;
      break;
   case 1: m_pPinmameMechConfig->sol1 = newVal; break;
   case 2: m_pPinmameMechConfig->sol2 = newVal; break;
   case 3: m_pPinmameMechConfig->length = newVal; break;
   case 4: m_pPinmameMechConfig->steps = newVal; break;
   case 5: m_pPinmameMechConfig->type = newVal; break;
   case 6: m_pPinmameMechConfig->acc = newVal; break;
   case 7: m_pPinmameMechConfig->ret = newVal; break;
   case 8: m_pPinmameMechConfig->initialPos = newVal + 1; break;
   default:
      if (mechNo % 10 == 0)
         m_pPinmameMechConfig->sw[(mechNo / 10) - 1].swNo = newVal;
      else if (mechNo % 10 == 1)
         m_pPinmameMechConfig->sw[(mechNo / 10) - 1].startPos = newVal;
      else if (mechNo % 10 == 2)
         m_pPinmameMechConfig->sw[(mechNo / 10) - 1].endPos = newVal;
      else if (mechNo % 10 == 3)
         m_pPinmameMechConfig->sw[(mechNo / 10) - 1].pulse = newVal;
      break;
   }
}

vector<uint8_t> Controller::GetNVRAM() const
{
   vector<PinmameNVRAMState> nvramBuffer(PinmameGetMaxNVRAM());
   const int count = PinmameGetNVRAM(nvramBuffer.data());
   if (count <= 0)
      return vector<uint8_t>();

   vector<uint8_t> buffer(count);
   for (int i = 0; i < count; i++)
      buffer[i] = nvramBuffer[i].currStat;

   return buffer;
}

const vector<PinmameNVRAMState>& Controller::GetChangedNVRAM()
{
   m_nvramStates.resize(PinmameGetMaxNVRAM()); // TODO we should use the actual size of the running machine
   int count = PinmameGetChangedNVRAM(m_nvramStates.data());
   if (count < 0) // report error ?
      count = 0;
   m_nvramStates.resize(count);
   return m_nvramStates;
}

const vector<PinmameSoundCommand>& Controller::GetNewSoundCommands()
{
   m_soundCommands.resize(PinmameGetMaxSoundCommands());
   int count = PinmameGetNewSoundCommands(m_soundCommands.data());
   if (count < 0) // report error ?
      count = 0;
   m_soundCommands.resize(count);
   return m_soundCommands;
}

// Inputs

// Some PinMAME drivers defines a virtual matrix column for cabinet switches and use negative indices to access it (Whitestar for example)
static constexpr int SWITCH_OFFSET = 16;

// Provider-supplied mapping ids are trusted to build the index maps below: bound them to
// keep a buggy source from triggering an out-of-bounds index or a multi-GB vector resize
static constexpr uint32_t MAX_MAPPING_ID = 4095;

void Controller::OnStateSrcChanged(const std::vector<StateSrcId>& stateSources)
{
   m_switches = { };
   m_switchMap.clear();
   m_dipSwitches = { };
   m_dipSwitchMap.clear();
   m_solenoids = { };
   m_solenoidMap.clear();
   m_gis = { };
   m_giMap.clear();
   m_lamps = { };
   m_lampMap.clear();
   for (const StateSrcId& src : stateSources)
   {
      switch (src.id.resId)
      {
      case PMPI_GROUP_SWITCH:
         m_switches = src;
         for (unsigned int i = 0; i < m_switches.nStates; i++)
         {
            if (m_switches.stateDefs[i].dataFormat == CTLPI_STATE_FORMAT_UINT8 && m_switches.stateDefs[i].GetState != nullptr && m_switches.stateDefs[i].SetState != nullptr)
            {
               const int switchOfs = static_cast<int16_t>(m_switches.stateDefs[i].mappingId) + SWITCH_OFFSET;
               if (switchOfs < 0 || switchOfs > MAX_MAPPING_ID)
                  continue;
               if (m_switchMap.size() < switchOfs + 1)
                  m_switchMap.resize(switchOfs + 1, UINT_MAX);
               m_switchMap[switchOfs] = i;
               if (switchOfs < m_switchStates.size())
               {
                  uint8_t bv = m_switchStates[switchOfs] ? 0xFF : 0;
                  m_switches.stateDefs[i].SetState(m_switches.stateDefs[i].callContext, &bv);
               }
            }
         }
         break;

      case PMPI_GROUP_DIPSWITCH:
         m_dipSwitches = src;
         for (unsigned int i = 0; i < src.nStates; i++)
         {
            if (src.stateDefs[i].dataFormat == CTLPI_STATE_FORMAT_UINT8 && m_dipSwitches.stateDefs[i].GetState != nullptr && m_dipSwitches.stateDefs[i].SetState != nullptr)
            {
               // DIP switches are numbered from 1 while Dip(bank) bits are numbered from 0
               if (m_dipSwitches.stateDefs[i].mappingId < 1 || m_dipSwitches.stateDefs[i].mappingId > MAX_MAPPING_ID)
                  continue;
               const unsigned int dipSwitchNo = m_dipSwitches.stateDefs[i].mappingId - 1;
               if (m_dipSwitchMap.size() < dipSwitchNo + 1)
                  m_dipSwitchMap.resize(dipSwitchNo + 1, UINT_MAX);
               m_dipSwitchMap[dipSwitchNo] = i;
               if (dipSwitchNo < m_dipSwitchStates.size() && m_dipSwitchSet[dipSwitchNo])
               {
                  // Applied cached DIP switch states that may have been defined before starting the machine
                  uint8_t bv = m_dipSwitchStates[dipSwitchNo] ? 0xFF : 0;
                  m_dipSwitches.stateDefs[i].SetState(m_dipSwitches.stateDefs[i].callContext, &bv);
               }
            }
         }
         break;

      case PMPI_GROUP_VPM_SOLENOID:
         m_solenoids = src;
         m_prevSolenoidStates.assign(m_solenoids.nStates, 0);
         for (unsigned int i = 0; i < m_solenoids.nStates; i++)
         {
            if (m_solenoids.stateDefs[i].dataFormat == CTLPI_STATE_FORMAT_UINT8 && m_solenoids.stateDefs[i].GetState != nullptr)
            {
               if (m_solenoids.stateDefs[i].mappingId > MAX_MAPPING_ID)
                  continue;
               if (m_solenoidMap.size() < m_solenoids.stateDefs[i].mappingId + 1)
                  m_solenoidMap.resize(m_solenoids.stateDefs[i].mappingId + 1, UINT_MAX);
               m_solenoidMap[m_solenoids.stateDefs[i].mappingId] = i;
            }
         }
         break;

      case PMPI_GROUP_VPM_GI:
         m_gis = src;
         m_prevGIStates.assign(m_gis.nStates, 0);
         for (unsigned int i = 0; i < m_gis.nStates; i++)
         {
            if (m_gis.stateDefs[i].dataFormat == CTLPI_STATE_FORMAT_UINT8 && m_gis.stateDefs[i].GetState != nullptr)
            {
               if (m_gis.stateDefs[i].mappingId > MAX_MAPPING_ID)
                  continue;
               if (m_giMap.size() < m_gis.stateDefs[i].mappingId + 1)
                  m_giMap.resize(m_gis.stateDefs[i].mappingId + 1, UINT_MAX);
               m_giMap[m_gis.stateDefs[i].mappingId] = i;
            }
         }
         break;

      case PMPI_GROUP_VPM_LAMP:
         m_lamps = src;
         m_prevLampStates.assign(m_lamps.nStates, 0);
         for (unsigned int i = 0; i < m_lamps.nStates; i++)
         {
            if (m_lamps.stateDefs[i].dataFormat == CTLPI_STATE_FORMAT_UINT8 && m_lamps.stateDefs[i].GetState != nullptr)
            {
               if (m_lamps.stateDefs[i].mappingId > MAX_MAPPING_ID)
                  continue;
               if (m_lampMap.size() < m_lamps.stateDefs[i].mappingId + 1)
                  m_lampMap.resize(m_lamps.stateDefs[i].mappingId + 1, UINT_MAX);
               m_lampMap[m_lamps.stateDefs[i].mappingId] = i;
            }
         }
         break;

      // TODO Mech
      case PMPI_GROUP_MECH: break;

      case PMPI_GROUP_VPM_MECH: break;
      }
   }
}

bool Controller::GetSwitch(int switchNo) const
{
   const int switchNoOfs = switchNo + SWITCH_OFFSET;
   if (switchNoOfs < 0)
      return false;

   bool swState = false;
   m_stateSources.With(
      [this, &switchNoOfs, &swState](const std::vector<StateSrcId>& states)
      {
         if (switchNoOfs < m_switchMap.size())
         {
            if (const unsigned int index = m_switchMap[switchNoOfs]; index < m_switches.nStates && m_switches.stateDefs[index].GetState != nullptr)
            {
               uint8_t state = 0;
               const StateDef& def = m_switches.stateDefs[index];
               def.GetState(def.callContext, &state);
               swState = state != 0;
               return;
            }
         }
         if (switchNoOfs < m_switchStates.size())
            swState = m_switchStates[switchNoOfs];
      });
   return swState;
}

void Controller::SetSwitch(int switchNo, bool state)
{
   const int switchNoOfs = switchNo + SWITCH_OFFSET;
   if (switchNoOfs < 0)
      return;

   m_stateSources.With(
      [this, &switchNoOfs, &state](const std::vector<StateSrcId>& states)
      {
         if (m_switchStates.size() < switchNoOfs + 1)
            m_switchStates.resize(switchNoOfs + 1, false);
         m_switchStates[switchNoOfs] = state;

         if (switchNoOfs < m_switchMap.size())
            if (const unsigned int index = m_switchMap[switchNoOfs]; index < m_switches.nStates && m_switches.stateDefs[index].SetState != nullptr)
            {
               uint8_t bv = state ? 0xFF : 0;
               m_switches.stateDefs[index].SetState(m_switches.stateDefs[index].callContext, &bv);
            }
      });
}

int Controller::GetDip(int nDipBank) const
{
   if (nDipBank < 0)
      return 0;

   uint8_t result = 0;
   m_stateSources.With(
      [this, &nDipBank, &result](const std::vector<StateSrcId>& states)
      {
         for (int i = 0; i < 8; i++)
         {
            const int dipSwitchNo = nDipBank * 8 + i;
            if (dipSwitchNo < m_dipSwitchMap.size())
            {
               if (const unsigned int index = m_dipSwitchMap[dipSwitchNo]; index < m_dipSwitches.nStates && m_dipSwitches.stateDefs[index].GetState != nullptr)
               {
                  uint8_t state = 0;
                  const StateDef& def = m_dipSwitches.stateDefs[index];
                  def.GetState(def.callContext, &state);
                  if (state != 0)
                     result |= 1u << i;
                  continue;
               }
            }
            // Not provided by the core yet (it comes after the machine started): use the state the script set, else the one of the machine
            // (its defaults or its NVRAM), as core.vbs takes this value as the default of the table options, which it then writes back
            const bool state = dipSwitchNo < m_dipSwitchStates.size() && m_dipSwitchSet[dipSwitchNo] ? m_dipSwitchStates[dipSwitchNo] : (PinmameGetDIP(nDipBank) & (1 << i)) != 0;
            if (state)
               result |= 1u << i;
         }
      });
   return result;
}

void Controller::SetDip(int nDipBank, int byteState)
{
   if (nDipBank < 0)
      return;

   m_stateSources.With(
      [this, &nDipBank, &byteState](const std::vector<StateSrcId>& states)
      {
         for (int i = 0; i < 8; i++)
         {
            const int dipSwitchNo = nDipBank * 8 + i;
            bool state = (byteState & (1u << i)) != 0;

            if (m_dipSwitchStates.size() < dipSwitchNo + 1)
            {
               m_dipSwitchStates.resize(dipSwitchNo + 1, false);
               m_dipSwitchSet.resize(dipSwitchNo + 1, false);
            }
            m_dipSwitchStates[dipSwitchNo] = state;
            m_dipSwitchSet[dipSwitchNo] = true;

            if (dipSwitchNo < m_dipSwitchMap.size())
            {
               if (const unsigned int index = m_dipSwitchMap[dipSwitchNo]; index < m_dipSwitches.nStates && m_dipSwitches.stateDefs[index].SetState != nullptr)
               {
                  uint8_t bv = (state != 0) ? 0xFF : 0;
                  m_dipSwitches.stateDefs[index].SetState(m_dipSwitches.stateDefs[index].callContext, &bv);
               }
            }
         }
      });
}

// Each mask half is a 32-bit integer for scripts, as in VPinMAME (bit 31 set reads as negative)
int32_t Controller::GetSolMask(int nLow) const
{
   switch (nLow)
   {
   case 0: return static_cast<int32_t>(static_cast<uint32_t>(m_solMask));
   case 1: return static_cast<int32_t>(static_cast<uint32_t>(m_solMask >> 32));
   case 2: return m_deviceMode;
   default: return -1;
   }
}

void Controller::SetSolMask(int nLow, int32_t newVal)
{
   switch (nLow)
   {
   // Through uint32_t: a negative half (e.g. -1, all solenoids) must not sign extend into the other half
   case 0: m_solMask = (m_solMask & 0xFFFFFFFF00000000ULL) | static_cast<uint32_t>(newVal); break;
   case 1: m_solMask = (m_solMask & 0x00000000FFFFFFFFULL) | (static_cast<uint64_t>(static_cast<uint32_t>(newVal)) << 32); break;
   case 2:
      if (DM_BINARY <= newVal && newVal <= DM_PHYSOUT)
      {
         m_deviceMode = (DeviceMode)newVal;
         PinmameSetSolenoidMask(2, newVal);
      }
      break;
   }
}

int Controller::GetModOutputType(int output, int no) const
{
   return output != static_cast<PINMAME_MOD_OUTPUT_TYPE>(PINMAME_MOD_OUTPUT_TYPE_SOLENOID) ? 0 : PinmameGetModOutputType(output, no);
}

void Controller::SetModOutputType(int output, int no, int newVal)
{
   if (output == static_cast<PINMAME_MOD_OUTPUT_TYPE>(PINMAME_MOD_OUTPUT_TYPE_SOLENOID))
      PinmameSetModOutputType(output, no, static_cast<PINMAME_MOD_OUTPUT_TYPE>(newVal));
}

bool Controller::GetSolenoid(int solenoid) const
{
   uint8_t solState = 0;
   m_stateSources.With(
      [this, &solenoid, &solState](const std::vector<StateSrcId>& states)
      {
         if (solenoid >= 0 && solenoid < m_solenoidMap.size())
            if (const unsigned int index = m_solenoidMap[solenoid]; index < m_solenoids.nStates)
            {
               const StateDef& def = m_solenoids.stateDefs[index];
               def.GetState(def.callContext, &solState);
            }
         });
   // state is either 0/1 or 0..255; any level above 0 is on, as in VPinMAME: a coil may report less than half while on
   // (Capcom's flippers report their strength setting)
   return solState > 0;
}

bool Controller::GetLamp(int lamp) const
{
   uint8_t lampState = 0;
   m_stateSources.With(
      [this, &lamp, &lampState](const std::vector<StateSrcId>& states)
      {
         if (lamp >= 0 && lamp < m_lampMap.size())
            if (const unsigned int index = m_lampMap[lamp]; index < m_lamps.nStates)
            {
               const StateDef& def = m_lamps.stateDefs[index];
               def.GetState(def.callContext, &lampState);
            }
      });
   // state is either 0/1 or 0..255
   return lampState > (m_deviceMode != DM_PHYSOUT ? 0 : 127);
}

int Controller::GetGIString(int giString) const
{
   uint8_t giState = 0;
   m_stateSources.With(
      [this, &giString, &giState](const std::vector<StateSrcId>& states)
      {
         if (giString >= 0 && giString < m_giMap.size())
            if (const unsigned int index = m_giMap[giString]; index < m_gis.nStates)
            {
               const StateDef& def = m_gis.stateDefs[index];
               def.GetState(def.callContext, &giState);
            }
      });
   return giState;
}

const vector<PinmameLampState>& Controller::GetChangedLamps() const
{
   m_changedLamps.clear();
   m_stateSources.With(
      [this](const std::vector<StateSrcId>& states)
      {
         uint8_t state = 0;
         for (unsigned int lampIndex = 0; lampIndex < m_lamps.nStates; lampIndex++)
         {
            const StateDef& def = m_lamps.stateDefs[lampIndex];
            if (def.dataFormat != CTLPI_STATE_FORMAT_UINT8 || def.GetState == nullptr)
               continue;
            if (def.GetState(def.callContext, &state); m_prevLampStates[lampIndex] == state)
               continue;
            m_prevLampStates[lampIndex] = state;
            m_changedLamps.emplace_back(def.mappingId, state);
         }
      });
   return m_changedLamps;
}

const vector<PinmameGIState>& Controller::GetChangedGIStrings() const
{
   m_changedGIs.clear();
   m_stateSources.With(
      [this](const std::vector<StateSrcId>& states)
      {
         uint8_t state = 0;
         for (unsigned int giIndex = 0; giIndex < m_gis.nStates; giIndex++)
         {
            const StateDef& def = m_gis.stateDefs[giIndex];
            if (def.dataFormat != CTLPI_STATE_FORMAT_UINT8 || def.GetState == nullptr)
               continue;
            if (def.GetState(def.callContext, &state); m_prevGIStates[giIndex] == state)
               continue;
            m_prevGIStates[giIndex] = state;
            m_changedGIs.emplace_back(def.mappingId, state);
         }
      });
   return m_changedGIs;
}

const vector<PinmameSolenoidState>& Controller::GetChangedSolenoids() const
{
   m_changedSolenoids.clear();
   m_stateSources.With(
      [this](const std::vector<StateSrcId>& states)
      {
         uint8_t state = 0;
         for (unsigned int solIndex = 0; solIndex < m_solenoids.nStates; solIndex++)
         {
            const StateDef& def = m_solenoids.stateDefs[solIndex];
            if (def.dataFormat != CTLPI_STATE_FORMAT_UINT8 || def.GetState == nullptr)
               continue;
            if (def.GetState(def.callContext, &state); m_prevSolenoidStates[solIndex] == state)
               continue;
            m_prevSolenoidStates[solIndex] = state;
            if (def.mappingId == 0 || def.mappingId > 64 || (m_solMask & (1ULL << (def.mappingId - 1))) != 0)
               m_changedSolenoids.emplace_back(def.mappingId, state);
         }
      });
   return m_changedSolenoids;
}


// Segment Displays

const vector<PinmameLEDState>& Controller::GetChangedLEDs(int nHigh, int nLow, int nnHigh, int nnLow)
{
   m_ledStates.resize(PinmameGetMaxLEDs()); // TODO we should use the actual size of the running machine
   uint64_t mask = ((uint64_t)nHigh << 32) | (uint64_t)nLow;
   uint64_t mask2 = ((uint64_t)nnHigh << 32) | (uint64_t)nnLow;
   int count = PinmameGetChangedLEDs(mask, mask2, m_ledStates.data());
   if (count < 0) // report error ?
      count = 0;
   m_ledStates.resize(count);
   return m_ledStates;
}


// DMD Displays

void Controller::OnDmdSrcChanged(const unsigned int msgId, void* userData, void* msgData)
{
   Controller* me = static_cast<Controller*>(userData);
   assert(me->m_threadLock == std::this_thread::get_id());
   me->m_dmdUpdatePending = true;
}

void Controller::UpdateDmdSrc()
{
   assert(m_threadLock == std::this_thread::get_id());
   if (!m_dmdUpdatePending)
      return;

   m_dmdUpdatePending = false;
   m_defaultDmd = { };
   unsigned int largest = 128;
   GetDisplaySrcMsg getSrcMsg = { 0, 0, nullptr };
   m_msgApi->BroadcastMsg(m_endpointId, m_getDmdSrcMsgId, &getSrcMsg);
   vector<DisplaySrcId> displaySources(getSrcMsg.count);
   getSrcMsg = { getSrcMsg.count, 0, displaySources.data() };
   m_msgApi->BroadcastMsg(m_endpointId, m_getDmdSrcMsgId, &getSrcMsg);
   for (const DisplaySrcId& src : displaySources)
   {
      // A video screen is not a DMD, and selection here is only by width, so e.g. Pinball 2000's 640x480 CRT would
      // otherwise win outright and be handed to table scripts as the game's DMD. Those machines have none, so the
      // accessors below report a size of 0 rather than a frame in whatever format that screen happens to use
      const unsigned int family = src.hardware & CTLPI_DISPLAY_HARDWARE_FAMILY_MASK;
      if (family == CTLPI_DISPLAY_HARDWARE_CRT_DISPLAY || family == CTLPI_DISPLAY_HARDWARE_LCD_DISPLAY)
         continue;
      if (src.id.endpointId == m_endpointId && src.width >= largest)
      {
         m_defaultDmd = src;
         largest = src.width;
      }
   }
}

int Controller::GetRawDmdWidth()
{
   UpdateDmdSrc();
   return m_defaultDmd.id.id != 0 ? m_defaultDmd.width : 0;
}

int Controller::GetRawDmdHeight()
{
   UpdateDmdSrc();
   return m_defaultDmd.id.id != 0 ? m_defaultDmd.height : 0;
}

std::vector<uint8_t> Controller::GetRawDmdPixels()
{
   UpdateDmdSrc();
   std::vector<uint8_t> pixels;
   if (m_defaultDmd.id.id == 0)
      return pixels;
   const DisplayFrame frame = m_defaultDmd.GetRenderFrame(m_defaultDmd.callContext);
   const int size = m_defaultDmd.width * m_defaultDmd.height;
   if (m_defaultDmd.frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F)
   {
      pixels.resize(size);
      const float* const __restrict framef = static_cast<const float*>(frame.frame);
      // Scaling the linear luminance is intended, and is not the sRGB encode the rest
      // of this file does: it reproduces VPinMAME's legacy default dmd_perc0/33/66 curve, which sends
      // the PWM duty cycles 0, 1/3, 2/3, 1 out as 0, 33, 67, 100 (see core_dmd_send_vpm).
      // Consumers decode that with an sRGB EOTF, so encoding here too would brighten every mid
      // shade (61 and 84 instead of 33 and 67). The unlit dots of 4 shade DMDs are lifted like VPinMAME
      // does (see HasLegacyUnlitLift)
      if (HasLegacyUnlitLift(m_defaultDmd))
         for (int i = 0; i < size; i++)
            pixels[i] = saturatedScale(legacyPercent(framef[i]), 100.f);
      else
         for (int i = 0; i < size; i++)
            pixels[i] = saturatedScale(framef[i], 100.f);
   }
   else if (m_defaultDmd.frameFormat == CTLPI_DISPLAY_FORMAT_SRGB888)
   {
      pixels.resize(size);
      const uint8_t* const __restrict framef = static_cast<const uint8_t*>(frame.frame);
      // Linearize, weight, then re-encode: the 0..100 percentage is itself gamma encoded,
      // while the Rec.709 weights only give a luminance on linear values
      for (int i = 0; i < size; i++)
         pixels[i] = VPXColorSpace::LinearToPercent(VPXColorSpace::SRGBToLuminance(framef[i * 3], framef[i * 3 + 1], framef[i * 3 + 2]));
   }
   else if (m_defaultDmd.frameFormat == CTLPI_DISPLAY_FORMAT_SBGRA8888)
   {
      pixels.resize(size);
      const uint8_t* const __restrict framef = static_cast<const uint8_t*>(frame.frame);
      for (int i = 0; i < size; i++)
         pixels[i] = VPXColorSpace::LinearToPercent(VPXColorSpace::SRGBToLuminance(framef[i * 4 + 2], framef[i * 4 + 1], framef[i * 4]));
   }
   return pixels;
}

std::vector<uint32_t> Controller::GetRawDmdColoredPixels()
{
   UpdateDmdSrc();
   std::vector<uint32_t> pixels;
   if (m_defaultDmd.id.id == 0)
      return pixels;
   const DisplayFrame frame = m_defaultDmd.GetRenderFrame(m_defaultDmd.callContext);
   const int size = m_defaultDmd.width * m_defaultDmd.height;
   if (m_defaultDmd.frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F)
   {
      pixels.resize(size);
      const float* const __restrict framef = static_cast<const float*>(frame.frame);
      const bool lift = HasLegacyUnlitLift(m_defaultDmd);
      // TODO implement original PinMAME / VPinMAME coloring
      if (lift)
      {
      for (int i = 0; i < size; i++)
      {
         // Scaled, not sRGB encoded, for the same reason as GetRawDmdPixels above: VPinMAME emits tint * perc/100 per component
         const uint32_t lum = saturatedScale(legacyPercent(framef[i]), 255.f);
         pixels[i] = (lum << 16) | (lum << 8) | lum;
      }
      }
      else
      for (int i = 0; i < size; i++)
      {
         // Scaled, not sRGB encoded, for the same reason as GetRawDmdPixels above: VPinMAME emits tint * perc/100 per component
         const uint32_t lum = saturatedScale(framef[i], 255.f);
         pixels[i] = (lum << 16) | (lum << 8) | lum;
      }
   }
   else if (m_defaultDmd.frameFormat == CTLPI_DISPLAY_FORMAT_SRGB888)
   {
      pixels.resize(size);
      const uint8_t* const __restrict framef = static_cast<const uint8_t*>(frame.frame);
      for (int i = 0; i < size; i++)
         pixels[i] = ((uint32_t)framef[i * 3] << 16) | ((uint32_t)framef[i * 3 + 1] << 8) | framef[i * 3 + 2];
   }
   else if (m_defaultDmd.frameFormat == CTLPI_DISPLAY_FORMAT_SBGRA8888)
   {
      pixels.resize(size);
      const uint32_t* const __restrict framef = static_cast<const uint32_t*>(frame.frame);
      for (int i = 0; i < size; i++)
         pixels[i] = framef[i] & 0x00FFFFFFu; // b,g,r,a bytes are 0xAARRGGBB, the 0x00RRGGBB wanted here without alpha
   }
   return pixels;
}

}
