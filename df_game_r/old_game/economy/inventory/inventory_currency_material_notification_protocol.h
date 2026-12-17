#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_INVENTORY_CURRENCY_MATERIAL_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_INVENTORY_CURRENCY_MATERIAL_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace inventory_currency_material_notification_protocol {

enum {
    kMaximumAccountMaterialRecords = 255,
};

struct AccountMaterialRecord {
    int32_t item_template_id;
    uint32_t quantity;
};

bool BuildUpdateGoldOnlyNotification(PacketGuard& destination,
                                     uint16_t gold_value);

bool BuildAccountMaterialStorageInfoNotification(
    PacketGuard& destination,
    uint8_t operation,
    const AccountMaterialRecord* records,
    size_t record_count);

}  // namespace inventory_currency_material_notification_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_INVENTORY_CURRENCY_MATERIAL_NOTIFICATION_PROTOCOL_H_
