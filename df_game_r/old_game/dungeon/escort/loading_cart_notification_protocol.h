#ifndef OLDSRV_OLD_GAME_DUNGEON_ESCORT_LOADING_CART_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_ESCORT_LOADING_CART_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace loading_cart_notification_protocol {

struct CartSelectionRecord {
    uint16_t member_unique_id;
    int32_t selected_item_id;
};

// NOTI481: u8 count; count * {u16 member_unique_id; i32 item_id}.
bool BuildLoadingCartNotification(PacketGuard& destination,
                                  const CartSelectionRecord* records,
                                  size_t record_count);

}  // namespace loading_cart_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_ESCORT_LOADING_CART_NOTIFICATION_PROTOCOL_H_
