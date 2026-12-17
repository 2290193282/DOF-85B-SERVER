#ifndef OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_ISSUE_RESPONSE_PROTOCOL_H_
#define OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_ISSUE_RESPONSE_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace security_card {

enum { kMaximumIssueResponseParameterBytes = 65 };

// Builds the complete target CMD161 success response:
//   u8 is_success=1
//   u32 encrypted_account_id_length + bytes
//   u32 encrypted_server_key_length + bytes
// CMD161 has no later packet-specific field.  Failure leaves destination
// unchanged.
bool BuildIssueSuccessResponse(PacketGuard& destination,
                               const char* encrypted_account_id,
                               size_t encrypted_account_id_length,
                               const char* encrypted_server_key,
                               size_t encrypted_server_key_length);

// Builds the complete target CMD161 failure response:
//   u8 is_success=0; u8 error_code
// The registered handler consumes no failure-specific tail.  Failure leaves
// destination unchanged.
bool BuildIssueFailureResponse(PacketGuard& destination,
                               uint8_t error_code);

}  // namespace security_card

#endif  // OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_ISSUE_RESPONSE_PROTOCOL_H_
