#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_BOARD_OPEN_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_BOARD_OPEN_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace oldsrv {
namespace guild_board {

// These are the only CMD340 request values emitted by the registered target
// client. The first-page and next-page senders both finalize immediately
// after this byte.
enum OpenRequestKind {
    OPEN_REQUEST_FIRST_PAGE = 0,
    OPEN_REQUEST_NEXT_PAGE = 1,
};

// Reads the complete CMD340 request body. On failure the caller's output and
// the packet cursor are unchanged; trailing bytes are rejected.
bool ReadOpenRequest(PacketBuf& packet, OpenRequestKind* request_kind);

struct BoardEntry {
    uint8_t can_delete;
    uint8_t author_job;
    uint8_t is_self;
    const char* author_name_cp936;
    size_t author_name_length;
    uint32_t board_index;
    uint32_t elapsed_seconds;
    const char* text_cp936;
    size_t text_length;
};

// Builds the complete registered CMD340 success response:
//   u8 success=1, u8 total_count, u8 entry_count,
//   entry_count * {u8 can_delete, u8 author_job, u8 is_self,
//                  i32 author_name_length, bytes author_name_cp936,
//                  i32 board_index, i32 elapsed_seconds,
//                  i32 text_length, bytes text_cp936}.
// A failed build leaves destination unchanged.
bool BuildOpenSuccessResponse(PacketGuard& destination,
                              uint8_t total_count,
                              const BoardEntry* entries,
                              size_t entry_count);

// The target command dispatcher consumes exactly u8 success=0 followed by
// u8 error_code on failure. There is no CMD340-specific failure tail.
// A failed build leaves destination unchanged.
bool BuildOpenFailureResponse(PacketGuard& destination, uint16_t error_code);

}  // namespace guild_board
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_BOARD_OPEN_PROTOCOL_H_
