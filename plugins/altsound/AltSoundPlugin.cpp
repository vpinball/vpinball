// license:GPLv3+

#include <cassert>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <format>
#include <chrono>
#include <algorithm>

#include "common.h"
#include "plugins/VPXPlugin.h"
#include "pinmame/PinMAMEPlugin.h"
#include <altsound.h>

#include "plugins/PluginStrings.h"

using namespace std::string_literals;
using namespace std::string_view_literals;

#ifndef _MSC_VER
#define strcpy_s(A, B, C) strncpy(A, C, B)
#endif

namespace AltSound
{

LPI_IMPLEMENT_CPP // Implement shared log support

   MSGPI_FOLDER_VAL_SETTING(altsoundFolderProp, "Folder", "AltSound Folder", "Folder named 'altsound' with one subfolder per ROM. Used when none is found next to the table (altsound or pinmame/altsound)", true, "", 1024);

static constexpr uint32_t BUFFER_SIZE_FRAMES = 128;

static const MsgPluginAPI* msgApi = nullptr;
static const VPXPluginAPI* vpxApi = nullptr;

static uint32_t endpointId;
static unsigned int getVpxApiId;
static unsigned int getMachineStateId = 0;
static unsigned int onAudioCmdId = 0;
static unsigned int onAudioLegacyCmdId = 0;
static unsigned int onAudioUpdateId = 0;
static unsigned int onPrepareFrameId = 0;
static std::unique_ptr<PinballPlugin::Controller::CtrlItemConsumer<ControllerDef>> controllers;
static std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<AudioSrcId>> altsoundAudioSrc;

static std::atomic<bool> isRunning = false;

// AltSound mixes on VPX's game clock: every frame it renders as much as the game time advanced (OnPrepareFrame), so
// that what it plays stands still when the game time does (pause, lost focus, debugger), like the controller does
// with the time fence. VPX plays the stream from a queue in real time, that underruns with silence: the mixing keeps
// that queue at a lead, to keep it fed between two frames
static constexpr double RENDER_LEAD_S = 0.075;
// After a stall (frames stalled while the game time ran on), game time that would fill the queue beyond twice the lead
// would play late from then on: AltSound skips it instead (not mixed). Mixing it unheard would cut the start of the sounds
// triggered meanwhile, as they all start at the next mix (nothing is mixed during the stall, and with the time fence the
// controller catches up on a stalled game logic in a burst). A stall is a frame taking that many times the usual frame
// interval (a steady low frame rate is not one)
static constexpr double STALL_FACTOR = 3.0;

static uint32_t renderSampleRate = 48000;
static bool renderStarted = false;
static double lastGameTime = 0.0;
static std::chrono::steady_clock::time_point lastRenderTime; // When the last mixed frames were queued
static double queuedS = 0.0; // Estimate of what VPX's queue still holds, in seconds
static double frameIntervalS = 0.0; // Usual interval between two mixes (smoothed, stalls excluded)

// Called by AltSoundRender, on the plugin API thread
static void AudioCallback(const float* samples, size_t frameCount, uint32_t sampleRate, uint32_t channels, void* userData)
{
   if (!isRunning.load(std::memory_order_relaxed) || !msgApi || onAudioUpdateId == 0 || !samples || frameCount == 0)
      return;

   AudioUpdateMsg msg {};
   msg.sourceId = { endpointId, 0 };
   msg.streamId = { endpointId, 0 };
   msg.channelFormat = (channels == 1) ? CTLPI_AUDIO_FORMAT_CHANNEL_MONO : CTLPI_AUDIO_FORMAT_CHANNEL_STEREO;
   msg.sampleFormat = CTLPI_AUDIO_FORMAT_SAMPLE_FLOAT;
   msg.sampleRate = sampleRate;
   msg.volume = 1.0f;
   msg.bufferSize = static_cast<unsigned int>(frameCount * channels * sizeof(float));
   msg.buffer = reinterpret_cast<uint8_t*>(const_cast<float*>(samples)); // Copied by the receiver
   msgApi->BroadcastMsg(endpointId, onAudioUpdateId, &msg);
}

static void RenderAltSound(const double seconds)
{
   const size_t frames = static_cast<size_t>(seconds * renderSampleRate);
   if (frames == 0)
      return;
   AltSoundRender(frames);
   queuedS += static_cast<double>(frames) / renderSampleRate;
}

static void OnPrepareFrame(const unsigned int eventId, void* userData, void* msgData)
{
   if (!isRunning.load(std::memory_order_relaxed) || vpxApi == nullptr)
      return;

   const double gameTime = vpxApi->GetGameTime();
   const auto now = std::chrono::steady_clock::now();
   if (!renderStarted)
   {
      renderStarted = true;
      lastGameTime = gameTime;
      lastRenderTime = now;
      queuedS = 0.0;
      frameIntervalS = 0.0;
   }
   if (gameTime <= lastGameTime)
      return; // The game time stands still: so does AltSound (VPX's queue plays out)

   const double elapsed = std::chrono::duration<double>(now - lastRenderTime).count();
   queuedS = std::max(0.0, queuedS - elapsed);
   lastRenderTime = now;
   const double advance = gameTime - lastGameTime;
   lastGameTime = gameTime;
   const bool stalled = frameIntervalS > 0.0 && elapsed > STALL_FACTOR * frameIntervalS;
   if (!stalled)
      frameIntervalS = frameIntervalS > 0.0 ? 0.9 * frameIntervalS + 0.1 * elapsed : elapsed;

   // Mix what the game time advanced. A queue short of the lead (start, after a pause, frame timing jitter) is topped up
   // (AltSound mixes a bit ahead). After a stall, an excess beyond twice the lead is skipped (see STALL_FACTOR; skipping
   // above the lead would cut the sound on every small frame timing jitter)
   const double excess = queuedS + advance - RENDER_LEAD_S;
   if (stalled && excess > RENDER_LEAD_S)
      RenderAltSound(advance - std::min(excess, advance));
   else
      RenderAltSound(std::max(advance, advance - excess));
}

static void OnGameEvent(const unsigned int eventId, void* userData, void* msgData)
{
   if (isRunning.load(std::memory_order_relaxed))
   {
      // The board number lets AltSound tell apart the two sound boards of System 11 machines (board 1 commands as 0x01xx).
      // The source and the legacy board flag let it take only the stream the pack was made for (new_sound_commands):
      // OnAudioCmd brings the driver's commands and the data writes, OnAudioLegacyCmd the old data writes of the boards
      // whose logging changed in PinMAME 3.7, for the old packs
      const PinMAMEChildBoardEventMsg* const msg = static_cast<const PinMAMEChildBoardEventMsg*>(msgData);
      AltSoundProcessBoardCommandSrc(msg->boardNo, msg->cmd, static_cast<ALTSOUND_CMD_SRC>(msg->src), msg->legacyBoard != 0, 0);
   }
}

static void SetupAltSound()
{
   assert(!isRunning);

   const ControllerDef controller = controllers->With([](const std::vector<ControllerDef>& items) { return items.empty() ? ControllerDef { } : items.front(); });
   if (controller.gameId == nullptr || controller.endpointId == 0)
      return;
   const string pinmamePrefix(PMPI_GAMEID_PREFIX);
   const string gameId = string(controller.gameId).substr(pinmamePrefix.length());

   VPXTableInfo tableInfo {};
   vpxApi->GetTableInfo(&tableInfo);
   const std::filesystem::path tablePath = PluginStrings::PathFromNative(tableInfo.path);

   std::filesystem::path basePath;
   std::filesystem::path altsoundGamePath;

   // Priority 1: altsound/<rom> (library adds /altsound/<rom> to basePath)
   // The base comes from the match, keeping the actual case of its folders (e.g. 'pinmame')
   if (std::filesystem::path path1 = tablePath.empty() ? std::filesystem::path() : find_case_insensitive_file_path(tablePath.parent_path() / "altsound"sv / PluginStrings::PathFromUTF8(gameId)); !path1.empty())
   {
      altsoundGamePath = path1;
      basePath = path1.parent_path().parent_path();
   }
   // Priority 2: pinmame/altsound/<rom>
   else if (std::filesystem::path path2 = tablePath.empty() ? std::filesystem::path() : find_case_insensitive_file_path(tablePath.parent_path() / "pinmame"sv / "altsound"sv / PluginStrings::PathFromUTF8(gameId)); !path2.empty())
   {
      altsoundGamePath = path2;
      basePath = path2.parent_path().parent_path();
   }
   // Priority 3: global setting
   else
   {
      std::filesystem::path altsoundFolder = PluginStrings::PathFromUTF8OrNative(altsoundFolderProp_Get());
      if (!altsoundFolder.empty())
      {
         basePath = altsoundFolder.parent_path();
         altsoundGamePath = find_case_insensitive_file_path(altsoundFolder / PluginStrings::PathFromUTF8(gameId));
      }
   }

   if (basePath.empty())
      return;

   // The library appends 'altsound/<rom>' to the base as is: pass the rom folder name as found on disk, the 'altsound' folder still needs this exact case
   const string romName = altsoundGamePath.empty() ? gameId : PluginStrings::PathToUTF8(altsoundGamePath.filename());
   const std::filesystem::path libraryGamePath = basePath / "altsound"sv / PluginStrings::PathFromUTF8(romName);
   if (std::error_code ec; !std::filesystem::exists(libraryGamePath, ec))
   {
      if (!altsoundGamePath.empty())
         LOGW(std::format("AltSound folder {} is not used: its parent folder must be named 'altsound', with this case", PluginStrings::PathToUTF8(altsoundGamePath)));
      return;
   }
   if (altsoundGamePath.empty())
      altsoundGamePath = libraryGamePath;

   LOGI(std::format("Found altsound directory for game: {} at {}", gameId, PluginStrings::PathToUTF8(altsoundGamePath)));
   PinMAMEMachineStateMsg state { };
   state.version = 1;
   state.hardwareGen = 0;
   msgApi->BroadcastMsg(endpointId, getMachineStateId, &state);

   VPXInfo vpxInfo {};
   vpxApi->GetVpxInfo(&vpxInfo);
   AltSoundSetLogger(vpxInfo.prefPath ? vpxInfo.prefPath : "", ALTSOUND_LOG_LEVEL_INFO, false); // Native narrow path, as the library expects

   LOGI(std::format("Initializing AltSound for game: {}, basePath: {}", gameId, PluginStrings::PathToUTF8(basePath)));

   // Mix at the host output rate so that the host does not resample the stream again
   GetAudioOutputMsg output { .target = CTLPI_AUDIO_TARGET_BACKGLASS, .sampleRate = 0 };
   const unsigned int getAudioOutputMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_GET_OUTPUT_MSG);
   msgApi->BroadcastMsg(endpointId, getAudioOutputMsgId, &output);
   msgApi->ReleaseMsgID(getAudioOutputMsgId);
   const unsigned int sampleRate = (output.sampleRate >= 8000 && output.sampleRate <= 96000) ? output.sampleRate : 48000;

   AltSoundSetHostRendering(true); // Mixed in OnPrepareFrame, on the game time
   if (!AltSoundInit(PluginStrings::PathToNative(basePath), romName, sampleRate, 2, BUFFER_SIZE_FRAMES))
   {
      LOGE("Failed to initialize AltSound for game: " + gameId);
      return;
   }

   AltSoundSetAudioCallback(AudioCallback, nullptr);
   AltSoundSetHardwareGen(static_cast<ALTSOUND_HARDWARE_GEN>(state.hardwareGen));

   renderSampleRate = sampleRate;
   renderStarted = false;
   isRunning.store(true, std::memory_order_relaxed);
   altsoundAudioSrc->SetItem(
      { .id = { endpointId, 0 }, .overrideId = { controller.endpointId, 0 }, .name = "AltSound", .desc = "AltSound audio stream", .target = CTLPI_AUDIO_TARGET_BACKGLASS });

   LOGI("AltSound initialized successfully for game: " + gameId);
}

static void StopAltSound()
{
   if (!isRunning.load(std::memory_order_relaxed))
      return;

   isRunning.store(false, std::memory_order_relaxed);
   AltSoundShutdown();

   AudioUpdateMsg stopStreamMsg;
   stopStreamMsg.sourceId = { endpointId, 0 };
   stopStreamMsg.streamId = { endpointId, 0 };
   stopStreamMsg.buffer = nullptr;
   msgApi->BroadcastMsg(endpointId, onAudioUpdateId, &stopStreamMsg);

   altsoundAudioSrc->ClearItems();
}

}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Plugin lifecycle

using namespace AltSound;

MSGPI_EXPORT void MSGPIAPI AltSoundPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api)
{
   msgApi = api;
   endpointId = sessionId;

   LPISetup(endpointId, msgApi);

   msgApi->RegisterSetting(endpointId, &altsoundFolderProp);

   getVpxApiId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
   msgApi->BroadcastMsg(endpointId, getVpxApiId, &vpxApi);

   onAudioUpdateId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG);

   altsoundAudioSrc = std::make_unique<PinballPlugin::Controller::CtrlItemProvider<AudioSrcId>>(msgApi, endpointId, CTLPI_AUDIO_GET_SRC_MSG, CTLPI_AUDIO_ON_SRC_CHG_MSG);

   controllers = std::make_unique<PinballPlugin::Controller::CtrlItemConsumer<ControllerDef>>(
      msgApi, endpointId, CTLPI_CONTROLLERS_GET_MSG, CTLPI_CONTROLLERS_ON_CHG_MSG,
      [](std::vector<ControllerDef>& items)
      {
         const string pinmamePrefix(PMPI_GAMEID_PREFIX);
         std::erase_if(items, [&pinmamePrefix](const ControllerDef& src) { return !string(src.gameId).starts_with(pinmamePrefix); });
      },
      []() { StopAltSound(); }, []() { SetupAltSound(); });
   controllers->Subscribe();

   msgApi->SubscribeMsg(endpointId, onAudioCmdId = msgApi->GetMsgID(PMPI_NAMESPACE, PMPI_EVT_ON_AUDIO_CMD), OnGameEvent, nullptr);
   msgApi->SubscribeMsg(endpointId, onAudioLegacyCmdId = msgApi->GetMsgID(PMPI_NAMESPACE, PMPI_EVT_ON_AUDIO_LEGACY_CMD), OnGameEvent, nullptr);
   getMachineStateId = msgApi->GetMsgID(PMPI_NAMESPACE, PMPI_GET_MACHINE_STATE);
   msgApi->SubscribeMsg(endpointId, onPrepareFrameId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME), OnPrepareFrame, nullptr);
}

MSGPI_EXPORT void MSGPIAPI AltSoundPluginUnload()
{
   if (isRunning.load(std::memory_order_relaxed))
      StopAltSound();

   msgApi->FlushPendingCallbacks(endpointId);

   controllers->Unsubscribe();
   controllers = nullptr;

   altsoundAudioSrc = nullptr;

   msgApi->UnsubscribeMsg(onAudioCmdId, OnGameEvent, nullptr);
   msgApi->UnsubscribeMsg(onAudioLegacyCmdId, OnGameEvent, nullptr);
   msgApi->UnsubscribeMsg(onPrepareFrameId, OnPrepareFrame, nullptr);
   msgApi->ReleaseMsgID(onPrepareFrameId);
   msgApi->ReleaseMsgID(onAudioUpdateId);
   msgApi->ReleaseMsgID(onAudioCmdId);
   msgApi->ReleaseMsgID(onAudioLegacyCmdId);

   msgApi->ReleaseMsgID(getMachineStateId);

   msgApi->ReleaseMsgID(getVpxApiId);

   vpxApi = nullptr;
   msgApi = nullptr;
}
