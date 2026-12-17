#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_LOCAL_CHINA_POLICY_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_LOCAL_CHINA_POLICY_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>
#include <stddef.h>

class PacketGuard;

namespace local_china_policy {

struct PunishEndTimeNotification {
    int32_t value_i32_0;
    int32_t value_i32_1;
    uint16_t value_u16_0;
    uint16_t value_u16_1;
    uint16_t value_u16_2;
    uint8_t state_flag;
};

// NOTI222: i32, i32, u16, u16, u16, u8.
bool BuildPunishEndTimeNotification(
    PacketGuard& destination,
    const PunishEndTimeNotification& notification);

// NOTI232: exact empty body.
bool BuildLockInSeriaRoomMessageNotification(PacketGuard& destination);

// NOTI649: u8 count; count * i32 restricted IPGNO value.
bool BuildLimitIpgnoNotification(PacketGuard& destination,
                                 const int32_t* values,
                                 size_t value_count);

// NOTI661: i32 punishment value.
bool BuildPunishChattingNotification(PacketGuard& destination,
                                     int32_t punishment_value);

}  // namespace local_china_policy

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_LOCAL_CHINA_POLICY_NOTIFICATION_PROTOCOL_H_
