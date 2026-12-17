#include "infra/concurrent/timer/timer_raid_phase_tick.h"

#include "infra/concurrent/timer/timer_queue.h"
#include "old_game/dungeon/raid/raid_progress_service.h"
#include "old_game/dungeon/raid/raid_manager.h"
#include "old_game/dungeon/raid/raid_town_runtime.h"

namespace {
// Startup queues slot 161 with a 3-second delay; the callback re-arms itself
// at the same interval so PVF timer expirations (respawn countdowns, energy
// regen) are observed within a few seconds.
const int kRaidPhaseTickMessage = 161;
const int kRaidPhaseTickSeconds = 3;
}  // namespace

int Timer_RaidPhaseTick::dispatch_sig(int /*object_id*/,
                                      int /*param1*/,
                                      unsigned int /*param2*/) {
    (void)raid::GetRaidManager().ExpireRejoinCandidatesNow();
    raid_town::Reconcile();
    raid::OnRaidPhaseTick();
    RegistNextTimer();
    return 1;
}

int Timer_RaidPhaseTick::RegistNextTimer() {
    TimerQueue* const queue = G_TimerQueue();
    return queue == 0
               ? 0
               : queue->InsertTimer(2, 0, kRaidPhaseTickMessage,
                                    kRaidPhaseTickSeconds, 0, 0);
}

Timer_RaidPhaseTick::Timer_RaidPhaseTick() : TimerSig() {}

Timer_RaidPhaseTick::~Timer_RaidPhaseTick() {}
