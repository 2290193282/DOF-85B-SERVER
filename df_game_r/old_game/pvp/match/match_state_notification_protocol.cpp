#include "old_game/pvp/match/match_state_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace match_state_notification {

static_assert(ENUM_NOTIPACKET_MATCH_STATE == 175,
              "match-state notification id changed");

// CLIENT_IDA_EVIDENCE: registered NOTI175 handler VA 0x00B44CF0
// consumes exactly one u8 match-state value.
bool BuildMatchStateNotification(PacketBuf& destination,
                                 uint8_t match_state) {
    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_MATCH_STATE) != 1 ||
        scratch.put_byte(match_state) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace match_state_notification
