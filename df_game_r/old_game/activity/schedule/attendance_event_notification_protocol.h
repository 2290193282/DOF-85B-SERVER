#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_ATTENDANCE_EVENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_ATTENDANCE_EVENT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace activity {
namespace attendance {

enum {
    kEventTotalAttendanceEncodedBytes = 444,
};

struct EventQuickSlotInfoNotification {
    int32_t first_value;
    int32_t second_value;
};

struct MageAttendanceEventNotification {
    int32_t attendance_value;
    uint8_t dispatch_event_flag;
    uint8_t completion_flag;
    uint16_t opaque_tail;
};

struct PlayDnfAtLaborDayStateNotification {
    int32_t progress_value;
    int32_t selected_value;
    int32_t opaque_value_08;
};

bool BuildEventQuickSlotInfoNotification(
    PacketGuard& destination,
    const EventQuickSlotInfoNotification& notification);

bool BuildMageAttendanceEventNotification(
    PacketGuard& destination,
    const MageAttendanceEventNotification& notification);

bool BuildEventTotalAttendanceNotification(
    PacketGuard& destination,
    const uint8_t* encoded_state,
    size_t encoded_state_length);

bool BuildPlayDnfAtLaborDayStateNotification(
    PacketGuard& destination,
    const PlayDnfAtLaborDayStateNotification& notification);

}  // namespace attendance
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_ATTENDANCE_EVENT_NOTIFICATION_PROTOCOL_H_
