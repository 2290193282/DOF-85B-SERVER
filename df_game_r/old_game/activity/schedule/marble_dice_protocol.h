#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_MARBLE_DICE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_MARBLE_DICE_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace activity {
namespace marble_dice {

enum {
    MARBLE_DICE_THROW_OPAQUE_PREFIX_SIZE = 13,
    MARBLE_DICE_THROW_REQUEST_SIZE = 14,
};

struct ThrowRequest {
    // The target writer copies these bytes from its local stack without
    // initializing them.  Preserve their wire positions, but do not assign
    // business meaning to them or require a particular value.
    uint8_t opaque_prefix[MARBLE_DICE_THROW_OPAQUE_PREFIX_SIZE];

    // The target UI maps its gauge byte from [0, 100] into [0, 255] and puts
    // the low byte in the final request position.  What the authoritative
    // game state does with this value is not proven by the client.
    uint8_t scaled_ui_gauge;
};

// CMD880 and CMD882 are empty requests.  All request readers reject trailing
// data.  CMD881 is the fixed 14-byte body described by ThrowRequest.
bool ReadInfoRequest(PacketBuf& packet);
bool ReadThrowRequest(PacketBuf& packet, ThrowRequest* request);
bool ReadExitRequest(PacketBuf& packet);

// The three registered command handlers receive only the common command
// result envelope.  Success is exactly u8(1); failure is u8(0), u8(error).
// There is no packet-specific response body for CMD880/881/882.
bool BuildInfoSuccessResponse(PacketGuard& destination);
bool BuildInfoFailureResponse(PacketGuard& destination, uint16_t error_code);
bool BuildThrowSuccessResponse(PacketGuard& destination);
bool BuildThrowFailureResponse(PacketGuard& destination, uint16_t error_code);
bool BuildExitSuccessResponse(PacketGuard& destination);
bool BuildExitFailureResponse(PacketGuard& destination, uint16_t error_code);

// The registered NOTI869 handler performs no Packet_Read* operation.
bool BuildHeartRewardNotification(PacketGuard& destination);

}  // namespace marble_dice
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_MARBLE_DICE_PROTOCOL_H_
