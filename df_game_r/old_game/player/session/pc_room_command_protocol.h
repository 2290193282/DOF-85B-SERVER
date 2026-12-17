#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_PC_ROOM_COMMAND_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_PC_ROOM_COMMAND_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace pc_room_command_protocol {

enum {
    kMaximumPlayerListEntries = 40,
    kMaximumEncodedCharacterNameLength = 29,
};

// The five byte-sized values are kept deliberately neutral: the target
// client proves their order and width, but the restored 0828 producer does
// not provide authoritative semantic names for them.
struct PlayerListWireEntry {
    const char* encoded_character_name;
    size_t encoded_character_name_length;
    uint16_t player_value;
    uint8_t client_field_0;
    uint8_t client_field_1;
    uint8_t client_field_2;
    uint8_t client_field_3;
    uint8_t client_field_4;
};

// CMD213 success body:
//   u8 success=1; u8 count;
//   repeat count {u32 name_length; bytes name; u16 player_value; 5*u8}
// Failure body:
//   u8 success=0; u8 error_code
// Every builder commits only a fully finalized packet to destination.
bool BuildPlayerListSuccessResponse(PacketBuf& destination,
                                    const PlayerListWireEntry* entries,
                                    size_t entry_count);
bool BuildPlayerListFailureResponse(PacketBuf& destination,
                                    uint8_t error_code);

// CMD214 success body is u8 success=1 followed by player_count:u8.
bool BuildPlayerCountSuccessResponse(PacketBuf& destination,
                                     uint8_t player_count);
bool BuildPlayerCountFailureResponse(PacketBuf& destination,
                                     uint8_t error_code);

// CMD493 has no packet-specific response tail in the DNF12 client.  A zero
// result emits only success=1; a nonzero result emits success=0,error_code.
bool BuildPlayTimeRewardResponse(PacketBuf& destination, int result_code);

}  // namespace pc_room_command_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_PC_ROOM_COMMAND_PROTOCOL_H_
