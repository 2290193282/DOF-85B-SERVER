#include "old_data/Login/security/security_card_request_protocol.h"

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

bool BuildEnvelope(PacketGuard& destination, int command_id,
                   bool is_success, uint8_t error_code) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) != 1 ||
        scratch.put_byte(is_success ? 1 : 0) != 1 ||
        (!is_success &&
         scratch.put_byte(static_cast<int>(error_code)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace

bool ReadDisuseRequest(PacketBuf& packet) {
    return packet.is_read_complete();
}

// CLIENT_IDA_EVIDENCE: CMD162 registers 0x00AFFD00 at 0x00B0A3DB.
// Its sole direct request writer at 0x00B0456D immediately finalizes at
// 0x00B0457E.  The response handler makes no Packet_Read call.
bool BuildDisuseSuccessResponse(PacketGuard& destination) {
    return BuildEnvelope(destination, ENUM_CMDPACKET_SECURITY_CARD_DISUSE,
                         true, 0u);
}

bool BuildDisuseFailureResponse(PacketGuard& destination,
                                uint8_t error_code) {
    return BuildEnvelope(destination, ENUM_CMDPACKET_SECURITY_CARD_DISUSE,
                         false, error_code);
}

bool ReadAuthRequest(PacketBuf& packet) {
    return packet.is_read_complete();
}

// CLIENT_IDA_EVIDENCE: CMD163 registers 0x00B040F0 at 0x00B0A369.  All 17
// direct target-client request paths write BeginCommand(163) and immediately
// finalize; the response handler makes no Packet_Read call.
bool BuildAuthRequestSuccessResponse(PacketGuard& destination) {
    return BuildEnvelope(destination, ENUM_CMDPACKET_SECURITY_CARD_AUTH_REQ,
                         true, 0u);
}

bool BuildAuthRequestFailureResponse(PacketGuard& destination,
                                     uint8_t error_code) {
    return BuildEnvelope(destination, ENUM_CMDPACKET_SECURITY_CARD_AUTH_REQ,
                         false, error_code);
}

}  // namespace security_card
