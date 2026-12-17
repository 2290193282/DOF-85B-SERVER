#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_LOTTERY_GOAL_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_LOTTERY_GOAL_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace activity {
namespace reward {

enum {
    kIncreaseChanceLotteryRecordCount = 8,
    kIncreaseChanceLotteryRecordOpaqueBytes = 20,
    kGoalAttainmentOpaqueBytes = 9,
};

struct IncreaseChanceLotteryRecord {
    int32_t discriminator;
    uint8_t opaque_tail[kIncreaseChanceLotteryRecordOpaqueBytes];
};

struct IncreaseChanceLotteryAllNotification {
    int32_t mode;
    int32_t selected_key;
    int32_t selected_value;
    IncreaseChanceLotteryRecord records[kIncreaseChanceLotteryRecordCount];
};

struct GoalAttainmentNotification {
    int32_t current_value;
    uint8_t opaque_tail[kGoalAttainmentOpaqueBytes];
};

struct AimForTheLegendaryNotification {
    int32_t state;
    uint8_t panel_index;
    uint8_t opaque_padding[3];
    int32_t value_08;
    int32_t value_0c;
};

bool BuildIncreaseChanceLotteryAllNotification(
    PacketGuard& destination,
    const IncreaseChanceLotteryAllNotification& notification);

bool BuildGoalAttainmentNotification(
    PacketGuard& destination,
    const GoalAttainmentNotification& notification);

bool BuildAimForTheLegendaryNotification(
    PacketGuard& destination,
    const AimForTheLegendaryNotification& notification);

}  // namespace reward
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_LOTTERY_GOAL_NOTIFICATION_PROTOCOL_H_
