#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_SERVER_EVENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_SERVER_EVENT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class InterfacePacketBuf;

namespace server_event_notification {

// NOTI69: u8 event_active + u16 event_id + u16 event_value.
bool BuildNotification(InterfacePacketBuf& destination,
                       bool event_active,
                       int16_t event_id,
                       int16_t event_value);

}  // namespace server_event_notification

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_SERVER_EVENT_NOTIFICATION_PROTOCOL_H_

