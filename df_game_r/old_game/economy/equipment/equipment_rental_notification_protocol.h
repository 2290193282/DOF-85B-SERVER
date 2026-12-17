#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_RENTAL_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_RENTAL_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace equipment_rental_protocol {

struct RentalRecord {
    int32_t item_id;
    uint32_t rental_value;
};

bool BuildRentalListNotification(
    PacketGuard& destination,
    int32_t rental_context,
    const RentalRecord* records,
    size_t record_count);

}  // namespace equipment_rental_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_RENTAL_NOTIFICATION_PROTOCOL_H_
