#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PHASE_RUNTIME_STORE_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PHASE_RUNTIME_STORE_H_

#include <stdint.h>

#include "old_game/dungeon/raid/raid_phase_runtime.h"

namespace raid {

struct RaidPhaseRuntimeReservation {
    RaidPhaseRuntimeReservation();

    bool IsValid() const;

    int32_t raid_id;
    uint32_t generation;
};

// A delayed Raid start prepares every allocation before inventory and
// RaidManager publication.  Commit is an allocation-free swap; Finalize makes
// the started runtime visible to dungeon events, while Rollback restores the
// exact created instance.
class RaidPhaseStartTransition {
public:
    RaidPhaseStartTransition();
    ~RaidPhaseStartTransition();

private:
    friend class RaidPhaseRuntimeStore;
    friend bool PrepareRaidPhaseStart(int32_t,
                                      uint64_t,
                                      RaidPhaseStartTransition*);
    friend bool GetPreparedRaidPhaseStartSnapshot(
        const RaidPhaseStartTransition&,
        RaidPhaseRuntimeSnapshot*);
    friend bool CommitPreparedRaidPhaseStart(RaidPhaseStartTransition*);
    friend void RollbackCommittedRaidPhaseStart(RaidPhaseStartTransition*);
    friend bool FinalizeCommittedRaidPhaseStart(RaidPhaseStartTransition*);
    friend void AbortPreparedRaidPhaseStart(RaidPhaseStartTransition*);

    int32_t raid_id_;
    uint32_t generation_;
    uint64_t expected_revision_;
    bool committed_;
    RaidPhaseRuntime staged_;
    RaidPhaseRuntime previous_;

    RaidPhaseStartTransition(const RaidPhaseStartTransition&);
    RaidPhaseStartTransition& operator=(const RaidPhaseStartTransition&);
};

// Creation is reserved and initialized from a complete catalog-owned
// RaidDefinition before RaidManager publication.  Activate is allocation-free;
// Abort removes either a reserved or briefly activated entry if manager commit
// fails.
bool ReserveRaidPhaseRuntime(int32_t raid_id,
                             int32_t raid_config_index,
                             RaidPhaseRuntimeReservation* reservation);
bool ActivateReservedRaidPhaseRuntime(
    const RaidPhaseRuntimeReservation& reservation);
void AbortReservedRaidPhaseRuntime(
    const RaidPhaseRuntimeReservation& reservation);

bool PrepareRaidPhaseStart(int32_t raid_id,
                           uint64_t now_seconds,
                           RaidPhaseStartTransition* transition);
// Copies the prepared running snapshot before any inventory or RaidManager
// mutation is committed.  Timer packets can therefore be staged as part of
// the same failure-atomic start transaction.
bool GetPreparedRaidPhaseStartSnapshot(
    const RaidPhaseStartTransition& transition,
    RaidPhaseRuntimeSnapshot* snapshot);
bool CommitPreparedRaidPhaseStart(RaidPhaseStartTransition* transition);
void RollbackCommittedRaidPhaseStart(RaidPhaseStartTransition* transition);
bool FinalizeCommittedRaidPhaseStart(RaidPhaseStartTransition* transition);
void AbortPreparedRaidPhaseStart(RaidPhaseStartTransition* transition);

void RemoveRaidPhaseRuntime(int32_t raid_id);
bool GetRaidPhaseRuntimeSnapshot(int32_t raid_id,
                                 RaidPhaseRuntimeSnapshot* snapshot);
bool AdvanceRaidPhaseRuntime(int32_t raid_id, uint64_t now_seconds);
// Advances and snapshots a staged runtime under one store publication.  A
// reconnect can never replay deadlines from an unadvanced stale snapshot.
bool AdvanceRaidPhaseRuntimeAndGetSnapshot(
    int32_t raid_id,
    uint64_t now_seconds,
    RaidPhaseRuntimeSnapshot* snapshot);
// Publishes the next phase and its snapshot atomically during an unexpired
// break. This does not repeat initial start preparation or entry-cost work.
bool StartNextRaidPhase(int32_t raid_id,
                        uint64_t now_seconds,
                        RaidPhaseRuntimeSnapshot* snapshot);
bool ResetRaidBreakDeadline(int32_t raid_id, uint64_t now_seconds,
                            RaidPhaseRuntimeSnapshot* snapshot);
RaidPhaseEventResult ReportRaidDungeonEnter(int32_t raid_id,
                                             int32_t dungeon_index,
                                             uint64_t now_seconds);
RaidPhaseEventResult ReportRaidDungeonClear(int32_t raid_id,
                                             int32_t dungeon_index,
                                             uint64_t now_seconds);
RaidPhaseEventResult ReportRaidEnergyDevice(int32_t raid_id, uint64_t now_seconds);
RaidPhaseEventResult ReportRaidEnergyClear(int32_t raid_id, int32_t credited_devices,
                                          uint64_t now_seconds);
RaidPhaseEventResult ReportRaidDungeonFailure(int32_t raid_id,
                                               int32_t dungeon_index,
                                               uint64_t now_seconds);
RaidPhaseEventResult ReportRaidDungeonHitPoint(int32_t raid_id,
                                                int32_t dungeon_index,
                                                int32_t hit_point,
                                                uint64_t now_seconds);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PHASE_RUNTIME_STORE_H_
