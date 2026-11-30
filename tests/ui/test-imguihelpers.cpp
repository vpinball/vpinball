// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "ui/live/ImGuiHelpers.h"

#include "doctest.h"


TEST_CASE("UiToOutputPixels")
{
   // Texture decode bounds must cover output raster pixels, not logical units: a 550-unit
   // zone on a 2x Retina framebuffer needs an 1100px bound — a logical-unit bound decodes
   // at half resolution and the image then upscales blurry (issue #4587)
   CHECK(UiToOutputPixels(550.f, 2.f) == 1100);
   CHECK(UiToOutputPixels(550.f, 1.f) == 550);
   // Fractional results round up — never under-decode
   CHECK(UiToOutputPixels(550.5f, 1.f) == 551);
   CHECK(UiToOutputPixels(100.f, 1.5f) == 150);
   // Degenerate inputs still produce a valid positive bound
   CHECK(UiToOutputPixels(0.f, 2.f) == 1);
   CHECK(UiToOutputPixels(-10.f, 2.f) == 1);
}
