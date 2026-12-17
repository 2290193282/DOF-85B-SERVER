#ifndef OLDSRV_INFRA_SECURITY_POLICY_SAFE_MODE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_INFRA_SECURITY_POLICY_SAFE_MODE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace safe_mode_notification_protocol {

// NOTI664: u8 mode; if mode == 10, i32 duration_seconds.
bool BuildSafeModeNotification(PacketGuard& destination,
                               uint8_t mode,
                               int32_t duration_seconds);

}  // namespace safe_mode_notification_protocol

#endif  // OLDSRV_INFRA_SECURITY_POLICY_SAFE_MODE_NOTIFICATION_PROTOCOL_H_
