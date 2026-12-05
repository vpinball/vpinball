// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/player.h"

#include "doctest.h"

TEST_CASE("Player table transition editor state")
{
   const Player::PlayMode play = Player::PlayMode::Play;
   const Player::PlayMode liveEdit = Player::PlayMode::LiveEdit;
   const Player::PlayMode fullEdit = Player::PlayMode::FullEdit;

   SUBCASE("entering an edit session opens the editor")
   {
      CHECK(Player::ShouldOpenEditorAfterTransition(false, false, &liveEdit, nullptr));
      CHECK(Player::ShouldOpenEditorAfterTransition(false, false, &fullEdit, nullptr));
      CHECK(!Player::ShouldOpenEditorAfterTransition(false, false, &play, nullptr));
   }

   SUBCASE("other transitions restore the previous editor state")
   {
      CHECK(Player::ShouldOpenEditorAfterTransition(true, false, nullptr, nullptr));
      CHECK(!Player::ShouldOpenEditorAfterTransition(true, true, nullptr, nullptr));
      CHECK(!Player::ShouldOpenEditorAfterTransition(false, false, nullptr, nullptr));
   }

   SUBCASE("restored stacked sessions use their saved editor state")
   {
      const Player::StackedTable opened { nullptr, Player::PlayMode::FullEdit, true, false };
      const Player::StackedTable closed { nullptr, Player::PlayMode::Play, false, false };
      CHECK(Player::ShouldOpenEditorAfterTransition(false, true, nullptr, &opened));
      CHECK(!Player::ShouldOpenEditorAfterTransition(true, false, nullptr, &closed));
   }
}
