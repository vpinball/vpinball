// license:GPLv3+

#pragma once

#include "pole/pole.h"


class InMemStream;

namespace VPX
{

enum SoundOutTypes : char
{
   // Playfield sounds, rendered according to the sound config type
   SNDOUT_TABLE = 0,

   // Backglass audio, rendered to the front channels of the backglass audio device
   SNDOUT_BACKGLASS = 1,

   // Runtime only: mirror of playfield sounds to the optional haptic audio device.
   // Never assigned through SetOutputTarget (and so never serialized): the haptic
   // mirror is created internally by the audio player for SNDOUT_TABLE sounds.
   SNDOUT_HAPTIC = 2
};

class Sound final
{
public:
   static Sound* CreateFromFile(const std::filesystem::path& filename);
   static Sound* CreateFromStream(POLE::Stream& stream, const int LoadFileVersion);

   Sound(string name, std::filesystem::path path, vector<uint8_t> data)
      : m_name(std::move(name))
      , m_path(std::move(path))
      , m_data(std::move(data))
   {
   }

   const string& GetName() const { return m_name; }
   void SetName(const string& name) { m_name = name; }
   const std::filesystem::path& GetImportPath() const { return m_path; }
   void SetImportPath(const std::filesystem::path& path) { m_path = path; }
   size_t GetFileSize() const { return m_data.size(); }
   const uint8_t* GetFileRaw() const { return m_data.data(); }
   void SetFromFileData(const std::filesystem::path& filename, vector<uint8_t> filedata);

   // Incremented each time the file data is replaced. The audio player uses it to drop
   // cached players whose decoder still references a previously owned (now freed) buffer.
   unsigned int GetDataVersion() const { return m_dataVersion; }

   bool SaveToFile(const std::filesystem::path& filename) const;
   void SaveToStream(InMemStream* pstm) const;

   // What type of sound? table or backglass?  Used to route sound to the right device or channel. set by pintable
   SoundOutTypes GetOutputTarget() const { return m_outputTarget; }
   void SetOutputTarget(SoundOutTypes target)
   {
      assert(target == SoundOutTypes::SNDOUT_TABLE || target == SoundOutTypes::SNDOUT_BACKGLASS);
      m_outputTarget = target;
   }

   // -100..100
   int GetVolume() const { return m_volume; }
   void SetVolume(const int volume) { m_volume = volume; }

   // -100..100
   int GetPan() const { return m_pan; }
   void SetPan(const int pan) { m_pan = pan; }

   // -100..100
   int GetFrontRearFade() const { return m_frontRearFade; }
   void SetFrontRearFade(const int front_rear_fade) { m_frontRearFade = front_rear_fade; }

private:
   static bool isWav(const std::filesystem::path& path)
   {
      const string extension = lowerCase(PathToUTF8(path.extension()));
      return extension.empty() || extension == ".wav";
   }

   string m_name;
   std::filesystem::path m_path; // Original file import path
   vector<uint8_t> m_data; // Undecoded data from original file
   unsigned int m_dataVersion = 0;
   int m_volume = 0;
   int m_pan = 0;
   int m_frontRearFade = 0;
   SoundOutTypes m_outputTarget = SoundOutTypes::SNDOUT_TABLE;
};

}
