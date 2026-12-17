#ifndef OLDSRV_OLD_GAME_DUNGEON_DROP_DROP_ITEM_NOTIFICATION_WIRE_H_
#define OLDSRV_OLD_GAME_DUNGEON_DROP_DROP_ITEM_NOTIFICATION_WIRE_H_

#include <stdint.h>

#include "old_game/dungeon/drop/drop_item_random_option_wire.h"

namespace drop_item_protocol {

// Target-proven NOTI40 body values.  This is a serializer input snapshot,
// not a persisted gameplay object and not an ABI shared with the client.
struct NotificationFields {
    uint16_t dropper_uid;
    int16_t position_x;
    int16_t position_y;
    uint16_t drop_uid;
    int32_t item_id;
    uint8_t item_attribute;
    int32_t add_info;
    uint16_t avatar_select;
    int32_t extend_info;
    uint8_t amplify_type;
    uint8_t amplify_lock;
    uint16_t amplify_value;
    int32_t chronicle_random_value;
    uint8_t compact_value_count;
    int32_t compact_values[2];
    const RandomOption* random_options;
    uint16_t equipment_effect_id;
    uint8_t upgrade_separate;
    uint8_t trade_restriction;
    uint8_t reserved0;
    uint16_t growth_progress;
    uint8_t growth_fatigue;
    uint8_t reserved4;
    uint8_t drop_behavior;
    uint16_t recipient_uid;
};

template <typename PacketType>
int PutNotificationBody(PacketType& packet,
                        const NotificationFields& fields) {
    if (!fields.random_options ||
        packet.put_short(fields.dropper_uid) != 1 ||
        packet.put_short(fields.position_x) != 1 ||
        packet.put_short(fields.position_y) != 1 ||
        packet.put_short(fields.drop_uid) != 1 ||
        packet.put_int(fields.item_id) != 1 ||
        packet.put_byte(fields.item_attribute) != 1 ||
        packet.put_int(fields.add_info) != 1 ||
        packet.put_short(fields.avatar_select) != 1 ||
        packet.put_int(fields.extend_info) != 1 ||
        packet.put_byte(fields.amplify_type) != 1 ||
        packet.put_byte(fields.amplify_lock) != 1 ||
        packet.put_short(fields.amplify_value) != 1 ||
        packet.put_int(fields.chronicle_random_value) != 1 ||
        PutCompactValueList(packet,
                            fields.compact_value_count,
                            fields.compact_values) != 1 ||
        packet.put_short(fields.equipment_effect_id) != 1) {
        return 0;
    }
    fields.random_options->put_packet_random_option(packet);
    // Keep the header-only writer generic: some production translation units
    // see only a forward-declared PacketBuf here.  All supported writers use
    // zero for the no-error state.
    if (packet.getLastError() != 0 ||
        packet.put_byte(fields.upgrade_separate) != 1 ||
        packet.put_byte(fields.trade_restriction) != 1 ||
        packet.put_byte(fields.reserved0) != 1 ||
        packet.put_short(fields.growth_progress) != 1 ||
        packet.put_byte(fields.growth_fatigue) != 1 ||
        packet.put_byte(fields.reserved4) != 1 ||
        packet.put_byte(fields.drop_behavior) != 1 ||
        packet.put_short(fields.recipient_uid) != 1) {
        return 0;
    }
    return 1;
}

}  // namespace drop_item_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_DROP_DROP_ITEM_NOTIFICATION_WIRE_H_
