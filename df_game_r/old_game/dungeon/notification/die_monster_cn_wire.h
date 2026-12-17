#ifndef OLDSRV_DIE_MONSTER_CN_WIRE_H_
#define OLDSRV_DIE_MONSTER_CN_WIRE_H_

#include <stdint.h>

namespace die_monster_cn_wire {

// ABACA B3BF46/B3BF52 consume both u16 values inside the drop-record loop.
// The target's 0x58-byte row constructor initializes the second value to zero.
// Its further business meaning is unproven: preserve the existing first value
// and emit the target's neutral default, rather than stealing the next row.
template <typename Writer>
bool PutDropRowEnd(Writer& packet, uint16_t monster_type) {
    return packet.put_short(monster_type) == 1 &&
           packet.put_short(0) == 1 && packet.getLastError() == 0;
}

// ABACA B3C035 reads an associated-id presence flag, followed by B3C065's
// branch discriminator. These owners have no associated-id producer, so the
// presence flag is zero. The ordinary branch still requires key + no-hit,
// even when the drop list is empty; only no-hit==1 carries grid coordinates.
template <typename Writer>
bool PutOrdinarySuffix(Writer& packet, uint8_t key_count, uint8_t no_hit,
                       uint8_t x, uint8_t y) {
    // Preserve the full byte domain: the current client only tests ==1 to
    // decide whether x/y follow; other values consume no coordinates.
    return packet.put_byte(0) == 1 && packet.put_byte(0) == 1 &&
           packet.put_byte(key_count) == 1 && packet.put_byte(no_hit) == 1 &&
           (no_hit != 1u ||
            (packet.put_byte(x) == 1 && packet.put_byte(y) == 1)) &&
           packet.getLastError() == 0;
}

template <typename Writer>
bool PutWarRoomSuffix(Writer& packet, uint16_t credited_uid, uint16_t wp) {
    return packet.put_byte(0) == 1 && packet.put_byte(1) == 1 &&
           packet.put_short(credited_uid) == 1 && packet.put_short(wp) == 1 &&
           packet.getLastError() == 0;
}

}  // namespace die_monster_cn_wire

#endif
