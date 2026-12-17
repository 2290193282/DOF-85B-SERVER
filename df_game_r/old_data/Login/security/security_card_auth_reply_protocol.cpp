#include "old_data/Login/security/security_card_auth_reply_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace security_card {
namespace {

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildAuthReply(PacketGuard& destination, uint8_t result_kind,
                    bool has_local_security_state,
                    uint8_t local_security_state_or_error) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_SECURITY_CARD_AUTH_RPY) != 1 ||
        scratch.put_byte(static_cast<int>(result_kind)) != 1 ||
        ((has_local_security_state || result_kind == 0u) &&
         scratch.put_byte(
             static_cast<int>(local_security_state_or_error)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered CMD164 handler 0x00B042E0 reaches
// 0x00B044E6 only for result_kind 1 and reads exactly one u8 there.
bool BuildAuthReplySuccessResponse(PacketGuard& destination,
                                   uint8_t local_security_state) {
    return BuildAuthReply(destination, 1u, true, local_security_state);
}

// CLIENT_IDA_EVIDENCE: result_kind 2 branches at 0x00B044B8 without any
// packet-specific read.
bool BuildAuthReplyResult2Response(PacketGuard& destination) {
    return BuildAuthReply(destination, 2u, false, 0u);
}

// CLIENT_IDA_EVIDENCE: result_kind 0 branches at 0x00B04595 and uses only
// the common error_code argument.  The error-135 case performs no Packet_Read.
bool BuildAuthReplyFailureResponse(PacketGuard& destination,
                                   uint8_t error_code) {
    return BuildAuthReply(destination, 0u, false, error_code);
}

}  // namespace security_card
