#ifndef OLDSRV_BOOSTER_RESULT_PROTOCOL_H_
#define OLDSRV_BOOSTER_RESULT_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

namespace booster_result_protocol {

// CMD160 success, after its common status byte. The DNF12 reader at
// 0x00B247A5 always consumes presentation before the u16 record count.
enum Presentation { kOrdinary = 0, kSpecialWindow = 1, kRefreshInventory = 2 };
struct Reward { uint32_t item_id; uint32_t value; };

template <class Writer>
bool WriteSuccessBody(Writer& packet, uint16_t source_slot,
                      uint32_t remaining, Presentation presentation,
                      const Reward* rewards, size_t count) {
    if (count > 0xffffu || (count && !rewards) ||
        presentation < kOrdinary || presentation > kRefreshInventory) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        if (!rewards[i].item_id) return false;
    }
    if (packet.put_byte(1) != 1 || packet.put_short(source_slot) != 1 ||
        packet.put_int(static_cast<int>(remaining)) != 1 ||
        packet.put_int(static_cast<int>(presentation)) != 1 ||
        packet.put_short(static_cast<int>(count)) != 1) return false;
    for (size_t i = 0; i < count; ++i) {
        if (packet.put_int(static_cast<int>(rewards[i].item_id)) != 1 ||
            packet.put_int(static_cast<int>(rewards[i].value)) != 1) return false;
    }
    return true;
}

}  // namespace booster_result_protocol
#endif
