#ifndef OLDSRV_INFRA_SECURITY_POLICY_SECURITY_PROTECTION_PROTOCOL_H_
#define OLDSRV_INFRA_SECURITY_POLICY_SECURITY_PROTECTION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace security_protection {

// CMD373 is a legacy exception to the usual command success envelope.  The
// target client consumes protection_result from the second byte only when the
// first byte is zero, so the exact response body is [u8 0, u8 result].
bool BuildCheckSecurityProtectionResponse(PacketGuard& destination,
                                          uint8_t protection_result);

}  // namespace security_protection

#endif  // OLDSRV_INFRA_SECURITY_POLICY_SECURITY_PROTECTION_PROTOCOL_H_
