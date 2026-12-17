#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FORTUNE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FORTUNE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace fortune_notification_protocol {

struct FortuneDataNotification {
    uint16_t value_u16_0;
    uint16_t value_u16_1;
    uint16_t value_u16_2;
    uint8_t value_u8_0;
    uint8_t value_u8_1;
    uint8_t value_u8_2;
    uint8_t value_u8_3;
};

bool BuildFortuneDataNotification(
    PacketGuard& destination,
    const FortuneDataNotification& notification);

bool BuildFortuneBroadcastNotification(PacketGuard& destination,
                                       const char* character_name_cp936,
                                       size_t character_name_length,
                                       uint16_t value_u16_0,
                                       uint16_t value_u16_1,
                                       uint16_t value_u16_2,
                                       uint8_t value_u8_0);

}  // namespace fortune_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FORTUNE_NOTIFICATION_PROTOCOL_H_
