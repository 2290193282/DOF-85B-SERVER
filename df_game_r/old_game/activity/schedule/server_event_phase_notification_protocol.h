#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_SERVER_EVENT_PHASE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_SERVER_EVENT_PHASE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace server_event_phase_notification_protocol {

struct ServerEventPhaseFields {
    // The target handler reads but does not use these bytes.  Keep neutral
    // ordinal names until an authoritative 0828 producer proves semantics.
    uint8_t phase_field_0;
    uint8_t phase_field_1;
    uint8_t phase_field_2;
};

bool BuildServerEventPhaseNotification(
    PacketBuf& destination,
    const ServerEventPhaseFields& fields);

}  // namespace server_event_phase_notification_protocol

#endif
