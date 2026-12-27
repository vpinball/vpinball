// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "input/TouchRegions.h"

#include "doctest.h"

namespace
{

constexpr unsigned int leftFlipper = 1;
constexpr unsigned int stagedLeftFlipper = 2;
constexpr unsigned int centerNudge = 3;

struct TouchFixture
{
   vector<std::pair<unsigned int, bool>> events;
   TouchRegions touch { [this](unsigned int actionId, bool isPressed) { events.emplace_back(actionId, isPressed); } };

   TouchFixture()
   {
      touch.SetRegions({
         { RECT { 0, 60, 30, 90 }, leftFlipper, "Left Flipper"s },
         { RECT { 0, 60, 30, 90 }, stagedLeftFlipper, ""s },
         { RECT { 30, 60, 70, 100 }, centerNudge, "Center Nudge"s },
      });
   }
};

}

TEST_CASE_FIXTURE(TouchFixture, "Touch: a finger releases its own region wherever it is lifted")
{
   touch.Press(1, 10, 15.f, 75.f);
   CHECK(touch.IsActionPressed(leftFlipper));
   CHECK(touch.IsActionPressed(stagedLeftFlipper));
   CHECK_FALSE(touch.IsActionPressed(centerNudge));

   touch.Release(1, 10);
   CHECK_FALSE(touch.IsActionPressed(leftFlipper));
   CHECK_FALSE(touch.IsActionPressed(stagedLeftFlipper));
   CHECK(events == vector<std::pair<unsigned int, bool>> { { leftFlipper, true }, { stagedLeftFlipper, true }, { leftFlipper, false }, { stagedLeftFlipper, false } });
}

TEST_CASE_FIXTURE(TouchFixture, "Touch: a region stays pressed until its last finger is lifted")
{
   touch.Press(1, 10, 10.f, 70.f);
   touch.Press(1, 11, 20.f, 80.f);
   CHECK(events.size() == 2);
   touch.Release(1, 10);
   CHECK(events.size() == 2);
   CHECK(touch.IsActionPressed(leftFlipper));
   touch.Release(1, 11);
   CHECK(events.size() == 4);
   CHECK_FALSE(touch.IsActionPressed(leftFlipper));
}

TEST_CASE_FIXTURE(TouchFixture, "Touch: lifting an unrelated finger does not release a region")
{
   touch.Press(1, 10, 15.f, 75.f);
   touch.Press(1, 11, 50.f, 20.f);
   touch.Release(1, 11);
   touch.Release(2, 10);
   CHECK(touch.IsActionPressed(leftFlipper));
}

TEST_CASE_FIXTURE(TouchFixture, "Touch: switching layout releases held regions")
{
   touch.Press(1, 10, 15.f, 75.f);
   touch.Press(1, 11, 50.f, 75.f);
   touch.SetRegions({});
   CHECK_FALSE(touch.IsActionPressed(leftFlipper));
   CHECK_FALSE(touch.IsActionPressed(centerNudge));
   CHECK(events.size() == 6);
   touch.Release(1, 10);
   CHECK(events.size() == 6);
}
