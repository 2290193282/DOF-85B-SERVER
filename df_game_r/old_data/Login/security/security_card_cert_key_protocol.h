#ifndef OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_CERT_KEY_PROTOCOL_H_
#define OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_CERT_KEY_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace security_card {

// Target-client CMD165 consumes only the common command response envelope.
// Both builders leave destination unchanged on failure.
bool BuildCertKeySuccessResponse(PacketGuard& destination);
bool BuildCertKeyFailureResponse(PacketGuard& destination,
                                 uint8_t error_code);

}  // namespace security_card

#endif  // OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_CERT_KEY_PROTOCOL_H_
