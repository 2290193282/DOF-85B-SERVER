#ifndef OLDSRV_OLD_GAME_APPEARANCE_AVATAR_AVATAR_SPEC_EVENT_PROTOCOL_H_
#define OLDSRV_OLD_GAME_APPEARANCE_AVATAR_AVATAR_SPEC_EVENT_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace avatar_spec_event {

// Reads the complete CMD634 request body.  The target client request object
// has no packet-specific storage, so the only accepted body is the exact
// empty tail.  The check does not move the packet cursor on either outcome.
bool ReadGetAvatarSpecEventRequest(PacketBuf& packet);

// Builds the complete target-client CMD634 response frame:
//   success: u8 is_success = 1
//   failure: u8 is_success = 0; u8 error_code
// CMD634 has no packet-specific response tail on either branch.  The frame is
// assembled in scratch storage and copied only after successful finalization.
bool BuildGetAvatarSpecEventResponse(PacketGuard& destination,
                                     bool is_success,
                                     uint8_t error_code);

}  // namespace avatar_spec_event

#endif  // OLDSRV_OLD_GAME_APPEARANCE_AVATAR_AVATAR_SPEC_EVENT_PROTOCOL_H_
