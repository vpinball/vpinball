// license:GPLv3+

#pragma once

#include <memory>

class Player;

// Offline attract-mode media capture: steps the table simulation, requests synchronized
// output captures, detects loopable light sequences, and finalizes stills/videos.
class AttractCapture final
{
public:
   explicit AttractCapture(Player *player);
   ~AttractCapture();

   AttractCapture(const AttractCapture &) = delete;
   AttractCapture &operator=(const AttractCapture &) = delete;

   void Update();
   void PrepareFrame();

private:
   void OnCapture(bool success, int frameNumber);

   class Impl;
   std::unique_ptr<Impl> m_impl;
};
