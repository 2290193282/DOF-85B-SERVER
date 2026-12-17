#include "old_game/economy/inventory/cera_group_history_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace cera_group_history_notification {
namespace {

bool FinalizeAndPublish(InterfacePacketBuf& destination,
                        PacketBuf& candidate) {
    PacketBuf* const destination_packet = destination.get();
    if (!destination_packet || !candidate.finalize(true) ||
        !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    (void)destination_packet->clear();
    destination_packet->copy(candidate);
    return destination_packet->is_finallized() &&
           destination_packet->getLastError() ==
               PacketBuf::PACKETBUF_ERROR_NONE &&
           destination_packet->get_len() == candidate.get_len();
}

}  // namespace

bool BuildNotification(InterfacePacketBuf& destination,
                       uint8_t update_mode,
                       const int32_t* item_ids,
                       size_t item_count) {
    if (item_count > 0xFFFFu || (item_count != 0u && !item_ids)) {
        return false;
    }

    PacketBuf candidate;
    if (candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_CERA_GROUP_HISTORY) != 1 ||
        candidate.put_byte(update_mode) != 1 ||
        candidate.put_short(static_cast<uint16_t>(item_count)) != 1) {
        return false;
    }
    for (size_t index = 0; index < item_count; ++index) {
        if (candidate.put_int(item_ids[index]) != 1) {
            return false;
        }
    }
    return FinalizeAndPublish(destination, candidate);
}

}  // namespace cera_group_history_notification

