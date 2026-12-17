#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_EVENT_VALUE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_EVENT_VALUE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace activity {
namespace event_value {

struct EventValueToClientNotification {
    int32_t event_key;
    int32_t value_04;
    int32_t value_08;
    int32_t value_0c;
    int32_t value_10;
};

bool BuildEventValueToClientNotification(
    PacketGuard& destination,
    const EventValueToClientNotification& notification);

// The target uses zero as the success branch and reads the i32 result only
// on that branch.  Nonzero codes have no tail.
bool BuildEventRouletteBuffSuccessNotification(
    PacketGuard& destination,
    int32_t roulette_result_id);

bool BuildEventRouletteBuffFailureNotification(
    PacketGuard& destination,
    uint8_t result_code);

}  // namespace event_value
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_EVENT_VALUE_NOTIFICATION_PROTOCOL_H_
