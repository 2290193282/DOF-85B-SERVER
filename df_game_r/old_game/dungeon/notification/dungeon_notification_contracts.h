#ifndef OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_DUNGEON_NOTIFICATION_CONTRACTS_H_
#define OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_DUNGEON_NOTIFICATION_CONTRACTS_H_

#include <stdint.h>

class PacketBuf;

namespace dungeon {
namespace notification {

// NOTI601: i32 config key, u8 progress index, i32 route mask.
struct SequentialDungeonInfoNotification {
    int32_t config_key;
    uint8_t progress_index;
    int32_t route_mask;
};

bool ReadSequentialDungeonInfoNotification(
    PacketBuf& packet,
    SequentialDungeonInfoNotification* notification);

// Builds the complete NOTI601 server packet.  The runtime owner must supply
// the three authoritative values; this codec deliberately owns no state.
bool BuildSequentialDungeonInfoNotification(
    PacketBuf& packet,
    const SequentialDungeonInfoNotification& notification);

// NOTI602: i32 dungeon index followed by i32 start time.
struct DungeonClearLimitTimeStartNotification {
    int32_t dungeon_index;
    int32_t start_time;
};

bool ReadDungeonClearLimitTimeStartNotification(
    PacketBuf& packet,
    DungeonClearLimitTimeStartNotification* notification);

// NOTI296: the same five i32 fields as a NOTI29 randomized-object row.
// Keep the existing public field names/layout; the semantic writer is shared
// with NOTI29 in ridable_object_spawn_wire.h.
struct RidableObjectSpawnNotification {
    int32_t spawn_value_0;  // map-space pixel X
    int32_t spawn_value_1;  // map-space pixel Y
    int32_t spawn_value_2;  // monster/passive-object template ID
    int32_t spawn_value_3;  // PVF team
    int32_t spawn_value_4;  // PVF object kind: 0 monster, 1 passive; not state
};

bool BuildRidableObjectSpawnNotification(
    PacketBuf& packet,
    const RidableObjectSpawnNotification& notification);

// NOTI298: i32 dungeon index followed by u8 open flag.
struct DungeonInoutMessageNotification {
    int32_t dungeon_index;
    uint8_t is_open;
};

bool BuildDungeonInoutMessageNotification(
    PacketBuf& packet,
    const DungeonInoutMessageNotification& notification);

// NOTI312: i32 gate value followed by u8 completion state.
struct CompleteConditionPassGateNotification {
    int32_t gate_value;
    uint8_t completion_state;
};

bool BuildCompleteConditionPassGateNotification(
    PacketBuf& packet,
    const CompleteConditionPassGateNotification& notification);

// NOTI623: u8 count followed by two i32 counters.
struct QuestDungeonClearCountNotification {
    uint8_t count;
    int32_t clear_count;
    int32_t limit_count;
};

bool ReadQuestDungeonClearCountNotification(
    PacketBuf& packet,
    QuestDungeonClearCountNotification* notification);

// NOTI636: i32 next dungeon id followed by i32 difficulty.
struct LinkedDungeonInfoNotification {
    int32_t next_dungeon_id;
    int32_t difficulty;
};

bool ReadLinkedDungeonInfoNotification(
    PacketBuf& packet,
    LinkedDungeonInfoNotification* notification);

// Builds the complete NOTI636 server packet from an already resolved linked
// dungeon transition.  PVF lookup and send timing remain runtime concerns.
bool BuildLinkedDungeonInfoNotification(
    PacketBuf& packet,
    const LinkedDungeonInfoNotification& notification);

// NOTI759: one unsigned 16-bit enter count.
struct RacingDungeonEnterCountNotification {
    uint16_t enter_count;
};

bool ReadRacingDungeonEnterCountNotification(
    PacketBuf& packet,
    RacingDungeonEnterCountNotification* notification);

// NOTI906: u8 count, i32 clear count, and two u16 dungeon coordinates.
struct DungeonEnterCountInfoInAccountNotification {
    uint8_t count;
    int32_t clear_count;
    uint16_t dungeon_index;
    uint16_t difficulty;
};

bool ReadDungeonEnterCountInfoInAccountNotification(
    PacketBuf& packet,
    DungeonEnterCountInfoInAccountNotification* notification);

}  // namespace notification
}  // namespace dungeon

#endif  // OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_DUNGEON_NOTIFICATION_CONTRACTS_H_
