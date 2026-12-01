// license:GPLv3+

#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "plugins/VPXPlugin.h"

class CaptureSpec
{
public:
   enum class Mode
   {
      Still,
      Video
   };

   enum class VideoOutput
   {
      QoiSequence,
      F4v
   };

   enum class DisplayId
   {
      Playfield,
      Backglass,
      ScoreView,
      Topper
   };

   struct VideoSettings
   {
      int fps = 30;
      int maxFrames = 900;
      bool trimToLoop = true;
      VideoOutput output = VideoOutput::QoiSequence;
      int crf = 20;
      string preset = "medium"s;
   };

   struct Display
   {
      DisplayId id = DisplayId::Playfield;
      int width = 0;
      int height = 0;
      std::filesystem::path file;
      std::filesystem::path sequencePrefix;
   };

   int version = 1;
   std::filesystem::path table;
   Mode mode = Mode::Video;
   bool hide = false;
   bool progressEvents = false;
   int startupWaitSeconds = 30;
   string playfieldViewMode;
   std::filesystem::path workDir;
   VideoSettings video;
   vector<Display> displays;

   static CaptureSpec CreateLegacy(const std::filesystem::path& table, int frames, int fps, bool trimToLoop);
   static CaptureSpec Load(const std::filesystem::path& filename);
   void Save(const std::filesystem::path& filename) const;
   bool Validate(string& error) const;

   // Platforms with a single application surface cannot create ancillary output windows: capture them offscreen instead
   static bool UseOffscreenOutputs();

   static string GetDisplayId(DisplayId id);
   static bool TryParseDisplayId(const string& value, DisplayId& id);
   static VPXWindowId GetWindowId(DisplayId id);
};
