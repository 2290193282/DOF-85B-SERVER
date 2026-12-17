#ifndef OLDSRV_OLD_GAME_DUNGEON_DROP_DROP_ITEM_RANDOM_OPTION_WIRE_H_
#define OLDSRV_OLD_GAME_DUNGEON_DROP_DROP_ITEM_RANDOM_OPTION_WIRE_H_

#include <stdint.h>

#include "old_game/economy/equipment/item_option.h"

namespace drop_item_protocol {

inline uint32_t PackRandomOptionValue(const RandomOptionField& field) {
    // The target reader consumes an opaque little-endian i32.  The restored
    // persistence ABI owns only these three source bytes, so preserve them
    // losslessly and leave the high byte neutral instead of assigning an
    // unproven DNF12 field meaning.
    return static_cast<uint32_t>(field.option_index_) |
           (static_cast<uint32_t>(field.first_value_) << 8) |
           (static_cast<uint32_t>(field.second_value_) << 16);
}

inline int ProjectRandomOptionValueList(const RandomOption& options,
                                        uint8_t* value_count,
                                        int32_t values[2]) {
    if (!value_count || !values) return 0;
    values[0] = 0;
    values[1] = 0;
    uint8_t count = 0u;
    for (int slot = 0; slot < 3 && count < 2; ++slot) {
        const RandomOptionField* field = &options.option_fields_[slot];
        if (options.changed_option_.option_index_ != 0 &&
            (options.changed_option_seed_.seed_ & 3u) ==
                static_cast<uint8_t>(slot)) {
            field = &options.changed_option_;
        }
        if (field->option_index_ == 0) {
            continue;
        }
        values[count++] = static_cast<int32_t>(
            PackRandomOptionValue(*field));
    }
    *value_count = count;
    return 1;
}

template <typename PacketType>
int PutCompactValueList(PacketType& packet,
                        uint8_t count,
                        const int32_t values[2]) {
    if (!values || count > 2u || packet.put_byte(count) != 1) return 0;
    for (uint8_t index = 0u; index < count; ++index) {
        if (packet.put_int(values[index]) != 1) return 0;
    }
    return 1;
}

template <typename PacketType>
int PutRandomOptionValueList(PacketType& packet,
                             const RandomOption& options) {
    int32_t values[2] = {0, 0};
    uint8_t count = 0u;
    return ProjectRandomOptionValueList(options, &count, values) == 1
               ? PutCompactValueList(packet, count, values)
               : 0;
}

}  // namespace drop_item_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_DROP_DROP_ITEM_RANDOM_OPTION_WIRE_H_
