// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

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
      viewSetup.mMode = VLM_CAMERA;
      viewSetup.mViewportRotation = 45.f;
      CHECK(viewSetup.GetRotation(100, 100) == 90.f);
   }

   SUBCASE("window mode composes display and user rotations")
   {
      ViewSetup viewSetup;
      viewSetup.mMode = VLM_WINDOW;

      viewSetup.mViewportRotation = 0.f;
      CHECK(viewSetup.GetRotation(1920, 1080) == 270.f);
      CHECK(viewSetup.GetRotation(1080, 1920) == 0.f);
      CHECK(viewSetup.GetRotation(1920.f / 1080.f) == viewSetup.GetRotation(1920, 1080));
      CHECK(viewSetup.GetRotation(1080.f / 1920.f) == viewSetup.GetRotation(1080, 1920));

      viewSetup.mViewportRotation = 90.f;
      CHECK(viewSetup.GetRotation(1920, 1080) == 0.f);
      CHECK(viewSetup.GetRotation(1080, 1920) == 90.f);
   }
}
