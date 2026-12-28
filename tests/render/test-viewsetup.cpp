// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/Settings.h"
#include "renderer/ViewSetup.h"

#include "doctest.h"

TEST_CASE("ViewSetup viewport rotation")
{
   SUBCASE("free rotations are normalized to quarter turns")
   {
      CHECK(ViewSetup::NormalizeViewportRotation(0.f) == 0.f);
      CHECK(ViewSetup::NormalizeViewportRotation(44.f) == 0.f);
      CHECK(ViewSetup::NormalizeViewportRotation(45.f) == 90.f);
      CHECK(ViewSetup::NormalizeViewportRotation(134.f) == 90.f);
      CHECK(ViewSetup::NormalizeViewportRotation(135.f) == 180.f);
      CHECK(ViewSetup::NormalizeViewportRotation(-44.f) == 0.f);
      CHECK(ViewSetup::NormalizeViewportRotation(-45.f) == 270.f);
      CHECK(ViewSetup::NormalizeViewportRotation(360.f) == 0.f);
      CHECK(ViewSetup::NormalizeViewportRotation(std::numeric_limits<float>::quiet_NaN()) == 0.f);
   }

   SUBCASE("camera mode applies quarter turns")
   {
      ViewSetup viewSetup;
      viewSetup.mMode = ViewLayoutMode::Camera;
      viewSetup.mViewportRotation = 45.f;
      CHECK(viewSetup.GetRotation(100, 100, false) == 90.f);
      CHECK(viewSetup.GetRotation(100, 100, true) == 90.f);
   }

   SUBCASE("window mode composes display and user rotations")
   {
      ViewSetup viewSetup;
      viewSetup.mMode = ViewLayoutMode::Window;

      viewSetup.mViewportRotation = 0.f;
      CHECK(viewSetup.GetRotation(1920, 1080, true) == 270.f);
      CHECK(viewSetup.GetRotation(1080, 1920, true) == 0.f);
      CHECK(viewSetup.GetRotation(1920.f / 1080.f, true) == viewSetup.GetRotation(1920, 1080, true));
      CHECK(viewSetup.GetRotation(1080.f / 1920.f, true) == viewSetup.GetRotation(1080, 1920, true));

      viewSetup.mViewportRotation = 90.f;
      CHECK(viewSetup.GetRotation(1920, 1080, true) == 0.f);
      CHECK(viewSetup.GetRotation(1080, 1920, true) == 90.f);
   }

   SUBCASE("cabinet camera mode uses automatic orientation for default rotation only")
   {
      ViewSetup viewSetup;
      viewSetup.mMode = ViewLayoutMode::Camera;

      viewSetup.mViewportRotation = 0.f;
      CHECK(viewSetup.GetRotation(1920, 1080, true) == 270.f);
      CHECK(viewSetup.GetRotation(1080, 1920, true) == 0.f);
      CHECK(viewSetup.GetRotation(1920, 1080, false) == 0.f);

      viewSetup.mViewportRotation = 90.f;
      CHECK(viewSetup.GetRotation(1920, 1080, true) == 90.f);
      CHECK(viewSetup.GetRotation(1080, 1920, true) == 90.f);

      viewSetup.mMode = ViewLayoutMode::Legacy;
      viewSetup.mViewportRotation = 0.f;
      CHECK(viewSetup.GetRotation(1920, 1080, true) == 270.f);
   }
}

TEST_CASE("ViewSetup: rotation of a display showing no table view")
{
   constexpr float landscape = 1920.f / 1080.f, portrait = 1080.f / 1920.f;
   Settings settings;
   CHECK(ViewSetup::GetDisplayRotation(settings, ViewSetupID::Desktop, landscape) == 0.f);
   CHECK(ViewSetup::GetDisplayRotation(settings, ViewSetupID::Desktop, portrait) == 0.f);
   CHECK(ViewSetup::GetDisplayRotation(settings, ViewSetupID::Cabinet, landscape) == 270.f);
   CHECK(ViewSetup::GetDisplayRotation(settings, ViewSetupID::Cabinet, portrait) == 0.f);

   // The user display is mounted the other way
   settings.SetTableOverride_ViewCabRotation(90.f, false);
   CHECK(ViewSetup::GetDisplayRotation(settings, ViewSetupID::Cabinet, landscape) == 90.f);
   CHECK(ViewSetup::GetDisplayRotation(settings, ViewSetupID::Desktop, landscape) == 0.f);

   // The autofit does not use the rotation setting
   settings.SetPlayer_CabinetAutofitMode(1, false);
   CHECK(ViewSetup::GetDisplayRotation(settings, ViewSetupID::Cabinet, landscape) == 270.f);

   // A table played before does not matter
   settings.Reset();
   ViewSetup tableSetup;
   tableSetup.mViewportRotation = 180.f;
   tableSetup.ApplyTableOverrideSettings(settings, ViewSetupID::Cabinet);
   CHECK(ViewSetup::GetDisplayRotation(settings, ViewSetupID::Cabinet, landscape) == 270.f);
}

// The 3 views of a table are saved one after the other in the same settings (POV export, -Pov command line)
TEST_CASE("ViewSetup: saving a view keeps the other ones")
{
   Settings settings;
   for (int id = 0; id < static_cast<int>(ViewSetupID::Count); id++)
   {
      ViewSetup viewSetup;
      viewSetup.mMode = ViewLayoutMode::Camera;
      viewSetup.mSceneScaleX = 1.25f + 0.25f * static_cast<float>(id);
      viewSetup.mFOV = 30.f + static_cast<float>(id);
      viewSetup.SaveToSettings(settings, static_cast<ViewSetupID>(id), false);
   }
   for (int id = 0; id < static_cast<int>(ViewSetupID::Count); id++)
   {
      CAPTURE(id);
      ViewSetup viewSetup;
      viewSetup.ApplyTableOverrideSettings(settings, static_cast<ViewSetupID>(id));
      CHECK(viewSetup.mMode == ViewLayoutMode::Camera);
      CHECK(viewSetup.mSceneScaleX == doctest::Approx(1.25f + 0.25f * static_cast<float>(id)));
      CHECK(viewSetup.mFOV == doctest::Approx(30.f + static_cast<float>(id)));
   }
}
