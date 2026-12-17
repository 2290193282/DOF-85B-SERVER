#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_AT_SWORD_LEVEL_UP_SUPPORT_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_AT_SWORD_LEVEL_UP_SUPPORT_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace at_sword_level_up_support_protocol {

enum {
    kAttendanceStatusBodySize = 44,
    kFullLevelRewardBodySize = 16,
};

// The target client forwards all 44 bytes to its event controller without a
// field-by-field packet read.  Keep the body opaque until the authoritative
// CHN event owner and persistence model are recovered.
struct AttendanceStatusNotification {
    uint8_t opaque_body[kAttendanceStatusBodySize];
};

// The target client treats the 16-byte body as four dwords.  The values select
// UI flows, but their server-side business names are not yet proven.
struct FullLevelRewardNotification {
    uint32_t field0;
    uint32_t field1;
    uint32_t field2;
    uint32_t field3;
};

bool BuildAttendanceStatusNotification(
    PacketGuard& destination,
    const AttendanceStatusNotification& notification);

bool BuildFullLevelRewardNotification(
    PacketGuard& destination,
    const FullLevelRewardNotification& notification);

// Publication boundary: these builders preserve the target wire contract for
// reverse traceability only.  The DNF12 tree has no authoritative event
// schedule, eligibility projection, durable attendance/claim row, inventory
// commit acknowledgement, or reconnect replay owner for this retired support
// UI.  Consequently no runtime producer may call either builder until that
// complete official lifecycle is recovered.

}  // namespace at_sword_level_up_support_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_AT_SWORD_LEVEL_UP_SUPPORT_PROTOCOL_H_
