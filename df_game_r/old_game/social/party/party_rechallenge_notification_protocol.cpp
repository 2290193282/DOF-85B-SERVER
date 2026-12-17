#include "old_game/social/party/party_rechallenge_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace party_rechallenge_notification {

static_assert(ENUM_NOTIPACKET_EPLP_RECHALLENGE == 261,
              "EPLP rechallenge notification id changed");

// CLIENT_IDA_EVIDENCE: registered NOTI261 handler VA 0x00B470F0 reads one
// and only one u8 retry-failure reason before dispatching by client state.
bool BuildEplpRechallengeNotification(PacketBuf& destination,
                                      uint8_t retry_fail_reason) {
    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EPLP_RECHALLENGE) != 1 ||
        scratch.put_byte(static_cast<int>(retry_fail_reason)) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.clear();
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace party_rechallenge_notification
