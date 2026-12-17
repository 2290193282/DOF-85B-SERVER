#include "old_game/dungeon/escort/golden_commerce_command_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace golden_commerce {
namespace {

static_assert(ENUM_CMDPACKET_GOLDEN_COMMERCE_START == 554,
              "GOLDEN_COMMERCE_START command id changed");

}  // namespace

// CLIENT_IDA_EVIDENCE: SendGoldenCommerceStartCommand @ VA 0x00C3D170
// begins CMD554 at 0x00C3D196 and immediately finalizes/sends it at
// 0x00C3D19B without any intervening Packet_Write* call.
bool ReadGoldenCommerceStartRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

}  // namespace golden_commerce
