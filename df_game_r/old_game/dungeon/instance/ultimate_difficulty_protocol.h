#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_ULTIMATE_DIFFICULTY_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_ULTIMATE_DIFFICULTY_PROTOCOL_H_

#include <stdint.h>

class InterfacePacketBuf;
class PacketBuf;
class PacketGuard;

namespace ultimate_difficulty {

struct SelectionRequest {
    uint8_t difficulty;
};

// Reads the complete CMD317 packet-specific body.  The target client writes
// exactly one byte and only wire values 1 and 2 are reachable.
bool ReadSelectionRequest(PacketBuf& packet, SelectionRequest* request);

// Appends the complete CMD317 packet-specific success body.  The common
// command-response success byte is owned by the caller.
bool AppendSelectionResultBody(InterfacePacketBuf& packet,
                               uint8_t difficulty);

// Builds the complete NOTI297 discriminated UI body.  A nonzero difficulty
// has no packet-specific tail.  Zero is followed by transition value + delay.
bool BuildUiNotification(PacketGuard& destination,
                         uint8_t difficulty,
                         uint8_t transition_value,
                         uint16_t transition_delay);

}  // namespace ultimate_difficulty

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_ULTIMATE_DIFFICULTY_PROTOCOL_H_
