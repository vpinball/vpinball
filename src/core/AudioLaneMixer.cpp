// license:GPLv3+

#include "core/stdafx.h"

#include "core/AudioLaneMixer.h"

#include "audio/AudioPlayer.h"
#include "audio/AudioStreamPlayer.h"
#include "core/VPXPluginAPIImpl.h"
#include "plugins/MsgPluginManager.h"


AudioLaneMixer::AudioLaneMixer(MsgPI::MsgPluginManager& pluginManager, VPXPluginAPIImpl& pluginAPI, VPX::AudioPlayer& audioPlayer)
   : m_pluginManager(pluginManager)
   , m_pluginAPI(pluginAPI)
   , m_audioPlayer(audioPlayer)
{
   const MsgPluginAPI* msgApi = &m_pluginManager.GetMsgAPI();
   const uint32_t endpointId = m_pluginAPI.GetVPXEndPointId();
   m_onAudioUpdatedMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG);
   m_onAudioSrcChangedMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_SRC_CHG_MSG);
   m_getAudioSrcMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_GET_SRC_MSG);
   msgApi->SubscribeMsg(endpointId, m_onAudioUpdatedMsgId, OnAudioUpdated, this);
   msgApi->SubscribeMsg(endpointId, m_onAudioSrcChangedMsgId, OnAudioSrcChanged, this);
   OnAudioSrcChanged(m_onAudioSrcChangedMsgId, this, nullptr);
   m_getAudioOutputMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_GET_OUTPUT_MSG);
   msgApi->SubscribeMsg(endpointId, m_getAudioOutputMsgId, OnGetAudioOutput, this);
   m_getAudioStreamMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_GET_STREAM_MSG);
   msgApi->SubscribeMsg(endpointId, m_getAudioStreamMsgId, OnGetAudioStream, this);
}

AudioLaneMixer::~AudioLaneMixer()
{
   const MsgPluginAPI* msgApi = &m_pluginManager.GetMsgAPI();
   msgApi->UnsubscribeMsg(m_onAudioUpdatedMsgId, OnAudioUpdated, this);
   msgApi->ReleaseMsgID(m_onAudioUpdatedMsgId);
   msgApi->UnsubscribeMsg(m_onAudioSrcChangedMsgId, OnAudioSrcChanged, this);
   msgApi->ReleaseMsgID(m_onAudioSrcChangedMsgId);
   msgApi->ReleaseMsgID(m_getAudioSrcMsgId);
   msgApi->UnsubscribeMsg(m_getAudioOutputMsgId, OnGetAudioOutput, this);
   msgApi->ReleaseMsgID(m_getAudioOutputMsgId);
   msgApi->UnsubscribeMsg(m_getAudioStreamMsgId, OnGetAudioStream, this);
   msgApi->ReleaseMsgID(m_getAudioStreamMsgId);
}

void AudioLaneMixer::ClearLanes()
{
   std::lock_guard lock(m_audioSourceMutex);
   m_audioLanes.clear();
}

void AudioLaneMixer::OnAudioSrcChanged(const unsigned int msgId, void* userData, void* msgData)
{
   AudioLaneMixer* me = static_cast<AudioLaneMixer*>(userData);
   me->m_pluginManager.AssertAPIThread();
   std::lock_guard lock(me->m_audioSourceMutex);

   ankerl::unordered_dense::set<uint64_t> seenIds;
   for (const auto& audioSrc : PinballPlugin::Controller::GetCtrlItems<AudioSrcId>(&me->m_pluginManager.GetMsgAPI(), me->m_pluginAPI.GetVPXEndPointId(), me->m_getAudioSrcMsgId))
   {
      if (audioSrc.target != CTLPI_AUDIO_TARGET_BACKGLASS)
         continue;
      seenIds.insert(audioSrc.id.id);
      if (!me->m_audioLanes.contains(audioSrc.id.id))
      {
         MsgEndpointInfo info {};
         me->m_pluginManager.GetMsgAPI().GetEndpointInfo(audioSrc.id.endpointId, &info);
         const string endpointId = info.id ? info.id : std::to_string(audioSrc.id.endpointId);
         const string endpointName = audioSrc.name ? audioSrc.name : info.name ? info.name : endpointId;
         const string propId = std::format("AudioSource.{}.Gain", endpointId);
         const auto propPropId = Settings::GetRegistry().Register(std::make_unique<VPX::Properties::FloatPropertyDef>(
            "Player"s, propId, std::format("{} Gain", endpointName), std::format("Volume gain applied to audio from '{}'.", endpointName), true, 0.f, 2.f, 0.f, 1.f));
         const float persistedVolume = g_settingsService.GetActiveSettings().GetFloat(propPropId);
         me->m_audioLanes[audioSrc.id.id] = { audioSrc, false, persistedVolume };
      }
   }
   for (auto it = me->m_audioLanes.begin(); it != me->m_audioLanes.end();)
   {
      if (!seenIds.contains(it->first))
      {
         for (const auto& [streamId, stream] : it->second.streams)
            me->m_audioPlayer.CloseAudioStream(stream, false);
         it->second.streams.clear();
         it = me->m_audioLanes.erase(it);
      }
      else
      {
         ++it;
      }
   }

   // Note that we do not handle the seldom situations where a source would be overriden twice (needs user interaction)
   for (auto& [_, source] : me->m_audioLanes)
      source.overriden = false;
   for (const auto& [_, source] : me->m_audioLanes)
      if (source.source.overrideId.id != 0)
         if (auto laneIt = me->m_audioLanes.find(source.source.overrideId.id); laneIt != me->m_audioLanes.end())
            laneIt->second.overriden = true;
}

void AudioLaneMixer::OnGetAudioOutput(const unsigned int msgId, void* userData, void* msgData)
{
   // May be called from any thread (e.g. a controller starting its audio)
   const AudioLaneMixer* const me = static_cast<AudioLaneMixer*>(userData);
   GetAudioOutputMsg& msg = *static_cast<GetAudioOutputMsg*>(msgData);
   if (msg.target == CTLPI_AUDIO_TARGET_BACKGLASS) // All plugin audio streams are played on the backglass output (see OnAudioUpdated)
      msg.sampleRate = me->m_audioPlayer.GetStreamOutputSampleRate();
}

void AudioLaneMixer::OnGetAudioStream(const unsigned int msgId, void* userData, void* msgData)
{
   AudioLaneMixer* const me = static_cast<AudioLaneMixer*>(userData);
   GetAudioStreamMsg& msg = *static_cast<GetAudioStreamMsg*>(msgData);
   std::lock_guard lock(me->m_audioSourceMutex);
   const auto laneIt = me->m_audioLanes.find(msg.sourceId.id);
   if (laneIt == me->m_audioLanes.end() || laneIt->second.overriden)
      return; // No such stream: a muted lane (overridden by another source) has none
   const auto entry = laneIt->second.streams.find(msg.streamId.id);
   if (entry == laneIt->second.streams.end() || !me->m_audioPlayer.IsOpened(entry->second))
      return;
   const VPX::AudioPlayer::AudioStreamID& stream = entry->second;
   msg.sampleRate = stream->GetFrequency();
   msg.queuedFrames = static_cast<unsigned int>(stream->GetQueuedSize() / (stream->GetChannels() * sizeof(float)));
}

void AudioLaneMixer::OnAudioUpdated(const unsigned int msgId, void* userData, void* msgData)
{
   AudioLaneMixer* me = static_cast<AudioLaneMixer*>(userData);
   AudioUpdateMsg& msg = *static_cast<AudioUpdateMsg*>(msgData);
   std::lock_guard lock(me->m_audioSourceMutex);

   auto laneIt = me->m_audioLanes.find(msg.sourceId.id);
   if (laneIt == me->m_audioLanes.end() || laneIt->second.overriden)
      return;
   AudioLane& lane = laneIt->second;

   auto entry = lane.streams.find(msg.streamId.id);
   if (entry != lane.streams.end() && me->m_audioPlayer.IsOpened(entry->second))
   {
      VPX::AudioPlayer::AudioStreamID const stream = entry->second;
      if (msg.buffer != nullptr && msg.bufferSize != 0)
      {
         me->m_audioPlayer.SetStreamVolume(stream, msg.volume * laneIt->second.mixerVolume);
         me->m_audioPlayer.EnqueueStream(stream, msg.buffer, msg.bufferSize);
      }
      else
      {
         me->m_audioPlayer.CloseAudioStream(stream, false);
         lane.streams.erase(entry);
      }
   }
   else if (msg.buffer != nullptr)
   {
      int nChannels;
      switch (msg.channelFormat)
      {
      case CTLPI_AUDIO_FORMAT_CHANNEL_MONO: nChannels = 1; break;
      case CTLPI_AUDIO_FORMAT_CHANNEL_STEREO: nChannels = 2; break;
      default: return;
      }
      bool isFloat;
      switch (msg.sampleFormat)
      {
      case CTLPI_AUDIO_FORMAT_SAMPLE_INT16: isFloat = false; break;
      case CTLPI_AUDIO_FORMAT_SAMPLE_FLOAT: isFloat = true; break;
      default: return;
      }
      const char* const srcName = laneIt->second.source.name ? laneIt->second.source.name : "Audio"; // The name is optional
      const auto stream = me->m_audioPlayer.OpenAudioStream(std::format("{}.{:04X}", srcName, msg.streamId.resId), static_cast<int>(msg.sampleRate), nChannels, isFloat);
      if (stream)
      {
         lane.streams[msg.streamId.id] = stream;
         me->m_audioPlayer.SetStreamVolume(stream, msg.volume * laneIt->second.mixerVolume);
         me->m_audioPlayer.EnqueueStream(stream, msg.buffer, msg.bufferSize);
      }
   }
}

vector<AudioLaneMixer::AudioLaneInfo> AudioLaneMixer::GetAudioLaneInfos() const
{
   std::lock_guard lock(m_audioSourceMutex);
   vector<AudioLaneInfo> lanes;
   lanes.reserve(m_audioLanes.size());
   for (const auto& [_, lane] : m_audioLanes)
   {
      AudioLaneInfo& info = lanes.emplace_back();
      info.name = lane.source.name ? lane.source.name : "Audio"; // The name is optional (see OnAudioUpdated)
      info.mixerVolume = lane.mixerVolume;
      info.overridden = lane.overriden;
      for (const auto& [streamId, stream] : lane.streams)
         info.streams.push_back({ stream->GetFrequency(), stream->GetChannels(), stream->IsFloat() });
   }
   std::ranges::sort(lanes, {}, &AudioLaneInfo::name);
   return lanes;
}

float AudioLaneMixer::GetAudioLaneMixerVolume(uint64_t laneId) const
{
   std::lock_guard lock(m_audioSourceMutex);
   const auto it = m_audioLanes.find(laneId);
   return it != m_audioLanes.end() ? it->second.mixerVolume : 1.f;
}

void AudioLaneMixer::SetAudioLaneMixerVolume(uint64_t laneId, float volume)
{
   std::lock_guard lock(m_audioSourceMutex);
   const auto it = m_audioLanes.find(laneId);
   if (it != m_audioLanes.end())
      it->second.mixerVolume = volume;
}
