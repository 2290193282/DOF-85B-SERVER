#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FISHING_SECOND_BUFF_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FISHING_SECOND_BUFF_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace fishing_second_buff_notification_protocol {

bool BuildFishingSecondBuffInfoNotification(PacketGuard& destination,
                                            uint32_t enabled_word,
                                            int32_t buff_value);

}  // namespace fishing_second_buff_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FISHING_SECOND_BUFF_NOTIFICATION_PROTOCOL_H_
