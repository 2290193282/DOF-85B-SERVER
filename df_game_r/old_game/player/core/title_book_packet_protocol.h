#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_TITLE_BOOK_PACKET_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_TITLE_BOOK_PACKET_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace title_book_packet_protocol {

struct TitleBookCommandRequest {
    int32_t item_space;
    int32_t inventory_slot;
    int32_t item_id;
    int32_t category;
    int32_t title_slot;
};

enum TitleBookCommandReadResult {
    TITLE_BOOK_COMMAND_READ_SUCCESS = 0,
    TITLE_BOOK_COMMAND_READ_MISSING_ITEM_SPACE = 1,
    TITLE_BOOK_COMMAND_READ_MISSING_INVENTORY_SLOT = 2,
    TITLE_BOOK_COMMAND_READ_MISSING_ITEM_ID = 3,
    TITLE_BOOK_COMMAND_READ_MISSING_CATEGORY = 4,
    TITLE_BOOK_COMMAND_READ_MISSING_TITLE_SLOT = 5,
    TITLE_BOOK_COMMAND_READ_TRAILING_DATA = 6,
};

// CMD412 and CMD413 both carry exactly five little-endian int32 fields.
// Failed reads restore the packet cursor and leave request unchanged.
TitleBookCommandReadResult ReadTitleBookCommandRequest(
    PacketBuf& packet,
    TitleBookCommandRequest& request);

// Both command responses share the same target-client wire contract.  The
// complete response is finalized in private storage before it replaces the
// caller-provided destination.
bool BuildTitleBookCommandSuccess(PacketBuf& destination,
                                  int command_id,
                                  int32_t item_space,
                                  int32_t inventory_slot,
                                  int32_t category,
                                  int32_t title_slot);

bool BuildTitleBookCommandFailure(PacketBuf& destination,
                                  int command_id,
                                  uint8_t error_code,
                                  int32_t item_space,
                                  int32_t category);

// Preflights the maximum response shape before a mutating owner, while
// allowing fields such as GET's actual output slot to be supplied afterward.
class PreparedTitleBookCommandResponse {
public:
    explicit PreparedTitleBookCommandResponse(int command_id);
    ~PreparedTitleBookCommandResponse();

    bool is_ready() const;
    bool BuildSuccess(PacketBuf& destination,
                      int32_t item_space,
                      int32_t inventory_slot,
                      int32_t category,
                      int32_t title_slot);
    bool BuildFailure(PacketBuf& destination,
                      uint8_t error_code,
                      int32_t item_space,
                      int32_t category);

private:
    PreparedTitleBookCommandResponse(
        const PreparedTitleBookCommandResponse&);
    PreparedTitleBookCommandResponse& operator=(
        const PreparedTitleBookCommandResponse&);

    int command_id_;
    PacketBuf* scratch_;
    bool ready_;
};

struct TitleBookListItem {
    uint16_t slot;
    int32_t item_id;
    int32_t add_info;
    uint8_t pvp_attribute;
    uint16_t durability;
    uint8_t seal_state;
    int32_t expire_time;
    uint8_t amplify_type;
    uint8_t amplify_lock;
    uint16_t amplify_value;
};

// NOTI358 contains a fixed header followed by zero or more 22-byte records.
// amplify_lock is the DNF12 byte between amplify_type and amplify_value.
bool BuildTitleBookListNotification(PacketBuf& destination,
                                    uint8_t info_type,
                                    uint16_t unique_id,
                                    int32_t category,
                                    const TitleBookListItem* items,
                                    size_t item_count);

}  // namespace title_book_packet_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_TITLE_BOOK_PACKET_PROTOCOL_H_
