#include "old_game/dungeon/instance/break_trap_result_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"

namespace break_trap_result_protocol {

bool AppendSuccessBody(InterfacePacketBuf& packet,
                       const SuccessBody& body) {
    return packet.put_byte(static_cast<int>(body.target_x)) == 1 &&
           packet.put_byte(static_cast<int>(body.target_y)) == 1 &&
           packet.put_byte(static_cast<int>(body.trap_result)) == 1;
}

bool BuildSuccessPacket(InterfacePacketBuf& packet,
                        const SuccessBody& body) {
    if (!packet.get() ||
        packet.put_header(ENUM_PACKETCLASS_CMDPACKET,
                          ENUM_CMDPACKET_BREAK_TRAP_RESULT) != 1 ||
        packet.put_byte(1) != 1 ||
        !AppendSuccessBody(packet, body)) {
        return false;
    }

    return packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == 0;
}

}  // namespace break_trap_result_protocol
