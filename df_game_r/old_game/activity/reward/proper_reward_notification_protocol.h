#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_PROPER_REWARD_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_PROPER_REWARD_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace proper_reward_notification_protocol {

bool BuildProperRewardInfoNotification(PacketGuard& destination);

struct ProperDungeonClearRewardInfoNotification {
    uint8_t reward_state;
    uint8_t value_01;
    uint8_t value_02;
    uint8_t value_03;
};

bool BuildProperDungeonClearRewardInfoNotification(
    PacketGuard& destination,
    const ProperDungeonClearRewardInfoNotification& notification);

}  // namespace proper_reward_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_PROPER_REWARD_NOTIFICATION_PROTOCOL_H_
