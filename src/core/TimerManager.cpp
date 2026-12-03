// license:GPLv3+

#include "core/stdafx.h"

#include "core/TimerManager.h"

#include "core/ieditable.h"
#include "physics/hittimer.h"


void TimerManager::FireTimers(const int mode, const uint32_t timeMsec)
{
   m_deferTimerChanges = true;
   switch (mode)
   {
   case 0:
   {
      for (const auto& pht : m_vht)
         pht->Update(timeMsec);
      break;
   }

   case -1:
      for (const auto& pht : m_vht)
         pht->OnNewFrame();
      break;

   case -2:
      for (const auto& pht : m_vht)
         pht->OnGameSync();
      break;
   }
   m_deferTimerChanges = false;

   for (const TimerOnOff& changedHT : m_changed_vht)
   {
      const auto it = std::find(m_vht.begin(), m_vht.end(), changedHT.m_timer);
      if (changedHT.m_enabled)
      { // Add to active timer list
         if (it == m_vht.end())
            m_vht.push_back(changedHT.m_timer);
      }
      else
      { // Remove from active timer list
         if (it != m_vht.end())
            m_vht.erase(it);
      }
   }
   m_changed_vht.clear();
}

void TimerManager::TimerStateChange(HitTimer* const hittimer, const bool enabled)
{
   if (m_deferTimerChanges)
   { // To avoid problems with timers dis/enabling themselves when fired, we defer their state changes
      if (enabled)
         hittimer->SetInterval(hittimer->GetInterval());
      else
         hittimer->Defer();
      m_changed_vht.emplace_back(hittimer, enabled);
   }
   else if (enabled)
   { // Add to active timer list
      hittimer->SetInterval(hittimer->GetInterval());
#ifdef _DEBUG
      const auto it = std::find(m_vht.begin(), m_vht.end(), hittimer);
      assert(it == m_vht.end()); // As this must be a state change, so the timer may not be present as it was disabled
#endif
      m_vht.push_back(hittimer);
   }
   else
   { // Remove from active timer list
      const auto it = std::find(m_vht.begin(), m_vht.end(), hittimer);
      assert(it != m_vht.end()); // As this must be a state change, so the timer may not be missing as it was enabled
      m_vht.erase(it);
   }
}

void TimerManager::TimerSetup(IEditable* const editable) { editable->TimerSetup(m_vht); }

void TimerManager::TimerRelease(IEditable* const editable) { editable->TimerRelease(m_vht); }

void TimerManager::DiscardPendingChanges()
{
   m_deferTimerChanges = false;
   m_changed_vht.clear();
}

void TimerManager::Clear()
{
   m_vht.clear();
   m_changed_vht.clear();
   m_deferTimerChanges = false;
}
