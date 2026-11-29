// license:GPLv3+

#pragma once

namespace VPX::Frontend
{

// Shuffled circular catalog order used by the frontend jukebox mode.
class FrontendJukeboxOrder final
{
public:
   void SetTableCount(int count);
   void SyncToIndex(int index);
   int Next();

private:
   vector<int> m_order;
   int m_position = -1;
};

}
