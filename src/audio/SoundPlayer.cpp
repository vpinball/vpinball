// license:GPLv3+

#include "core/stdafx.h"
#include "SoundPlayer.h"

#include "MixNode.h"
#include "SpatialAudio.h"

#include "plugins/MsgPluginManager.h"
#include "core/VPXPluginAPIImpl.h"
#include "parts/pintable.h"
#include "utils/denormals.h"

#include "OpusDecoder.h"

// VPU (table unit) to meters, matching the scale used by the VR renderer
static constexpr float kVPUToMeters = static_cast<float>(0.0254 * 1.0625 / 50.);

// Doppler on spatial playfield sources is disabled: estimating radial velocity
// from script-driven position updates is too noisy to sound right (the code is
// kept for future re-evaluation)
static constexpr bool kDopplerEnabled = false;

// Gain applied to spatial playfield sources. On desktop, a playfield sound is
// capped at 0.5 amplitude per output channel, while in VR it would reach each
// ear at full gain: this factor keeps playfield sources at-or-below the levels
// tables were authored for (avoiding saturation) and preserves the balance
// between backglass and near playfield sounds
static constexpr float kSpatialPlayfieldGain = 0.5f;

namespace VPX
{

namespace
{
   struct InitializationDoneGuard
   {
      explicit InitializationDoneGuard(std::atomic<bool>& done)
         : done(done)
      {
      }
      ~InitializationDoneGuard() { done.store(true, std::memory_order_release); }
      std::atomic<bool>& done;
   };

   struct PendingPlayGuard
   {
      explicit PendingPlayGuard(std::atomic<int>& pending)
         : pending(pending)
      {
      }
      ~PendingPlayGuard() { pending.fetch_sub(1, std::memory_order_release); }
      std::atomic<int>& pending;
   };
} // namespace

std::shared_ptr<progschj::ThreadPool> SoundPlayer::SharedCommandQueue()
{
   // Only weakly referenced: the pool is destroyed when the last player is
   static std::weak_ptr<progschj::ThreadPool> weakQueue;
   std::shared_ptr<progschj::ThreadPool> queue = weakQueue.lock();
   if (queue == nullptr)
   {
      queue = std::make_shared<progschj::ThreadPool>(1);
      queue->enqueue_block(
         []()
         {
            SetThreadName("VPX.SoundPlayer");
            set_denormals_flush_to_zero(); // FPU mode is per thread
         });
      weakQueue = queue;
   }
   return queue;
}

SoundPlayer* SoundPlayer::Create(const AudioPlayer* audioPlayer, Sound* sound, SoundOutTypes target)
{
   // Decode and resample the sound on the ancillary thread as this is fairly heavy
   return new SoundPlayer(audioPlayer, sound, target);
}

SoundPlayer* SoundPlayer::Create(const AudioPlayer* audioPlayer, const std::filesystem::path& filename, const bool scriptEvents)
{
   // Decode and resample the sound on the ancillary thread as this is fairly heavy
   return new SoundPlayer(audioPlayer, filename, scriptEvents);
}

SoundPlayer::SoundPlayer(const AudioPlayer* audioPlayer, const std::filesystem::path& filename, const bool scriptEvents)
   : m_audioPlayer(audioPlayer)
   , m_outputTarget(SoundOutTypes::SNDOUT_BACKGLASS)
   , m_dataVersion(0) // Music: file data is read from disk, not from a Sound's buffer
   , m_callbackId(""s) // Music: no callback information as there is at most one music playing
   , m_scriptEvents(scriptEvents)
{
   m_commandQueue->enqueue(
      [this, filename]()
      {
         InitializationDoneGuard initializationDone { m_initializationDone };
         ma_engine* engine = m_audioPlayer->GetEngine(m_outputTarget);
         if (engine == nullptr)
            return;

         // Add the ambisonic source node, located at the backglass speakers
         SpatialAudioMixer* mixer = m_audioPlayer->GetSpatialMixer(m_outputTarget);
         if (mixer != nullptr && mixer->GetMixBus() != nullptr)
         {
            m_spatialSource = std::make_unique<SpatialAudioSource>(engine, mixer, 2);
            if (m_spatialSource->GetNode() == nullptr)
               m_spatialSource = nullptr;
            else
               m_audioPlayer->PositionBackglassSource(*m_spatialSource);
         }
         if (m_spatialSource == nullptr)
         {
            // Add custom node for channel mixing
            m_vpxMixNode = std::make_unique<vpx_node>();
            const ma_result result = vpx_node_init(ma_engine_get_node_graph(engine), 2, ma_engine_get_channels(engine), nullptr, m_vpxMixNode.get());
            if (result != MA_SUCCESS)
            {
               PLOGE << "Failed to initialize custom mixer.";
               m_vpxMixNode = nullptr;
               return;
            }
            m_vpxMixNode->mode = m_audioPlayer->GetBackglassMode() == SNDCFG_BGFRONTLEFT ? SoundMixMode::BackglassFrontLeft // Downmix to front left
                                                                                         : SoundMixMode::Backglass; // Output to front channels
            ma_node_attach_output_bus(m_vpxMixNode.get(), 0, ma_engine_get_endpoint(engine), 0);
         }

         m_sound = std::make_unique<ma_sound>();
         ma_sound_config config = ma_sound_config_init_2(engine);
#ifdef _WIN32
         config.pFilePathW = filename.c_str(); // Wide path (miniaudio opens narrow ones with the process code page)
#else
         config.pFilePath = filename.c_str();
#endif
         config.channelsOut = 2;
         config.monoExpansionMode = ma_mono_expansion_mode_stereo_only;
         config.endCallback = OnSoundEnd;
         config.pEndCallbackUserData = this;
         config.flags = MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_STREAM;
         config.pInitialAttachment = m_spatialSource ? static_cast<ma_node*>(m_spatialSource->GetNode()) : m_vpxMixNode.get();
         if (ma_sound_init_ex(engine, &config, m_sound.get()))
         {
            // Not a format the engine's resource manager decodes (Opus): play it through a decoder with the Opus backend
            m_decoder = std::make_unique<ma_decoder>();
            // Decoded at the engine rate like the resource manager does: the decoder's resampler low-pass filters, the engine's (pitch) one does not
            ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_f32, 0, ma_engine_get_sample_rate(engine));
            AddOpusDecoder(decoderConfig);
#ifdef _WIN32
            const ma_result result = ma_decoder_init_file_w(filename.c_str(), &decoderConfig, m_decoder.get());
#else
            const ma_result result = ma_decoder_init_file(filename.c_str(), &decoderConfig, m_decoder.get());
#endif
            if (result != MA_SUCCESS)
            {
               m_decoder = nullptr;
               m_sound = nullptr;
               return;
            }
            m_sourceSampleRate = m_decoder->converter.sampleRateIn;
#ifdef _WIN32
            config.pFilePathW = nullptr;
#else
            config.pFilePath = nullptr;
#endif
            config.pDataSource = m_decoder.get();
            config.flags = MA_SOUND_FLAG_NO_SPATIALIZATION;
            if (ma_sound_init_ex(engine, &config, m_sound.get()))
            {
               ma_decoder_uninit(m_decoder.get()); // Closes the file
               m_decoder = nullptr;
               m_sound = nullptr;
               return;
            }
         }

         m_soundReady.store(true, std::memory_order_release);
         if (!IsPlaying())
            ma_sound_start(m_sound.get());
      });
}

SoundPlayer::SoundPlayer(const AudioPlayer* audioPlayer, Sound* sound, SoundOutTypes target)
   : m_audioPlayer(audioPlayer)
   , m_outputTarget(target)
   , m_dataVersion(sound->GetDataVersion())
   , m_callbackId(sound->GetName())
{
   m_commandQueue->enqueue(
      [this, sound]()
      {
         InitializationDoneGuard initializationDone { m_initializationDone };
         ma_engine* engine = m_audioPlayer->GetEngine(m_outputTarget);
         if (engine == nullptr)
            return;

         // Add the ambisonic source node, located on the playfield or at the backglass speakers
         SpatialAudioMixer* mixer = m_audioPlayer->GetSpatialMixer(m_outputTarget);
         if (mixer != nullptr && mixer->GetMixBus() != nullptr)
         {
            m_spatialSource = std::make_unique<SpatialAudioSource>(engine, mixer, m_outputTarget == SNDOUT_BACKGLASS ? 2 : 1);
            if (m_spatialSource->GetNode() == nullptr)
               m_spatialSource = nullptr;
            else if (m_outputTarget == SNDOUT_BACKGLASS)
               m_audioPlayer->PositionBackglassSource(*m_spatialSource);
            else
               m_spatialSource->SetPosition(m_audioPlayer->GetTableWidth() * 0.5f, m_audioPlayer->GetTableHeight() * 0.5f, 0.f);
         }
         if (m_spatialSource == nullptr)
         {
            // Add custom node for channel mixing
            m_vpxMixNode = std::make_unique<vpx_node>();
            const ma_result result = vpx_node_init(ma_engine_get_node_graph(engine), m_outputTarget == SNDOUT_BACKGLASS ? 2 : 1, ma_engine_get_channels(engine), nullptr, m_vpxMixNode.get());
            if (result != MA_SUCCESS)
            {
               PLOGE << "Failed to initialize custom mixer.";
               m_vpxMixNode = nullptr;
               return;
            }
            m_vpxMixNode->mode = m_outputTarget == SNDOUT_BACKGLASS
               ? (m_audioPlayer->GetBackglassMode() == SNDCFG_BGFRONTLEFT ? SoundMixMode::BackglassFrontLeft : SoundMixMode::Backglass) // Backglass output mode
               : (m_audioPlayer->GetSoundMode3D(m_outputTarget) == SNDCFG_SND3D6CH || m_audioPlayer->GetSoundMode3D(m_outputTarget) == SNDCFG_SND3DSSF)
               ? SoundMixMode::PlayfieldNoFront // Output to multi channel, keeping front empty
               : m_audioPlayer->GetSoundMode3D(m_outputTarget) == SNDCFG_SND3DFRONTRIGHT ? SoundMixMode::PlayfieldFrontRight // Output to front right channel only
                                                                                         : SoundMixMode::Playfield; // Output to multi channel
            ma_node_attach_output_bus(m_vpxMixNode.get(), 0, ma_engine_get_endpoint(engine), 0);
         }

         // Setup to:
         // . decode and convert playfield sounds to a mono channel
         // . decode and convert backglass sound to their native encoding with zeroed out additional channels
         // TODO we should convert mono backglass stream to stereo streams with zeroed out additional channels
         // . resample to the engine rate while decoding: the decoder's resampler low-pass filters, the engine's (pitch) one does not
         m_decoder = std::make_unique<ma_decoder>();
         ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_unknown, m_outputTarget == SNDOUT_BACKGLASS ? 2 : 1, ma_engine_get_sample_rate(engine));
         decoderConfig.channelMixMode = ma_channel_mix_mode_simple;
         AddOpusDecoder(decoderConfig);
         if (ma_decoder_init_memory(sound->GetFileRaw(), sound->GetFileSize(), &decoderConfig, m_decoder.get()) != MA_SUCCESS)
         {
            m_decoder = nullptr;
            return;
         }
         m_sourceSampleRate = m_decoder->converter.sampleRateIn;
         // When converting to mono, miniaudio averages the source channels instead of
         // summing them, so a stereo source loses half its energy. Multiply back by the
         // source channel count to keep a stereo-source playfield sound as loud as a mono
         // one of the same level. m_decoder->outputChannels is the forced-mono output (1)
         // and never compensates; converter.channelsIn is the source channel count.
         // Only playfield sounds need this: backglass sounds stay stereo, so nothing is averaged and the gain is 1.
         m_monoCompensation = m_outputTarget == SNDOUT_BACKGLASS ? 1.f : static_cast<float>(m_decoder->converter.channelsIn);

         m_sound = std::make_unique<ma_sound>();
         ma_sound_config config = ma_sound_config_init_2(engine);
         config.channelsOut = m_outputTarget == SNDOUT_BACKGLASS ? 2 : 1;
         config.pDataSource = m_decoder.get();
         config.monoExpansionMode = ma_mono_expansion_mode_duplicate;
         config.endCallback = OnSoundEnd;
         config.pEndCallbackUserData = this;
         config.flags = MA_SOUND_FLAG_NO_SPATIALIZATION;
         config.pInitialAttachment = m_spatialSource ? static_cast<ma_node*>(m_spatialSource->GetNode()) : m_vpxMixNode.get();

         if (ma_sound_init_ex(engine, &config, m_sound.get()))
         {
            ma_decoder_uninit(m_decoder.get());
            m_decoder = nullptr;
            m_sound = nullptr;
            return;
         }

         m_soundReady.store(true, std::memory_order_release);
         if (!IsPlaying())
            ma_sound_start(m_sound.get());
      });
}

SoundPlayer::~SoundPlayer()
{
   // Stop new loop restarts from being enqueued before draining the queue: a sound end arriving
   // after the drain would otherwise run ma_sound_start on an uninitialized sound
   m_alive->store(false);
   if (m_soundReady.load(std::memory_order_acquire)) // Only once initialized: a pending initialization would overwrite it
      m_sound->endCallback = nullptr;
   // The queue is shared: wait for the commands this player sent, which its one thread runs in order
   m_commandQueue->enqueue_block([] { }).wait();
   if (m_sound)
   {
      m_sound->endCallback = nullptr; // May have been initialized during the drain
      ma_sound_stop(m_sound.get());
      ma_sound_uninit(m_sound.get());
   }
   if (m_decoder)
      ma_decoder_uninit(m_decoder.get());
   m_spatialSource = nullptr;
   if (m_vpxMixNode)
      vpx_node_uninit(m_vpxMixNode.get(), nullptr);
}

void SoundPlayer::SetMainVolume(float backglassVolume, float playfieldVolume, float hapticVolume)
{
   m_mainVolume = m_outputTarget == SNDOUT_BACKGLASS ? backglassVolume : m_outputTarget == SNDOUT_HAPTIC ? hapticVolume : playfieldVolume;
   m_commandQueue->enqueue([this]() { ApplyVolume(); });
}

void SoundPlayer::SetVolume(float volume) {
   m_soundVolume = volume;
   m_commandQueue->enqueue([this]() { ApplyVolume(); });
}

void SoundPlayer::ApplyVolume()
{
   if (m_sound)
   {
      const float totalvolume = saturate(m_soundVolume * m_mainVolume);
      // VP legacy conversion:
      // const float decibelvolume = (totalvolume == 0.0f) ? -100.f : max(logf(totalvolume) * (float)(10.0 / log(10.0)) - 20.0f, -100.f);
      // const float decibelvolume = logf(totalvolume) * (float)(10.0 / log(10.0)) - 20.0f; // as we don't need to handle silence separately with linear volume
      // const float decibelvolume = 10.f * log10f(totalvolume) - 20.f;
      // const float linearvolume = powf(10.f, 10.f * log10f(totalvolume) / 20.f - 1.f); // since linear = powf(10.f, decibel gain / 20.f)
      // const float linearvolume = powf(10.f, log10f(sqrt(totalvolume)) - 1.f);
      // const float linearvolume = sqrt(totalvolume) / 10.f; // we don't keep the 1/10 factor as this is better placed as part of the main volume mixer setup (this create a setup regression when updating from 10.8 to later version)
      if (m_spatialSource)
         m_spatialSource->SetVolume(m_monoCompensation * sqrtf(totalvolume) * (m_outputTarget == SNDOUT_TABLE ? kSpatialPlayfieldGain : 1.f));
      else if (m_vpxMixNode)
         m_vpxMixNode->volume = m_monoCompensation * sqrtf(totalvolume);
   }
}

void SoundPlayer::Play(
   float volume, const float randompitch, const int pitch, float pan, float frontRearFade, const int loopcount, const bool hasPos, const float posX, const float posY, const float posZ)
{
   // Until the command has started the sound, IsPlaying() is still false: the player is not available for another playback meanwhile
   m_pendingPlays.fetch_add(1, std::memory_order_relaxed);
   m_commandQueue->enqueue(
      [this, volume, randompitch, pitch, pan, frontRearFade, loopcount, hasPos, posX, posY, posZ]()
      {
         PendingPlayGuard pendingPlay { m_pendingPlays };
         if (m_sound == nullptr)
            return;

         if (m_spatialSource)
         {
            // This is designed to support existing tables which appends to apply x^10 to pan and front/rear fade, so we have to undo it
            float curvedPan = clamp(pan, -1.f, 1.f);
            curvedPan = (curvedPan < 0.0f) ? -powf(-curvedPan, 0.1f) : powf(curvedPan, 0.1f);
            float curvedFade = clamp(frontRearFade, -1.f, 1.f);
            curvedFade = (curvedFade < 0.0f) ? -powf(-curvedFade, 0.1f) : powf(curvedFade, 0.1f);
            if (m_outputTarget == SNDOUT_BACKGLASS)
            {
               m_spatialSource->SetChannelBalance(curvedPan);
               if (hasPos)
                  m_spatialSource->SetPosition(posX, posY, posZ);
            }
            else
            {
               const float x = hasPos ? posX : (curvedPan + 1.f) * 0.5f * m_audioPlayer->GetTableWidth();
               const float y = hasPos ? posY : (curvedFade + 1.f) * 0.5f * m_audioPlayer->GetTableHeight();
               const float z = hasPos ? posZ : 0.f;
               m_spatialSource->SetPosition(x, y, z);
               if (kDopplerEnabled)
                  UpdateDoppler(x, y, z);
            }
         }
         else
         {
            float localPan = pan, localFade = frontRearFade;
            if (hasPos)
            {
               // Map the explicit position to the legacy pan/fade parameters (pre-emphasized as they are un-curved below)
               const float nx = clamp(posX / m_audioPlayer->GetTableWidth() * 2.f - 1.f, -1.f, 1.f);
               const float ny = clamp(posY / m_audioPlayer->GetTableHeight() * 2.f - 1.f, -1.f, 1.f);
               localPan = (nx < 0.f) ? -powf(-nx, 10.f) : powf(nx, 10.f);
               localFade = (ny < 0.f) ? -powf(-ny, 10.f) : powf(ny, 10.f);
            }

            // This is designed to support existing tables which appends to apply x^10 to pan and front/rear fade, so we have to undo it
            m_vpxMixNode->pan = clamp(localPan, -1.f, 1.f);
            m_vpxMixNode->pan = (m_vpxMixNode->pan < 0.0f) ? -powf(-m_vpxMixNode->pan, 0.1f) : powf(m_vpxMixNode->pan, 0.1f);
            if (m_outputTarget != SNDOUT_BACKGLASS)
            {
               // Diffuse the (mono) playfield sound to 2 or 4 speakers spread on the playfield
               m_vpxMixNode->rearFrontFade = clamp(localFade, -1.f, 1.f);
               m_vpxMixNode->rearFrontFade = (m_vpxMixNode->rearFrontFade < 0.0f) ? -powf(-m_vpxMixNode->rearFrontFade, 0.1f) : powf(m_vpxMixNode->rearFrontFade, 0.1f);
               switch (m_audioPlayer->GetSoundMode3D(m_outputTarget))
               {
               case SNDCFG_SND3D2CH: m_vpxMixNode->rearFrontFade = 1.f; break; // Stereo output to front channels
               case SNDCFG_SND3DALLREAR: m_vpxMixNode->rearFrontFade = ma_node_get_output_channels(m_vpxMixNode.get(), 0) == 8 ? 0.f : -1.f; break; // Stereo output to rear channels (the middle pair of a 7.1 device)
               case SNDCFG_SND3DFRONTISFRONT: break;
               case SNDCFG_SND3DFRONTISREAR: m_vpxMixNode->rearFrontFade = -m_vpxMixNode->rearFrontFade; break; // Reversed channel orientation
               case SNDCFG_SND3D6CH:
                  break; // Keep front empty (performed when mixing) Not clear what would be the correct way of porting this (use a less effective pan & rearfade ?), so fallback to SSF
               case SNDCFG_SND3DSSF: break; // Keep front empty (performed when mixing)
               case SNDCFG_SND3DFRONTRIGHT: break; // Single channel output (performed when mixing)
               default: assert(false); return;
               }
               //Legacy hacked 3d audio, for reference:
               //case SNDCFG_SND3D2CH: ma_sound_set_pan(m_sound.get(), pan); break;
               //case SNDCFG_SND3DALLREAR: ma_sound_set_position(m_sound.get(), PanTo3D(pan), 0.0f, -PanTo3D(1.0f)); break;
               //case SNDCFG_SND3DFRONTISFRONT: ma_sound_set_position(m_sound.get(), PanTo3D(pan), 0.0f, PanTo3D(frontRearFade)); break;
               //case SNDCFG_SND3DFRONTISREAR: ma_sound_set_position(m_sound.get(), PanTo3D(pan), 0.0f, -PanTo3D(frontRearFade)); break;
               //case SNDCFG_SND3D6CH: ma_sound_set_position(m_sound.get(), PanTo3D(pan), 0.0f, -(PanTo3D(frontRearFade) + 3.f) / 2.f); break;
               //case SNDCFG_SND3DSSF: ma_sound_set_position(m_sound.get(), PanSSF(pan), 0.0f, -FadeSSF(frontRearFade)); break;
            }
         }

         m_loopCount = loopcount < 0 ? -1 // Negative value is loop indefenitely
            : loopcount <= 1         ? 0 // 0 is no loop, and 1 is play once (so no loop either)
                                     : (loopcount - 1); // >= 2 is the number of times to play the sound, so loop once less as we are already playing once

         ma_format format;
         ma_uint32 channels;
         ma_uint32 sampleRate;
         ma_sound_get_data_format(m_sound.get(), &format, &channels, &sampleRate, nullptr, 0);
         // The pitch is an offset to the file's own sample rate, not to the rate it is decoded at
         const float sampleFreq = static_cast<float>(m_sourceSampleRate != 0 ? m_sourceSampleRate : sampleRate);
         float newFreq = sampleFreq + (float)pitch;
         if (randompitch > 0.f)
         {
            const float rndh = rand_mt_01();
            const float rndl = rand_mt_01();
            newFreq *= 1.f + (randompitch * rndh * rndh) - (randompitch * rndl * rndl * 0.5f);
         }
         m_pitchFactor = newFreq / sampleFreq;
         ma_sound_set_pitch(m_sound.get(), m_pitchFactor * m_dopplerFactor);

         m_soundVolume = volume;
         ApplyVolume();

         if (!IsPlaying())
            ma_sound_start(m_sound.get());
      });
}

void SoundPlayer::Pause()
{
   m_commandQueue->enqueue(
      [this]()
      {
         if (m_sound)
            ma_sound_stop(m_sound.get());
      });
}

void SoundPlayer::Unpause()
{
   m_commandQueue->enqueue(
      [this]()
      {
         if (m_sound)
            ma_sound_start(m_sound.get());
      });
}

void SoundPlayer::Stop()
{
   m_commandQueue->enqueue(
      [this]()
      {
         if (m_sound)
         {
            ma_sound_stop(m_sound.get());
            ma_sound_seek_to_pcm_frame(m_sound.get(), 0);
         }
      });
}

float SoundPlayer::GetPosition() const
{
   float pos = 0.f;
   if (m_soundReady.load(std::memory_order_acquire) && ma_sound_get_cursor_in_seconds(m_sound.get(), &pos) == MA_SUCCESS)
      return pos;
   return 0.f;
}

void SoundPlayer::SetPosition(float pos)
{
   m_commandQueue->enqueue(
      [this, pos]()
      {
         if (m_sound)
            ma_sound_seek_to_second(m_sound.get(), pos);
      });
}

bool SoundPlayer::IsPlaying() const
{
   // Any thread: m_sound is only read once initialized on the command thread
   return m_soundReady.load(std::memory_order_acquire) && ma_sound_is_playing(m_sound.get());
}

bool SoundPlayer::IsAvailableForReuse() const
{
   return m_initializationDone.load(std::memory_order_acquire) && m_pendingPlays.load(std::memory_order_acquire) == 0 && !IsPlaying();
}

void SoundPlayer::SetLooping(const bool loop)
{
   // Gapless loop by the data source (no end callback while looping)
   m_commandQueue->enqueue(
      [this, loop]()
      {
         if (m_sound)
            ma_sound_set_looping(m_sound.get(), loop ? MA_TRUE : MA_FALSE);
      });
}

void SoundPlayer::OnSoundEnd(void* pUserData, ma_sound* pSound)
{
   SoundPlayer* me = static_cast<SoundPlayer*>(pUserData);
   if (me->m_loopCount == 0)
   {
      // The haptic mirror does not emit script events: the playfield player already does
      if (me->m_scriptEvents && me->m_outputTarget != SoundOutTypes::SNDOUT_HAPTIC && g_pplayer)
         g_pplayer->m_pluginManager.GetMsgAPI().RunOnMainThread(
            g_pplayer->m_pluginAPI.GetVPXEndPointId(), 0.0,
            [](void* callbackInfo)
            {
               string* callbackId = static_cast<string*>(callbackInfo);
               if (g_pplayer != nullptr)
               {
                  if (callbackId->empty())
                     g_pplayer->m_ptable->FireVoidEvent(DISPID_GameEvents_MusicDone);
                  else
                  {
                     CComVariant rgvar[1] = { CComVariant(MakeWString(*callbackId).c_str()) }; // The sound name is UTF-8 (a narrow CComVariant would read it as ANSI)
                     DISPPARAMS dispparams = { rgvar, nullptr, 1, 0 };
                     g_pplayer->m_ptable->FireDispID(DISPID_GameEvents_SoundDone, &dispparams);
                  }
               }
               delete callbackId;
            },
            new string(me->m_callbackId));
      return;
   }
   if (me->m_loopCount > 0)
      me->m_loopCount--;
   // Dispatch through the command queue since we can not restart the sound from the callback as the sound is still playing and command would be discarded
   // The task may be dispatched while ~SoundPlayer is running, so it must not touch the sound once destruction started
   me->m_commandQueue->enqueue(
      [pSound, alive = me->m_alive]()
      {
         if (alive->load())
            ma_sound_start(pSound);
      });
}

void SoundPlayer::UpdateDoppler(float x, float y, float z)
{
   SpatialAudioMixer* mixer = m_audioPlayer->GetSpatialMixer(m_outputTarget);
   if (mixer == nullptr || mixer->GetMixBus() == nullptr)
      return;
   float lx, ly, lz, yaw, pitch, roll;
   mixer->GetListener()->GetPose(lx, ly, lz, yaw, pitch, roll);
   const float dx = (x - lx) * kVPUToMeters;
   const float dy = (y - ly) * kVPUToMeters;
   const float dz = (z - lz) * kVPUToMeters;
   const float distance = sqrtf(dx * dx + dy * dy + dz * dz);
   const uint64_t now = SDL_GetTicksNS();
   if (m_hasLastDistance)
   {
      const float dt = static_cast<float>(static_cast<double>(now - m_lastPosTimeNs) / 1000000000.);
      if (dt > 0.001f && dt < 0.5f)
      {
         const float radialVelocity = (distance - m_lastDistance) / dt; // m/s, positive = moving away from the listener
         constexpr float speedOfSound = 343.f;
         m_dopplerFactor = clamp(speedOfSound / (speedOfSound + radialVelocity), 0.9f, 1.1f);
      }
      else if (dt >= 0.5f)
         m_dopplerFactor = 1.f; // Position jumped, not a continuous movement
   }
   m_lastDistance = distance;
   m_lastPosTimeNs = now;
   m_hasLastDistance = true;
}
}
