#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_TRIGGER_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_TRIGGER_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace quest_trigger_notification_protocol {

struct TriggerRecord {
    uint16_t trigger_id;
    int32_t trigger_value;
};

bool BuildTriggerListNotification(PacketGuard& destination,
                                  const TriggerRecord* records,
                                  size_t record_count);

}  // namespace quest_trigger_notification_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_TRIGGER_NOTIFICATION_PROTOCOL_H_
