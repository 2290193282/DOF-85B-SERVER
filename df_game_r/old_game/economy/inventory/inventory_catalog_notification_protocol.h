#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_INVENTORY_CATALOG_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_INVENTORY_CATALOG_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace inventory_catalog_notification_protocol {

enum {
    kMaximumUsableCountRecords = 255,
};

struct UsableCountRecord {
    int32_t item_template_id;
    uint8_t usable_count;
};

bool BuildSetUsableCountInfoNotification(PacketGuard& destination,
                                         const UsableCountRecord* records,
                                         size_t record_count);

bool BuildCardBookInfoNotification(PacketGuard& destination,
                                   const int32_t* card_template_ids,
                                   size_t card_count);

}  // namespace inventory_catalog_notification_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_INVENTORY_CATALOG_NOTIFICATION_PROTOCOL_H_
