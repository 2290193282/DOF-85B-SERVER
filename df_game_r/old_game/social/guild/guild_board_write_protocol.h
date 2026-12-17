#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_BOARD_WRITE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_BOARD_WRITE_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

#include "old_game/social/guild/guild_board_open_protocol.h"

class PacketBuf;
class PacketGuard;

namespace oldsrv {
namespace guild_board {

enum {
    kGuildBoardWriteTextMinimumBytes = 1,
    kGuildBoardWriteTextMaximumBytes = 119,
};

// CLIENT_IDA_EVIDENCE: GuildBoardWindow_SendWriteRequest at target VA
// 0x01C4A440 emits exactly u32le L followed by L runtime-code-page bytes.
// The writer finalizes immediately after the bytes, so a wire NUL or any tail
// is invalid.  On failure both the packet cursor and every caller-owned output
// retain their entry values.
bool ReadWriteRequest(PacketBuf& packet,
                      char* text,
                      size_t text_capacity,
                      uint32_t* text_length);

// CMD341 is registered directly to the same target list parser as CMD340.
// These builders therefore emit the same list grammar under the CMD341 header.
// Every builder is failure-atomic: destination changes only after the private
// packet is complete and finalized.
bool BuildWriteSuccessResponse(PacketGuard& destination,
                               uint8_t total_count,
                               const BoardEntry* entries,
                               size_t entry_count);
bool BuildWriteFailureResponse(PacketGuard& destination,
                               uint16_t error_code);

}  // namespace guild_board
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_BOARD_WRITE_PROTOCOL_H_
