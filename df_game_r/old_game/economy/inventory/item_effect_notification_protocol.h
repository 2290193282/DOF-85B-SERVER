#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_EFFECT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_EFFECT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace item_effect_notification {

struct EffectItemInfoEntry {
    int32_t effect_item_id;
    int32_t effect_value_or_duration;
};

bool BuildAddEffectItemInfoNotification(
    PacketBuf& destination,
    const EffectItemInfoEntry* entries,
    size_t entry_count);

bool BuildItemEffectNotification(PacketBuf& destination,
                                 uint16_t user_unique_id,
                                 int32_t effect_id);

}  // namespace item_effect_notification

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_EFFECT_NOTIFICATION_PROTOCOL_H_
