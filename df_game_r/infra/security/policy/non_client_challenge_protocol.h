#ifndef OLDSRV_INFRA_SECURITY_POLICY_NON_CLIENT_CHALLENGE_PROTOCOL_H_
#define OLDSRV_INFRA_SECURITY_POLICY_NON_CLIENT_CHALLENGE_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

// Builds the complete ENUM_NOTIPACKET_NCC frame:
//   i32 challenge_nonce
// Failure leaves packet unchanged.
bool BuildNonClientChallengeNotification(PacketGuard& packet,
                                         int32_t challenge_nonce);

#endif  // OLDSRV_INFRA_SECURITY_POLICY_NON_CLIENT_CHALLENGE_PROTOCOL_H_
