#include "old_data/Login/security/security_card_auth_request_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace security_card {
namespace {

static_assert(ENUM_NOTIPACKET_SECURITY_CARD_AUTH_REQ == 152,
              "DNF12 security-card authentication notification id changed");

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

}  // namespace

// CLIENT_IDA_EVIDENCE: registered handler 0x00B32290 reads one byte at
// 0x00B322CB, two u16 values at 0x00B322E5/0x00B322F1, four bytes in the
// 0x00B32456 loop, a u32-length-prefixed encrypted blob at 0x00B3253C,
// and the final byte at 0x00B325B7.  No packet read follows the final byte.
bool BuildSecurityCardAuthRequestNotification(
    PacketGuard& destination,
    uint8_t cipher_sequence,
    uint16_t pad_key_index_0,
    uint16_t pad_key_index_1,
    const uint8_t shake_data[kSecurityCardShakeDataSize],
    const uint8_t* encrypted_question,
    size_t encrypted_question_size,
    uint8_t certificate_flag) {
    if (!destination.get() || !shake_data || !encrypted_question ||
        encrypted_question_size == 0u ||
        encrypted_question_size >
            static_cast<size_t>(kMaximumEncryptedQuestionBytes)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SECURITY_CARD_AUTH_REQ) != 1 ||
        scratch.put_byte(static_cast<int>(cipher_sequence)) != 1 ||
        scratch.put_short(static_cast<int>(pad_key_index_0)) != 1 ||
        scratch.put_short(static_cast<int>(pad_key_index_1)) != 1) {
        return false;
    }

    for (size_t index = 0u;
         index < static_cast<size_t>(kSecurityCardShakeDataSize); ++index) {
        if (scratch.put_byte(static_cast<int>(shake_data[index])) != 1) {
            return false;
        }
    }

    if (scratch.put_int(static_cast<int>(encrypted_question_size)) != 1 ||
        scratch.put_binary(
            reinterpret_cast<const char*>(encrypted_question),
            static_cast<int>(encrypted_question_size)) != 1 ||
        scratch.put_byte(static_cast<int>(certificate_flag)) != 1) {
        return false;
    }

    return FinalizeAndCommit(destination, scratch);
}

}  // namespace security_card
