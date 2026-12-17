#include "old_game/progression/career/disjoint_store_notifications.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace expert_job {

bool BuildCloseDisjointStoreNotification(InterfacePacketBuf& packet,
                                         uint16_t store_unique_id) {
    PacketBuf* const destination = packet.get();
    if (!destination) {
        return false;
    }

    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_CLOSE_DISJOINT_STORE) != 1 ||
        staged.put_short(store_unique_id) != 1 ||
        !staged.finalize(true) ||
        !staged.is_finallized() ||
        staged.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    // Publish only a complete temporary frame.  A rejected staged write
    // leaves the caller's packet byte-for-byte unchanged.
    (void)destination->clear();
    destination->copy(staged);
    return destination->is_finallized() &&
           destination->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination->get_len() == staged.get_len();
}

}  // namespace expert_job
