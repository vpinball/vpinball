// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "ui/live/frontend/FrontendJukeboxOrder.h"

#include "doctest.h"


TEST_CASE("FrontendJukeboxOrder")
{
   VPX::Frontend::FrontendJukeboxOrder order;

   SUBCASE("empty order")
   {
      CHECK(order.Next() == -1);
      order.SyncToIndex(0);
      CHECK(order.Next() == -1);
   }

   SUBCASE("visits every table once before repeating")
   {
      constexpr int count = 5;
      constexpr int start = 2;
      order.SetTableCount(count);
      order.SyncToIndex(start);

      std::array<bool, count> visited {};
      for (int i = 0; i < count - 1; ++i)
      {
         const int index = order.Next();
         CHECK(index >= 0);
         CHECK(index < count);
         CHECK(index != start);
         CHECK(!visited[index]);
         visited[index] = true;
      }
      for (int i = 0; i < count; ++i)
         CHECK(visited[i] == (i != start));
      CHECK(order.Next() == start);
   }

   SUBCASE("count changes rebuild the order")
   {
      order.SetTableCount(2);
      order.SyncToIndex(0);
      CHECK(order.Next() == 1);
      order.SetTableCount(3);
      order.SyncToIndex(1);
      for (int i = 0; i < 3; ++i)
      {
         const int index = order.Next();
         CHECK(index >= 0);
         CHECK(index < 3);
      }
   }
}
