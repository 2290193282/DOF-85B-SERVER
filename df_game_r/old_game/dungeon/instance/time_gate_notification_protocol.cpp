#include "old_game/dungeon/instance/time_gate_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace time_gate_notification_protocol {

static_assert(ENUM_NOTIPACKET_TIME_GATE_INFO == 423,
              "TIME_GATE_INFO notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiTimeGateInfo @ 0x00B45AB0 reads one u8;
// values greater than 100 are ignored by the client.
bool BuildTimeGateInfoNotification(PacketGuard& destination,
                                   uint8_t time_gate_level) {
    if (!destination.get() || time_gate_level > 100u) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_TIME_GATE_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(time_gate_level)) != 1 ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace time_gate_notification_protocol
