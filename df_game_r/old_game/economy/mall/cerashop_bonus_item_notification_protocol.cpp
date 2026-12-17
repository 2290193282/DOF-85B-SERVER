#include "old_game/economy/mall/cerashop_bonus_item_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace cerashop_bonus_item_notification_protocol {

static_assert(ENUM_NOTIPACKET_CERASHOP_BONUS_ITEM == 660,
              "CERASHOP_BONUS_ITEM notification id changed");

// CLIENT_IDA_EVIDENCE: handler 0x00B66F00 reads u8 has_bonus and only its
// nonzero branch consumes one fixed 12-byte block (three i32 values).
bool BuildCerashopBonusItemNotification(
    PacketGuard& destination,
    bool has_bonus,
    const BonusItemNotification* notification) {
    if (!destination.get() || (has_bonus && !notification) ||
        (!has_bonus && notification)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_CERASHOP_BONUS_ITEM) != 1 ||
        scratch.put_byte(has_bonus ? 1 : 0) != 1) {
        return false;
    }
    if (has_bonus &&
        (scratch.put_int(notification->value_0) != 1 ||
         scratch.put_int(notification->value_1) != 1 ||
         scratch.put_int(notification->value_2) != 1)) {
        return false;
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

}  // namespace cerashop_bonus_item_notification_protocol
