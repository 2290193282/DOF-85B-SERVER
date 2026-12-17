#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_CERA_GROUP_HISTORY_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_CERA_GROUP_HISTORY_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class InterfacePacketBuf;

namespace cera_group_history_notification {

// NOTI68: u8 update_mode + u16 count + count * i32 item_id.
bool BuildNotification(InterfacePacketBuf& destination,
                       uint8_t update_mode,
                       const int32_t* item_ids,
                       size_t item_count);

}  // namespace cera_group_history_notification

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_CERA_GROUP_HISTORY_NOTIFICATION_PROTOCOL_H_

