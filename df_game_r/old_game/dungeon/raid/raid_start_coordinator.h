#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_START_COORDINATOR_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_START_COORDINATOR_H_

#include <stdint.h>

class CUser;

namespace raid {

struct RaidCommandResult;
struct RaidRuntimeSnapshot;
struct RaidUserIdentity;

// The official 140828 TimerDispatcher owns slot 174 through
// Timer_CreateDnfDbLoad.  Raid delayed starts share that physical callback
// only through a tagged object-id/generation continuation, preserving both
// the recovered CreateDnf event owner and the 175-pointer dispatcher ABI.
enum {
    kRaidStartTimerMessage = 174,
    kRaidStartTimerSignature = 0x52414944,
};

// Builds an all-member admission reservation from authoritative inventory
// snapshots, authorizes the manager's revision-bound start barrier and queues
// the PVF-owned delayed start task.  No live item is changed by this call.
bool ReserveAndScheduleRaidStart(CUser* leader,
                                 RaidRuntimeSnapshot* snapshot,
                                 RaidCommandResult* result);

// Topology owners use CancelRaidStart after a successful member/state change.
// It releases the reservation and invalidates the queued generation without
// re-entering RaidManager (and is therefore safe from the manager callback).
void CancelRaidStart(int32_t raid_id);

// Packet/build/session failures use AbortRaidStart.  In addition to releasing
// the reservation, it closes the manager start barrier when the Raid still
// exists in a pre-start state.
void AbortRaidStart(int32_t raid_id);

bool HasPendingRaidStart(const RaidUserIdentity& member);
bool ShouldBlockCommandDuringRaidStart(CUser* user, uint16_t command_id);

// Called only by Timer_CreateDnfDbLoad after it validates the dedicated Raid
// signature.  A stale or cancelled generation is a neutral no-op.
int CompleteScheduledRaidStart(int32_t raid_id, uint32_t generation);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_START_COORDINATOR_H_
