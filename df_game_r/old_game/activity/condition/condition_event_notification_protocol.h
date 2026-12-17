#ifndef OLDSRV_OLD_GAME_ACTIVITY_CONDITION_CONDITION_EVENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_CONDITION_CONDITION_EVENT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace condition_event_notification_protocol {

bool BuildConditionEventClearInfoNotification(PacketBuf& destination,
                                              uint16_t event_index,
                                              uint8_t current_step,
                                              uint8_t reward_step);

}  // namespace condition_event_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_CONDITION_CONDITION_EVENT_NOTIFICATION_PROTOCOL_H_
