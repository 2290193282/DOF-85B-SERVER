#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_INVENTORY_STATUS_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_INVENTORY_STATUS_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace inventory_status_notification {

struct ItemLockEntry {
    uint8_t item_space;
    uint16_t item_slot;
    uint8_t lock_state;
    int32_t remaining_seconds;
};

bool BuildUseSharedEffectItemNotification(PacketBuf& packet,
                                          uint16_t user_unique_id,
                                          int32_t item_id,
                                          uint8_t effect_variant);

bool BuildItemLockListNotification(PacketBuf& packet,
                                   const ItemLockEntry* entries,
                                   size_t entry_count);

bool BuildItemUnlockNotification(PacketBuf& packet,
                                 uint8_t item_space,
                                 uint16_t item_slot);

}  // namespace inventory_status_notification

#endif
