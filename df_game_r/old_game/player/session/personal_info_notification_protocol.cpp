#include "old_game/player/session/personal_info_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace personal_info_notification_protocol {

static_assert(ENUM_NOTIPACKET_PERSONAL_INFO == 683,
              "PERSONAL_INFO notification id changed");

// CLIENT_IDA_EVIDENCE: handler 0x00B67040 reads a fixed two-byte block and
// forwards its low/high signed bytes separately.
bool BuildPersonalInfoNotification(PacketGuard& destination,
                                   int8_t value_0,
                                   int8_t value_1) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_PERSONAL_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(
            static_cast<uint8_t>(value_0))) != 1 ||
        scratch.put_byte(static_cast<int>(
            static_cast<uint8_t>(value_1))) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace personal_info_notification_protocol
