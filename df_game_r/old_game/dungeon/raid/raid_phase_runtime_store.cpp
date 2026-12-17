#include "old_game/dungeon/raid/raid_phase_runtime_store.h"

#include <limits.h>
#include <map>
#include <new>
#include <utility>

#include "infra/concurrent/thread/mutex.h"
#include "old_game/dungeon/raid/raid_definition_catalog.h"
#include "old_game/dungeon/raid/raid_manager.h"

namespace raid {

class RaidPhaseRuntimeStore {
public:
    RaidPhaseRuntimeStore()
        : mutex_(), entries_(), next_generation_(1u) {}

    bool Reserve(int32_t raid_id,
                 int32_t raid_config_index,
                 RaidPhaseRuntimeReservation* reservation) {
        if (!reservation || reservation->IsValid() || raid_id <= 0 ||
            raid_config_index < 0) {
            return false;
        }
        RaidDefinition definition;
        RaidPhaseRuntime runtime;
        if (!CopyRaidDefinition(raid_config_index, &definition) ||
            definition.list_entry.raid_id != raid_config_index ||
            !runtime.Initialize(raid_id, definition) ||
            !GetRaidManager().InstallRaidDestroyedCallback(
                &RemoveRaidPhaseRuntime)) {
            return false;
        }

        Entry staged;
        staged.runtime.Swap(&runtime);
        MutexGuard guard(&mutex_);
        if (entries_.find(raid_id) != entries_.end()) {
            return false;
        }
        staged.generation = AllocateGenerationLocked();
        try {
            const std::pair<EntryMap::iterator, bool> inserted =
                entries_.insert(std::make_pair(raid_id, staged));
            if (!inserted.second) {
                return false;
            }
            reservation->raid_id = raid_id;
            reservation->generation = inserted.first->second.generation;
            return true;
        } catch (const std::bad_alloc&) {
            return false;
        }
    }

    bool Activate(const RaidPhaseRuntimeReservation& reservation) {
        if (!reservation.IsValid()) {
            return false;
        }
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = entries_.find(reservation.raid_id);
        if (entry == entries_.end() || entry->second.active ||
            entry->second.generation != reservation.generation ||
            entry->second.start_reserved) {
            return false;
        }
        entry->second.active = true;
        return true;
    }

    void AbortReservation(const RaidPhaseRuntimeReservation& reservation) {
        if (!reservation.IsValid()) {
            return;
        }
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = entries_.find(reservation.raid_id);
        if (entry != entries_.end() && !entry->second.start_reserved &&
            entry->second.generation == reservation.generation) {
            entries_.erase(entry);
        }
    }

    bool PrepareStart(int32_t raid_id,
                      uint64_t now_seconds,
                      RaidPhaseStartTransition* transition) {
        if (!transition || transition->raid_id_ != 0 || raid_id <= 0) {
            return false;
        }
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = entries_.find(raid_id);
        if (entry == entries_.end() || !entry->second.active ||
            entry->second.start_reserved || entry->second.destroy_pending ||
            entry->second.runtime.lifecycle() != RAID_PHASE_CREATED) {
            return false;
        }
        try {
            RaidPhaseRuntime staged(entry->second.runtime);
            if (!staged.Start(now_seconds)) {
                return false;
            }
            transition->raid_id_ = raid_id;
            transition->generation_ = entry->second.generation;
            transition->expected_revision_ =
                entry->second.runtime.instance_revision();
            transition->committed_ = false;
            transition->staged_.Swap(&staged);
            entry->second.start_reserved = true;
            return true;
        } catch (const std::bad_alloc&) {
            return false;
        }
    }

    bool CommitStart(RaidPhaseStartTransition* transition) {
        if (!transition || transition->raid_id_ <= 0 ||
            transition->generation_ == 0u || transition->committed_) {
            return false;
        }
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = entries_.find(transition->raid_id_);
        if (entry == entries_.end() || !entry->second.active ||
            !entry->second.start_reserved ||
            entry->second.destroy_pending ||
            entry->second.generation != transition->generation_ ||
            entry->second.runtime.instance_revision() !=
                transition->expected_revision_ ||
            entry->second.runtime.lifecycle() != RAID_PHASE_CREATED ||
            transition->staged_.lifecycle() != RAID_PHASE_RUNNING) {
            return false;
        }
        transition->previous_.Swap(&entry->second.runtime);
        entry->second.runtime.Swap(&transition->staged_);
        transition->committed_ = true;
        return true;
    }

    void RollbackStart(RaidPhaseStartTransition* transition) {
        if (!transition || transition->raid_id_ <= 0) {
            return;
        }
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = entries_.find(transition->raid_id_);
        if (entry != entries_.end() && entry->second.active &&
            entry->second.start_reserved &&
            entry->second.generation == transition->generation_) {
            if (transition->committed_) {
                entry->second.runtime.Swap(&transition->previous_);
                transition->staged_.Swap(&transition->previous_);
            }
            entry->second.start_reserved = false;
            if (entry->second.destroy_pending) {
                entries_.erase(entry);
            }
        }
        ResetTransition(transition);
    }

    bool FinalizeStart(RaidPhaseStartTransition* transition) {
        if (!transition || transition->raid_id_ <= 0 ||
            !transition->committed_) {
            return false;
        }
        RaidPhaseRuntime released;
        {
            MutexGuard guard(&mutex_);
            EntryMap::iterator entry = entries_.find(transition->raid_id_);
            if (entry == entries_.end() || !entry->second.active ||
                !entry->second.start_reserved ||
                entry->second.generation != transition->generation_ ||
                entry->second.runtime.lifecycle() != RAID_PHASE_RUNNING) {
                return false;
            }
            if (entry->second.destroy_pending) {
                entry->second.runtime.Swap(&transition->previous_);
                transition->staged_.Swap(&transition->previous_);
                entry->second.start_reserved = false;
                entries_.erase(entry);
                ResetTransition(transition);
                return false;
            }
            entry->second.start_reserved = false;
            released.Swap(&transition->previous_);
            ResetTransition(transition);
        }
        return true;
    }

    void AbortStart(RaidPhaseStartTransition* transition) {
        RollbackStart(transition);
    }

    void Remove(int32_t raid_id) {
        if (raid_id <= 0) {
            return;
        }
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = entries_.find(raid_id);
        if (entry == entries_.end()) {
            return;
        }
        if (entry->second.start_reserved) {
            entry->second.destroy_pending = true;
            return;
        }
        entries_.erase(entry);
    }

    bool Snapshot(int32_t raid_id,
                  RaidPhaseRuntimeSnapshot* snapshot) {
        if (raid_id <= 0 || !snapshot) {
            return false;
        }
        MutexGuard guard(&mutex_);
        EntryMap::const_iterator entry = entries_.find(raid_id);
        return entry != entries_.end() && entry->second.active &&
               !entry->second.start_reserved &&
               !entry->second.destroy_pending &&
               entry->second.runtime.GetSnapshot(snapshot);
    }

    bool Advance(int32_t raid_id, uint64_t now_seconds) {
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = FindMutableEntryLocked(raid_id);
        return entry != entries_.end() &&
               entry->second.runtime.AdvanceTo(now_seconds);
    }

    bool AdvanceAndSnapshot(int32_t raid_id,
                            uint64_t now_seconds,
                            RaidPhaseRuntimeSnapshot* snapshot) {
        if (raid_id <= 0 || !snapshot) {
            return false;
        }
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = FindMutableEntryLocked(raid_id);
        if (entry == entries_.end()) {
            return false;
        }
        try {
            RaidPhaseRuntime staged(entry->second.runtime);
            if (!staged.AdvanceTo(now_seconds) ||
                !staged.GetSnapshot(snapshot)) {
                return false;
            }
            entry->second.runtime.Swap(&staged);
            return true;
        } catch (const std::bad_alloc&) {
            return false;
        }
    }

    bool StartNextAndSnapshot(int32_t raid_id,
                              uint64_t now_seconds,
                              RaidPhaseRuntimeSnapshot* snapshot) {
        if (raid_id <= 0 || !snapshot) {
            return false;
        }
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = FindMutableEntryLocked(raid_id);
        if (entry == entries_.end()) {
            return false;
        }
        try {
            RaidPhaseRuntime staged(entry->second.runtime);
            RaidPhaseRuntimeSnapshot staged_snapshot;
            if (!staged.StartNextPhase(now_seconds) ||
                !staged.GetSnapshot(&staged_snapshot)) {
                return false;
            }
            entry->second.runtime.Swap(&staged);
            snapshot->Swap(&staged_snapshot);
            return true;
        } catch (const std::bad_alloc&) {
            return false;
        }
    }

    bool ResetBreakAndSnapshot(int32_t raid_id, uint64_t now_seconds, RaidPhaseRuntimeSnapshot* snapshot) {
        if (raid_id <= 0 || !snapshot) return false;
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = FindMutableEntryLocked(raid_id);
        if (entry == entries_.end()) return false;
        try {
            RaidPhaseRuntime staged(entry->second.runtime);
            RaidPhaseRuntimeSnapshot output;
            if (!staged.ResetBreakDeadline(now_seconds) || !staged.GetSnapshot(&output)) return false;
            entry->second.runtime.Swap(&staged);
            snapshot->Swap(&output);
            return true;
        } catch (const std::bad_alloc&) { return false; }
    }

    RaidPhaseEventResult DungeonEnter(int32_t raid_id,
                                      int32_t dungeon_index,
                                      uint64_t now_seconds) {
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = FindMutableEntryLocked(raid_id);
        if (entry == entries_.end() ||
            !entry->second.runtime.AdvanceTo(now_seconds)) {
            return RAID_PHASE_EVENT_REJECTED;
        }
        return entry->second.runtime.OnDungeonEnter(dungeon_index);
    }

    RaidPhaseEventResult DungeonClear(int32_t raid_id,
                                      int32_t dungeon_index,
                                      uint64_t now_seconds) {
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = FindMutableEntryLocked(raid_id);
        if (entry == entries_.end() ||
            !entry->second.runtime.AdvanceTo(now_seconds)) {
            return RAID_PHASE_EVENT_REJECTED;
        }
        return entry->second.runtime.OnDungeonClear(dungeon_index);
    }

    RaidPhaseEventResult Energy(int32_t raid_id, int32_t credited_devices,
                               uint64_t now_seconds, bool clear) {
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = FindMutableEntryLocked(raid_id);
        if (entry == entries_.end() || !entry->second.runtime.AdvanceTo(now_seconds))
            return RAID_PHASE_EVENT_REJECTED;
        return clear ? entry->second.runtime.OnEnergyDungeonClear(credited_devices)
                     : entry->second.runtime.OnEnergyDeviceDestroyed();
    }

    RaidPhaseEventResult DungeonFailure(int32_t raid_id,
                                        int32_t dungeon_index,
                                        uint64_t now_seconds) {
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = FindMutableEntryLocked(raid_id);
        if (entry == entries_.end() ||
            !entry->second.runtime.AdvanceTo(now_seconds)) {
            return RAID_PHASE_EVENT_REJECTED;
        }
        return entry->second.runtime.OnDungeonFailure(dungeon_index);
    }

    RaidPhaseEventResult DungeonHitPoint(int32_t raid_id,
                                         int32_t dungeon_index,
                                         int32_t hit_point,
                                         uint64_t now_seconds) {
        MutexGuard guard(&mutex_);
        EntryMap::iterator entry = FindMutableEntryLocked(raid_id);
        if (entry == entries_.end() ||
            !entry->second.runtime.AdvanceTo(now_seconds)) {
            return RAID_PHASE_EVENT_REJECTED;
        }
        return entry->second.runtime.OnDungeonHitPoint(dungeon_index,
                                                       hit_point);
    }

private:
    struct Entry {
        Entry()
            : generation(0u),
              active(false),
              start_reserved(false),
              destroy_pending(false),
              runtime() {}

        uint32_t generation;
        bool active;
        bool start_reserved;
        bool destroy_pending;
        RaidPhaseRuntime runtime;
    };

    typedef std::map<int32_t, Entry> EntryMap;

    uint32_t AllocateGenerationLocked() {
        if (next_generation_ == 0u ||
            next_generation_ > static_cast<uint32_t>(INT_MAX)) {
            next_generation_ = 1u;
        }
        return next_generation_++;
    }

    EntryMap::iterator FindMutableEntryLocked(int32_t raid_id) {
        EntryMap::iterator entry = entries_.find(raid_id);
        if (entry == entries_.end() || !entry->second.active ||
            entry->second.start_reserved || entry->second.destroy_pending ||
            entry->second.runtime.lifecycle() == RAID_PHASE_CREATED) {
            return entries_.end();
        }
        return entry;
    }

    static void ResetTransition(RaidPhaseStartTransition* transition) {
        if (!transition) {
            return;
        }
        transition->raid_id_ = 0;
        transition->generation_ = 0u;
        transition->expected_revision_ = 0u;
        transition->committed_ = false;
    }

    Mutex mutex_;
    EntryMap entries_;
    uint32_t next_generation_;

    RaidPhaseRuntimeStore(const RaidPhaseRuntimeStore&);
    RaidPhaseRuntimeStore& operator=(const RaidPhaseRuntimeStore&);
};

static RaidPhaseRuntimeStore g_raid_phase_runtime_store;

RaidPhaseRuntimeReservation::RaidPhaseRuntimeReservation()
    : raid_id(0), generation(0u) {}

bool RaidPhaseRuntimeReservation::IsValid() const {
    return raid_id > 0 && generation != 0u;
}

RaidPhaseStartTransition::RaidPhaseStartTransition()
    : raid_id_(0),
      generation_(0u),
      expected_revision_(0u),
      committed_(false),
      staged_(),
      previous_() {}

RaidPhaseStartTransition::~RaidPhaseStartTransition() {
    AbortPreparedRaidPhaseStart(this);
}

bool ReserveRaidPhaseRuntime(
    int32_t raid_id,
    int32_t raid_config_index,
    RaidPhaseRuntimeReservation* reservation) {
    return g_raid_phase_runtime_store.Reserve(
        raid_id, raid_config_index, reservation);
}

bool ActivateReservedRaidPhaseRuntime(
    const RaidPhaseRuntimeReservation& reservation) {
    return g_raid_phase_runtime_store.Activate(reservation);
}

void AbortReservedRaidPhaseRuntime(
    const RaidPhaseRuntimeReservation& reservation) {
    g_raid_phase_runtime_store.AbortReservation(reservation);
}

bool PrepareRaidPhaseStart(int32_t raid_id,
                           uint64_t now_seconds,
                           RaidPhaseStartTransition* transition) {
    return g_raid_phase_runtime_store.PrepareStart(
        raid_id, now_seconds, transition);
}

bool GetPreparedRaidPhaseStartSnapshot(
    const RaidPhaseStartTransition& transition,
    RaidPhaseRuntimeSnapshot* snapshot) {
    return snapshot && transition.raid_id_ > 0 &&
           transition.generation_ != 0u && !transition.committed_ &&
           transition.staged_.lifecycle() == RAID_PHASE_RUNNING &&
           transition.staged_.GetSnapshot(snapshot);
}

bool CommitPreparedRaidPhaseStart(RaidPhaseStartTransition* transition) {
    return g_raid_phase_runtime_store.CommitStart(transition);
}

void RollbackCommittedRaidPhaseStart(RaidPhaseStartTransition* transition) {
    g_raid_phase_runtime_store.RollbackStart(transition);
}

bool FinalizeCommittedRaidPhaseStart(RaidPhaseStartTransition* transition) {
    return g_raid_phase_runtime_store.FinalizeStart(transition);
}

void AbortPreparedRaidPhaseStart(RaidPhaseStartTransition* transition) {
    g_raid_phase_runtime_store.AbortStart(transition);
}

void RemoveRaidPhaseRuntime(int32_t raid_id) {
    g_raid_phase_runtime_store.Remove(raid_id);
}

bool GetRaidPhaseRuntimeSnapshot(int32_t raid_id,
                                 RaidPhaseRuntimeSnapshot* snapshot) {
    return g_raid_phase_runtime_store.Snapshot(raid_id, snapshot);
}

bool AdvanceRaidPhaseRuntime(int32_t raid_id, uint64_t now_seconds) {
    return g_raid_phase_runtime_store.Advance(raid_id, now_seconds);
}

bool AdvanceRaidPhaseRuntimeAndGetSnapshot(
    int32_t raid_id,
    uint64_t now_seconds,
    RaidPhaseRuntimeSnapshot* snapshot) {
    return g_raid_phase_runtime_store.AdvanceAndSnapshot(
        raid_id, now_seconds, snapshot);
}

bool StartNextRaidPhase(int32_t raid_id,
                        uint64_t now_seconds,
                        RaidPhaseRuntimeSnapshot* snapshot) {
    return g_raid_phase_runtime_store.StartNextAndSnapshot(
        raid_id, now_seconds, snapshot);
}

bool ResetRaidBreakDeadline(int32_t raid_id, uint64_t now_seconds, RaidPhaseRuntimeSnapshot* snapshot) {
    return g_raid_phase_runtime_store.ResetBreakAndSnapshot(raid_id, now_seconds, snapshot);
}

RaidPhaseEventResult ReportRaidDungeonEnter(int32_t raid_id,
                                             int32_t dungeon_index,
                                             uint64_t now_seconds) {
    return g_raid_phase_runtime_store.DungeonEnter(
        raid_id, dungeon_index, now_seconds);
}

RaidPhaseEventResult ReportRaidDungeonClear(int32_t raid_id,
                                             int32_t dungeon_index,
                                             uint64_t now_seconds) {
    return g_raid_phase_runtime_store.DungeonClear(
        raid_id, dungeon_index, now_seconds);
}

RaidPhaseEventResult ReportRaidDungeonFailure(int32_t raid_id,
                                               int32_t dungeon_index,
                                               uint64_t now_seconds) {
    return g_raid_phase_runtime_store.DungeonFailure(
        raid_id, dungeon_index, now_seconds);
}

RaidPhaseEventResult ReportRaidEnergyDevice(int32_t raid_id, uint64_t now_seconds) {
    return g_raid_phase_runtime_store.Energy(raid_id, 0, now_seconds, false);
}
RaidPhaseEventResult ReportRaidEnergyClear(int32_t raid_id, int32_t credited_devices,
                                          uint64_t now_seconds) {
    return g_raid_phase_runtime_store.Energy(raid_id, credited_devices, now_seconds, true);
}

RaidPhaseEventResult ReportRaidDungeonHitPoint(int32_t raid_id,
                                                int32_t dungeon_index,
                                                int32_t hit_point,
                                                uint64_t now_seconds) {
    return g_raid_phase_runtime_store.DungeonHitPoint(
        raid_id, dungeon_index, hit_point, now_seconds);
}

}  // namespace raid
