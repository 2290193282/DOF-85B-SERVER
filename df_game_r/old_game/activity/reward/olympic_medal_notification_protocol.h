#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_OLYMPIC_MEDAL_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_OLYMPIC_MEDAL_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace olympic_medal_notification_protocol {

struct OlympicMedalInfo {
    int32_t medal_count_0;
    int32_t medal_count_1;
    int32_t medal_count_2;
};

bool BuildOlympicMedalInfoNotification(PacketGuard& destination,
                                       const OlympicMedalInfo& info);

}  // namespace olympic_medal_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_OLYMPIC_MEDAL_NOTIFICATION_PROTOCOL_H_
