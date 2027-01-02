// license:GPLv3+

#pragma once

#include <string>

class Player;
struct TextureLoadStats;

// Controls the loading UI shown while the main thread performs blocking work (table session
// preparation, texture compression): the loading page lifecycle, the loading state (input
// lockout, startup coverage, phase message) and the frame pumping that keeps the UI alive
// while there is no game loop to drive the render thread.
//
// The loading state is player UI state, not gameplay session state: the input lockout spans
// session switches, since the loading UI deliberately stays up through an in-place transition.
// The host services (renderer, windows, input, UI) are reached through the player until the
// service dependencies are peeled out with the mode layer.
class LoadingUIController
{
public:
   // Loading state, read across the UI and input code (through the player's reference forwarders)
   bool m_isLoading = false; // True while the loading UI is displayed instead of the game (input is locked out)
   bool m_isStartupLoading = false; // True while the loading UI covers the whole session startup, not only the texture compression
   std::string m_startupLoadingPhase; // Startup phase shown by the loading UI (main thread only)
   unsigned int m_pushedFrames = 0;
   bool m_showLoadingScreen = true; // False to keep the playfield window hidden (and nothing drawn) until the startup is done, from the Player.ShowLoadingScreen setting

   // Lifecycle of the startup loading screen covering a session preparation
   void BeginStartupLoadingScreen(Player& host);
   void UpdateStartupLoadingScreen(Player& host, const std::string& phase);
   void EndStartupLoadingScreen(Player& host);

   // Frame pumping policy while texture loading workers are in flight: process OS/input messages,
   // keep the startup screen alive, or open the dedicated texture compression screen once compression starts.
   void BeginTextureLoadPump();
   void PumpTextureLoadFrame(Player& host, TextureLoadStats& stats);
   void EndTextureLoadPump(Player& host);

   // Processes pending OS/input messages and pushes one UI frame if the render thread is immediately
   // ready for it, without waiting for one. The caller must own the render frame mutex; ownership is
   // released while pumping, then taken back before returning.
   void PumpLoadingFrame(Player& host);

   // Renders and submits one UI frame if the render thread is waiting for one. Returns true
   // if a frame was pushed. Blocking work must pump frames with it to keep the loading UI alive.
   bool TryPushFrame(Player& host);

private:
   bool m_textureLoadUiActive = false; // True while the texture load pump is drawing a loading UI (startup or compression screen)
};
