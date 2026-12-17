#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_BOOSTER_GAGE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_BOOSTER_GAGE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace booster_gage_notification_protocol {

// Exact NOTI413 transport.  The durable gauge exists, but the old official
// send_data method is a stub and does not prove the two target-byte mapping.
bool BuildBoosterGageNotification(PacketGuard& destination,
                                  uint8_t booster_state,
                                  uint8_t booster_gage);

}  // namespace booster_gage_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_BOOSTER_GAGE_NOTIFICATION_PROTOCOL_H_
