#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_VALENTINE_EVENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_VALENTINE_EVENT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace valentine_event_notification_protocol {

// NOTI659: i32 event_value.
bool BuildValentineEventNotification(PacketGuard& destination,
                                     int32_t event_value);

}  // namespace valentine_event_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_VALENTINE_EVENT_NOTIFICATION_PROTOCOL_H_
