#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_LINK_COMMAND_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_LINK_COMMAND_PROTOCOL_H_

#include <stdint.h>

#include "infra/network/packet/PacketEnum.h"


namespace character_link_protocol {

static_assert(ENUM_CMDPACKET_CONNECT_LINK_CHARAC == 312,
              "DNF12 CONNECT_LINK_CHARAC command id drift");
static_assert(ENUM_CMDPACKET_DISCONNECT_LINK_CHARAC == 313,
              "DNF12 DISCONNECT_LINK_CHARAC command id drift");

struct ConnectLinkCharacterRequest {
    ConnectLinkCharacterRequest()
        : first_slot(0u), second_slot(0u), first_grow_type(0u),
          second_grow_type(0u) {}

    uint8_t first_slot;
    uint8_t second_slot;
    uint8_t first_grow_type;
    uint8_t second_grow_type;
};

struct DisconnectLinkCharacterRequest {
    DisconnectLinkCharacterRequest() : first_slot(0u), second_slot(0u) {}

    uint8_t first_slot;
    uint8_t second_slot;
};

// DNF12 request writer 0x01E07580 emits exactly four u8 fields.
template <typename Packet>
bool ReadConnectLinkCharacterRequest(
    Packet& packet,
    ConnectLinkCharacterRequest& request) {
    return packet.get_byte(request.first_slot) == 1 &&
           packet.get_byte(request.second_slot) == 1 &&
           packet.get_byte(request.first_grow_type) == 1 &&
           packet.get_byte(request.second_grow_type) == 1 &&
           packet.is_business_read_complete();
}

// DNF12 request writer 0x01E082C0 emits exactly two u8 fields.
template <typename Packet>
bool ReadDisconnectLinkCharacterRequest(
    Packet& packet,
    DisconnectLinkCharacterRequest& request) {
    return packet.get_byte(request.first_slot) == 1 &&
           packet.get_byte(request.second_slot) == 1 &&
           packet.is_business_read_complete();
}

}  // namespace character_link_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_LINK_COMMAND_PROTOCOL_H_
