// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/CaptureSpec.h"
#include "core/SettingsService.h"
#include "parts/pintable.h"

#include <fstream>

#include "doctest.h"

TEST_CASE("CaptureSpec")
{
   SUBCASE("legacy attract capture specification")
   {
      const CaptureSpec spec = CaptureSpec::CreateLegacy("table.vpx", 120, 30, false);
      string error;
      CHECK(spec.Validate(error));
      CHECK(spec.table == "table.vpx");
      CHECK(spec.mode == CaptureSpec::Mode::Video);
      CHECK(spec.video.maxFrames == 120);
      CHECK(spec.video.fps == 30);
      CHECK_FALSE(spec.video.trimToLoop);
      CHECK(spec.video.output == CaptureSpec::VideoOutput::QoiSequence);
      CHECK_FALSE(spec.skipEmptyAncillaryDisplays);
      REQUIRE(spec.displays.size() == 2);
      CHECK(spec.displays[0].id == CaptureSpec::DisplayId::Playfield);
      CHECK(spec.displays[1].id == CaptureSpec::DisplayId::Backglass);
      CHECK(spec.displays[1].width == -1);
      CHECK(spec.displays[1].height == -1);
   }

   SUBCASE("save and load roundtrip")
   {
      const std::filesystem::path dir = GetTestTmpDir() / "capturespec";
      std::filesystem::create_directories(dir);
      const std::filesystem::path filename = dir / "capture.json";

      CaptureSpec spec;
      spec.table = dir / "table.vpx";
      spec.mode = CaptureSpec::Mode::Video;
      spec.hide = true;
      spec.progressEvents = true;
      spec.skipEmptyAncillaryDisplays = true;
      spec.startupWaitSeconds = 7;
      spec.playfieldViewMode = "cabinet"s;
      spec.workDir = dir / "work";
      spec.video.fps = 24;
      spec.video.maxFrames = 48;
      spec.video.trimToLoop = false;
      spec.video.output = CaptureSpec::VideoOutput::F4v;
      spec.video.crf = 18;
      spec.video.preset = "fast"s;

      CaptureSpec::Display playfield;
      playfield.id = CaptureSpec::DisplayId::Playfield;
      playfield.width = 1280;
      playfield.height = 720;
      playfield.file = dir / "playfield.f4v";
      spec.displays.push_back(playfield);

      CaptureSpec::Display backglass;
      backglass.id = CaptureSpec::DisplayId::Backglass;
      backglass.file = dir / "backglass.f4v";
      spec.displays.push_back(backglass);

      spec.Save(filename);
      const CaptureSpec loaded = CaptureSpec::Load(filename);
      CHECK(loaded.version == 1);
      CHECK(loaded.table == spec.table);
      CHECK(loaded.mode == CaptureSpec::Mode::Video);
      CHECK(loaded.hide);
      CHECK(loaded.progressEvents);
      CHECK(loaded.skipEmptyAncillaryDisplays);
      CHECK(loaded.startupWaitSeconds == 7);
      CHECK(loaded.playfieldViewMode == "cabinet"s);
      CHECK(loaded.workDir == spec.workDir);
      CHECK(loaded.video.fps == 24);
      CHECK(loaded.video.maxFrames == 48);
      CHECK_FALSE(loaded.video.trimToLoop);
      CHECK(loaded.video.output == CaptureSpec::VideoOutput::F4v);
      CHECK(loaded.video.crf == 18);
      CHECK(loaded.video.preset == "fast"s);
      REQUIRE(loaded.displays.size() == 2);
      CHECK(loaded.displays[0].id == CaptureSpec::DisplayId::Playfield);
      CHECK(loaded.displays[0].width == 1280);
      CHECK(loaded.displays[0].height == 720);
      CHECK(loaded.displays[0].file == playfield.file);
      CHECK(loaded.displays[1].id == CaptureSpec::DisplayId::Backglass);
      CHECK(loaded.displays[1].width == 0);
      CHECK(loaded.displays[1].height == 0);
      CHECK(loaded.displays[1].file == backglass.file);
   }

   SUBCASE("relative paths resolve against the specification folder")
   {
      const std::filesystem::path dir = GetTestTmpDir() / "capturespec-relative";
      std::filesystem::create_directories(dir);
      const std::filesystem::path filename = dir / "capture.json";
      std::ofstream output(filename, std::ios::binary | std::ios::trunc);
      output << R"({
         "version": 1,
         "table": "tables/test.vpx",
         "mode": "still",
         "startupWaitSeconds": 1,
         "displays": [
            { "id": "playfield", "width": 640, "height": 360, "file": "media/playfield.webp" }
         ]
      })";
      output.close();

      const CaptureSpec loaded = CaptureSpec::Load(filename);
      CHECK_FALSE(loaded.skipEmptyAncillaryDisplays);
      CHECK(loaded.table == dir / "tables" / "test.vpx");
      REQUIRE(loaded.displays.size() == 1);
      CHECK(loaded.displays[0].file == dir / "media" / "playfield.webp");
   }

   SUBCASE("system playfield view uses the application play mode")
   {
      Settings& appSettings = g_settingsService.GetAppSettings();
      appSettings.SetPlayer_BGSet(1, false);
      PinTable* table = CreateTestTable();
      table->GetSettings().SetPlayer_BGSet(2, true);
      table->SetViewSetupOverride(ViewSetupID::Count);
      REQUIRE(table->GetViewMode() == ViewSetupID::Desktop);

      CaptureSpec spec;
      spec.playfieldViewMode = "system"s;
      spec.ApplyToTable(table);
      const ViewSetupID systemViewMode = table->GetViewMode();

      appSettings.ResetPlayer_BGSet();
      table->Release();

      CHECK(systemViewMode == ViewSetupID::Cabinet);
   }

   SUBCASE("validation rejects invalid specifications")
   {
      CaptureSpec spec;
      spec.table = "table.vpx";
      spec.mode = CaptureSpec::Mode::Still;
      CaptureSpec::Display display;
      display.id = CaptureSpec::DisplayId::Playfield;
      spec.displays.push_back(display);

      string error;
      CHECK_FALSE(spec.Validate(error)); // Missing still image output file

      display.file = "playfield.webp";
      spec.displays[0].file = display.file;
      spec.displays.push_back(display);
      CHECK_FALSE(spec.Validate(error)); // Duplicate display

      spec.displays.pop_back();
      display.id = CaptureSpec::DisplayId::Backglass;
      spec.displays.push_back(display);
      CHECK_FALSE(spec.Validate(error)); // Duplicate output target

      spec.displays.pop_back();
      CHECK(spec.Validate(error));

      display.file = "playfield.png"s;
      spec.displays[0].file = display.file;
      CHECK_FALSE(spec.Validate(error)); // Still images are encoded as WebP

      display.file = "playfield.webp"s;
      spec.displays[0].file = display.file;
      spec.mode = CaptureSpec::Mode::Video;
      spec.video.output = CaptureSpec::VideoOutput::F4v;
      spec.video.preset = "invalid"s;
      CHECK_FALSE(spec.Validate(error));

      spec.video.preset = "medium"s;
      CHECK_FALSE(spec.Validate(error)); // F4V outputs must use the .f4v extension

      spec.displays[0].file = "playfield.f4v"s;
      spec.video.fps = 0;
      CHECK_FALSE(spec.Validate(error));
   }
}
