#include "old_game/player/session/punish_cancel_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace punish_cancel_protocol {

static_assert(ENUM_NOTIPACKET_PUNISH_CANCEL == 322,
              "PUNISH_CANCEL notification id changed");

// CLIENT_IDA_EVIDENCE: HandlePunishCancelNotification @ 0x00B459B0 reads
// cancel_kind:u16 then punish_type:u16 and performs no later packet read.
bool BuildPunishCancelNotification(PacketGuard& destination,
                                   uint16_t cancel_kind,
                                   uint16_t punish_type) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_PUNISH_CANCEL) != 1 ||
        scratch.put_short(static_cast<int>(cancel_kind)) != 1 ||
        scratch.put_short(static_cast<int>(punish_type)) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace punish_cancel_protocol
