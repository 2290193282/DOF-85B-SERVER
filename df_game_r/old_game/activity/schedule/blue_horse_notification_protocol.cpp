#include "old_game/activity/schedule/blue_horse_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace blue_horse_notification_protocol {

bool BuildCharacterDataNotification(
    InterfacePacketBuf& packet,
    const CharacterDataNotification& notification) {
    if (notification.show_ui > 1u || notification.completed > 1u ||
        notification.distance > kMaximumDistance) {
        return false;
    }
    for (unsigned int index = 0u; index < kSlotCount; ++index) {
        if (notification.slots[index] > kMaximumSlotSymbol) {
            return false;
        }
    }

    PacketBuf* const destination = packet.get();
    if (!destination) {
        return false;
    }
    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_BLUE_HORSE_CHARAC_DATA) != 1 ||
        staged.put_byte(static_cast<int>(notification.show_ui)) != 1 ||
        staged.put_byte(static_cast<int>(notification.ticket_count)) != 1 ||
        staged.put_byte(kSlotCount) != 1) {
        return false;
    }
    for (unsigned int index = 0u; index < kSlotCount; ++index) {
        if (staged.put_byte(static_cast<int>(notification.slots[index])) != 1) {
            return false;
        }
    }
    if (staged.put_byte(static_cast<int>(notification.distance)) != 1 ||
        staged.put_byte(static_cast<int>(notification.completed)) != 1 ||
        staged.finalize(true) == 0 || !staged.is_finallized() ||
        staged.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination->clear();
    destination->copy(staged);
    return destination->is_finallized() &&
           destination->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination->get_len() == staged.get_len();
}

}  // namespace blue_horse_notification_protocol
