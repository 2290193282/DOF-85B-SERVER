#ifndef OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_REQUEST_PROTOCOL_H_
#define OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_REQUEST_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;
class PacketBuf;

namespace security_card {

// Target-client CMD162 and CMD163 requests have an exact empty body.  Their
// registered response handlers consume only the common command envelope:
//   success: u8 is_success=1
//   failure: u8 is_success=0; u8 error_code
// Neither command has a packet-specific response tail.

bool ReadDisuseRequest(PacketBuf& packet);

bool BuildDisuseSuccessResponse(PacketGuard& destination);
bool BuildDisuseFailureResponse(PacketGuard& destination,
                                uint8_t error_code);

bool ReadAuthRequest(PacketBuf& packet);

bool BuildAuthRequestSuccessResponse(PacketGuard& destination);
bool BuildAuthRequestFailureResponse(PacketGuard& destination,
                                     uint8_t error_code);

}  // namespace security_card

#endif  // OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_REQUEST_PROTOCOL_H_
