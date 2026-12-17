#include "old_game/dungeon/escort/loading_cart_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace loading_cart_notification_protocol {

static_assert(ENUM_NOTIPACKET_LOADING_CART == 481,
              "LOADING_CART notification id changed");

// CLIENT_IDA_EVIDENCE: handler 0x00C3D020 reads u8 count, then count records
// of u16 member UID and i32 selected item ID before the exact tail.
bool BuildLoadingCartNotification(PacketGuard& destination,
                                  const CartSelectionRecord* records,
                                  size_t record_count) {
    if (!destination.get() || record_count > 0xffu ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_LOADING_CART) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_short(
                static_cast<int>(records[index].member_unique_id)) != 1 ||
            scratch.put_int(records[index].selected_item_id) != 1) {
            return false;
        }
    }
    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace loading_cart_notification_protocol
