#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_SESSION_TRANSITION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_SESSION_TRANSITION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

#include "infra/network/packet/PacketEnum.h"

class PacketBuf;
class PacketGuard;

namespace session_transition_protocol {

// Target CMD3 request body.  login_out_state is an opaque client-owned byte;
// this codec proves its width and packet boundary without inventing an enum.
bool ReadExitRequest(PacketBuf& packet, uint8_t* login_out_state);

// Target CMD7 has no request body.  A trailing byte is malformed rather than
// a future state selector.
bool ReadReturnSelectCharacterRequest(PacketBuf& packet);

// Common target command envelope.  Success is exactly {u8 1}; failure is
// exactly {u8 0,u8 error}.  Packet-specific callers remain responsible for
// using only error codes proven for their command.
bool BuildCommandSuccess(PacketGuard& packet, ENUM_CMDPACKET command);
bool BuildCommandFailure(PacketGuard& packet,
                         ENUM_CMDPACKET command,
                         uint8_t error_code);

struct UserStateEntry {
    uint16_t unique_id;
    uint8_t state;
};

// NOTI3 body: u8 count + count * {u16 unique_id,u8 state}.  State is kept
// opaque because the target reader proves the byte width, not a global enum.
bool BuildUserStateNotification(PacketGuard& packet,
                                const UserStateEntry* entries,
                                size_t entry_count);

// NOTI6 body: u16 unique_id and no packet-specific tail.
bool BuildUserLeaveNotification(PacketGuard& packet, uint16_t unique_id);

}  // namespace session_transition_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_SESSION_TRANSITION_PROTOCOL_H_
