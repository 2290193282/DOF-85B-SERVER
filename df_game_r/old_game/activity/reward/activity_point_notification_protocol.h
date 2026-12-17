#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_ACTIVITY_POINT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_ACTIVITY_POINT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace activity_point_notification_protocol {

struct ActivityPointInfo {
    uint8_t result_code;
    int32_t total_activity_points;
    int32_t reward_slot;
    int32_t reward_value;
};

bool BuildActivityPointNotification(PacketGuard& destination,
                                    const ActivityPointInfo& info);

}  // namespace activity_point_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_ACTIVITY_POINT_NOTIFICATION_PROTOCOL_H_
