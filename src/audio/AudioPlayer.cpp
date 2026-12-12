// license:GPLv3+

#include "core/stdafx.h"
#include "AudioPlayer.h"
#include "AudioStreamPlayer.h"
#include "MixNode.h"
#include "SoundPlayer.h"
#include "utils/denormals.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>

#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_CUSTOM
#pragma push_macro("__forceinline")
#undef __forceinline
#include "miniaudio/extras/stb_vorbis.c"
#pragma pop_macro("__forceinline")
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio/miniaudio.h"
#include "miniaudio/extras/miniaudio_libopus.h"
#include "OpusDecoder.h"

namespace VPX
{

static ma_result OpusBackendInit(void* pUserData, ma_read_proc onRead, ma_seek_proc onSeek, ma_tell_proc onTell, void* pReadSeekTellUserData,
   const ma_decoding_backend_config* pConfig, const ma_allocation_callbacks* pAllocationCallbacks, ma_data_source** ppBackend)
{
   ma_libopus* const opus = static_cast<ma_libopus*>(ma_malloc(sizeof(ma_libopus), pAllocationCallbacks));
   if (opus == nullptr)
      return MA_OUT_OF_MEMORY;
   const ma_result result = ma_libopus_init(onRead, onSeek, onTell, pReadSeekTellUserData, pConfig, pAllocationCallbacks, opus);
   if (result != MA_SUCCESS)
   {
      ma_free(opus, pAllocationCallbacks);
      return result;
   }
   *ppBackend = opus;
   return MA_SUCCESS;
}

static void OpusBackendUninit(void* pUserData, ma_data_source* pBackend, const ma_allocation_callbacks* pAllocationCallbacks)
{
   ma_libopus* const opus = static_cast<ma_libopus*>(pBackend);
   ma_libopus_uninit(opus, pAllocationCallbacks);
   ma_free(opus, pAllocationCallbacks);
}

// Only onInit is needed: miniaudio feeds it from memory or from a file through its read/seek/tell callbacks
static ma_decoding_backend_vtable g_opusBackend = { OpusBackendInit, nullptr, nullptr, nullptr, OpusBackendUninit };
static ma_decoding_backend_vtable* g_customBackends[] = { &g_opusBackend };

void AddOpusDecoder(ma_decoder_config& config)
{
   config.ppCustomBackendVTables = g_customBackends;
   config.customBackendCount = static_cast<ma_uint32>(std::size(g_customBackends));
}

bool IsOpusBackend(const ma_decoder& decoder) { return decoder.pBackendVTable == &g_opusBackend; }
}

// Simple SDL3 backend for miniaudio, derived from miniaudio's backend example

struct ma_device_ex
{
   ma_device device; // Make this the first member so we can cast between ma_device and ma_device_ex.
   SDL_AudioDeviceID deviceID;
   SDL_AudioStream* stream;
   vector<uint8_t> buffer;
   // u8/s16 device: its format. miniaudio renders f32 into floatBuffer for it, converted with dither in ma_audio_callback_playback__sdl
   ma_format ditherFormat = ma_format_unknown;
   vector<float> floatBuffer;
};

static ma_result ma_context_enumerate_devices__sdl(ma_context* pContext, ma_enum_devices_callback_proc callback, void* pUserData)
{
   int count;
   auto pAudioList = SDL_GetAudioPlaybackDevices(&count);
   if (pAudioList == nullptr)
      return MA_ERROR;
   for (int i = 0; i < count; ++i)
   {
      ma_device_info deviceInfo;
      MA_ZERO_OBJECT(&deviceInfo);
      deviceInfo.id.custom.i = pAudioList[i];
      ma_strncpy_s(deviceInfo.name, sizeof(deviceInfo.name), SDL_GetAudioDeviceName(pAudioList[i]), (size_t)-1);
      ma_bool32 cbResult = callback(pContext, ma_device_type_playback, &deviceInfo, pUserData);
      if (cbResult == MA_FALSE)
         break;
   }
   SDL_free(pAudioList);
   return MA_SUCCESS;
}

static ma_result ma_context_get_device_info__sdl(ma_context* pContext, ma_device_type deviceType, const ma_device_id* pDeviceID, ma_device_info* pDeviceInfo)
{
   if (deviceType != ma_device_type_playback)
      return MA_DEVICE_TYPE_NOT_SUPPORTED;

   if (pDeviceID == nullptr)
   {
      pDeviceInfo->id.custom.i = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
      ma_strncpy_s(pDeviceInfo->name, std::size(pDeviceInfo->name), MA_DEFAULT_PLAYBACK_DEVICE_NAME, (size_t)-1);
   }
   else
   {
      pDeviceInfo->id.custom.i = pDeviceID->custom.i;
      ma_strncpy_s(pDeviceInfo->name, std::size(pDeviceInfo->name), SDL_GetAudioDeviceName(pDeviceID->custom.i), (size_t)-1);
   }
   if (pDeviceInfo->id.custom.i == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK)
      pDeviceInfo->isDefault = MA_TRUE;

   SDL_AudioSpec specs;
   if (pDeviceInfo->isDefault)
   {
      SDL_AudioDeviceID tempDeviceID = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
      if (tempDeviceID == 0)
      {
         PLOGE << "Failed to open default SDL device.";
         return MA_FAILED_TO_OPEN_BACKEND_DEVICE;
      }
      SDL_GetAudioDeviceFormat(tempDeviceID, &specs, nullptr);
      SDL_CloseAudioDevice(tempDeviceID);
   }
   else
   {
      SDL_GetAudioDeviceFormat(pDeviceInfo->id.custom.i, &specs, nullptr);
   }

   pDeviceInfo->nativeDataFormatCount = 1;
   pDeviceInfo->nativeDataFormats[0].format = ma_format_f32;
   pDeviceInfo->nativeDataFormats[0].channels = specs.channels;
   pDeviceInfo->nativeDataFormats[0].sampleRate = specs.freq;
   pDeviceInfo->nativeDataFormats[0].flags = 0;

   return MA_SUCCESS;
}

void ma_audio_callback_playback__sdl(void* pUserData, SDL_AudioStream* stream, int additional_amount, const int total_amount)
{
   set_denormals_flush_to_zero_once(); // all of miniaudio's mixing happens below, on a thread created by SDL

   auto pDevice = static_cast<ma_device_ex*>(pUserData);
   if ((int)pDevice->buffer.size() < total_amount)
      pDevice->buffer.resize(total_amount);
   const ma_uint32 channels = pDevice->device.playback.internalChannels;
   const ma_format sdlFormat = (pDevice->ditherFormat != ma_format_unknown) ? pDevice->ditherFormat : pDevice->device.playback.internalFormat;
   const int sizePerSDLFrame = ma_get_bytes_per_frame(sdlFormat, channels);
   const int nFrames = total_amount / sizePerSDLFrame;
   if (pDevice->ditherFormat != ma_format_unknown)
   {
      // miniaudio's conversion to u8/s16 does not dither: it renders f32 (see ma_device_init__sdl), converted here with TPDF dither
      if (pDevice->floatBuffer.size() < static_cast<size_t>(nFrames) * channels)
         pDevice->floatBuffer.resize(static_cast<size_t>(nFrames) * channels);
      ma_device__read_frames_from_client(&pDevice->device, nFrames, pDevice->floatBuffer.data());
      ma_convert_pcm_frames_format(pDevice->buffer.data(), pDevice->ditherFormat, pDevice->floatBuffer.data(), ma_format_f32, nFrames, channels, ma_dither_mode_triangle);
   }
   else
      ma_device__read_frames_from_client(&pDevice->device, nFrames, pDevice->buffer.data());
   SDL_PutAudioStreamData(stream, pDevice->buffer.data(), nFrames * sizePerSDLFrame);
}

static ma_result ma_device_init__sdl(ma_device* pDevice, const ma_device_config* pConfig, ma_device_descriptor* pDescriptorPlayback, ma_device_descriptor* pDescriptorCapture)
{
   if (pConfig->deviceType != ma_device_type_playback)
      return MA_DEVICE_TYPE_NOT_SUPPORTED;

   auto pDeviceEx = reinterpret_cast<ma_device_ex*>(pDevice);

   auto requestedDeviceId = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
   if (pConfig->playback.pDeviceID)
      requestedDeviceId = pConfig->playback.pDeviceID->custom.i;

#if defined(__ANDROID__) || (defined(__APPLE__) && defined(TARGET_OS_IOS) && TARGET_OS_IOS)
   // For these backends SDL reports no device format, so SDL would open at its 44.1 kHz fallback, resampled by the OS to the nowadays common 48 kHz
   // hardware rate: request 48 kHz (the rate actually opened is read below). iOS takes it as a preference, and keeps the route's rate
   // if needed, while AAudio resamples to honor it: to follow a potential/rare 44.1 kHz native rate there, request the rate returned by
   // AudioManager.getProperty(PROPERTY_OUTPUT_SAMPLE_RATE) through JNI instead
   SDL_AudioSpec requestedSpec;
   const bool hasRequestedSpec = SDL_GetAudioDeviceFormat(requestedDeviceId, &requestedSpec, nullptr);
   requestedSpec.freq = 48000;
   pDeviceEx->stream = SDL_OpenAudioDeviceStream(requestedDeviceId, hasRequestedSpec ? &requestedSpec : nullptr, ma_audio_callback_playback__sdl, pDeviceEx);
#else
   pDeviceEx->stream = SDL_OpenAudioDeviceStream(requestedDeviceId, nullptr, ma_audio_callback_playback__sdl, pDeviceEx);
#endif
   if (pDeviceEx->stream == nullptr)
   {
      PLOGE << "Failed to open SDL audio device (Error: " << SDL_GetError() << ')';
      return MA_FAILED_TO_OPEN_BACKEND_DEVICE;
   }
   pDeviceEx->deviceID = SDL_GetAudioStreamDevice(pDeviceEx->stream);
   int periodSizeInFrames;
   SDL_AudioSpec specs;
   SDL_GetAudioDeviceFormat(pDeviceEx->deviceID, &specs, &periodSizeInFrames);
#if defined(__ANDROID__) || (defined(__APPLE__) && defined(TARGET_OS_IOS) && TARGET_OS_IOS)
   // miniaudio renders in the format actually opened, which may differ from the request (e.g. a 44.1 kHz iOS route)
   if (hasRequestedSpec && !SDL_SetAudioStreamFormat(pDeviceEx->stream, &specs, nullptr))
   {
      PLOGE << "Failed to set audio stream format (Error: " << SDL_GetError() << ')';
      SDL_DestroyAudioStream(pDeviceEx->stream);
      return MA_FAILED_TO_OPEN_BACKEND_DEVICE;
   }
#endif

   // Convert SDL format to miniaudio format
   ma_format deviceFormat;
   switch (specs.format)
   {
      case SDL_AUDIO_U8: deviceFormat = ma_format_u8; break;
      case SDL_AUDIO_S16: deviceFormat = ma_format_s16; break;
      case SDL_AUDIO_S32: deviceFormat = ma_format_s32; break;
      case SDL_AUDIO_F32: deviceFormat = ma_format_f32; break;
      default:
         PLOGI << "Unsupported SDL audio format " << SDL_GetAudioFormatName(specs.format) << " (0x" << std::hex << specs.format << std::dec << "), forcing to F32";
         specs.format = SDL_AUDIO_F32;
         if (!SDL_SetAudioStreamFormat(pDeviceEx->stream, nullptr, &specs))
         {
            PLOGE << "Failed to set audio stream format to F32";
            SDL_DestroyAudioStream(pDeviceEx->stream);
            return MA_FAILED_TO_OPEN_BACKEND_DEVICE;
         }
         deviceFormat = ma_format_f32;
         break;
   }

   // u8/s16 device: miniaudio renders f32, converted with dither in ma_audio_callback_playback__sdl (miniaudio's own conversion
   // does not dither). s32 and f32 devices do not need it
   pDeviceEx->ditherFormat = ma_format_unknown;
   if (deviceFormat == ma_format_u8 || deviceFormat == ma_format_s16)
   {
      pDeviceEx->ditherFormat = deviceFormat;
      deviceFormat = ma_format_f32;
   }

   // Update miniaudio descriptor with actual device settings
   pDescriptorPlayback->format = deviceFormat;
   pDescriptorPlayback->channels = specs.channels;
   pDescriptorPlayback->sampleRate = static_cast<ma_uint32>(specs.freq);
   pDescriptorPlayback->periodSizeInFrames = periodSizeInFrames;
   pDescriptorPlayback->periodCount = 1; // SDL doesn't use the notion of period counts, so just set to 1.

   // TODO check that the default channel map matches SDL channel map
   ma_channel_map_init_standard(ma_standard_channel_map_default, pDescriptorPlayback->channelMap, std::size(pDescriptorPlayback->channelMap), pDescriptorPlayback->channels);

   PLOGI << "Audio device initialized. Device: '" << SDL_GetAudioDeviceName(pDeviceEx->deviceID) << "', Freq : " << specs.freq << ", Format: " << SDL_GetAudioFormatName(specs.format) << ", Channels: " << specs.channels << ", Driver: " << SDL_GetCurrentAudioDriver();
   return MA_SUCCESS;
}

static ma_result ma_device_uninit__sdl(ma_device* pDevice)
{
   if (auto pDeviceEx = reinterpret_cast<ma_device_ex*>(pDevice); pDeviceEx->stream)
      SDL_DestroyAudioStream(pDeviceEx->stream);
   return MA_SUCCESS;
}

static ma_result ma_device_start__sdl(ma_device* pDevice)
{
   if (auto pDeviceEx = reinterpret_cast<ma_device_ex*>(pDevice); pDeviceEx->stream)
      SDL_ResumeAudioStreamDevice(pDeviceEx->stream);
   return MA_SUCCESS;
}

static ma_result ma_device_stop__sdl(ma_device* pDevice)
{
   if (auto pDeviceEx = reinterpret_cast<ma_device_ex*>(pDevice); pDeviceEx->stream)
      SDL_PauseAudioStreamDevice(pDeviceEx->stream);
   return MA_SUCCESS;
}

static ma_result ma_context_uninit__sdl(ma_context* pContext)
{
   SDL_QuitSubSystem(SDL_INIT_AUDIO);
   return MA_SUCCESS;
}

static ma_result ma_context_init__sdl(ma_context* pContext, const ma_context_config* pConfig, ma_backend_callbacks* pCallbacks)
{
   (void)pConfig;
   if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
      return MA_ERROR;
   pCallbacks->onContextInit = ma_context_init__sdl;
   pCallbacks->onContextUninit = ma_context_uninit__sdl;
   pCallbacks->onContextEnumerateDevices = ma_context_enumerate_devices__sdl;
   pCallbacks->onContextGetDeviceInfo = ma_context_get_device_info__sdl;
   pCallbacks->onDeviceInit = ma_device_init__sdl;
   pCallbacks->onDeviceUninit = ma_device_uninit__sdl;
   pCallbacks->onDeviceStart = ma_device_start__sdl;
   pCallbacks->onDeviceStop = ma_device_stop__sdl;
   return MA_SUCCESS;
}



namespace VPX
{

AudioPlayer::AudioPlayer(const string& backglassDevice, const string& playfieldDevice, SoundConfigTypes playfieldSoundMode, BackglassConfigTypes backglassSoundMode,
   const string& hapticDevice, SoundConfigTypes hapticSoundMode)
   : m_soundMode3D(playfieldSoundMode < SNDCFG_SND3D2CH || playfieldSoundMode > SNDCFG_SND3DFRONTRIGHT ? SNDCFG_SND3D2CH : playfieldSoundMode)
   , m_backglassMode(backglassSoundMode < SNDCFG_BG2CH || backglassSoundMode > SNDCFG_BGFRONTLEFT ? SNDCFG_BG2CH : backglassSoundMode)
   , m_hapticMode(hapticSoundMode < SNDCFG_SND3D2CH || hapticSoundMode > SNDCFG_SND3DFRONTRIGHT ? SNDCFG_SND3D2CH : hapticSoundMode)
{
   if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
      return;

   {
      int count;
      SDL_AudioDeviceID* pAudioList = SDL_GetAudioPlaybackDevices(&count);
      for (int i = 0; i < count; ++i)
      { // We identify by name as this is the only stable property (see https://github.com/libsdl-org/SDL/issues/12278)
         string name = SDL_GetAudioDeviceName(pAudioList[i]);
         if (!playfieldDevice.empty() && name == playfieldDevice)
            m_playfieldAudioDevice = pAudioList[i];
         if (!backglassDevice.empty() && name == backglassDevice)
            m_backglassAudioDevice = pAudioList[i];
         if (!hapticDevice.empty() && name == hapticDevice)
            m_hapticAudioDevice = pAudioList[i];
      }
      SDL_free(pAudioList);
      if (m_playfieldAudioDevice == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK)
      {
         PLOGI << "Table sound device was not found (" << playfieldDevice << "), using default: " << GetPlayfieldDeviceName();
      }
      if (m_backglassAudioDevice == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK)
      {
         PLOGI << "Backglass sound device was not found (" << backglassDevice << "), using default: " << GetBackglassDeviceName();
      }
      if (!hapticDevice.empty() && m_hapticAudioDevice == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK)
      {
         // The haptic output is strictly opt-in: a missing configured device disables it (no fallback to the default device)
         PLOGI << "Haptic sound device was not found (" << hapticDevice << "), haptic output is disabled";
      }
   }

   ma_context_config contextConfig;
   contextConfig = ma_context_config_init();
   contextConfig.custom.onContextInit = ma_context_init__sdl;

   m_maContext = std::make_unique<ma_context>();
   static constexpr ma_backend backends[] = { ma_backend_custom };
   ma_context_init(backends, std::size(backends), &contextConfig, m_maContext.get());
   m_maContext->pUserData = this;

   struct SDLDeviceInfo
   {
      int id;
      ma_device_info dev;
   };
   auto selectDevice = [](ma_context* pContext, ma_device_type deviceType, const ma_device_info* pInfo, void* pUserData) {
      if (auto info = static_cast<SDLDeviceInfo*>(pUserData); pInfo->id.custom.i == info->id)
      {
         info->dev = *pInfo;
         return (ma_bool32)MA_FALSE;
      }
      return (ma_bool32)MA_TRUE;
   };

   const auto initOutput = [this, selectDevice](int sdlDeviceId, const char* outputName, std::unique_ptr<ma_device_ex>& device, std::unique_ptr<ma_engine>& engine)
   {
      SDLDeviceInfo deviceInfo { sdlDeviceId, {} };
      ma_context_get_device_info(m_maContext.get(), ma_device_type_playback, nullptr, &deviceInfo.dev);
      ma_context_enumerate_devices(m_maContext.get(), selectDevice, &deviceInfo);

      device = std::make_unique<ma_device_ex>();
      ma_device_config deviceConfig;
      deviceConfig = ma_device_config_init(ma_device_type_playback);
      deviceConfig.playback.pDeviceID = &deviceInfo.dev.id;
      deviceConfig.playback.format = ma_format_f32;
      deviceConfig.noPreSilencedOutputBuffer = MA_TRUE; // We'll always be outputting to every frame in the callback so there's no need for a pre-silenced buffer.
      // Clip the f32 mix to +-1 (the engine does not): a f32 device would get the overshoots (summed sources, PinMAME's
      // unclipped float output) as is. The conversion to an integer device format clamps anyway
      deviceConfig.noClip = MA_FALSE;
      ma_result result = ma_device_init(m_maContext.get(), &deviceConfig, reinterpret_cast<ma_device*>(device.get()));

      if (result == MA_SUCCESS)
      {
         ma_engine_config engineConfig;
         engineConfig = ma_engine_config_init();
         engineConfig.pContext = m_maContext.get();
         engineConfig.pDevice = &device->device;
         engineConfig.noAutoStart = MA_TRUE;
         engine = std::make_unique<ma_engine>();
         result = ma_engine_init(&engineConfig, engine.get());
         if (result == MA_SUCCESS)
         {
            device->device.onData = ma_engine_data_callback_internal;
            device->device.pUserData = engine.get();
            ma_engine_start(engine.get());
         }
         else
         {
            PLOGE << "Failed to initialize miniaudio engine for " << outputName << " sounds";
            engine = nullptr;
            ma_device_uninit(&device->device);
            device = nullptr;
         }
      }
      else
      {
         PLOGE << "Failed to initialize miniaudio for " << outputName << " sounds";
         device = nullptr;
      }
   };

   initOutput(m_backglassAudioDevice, "backglass", m_backglassDevice, m_backglassEngine);
   initOutput(m_playfieldAudioDevice, "playfield", m_playfieldDevice, m_playfieldEngine);
   if (!hapticDevice.empty() && m_hapticAudioDevice != SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK)
      initOutput(m_hapticAudioDevice, "haptic", m_hapticDevice, m_hapticEngine);
}

AudioPlayer::~AudioPlayer()
{
   m_soundPlayers.clear();
   // Streams are shared with external holders (plugin audio lanes) which may release them after this
   // player is destroyed: detach them from the engines before these are uninitialized
   for (const auto& stream : m_audioStreams)
      stream->DetachFromEngine();
   for (const auto& stream : m_pendingDeleteAudioStreams)
      stream->DetachFromEngine();
   m_audioStreams.clear();
   m_pendingDeleteAudioStreams.clear();
   m_music = nullptr;
   m_playfieldSpatial = nullptr;
   m_backglassSpatial = nullptr;
   if (m_backglassEngine)
      ma_engine_uninit(m_backglassEngine.get());
   if (m_playfieldEngine)
      ma_engine_uninit(m_playfieldEngine.get());
   if (m_hapticEngine)
      ma_engine_uninit(m_hapticEngine.get());
   if (m_playfieldDevice)
      ma_device_uninit(&m_playfieldDevice->device);
   if (m_backglassDevice)
      ma_device_uninit(&m_backglassDevice->device);
   if (m_hapticDevice)
      ma_device_uninit(&m_hapticDevice->device);
   if (m_maContext)
      ma_context_uninit(m_maContext.get());
   SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void AudioPlayer::SetMainVolume(float backglassVolume, float playfieldVolume, float hapticVolume)
{
   m_backglassVolume = backglassVolume;
   m_playfieldVolume = playfieldVolume;
   m_hapticVolume = hapticVolume;
   if (m_music)
      m_music->SetMainVolume(backglassVolume, playfieldVolume, hapticVolume);
   for (const auto& [sound, players] : m_soundPlayers)
      for (auto& player : players)
         player->SetMainVolume(backglassVolume, playfieldVolume, hapticVolume);
   for (const auto& player : m_audioStreams)
      player->SetMainVolume(backglassVolume);
}

unsigned int AudioPlayer::GetStreamOutputSampleRate() const
{
   // Streams are played by the backglass engine (see OpenAudioStream), whose rate is fixed at creation
   return m_backglassEngine ? ma_engine_get_sample_rate(m_backglassEngine.get()) : 0;
}

AudioPlayer::OutputInfo AudioPlayer::GetOutputInfo(SoundOutTypes out) const
{
   OutputInfo info;
   const int sdlDevice = out == SoundOutTypes::SNDOUT_TABLE ? m_playfieldAudioDevice : out == SoundOutTypes::SNDOUT_HAPTIC ? m_hapticAudioDevice : m_backglassAudioDevice;
   if (const char* name = SDL_GetAudioDeviceName(sdlDevice); name)
      info.deviceName = name;
   const ma_device_ex* const device = out == SoundOutTypes::SNDOUT_TABLE ? m_playfieldDevice.get() : out == SoundOutTypes::SNDOUT_HAPTIC ? m_hapticDevice.get() : m_backglassDevice.get();
   if (device == nullptr || GetEngine(out) == nullptr)
      return info;
   info.opened = true;
   info.sampleRate = device->device.playback.internalSampleRate;
   info.channels = device->device.playback.internalChannels;
   info.periodFrames = device->device.playback.internalPeriodSizeInFrames;
   // the device's format (miniaudio renders f32 for a dithered one, see ma_device_init__sdl)
   switch (device->ditherFormat != ma_format_unknown ? device->ditherFormat : device->device.playback.internalFormat)
   {
   case ma_format_u8:  info.sampleFormat = device->ditherFormat != ma_format_unknown ? "U8 (dithered)"s : "U8"s;  break;
   case ma_format_s16: info.sampleFormat = device->ditherFormat != ma_format_unknown ? "S16 (dithered)"s : "S16"s; break;
   case ma_format_s24: info.sampleFormat = "S24"s; break;
   case ma_format_s32: info.sampleFormat = "S32"s; break;
   case ma_format_f32: info.sampleFormat = "F32"s; break;
   default: info.sampleFormat = "?"s; break;
   }
   if (const SpatialAudioMixer* const mixer = GetSpatialMixer(out); mixer)
   {
      info.spatial = true;
      info.spatialReady = mixer->IsBinauralReady();
   }
   return info;
}

bool AudioPlayer::IsSameDevice(SoundOutTypes a, SoundOutTypes b) const
{
   const auto deviceOf = [this](SoundOutTypes out)
   { return out == SoundOutTypes::SNDOUT_TABLE ? m_playfieldAudioDevice : out == SoundOutTypes::SNDOUT_HAPTIC ? m_hapticAudioDevice : m_backglassAudioDevice; };
   return deviceOf(a) == deviceOf(b);
}

string AudioPlayer::GetDriverName()
{
   const char* const driver = SDL_GetCurrentAudioDriver();
   return driver ? string(driver) : "none"s;
}

unsigned int AudioPlayer::GetSoundSampleRate(const Sound* const sound) const
{
   ma_decoder decoder;
   ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_unknown, 0, 0);
   AddOpusDecoder(decoderConfig);
   if (ma_decoder_init_memory(sound->GetFileRaw(), sound->GetFileSize(), &decoderConfig, &decoder) != MA_SUCCESS)
      return 0;
   const unsigned int sampleRate = decoder.outputSampleRate;
   ma_decoder_uninit(&decoder);
   return sampleRate;
}

void AudioPlayer::ReleaseFinishedStreams()
{
   // Streams closed after their end of stream are kept until played out.
   // Nothing updates the streams regularly, so this is done whenever a stream is opened or closed
   std::erase_if(m_pendingDeleteAudioStreams, [](const AudioStreamID& player) { return player->IsFinished(); });
}

AudioPlayer::AudioStreamID AudioPlayer::OpenAudioStream(const string& name, int frequency, int channels, bool isFloat)
{
   ReleaseFinishedStreams();
   std::unique_ptr<AudioStreamPlayer> audioStream = AudioStreamPlayer::Create(this, frequency, channels, isFloat);
   if (audioStream == nullptr)
      return nullptr;
   AudioStreamID stream = std::move(audioStream);
   stream->SetMainVolume(m_backglassVolume);
   stream->SetName(name);
   m_audioStreams.push_back(stream);
   return stream;
}

bool AudioPlayer::IsOpened(const AudioStreamID& stream) const
{
   auto item = std::ranges::find_if(m_audioStreams, [stream](const std::shared_ptr<AudioStreamPlayer>& player) { return player == stream; });
   return item != m_audioStreams.end();
}

void AudioPlayer::EnqueueStream(const AudioStreamID& stream, uint8_t* buffer, int length) const {
   stream->Enqueue(buffer, length);
}

void AudioPlayer::SetStreamVolume(const AudioStreamID& stream, const float volume) const {
   stream->SetStreamVolume(volume);
}

void AudioPlayer::CloseAudioStream(const AudioStreamID& stream, bool afterEndOfStream)
{
   ReleaseFinishedStreams();
   auto item = std::ranges::find_if(m_audioStreams, [stream](const std::shared_ptr<AudioStreamPlayer>& player) { return player == stream; });
   if (item != m_audioStreams.end())
   {
      // Keep a reference until enqueued data has been played
      if (afterEndOfStream && (*item)->GetQueuedSize() != 0)
      {
         m_pendingDeleteAudioStreams.push_back(*item);
         (*item)->FlushStream();
      }
      m_audioStreams.erase(item);
   }
   else
   {
      PLOGE << "AudioStream not found in AudioPlayer::CloseAudioStream()";
   }
}

bool AudioPlayer::PlayMusic(const std::filesystem::path& filename)
{
   m_music = std::unique_ptr<SoundPlayer>(SoundPlayer::Create(this, filename, true)); // Script music: fires MusicDone
   if (m_music)
   {
      m_music->SetVolume(m_musicVolume);
      m_music->SetMainVolume(m_backglassVolume, m_playfieldVolume, m_hapticVolume);
   }
   return m_music != nullptr;
}

void AudioPlayer::PauseMusic()
{
   if (m_music) m_music->Pause();
}

void AudioPlayer::UnpauseMusic()
{
   if (m_music) m_music->Unpause();
}

float AudioPlayer::GetMusicPosition() const
{
   return m_music ? m_music->GetPosition() : 0.f;
}
   
void AudioPlayer::SetMusicPosition(float seconds)
{
   if (m_music) m_music->SetPosition(seconds);
}

void AudioPlayer::SetMusicVolume(const float volume)
{
   m_musicVolume = volume;
   if (m_music) m_music->SetVolume(volume);
}

bool AudioPlayer::IsMusicPlaying() const
{
   return m_music && m_music->IsPlaying();
}

void AudioPlayer::SetTableDimensions(float width, float height)
{
   m_tableWidth = width;
   m_tableHeight = height;
   // Default listener pose: standing at the lockbar, facing the backglass (overridden by the head tracked pose in VR)
   SetListenerPose(width * 0.5f, height + 350.f, 1000.f, 0.f, 0.f, 0.f);
   // The same pose is kept as the canonical loudness reference for spatial distance attenuation
   SetReferencePose(width * 0.5f, height + 350.f, 1000.f, 0.f, 0.f, 0.f);
}

void AudioPlayer::SetListenerPose(float x, float y, float z, float yaw, float pitch, float roll)
{
   m_listenerPose[0] = x;
   m_listenerPose[1] = y;
   m_listenerPose[2] = z;
   m_listenerPose[3] = yaw;
   m_listenerPose[4] = pitch;
   m_listenerPose[5] = roll;
   if (m_backglassSpatial)
      m_backglassSpatial->GetListener()->SetPose(x, y, z, yaw, pitch, roll);
   if (m_playfieldSpatial)
      m_playfieldSpatial->GetListener()->SetPose(x, y, z, yaw, pitch, roll);
}

void AudioPlayer::SetReferencePose(float x, float y, float z, float yaw, float pitch, float roll)
{
   m_referencePose[0] = x;
   m_referencePose[1] = y;
   m_referencePose[2] = z;
   m_referencePose[3] = yaw;
   m_referencePose[4] = pitch;
   m_referencePose[5] = roll;
   if (m_backglassSpatial)
      m_backglassSpatial->GetReferenceListener()->SetPose(x, y, z, yaw, pitch, roll);
   if (m_playfieldSpatial)
      m_playfieldSpatial->GetReferenceListener()->SetPose(x, y, z, yaw, pitch, roll);
}

void AudioPlayer::SetSpatialMode(const bool backglass, const bool playfield)
{
   // Spatial rendering is only used for VR play, always rendered through the binaural path (stereo to the headset)
   if (backglass && m_backglassEngine && !m_backglassSpatial)
   {
      m_backglassSpatial = std::make_unique<SpatialAudioMixer>(m_backglassEngine.get());
      m_backglassSpatial->GetListener()->SetPose(m_listenerPose[0], m_listenerPose[1], m_listenerPose[2], m_listenerPose[3], m_listenerPose[4], m_listenerPose[5]);
      m_backglassSpatial->GetReferenceListener()->SetPose(m_referencePose[0], m_referencePose[1], m_referencePose[2], m_referencePose[3], m_referencePose[4], m_referencePose[5]);
   }
   else if (!backglass)
   {
      m_backglassSpatial = nullptr;
   }
   if (playfield && m_playfieldEngine && !m_playfieldSpatial)
   {
      m_playfieldSpatial = std::make_unique<SpatialAudioMixer>(m_playfieldEngine.get());
      m_playfieldSpatial->GetListener()->SetPose(m_listenerPose[0], m_listenerPose[1], m_listenerPose[2], m_listenerPose[3], m_listenerPose[4], m_listenerPose[5]);
      m_playfieldSpatial->GetReferenceListener()->SetPose(m_referencePose[0], m_referencePose[1], m_referencePose[2], m_referencePose[3], m_referencePose[4], m_referencePose[5]);
   }
   else if (!playfield)
   {
      m_playfieldSpatial = nullptr;
   }
}

void AudioPlayer::PositionBackglassSource(SpatialAudioSource& source) const
{
   // The 2 backglass speakers emit from the corners of the table opposite the player, ~40cm above the playfield
   static constexpr float kVPUToMeters = static_cast<float>(0.0254 * 1.0625 / 50.);
   static constexpr float kSpeakerZ = 0.40f / kVPUToMeters;
   source.SetPosition(m_tableWidth * 0.5f, 0.f, kSpeakerZ); // Center position for mono sources
   source.SetChannelPositions(0.f, 0.f, kSpeakerZ, m_tableWidth, 0.f, kSpeakerZ);
}

void AudioPlayer::PlaySoundAt(
   Sound* sound, float x, float y, float z, float volumeOffset, const float randomPitch, const int pitch, const int loopcount, const bool useSame, const bool restart, float volumeScale)
{
   PlaySoundInternal(sound, (dequantizeSignedPercent(sound->GetVolume()) + volumeOffset) * volumeScale, randomPitch, pitch, 0.f, 0.f, loopcount, useSame, restart, true,
      m_mirrored ? m_tableWidth - x : x, y, z);
}

void AudioPlayer::PlaySound(Sound* sound, float volumeOffset, const float randomPitch, const int pitch, float panOffset, float frontRearFadeOffset, const int loopcount, const bool useSame,
   const bool restart, float volumeScale)
{
   float pan = dequantizeSignedPercent(sound->GetPan()) + panOffset;
   PlaySoundInternal(sound, (dequantizeSignedPercent(sound->GetVolume()) + volumeOffset) * volumeScale, randomPitch, pitch, m_mirrored ? -pan : pan,
      dequantizeSignedPercent(sound->GetFrontRearFade()) + frontRearFadeOffset, loopcount, useSame, restart, false, 0.f, 0.f, 0.f);
}

void AudioPlayer::PlaySoundInternal(Sound* sound, float volume, const float randomPitch, const int pitch, float pan, float frontRearFade, const int loopcount, const bool useSame,
   const bool restart, bool hasPos, float posX, float posY, float posZ)
{
   vector<std::unique_ptr<SoundPlayer>>& players = m_soundPlayers[sound];
   const SoundOutTypes target = sound->GetOutputTarget();

   // Drop players created for a former output target (changed in the sound editor) or bound to a
   // previous version of the file data (re-encoded/re-imported since the player was created: its
   // decoder references the Sound's buffer in place, which the replacement freed), while keeping
   // the haptic mirror of playfield sounds
   std::erase_if(players,
      [sound, target](const auto& soundPlayer)
      {
         const SoundOutTypes playerTarget = soundPlayer->GetOutputTarget();
         return soundPlayer->GetDataVersion() != sound->GetDataVersion()
            || (playerTarget != target && !(target == SoundOutTypes::SNDOUT_TABLE && playerTarget == SoundOutTypes::SNDOUT_HAPTIC));
      });

   // Sounds can overlap themselves: simultaneous playbacks use distinct players, unless 'usesame' requests reusing one.
   // Infinite loops are single-voice for every format, as overlapping copies would never end.
   // 'restart' only applies to a reused player: if true it is played again from the start, if false its settings are applied without restarting it.
   const bool reusePlayer = useSame || loopcount < 0;

   const auto acquirePlayer = [&](const SoundOutTypes playerTarget) -> SoundPlayer*
   {
      for (const auto& soundPlayer : players)
         if (soundPlayer->GetOutputTarget() == playerTarget && (reusePlayer || soundPlayer->IsAvailableForReuse()))
         {
            if (reusePlayer && restart)
               soundPlayer->Stop();
            return soundPlayer.get();
         }
      SoundPlayer* player = SoundPlayer::Create(this, sound, playerTarget);
      if (player == nullptr)
         return nullptr;
      player->SetMainVolume(m_backglassVolume, m_playfieldVolume, m_hapticVolume);
      players.push_back(std::unique_ptr<SoundPlayer>(player));
      return player;
   };

   if (SoundPlayer* const player = acquirePlayer(target))
      player->Play(volume, randomPitch, pitch, pan, frontRearFade, loopcount, hasPos, posX, posY, posZ);

   // Mirror playfield sounds to the optional haptic audio output
   if (target == SoundOutTypes::SNDOUT_TABLE && m_hapticEngine)
      if (SoundPlayer* const player = acquirePlayer(SoundOutTypes::SNDOUT_HAPTIC))
         player->Play(volume, randomPitch, pitch, pan, frontRearFade, loopcount, hasPos, posX, posY, posZ);
}

void AudioPlayer::StopSound(Sound* sound)
{
   const auto it = m_soundPlayers.find(sound);
   if (it == m_soundPlayers.end())
      return;
   for (const auto& player : it->second)
      player->Stop();
}

void AudioPlayer::ReleaseSound(const Sound* sound)
{
   m_soundPlayers.erase(const_cast<Sound*>(sound)); // Player destructors stop the sound and wait for the audio thread
}

void AudioPlayer::ReleaseAllSounds() { m_soundPlayers.clear(); }

bool AudioPlayer::IsSoundPlaying(const Sound* sound) const
{
   const auto it = m_soundPlayers.find(const_cast<Sound*>(sound));
   return it != m_soundPlayers.end() && std::ranges::any_of(it->second, [](const auto& player) { return player->IsPlaying(); });
}

size_t AudioPlayer::GetSoundPlayerCount(const Sound* sound, const SoundOutTypes target) const
{
   const auto it = m_soundPlayers.find(const_cast<Sound*>(sound));
   if (it == m_soundPlayers.end())
      return 0;
   size_t count = 0;
   for (const auto& player : it->second)
      if (player->GetOutputTarget() == target)
         ++count;
   return count;
}

size_t AudioPlayer::GetPlayingSoundPlayerCount(const Sound* sound, const SoundOutTypes target) const
{
   const auto it = m_soundPlayers.find(const_cast<Sound*>(sound));
   if (it == m_soundPlayers.end())
      return 0;
   size_t count = 0;
   for (const auto& player : it->second)
      if (player->GetOutputTarget() == target && player->IsPlaying())
         ++count;
   return count;
}

SoundSpec AudioPlayer::GetSoundInformations(const Sound* const sound) const
{
   SoundSpec specs {};
   ma_decoder decoder;
   ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_unknown, 0, 0);
   AddOpusDecoder(decoderConfig);
   if (ma_decoder_init_memory(sound->GetFileRaw(), sound->GetFileSize(), &decoderConfig, &decoder) != MA_SUCCESS)
      return specs;
   specs.nChannels = decoder.outputChannels;
   specs.sampleFrequency = decoder.outputSampleRate;
   specs.isOpus = IsOpusBackend(decoder);

   ma_engine* const engine = GetEngine(sound->GetOutputTarget()) ? GetEngine(sound->GetOutputTarget()) : (m_backglassEngine ? m_backglassEngine.get() : m_playfieldEngine.get());
   if (engine == nullptr)
   {
      ma_decoder_uninit(&decoder);
      return specs;
   }

   ma_sound maSound;
   ma_sound_config config = ma_sound_config_init_2(engine);
   config.pDataSource = &decoder;
   if (ma_sound_init_ex(engine, &config, &maSound))
      return specs;
   float length;
   ma_sound_get_length_in_seconds(&maSound, &length);
   specs.lengthInSeconds = length;
   ma_sound_uninit(&maSound);

   ma_decoder_uninit(&decoder);
   return specs;
}

vector<AudioPlayer::AudioDevice> AudioPlayer::EnumerateAudioDevices()
{
   if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
      PLOGE << "SDL Init Audio failed: " << SDL_GetError();
      return vector<AudioDevice>();
   }
   int count;
   auto pAudioList = SDL_GetAudioPlaybackDevices(&count);
   vector<AudioDevice> audioDevices;
   for (int i = 0; i < count; ++i)
   {
      SDL_AudioSpec spec;
      SDL_GetAudioDeviceFormat(pAudioList[i], &spec, nullptr);
      const AudioDevice audioDevice = { SDL_GetAudioDeviceName(pAudioList[i]), static_cast<unsigned int>(spec.channels) };
      audioDevices.push_back(audioDevice);
   }
   SDL_QuitSubSystem(SDL_INIT_AUDIO);
   return audioDevices;
}

}
