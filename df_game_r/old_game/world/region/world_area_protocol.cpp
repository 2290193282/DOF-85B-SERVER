#include "old_game/world/region/world_area_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/packet_guard.h"

namespace world_area_protocol {

bool BuildUserPositionNotification(
    PacketGuard& packet,
    const UserPositionNotification& notification) {
    packet.clear();
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_USER_POSITION);
    packet.put_short(notification.unique_id);
    packet.put_short(notification.position_x);
    packet.put_short(notification.position_y);
    packet.put_byte(notification.direction);
    packet.put_short(notification.position_context);
    packet.finalize(true);
    return true;
}

bool BuildUserAreaNotification(
    PacketGuard& packet,
    const UserAreaNotification& notification) {
    packet.clear();
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_USER_AREA);
    packet.put_short(notification.unique_id);
    packet.put_byte(notification.village_index);
    packet.put_byte(notification.area_index);
    packet.put_short(notification.position_x);
    packet.put_short(notification.position_y);
    packet.put_byte(notification.direction);
    packet.put_byte(notification.visibility_flags);
    packet.finalize(true);
    return true;
}

bool BuildAreaUsersNotification(PacketGuard& packet,
                                uint8_t village_index,
                                uint8_t area_index,
                                const AreaUserEntry* entries,
                                size_t entry_count) {
    if (!packet.get() ||
        entry_count > static_cast<size_t>(USHRT_MAX) ||
        (entry_count != 0u && !entries)) {
        return false;
    }

    packet.clear();
    if (packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_AREA_USERS) != 1 ||
        packet.put_byte(village_index) != 1 ||
        packet.put_byte(area_index) != 1 ||
        packet.put_short(static_cast<uint16_t>(entry_count)) != 1) {
        return false;
    }
    for (size_t index = 0; index < entry_count; ++index) {
        const AreaUserEntry& entry = entries[index];
        if (packet.put_short(entry.unique_id) != 1 ||
            packet.put_short(entry.position_x) != 1 ||
            packet.put_short(entry.position_y) != 1 ||
            packet.put_byte(entry.direction) != 1 ||
            packet.put_byte(entry.visibility_flags) != 1) {
            return false;
        }
    }
    return packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildSetUserAreaFailure(PacketGuard& packet,
                             uint8_t error_code,
                             uint8_t context_primary,
                             uint8_t context_secondary) {
    packet.clear();
    packet.put_header(ENUM_PACKETCLASS_CMDPACKET,
                      ENUM_CMDPACKET_SET_USER_AREA);
    packet.put_byte(0);
    packet.put_byte(error_code);
    packet.put_byte(context_primary);
    packet.put_byte(context_secondary);
    packet.finalize(true);
    return true;
}

bool BuildSetUserAreaForbiddenMoveFailure(PacketGuard& packet,
                                          uint8_t area_context,
                                          uint32_t remaining_minutes) {
    packet.clear();
    packet.put_header(ENUM_PACKETCLASS_CMDPACKET,
                      ENUM_CMDPACKET_SET_USER_AREA);
    packet.put_byte(0);
    packet.put_byte(68);
    packet.put_byte(area_context);
    packet.put_int(static_cast<int>(remaining_minutes));
    packet.finalize(true);
    return true;
}

}  // namespace world_area_protocol
