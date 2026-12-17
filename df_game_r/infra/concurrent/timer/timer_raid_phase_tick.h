#ifndef OLDSRV_RUNTIME_TIMER_RAID_PHASE_TICK_H_
#define OLDSRV_RUNTIME_TIMER_RAID_PHASE_TICK_H_

#include "infra/concurrent/timer/timer_sig.h"

// Channel-local periodic driver for started Raid phase runtimes.  Slot 161 is
// queued once at startup by RegistServerSchedule with a 3-second delay; the
// callback self-reschedules at the same cadence.  The original dispatcher
// table leaves the slot without an owner, so nothing else consumes it.
class Timer_RaidPhaseTick : public TimerSig {
public:
    virtual int dispatch_sig(int object_id, int param1, unsigned int param2);

    static int RegistNextTimer();

    Timer_RaidPhaseTick();
    virtual ~Timer_RaidPhaseTick();
};

#if defined(__i386__)
static_assert(sizeof(Timer_RaidPhaseTick) == 0x04u,
              "Timer_RaidPhaseTick must remain TimerSig-only on i386");
#endif

#endif  // OLDSRV_RUNTIME_TIMER_RAID_PHASE_TICK_H_
