#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_TOPOLOGY_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_TOPOLOGY_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

class PacketBuf;

namespace raid {

// Target-client member projection shared by NOTI589/590.  The final three
// values are preserved as target wire fields; their business meaning is not
// inferred from the 86JP reference and production callers keep them zero.
struct RaidTopologyMember {
    RaidTopologyMember();

    uint16_t user_id;
    uint32_t character_id;
    std::string character_name_cp936;
    uint32_t job;
    uint8_t grow_type;
    uint16_t party_group;
    uint32_t reserved_value_00;
    uint32_t reserved_value_01;
    uint8_t reserved_state;
};

struct RaidTopologySnapshot {
    RaidTopologySnapshot();

    int32_t raid_id;
    std::string raid_name_cp936;
    int32_t reserved_value_00;
    int32_t raid_state;
    int32_t state_argument;
    int32_t reserved_value_01;
    RaidTopologyMember leader;
    std::vector<RaidTopologyMember> members;
};

struct RaidWaitingMember {
    RaidWaitingMember();

    uint16_t user_id;
    int32_t party_group;
};

enum RaidTopologyModifyOperation {
    RAID_TOPOLOGY_CREATE_OR_REFRESH = 0,
    RAID_TOPOLOGY_REMOVE = 1,
    RAID_TOPOLOGY_UPDATE_OBJECT = 2,
    RAID_TOPOLOGY_UPDATE_MEMBERS = 3,
};

enum RaidWaitingModifyOperation {
    RAID_WAITING_ADD = 0,
    RAID_WAITING_REMOVE = 1,
};

// NOTI589: i32 count followed by complete Raid object/member-list pairs.
bool BuildRaidListNotification(
    PacketBuf& destination,
    const RaidTopologySnapshot* raids,
    size_t raid_count);

// NOTI590 operation tails are exact target branches:
//   0 = full object + member list, 1 = no tail,
//   2 = object only, 3 = member list only.
bool BuildRaidModifyNotification(
    PacketBuf& destination,
    int32_t raid_id,
    RaidTopologyModifyOperation operation,
    const RaidTopologySnapshot* raid);

// NOTI591: i32 count, then count {u16 user_id, i32 party_group} rows.
bool BuildRaidWaitingListNotification(
    PacketBuf& destination,
    const RaidWaitingMember* members,
    size_t member_count);

// NOTI592: u8 operation, u16 user_id, and operation 0 alone carries an i32
// party_group tail.
bool BuildRaidWaitingModifyNotification(
    PacketBuf& destination,
    RaidWaitingModifyOperation operation,
    const RaidWaitingMember& member);

// NOTI593 has an empty body.  It is the only target-registered start-topology
// notification; NOTI594 is an enum tombstone in this client and intentionally
// has no builder.
bool BuildPrepareStartRaidNotification(PacketBuf& destination);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_TOPOLOGY_NOTIFICATION_PROTOCOL_H_
