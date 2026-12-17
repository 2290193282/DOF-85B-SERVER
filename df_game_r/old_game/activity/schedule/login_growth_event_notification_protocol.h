#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_LOGIN_GROWTH_EVENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_LOGIN_GROWTH_EVENT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace login_growth_event_notification_protocol {

bool BuildDuringLoginTimeEventInfoNotification(PacketGuard& destination,
                                               bool enabled,
                                               int32_t value_05,
                                               int32_t value_09);

bool BuildGrowtypeExperienceEventInfoNotification(PacketGuard& destination,
                                                  bool enabled);

}  // namespace login_growth_event_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_LOGIN_GROWTH_EVENT_NOTIFICATION_PROTOCOL_H_
