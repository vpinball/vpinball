// license:GPLv3+

#include "core/stdafx.h"
#include "ui/live/frontend/FrontendJukeboxOrder.h"

#include <numeric>
#include <random>

namespace VPX::Frontend
{

void FrontendJukeboxOrder::SetTableCount(int count)
{
   if (count == static_cast<int>(m_order.size()))
      return;
   m_order.resize(count);
   std::iota(m_order.begin(), m_order.end(), 0);
   std::mt19937 rng(std::random_device {}());
   std::shuffle(m_order.begin(), m_order.end(), rng);
   m_position = -1;
}

void FrontendJukeboxOrder::SyncToIndex(int index)
{
   const auto it = std::ranges::find(m_order, index);
   m_position = it == m_order.end() ? -1 : static_cast<int>(std::distance(m_order.begin(), it));
}

int FrontendJukeboxOrder::Next()
{
   if (m_order.empty())
      return -1;
   m_position = (m_position + 1) % static_cast<int>(m_order.size());
   return m_order[m_position];
}

}
