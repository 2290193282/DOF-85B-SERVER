#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_FIND_SIGNS_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_FIND_SIGNS_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace find_signs_notification_protocol {

bool BuildFindSignsFinalRewardEventDataNotification(
    PacketGuard& destination,
    uint8_t primary_state,
    uint8_t secondary_state);

}  // namespace find_signs_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_FIND_SIGNS_NOTIFICATION_PROTOCOL_H_
