// license:GPLv3+

#include "core/stdafx.h"
#include "CaptureSpec.h"

#include "parts/pintable.h"

#include <fstream>
#include <set>
#include <nlohmann/json.hpp>

using nlohmann::ordered_json;

namespace
{

string GetString(const ordered_json& object, const char* key, const string& fallback = ""s)
{
   const auto it = object.find(key);
   return it != object.end() && it->is_string() ? it->get<string>() : fallback;
}

int GetInt(const ordered_json& object, const char* key, int fallback = 0)
{
   const auto it = object.find(key);
   return it != object.end() && it->is_number_integer() ? it->get<int>() : fallback;
}

bool GetBool(const ordered_json& object, const char* key, bool fallback = false)
{
   const auto it = object.find(key);
   return it != object.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

std::filesystem::path GetPath(const ordered_json& object, const char* key) { return PathFromUTF8(GetString(object, key)); }

std::filesystem::path ResolvePath(const std::filesystem::path& baseDir, std::filesystem::path path)
{
   if (!path.empty() && path.is_relative())
      path = baseDir / path;
   return path.lexically_normal();
}

bool IsX264Preset(const string& preset)
{
   static constexpr const char* presets[] = { "ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow", "slower", "veryslow" };
   for (const char* value : presets)
      if (preset == value)
         return true;
   return false;
}

} // namespace

CaptureSpec CaptureSpec::CreateLegacy(const std::filesystem::path& table, int frames, int fps, bool trimToLoop)
{
   CaptureSpec spec;
   spec.table = table;
   spec.mode = Mode::Video;
   spec.hide = false;
   spec.progressEvents = false;
   spec.skipEmptyAncillaryDisplays = false;
   spec.startupWaitSeconds = 30;
   spec.video.fps = fps;
   spec.video.maxFrames = frames;
   spec.video.trimToLoop = trimToLoop;
   spec.video.output = VideoOutput::QoiSequence;

   const std::filesystem::path captureDir = table.parent_path() / "Capture"s;
   Display playfield;
   playfield.id = DisplayId::Playfield;
   playfield.sequencePrefix = captureDir / "VPX_Capture_Playfield_"s;
   spec.displays.push_back(playfield);

   Display backglass;
   backglass.id = DisplayId::Backglass;
   backglass.sequencePrefix = captureDir / "VPX_Capture_Backglass_"s;
   backglass.width = -1;
   backglass.height = -1;
   spec.displays.push_back(backglass);
   return spec;
}

void CaptureSpec::ApplyToTable(PinTable* table) const
{
   Settings& tableSettings = table->GetSettings();
   bool enabledOutput[4] = { false, false, false, false };
   for (const CaptureSpec::Display& display : displays)
   {
      const int output = static_cast<int>(GetWindowId(display.id));
      enabledOutput[output] = true;
      if (display.width > 0 && display.height > 0)
      {
         tableSettings.SetWindow_Width(output, display.width, true);
         tableSettings.SetWindow_Height(output, display.height, true);
      }
   }
   for (int output = VPXWindowId::VPXWINDOW_Backglass; output <= VPXWindowId::VPXWINDOW_Topper; output++)
      tableSettings.SetWindow_Mode(output, enabledOutput[output] ? VPX::RenderOutput::OM_CAPTURE : VPX::RenderOutput::OM_DISABLED, true);

   tableSettings.SetPlayer_Stereo3D(STEREO_OFF, true);
   tableSettings.SetPlayer_SyncMode(static_cast<int>(VideoSyncMode::VSM_NONE), true);
   tableSettings.SetPlayer_MaxFramerate(0.f, true);
   tableSettings.SetPlayer_MusicVolume(0, true);
   tableSettings.SetPlayer_SoundVolume(0, true);
   tableSettings.SetPlayer_HapticVolume(0, true);

   ViewSetupID viewOverride = ViewSetupID::Count;
   if (playfieldViewMode == "desktop"s)
      viewOverride = ViewSetupID::Desktop;
   else if (playfieldViewMode == "cabinet"s)
      viewOverride = ViewSetupID::Cabinet;
   else if (playfieldViewMode == "fullSingleScreen"s || playfieldViewMode == "fss"s)
      viewOverride = ViewSetupID::FullSingleScreen;
   else
   {
      tableSettings.ResetPlayer_BGSet();
      if (!playfieldViewMode.empty() && playfieldViewMode != "default"s && playfieldViewMode != "system"s)
      {
         PLOGW << "Unknown capture playfield view mode '" << playfieldViewMode << "', using the system play mode";
      }
   }
   table->SetViewSetupOverride(viewOverride);
}

CaptureSpec CaptureSpec::Load(const std::filesystem::path& filename)
{
   std::ifstream input(filename, std::ios::binary);
   if (!input.is_open())
      throw std::runtime_error("Unable to open capture specification '"s + PathToUTF8(filename) + '\'');
   std::stringstream buffer;
   buffer << input.rdbuf();
   const ordered_json doc = ordered_json::parse(buffer.str(), nullptr, true, true);

   CaptureSpec spec;
   const std::filesystem::path baseDir = filename.parent_path();
   spec.version = GetInt(doc, "version", 1);
   spec.table = ResolvePath(baseDir, GetPath(doc, "table"));

   const string mode = GetString(doc, "mode", "video");
   if (mode == "still"s)
      spec.mode = Mode::Still;
   else if (mode == "video"s)
      spec.mode = Mode::Video;
   else
      throw std::runtime_error("Invalid capture mode '"s + mode + '\'');

   spec.hide = GetBool(doc, "hide", false);
   spec.progressEvents = GetBool(doc, "progressEvents", false);
   spec.skipEmptyAncillaryDisplays = GetBool(doc, "skipEmptyAncillaryDisplays", false);
   spec.startupWaitSeconds = GetInt(doc, "startupWaitSeconds", 30);
   spec.playfieldViewMode = GetString(doc, "playfieldViewMode");
   spec.workDir = ResolvePath(baseDir, GetPath(doc, "workDir"));

   if (const auto videoIt = doc.find("video"); videoIt != doc.end() && videoIt->is_object())
   {
      spec.video.fps = GetInt(*videoIt, "fps", spec.video.fps);
      spec.video.maxFrames = GetInt(*videoIt, "maxFrames", spec.video.maxFrames);
      spec.video.trimToLoop = GetBool(*videoIt, "trimToLoop", spec.video.trimToLoop);
      const string output = GetString(*videoIt, "output", "qoi-sequence");
      if (output == "qoi-sequence"s)
         spec.video.output = VideoOutput::QoiSequence;
      else if (output == "f4v"s)
         spec.video.output = VideoOutput::F4v;
      else
         throw std::runtime_error("Invalid video output '"s + output + '\'');
      spec.video.crf = GetInt(*videoIt, "crf", spec.video.crf);
      spec.video.preset = GetString(*videoIt, "preset", spec.video.preset);
   }

   if (const auto displaysIt = doc.find("displays"); displaysIt != doc.end() && displaysIt->is_array())
   {
      for (const auto& displayJson : *displaysIt)
      {
         if (!displayJson.is_object())
            throw std::runtime_error("Invalid display entry in capture specification"s);
         Display display;
         const string id = GetString(displayJson, "id");
         if (!TryParseDisplayId(id, display.id))
            throw std::runtime_error("Invalid capture display '"s + id + '\'');
         display.width = GetInt(displayJson, "width");
         display.height = GetInt(displayJson, "height");
         display.file = ResolvePath(baseDir, GetPath(displayJson, "file"));
         display.sequencePrefix = ResolvePath(baseDir, GetPath(displayJson, "sequencePrefix"));
         spec.displays.push_back(display);
      }
   }

   string error;
   if (!spec.Validate(error))
      throw std::runtime_error(error);
   return spec;
}

void CaptureSpec::Save(const std::filesystem::path& filename) const
{
   ordered_json doc;
   doc["version"] = version;
   doc["table"] = PathToUTF8(table);
   doc["mode"] = mode == Mode::Still ? "still"s : "video"s;
   doc["hide"] = hide;
   doc["progressEvents"] = progressEvents;
   doc["skipEmptyAncillaryDisplays"] = skipEmptyAncillaryDisplays;
   doc["startupWaitSeconds"] = startupWaitSeconds;
   if (!playfieldViewMode.empty())
      doc["playfieldViewMode"] = playfieldViewMode;
   if (!workDir.empty())
      doc["workDir"] = PathToUTF8(workDir);

   ordered_json videoJson;
   videoJson["fps"] = video.fps;
   videoJson["maxFrames"] = video.maxFrames;
   videoJson["trimToLoop"] = video.trimToLoop;
   videoJson["output"] = video.output == VideoOutput::F4v ? "f4v"s : "qoi-sequence"s;
   videoJson["crf"] = video.crf;
   videoJson["preset"] = video.preset;
   doc["video"] = videoJson;

   ordered_json displaysJson = ordered_json::array();
   for (const Display& display : displays)
   {
      ordered_json displayJson;
      displayJson["id"] = GetDisplayId(display.id);
      displayJson["width"] = display.width;
      displayJson["height"] = display.height;
      if (!display.file.empty())
         displayJson["file"] = PathToUTF8(display.file);
      if (!display.sequencePrefix.empty())
         displayJson["sequencePrefix"] = PathToUTF8(display.sequencePrefix);
      displaysJson.push_back(displayJson);
   }
   doc["displays"] = displaysJson;

   std::ofstream output(filename, std::ios::binary | std::ios::trunc);
   if (!output.is_open())
      throw std::runtime_error("Unable to write capture specification '"s + PathToUTF8(filename) + '\'');
   output << doc.dump(2);
}

bool CaptureSpec::Validate(string& error) const
{
   const auto fail = [&error](const string& message)
   {
      error = message;
      return false;
   };
   if (version != 1)
      return fail("Unsupported capture specification version "s + std::to_string(version));
   if (table.empty())
      return fail("Capture specification does not define a table"s);
   if (startupWaitSeconds < 0 || startupWaitSeconds > 300)
      return fail("Capture startup wait must be between 0 and 300 seconds"s);
   if (displays.empty())
      return fail("Capture specification does not enable any display"s);
   if (mode == Mode::Video)
   {
      if (video.fps < 1 || video.fps > 120)
         return fail("Capture video FPS must be between 1 and 120"s);
      if (video.maxFrames < 1 || video.maxFrames > 36000)
         return fail("Capture video frame count must be between 1 and 36000"s);
      if (video.crf < 0 || video.crf > 51)
         return fail("x264 CRF must be between 0 and 51"s);
      if (!IsX264Preset(video.preset))
         return fail("Invalid x264 preset '"s + video.preset + '\'');
   }
   std::set<DisplayId> uniqueDisplays;
   std::set<std::filesystem::path> uniqueOutputs;
   for (const Display& display : displays)
   {
      if (!uniqueDisplays.insert(display.id).second)
         return fail("Duplicate capture display '"s + GetDisplayId(display.id) + '\'');
      const bool legacyOptionalBackglass = display.width == -1 && display.height == -1 && display.id == DisplayId::Backglass;
      if (!legacyOptionalBackglass && (display.width < 0 || display.width > 8192 || display.height < 0 || display.height > 8192))
         return fail("Invalid capture size for display '"s + GetDisplayId(display.id) + '\'');
      if (!legacyOptionalBackglass && display.width == 0 && display.height != 0)
         return fail("Capture width is missing for display '"s + GetDisplayId(display.id) + '\'');
      if (!legacyOptionalBackglass && display.height == 0 && display.width != 0)
         return fail("Capture height is missing for display '"s + GetDisplayId(display.id) + '\'');
      const bool sequence = mode == Mode::Video && video.output == VideoOutput::QoiSequence;
      if (sequence)
      {
         if (display.sequencePrefix.empty())
            return fail("Missing QOI sequence prefix for display '"s + GetDisplayId(display.id) + '\'');
      }
      else
      {
         if (display.file.empty())
            return fail("Missing output file for display '"s + GetDisplayId(display.id) + '\'');
         const string extension = lowerCase(PathToUTF8(display.file.extension()));
         if (mode == Mode::Still && extension != ".webp"s)
            return fail("Still capture output for display '"s + GetDisplayId(display.id) + "' must use the .webp extension"s);
         if (mode == Mode::Video && video.output == VideoOutput::F4v && extension != ".f4v"s)
            return fail("Video capture output for display '"s + GetDisplayId(display.id) + "' must use the .f4v extension"s);
      }
      const std::filesystem::path outputKey = (sequence ? display.sequencePrefix : display.file).lexically_normal();
      if (!uniqueOutputs.insert(outputKey).second)
         return fail("Duplicate capture output target for display '"s + GetDisplayId(display.id) + '\'');
   }
   return true;
}

string CaptureSpec::GetDisplayId(DisplayId id)
{
   switch (id)
   {
   case DisplayId::Playfield: return "playfield"s;
   case DisplayId::Backglass: return "backglass"s;
   case DisplayId::ScoreView: return "scoreview"s;
   case DisplayId::Topper: return "topper"s;
   }
   return "unknown"s;
}

bool CaptureSpec::TryParseDisplayId(const string& value, DisplayId& id)
{
   if (value == "playfield"s)
   {
      id = DisplayId::Playfield;
      return true;
   }
   if (value == "backglass"s)
   {
      id = DisplayId::Backglass;
      return true;
   }
   if (value == "scoreview"s)
   {
      id = DisplayId::ScoreView;
      return true;
   }
   if (value == "topper"s)
   {
      id = DisplayId::Topper;
      return true;
   }
   return false;
}

VPXWindowId CaptureSpec::GetWindowId(DisplayId id)
{
   switch (id)
   {
   case DisplayId::Playfield: return VPXWindowId::VPXWINDOW_Playfield;
   case DisplayId::Backglass: return VPXWindowId::VPXWINDOW_Backglass;
   case DisplayId::ScoreView: return VPXWindowId::VPXWINDOW_ScoreView;
   case DisplayId::Topper: return VPXWindowId::VPXWINDOW_Topper;
   }
   return VPXWindowId::VPXWINDOW_Playfield;
}
