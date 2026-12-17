#ifndef OLDSRV_OLD_GAME_APPEARANCE_FASHION_PREMIUM_NAME_TAG_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_APPEARANCE_FASHION_PREMIUM_NAME_TAG_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace appearance {

// NOTI650: u32 opaque_low_value; u32 absolute_expiration_epoch.
bool BuildCharacterPremiumNameTagNotification(
    PacketGuard& destination,
    uint32_t opaque_low_value,
    uint32_t absolute_expiration_epoch);

}  // namespace appearance

#endif  // OLDSRV_OLD_GAME_APPEARANCE_FASHION_PREMIUM_NAME_TAG_NOTIFICATION_PROTOCOL_H_
