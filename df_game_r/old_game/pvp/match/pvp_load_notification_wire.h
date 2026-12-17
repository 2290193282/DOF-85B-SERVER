#ifndef DNF_OLD_GAME_PVP_MATCH_PVP_LOAD_NOTIFICATION_WIRE_H
#define DNF_OLD_GAME_PVP_MATCH_PVP_LOAD_NOTIFICATION_WIRE_H

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

#include <stdint.h>

namespace pvp_match_protocol {

// Target HandleNotiCompleteLoadPvp@0x00B455D0 consumes exactly one u16.
inline bool BuildCompleteLoadPvpNotification(PacketGuard& packet,
                                             uint16_t loaded_user_unique_id) {
    if (packet.clear() != 1 ||
        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_COMPLETE_LOAD_PVP) != 1 ||
        packet.put_short(loaded_user_unique_id) != 1 ||
        packet.finalize(true) == 0) {
        return false;
    }
    return packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

// Target HandleNotiConnectP2pPvp@0x00B45620 consumes no packet body.
inline bool BuildConnectP2pPvpNotification(PacketGuard& packet) {
    if (packet.clear() != 1 ||
        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_CONNECT_P2P_PVP) != 1 ||
        packet.finalize(true) == 0) {
        return false;
    }
    return packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace pvp_match_protocol

#endif  // DNF_OLD_GAME_PVP_MATCH_PVP_LOAD_NOTIFICATION_WIRE_H
