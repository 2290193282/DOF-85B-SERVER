#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_ACTION_POINT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_ACTION_POINT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace action_point_notification_protocol {

enum { kActionPointRewardStateCount = 4, kMaximumActionPointRecords = 300 };

struct ActionPointListRecord {
    uint16_t action_index;
    uint32_t action_group_index;
    uint8_t clear_state[5];
};

// NOTI669: i32 action_group_index; i32 action_value_or_reserved;
//          u16 action_index; u8 clear_state.
bool BuildActionPointActionClearNotification(
    PacketGuard& destination,
    int32_t action_group_index,
    int32_t action_value_or_reserved,
    uint16_t action_index,
    bool clear_state);

// NOTI670: u32 charac_no; u32 action_point_sum; u8 reward_medal;
//          4*u8 reward_item_state; u32 record_count;
//          record_count * {u16 action_index; u32 group; 5*u8 clear_state}.
bool BuildActionPointListStateNotification(
    PacketGuard& destination,
    uint32_t charac_no,
    uint32_t action_point_sum,
    uint8_t reward_medal,
    const uint8_t reward_item_state[kActionPointRewardStateCount],
    const ActionPointListRecord* records,
    size_t record_count);

}  // namespace action_point_notification_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_ACTION_POINT_NOTIFICATION_PROTOCOL_H_
