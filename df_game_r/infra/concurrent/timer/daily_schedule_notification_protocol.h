#ifndef OLDSRV_INFRA_CONCURRENT_TIMER_DAILY_SCHEDULE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_INFRA_CONCURRENT_TIMER_DAILY_SCHEDULE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace daily_schedule_notification_protocol {

// NOTI663: i32 schedule_type; i32 state; u32 schedule_id;
//          u32 remaining_seconds.
bool BuildDailyScheduleContentsStateNotification(
    PacketGuard& destination,
    int32_t schedule_type,
    int32_t state,
    uint32_t schedule_id,
    uint32_t remaining_seconds);

}  // namespace daily_schedule_notification_protocol

#endif  // OLDSRV_INFRA_CONCURRENT_TIMER_DAILY_SCHEDULE_NOTIFICATION_PROTOCOL_H_
