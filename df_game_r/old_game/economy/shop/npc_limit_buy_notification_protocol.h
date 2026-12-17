#ifndef OLDSRV_OLD_GAME_ECONOMY_SHOP_NPC_LIMIT_BUY_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_SHOP_NPC_LIMIT_BUY_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace npc_limit_buy_notification_protocol {

enum { kMaximumLimitNpcBuyEntries = 30 };

struct LimitNpcBuyRemainingEntry {
    int32_t item_id;
    int32_t remaining_count;
};

bool BuildLimitNpcBuyItemChangeInfoNotification(
    PacketGuard& destination,
    int32_t item_id,
    int32_t remaining_count);

bool BuildLimitNpcBuyItemInfoAllNotification(
    PacketGuard& destination,
    const LimitNpcBuyRemainingEntry* entries,
    size_t entry_count);

}  // namespace npc_limit_buy_notification_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_SHOP_NPC_LIMIT_BUY_NOTIFICATION_PROTOCOL_H_
