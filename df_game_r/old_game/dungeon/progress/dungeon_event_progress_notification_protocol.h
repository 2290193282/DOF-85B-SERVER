#ifndef OLDSRV_OLD_GAME_DUNGEON_PROGRESS_DUNGEON_EVENT_PROGRESS_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_PROGRESS_DUNGEON_EVENT_PROGRESS_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace dungeon_event_progress_notification_protocol {

enum {
    kMaximumEventDungeonRankEntries = 255,
    kMaximumEventDungeonRankNameBytes = 127,
    kMaximumConditionPassGateEntries = 255,
};

struct EventDungeonTopRankRecord {
    uint16_t rank_index;
    uint8_t value_02;
    uint8_t state_03;
    uint8_t value_04;
    int32_t score;
    const char* name_cp936;
    size_t name_length;
};

struct ConditionPassGateBlob {
    const uint8_t* bytes;
    size_t length;
};

bool BuildDimensionSpaceInfoNotification(PacketGuard& destination,
                                         bool enabled);

bool BuildEventDungeonTopRankInfoNotification(
    PacketGuard& destination,
    const EventDungeonTopRankRecord* records,
    size_t record_count,
    bool has_tail_value,
    int32_t tail_value);

bool BuildConditionPassGateInfoNotification(
    PacketGuard& destination,
    const ConditionPassGateBlob* entries,
    size_t entry_count);

bool BuildDungeonEnterCountInfoNotification(PacketGuard& destination,
                                            uint16_t dungeon_index,
                                            uint8_t enter_count);

}  // namespace dungeon_event_progress_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_PROGRESS_DUNGEON_EVENT_PROGRESS_NOTIFICATION_PROTOCOL_H_
