#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_BUY_COUNT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_BUY_COUNT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace buy_count_notification_protocol {

bool BuildBuyCountInfoNotification(PacketGuard& destination,
                                   int32_t buy_count);
bool BuildBuyCountInfoSecondNotification(PacketGuard& destination,
                                         int32_t secondary_buy_count);

}  // namespace buy_count_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_BUY_COUNT_NOTIFICATION_PROTOCOL_H_
