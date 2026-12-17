#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_REWARD_ITEMS_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_REWARD_ITEMS_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace reward_items_notification_protocol {

struct RewardItemRecord {
    int32_t item_id;
    int32_t add_info;
};

// NOTI467: u8 count; count * {i32 item_id; i32 add_info}.
bool BuildRewardItemsNotification(PacketGuard& destination,
                                  const RewardItemRecord* records,
                                  size_t record_count);

}  // namespace reward_items_notification_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_REWARD_ITEMS_NOTIFICATION_PROTOCOL_H_
