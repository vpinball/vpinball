// license:GPLv3+

#pragma once

#include "AudioPlayer.h"
#include "ThreadPool.h"

#include <atomic>

struct ma_decoder;
struct ma_sound;
struct vpx_node;

namespace VPX
{
class SpatialAudioSource;
}

namespace VPX
{

// Play a sound load from a Sound object, either untouched to backglass, or applying playfield channel setup with adjusted pitch and volume control.
class SoundPlayer
{
public:
   static SoundPlayer* Create(const AudioPlayer* audioPlayer, Sound* sound, SoundOutTypes target);
   // scriptEvents: fire MusicDone when the file ends (script music, not frontend medias)
   static SoundPlayer* Create(const AudioPlayer* audioPlayer, const std::filesystem::path& filename, bool scriptEvents);
   ~SoundPlayer();

   // Plays the sound. Position is either given explicitly (hasPos, table units, z above the playfield)
   // or derived from the legacy pan/frontRearFade parameters.
   void Play(float volume, const float randompitch, const int pitch, float pan, float frontRearFade, const int loopcount, bool hasPos, float posX, float posY, float posZ);
   void Pause();
   void Unpause();
   void Stop();

   float GetPosition() const;
   void SetPosition(float pos);

   bool IsPlaying() const; // Thread safe, false until initialized
   // True once initialization has completed (successfully or not), with no playback active or queued
   bool IsAvailableForReuse() const;
   void SetLooping(bool loop); // Endless gapless loop (no end event while looping)

   void SetMainVolume(float backglassVolume, float playfieldVolume, float hapticVolume);
   void SetVolume(float volume);

   SoundOutTypes GetOutputTarget() const { return m_outputTarget; }

   // Version of the Sound file data this player's decoder is bound to (decoders reference the
   // Sound's buffer in place, without copying). Used to discard players made stale by the file
   // data being replaced after the player was created.
   unsigned int GetDataVersion() const { return m_dataVersion; }

private:
   SoundPlayer(const AudioPlayer* audioPlayer, Sound* sound, SoundOutTypes target);
   SoundPlayer(const AudioPlayer* audioPlayer, const std::filesystem::path& filename, bool scriptEvents);

   const class AudioPlayer* const m_audioPlayer;
   const SoundOutTypes m_outputTarget;
   const unsigned int m_dataVersion;

   float m_monoCompensation = 1.f;
   float m_soundVolume = 1.f;
   float m_mainVolume = 1.f;
   int m_loopCount = 0;

   void ApplyVolume();
   void UpdateDoppler(float x, float y, float z);

   std::unique_ptr<ma_decoder> m_decoder;
   uint32_t m_sourceSampleRate = 0;          // Sample rate of the file decoded by m_decoder (which outputs the engine rate), 0 without m_decoder
   std::unique_ptr<ma_sound> m_sound;        // Created and initialized on the command thread
   std::atomic<bool> m_soundReady { false }; // Set once m_sound is initialized: guards its reads from other threads
   std::atomic<bool> m_initializationDone { false }; // Set when the initialization command finishes, successfully or not
   std::atomic<int> m_pendingPlays { 0 };    // Play commands queued but not yet run
   std::unique_ptr<SpatialAudioSource> m_spatialSource;
   std::unique_ptr<vpx_node> m_vpxMixNode;   // Legacy channel mixing node, used when spatial audio is disabled

   // Doppler effect, estimated from successive position updates
   float m_pitchFactor = 1.f;
   float m_dopplerFactor = 1.f;
   float m_lastDistance = 0.f;
   bool m_hasLastDistance = false;
   uint64_t m_lastPosTimeNs = 0;

   // Shared with the loop-restart task enqueued by OnSoundEnd on the audio thread, so a task
   // dispatched around destruction never calls ma_sound_start on an uninitialized/freed sound
   const std::shared_ptr<std::atomic<bool>> m_alive = std::make_shared<std::atomic<bool>>(true);
   // A table keeps a player for each of its sounds played (and for each copy playing at once) until it
   // ends, so all players dispatch to one shared worker thread which runs their commands in order.
   // Each player holds a reference so the pool outlives the destructor's command barrier
   static std::shared_ptr<progschj::ThreadPool> SharedCommandQueue();
   const std::shared_ptr<progschj::ThreadPool> m_commandQueue = SharedCommandQueue();

   const string m_callbackId;
   const bool m_scriptEvents = true; // Fire MusicDone/SoundDone table script events when the sound ends
   static void OnSoundEnd(void* pUserData, ma_sound* pSound);
};

}
