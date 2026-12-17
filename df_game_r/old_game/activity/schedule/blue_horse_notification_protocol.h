#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_BLUE_HORSE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_BLUE_HORSE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class InterfacePacketBuf;

namespace blue_horse_notification_protocol {

enum {
    kSlotCount = 3,
    kMaximumSlotSymbol = 4,
    kMaximumDistance = 8,
};

struct CharacterDataNotification {
    uint8_t show_ui;
    uint8_t ticket_count;
    uint8_t slots[kSlotCount];
    uint8_t distance;
    uint8_t completed;
};

bool BuildCharacterDataNotification(
    InterfacePacketBuf& packet,
    const CharacterDataNotification& notification);

}  // namespace blue_horse_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_BLUE_HORSE_NOTIFICATION_PROTOCOL_H_
