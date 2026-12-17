#include "old_game/economy/trade/secure_input_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace secure_input_notification {

static_assert(ENUM_NOTIPACKET_SECURE_INPUT_MSG_TRADING == 176,
              "secure-input trading notification id changed");

// CLIENT_IDA_EVIDENCE: registered NOTI176 handler VA 0x00B2E700
// consumes exactly one u8 secure-input requirement flag.
bool BuildSecureInputMessageTradingNotification(PacketBuf& destination,
                                                 uint8_t required) {
    PacketBuf scratch;
    if (scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_SECURE_INPUT_MSG_TRADING) != 1 ||
        scratch.put_byte(required) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace secure_input_notification
