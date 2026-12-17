#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_LOCK_COMMAND_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_LOCK_COMMAND_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace item_lock_command {

struct ItemLockRequest {
    uint8_t item_space;
    uint16_t item_slot;
};

enum ItemLockRequestReadResult {
    ITEM_LOCK_REQUEST_READ_SUCCESS = 0,
    ITEM_LOCK_REQUEST_READ_MISSING_ITEM_SPACE = 1,
    ITEM_LOCK_REQUEST_READ_MISSING_ITEM_SLOT = 2,
    ITEM_LOCK_REQUEST_READ_TRAILING_DATA = 3,
};

// The target CMD267/CMD268/CMD269 writers all emit exactly three body bytes:
// u8 item_space followed by little-endian u16 item_slot.  A failed read
// restores the packet cursor and leaves request unchanged.
ItemLockRequestReadResult ReadItemLockRequest(PacketBuf& packet,
                                              ItemLockRequest& request);

// Whole-response builders publish a finalized frame only after every field
// has been written successfully.  CMD268 carries remaining_seconds on both
// success and failure; CMD267/CMD269 end after their common fields.
bool BuildItemLockCommandSuccess(PacketBuf& destination,
                                 int command_id,
                                 uint8_t item_space,
                                 uint16_t item_slot,
                                 int32_t remaining_seconds);

bool BuildItemLockCommandFailure(PacketBuf& destination,
                                 int command_id,
                                 uint8_t error_code,
                                 int32_t remaining_seconds);

}  // namespace item_lock_command

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_LOCK_COMMAND_PROTOCOL_H_
