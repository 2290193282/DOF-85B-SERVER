#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_CERASHOP_BONUS_ITEM_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_CERASHOP_BONUS_ITEM_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace cerashop_bonus_item_notification_protocol {

struct BonusItemNotification {
    int32_t value_0;
    int32_t value_1;
    int32_t value_2;
};

// NOTI660: u8 has_bonus; if nonzero, three i32 values.
bool BuildCerashopBonusItemNotification(
    PacketGuard& destination,
    bool has_bonus,
    const BonusItemNotification* notification);

}  // namespace cerashop_bonus_item_notification_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_CERASHOP_BONUS_ITEM_NOTIFICATION_PROTOCOL_H_
