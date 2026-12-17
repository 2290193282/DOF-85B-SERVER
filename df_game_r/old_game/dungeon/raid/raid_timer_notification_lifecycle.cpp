#include "old_game/dungeon/raid/raid_timer_notification_lifecycle.h"

#include <limits.h>
#include <new>

#include "infra/network/packet/packet_guard.h"
#include "old_game/dungeon/raid/raid_phase_runtime.h"
#include "old_game/dungeon/raid/raid_state_notification_protocol.h"

namespace raid {
namespace {

void DeletePackets(std::vector<PacketGuard*>* packets) {
    if (!packets) {
        return;
    }
    for (size_t index = 0u; index < packets->size(); ++index) {
        delete (*packets)[index];
    }
    packets->clear();
}

bool ProjectDeadline(uint64_t deadline_seconds,
                     uint64_t now_seconds,
                     int32_t* end_epoch_seconds,
                     int32_t* remaining_seconds) {
    if (!end_epoch_seconds || !remaining_seconds ||
        deadline_seconds <= now_seconds ||
        deadline_seconds > static_cast<uint64_t>(INT_MAX)) {
        return false;
    }
    const uint64_t remaining = deadline_seconds - now_seconds;
    if (remaining == 0u ||
        remaining > static_cast<uint64_t>(INT_MAX / 1000)) {
        return false;
    }
    *end_epoch_seconds = static_cast<int32_t>(deadline_seconds);
    *remaining_seconds = static_cast<int32_t>(remaining);
    return true;
}

bool AppendSetTimer(std::vector<PacketGuard*>* packets,
                    int32_t timer_key0,
                    int32_t timer_key1,
                    int32_t end_epoch_seconds,
                    int32_t duration_seconds) {
    if (!packets) {
        return false;
    }
    PacketGuard* const packet = new (std::nothrow) PacketGuard;
    if (!packet || !packet->get() ||
        !BuildRaidSetTimerNotification(*packet->get(),
                                       timer_key0,
                                       timer_key1,
                                       end_epoch_seconds,
                                       duration_seconds)) {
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

bool AppendRemainTime(std::vector<PacketGuard*>* packets,
                      uint8_t timer_type,
                      int32_t remaining_seconds) {
    if (!packets) {
        return false;
    }
    PacketGuard* const packet = new (std::nothrow) PacketGuard;
    if (!packet || !packet->get() ||
        !BuildRaidRemainTimeNotification(*packet->get(),
                                         timer_type,
                                         remaining_seconds)) {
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

RaidTimerNotificationBatch::RaidTimerNotificationBatch() : packets_() {}

RaidTimerNotificationBatch::~RaidTimerNotificationBatch() { Clear(); }

size_t RaidTimerNotificationBatch::size() const { return packets_.size(); }

PacketGuard* RaidTimerNotificationBatch::packet(size_t index) {
    return index < packets_.size() ? packets_[index] : 0;
}

void RaidTimerNotificationBatch::Clear() { DeletePackets(&packets_); }

bool BuildRaidTimerNotificationBatch(
    const RaidPhaseRuntimeSnapshot& snapshot,
    uint64_t now_seconds,
    RaidTimerNotificationBatch* batch) {
    if (!batch || snapshot.raid_id <= 0 ||
        now_seconds < snapshot.current_time_seconds) {
        return false;
    }

    RaidTimerNotificationBatch::PacketList staged;
    if (snapshot.lifecycle == RAID_PHASE_CLEARED ||
        snapshot.lifecycle == RAID_PHASE_TIMED_OUT) {
        batch->Clear();
        return true;
    }
    if (snapshot.lifecycle != RAID_PHASE_RUNNING &&
        snapshot.lifecycle != RAID_PHASE_BREAK) {
        return false;
    }

    const uint64_t global_deadline =
        snapshot.lifecycle == RAID_PHASE_RUNNING
            ? snapshot.phase_deadline_seconds
            : snapshot.break_deadline_seconds;
    const uint8_t remaining_timer_type =
        snapshot.lifecycle == RAID_PHASE_RUNNING ? 0u : 1u;
    int32_t global_end = 0;
    int32_t global_remaining = 0;
    if (!ProjectDeadline(global_deadline,
                         now_seconds,
                         &global_end,
                         &global_remaining) ||
        !AppendSetTimer(&staged,
                        0,
                        0,
                        global_end,
                        global_remaining)) {
        DeletePackets(&staged);
        return false;
    }

    if (snapshot.lifecycle == RAID_PHASE_RUNNING) {
        for (size_t index = 0u; index < snapshot.timers.size(); ++index) {
            const RaidTimerRuntimeSnapshot& timer = snapshot.timers[index];
            int32_t end_epoch_seconds = 0;
            int32_t remaining_seconds = 0;
            if (timer.timer_type <= 0 || timer.dungeon_index <= 0 ||
                !ProjectDeadline(timer.deadline_seconds,
                                 now_seconds,
                                 &end_epoch_seconds,
                                 &remaining_seconds) ||
                !AppendSetTimer(&staged,
                                timer.timer_type,
                                timer.dungeon_index,
                                end_epoch_seconds,
                                remaining_seconds)) {
                DeletePackets(&staged);
                return false;
            }
        }
    }
    if (!AppendRemainTime(&staged,
                          remaining_timer_type,
                          global_remaining)) {
        DeletePackets(&staged);
        return false;
    }

    batch->Clear();
    batch->packets_.swap(staged);
    return true;
}

}  // namespace raid
