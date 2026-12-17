#include "old_game/player/core/character_state_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace character_state_notification_protocol {
namespace {

bool PublishStagedPacket(InterfacePacketBuf& packet, PacketBuf& staged) {
    PacketBuf* const destination = packet.get();
    if (!destination || !staged.is_finallized() ||
        staged.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination->clear();
    destination->copy(staged);
    return destination->is_finallized() &&
           destination->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination->get_len() == staged.get_len();
}

}  // namespace

bool BuildUnlimitChallengeStateNotification(InterfacePacketBuf& packet,
                                            uint8_t challenge_state) {
    if (challenge_state > 1u) {
        return false;
    }
    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_SET_CHARAC_UNLIMIT_CHALLENGE) != 1 ||
        staged.put_byte(static_cast<int>(challenge_state)) != 1 ||
        staged.finalize(true) == 0) {
        return false;
    }
    return PublishStagedPacket(packet, staged);
}

bool BuildCharacterInvisibleFlagsNotification(InterfacePacketBuf& packet,
                                              uint16_t unique_id,
                                              uint8_t visibility_flags) {
    if (unique_id == 0u) {
        return false;
    }
    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_CHARAC_INVISIBLE_FALGS) != 1 ||
        staged.put_short(static_cast<int>(unique_id)) != 1 ||
        staged.put_byte(static_cast<int>(visibility_flags)) != 1 ||
        staged.finalize(true) == 0) {
        return false;
    }
    return PublishStagedPacket(packet, staged);
}

}  // namespace character_state_notification_protocol
