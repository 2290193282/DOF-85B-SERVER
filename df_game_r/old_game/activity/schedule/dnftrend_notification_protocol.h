#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_DNFTREND_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_DNFTREND_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace dnftrend_notification_protocol {

enum { kAllRewardStateValueCount = 6 };

struct DnfTrendStateNotification {
    int32_t value_i32_0;
    uint8_t value_u8_0;
    int32_t value_i32_1;
    uint8_t value_u8_1;
    int32_t value_i32_2;
};

// NOTI641: u8 value; u16 value; u16 value.
bool BuildEventOntimeNotification(PacketGuard& destination,
                                  uint8_t value_u8,
                                  uint16_t value_u16_0,
                                  uint16_t value_u16_1);

// NOTI642: i32,u8,i32,u8,i32.
bool BuildDnfTrendStateNotification(
    PacketGuard& destination,
    const DnfTrendStateNotification& notification);

// NOTI643: u8 reward_state.
bool BuildDnfTrendRewardStateNotification(PacketGuard& destination,
                                          uint8_t reward_state);

// NOTI644: six consecutive i32 values.
bool BuildDnfTrendAllRewardStateNotification(
    PacketGuard& destination,
    const int32_t values[kAllRewardStateValueCount]);

}  // namespace dnftrend_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_DNFTREND_NOTIFICATION_PROTOCOL_H_
