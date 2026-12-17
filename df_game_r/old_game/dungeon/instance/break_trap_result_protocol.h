#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_BREAK_TRAP_RESULT_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_BREAK_TRAP_RESULT_PROTOCOL_H_

#include <stdint.h>

class InterfacePacketBuf;

namespace break_trap_result_protocol {

struct SuccessBody {
    SuccessBody(uint8_t target_x_value,
                uint8_t target_y_value,
                uint8_t trap_result_value)
        : target_x(target_x_value),
          target_y(target_y_value),
          trap_result(trap_result_value) {}

    uint8_t target_x;
    uint8_t target_y;
    uint8_t trap_result;
};

// Appends the complete CMD863 packet-specific success body.  The target
// client reads exactly these three bytes in this order.
bool AppendSuccessBody(InterfacePacketBuf& packet,
                       const SuccessBody& body);

// Builds and finalizes the complete CMD863 success response, including the
// common command-response success byte.  Failure responses remain owned by
// CUser::SendCmdErrorPacket and carry no SuccessBody.
bool BuildSuccessPacket(InterfacePacketBuf& packet,
                        const SuccessBody& body);

}  // namespace break_trap_result_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_BREAK_TRAP_RESULT_PROTOCOL_H_
