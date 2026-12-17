#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_SECRET_SHOP_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_SECRET_SHOP_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace secretshop {
struct SALE_INFO;

bool BuildSecretShopNpcNotification(PacketGuard& destination,
                                    int32_t npc_id);

bool BuildSecretShopItemListNotification(PacketGuard& destination,
                                         const SALE_INFO* items,
                                         size_t item_count);

}  // namespace secretshop

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_SECRET_SHOP_NOTIFICATION_PROTOCOL_H_
