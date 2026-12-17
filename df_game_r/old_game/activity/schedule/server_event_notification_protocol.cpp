#include "old_game/activity/schedule/server_event_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace server_event_notification {

bool BuildNotification(InterfacePacketBuf& destination,
                       bool event_active,
                       int16_t event_id,
                       int16_t event_value) {
    PacketBuf candidate;
    if (candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_SERVEREVENT) != 1 ||
        candidate.put_byte(event_active ? 1 : 0) != 1 ||
        candidate.put_short(event_id) != 1 ||
        candidate.put_short(event_value) != 1) {
        return false;
    }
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

}  // namespace server_event_notification

