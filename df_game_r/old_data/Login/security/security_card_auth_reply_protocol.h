#ifndef OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_AUTH_REPLY_PROTOCOL_H_
#define OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_AUTH_REPLY_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace security_card {

// Builds the complete target-client CMD164 response for result_kind 1:
//   u8 result_kind=1; u8 local_security_state
// The registered handler reads no later packet-specific byte.
bool BuildAuthReplySuccessResponse(PacketGuard& destination,
                                   uint8_t local_security_state);

// Builds the complete target-client CMD164 response for result_kind 2:
//   u8 result_kind=2
// The registered handler proves only that this branch has no packet-specific
// body; its business meaning is intentionally not inferred here.
bool BuildAuthReplyResult2Response(PacketGuard& destination);

// Builds the complete target-client CMD164 failure response:
//   u8 result_kind=0; u8 error_code
// No error value, including 135, permits a third failure byte.
bool BuildAuthReplyFailureResponse(PacketGuard& destination,
                                   uint8_t error_code);

}  // namespace security_card

#endif  // OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_AUTH_REPLY_PROTOCOL_H_
