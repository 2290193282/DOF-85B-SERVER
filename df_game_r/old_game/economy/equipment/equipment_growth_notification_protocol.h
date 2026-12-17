#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_GROWTH_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_GROWTH_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace equipment_growth_notification_protocol {

enum {
    kMaxEquipLevelBodySize = 2,
    kGrowthItemRenewBodySize = 8,
    kGrowthItemChangeEnvelopeBodySize = 2,
    kGrowthItemChangeRecordBodySize = 10,
};

struct GrowthItemRenewData {
    uint8_t item_space;
    uint16_t slot;
    uint16_t awarded_delta;
    uint16_t absolute_progress;
    uint8_t fatigue_state;
};

struct GrowthItemChangeData {
    uint8_t item_space;
    uint16_t slot;
    uint32_t replacement_item_id;
    uint16_t absolute_progress;
    uint8_t fatigue_state;
};

// Whole-notification builders are failure and destination atomic.  A null or
// errored destination, an invalid counted body, or any put/finalize failure
// returns false without replacing the caller's previous packet bytes.
bool BuildMaxEquipLevelNotification(PacketGuard& destination,
                                    uint16_t max_equip_level);

bool BuildGrowthItemRenewDataNotification(
    PacketGuard& destination,
    const GrowthItemRenewData& notification);

bool BuildGrowthItemChangeDataNotification(
    PacketGuard& destination,
    uint8_t mode,
    const GrowthItemChangeData* records,
    size_t record_count);

}  // namespace equipment_growth_notification_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_GROWTH_NOTIFICATION_PROTOCOL_H_
