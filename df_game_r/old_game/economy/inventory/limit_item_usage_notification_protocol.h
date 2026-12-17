#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_LIMIT_ITEM_USAGE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_LIMIT_ITEM_USAGE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace limit_item_usage_protocol {

bool BuildNotification(PacketGuard& destination,
                       int32_t item_id,
                       int32_t usage_limit,
                       int32_t used_count);

}  // namespace limit_item_usage_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_LIMIT_ITEM_USAGE_NOTIFICATION_PROTOCOL_H_
