#include "old_data/Login/security/security_card_cert_key_protocol.h"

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

bool BuildCertKeyResponse(PacketGuard& destination, bool is_success,
                          uint8_t error_code) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_SECURITY_CARD_CERT_KEY) != 1 ||
        scratch.put_byte(is_success ? 1 : 0) != 1 ||
        (!is_success &&
         scratch.put_byte(static_cast<int>(error_code)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered CMD165 handler 0x00AFFBE0 performs no
// Packet_Read on either the success or failure branch.
bool BuildCertKeySuccessResponse(PacketGuard& destination) {
    return BuildCertKeyResponse(destination, true, 0u);
}

bool BuildCertKeyFailureResponse(PacketGuard& destination,
                                 uint8_t error_code) {
    return BuildCertKeyResponse(destination, false, error_code);
}

}  // namespace security_card
