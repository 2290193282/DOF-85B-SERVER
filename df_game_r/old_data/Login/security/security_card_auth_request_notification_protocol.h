#ifndef OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_AUTH_REQUEST_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_AUTH_REQUEST_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace security_card {

enum {
    kSecurityCardShakeDataSize = 4,
    kMaximumEncryptedQuestionBytes = 2048,
};

// Target-client NOTI152 body, in exact read order:
//   u8 cipher_sequence
//   u16 pad_key_index_0
//   u16 pad_key_index_1
//   u8 shake_data[4]
//   u32 encrypted_question_size
//   u8 encrypted_question[encrypted_question_size]
//   u8 certificate_flag
//
// The function builds in scratch storage and commits only after a successful
// encrypted finalize, so destination is unchanged on every failure path.
bool BuildSecurityCardAuthRequestNotification(
    PacketGuard& destination,
    uint8_t cipher_sequence,
    uint16_t pad_key_index_0,
    uint16_t pad_key_index_1,
    const uint8_t shake_data[kSecurityCardShakeDataSize],
    const uint8_t* encrypted_question,
    size_t encrypted_question_size,
    uint8_t certificate_flag);

}  // namespace security_card

#endif  // OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_AUTH_REQUEST_NOTIFICATION_PROTOCOL_H_
