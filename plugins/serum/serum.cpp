// license:GPLv3+

#include "plugins/MsgPlugin.h"
#include "plugins/VPXPlugin.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/LoggingPlugin.h"
#include "plugins/SerumPlugin.h"
#include "pinmame/PinMAMEPlugin.h"
#include "common.h"
#include "serum-decode.h"

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <random>
#include <algorithm>
#include <thread>
#include <vector>

#include "plugins/PluginStrings.h"

///////////////////////////////////////////////////////////////////////////////
// Serum Colorization plugin
//
// This plugin rely on the generic message plugin API and the generic controller
// plugin API, but also on VPX API to locate serum file

namespace Serum
{

using namespace std::string_literals;
using namespace std::string_view_literals;
using namespace PinballPlugin::Controller;

LPI_IMPLEMENT_CPP // Implement shared log support

static const MsgPluginAPI* msgApi = nullptr;
static uint32_t endpointId;

static unsigned int onDmdTrigger;
static unsigned int onTriggerScene;
static unsigned int onLightEffects;
static std::minstd_rand std_rand;

static std::unique_ptr<CtrlItemConsumer<ControllerDef>> controllers;
static std::unique_ptr<class SerumColorizer> colorizer;

MSGPI_FOLDER_VAL_SETTING(serumPathProp, "SerumPath", "Serum Folder", "Folder that contains one subfolder per ROM with the Serum colorization file (cROMc). Used when none is found next to the table", true, "", 1024);
// Serum skips frames it cannot identify. How long to keep showing the last
// known-good colorized frame before giving up on the unknown run, and how many
// unknown frames to skip within it, are colorization- and ROM-dependent, so
// they have to be tunable by the host. libserum defaults to 0/0, which means
// "no timeout, skip nothing".
MSGPI_INT_VAL_SETTING(serumIgnoreUnknownFramesTimeoutProp, "IgnoreUnknownFramesTimeout", "Ignore unknown frames timeout",
   "Milliseconds to keep the last colorized frame while frames cannot be identified (0 disables)", true, 0, 65535, 0);
MSGPI_INT_VAL_SETTING(serumMaxUnknownFramesToSkipProp, "MaximumUnknownFramesToSkip", "Maximum unknown frames to skip",
   "How many consecutive unidentified frames may be skipped (0 disables)", true, 0, 255, 0);
// How often the colorizer looks for a new DMD frame to identify.
//
// The default is the 60 Hz the original PinMAME code evaluated frames at, and
// what this plugin has always used. Nothing depends on the rate: rotation
// timing runs off the wall clock, so it only decides which frames are seen.
//
// It is a setting because which frames are seen is ROM-dependent. A ROM that
// emits a frame every 2-4 ms -- transitional runs, a wipe or a fade -- is
// sampled once in four to eight here, and GetIdentifyFrame is a latest-value
// register with no history, so the rest are gone. Usually that is what the
// colorization wants, those frames being ones no author colorized. But the
// convention is to identify the first frame of such a run and let it start a
// rotation scene standing in for the sequence, and that frame is the newest one
// for only as long as the run's own frame time. A 60 Hz poll lands inside a 4 ms
// window roughly one time in four; when it misses, the scene never starts and
// the transition sits on the last good frame instead of animating.
//
// Lowering this catches those frames, at the price of running Serum_Colorize on
// every distinct frame rather than one in several -- and an unidentified frame
// takes libserum's full-search path. Whether that is affordable depends on the
// host, which is the other reason this is not simply lowered for everyone: a
// desktop absorbs it and a Raspberry Pi or Android device may not.
//
// PUP triggers do not depend on this. Authors put those on clearly identifiable
// frames outside the fast runs, which stay newest long enough to be sampled at
// any of these rates.
MSGPI_INT_VAL_SETTING(serumIdentifyPollIntervalProp, "IdentifyPollInterval", "Identify poll interval (microseconds)",
   "How often to look for a new DMD frame to colorize. 16666 is 60Hz, the historical rate. Lower values catch the short-lived frames that start a rotation scene, at a higher CPU cost.",
   true, 250, 50000, 16666);
// A Serum v2 colorization can carry a 32 row and a 64 row output, and by
// default both are requested and both are published. Two things go wrong with
// that in a host driving one fixed panel:
//
// - Nothing downstream can say which one it wants. The two published sources
//   share an overrideId, and consumers disagree about how to break the tie --
//   DMDUtilPlugin takes the largest colour depth, ResURIResolver breaks on the
//   first match -- so a 128x32 panel can end up downscaling a colorization that
//   was upscaled to 256x64.
// - libserum computes and holds both outputs. That is work and memory spent on
//   an output nothing will display, and the memory is the larger half of it: a
//   recent cineastic colorization wants hundreds of megabytes for the SD plane
//   alone, which a Raspberry Pi or an Android device does not have twice.
//
// Disabling a size is therefore a performance option for a host that knows its
// panel, and it costs the ability to drive a display of the other size. Nothing
// is disabled unless asked.
const char* serumDisabledSizeLiterals[] = { "None", "32px height", "64px height" };
MSGPI_ENUM_VAL_SETTING(serumDisabledSizeProp, "DisabledSize", "Disabled size",
   "Colorization output size to skip entirely, saving the memory and the work of producing it. For hosts driving one fixed panel.", true, 0, 3,
   serumDisabledSizeLiterals, 0);
// A colorization can carry PUP triggers of its own, which this plugin forwards
// on "Serum"/"OnDmdTrigger:1" for PUP and DOF to act on. Whether that is wanted
// depends on the setup rather than on the colorization: a pack author may be
// driving PUP from a .pup.csv instead and want the colorization's own triggers
// out of the way, and a host with no PUP at all has no use for them.
//
// libserum reports them unless told otherwise (keepTriggersInternal defaults to
// false), so the default here keeps what the plugin has always done. Note that
// libserum's own switch is global rather than per-instance, which is why this
// is applied on every load rather than once.
MSGPI_BOOL_VAL_SETTING(serumPupTriggersProp, "PupTriggers", "Report colorization PUP triggers",
   "Forward the PUP triggers embedded in the colorization to PUP and DOF", true, true);

// DMD event source: this plugin advertises that it identifies DMD frames for
// a controller and broadcasts the corresponding triggers on an event message.
// Advertised like the other controller resources (GetSrc/OnSrcChanged messages
// resolved in the CTLPI_NAMESPACE namespace by the CtrlItem helpers).
//
// Consumers carry their own copy of this contract -- see B2SPluginEventStream.h.
// It is part of the wire contract, so it changes in both places or neither.
static constexpr const char* dmdEventSrcGetMsgName = "GetDmdEventSrc:1";
static constexpr const char* dmdEventSrcOnChangeMsgName = "OnDmdEventSrcChanged:1";

struct DMDEventSrcId
{
   ControllerDef covered; // Controller whose DMD frames this source identifies
   const char* triggerEventName; // Trigger event message name, in the "Serum" message namespace, carrying a pointer to an unsigned int (trigger id) as message data
};

inline bool operator==(const DMDEventSrcId& a, const DMDEventSrcId& b)
{
   return a.covered == b.covered //
      && a.triggerEventName == b.triggerEventName; // pointer identity, not string content
}

// Claims the game whose DMD frames this plugin identifies. Held here rather
// than by the colorizer because it is published before the colorization is
// loaded -- see OnControllerChanged.
static std::unique_ptr<CtrlItemProvider<DMDEventSrcId>> dmdEventSrc;
static std::string dmdEventSrcGameId;

// The setting names the size to skip, so every size it does not name is
// produced. A value outside the enum degrades to "skip nothing" rather than to
// no output at all.
static bool IsResolutionRequested(int rows)
{
   switch (serumDisabledSizeProp_Get())
   {
   case 1: return rows != 32;
   case 2: return rows != 64;
   default: return true;
   }
}

static unsigned int SerumRequestFlags()
{
   unsigned int flags = 0;
   if (IsResolutionRequested(32))
      flags |= FLAG_REQUEST_32P_FRAMES;
   if (IsResolutionRequested(64))
      flags |= FLAG_REQUEST_64P_FRAMES;
   return flags;
}

// Routes libserum's own diagnostics into the plugin log.
//
// Without this they are discarded: libserum only logs through a callback, and
// nothing installed one. A failed load therefore reported "Failed to load
// colorization data" and nothing else, while libserum had already said exactly
// what was wrong - wrong header, version too old, size mismatch - into a
// callback that was never set.
static void SERUM_CALLBACK OnSerumLog(const char* format, va_list args, const void* /*userData*/)
{
   if (format == nullptr)
      return;
   char buffer[1024];
   vsnprintf(buffer, sizeof(buffer), format, args);
   LOGI(buffer);
}

// A colorized frame handed to consumers without blocking the colorize thread.
//
// The colorizer writes the slot it is not handing out and then flips an atomic
// index, so GetRenderFrame is an atomic load and a pointer. It can no longer
// wait on a colorize pass, which is what allowed a long pass -- a scene
// trigger, or a run of rotations -- to stall the host's main loop for as long
// as it took. Publishing a copy is also what lets the pass run outside any
// lock at all: libserum's state is then touched only by the colorize thread.
//
// Two slots are enough. A consumer copies the frame it is given straight away,
// and the slot it was handed is not written again until the pass after next --
// 33 ms at the colorizer's 60 Hz. Buffers only ever grow, so a consumer still
// holding a pointer from an older and larger advertised size cannot read past
// the end of it; that is the hazard the previous FIXME described, where a
// resize could pull the buffer out from under a frame already handed out.
class PublishedFrame
{
public:
   // The slot to fill, sized for this frame. Only ever the one not being
   // handed out, so a consumer reading the published slot is untouched.
   uint8_t* Prepare(size_t size)
   {
      m_preparedSize = size;
      std::vector<uint8_t>& buffer = m_buffers[1 - m_slot.load(std::memory_order_relaxed)];
      if (buffer.size() < size)
         buffer.resize(size);
      return buffer.data();
   }

   // Makes the prepared slot the one consumers get. The frame id is stored
   // before the flip and read after it, so a consumer never pairs one frame's
   // id with another frame's pixels.
   void Commit(unsigned int frameId)
   {
      const unsigned int next = 1 - m_slot.load(std::memory_order_relaxed);
      m_frameIds[next] = frameId;
      m_sizes[next] = m_preparedSize;
      m_slot.store(next, std::memory_order_release);
   }

   // Commits only when the prepared frame differs from the one already on
   // offer, and reports whether it did.
   //
   // The colorize pass knows that *something* happened -- a frame identified, a
   // scene matched, a rotation step applied -- but not that the pixels differ,
   // and those are not the same question. Two distinct DMD frames can colorize
   // to the same output, and a rotation can come back reporting a rotation
   // whose visible result is identical. Handing the host a fresh frame id for
   // identical pixels makes it re-render and, on a host driving real hardware,
   // re-transmit them: ZeDMD gets the frame over a serial link whose bandwidth
   // is the thing that limits the panel.
   //
   // A frame-sized memcmp is far cheaper than either.
   bool CommitIfChanged(unsigned int frameId)
   {
      const unsigned int current = m_slot.load(std::memory_order_relaxed);
      if (m_sizes[current] == m_preparedSize && m_preparedSize != 0 && memcmp(m_buffers[current].data(), m_buffers[1 - current].data(), m_preparedSize) == 0)
         return false;
      Commit(frameId);
      return true;
   }

   bool Publish(const void* data, size_t size, unsigned int frameId)
   {
      memcpy(Prepare(size), data, size);
      return CommitIfChanged(frameId);
   }

   [[nodiscard]] DisplayFrame Get() const
   {
      const unsigned int slot = m_slot.load(std::memory_order_acquire);
      return { m_frameIds[slot], m_buffers[slot].data() };
   }

   void Reset()
   {
      m_buffers[0].clear();
      m_buffers[1].clear();
      m_frameIds = { 0, 0 };
      m_sizes = { 0, 0 };
      m_preparedSize = 0;
      m_slot.store(0, std::memory_order_release);
   }

private:
   std::array<std::vector<uint8_t>, 2> m_buffers;
   std::array<unsigned int, 2> m_frameIds { 0, 0 };
   // Frame sizes, which are not the buffer sizes: buffers only grow.
   std::array<size_t, 2> m_sizes { 0, 0 };
   size_t m_preparedSize = 0;
   std::atomic<unsigned int> m_slot { 0 };
};

class SerumColorizer
{
public:
   SerumColorizer(const std::filesystem::path& serumPath, const std::string_view& currentGameId, uint32_t controllerEndpointId)
      : m_pSerum(Serum_Load(PluginStrings::PathToNative(serumPath).c_str(), string(currentGameId).c_str(), SerumRequestFlags()))
      , m_controllerEndpointId(controllerEndpointId)
      , m_colorizedDmd(msgApi, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG)
      , m_colorizedframeId(std_rand())
      , m_dmdSource(
           msgApi, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG, [this](std::vector<DisplaySrcId>& items) { FilterDmdSource(items); },
           [this]() { StopColorizeThread(); }, [this]() { StartColorizeThread(); })
   {
      if (m_pSerum)
      {
         if (serumPupTriggersProp_Get())
            Serum_EnablePupTrigers();
         else
            Serum_DisablePupTriggers();
         Serum_SetIgnoreUnknownFramesTimeout(static_cast<uint16_t>(serumIgnoreUnknownFramesTimeoutProp_Get()));
         Serum_SetMaximumUnknownFramesToSkip(static_cast<uint8_t>(serumMaxUnknownFramesToSkipProp_Get()));
         PublishLightEffects(true);

         // Only when a size was actually disabled. The sizes finally published
         // are reported later, once a frame has been colorized and their widths
         // are known -- which is too late, and conditional on frames matching,
         // for someone checking that the setting they just changed took effect.
         if (!IsResolutionRequested(32) || !IsResolutionRequested(64))
            LOGI(std::format("Colorization limited to {}px height by the DisabledSize setting", IsResolutionRequested(32) ? 32 : 64));

         m_dmdSource.Subscribe();
      }
      else
      {
         LOGE("Failed to load colorization data");
      }
   }

   // Whether this colorization will report DMD triggers, which is what the
   // claim published on our behalf actually promises.
   //
   // Both conditions are load-bearing, and neither covers the other. ntriggers
   // already counts only the triggers that will be reported: libserum applies
   // PUP_TRIGGER_MAX_THRESHOLD (50000) both when it counts them and when it
   // reports one, so ids at or above that -- its internal ones, including the
   // scene ids arriving on TriggerScene:1 -- are excluded from the count and
   // never emitted. Zero therefore means a colorization that identifies nothing
   // for anybody.
   //
   // The setting is the other half, because libserum's own switch for it
   // (keepTriggersInternal) suppresses reporting without changing ntriggers. A
   // colorization with triggers and reporting turned off would otherwise keep
   // the claim while emitting nothing, and a consumer that stood down for it
   // would go silent for good.
   [[nodiscard]] bool ProvidesDmdTriggers() const { return m_pSerum != nullptr && m_pSerum->ntriggers > 0 && serumPupTriggersProp_Get(); }
   [[nodiscard]] uint32_t TriggerCount() const { return m_pSerum != nullptr ? m_pSerum->ntriggers : 0; }

   ~SerumColorizer()
   {
      StopColorizeThread();
      if (m_pSerum)
      {
         m_dmdSource.Unsubscribe();
         Serum_Dispose();
      }
   }

private:
   // Only ever on the thread running libserum: its pending effects are a global
   // it also writes while colorizing. A libserum without speaker lights has no
   // SERUM_LIGHT_CHANNELS, and there is nothing to publish.
   void PublishLightEffects(bool isDefault)
   {
#ifdef SERUM_LIGHT_CHANNELS
      static_assert(SERUM_LIGHT_CHANNELS == SERUMPI_LIGHT_CHANNELS);
      Serum_Light_Effect effects[SERUM_LIGHT_CHANNELS] = {};
      const uint32_t channels = isDefault ? Serum_GetDefaultLightEffects(effects) : Serum_GetLightEffects(effects);
      if (channels == 0 && !isDefault)
         return;
      auto* const msg = new SerumLightEffectsMsg {};
      msg->isDefault = isDefault ? 1 : 0;
      msg->channels = channels;
      for (int i = 0; i < SERUM_LIGHT_CHANNELS; i++)
      {
         const Serum_Light_Effect& effect = effects[i];
         msg->effects[i] = { effect.mode, effect.options, effect.speed, effect.durationMs, { effect.colors[0], effect.colors[1], effect.colors[2] }, effect.brightness };
      }
      msgApi->RunOnMainThread(endpointId, 0,
         [](void* userData)
         {
            const std::unique_ptr<SerumLightEffectsMsg> msg(static_cast<SerumLightEffectsMsg*>(userData));
            msgApi->BroadcastMsg(endpointId, onLightEffects, msg.get());
         },
         msg);
#else
      (void)isDefault;
#endif
   }

   void FilterDmdSource(std::vector<DisplaySrcId>& items)
   {
      // Only keep dmd corresponding to selected controller (or overriden from selected controller to support alphanumeric rendered DMD for example)
      const std::function<bool(const DisplaySrcId&, unsigned int)> isFromController = [&](const DisplaySrcId& src, unsigned int depth)
      {
         if (src.id.endpointId == m_controllerEndpointId)
            return true;
         if (src.overrideId.id != 0)
         {
            if (src.overrideId.endpointId == m_controllerEndpointId)
               return true;
            if (depth == 0)
               return false;
            for (const DisplaySrcId& item : items)
               if (item.id == src.overrideId)
                  return isFromController(item, depth - 1);
         }
         return false;
      };

      DisplaySrcId selected { };
      for (const DisplaySrcId& item : items)
         if (isFromController(item, 8)) // We have the colorization data for this DMD source
            if (item.GetIdentifyFrame != nullptr && item.width >= 128) // The DMD source is supported
               selected = item;

      items.clear();
      if (selected.id.id != 0)
         items.push_back(selected);
   }

public:
   // A scene to play, queued for the colorize thread. See OnTriggerScene for
   // where these come from and why they are Serum's own message rather than a
   // shared event letter.
   void QueueSceneTrigger(uint16_t event)
   {
      std::lock_guard scenesLock(m_scenesMutex);
      if (std::find(m_pendingScenes.begin(), m_pendingScenes.end(), event) == m_pendingScenes.end())
         m_pendingScenes.push_back(event);
   }

private:
   void StartColorizeThread()
   {
      m_dmdSource.With(
         [this](const std::vector<DisplaySrcId>& items)
         {
            if (items.empty())
            {
               LOGI("Serum DMD colorizer stopped");
            }
            else
            {
               const DisplaySrcId& dmdSrc = items.front();
               LOGI(std::format("Serum colorizer source selected [endpointId={}.{}, {}x{} fmt={}]", dmdSrc.id.endpointId, dmdSrc.id.resId, dmdSrc.width, dmdSrc.height, dmdSrc.frameFormat));
               m_isRunning = true;
               m_colorizeThread = std::thread(&SerumColorizer::ColorizeThread, this, dmdSrc);
            }
         });
   }

   void StopColorizeThread()
   {
      m_isRunning = false;
      if (m_colorizeThread.joinable())
         m_colorizeThread.join();
      m_colorizedDmd.ClearItems();
      m_advertisedWidth32 = 0;
      m_advertisedWidth64 = 0;
      m_advertisedV1Size = 0;
      m_publishedV1.Reset();
      m_published32.Reset();
      m_published64.Reset();
   }

   // Advertisement request, run on the main thread while the colorize thread blocks. It carries the source the thread was started for, as the source list may have been cleared meanwhile
   struct AdvertiseContext
   {
      SerumColorizer* colorizer;
      DisplaySrcId dmdId;
   };

   void ColorizeThread(DisplaySrcId dmdId)
   {
      SetThreadName("Serum.ColorizeThread"s);
      constexpr uint32_t SERUM_MAX_ROTATION_DELAY_MS = 2048;
      // How far behind its own schedule an animation may fall before it gives
      // up on catching up and resynchronises to the present.
      //
      // A pass that was late -- the thread descheduled, the host busy -- would
      // otherwise compute every step it missed in one go, which is a CPU burst
      // on exactly the hosts least able to absorb it. Nobody can see a colour
      // rotation that was due a tenth of a second ago, so those steps are not
      // worth the time they cost.
      //
      // The bound is a lag and not a step count on purpose. A colorization is
      // free to ask for steps every few milliseconds, and a pass legitimately
      // owes several of them; capping the count would run such an animation in
      // slow motion. Capping the lag only ever discards work that is already
      // too old to display.
      //
      // Nothing but appearance is at stake either way: libserum sets
      // mySerum.triggerID in Serum_Colorize's path and in Serum_Scene_Trigger
      // alone, never in Serum_ApplyRotationsv1/v2 or Serum_RenderScene. Steps
      // dropped here therefore cannot cost a trigger -- including the frames of
      // a rotation scene, which is what a transitional run gets replaced by.
      constexpr auto MAX_ROTATION_LAG = std::chrono::milliseconds(100);
      unsigned int lastFrameId = 0;
      bool hasAnimation = false;
      std::chrono::steady_clock::time_point animationTick;
      std::chrono::steady_clock::time_point animationNextTick;
      while (m_isRunning)
      {
         // Re-read every pass, so the interval can be tuned on a running host.
         // See serumIdentifyPollIntervalProp for what it trades. Floored at the
         // setting's own minimum: a host that registered the setting but left
         // the value at zero would otherwise turn this thread into a spin loop.
         std::this_thread::sleep_for(std::chrono::microseconds(std::max(250, serumIdentifyPollIntervalProp_Get())));

         // No lock is taken around the colorization below. libserum's state is
         // reachable from this thread alone, and what consumers read is a copy
         // published at the end of the pass -- so a pass of any length cannot
         // hold up a consumer.
         bool updated = false;

         // Process incoming frames from DMD source
         m_dmdSource.With(
            [&](const std::vector<DisplaySrcId>& items)
            {
               const DisplayFrame frame = dmdId.GetIdentifyFrame(dmdId.callContext);
               if (frame.frame == nullptr)
               {
                  m_isRunning = false;
                  return;
               }

               if (frame.frameId == lastFrameId)
                  return;
               lastFrameId = frame.frameId;

               const uint8_t* identifyFrame = static_cast<const uint8_t*>(frame.frame);
               // A Serum v2 project for a 16-row ROM is authored on 32-row frames: the 16 rows are stored centered
               // in a 128x32 frame (8 blank rows top and bottom) and every stored hash is computed over that padded
               // frame. libserum hashes fwidth*fheight of whatever it is given, so it has to be handed the padded
               // frame the colorization was authored on. A v1 project is stored at the ROM's native size.
               if (m_pSerum->SerumVersion == SERUM_V2 && dmdId.width == 128 && dmdId.height == 16)
               {
                  memset(m_identifyFrame128x32, 0, sizeof(m_identifyFrame128x32));
                  memcpy(m_identifyFrame128x32 + 128 * 8, frame.frame, 128 * 16);
                  identifyFrame = m_identifyFrame128x32;
               }

               const uint32_t firstrot = Serum_Colorize(const_cast<uint8_t*>(identifyFrame));
               if (firstrot == IDENTIFY_NO_FRAME || firstrot == IDENTIFY_SAME_FRAME)
                  return;

               const uint32_t firstDelayMs = firstrot & 0x0000ffff;
               hasAnimation = (firstDelayMs != 0) && (firstDelayMs < SERUM_MAX_ROTATION_DELAY_MS);
               if (hasAnimation)
               {
                  animationTick = std::chrono::steady_clock::now();
                  animationNextTick = animationTick + std::chrono::milliseconds(firstDelayMs);
               }

               // Deliberately redundant. Disabling the setting sets
               // keepTriggersInternal, which makes libserum write 0xffffffff
               // into triggerID at every site that would otherwise report one,
               // and that alone is enough: with this check removed, a
               // colorization whose attract mode fires triggers emitted none.
               // It stays because relying on it means trusting a global in
               // another library to keep zeroing a sentinel, and because the
               // setting says "do not put these on the bus" -- which is worth
               // saying where the bus message is sent.
               if (serumPupTriggersProp_Get() && m_pSerum->triggerID != 0xffffffff)
                  // The id is passed by value, as the colorizer may be gone (or triggerID overwritten) when this runs
                  msgApi->RunOnMainThread(endpointId, 0,
                     [](void* userData)
                     {
                        uint32_t triggerID = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(userData));
                        msgApi->BroadcastMsg(endpointId, onDmdTrigger, &triggerID);
                     },
                     reinterpret_cast<void*>(static_cast<uintptr_t>(m_pSerum->triggerID)));

               updated = true;
            });

         // Apply any scene triggers before the animation catch-up below, so a
         // scene that starts a rotation gets its timer set in this same pass.
         std::vector<uint16_t> scenes;
         {
            std::lock_guard scenesLock(m_scenesMutex);
            scenes.swap(m_pendingScenes);
         }
         if (!scenes.empty())
         {
            for (const uint16_t scene : scenes)
            {
               const uint32_t result = Serum_Scene_Trigger(scene);
               // Worth a line each: scene triggers are sparse, and a pack author
               // wiring one up needs to tell "the trigger never arrived" apart
               // from "it arrived and this colorization has no scene for it".
               if (result == IDENTIFY_NO_FRAME || result == IDENTIFY_SAME_FRAME)
               {
                  LOGI(std::format("Scene trigger {} matched no scene", scene));
                  continue;
               }
               LOGI(std::format("Scene trigger {} started", scene));
               updated = true;
               const uint32_t delayMs = result & 0x0000ffff;
               hasAnimation = (delayMs != 0) && (delayMs < SERUM_MAX_ROTATION_DELAY_MS);
               if (hasAnimation)
               {
                  animationTick = std::chrono::steady_clock::now();
                  animationNextTick = animationTick + std::chrono::milliseconds(delayMs);
               }
            }
         }

         // Perform current animation (catching up to the current time point)
         if (hasAnimation)
         {
            const auto now = std::chrono::steady_clock::now();
            if (animationNextTick + MAX_ROTATION_LAG < now)
            {
               animationTick = now;
               animationNextTick = now;
            }
            while (animationNextTick < now)
            {
               const uint32_t nextrot = Serum_Rotate();
               updated |= (nextrot & (FLAG_RETURNED_V1_ROTATED | FLAG_RETURNED_V2_ROTATED32 | FLAG_RETURNED_V2_ROTATED64 | FLAG_RETURNED_V2_SCENE)) != 0;
               const uint32_t delayMs = nextrot & 0x0000ffff;
               if (delayMs == 0 || delayMs >= SERUM_MAX_ROTATION_DELAY_MS)
               {
                  hasAnimation = false;
                  break;
               }
               animationTick = animationNextTick;
               animationNextTick = animationNextTick + std::chrono::milliseconds(delayMs);
            }
         }

         // Whichever step above it was, a frame or a scene step can start effects.
         PublishLightEffects(false);

         if (!updated)
            continue;

         const unsigned int frameId = ++m_colorizedframeId;
         if (m_pSerum->SerumVersion == SERUM_V1)
         {
            const unsigned int size = dmdId.width * dmdId.height;
            uint8_t* const out = m_publishedV1.Prepare(static_cast<size_t>(size) * 3);
            for (unsigned int i = 0; i < size; i++)
               memcpy(&out[i * 3], &m_pSerum->palette[m_pSerum->frame[i] * 3], 3);
            m_publishedV1.CommitIfChanged(frameId);
            // Advertised only once a frame has been published, so a consumer
            // asking the moment the source appears is never handed an empty
            // buffer. The buffers themselves belong to this thread now, which
            // is what removes the invalid access the old FIXME described: the
            // main thread no longer resizes memory a frame was handed out of.
            if (m_advertisedV1Size != size)
            {
               AdvertiseContext context { this, dmdId };
               msgApi->RunOnMainThread(
                  endpointId, -1,
                  [](void* userData)
                  {
                     SerumColorizer* colorizer = static_cast<AdvertiseContext*>(userData)->colorizer;
                     const DisplaySrcId& dmdId = static_cast<AdvertiseContext*>(userData)->dmdId;
                     colorizer->m_advertisedV1Size = dmdId.width * dmdId.height;
                     colorizer->m_colorizedDmd.ClearItems();
                     colorizer->m_colorizedDmd.AddItem({
                        .id = { { endpointId, 0 } }, //
                        .overrideId = dmdId.id, //
                        .width = dmdId.width, //
                        .height = dmdId.height, //
                        .hardware = CTLPI_DISPLAY_HARDWARE_RGB_LED, //
                        .callContext = colorizer, //
                        .frameFormat = CTLPI_DISPLAY_FORMAT_SRGB888, //
                        .GetRenderFrame = &Trampoline<&SerumColorizer::GetRenderFrameSerumV1>::Call //
                     });
                  },
                  &context);
            }
         }
         else
         {
            if (m_pSerum->width32 != 0 && m_pSerum->frame32 != nullptr)
               m_published32.Publish(m_pSerum->frame32, static_cast<size_t>(m_pSerum->width32) * 32 * sizeof(uint16_t), frameId);
            if (m_pSerum->width64 != 0 && m_pSerum->frame64 != nullptr)
               m_published64.Publish(m_pSerum->frame64, static_cast<size_t>(m_pSerum->width64) * 64 * sizeof(uint16_t), frameId);
            // Widths are per frame (0 when a size is missing), so advertise each size once and keep it
            if ((m_pSerum->width32 != 0 && m_advertisedWidth32 != m_pSerum->width32) || (m_pSerum->width64 != 0 && m_advertisedWidth64 != m_pSerum->width64))
            {
               AdvertiseContext context { this, dmdId };
               msgApi->RunOnMainThread(
                  endpointId, -1,
                  [](void* userData)
                  {
                     SerumColorizer* colorizer = static_cast<AdvertiseContext*>(userData)->colorizer;
                     const DisplaySrcId& dmdId = static_cast<AdvertiseContext*>(userData)->dmdId;
                     colorizer->m_colorizedDmd.ClearItems();
                     if (colorizer->m_pSerum->width32 != 0)
                        colorizer->m_advertisedWidth32 = colorizer->m_pSerum->width32;
                     if (colorizer->m_pSerum->width64 != 0)
                        colorizer->m_advertisedWidth64 = colorizer->m_pSerum->width64;
                     LOGI(std::format("Publishing colorized output: {}{}",
                        (colorizer->m_advertisedWidth32 > 0 && IsResolutionRequested(32)) ? std::format("{}x32 ", colorizer->m_advertisedWidth32) : ""s,
                        (colorizer->m_advertisedWidth64 > 0 && IsResolutionRequested(64)) ? std::format("{}x64", colorizer->m_advertisedWidth64) : ""s));
                     if (colorizer->m_advertisedWidth32 > 0 && IsResolutionRequested(32))
                     {
                        colorizer->m_colorizedDmd.AddItem({
                           .id = { { endpointId, 1 } }, //
                           .overrideId = dmdId.id, //
                           .width = colorizer->m_advertisedWidth32, //
                           .height = 32, //
                           .hardware = CTLPI_DISPLAY_HARDWARE_RGB_LED, //
                           .callContext = colorizer, //
                           .frameFormat = CTLPI_DISPLAY_FORMAT_SRGB565, //
                           .GetRenderFrame = &Trampoline<&SerumColorizer::GetRenderFrameSerumV2_32>::Call //
                        });
                     }
                     if (colorizer->m_advertisedWidth64 > 0 && IsResolutionRequested(64))
                     {
                        colorizer->m_colorizedDmd.AddItem({
                           .id = { { endpointId, 2 } }, //
                           .overrideId = dmdId.id, //
                           .width = colorizer->m_advertisedWidth64, //
                           .height = 64, //
                           .hardware = CTLPI_DISPLAY_HARDWARE_RGB_LED, //
                           .callContext = colorizer, //
                           .frameFormat = CTLPI_DISPLAY_FORMAT_SRGB565, //
                           .GetRenderFrame = &Trampoline<&SerumColorizer::GetRenderFrameSerumV2_64>::Call //
                        });
                     }
                  },
                  &context);
            }
         }
      }
      m_isRunning = false;
   }

   // These are the copies the colorize thread published, not libserum's own
   // buffers, so they are neither mutated while a consumer reads them nor
   // guarded by a lock the colorize thread holds across its work.
   DisplayFrame GetRenderFrameSerumV1() { return m_publishedV1.Get(); }
   DisplayFrame GetRenderFrameSerumV2_32() { return m_published32.Get(); }
   DisplayFrame GetRenderFrameSerumV2_64() { return m_published64.Get(); }

   Serum_Frame_Struc* const m_pSerum;
   const uint32_t m_controllerEndpointId;

   CtrlItemProvider<DisplaySrcId> m_colorizedDmd;

   // Written by the colorize thread when its source disappears, and by
   // whichever thread stops it; read by the colorize thread every pass.
   std::atomic<bool> m_isRunning { false };
   std::thread m_colorizeThread;

   // Scene triggers waiting to be applied. The only state this plugin shares
   // between threads, and the lock is held just long enough to add one or to
   // take the list away: Serum_Scene_Trigger itself mutates libserum's
   // animation state, so it still has to run where Serum_Colorize and
   // Serum_Rotate run -- on the colorize thread -- rather than on whichever
   // thread delivered the event.
   std::mutex m_scenesMutex;
   std::vector<uint16_t> m_pendingScenes;

   // Written by the colorize thread, read by consumers on any thread.
   PublishedFrame m_publishedV1;
   PublishedFrame m_published32;
   PublishedFrame m_published64;

   // Scratch for the centered 128x32 frame a Serum v2 project for a 128x16 ROM
   // is identified against. Written and read on the colorize thread only.
   uint8_t m_identifyFrame128x32[128 * 32] = {};

   unsigned int m_advertisedV1Size = 0;
   unsigned int m_advertisedWidth32 = 0;
   unsigned int m_advertisedWidth64 = 0;

   unsigned int m_colorizedframeId = 0;

   CtrlItemConsumer<DisplaySrcId> m_dmdSource;
};

// Locate a colorization for a controller game id (format: ns::rom). Each base
// folder is searched under an optional intermediate namespace folder first --
// base/ns/rom/rom.cromc -- then directly -- base/rom/rom.cromc -- so legacy
// layouts keep working. pinmame/altcolor is a legacy base only defined for
// pinmame controllers, so it is searched for them alone, directly (the
// pinmame folder already carries the namespace). Returns the rom directory
// with its casing as found on disk.
static std::filesystem::path GetColorization(const std::string_view& gameNs, const std::string_view& gameId)
{
   const std::filesystem::path cromc = PluginStrings::PathFromUTF8(std::format("{}{}", gameId, ".cROMc"));
   const std::filesystem::path gameNsPath = PluginStrings::PathFromUTF8(gameNs);
   const std::filesystem::path gameIdPath = PluginStrings::PathFromUTF8(gameId);

   VPXPluginAPI* vpxApi = nullptr;
   unsigned int getVpxApiId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
   msgApi->BroadcastMsg(endpointId, getVpxApiId, &vpxApi);
   msgApi->ReleaseMsgID(getVpxApiId);
   // Priorities 1 and 2 are relative to the table, so they only apply in a
   // host that has tables. Other hosts -- PPUC drives real pinball hardware,
   // and there are headless colorization tools -- have no VPX API at all and
   // must still reach the global setting below.
   VPXTableInfo tableInfo {};
   if (vpxApi != nullptr)
      vpxApi->GetTableInfo(&tableInfo);
   if (const std::filesystem::path tablePath = PluginStrings::PathFromNative(tableInfo.path); !tablePath.empty())
   {
      const std::filesystem::path serumBase = tablePath.parent_path() / "serum"sv;

      std::vector<std::filesystem::path> bases = { serumBase / gameNsPath, serumBase };
      if (gameNs == "pinmame"sv)
         bases.push_back(tablePath.parent_path() / "pinmame"sv / "altcolor"sv);
      for (const std::filesystem::path& base : bases)
      {
         if (auto path = find_case_insensitive_file_path(base / gameIdPath / cromc); !path.empty())
            return path.parent_path();
      }
   }

   // Priority 3: global setting path
   if (std::filesystem::path serumPath = PluginStrings::PathFromUTF8OrNative(serumPathProp_Get()); !serumPath.empty())
      for (const std::filesystem::path& base : { serumPath / gameNsPath, serumPath })
      {
         if (auto path = find_case_insensitive_file_path(base / gameIdPath / cromc); !path.empty())
            return path.parent_path();
      }

   return std::filesystem::path();
}

// Select the first controller exposing a game for which we have the
// corresponding assets, a pinmame:: one winning over other namespaces when
// several match the same game key (selection order is otherwise undefined).
static void SelectController(std::vector<ControllerDef>& items)
{
   const ControllerDef* selected = nullptr;
   for (const ControllerDef& controller : items)
   {
      const std::string_view gameId = PinballPlugin::Controller::CtrlGetGameKey(controller.gameId);
      if (gameId.empty() || GetColorization(PinballPlugin::Controller::CtrlGetGameNamespace(controller.gameId), gameId).empty())
         continue;
      if (PinballPlugin::Controller::CtrlGetGameNamespace(controller.gameId) == "pinmame"sv)
      {
         selected = &controller;
         break;
      }
      if (selected == nullptr)
         selected = &controller;
   }
   items.clear();
   if (selected != nullptr)
      items.push_back(*selected);
}

static void OnControllerChanged()
{
   controllers->With(
      [](const std::vector<ControllerDef>& items)
      {
         if (items.empty())
         {
            LOGI("Serum colorizer stopped");
            return;
         }
         const ControllerDef& selectedController = items.front();
         const std::string_view currentGameId = PinballPlugin::Controller::CtrlGetGameKey(selectedController.gameId);
         const std::filesystem::path romPath = GetColorization(PinballPlugin::Controller::CtrlGetGameNamespace(selectedController.gameId), currentGameId);
         LOGI(std::format("Loading from '{}' for '{}'", PluginStrings::PathToUTF8(romPath), selectedController.gameId));

         // Claim the game before loading it, not after.
         //
         // The claim tells a consumer that can identify DMD frames itself -- PUP
         // is the one that matters -- to stand down and take ours instead of
         // matching every frame a second time. Publishing it after the load
         // would mean claiming an unbounded amount of time later: a large
         // colorization is hundreds of megabytes once read. The consumer cannot wait for a
         // signal that may never come, so it would conclude nobody is
         // identifying frames and say so, and every wait long enough to be safe
         // would be too long to be useful.
         //
         // Claiming first inverts that: the claim lands in the same dispatch
         // that starts the consumer, before any file is touched, and the
         // question is settled before the first frame. What it costs is a claim
         // that may turn out to be wrong, which is why it is withdrawn below if
         // the load produced nothing to report. For that window the consumer
         // stands down for a colorization that never arrives, at the start of a
         // game, before anything could have needed a trigger.
         //
         // SelectController reduces the controller list to one entry, so the
         // change this broadcasts does not survive our own filter and cannot
         // recurse back into here.
         dmdEventSrcGameId = selectedController.gameId;
         dmdEventSrc->SetItem({ .covered = { selectedController.endpointId, dmdEventSrcGameId.c_str() }, .triggerEventName = "OnDmdTrigger:1" });

         colorizer = std::make_unique<SerumColorizer>(romPath.parent_path(), PluginStrings::PathToUTF8(romPath.filename()), selectedController.endpointId);

         if (colorizer->ProvidesDmdTriggers())
            LOGI(std::format("Providing {} DMD trigger(s) for '{}'", colorizer->TriggerCount(), dmdEventSrcGameId));
         else
            dmdEventSrc->ClearItems();
      });
}

// A scene to play, from whoever knows the game should play one.
//
// This mirrors the outbound "Serum"/"OnDmdTrigger:1" and carries the same
// payload, a pointer to the scene id. An earlier version of this listened for
// 'D' events on "B2S"/"OnStateChange:1" on the grounds that the type is
// documented as a DMD trigger for PUP and Serum both. That was wrong: nothing
// in vpinball ever broadcasts a 'D' event there -- B2SServer emits only 'B',
// 'C' and 'E' -- and the 'D' events PUP acts on are synthesised inside
// B2SPluginEventStream and delivered by a function call, never reaching the
// bus. The subscription fired only in a host that published the event itself.
//
// Ids outside this window are not scenes. Serum's own frame-identification
// triggers travel the other way and share the numbering space with PUP's, so
// the window is what separates "play scene N" from "frame N was recognised".
// It matches the range libdmdutil has always applied.
static constexpr unsigned int sceneTriggerMinEvent = 50000;
static constexpr unsigned int sceneTriggerMaxEvent = 62000;

static void MSGPIAPI OnTriggerScene(const unsigned int, void*, void* eventData)
{
   const unsigned int* scene = static_cast<const unsigned int*>(eventData);
   if (scene == nullptr || !colorizer)
      return;
   if (*scene < sceneTriggerMinEvent || *scene > sceneTriggerMaxEvent)
      return;
   colorizer->QueueSceneTrigger(static_cast<uint16_t>(*scene));
}

}

using namespace Serum;

MSGPI_EXPORT void MSGPIAPI SerumPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api)
{
   msgApi = api;
   endpointId = sessionId;
   LPISetup(endpointId, msgApi);
   msgApi->RegisterSetting(endpointId, &serumPathProp);
   msgApi->RegisterSetting(endpointId, &serumIgnoreUnknownFramesTimeoutProp);
   msgApi->RegisterSetting(endpointId, &serumMaxUnknownFramesToSkipProp);
   msgApi->RegisterSetting(endpointId, &serumIdentifyPollIntervalProp);
   msgApi->RegisterSetting(endpointId, &serumDisabledSizeProp);
   msgApi->RegisterSetting(endpointId, &serumPupTriggersProp);
   onDmdTrigger = msgApi->GetMsgID("Serum", "OnDmdTrigger:1");
   // Installed before anything can load, so a load failure explains itself.
   Serum_SetLogCallback(OnSerumLog, nullptr);
   onTriggerScene = msgApi->GetMsgID("Serum", "TriggerScene:1");
   onLightEffects = msgApi->GetMsgID(SERUMPI_NAMESPACE, SERUMPI_EVT_ON_LIGHT_EFFECTS);
   msgApi->SubscribeMsg(endpointId, onTriggerScene, OnTriggerScene, nullptr);
   dmdEventSrc = std::make_unique<CtrlItemProvider<DMDEventSrcId>>(msgApi, endpointId, dmdEventSrcGetMsgName, dmdEventSrcOnChangeMsgName);
   controllers = std::make_unique<CtrlItemConsumer<ControllerDef>>(
      msgApi, endpointId, CTLPI_CONTROLLERS_GET_MSG, CTLPI_CONTROLLERS_ON_CHG_MSG, [](std::vector<ControllerDef>& items) { SelectController(items); },
      []()
      {
         colorizer = nullptr;
         dmdEventSrc->ClearItems();
      },
      []() { OnControllerChanged(); });
   controllers->Subscribe();
}

MSGPI_EXPORT void MSGPIAPI SerumPluginUnload()
{
   controllers->Unsubscribe();
   controllers = nullptr;
   dmdEventSrc = nullptr;
   msgApi->UnsubscribeMsg(onTriggerScene, OnTriggerScene, nullptr);
   msgApi->ReleaseMsgID(onTriggerScene);
   msgApi->FlushPendingCallbacks(endpointId); // Deliver queued triggers while onDmdTrigger is still valid
   msgApi->ReleaseMsgID(onLightEffects);
   msgApi->ReleaseMsgID(onDmdTrigger);
   msgApi = nullptr;
}
