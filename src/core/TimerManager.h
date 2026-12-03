// license:GPLv3+

#pragma once

#include <cstdint>
#include <vector>

class HitTimer;
class IEditable;

// Active timer list of a table session. Timers are fired at their interval (mode 0), on each new
// frame (mode -1) or on each game synchronization with the emulation (mode -2). State changes are
// deferred while firing so that timers can safely enable/disable themselves from their own event.
class TimerManager final
{
public:
   void FireTimers(int mode, uint32_t timeMsec);
   void TimerStateChange(HitTimer* hittimer, bool enabled);
   void TimerSetup(IEditable* editable);
   void TimerRelease(IEditable* editable);

   // Discards the deferred enable/disable changes without applying them (session end)
   void DiscardPendingChanges();

   // Drops the active timer list and any deferred change (session end, after TimerRelease of all parts)
   void Clear();

private:
   bool m_deferTimerChanges = false;
   std::vector<HitTimer*> m_vht;
   struct TimerOnOff
   {
      HitTimer* m_timer;
      bool m_enabled;
   };
   std::vector<TimerOnOff> m_changed_vht;
};
