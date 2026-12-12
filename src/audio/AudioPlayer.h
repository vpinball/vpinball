// license:GPLv3+

#pragma once

#include "core/Settings.h"
#include "parts/Sound.h"
#include "audio/SpatialAudio.h"

#include <SDL3/SDL_audio.h>

struct ma_engine;
struct ma_context;
struct ma_device_ex;

namespace VPX
{

// Playfield sound playback mode
// =============================
// This option select how the playfield table sounds are rendered. While default backglass audio and streamed audio (VPinMAME, 
// AltSound, PuP, FlexDMD, ...) always plays from the front channels of the selected audio device (which may be a
// different device or not)
enum SoundConfigTypes : int
{
   // 2CH: Render playfield sounds as 2 channels to the front channel of the selected audio device (which should be a different
   // one than the audio device playing backglass audio)
   SNDCFG_SND3D2CH = 0,

   // ALLREAR: Render playfield sounds as 2 channels to the rear channel of the audio card
   // This can replace the need to use two sound cards to move table audio inside the cab.
   SNDCFG_SND3DALLREAR = 1,

   // FRONTISREAR: Render playfield sounds as up to 6 channels to the front/side/rear channels of the audio card (depending
   // on the audio card type), with the rear channels near the front of the cab (where the player stands).
   // Table effects are mapped such that the front of the cab is the rear surround channels. If you were to play
   // VPX in a home theater system with the TV in front of you, this would produce an appropriate result with the ball coming
   // from the rear channels as it gets closer to you.
   SNDCFG_SND3DFRONTISREAR = 2,

   // FRONTISFRONT: Render playfield sounds as up to 6 channels to the front/side/rear channels of the audio card (depending
   // on the audio card type), with the front channels near the front of the cab (where the player stands).
   // Recommended mapping for a dedicated sound card attached to the playfield. Front channel maps to the front
   // of the cab. We "flip" the rear to the standard 2 channels, so older versions of VP still play sounds on the front most
   // channels of the cab. This mapping could also be used to place 6 channels on the playfield.
   SNDCFG_SND3DFRONTISFRONT = 3,

   // 6CH: Render playfield sounds to 4 channels: side (back of the cab) & rear (front of the cab) channels of the audio
   // card, leaving the front channels for backglass audio (similar to SNDCFG_SND3DFRONTISFRONT but leaving front channels empty)
   // Rear of playfield shifted to the sides, and front of playfield shifted to the far rear. Leaves front channels open
   // for default backglass and VPinMAME.
   SNDCFG_SND3D6CH = 4,

   // SSF: Same as 6CH but with a different sound horizontal panning and vertical fading are enhanced for a more realistic experience.
   SNDCFG_SND3DSSF = 5,

   // FRONTRIGHT: Render playfield sounds to the front right channel only. Combined with the backglass
   // output mode on the front left channel, both outputs can share a single stereo audio device.
   SNDCFG_SND3DFRONTRIGHT = 6
};

// Backglass sound playback mode
// =============================
// This option selects how backglass audio (music and audio streamed by plugins like VPinMAME,
// AltSound, PuP, FlexDMD, ..., as well as backglass sounds) is routed to the channels of the
// backglass audio device.
enum BackglassConfigTypes : int
{
   // 2CH: Render backglass audio to the 2 front channels
   SNDCFG_BG2CH = 0,

   // FRONTLEFT: Downmix backglass audio to the front left channel only. Combined with a playfield
   // output mode on the front right channel, both outputs can share a single stereo audio device.
   SNDCFG_BGFRONTLEFT = 1
};

struct SoundSpec
{
   float lengthInSeconds;
   unsigned int sampleFrequency;
   unsigned int nChannels;
   bool isOpus; // The file is decoded by the Opus backend (Ogg Opus)
};

// Audio playback system, supporting:
// - Multiple streamed backglass audio (for PinMAME, PUP, AltSound, etc.)
// - A (single) backglass music
// - Multiple sound effects (backglass audio or playfield sounds) with dynamic effects (SSF, panning, ...)
class AudioPlayer
{
public:
   explicit AudioPlayer(const string& backglassDevice, const string& playfieldDevice, SoundConfigTypes playfieldSoundMode, BackglassConfigTypes backglassSoundMode,
      const string& hapticDevice, SoundConfigTypes hapticSoundMode);
   ~AudioPlayer();

   void SetMainVolume(float backglassVolume, float playfieldVolume, float hapticVolume); // Overall gain, directly applied to all sounds, including the ones being played
   void SetMirrored(bool mirrored) { m_mirrored = mirrored; } // Whether the table is mirrored, affects sound panning

   // Audio stream, rendered through the backglass engine (spatially positioned in VR), applying backglass global volume
   using AudioStreamID = std::shared_ptr<class AudioStreamPlayer>; // opaque pointer as objects are always owned by AudioPlayer without any public API
   AudioStreamID OpenAudioStream(const string& name, int frequency, int channels, bool isFloat);
   // Sample rate of the engine the audio streams are played on (0 if unknown): a stream at this rate is not resampled (Thread safe)
   unsigned int GetStreamOutputSampleRate() const;
   bool IsOpened(const AudioStreamID& stream) const;
   void EnqueueStream(const AudioStreamID& stream, uint8_t* buffer, int length) const;
   void SetStreamVolume(const AudioStreamID& stream, const float volume) const;
   void CloseAudioStream(const AudioStreamID& stream, bool afterEndOfStream);

   // Music streamed from a file to audio device, respecting channel assignment, applying backglass global volume
   bool PlayMusic(const std::filesystem::path& filename);
   void PauseMusic();
   void UnpauseMusic();
   float GetMusicPosition() const;
   void SetMusicPosition(float seconds);
   void SetMusicVolume(float volume);
   bool IsMusicPlaying() const;

   // Sound, played from memory buffer to backglass or playfield device, applying 3D mode setup
   // volumeScale is a per-table gain applied on top of the per-sound and script volumes (table's TableSoundVolume property)
   void PlaySound(Sound* sound, float volume, const float randompitch, const int pitch, float pan, float front_rear_fade, const int loopcount, const bool usesame, const bool restart,
      float volumeScale = 1.f);
   // Positional variant: x/y in table units, z = height above the playfield surface
   void PlaySoundAt(Sound* sound, float x, float y, float z, float volumeOffset, const float randompitch, const int pitch, const int loopcount, const bool usesame, const bool restart,
      float volumeScale = 1.f);

   // Spatial audio: positions sounds in 3D and binauralizes them for headphone rendering.
   // Intended for VR play (head tracked listener pose through SetListenerPose).
   void SetTableDimensions(float width, float height); // in table units, used for the default listener pose and legacy pan/fade to position mapping
   void SetListenerPose(float x, float y, float z, float yaw, float pitch, float roll); // head tracked pose (VR), drives both spatialization and distance attenuation
   void SetSpatialMode(bool backglass, bool playfield); // enable/disable spatial rendering per output
   bool IsSpatialAudioEnabled(SoundOutTypes out) const { return GetSpatialMixer(out) != nullptr; }
   SpatialAudioMixer* GetSpatialMixer(SoundOutTypes out) const
   {
      return out == SoundOutTypes::SNDOUT_TABLE ? m_playfieldSpatial.get() : out == SoundOutTypes::SNDOUT_BACKGLASS ? m_backglassSpatial.get() : nullptr;
   }
   // Positions a backglass spatial source on the 2 backglass speakers: at the
   // corners of the table opposite the player, ~40cm above the playfield
   void PositionBackglassSource(SpatialAudioSource& source) const;
   float GetTableWidth() const { return m_tableWidth; }
   float GetTableHeight() const { return m_tableHeight; }
   void StopSound(Sound* sound);
   // Destroys the players of 'sound' (stopping them). They decode its file data in place: call before replacing it or deleting the sound
   void ReleaseSound(const Sound* sound);
   void ReleaseAllSounds();
   bool IsSoundPlaying(const Sound* sound) const;
   size_t GetSoundPlayerCount(const Sound* sound, SoundOutTypes target) const;
   size_t GetPlayingSoundPlayerCount(const Sound* sound, SoundOutTypes target) const;
   SoundSpec GetSoundInformations(const Sound* const sound) const;

   string GetBackglassDeviceName() const { const char * name = SDL_GetAudioDeviceName(m_backglassAudioDevice); return name ? string(name) : "Error"s; }
   string GetPlayfieldDeviceName() const { const char * name = SDL_GetAudioDeviceName(m_playfieldAudioDevice); return name ? string(name) : "Error"s; }
   string GetHapticDeviceName() const
   {
      if (m_hapticEngine == nullptr)
         return ""s;
      const char* name = SDL_GetAudioDeviceName(m_hapticAudioDevice);
      return name ? string(name) : ""s;
   }
   bool IsHapticEnabled() const { return m_hapticEngine != nullptr; }
   SoundConfigTypes GetSoundMode3D() const { return m_soundMode3D; }
   SoundConfigTypes GetSoundMode3D(SoundOutTypes out) const { return out == SoundOutTypes::SNDOUT_HAPTIC ? m_hapticMode : m_soundMode3D; }
   SoundConfigTypes GetHapticMode() const { return m_hapticMode; }
   BackglassConfigTypes GetBackglassMode() const { return m_backglassMode; }

   // State of an output as opened, for diagnostics
   struct OutputInfo
   {
      bool opened = false;           // The device and its engine were initialized
      string deviceName;
      unsigned int sampleRate = 0;   // Device format as opened (the engine mixes at this rate)
      unsigned int channels = 0;
      string sampleFormat;
      unsigned int periodFrames = 0; // Device period, an approximation of the output buffering
      bool spatial = false;          // Spatial (binaural) rendering enabled
      bool spatialReady = false;     // The binaural renderer was configured (its HRTF loaded): spatial audio is silent otherwise
   };
   OutputInfo GetOutputInfo(SoundOutTypes out) const;
   bool IsSameDevice(SoundOutTypes a, SoundOutTypes b) const; // Both outputs use the same selected device
   static string GetDriverName();                             // SDL audio driver in use (wasapi, pulseaudio, coreaudio, ...)
   unsigned int GetSoundSampleRate(const Sound* sound) const; // Sample rate of the sound's file, from its header (0 if it cannot be decoded)

   struct AudioDevice
   {
      string name;
      unsigned int channels;
   };
   // initializes the SDL audio subsystem and retrieves a list of available audio playback devices.
   static vector<AudioDevice> EnumerateAudioDevices();

   ma_engine* GetEngine(SoundOutTypes out) const
   {
      return out == SoundOutTypes::SNDOUT_TABLE ? m_playfieldEngine.get() : out == SoundOutTypes::SNDOUT_HAPTIC ? m_hapticEngine.get() : m_backglassEngine.get();
   }

private:
   void PlaySoundInternal(Sound* sound, float volume, const float randompitch, const int pitch, float pan, float front_rear_fade, const int loopcount, const bool usesame, const bool restart,
      bool hasPos, float posX, float posY, float posZ);
   void SetReferencePose(float x, float y, float z, float yaw, float pitch, float roll); // canonical listener pose used as the distance attenuation reference
   void ReleaseFinishedStreams();

   float m_playfieldVolume = 1.f;
   float m_backglassVolume = 1.f;
   float m_hapticVolume = 1.f;
   float m_musicVolume = 1.f;
   bool m_mirrored = false;

   float m_tableWidth = 950.f;
   float m_tableHeight = 2100.f;
   float m_listenerPose[6] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
   float m_referencePose[6] = { 475.f, 2450.f, 1000.f, 0.f, 0.f, 0.f }; // canonical pose matching the default table dimensions
   std::unique_ptr<SpatialAudioMixer> m_backglassSpatial;
   std::unique_ptr<SpatialAudioMixer> m_playfieldSpatial;

   int m_playfieldAudioDevice = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
   int m_backglassAudioDevice = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
   int m_hapticAudioDevice = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
   const SoundConfigTypes m_soundMode3D;
   const BackglassConfigTypes m_backglassMode;
   const SoundConfigTypes m_hapticMode;

   mutable ankerl::unordered_dense::map<Sound*, vector<std::unique_ptr<class SoundPlayer>>> m_soundPlayers;

   vector<AudioStreamID> m_audioStreams;
   vector<AudioStreamID> m_pendingDeleteAudioStreams;

   std::unique_ptr<class SoundPlayer> m_music;

   std::unique_ptr<ma_context> m_maContext;
   std::unique_ptr<ma_device_ex> m_backglassDevice;
   std::unique_ptr<ma_engine> m_backglassEngine;
   std::unique_ptr<ma_device_ex> m_playfieldDevice;
   std::unique_ptr<ma_engine> m_playfieldEngine;
   std::unique_ptr<ma_device_ex> m_hapticDevice;
   std::unique_ptr<ma_engine> m_hapticEngine;
};

}
