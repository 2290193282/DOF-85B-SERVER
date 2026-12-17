#include "old_game/dungeon/raid/raid_progress_service.h"

#include <new>
#include <stdint.h>
#include <time.h>
#include <vector>

#include "common/manager/global_lifecycle.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_game/dungeon/raid/raid_manager.h"
#include "old_game/dungeon/raid/raid_party_formation_runtime.h"
#include "old_game/dungeon/raid/raid_phase_result_service.h"
#include "old_game/dungeon/raid/raid_phase_runtime_store.h"
#include "old_game/dungeon/raid/raid_state_notification_protocol.h"
#include "old_game/dungeon/raid/raid_state_sync_notification.h"
#include "old_game/dungeon/raid/raid_timer_notification_lifecycle.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/party.h"
#include "old_game/world/region/game_world.h"

namespace raid {
namespace {

// Wire encoding mirrored from raid_state_sync_notification.cpp.
const int32_t kWireDungeonStateOpen = 0;
const int32_t kWireDungeonStateClose = 1;
const int32_t kWireDungeonStateHide = 2;
const int32_t kWireDungeonStateClear = 3;

bool ProjectDungeonState(const std::string& state, int32_t* wire_state) {
    if (!wire_state) {
        return false;
    }
    if (state == "open") {
        *wire_state = kWireDungeonStateOpen;
    } else if (state == "close") {
        *wire_state = kWireDungeonStateClose;
    } else if (state == "hide") {
        *wire_state = kWireDungeonStateHide;
    } else if (state == "clear") {
        *wire_state = kWireDungeonStateClear;
    } else {
        return false;
    }
    return true;
}

RaidUserIdentity MakeProgressUserIdentity(CUser* user) {
    if (!user) {
        return RaidUserIdentity();
    }
    return RaidUserIdentity(user->get_acc_id(), user->get_charac_no(-1));
}

CUser* ResolveActiveMember(const RaidMember& member) {
    GameWorld* const world = G_GameWorld();
    if (!world || member.identity.account_id <= 0) {
        return 0;
    }
    CUser* const user = world->find_user_from_world_byaccid(
        static_cast<unsigned int>(member.identity.account_id));
    return user && user->get_charac_no(-1) == member.identity.character_id
               ? user
               : 0;
}

void SendToMembers(const RaidRuntimeSnapshot& raid, PacketGuard& packet) {
    for (size_t index = 0u; index < raid.members.size(); ++index) {
        CUser* const user = ResolveActiveMember(raid.members[index]);
        if (user) {
            (void)user->Send(packet);
        }
    }
}

// Full board republication.  Reserved for discrete lifecycle/phase
// transitions: replaying the phase movie symbols there is the intended
// client behavior, unlike the periodic tick where a full push would
// retrigger the movie widget every interval.
void PublishBoardProjection(const RaidRuntimeSnapshot& raid,
                            const RaidPhaseRuntimeSnapshot& phase,
                            uint64_t now_seconds) {
    RaidStateSyncNotificationBatch sync;
    if (BuildRaidStateSyncNotificationBatch(phase, &sync)) {
        for (size_t index = 0u; index < sync.size(); ++index) {
            PacketGuard* const packet = sync.packet(index);
            if (packet) {
                SendToMembers(raid, *packet);
            }
        }
    }
    RaidTimerNotificationBatch timers;
    if (BuildRaidTimerNotificationBatch(phase, now_seconds, &timers)) {
        for (size_t index = 0u; index < timers.size(); ++index) {
            PacketGuard* const packet = timers.packet(index);
            if (packet) {
                SendToMembers(raid, *packet);
            }
        }
    }
}

const RaidDungeonRuntimeSnapshot* FindDungeon(
    const RaidPhaseRuntimeSnapshot& phase,
    int32_t dungeon_index) {
    for (size_t index = 0u; index < phase.dungeons.size(); ++index) {
        if (phase.dungeons[index].dungeon_index == dungeon_index) {
            return &phase.dungeons[index];
        }
    }
    return 0;
}

const RaidSymbolRuntimeSnapshot* FindSymbol(
    const RaidPhaseRuntimeSnapshot& phase,
    const std::string& symbol) {
    for (size_t index = 0u; index < phase.symbols.size(); ++index) {
        if (phase.symbols[index].symbol == symbol) {
            return &phase.symbols[index];
        }
    }
    return 0;
}

void PublishDungeonStateDeltas(const RaidRuntimeSnapshot& raid,
                               const RaidPhaseRuntimeSnapshot& before,
                               const RaidPhaseRuntimeSnapshot& after) {
    for (size_t index = 0u; index < after.dungeons.size(); ++index) {
        const RaidDungeonRuntimeSnapshot& current = after.dungeons[index];
        const RaidDungeonRuntimeSnapshot* const previous =
            FindDungeon(before, current.dungeon_index);
        if (previous && previous->state == current.state) {
            continue;
        }
        int32_t wire_state = 0;
        if (!ProjectDungeonState(current.state, &wire_state)) {
            continue;
        }
        PacketGuard packet;
        if (!packet.get() ||
            !BuildRaidChangeDungeonStateNotification(
                *packet.get(), current.dungeon_index, wire_state)) {
            continue;
        }
        SendToMembers(raid, packet);
    }
}

void PublishSymbolDeltas(const RaidRuntimeSnapshot& raid,
                         const RaidPhaseRuntimeSnapshot& before,
                         const RaidPhaseRuntimeSnapshot& after) {
    std::vector<RaidSymbolValue> changed;
    try {
        for (size_t index = 0u; index < after.symbols.size(); ++index) {
            const RaidSymbolRuntimeSnapshot& current = after.symbols[index];
            const RaidSymbolRuntimeSnapshot* const previous =
                FindSymbol(before, current.symbol);
            if (previous && previous->value == current.value) {
                continue;
            }
            if (current.symbol_id <= 0) {
                continue;
            }
            RaidSymbolValue value;
            value.symbol_id = current.symbol_id;
            value.symbol_value = current.value;
            changed.push_back(value);
        }
    } catch (const std::bad_alloc&) {
        return;
    }
    if (changed.empty()) {
        return;
    }
    PacketGuard packet;
    if (!packet.get() ||
        !BuildRaidSetSymbolNotification(
            *packet.get(), &changed[0], changed.size())) {
        return;
    }
    SendToMembers(raid, packet);
}

bool TimersDiffer(const RaidPhaseRuntimeSnapshot& before,
                  const RaidPhaseRuntimeSnapshot& after) {
    if (before.timers.size() != after.timers.size()) {
        return true;
    }
    for (size_t index = 0u; index < after.timers.size(); ++index) {
        const RaidTimerRuntimeSnapshot& current = after.timers[index];
        const RaidTimerRuntimeSnapshot& previous = before.timers[index];
        if (current.timer_type != previous.timer_type ||
            current.dungeon_index != previous.dungeon_index ||
            current.deadline_seconds != previous.deadline_seconds) {
            return true;
        }
    }
    return false;
}

void PublishTimerProjection(const RaidRuntimeSnapshot& raid,
                            const RaidPhaseRuntimeSnapshot& phase,
                            uint64_t now_seconds) {
    RaidTimerNotificationBatch timers;
    if (!BuildRaidTimerNotificationBatch(phase, now_seconds, &timers)) {
        return;
    }
    for (size_t index = 0u; index < timers.size(); ++index) {
        PacketGuard* const packet = timers.packet(index);
        if (packet) {
            SendToMembers(raid, *packet);
        }
    }
}

// Delta board publication: emits only what changed between two revisions of
// the same phase so the periodic tick stays silent while the runtime is
// stable.  Timer batches are small and idempotent on the target client, so
// timer changes republish the full timer projection.
void PublishBoardDelta(const RaidRuntimeSnapshot& raid,
                       const RaidPhaseRuntimeSnapshot& before,
                       const RaidPhaseRuntimeSnapshot& after,
                       uint64_t now_seconds) {
    if (after.lifecycle != RAID_PHASE_RUNNING &&
        after.lifecycle != RAID_PHASE_BREAK) {
        return;
    }
    if (before.lifecycle != after.lifecycle ||
        before.phase_index != after.phase_index) {
        PublishBoardProjection(raid, after, now_seconds);
        return;
    }
    if (before.instance_revision == after.instance_revision) {
        return;
    }
    PublishDungeonStateDeltas(raid, before, after);
    PublishSymbolDeltas(raid, before, after);
    if (TimersDiffer(before, after)) {
        PublishTimerProjection(raid, after, now_seconds);
    }
}

}  // namespace

bool OnPartyDungeonResult(CParty* party, int dungeon_index, bool cleared) {
    if (!party || !cleared || dungeon_index <= 0) {
        return false;
    }
    RaidRuntimeSnapshot raid;
    bool found = false;
    for (int seat = 0; seat <= 3 && !found; ++seat) {
        CUser* const member = party->get_user(seat);
        if (member) {
            found = GetRaidManager().GetSnapshot(
                MakeProgressUserIdentity(member), &raid);
        }
    }
    if (!found || raid.state != RAID_LIFECYCLE_STARTED) {
        return false;
    }
    const uint64_t now_seconds = static_cast<uint64_t>(time(0));
    RaidPhaseRuntimeSnapshot before;
    if (!GetRaidPhaseRuntimeSnapshot(raid.raid_id, &before) ||
        before.lifecycle != RAID_PHASE_RUNNING) {
        return false;
    }
    const RaidDungeonRuntimeSnapshot* dungeon = 0;
    for (size_t index = 0u; index < before.dungeons.size(); ++index) {
        if (before.dungeons[index].dungeon_index == dungeon_index &&
            before.dungeons[index].phase_index == before.phase_index) {
            dungeon = &before.dungeons[index];
            break;
        }
    }
    if (!dungeon || dungeon->state != "open") {
        return false;
    }
    // The status-board symbol is completed clears. The phase runtime owns
    // the increment and the PVF threshold transition in one mutation.
    const RaidPhaseEventResult result = dungeon_index == 218
        ? ReportRaidEnergyClear(raid.raid_id,
              party->battle_field().CountRandomizedObjectsInState(18865, 1, 3), now_seconds)
        : ReportRaidDungeonClear(raid.raid_id, dungeon_index, now_seconds);
    if (result != RAID_PHASE_EVENT_APPLIED) {
        return false;
    }
    RecordRaidPhaseClear(party, raid, before);
    RaidPhaseRuntimeSnapshot after;
    if (GetRaidPhaseRuntimeSnapshot(raid.raid_id, &after)) {
        PublishBoardDelta(raid, before, after, now_seconds);
    }
    return true;
}

bool CanPartyEnterDungeon(CParty* party, int dungeon_index) {
    if (!party || !party->getManager() || dungeon_index <= 0) return false;
    RaidRuntimeSnapshot owner;
    if (!GetRaidManager().GetSnapshot(MakeProgressUserIdentity(party->getManager()), &owner) ||
        owner.state != RAID_LIFECYCLE_STARTED) return false;
    if (!IsRaidPartyFormationConsistent(party, owner)) return false;
    CDataManager* const data = G_CDataManager();
    const CDungeon* const definition = data ? data->find_dungeon(dungeon_index) : 0;
    if (!definition || !definition->isRaidDungeon() ||
        definition->get_min_level() <= 0) return false;
    for (int seat = 0; seat < 4; ++seat) {
        CUser* const user = party->get_user(seat);
        if (!user) continue;
        // Native CMD15 permits a small level gap for opening ordinary map
        // selection. Raid admission must enforce the DGN minimum for every
        // actual teammate, not just CParty::dungeon_start's manager check.
        if (user->get_charac_level() < definition->get_min_level()) return false;
        RaidRuntimeSnapshot member;
        if (!GetRaidManager().GetSnapshot(MakeProgressUserIdentity(user), &member) ||
            member.raid_id != owner.raid_id || member.state != RAID_LIFECYCLE_STARTED)
            return false;
    }
    RaidPhaseRuntimeSnapshot phase;
    if (!GetRaidPhaseRuntimeSnapshot(owner.raid_id, &phase) ||
        phase.lifecycle != RAID_PHASE_RUNNING ||
        static_cast<uint64_t>(time(0)) >= phase.phase_deadline_seconds) return false;
    const RaidDungeonRuntimeSnapshot* dungeon = FindDungeon(phase, dungeon_index);
    return dungeon && dungeon->phase_index == phase.phase_index && dungeon->state == "open";
}

bool HandleRaidEnergySymbol(CUser* user, int symbol, int amount, unsigned char operation) {
    // Native CMD663 = i32 symbol, i32 operand, u8 operation (2 = subtract).
    // Never expose arbitrary Raid symbol writes to a client.
    if (!user || user->get_state() != 5 || symbol != 110 || operation != 2 ||
        (amount != 100 && amount != 2000)) return false;
    CParty* const party = user->GetParty();
    const CDungeon* const dungeon = party ? party->battle_field().get_dungeon() : 0;
    if (!dungeon || party->battle_field().get_dungeon_index() != 218 ||
        !CanPartyEnterDungeon(party, 218)) return false;
    // The large-device 20% is credited by authoritative dungeon completion,
    // not a client-controlled scalar. The report itself is acknowledged by
    // the later NOTI582; no independent second reduction is performed here.
    if (amount == 2000) return true;
    int state = 0;
    CBattle_Field& field = party->battle_field();
    if (!field.GetRandomizedObjectStateInCurrentRoom(18865, 1, &state)) return false;
    if (state == 3) return true; // duplicate report from another party client
    if (state != 1) return false; // must actually have been emitted to this room
    RaidRuntimeSnapshot owner;
    RaidPhaseRuntimeSnapshot before, after;
    const uint64_t now = static_cast<uint64_t>(time(0));
    if (!GetRaidManager().GetSnapshot(MakeProgressUserIdentity(user), &owner) ||
        !GetRaidPhaseRuntimeSnapshot(owner.raid_id, &before) ||
        ReportRaidEnergyDevice(owner.raid_id, now) != RAID_PHASE_EVENT_APPLIED) return false;
    field.SetRidableObjectState(18865, static_cast<eRidableObjectState>(3));
    if (GetRaidPhaseRuntimeSnapshot(owner.raid_id, &after)) PublishBoardDelta(owner, before, after, now);
    return true;
}

void OnRaidPhaseTick() {
    TickRaidPhaseDeliveries(static_cast<uint64_t>(time(0)));
    std::vector<RaidRuntimeSnapshot> raids;
    try {
        if (GetRaidManager().GetAllSnapshots(&raids) == 0u) {
            return;
        }
    } catch (const std::bad_alloc&) {
        return;
    }
    const uint64_t now_seconds = static_cast<uint64_t>(time(0));
    for (size_t index = 0u; index < raids.size(); ++index) {
        if (raids[index].state != RAID_LIFECYCLE_STARTED) {
            continue;
        }
        RaidPhaseRuntimeSnapshot before;
        RaidPhaseRuntimeSnapshot after;
        if (!GetRaidPhaseRuntimeSnapshot(raids[index].raid_id, &before)) continue;
        if (before.lifecycle == RAID_PHASE_BREAK &&
            !IsRaidPhaseResultComplete(raids[index].raid_id, before.phase_index) &&
            !ResetRaidBreakDeadline(raids[index].raid_id, now_seconds, &before)) continue;
        if (!AdvanceRaidPhaseRuntimeAndGetSnapshot(
                raids[index].raid_id, now_seconds, &after)) {
            continue;
        }
        PublishBoardDelta(raids[index], before, after, now_seconds);
        ProcessRaidPhaseResult(raids[index], after, now_seconds);
    }
}

}  // namespace raid
