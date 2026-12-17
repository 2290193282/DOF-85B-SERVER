#include "old_game/progression/career/character_status_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace character_status_notification_protocol {

static_assert(ENUM_NOTIPACKET_CHARACTER_STATUS == 403,
              "character-status notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiCharacterStatus @0x00B2F0F0 tail-calls
// RecalculateCurrentCharacterStatus @0x00FCB530 without any Packet_Read* call.
bool BuildCharacterStatusNotification(PacketGuard& destination) {
    if (!destination.get() ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_CHARACTER_STATUS) != 1 ||
        candidate.get_index() != PacketBuf::PACKET_HEADER_SIZE ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace character_status_notification_protocol
