#include "old_game/player/session/contract_of_cube_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace contract_of_cube_protocol {

static_assert(ENUM_NOTIPACKET_CONTRACT_OF_CUBE_INFO == 706,
              "CONTRACT_OF_CUBE_INFO notification id changed");

// CLIENT_IDA_EVIDENCE: HandleContractOfCubeInfoNotification @ 0x00C41160
// reads selected:u8 then cube_type:u8 and performs no later packet read.
bool BuildContractOfCubeInfoNotification(PacketGuard& destination,
                                         uint8_t selected,
                                         uint8_t cube_type) {
    if (!destination.get() || selected > 1u) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_CONTRACT_OF_CUBE_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(selected)) != 1 ||
        scratch.put_byte(static_cast<int>(cube_type)) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace contract_of_cube_protocol
