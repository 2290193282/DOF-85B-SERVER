#include "old_game/player/core/character_link_notification_protocol.h"

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace character_link_protocol {

bool BuildDisconnectLowLevelLinkCharacterNotification(
    PacketGuard& destination,
    uint8_t client_value) {
    if (!destination.get() ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DISCONNECT_LOW_LEVEL_LINK_CHARAC) != 1 ||
        scratch.put_byte(static_cast<int>(client_value)) != 1 ||
        scratch.get_index() != PacketBuf::PACKET_HEADER_SIZE + 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace character_link_protocol
