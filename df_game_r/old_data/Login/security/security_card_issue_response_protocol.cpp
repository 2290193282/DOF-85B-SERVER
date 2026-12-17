#include "old_data/Login/security/security_card_issue_response_protocol.h"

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

bool IsValidParameter(const char* value, size_t length) {
    return value && length != 0u &&
           length <= static_cast<size_t>(kMaximumIssueResponseParameterBytes);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered CMD161 trampoline 0x00B031C0 reaches
// 0x00B010D0.  On success that handler reads exactly two code-page strings at
// 0x00B01133 and 0x00B0114C; each helper consumes u32 length plus bytes.
bool BuildIssueSuccessResponse(PacketGuard& destination,
                               const char* encrypted_account_id,
                               size_t encrypted_account_id_length,
                               const char* encrypted_server_key,
                               size_t encrypted_server_key_length) {
    if (!destination.get() ||
        !IsValidParameter(encrypted_account_id,
                          encrypted_account_id_length) ||
        !IsValidParameter(encrypted_server_key,
                          encrypted_server_key_length)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_SECURITY_CARD_ISSUE) != 1 ||
        scratch.put_byte(1) != 1 ||
        scratch.put_int(static_cast<int>(encrypted_account_id_length)) != 1 ||
        scratch.put_str(encrypted_account_id,
                        static_cast<int>(encrypted_account_id_length)) != 1 ||
        scratch.put_int(static_cast<int>(encrypted_server_key_length)) != 1 ||
        scratch.put_str(encrypted_server_key,
                        static_cast<int>(encrypted_server_key_length)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: the common CMD parser consumes u8 is_success and, only
// on failure, u8 error_code before calling 0x00B031C0.  The failure branch in
// 0x00B010D0 performs no packet read.
bool BuildIssueFailureResponse(PacketGuard& destination,
                               uint8_t error_code) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_SECURITY_CARD_ISSUE) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace security_card
