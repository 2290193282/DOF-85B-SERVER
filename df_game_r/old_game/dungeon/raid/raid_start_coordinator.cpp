#include "old_game/dungeon/raid/raid_start_coordinator.h"

#include <limits.h>
#include <map>
#include <new>
#include <stddef.h>
#include <time.h>
#include <vector>

#include "common/manager/user_history_log_abi.h"
#include "infra/concurrent/thread/mutex.h"
#include "infra/concurrent/timer/timer_queue.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/dungeon/raid/raid_manager.h"
#include "old_game/dungeon/raid/raid_party_formation_runtime.h"
#include "old_game/dungeon/raid/raid_phase_runtime_store.h"
#include "old_game/dungeon/raid/raid_state_notification_protocol.h"
#include "old_game/dungeon/raid/raid_state_sync_notification.h"
#include "old_game/dungeon/raid/raid_timer_notification_lifecycle.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"

namespace raid {
namespace {

enum {
    kMaximumRaidMemberCount = 20,
    kRaidTimerObjectType = 2,
    kDungeonAdmissionItemDeleteReason = 14,
};

struct RaidAdmissionReservation {
    RaidAdmissionReservation()
        : member(),
          inventory_slot(-1),
          item_count(0),
          removed_item(),
          expected_memory(),
          desired_memory(),
          expected_inventory(),
          desired_inventory(),
          committed_avatar_token(),
          replaced_avatar_manager() {
        expected_inventory.SetInventoryMemory(&expected_memory);
        desired_inventory.SetInventoryMemory(&desired_memory);
    }

    RaidMember member;
    int inventory_slot;
    int item_count;
    Inven_Item removed_item;
    InventoryMemory expected_memory;
    InventoryMemory desired_memory;
    CInventory expected_inventory;
    CInventory desired_inventory;
    WongWork::CAvatarItemMgr committed_avatar_token;
    WongWork::CAvatarItemMgr replaced_avatar_manager;

private:
    RaidAdmissionReservation(const RaidAdmissionReservation&);
    RaidAdmissionReservation& operator=(const RaidAdmissionReservation&);
};

struct PendingRaidStart {
    PendingRaidStart()
        : raid_id(0),
          generation(0u),
          leader(),
          snapshot(),
          transition(),
          admission_count(0u),
          executing(false),
          cancelled(false),
          admissions() {}

    int32_t raid_id;
    uint32_t generation;
    RaidUserIdentity leader;
    RaidRuntimeSnapshot snapshot;
    RaidTransition transition;
    size_t admission_count;
    bool executing;
    bool cancelled;
    RaidAdmissionReservation admissions[kMaximumRaidMemberCount];

private:
    PendingRaidStart(const PendingRaidStart&);
    PendingRaidStart& operator=(const PendingRaidStart&);
};

CUser* ResolveActiveMember(const RaidMember& member) {
    GameWorld* const world = G_GameWorld();
    if (!world || !member.identity.IsValid()) {
        return 0;
    }
    CUser* const user = world->find_user_from_world_byaccid(
        static_cast<unsigned int>(member.identity.account_id));
    return user &&
                   user->get_charac_no(-1) == member.identity.character_id
               ? user
               : 0;
}

RaidUserIdentity MakeIdentity(CUser* user) {
    return user ? RaidUserIdentity(user->get_acc_id(),
                                   user->get_charac_no(-1))
                : RaidUserIdentity();
}

bool SameStartOwnerSnapshot(const RaidRuntimeSnapshot& reserved,
                            const RaidRuntimeSnapshot& current) {
    if (reserved.raid_id != current.raid_id ||
        reserved.raid_config_index != current.raid_config_index ||
        !(reserved.leader == current.leader) ||
        reserved.state != current.state ||
        reserved.members.size() != current.members.size() ||
        reserved.policy.raid_config_index !=
            current.policy.raid_config_index ||
        reserved.policy.member_max != current.policy.member_max ||
        reserved.policy.start_minimum_member !=
            current.policy.start_minimum_member ||
        reserved.policy.disconnect_wait_seconds !=
            current.policy.disconnect_wait_seconds ||
        reserved.policy.start_delay_seconds !=
            current.policy.start_delay_seconds ||
        reserved.policy.entry_cost_item_id !=
            current.policy.entry_cost_item_id ||
        reserved.policy.entry_cost_item_count !=
            current.policy.entry_cost_item_count) {
        return false;
    }
    for (size_t index = 0u; index < reserved.members.size(); ++index) {
        const RaidMember& before = reserved.members[index];
        const RaidMember& after = current.members[index];
        if (!(before.identity == after.identity) ||
            before.user_id != after.user_id ||
            before.party_group != after.party_group) {
            return false;
        }
    }
    return true;
}

bool BuildInventoryUpdatePacket(const RaidAdmissionReservation& admission,
                                PacketGuard* packet) {
    if (!packet || admission.inventory_slot < 0) {
        return false;
    }
    packet->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                       ENUM_NOTIPACKET_UPDATE_ITEM_LIST);
    packet->put_byte(0);
    packet->put_short(1);
    return admission.desired_inventory.MakeItemPacket(
               static_cast<INVEN_TYPE>(1),
               admission.inventory_slot,
               *packet) == 1 &&
           packet->finalize(true) != 0 && packet->is_finallized() &&
           packet->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

class RaidStartCoordinator {
public:
    RaidStartCoordinator() : mutex_(), pending_(), next_generation_(1u) {}

    ~RaidStartCoordinator() {
        for (PendingMap::iterator it = pending_.begin();
             it != pending_.end(); ++it) {
            delete it->second;
        }
        pending_.clear();
    }

    bool Reserve(CUser* leader,
                 RaidRuntimeSnapshot* snapshot,
                 RaidCommandResult* result) {
        if (!leader || !snapshot || !result ||
            !GetRaidManager().InstallStartCancellationCallback(
                &CancelRaidStart)) {
            if (result) {
                result->SetFailure(
                    static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            }
            return false;
        }

        const RaidUserIdentity actor = MakeIdentity(leader);
        RaidRuntimeSnapshot initial;
        if (!actor.IsValid() ||
            !GetRaidManager().GetSnapshot(actor, &initial) ||
            !(initial.leader == actor) ||
            initial.members.empty() ||
            initial.members.size() > kMaximumRaidMemberCount ||
            initial.disconnected_member_count != 0u ||
            initial.policy.start_delay_seconds < 0 ||
            initial.policy.entry_cost_item_id >
                static_cast<uint32_t>(INT_MAX) ||
            initial.policy.entry_cost_item_count >
                static_cast<uint32_t>(INT_MAX)) {
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            return false;
        }

        PendingRaidStart* const pending =
            new (std::nothrow) PendingRaidStart();
        if (!pending) {
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            return false;
        }
        pending->raid_id = initial.raid_id;
        pending->leader = actor;

        bool staged = false;
        try {
            staged = StageAdmissions(initial, pending);
        } catch (...) {
            staged = false;
        }
        if (!staged) {
            delete pending;
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            return false;
        }

        // Raid party_group is a formation number, not a CParty identity.
        // Build real four-seat native parties BEFORE reserving start or
        // consuming tickets. The stable first roster entry owns seat 0.
        if (!EnsureRaidPartyFormation(initial)) {
            delete pending;
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            return false;
        }

        const std::vector<int32_t> no_failures;
        RaidRuntimeSnapshot authorized;
        RaidTransition transition;
        RaidCommandResult prepared_result;
        if (!GetRaidManager().ConfigureStartBarrier(
                actor, true, no_failures) ||
            !GetRaidManager().GetSnapshot(actor, &authorized) ||
            !SameStartOwnerSnapshot(initial, authorized) ||
            !GetRaidManager().PrepareStart(
                actor, &transition, &prepared_result)) {
            (void)GetRaidManager().ConfigureStartBarrier(
                actor, false, no_failures);
            delete pending;
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            return false;
        }

        try {
            pending->snapshot = authorized;
            pending->transition = transition;
        } catch (...) {
            (void)GetRaidManager().ConfigureStartBarrier(
                actor, false, no_failures);
            delete pending;
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            return false;
        }

        int32_t raid_id = pending->raid_id;
        uint32_t generation = 0u;
        int delay_seconds = pending->snapshot.policy.start_delay_seconds;
        bool inserted = false;
        {
            MutexGuard guard(&mutex_);
            if (pending_.find(raid_id) == pending_.end()) {
                generation = AllocateGenerationLocked();
                pending->generation = generation;
                try {
                    inserted = pending_.insert(
                        std::make_pair(raid_id, pending)).second;
                } catch (...) {
                    inserted = false;
                }
            }
        }
        if (!inserted) {
            (void)GetRaidManager().ConfigureStartBarrier(
                actor, false, no_failures);
            delete pending;
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            return false;
        }

        TimerQueue* const queue = G_TimerQueue();
        bool queued = queue != 0;
        if (queued) {
            try {
                queued = queue->InsertTimer(
                             kRaidTimerObjectType,
                             raid_id,
                             kRaidStartTimerMessage,
                             delay_seconds,
                             generation,
                             kRaidStartTimerSignature) == 0;
            } catch (...) {
                queued = false;
            }
        }
        if (!queued || !IsCurrent(raid_id, generation)) {
            Cancel(raid_id, true);
            result->SetFailure(
                static_cast<uint8_t>(RAID_COMMAND_ERROR_REJECTED));
            return false;
        }

        *snapshot = authorized;
        result->SetSuccess(0);
        return true;
    }

    void Cancel(int32_t raid_id, bool reset_barrier) {
        PendingRaidStart* released = 0;
        RaidUserIdentity leader;
        {
            MutexGuard guard(&mutex_);
            PendingMap::iterator it = pending_.find(raid_id);
            if (it == pending_.end()) {
                return;
            }
            PendingRaidStart* const pending = it->second;
            leader = pending->leader;
            pending->cancelled = true;
            if (!pending->executing) {
                released = pending;
                pending_.erase(it);
            }
        }
        delete released;
        if (reset_barrier && leader.IsValid()) {
            const std::vector<int32_t> no_failures;
            (void)GetRaidManager().ConfigureStartBarrier(
                leader, false, no_failures);
        }
    }

    bool HasMember(const RaidUserIdentity& member) {
        if (!member.IsValid()) {
            return false;
        }
        MutexGuard guard(&mutex_);
        for (PendingMap::const_iterator it = pending_.begin();
             it != pending_.end(); ++it) {
            const PendingRaidStart* const pending = it->second;
            if (!pending || pending->cancelled) {
                continue;
            }
            for (size_t index = 0u;
                 index < pending->snapshot.members.size(); ++index) {
                if (pending->snapshot.members[index].identity == member) {
                    return true;
                }
            }
        }
        return false;
    }

    int Complete(int32_t raid_id, uint32_t generation) {
        PendingRaidStart* pending = 0;
        {
            MutexGuard guard(&mutex_);
            PendingMap::iterator it = pending_.find(raid_id);
            if (it == pending_.end() || !it->second ||
                it->second->generation != generation ||
                it->second->executing || it->second->cancelled) {
                return 1;
            }
            pending = it->second;
            pending->executing = true;
        }

        CUser* users[kMaximumRaidMemberCount] = {};
        CInventory* live_inventories[kMaximumRaidMemberCount] = {};
        PacketGuard item_updates[kMaximumRaidMemberCount];
        PacketGuard started_state;
        RaidPhaseStartTransition phase_start;
        RaidPhaseRuntimeSnapshot phase_snapshot;
        RaidTimerNotificationBatch timer_notifications;
        RaidStateSyncNotificationBatch state_sync_notifications;
        bool ready = ValidateRaidPartyFormation(pending->snapshot) &&
                     started_state.get() != 0 &&
                     BuildRaidStateNotification(
                         *started_state.get(), 2, 0);

        for (size_t index = 0u;
             ready && index < pending->admission_count; ++index) {
            RaidAdmissionReservation& admission =
                pending->admissions[index];
            users[index] = ResolveActiveMember(admission.member);
            live_inventories[index] =
                users[index]
                    ? static_cast<CInventory*>(
                          users[index]->getCurCharacInvenW())
                    : 0;
            ready = live_inventories[index] != 0 &&
                    live_inventories[index]->transaction_state_equals(
                        admission.expected_inventory) &&
                    BuildInventoryUpdatePacket(
                        admission, &item_updates[index]);
        }
        const time_t phase_start_time = time(0);
        ready = ready && phase_start_time >= 0 &&
                PrepareRaidPhaseStart(
                    pending->raid_id,
                    static_cast<uint64_t>(phase_start_time),
                    &phase_start) &&
                GetPreparedRaidPhaseStartSnapshot(
                    phase_start, &phase_snapshot) &&
                BuildRaidTimerNotificationBatch(
                    phase_snapshot,
                    static_cast<uint64_t>(phase_start_time),
                    &timer_notifications) &&
                BuildRaidStateSyncNotificationBatch(
                    phase_snapshot,
                    &state_sync_notifications);
        if (!ready || IsCancelled(pending)) {
            AbortPreparedRaidPhaseStart(&phase_start);
            Finish(pending, true);
            return 1;
        }

        size_t committed_count = 0u;
        for (; committed_count < pending->admission_count;
             ++committed_count) {
            RaidAdmissionReservation& admission =
                pending->admissions[committed_count];
            if (IsCancelled(pending) ||
                !live_inventories[committed_count]
                     ->commit_prepared_transaction_state(
                         admission.expected_inventory,
                         admission.desired_inventory,
                         admission.committed_avatar_token,
                         admission.replaced_avatar_manager)) {
                break;
            }
        }

        const bool phase_committed =
            committed_count == pending->admission_count &&
            !IsCancelled(pending) &&
            CommitPreparedRaidPhaseStart(&phase_start);
        const bool committed = phase_committed &&
                               GetRaidManager().Commit(pending->transition);
        if (!committed) {
            if (phase_committed) {
                RollbackCommittedRaidPhaseStart(&phase_start);
            } else {
                AbortPreparedRaidPhaseStart(&phase_start);
            }
            RollbackCommitted(pending,
                              live_inventories,
                              committed_count);
            Finish(pending, true);
            return 1;
        }
        if (!FinalizeCommittedRaidPhaseStart(&phase_start)) {
            RollbackCommittedRaidPhaseStart(&phase_start);
            RollbackCommitted(pending,
                              live_inventories,
                              committed_count);
            Finish(pending, false);
            return 1;
        }

        for (size_t index = 0u;
             index < pending->admission_count; ++index) {
            RaidAdmissionReservation& admission =
                pending->admissions[index];
            const int remaining =
                admission.removed_item.get_add_info() -
                admission.item_count;
            cUserHistoryLog* const history =
                CUser_history_log(users[index]);
            if (history) {
                history->ItemDel(
                    static_cast<INVEN_TYPE>(1),
                    remaining > 0 ? remaining : 0,
                    admission.item_count,
                    admission.removed_item,
                    static_cast<eItemDelReason>(
                        kDungeonAdmissionItemDeleteReason));
            }
            (void)users[index]->Send(item_updates[index]);
            (void)users[index]->SaveInventory();
        }
        for (size_t index = 0u;
             index < pending->snapshot.members.size(); ++index) {
            CUser* const member =
                ResolveActiveMember(pending->snapshot.members[index]);
            if (member) {
                (void)member->Send(started_state);
                for (size_t packet_index = 0u;
                     packet_index < state_sync_notifications.size();
                     ++packet_index) {
                    PacketGuard* const sync_packet =
                        state_sync_notifications.packet(packet_index);
                    if (sync_packet) {
                        (void)member->Send(*sync_packet);
                    }
                }
                for (size_t packet_index = 0u;
                     packet_index < timer_notifications.size();
                     ++packet_index) {
                    PacketGuard* const timer_packet =
                        timer_notifications.packet(packet_index);
                    if (timer_packet) {
                        (void)member->Send(*timer_packet);
                    }
                }
            }
        }
        Finish(pending, false);
        return 1;
    }

private:
    typedef std::map<int32_t, PendingRaidStart*> PendingMap;

    bool StageAdmissions(const RaidRuntimeSnapshot& snapshot,
                         PendingRaidStart* pending) {
        if (!pending || snapshot.members.empty() ||
            snapshot.members.size() > kMaximumRaidMemberCount) {
            return false;
        }
        const uint32_t item_id = snapshot.policy.entry_cost_item_id;
        const uint32_t item_count = snapshot.policy.entry_cost_item_count;
        if ((item_id == 0u) != (item_count == 0u)) {
            return false;
        }
        if (item_id == 0u) {
            pending->admission_count = 0u;
            return true;
        }

        for (size_t index = 0u;
             index < snapshot.members.size(); ++index) {
            RaidAdmissionReservation& admission =
                pending->admissions[index];
            CUser* const user = ResolveActiveMember(snapshot.members[index]);
            CInventory* const live =
                user ? static_cast<CInventory*>(
                           user->getCurCharacInvenW())
                     : 0;
            if (!live) {
                return false;
            }
            const int slot = live->check_item_exist(
                static_cast<int>(item_id));
            if (slot < 0 ||
                !admission.expected_inventory.copy_transaction_state(
                    *live) ||
                !admission.desired_inventory.copy_transaction_state(
                    admission.expected_inventory)) {
                return false;
            }
            admission.desired_inventory.detach_transaction_observers();
            const Inven_Item& before =
                admission.expected_inventory.GetInvenSlot(1, slot);
            if (before.item_id_ != static_cast<int32_t>(item_id) ||
                before.get_add_info() < static_cast<int>(item_count)) {
                return false;
            }
            admission.member = snapshot.members[index];
            admission.inventory_slot = slot;
            admission.item_count = static_cast<int>(item_count);
            admission.removed_item = before;
            if (admission.desired_inventory.delete_item(
                    static_cast<INVEN_TYPE>(1),
                    slot,
                    admission.item_count,
                    static_cast<eItemDelReason>(
                        kDungeonAdmissionItemDeleteReason),
                    false) != 1 ||
                !admission.desired_inventory
                     .prepare_avatar_transaction_token(
                         admission.committed_avatar_token)) {
                return false;
            }
        }
        pending->admission_count = snapshot.members.size();
        return true;
    }

    uint32_t AllocateGenerationLocked() {
        if (next_generation_ == 0u ||
            next_generation_ > static_cast<uint32_t>(INT_MAX)) {
            next_generation_ = 1u;
        }
        return next_generation_++;
    }

    bool IsCurrent(int32_t raid_id, uint32_t generation) {
        MutexGuard guard(&mutex_);
        PendingMap::const_iterator it = pending_.find(raid_id);
        return it != pending_.end() && it->second &&
               it->second->generation == generation &&
               !it->second->cancelled;
    }

    bool IsCancelled(PendingRaidStart* pending) {
        MutexGuard guard(&mutex_);
        PendingMap::const_iterator it = pending_.find(
            pending ? pending->raid_id : 0);
        return !pending || it == pending_.end() ||
               it->second != pending || pending->cancelled;
    }

    void RollbackCommitted(
        PendingRaidStart* pending,
        CInventory* const* live_inventories,
        size_t committed_count) {
        while (pending && committed_count > 0u) {
            --committed_count;
            RaidAdmissionReservation& admission =
                pending->admissions[committed_count];
            CInventory* const live = live_inventories[committed_count];
            if (live) {
                (void)live->rollback_prepared_transaction_state(
                    admission.desired_inventory,
                    admission.expected_inventory,
                    admission.committed_avatar_token,
                    admission.replaced_avatar_manager);
            }
        }
    }

    void Finish(PendingRaidStart* pending, bool reset_barrier) {
        if (!pending) {
            return;
        }
        RaidUserIdentity leader = pending->leader;
        bool owned = false;
        {
            MutexGuard guard(&mutex_);
            PendingMap::iterator it = pending_.find(pending->raid_id);
            if (it != pending_.end() && it->second == pending) {
                pending_.erase(it);
                owned = true;
            }
        }
        if (owned) {
            delete pending;
        }
        if (reset_barrier && leader.IsValid()) {
            const std::vector<int32_t> no_failures;
            (void)GetRaidManager().ConfigureStartBarrier(
                leader, false, no_failures);
        }
    }

    Mutex mutex_;
    PendingMap pending_;
    uint32_t next_generation_;

    RaidStartCoordinator(const RaidStartCoordinator&);
    RaidStartCoordinator& operator=(const RaidStartCoordinator&);
};

RaidStartCoordinator g_raid_start_coordinator;

}  // namespace

bool ReserveAndScheduleRaidStart(CUser* leader,
                                 RaidRuntimeSnapshot* snapshot,
                                 RaidCommandResult* result) {
    return g_raid_start_coordinator.Reserve(leader, snapshot, result);
}

void CancelRaidStart(int32_t raid_id) {
    g_raid_start_coordinator.Cancel(raid_id, false);
}

void AbortRaidStart(int32_t raid_id) {
    g_raid_start_coordinator.Cancel(raid_id, true);
}

bool HasPendingRaidStart(const RaidUserIdentity& member) {
    return g_raid_start_coordinator.HasMember(member);
}

bool ShouldBlockCommandDuringRaidStart(CUser* user, uint16_t command_id) {
    return command_id !=
               static_cast<uint16_t>(ENUM_CMDPACKET_LEAVE_RAID) &&
           HasPendingRaidStart(MakeIdentity(user));
}

int CompleteScheduledRaidStart(int32_t raid_id, uint32_t generation) {
    if (raid_id <= 0 || generation == 0u) {
        return 1;
    }
    return g_raid_start_coordinator.Complete(
        raid_id, generation);
}

}  // namespace raid
