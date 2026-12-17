#include "old_game/dungeon/raid/raid_state_sync_notification.h"

#include <new>

#include "infra/network/packet/packet_guard.h"
#include "old_game/dungeon/raid/raid_phase_runtime.h"
#include "old_game/dungeon/raid/raid_state_notification_protocol.h"

namespace raid {
namespace {

// Client-proven status-board dungeon states: the target renders and admits
// parties only for 0, hides 2 entirely and draws the timer gauge for 1 and 3.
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

void DeletePackets(std::vector<PacketGuard*>* packets) {
    if (!packets) {
        return;
    }
    for (size_t index = 0u; index < packets->size(); ++index) {
        delete (*packets)[index];
    }
    packets->clear();
}

bool AppendDungeonStates(const RaidPhaseRuntimeSnapshot& snapshot,
                         std::vector<PacketGuard*>* packets) {
    if (!packets || snapshot.dungeons.empty()) {
        return false;
    }
    std::vector<RaidDungeonStateEntry> entries;
    try {
        entries.reserve(snapshot.dungeons.size());
        for (size_t index = 0u; index < snapshot.dungeons.size(); ++index) {
            RaidDungeonStateEntry entry;
            entry.dungeon_id = snapshot.dungeons[index].dungeon_index;
            if (!ProjectDungeonState(snapshot.dungeons[index].state,
                                     &entry.dungeon_state)) {
                return false;
            }
            entries.push_back(entry);
        }
    } catch (const std::bad_alloc&) {
        return false;
    }

    PacketGuard* const packet = new (std::nothrow) PacketGuard;
    if (!packet || !packet->get() ||
        !BuildRaidDungeonStateNotification(*packet->get(),
                                           &entries[0],
                                           entries.size())) {
        delete packet;
        return false;
    }
    try {
        packets->push_back(packet);
        return true;
    } catch (const std::bad_alloc&) {
        delete packet;
        return false;
    }
}

bool AppendSymbols(const RaidPhaseRuntimeSnapshot& snapshot,
                   std::vector<PacketGuard*>* packets) {
    if (!packets || snapshot.symbols.empty()) {
        return false;
    }
    std::vector<RaidSymbolValue> symbols;
    try {
        symbols.reserve(snapshot.symbols.size());
        for (size_t index = 0u; index < snapshot.symbols.size(); ++index) {
            RaidSymbolValue value;
            value.symbol_id = snapshot.symbols[index].symbol_id;
            value.symbol_value = snapshot.symbols[index].value;
            if (value.symbol_id <= 0) {
                return false;
            }
            symbols.push_back(value);
        }
    } catch (const std::bad_alloc&) {
        return false;
    }

    PacketGuard* const packet = new (std::nothrow) PacketGuard;
    if (!packet || !packet->get() ||
        !BuildRaidSetSymbolNotification(*packet->get(),
                                        &symbols[0],
                                        symbols.size())) {
        delete packet;
        return false;
    }
    try {
        packets->push_back(packet);
        return true;
    } catch (const std::bad_alloc&) {
        delete packet;
        return false;
    }
}

}  // namespace

RaidStateSyncNotificationBatch::RaidStateSyncNotificationBatch() : packets_() {}

RaidStateSyncNotificationBatch::~RaidStateSyncNotificationBatch() { Clear(); }

size_t RaidStateSyncNotificationBatch::size() const { return packets_.size(); }

PacketGuard* RaidStateSyncNotificationBatch::packet(size_t index) {
    return index < packets_.size() ? packets_[index] : 0;
}

void RaidStateSyncNotificationBatch::Clear() { DeletePackets(&packets_); }

bool BuildRaidStateSyncNotificationBatch(
    const RaidPhaseRuntimeSnapshot& snapshot,
    RaidStateSyncNotificationBatch* batch) {
    if (!batch || snapshot.raid_id <= 0 ||
        (snapshot.lifecycle != RAID_PHASE_RUNNING &&
         snapshot.lifecycle != RAID_PHASE_BREAK)) {
        return false;
    }

    RaidStateSyncNotificationBatch::PacketList staged;
    if (!AppendDungeonStates(snapshot, &staged) ||
        !AppendSymbols(snapshot, &staged)) {
        DeletePackets(&staged);
        return false;
    }

    batch->Clear();
    batch->packets_.swap(staged);
    return true;
}

}  // namespace raid
