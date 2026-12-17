#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FATIGUE_ATTENDANCE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FATIGUE_ATTENDANCE_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace activity {
namespace fatigue_attendance {

struct CheckRequest {
    CheckRequest();

    uint16_t event_type;
};

bool IsSupportedEventType(uint16_t event_type);

// CMD429 C2S packet-specific body is exactly one little-endian u16.  The
// reader rolls the PacketBuf cursor back and leaves output unchanged on a
// truncation or trailing-byte failure.
bool ReadCheckRequest(PacketBuf& packet, CheckRequest* request);

// CMD429 common response envelope is emitted here together with the exact
// subtype tail.  Attendance success has eight additional bytes; exchange
// calendar success and both failure subtypes stop after event_type.
bool BuildCheckSuccessResponse(PacketGuard& destination,
                               uint16_t event_type,
                               uint32_t history_bits,
                               int32_t server_time);
bool BuildCheckFailureResponse(PacketGuard& destination,
                               uint16_t event_type,
                               int32_t error_code);

}  // namespace fatigue_attendance
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FATIGUE_ATTENDANCE_PROTOCOL_H_
