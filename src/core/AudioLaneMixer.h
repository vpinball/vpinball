// license:GPLv3+

#pragma once

#include <memory>
#include <mutex>
#include <vector>

#include "unordered_dense.h"
#include "plugins/ControllerPlugin.h"

namespace MsgPI
{
class MsgPluginManager;
}
namespace VPX
{
class AudioPlayer;
class AudioStreamPlayer;
}
class VPXPluginAPIImpl;

// Routes the audio sources published by controller plugins (PinMAME, ...) to the audio player:
// one lane per source, applying a per-lane mixer volume persisted in the settings. Lane sources
// overriding another one (e.g. AltSound replacing PinMAME's sound) mute the overridden lane.
// The mixer subscribes to the plugin messages at construction and unsubscribes at destruction.
class AudioLaneMixer final
{
public:
   AudioLaneMixer(MsgPI::MsgPluginManager& pluginManager, VPXPluginAPIImpl& pluginAPI, VPX::AudioPlayer& audioPlayer);
   ~AudioLaneMixer();

   AudioLaneMixer(const AudioLaneMixer&) = delete;
   AudioLaneMixer& operator=(const AudioLaneMixer&) = delete;

   // Snapshot of the plugin audio sources and their open streams, for diagnostics
   struct AudioLaneInfo
   {
      struct Stream
      {
         unsigned int sampleRate;
         unsigned int channels;
         bool isFloat;
      };
      string name;
      float mixerVolume;
      bool overridden; // Muted, replaced by another source (e.g. AltSound replacing PinMAME's sound)
      vector<Stream> streams;
   };
   std::vector<AudioLaneInfo> GetAudioLaneInfos() const;

   float GetAudioLaneMixerVolume(uint64_t laneId) const;
   void SetAudioLaneMixerVolume(uint64_t laneId, float volume);

   // Drops all lanes, closing their streams (table session end)
   void ClearLanes();

private:
   static void OnAudioUpdated(const unsigned int msgId, void* userData, void* msgData);
   static void OnAudioSrcChanged(const unsigned int msgId, void* userData, void* msgData);
   static void OnGetAudioOutput(const unsigned int msgId, void* userData, void* msgData);
   static void OnGetAudioStream(const unsigned int msgId, void* userData, void* msgData);

   MsgPI::MsgPluginManager& m_pluginManager;
   VPXPluginAPIImpl& m_pluginAPI;
   VPX::AudioPlayer& m_audioPlayer;

   unsigned int m_onAudioUpdatedMsgId;
   unsigned int m_onAudioSrcChangedMsgId;
   unsigned int m_getAudioSrcMsgId;
   unsigned int m_getAudioOutputMsgId;
   unsigned int m_getAudioStreamMsgId;

   mutable std::mutex m_audioSourceMutex;
   struct AudioLane
   {
      AudioSrcId source = {};
      bool overriden = false;
      float mixerVolume = 1.f;
      ankerl::unordered_dense::map<uint64_t, std::shared_ptr<VPX::AudioStreamPlayer>> streams;
   };
   ankerl::unordered_dense::map<uint64_t, AudioLane> m_audioLanes;
};
