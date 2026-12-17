#ifndef OLDSRV_OLD_GAME_ECONOMY_SHOP_DUNGEON_NPC_SHOP_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_SHOP_DUNGEON_NPC_SHOP_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace dungeon_npc_shop_protocol {

struct ItemListRecord {
    int32_t item_id;
    // The client projects these fields into its dungeon-shop item model, but
    // the available binary evidence does not prove their business names.
    int32_t opaque_value_04;
    int32_t opaque_value_08;
    int32_t opaque_value_0c;
    uint8_t opaque_value_10;
    uint8_t opaque_value_11;
    uint8_t opaque_value_12;
    uint8_t opaque_value_13;
};

bool BuildNpcNotification(PacketGuard& destination, int32_t npc_id);

bool BuildItemListNotification(
    PacketGuard& destination,
    const ItemListRecord* records,
    size_t record_count);

}  // namespace dungeon_npc_shop_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_SHOP_DUNGEON_NPC_SHOP_NOTIFICATION_PROTOCOL_H_
