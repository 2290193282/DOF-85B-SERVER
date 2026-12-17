#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_LINK_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_LINK_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>
#include <limits>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"

class PacketGuard;

namespace character_link_protocol {

static_assert(ENUM_NOTIPACKET_CHARAC_LINK_BONUS == 294,
              "DNF12 character-link bonus notification id drift");
static_assert(ENUM_NOTIPACKET_DISCONNECT_LOW_LEVEL_LINK_CHARAC == 295,
              "DNF12 low-level character-link notification id drift");

struct CharacterLinkBonusNotification {
    CharacterLinkBonusNotification()
        : linked_character_name(0), linked_character_name_length(0u),
          mail_item_id(0u), experience(0u), skill_point_delta(0u),
          skill_style_point_delta(0u) {}

    const char* linked_character_name;
    size_t linked_character_name_length;
    uint32_t mail_item_id;
    uint32_t experience;
    uint16_t skill_point_delta;
    uint16_t skill_style_point_delta;
};

struct PreparedCharacterLinkBonusNotification {
    PreparedCharacterLinkBonusNotification()
        : skill_point_offset(-1), body_end_offset(-1) {}

    int skill_point_offset;
    int body_end_offset;
};

// DNF12 NOTI294 handler 0x00B32ED0 consumes exactly:
// LP code-page string, i32 item id, i32 experience, u16 SP, u16 SFP.
template <typename Packet>
bool PrepareCharacterLinkBonusNotification(
    Packet& packet,
    const CharacterLinkBonusNotification& notification,
    PreparedCharacterLinkBonusNotification& prepared) {
    prepared.skill_point_offset = -1;
    prepared.body_end_offset = -1;
    if ((!notification.linked_character_name &&
         notification.linked_character_name_length != 0u) ||
        notification.linked_character_name_length >
            static_cast<size_t>((std::numeric_limits<int>::max)())) {
        return false;
    }

    packet.clear();
    if (packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_CHARAC_LINK_BONUS) != 1 ||
        packet.put_int(static_cast<int>(
            notification.linked_character_name_length)) != 1 ||
        (notification.linked_character_name_length != 0u &&
         packet.put_str(notification.linked_character_name,
                        static_cast<int>(
                            notification.linked_character_name_length)) != 1) ||
        packet.put_int(static_cast<int>(notification.mail_item_id)) != 1 ||
        packet.put_int(static_cast<int>(notification.experience)) != 1) {
        return false;
    }
    prepared.skill_point_offset = packet.get_index();
    if (packet.put_short(notification.skill_point_delta) != 1 ||
        packet.put_short(notification.skill_style_point_delta) != 1) {
        prepared.skill_point_offset = -1;
        return false;
    }
    prepared.body_end_offset = packet.get_index();
    if (prepared.body_end_offset != prepared.skill_point_offset + 4 ||
        packet.getLastError() != 0) {
        prepared.skill_point_offset = -1;
        prepared.body_end_offset = -1;
        return false;
    }
    return true;
}

// The two point fields are the fixed-width tail of a packet that was fully
// capacity-checked before the gameplay mutation.  The indexed overload does
// not advance the packet's final write cursor.
template <typename Packet>
bool SetPreparedCharacterLinkBonusPointDeltas(
    Packet& packet,
    const PreparedCharacterLinkBonusNotification& prepared,
    uint16_t skill_point_delta,
    uint16_t skill_style_point_delta) {
    if (prepared.skill_point_offset < 0 ||
        prepared.body_end_offset != prepared.skill_point_offset + 4 ||
        packet.get_index() != prepared.body_end_offset) {
        return false;
    }
    int patch_offset = prepared.skill_point_offset;
    return packet.put_short(patch_offset, skill_point_delta) == 1 &&
           packet.put_short(patch_offset, skill_style_point_delta) == 1;
}

template <typename Packet>
bool FinalizeCharacterLinkBonusNotification(Packet& packet) {
    packet.finalize(true);
    return packet.is_finallized() && packet.getLastError() == 0;
}

template <typename Packet>
bool WriteCharacterLinkBonusNotification(
    Packet& packet,
    const CharacterLinkBonusNotification& notification) {
    PreparedCharacterLinkBonusNotification prepared;
    return PrepareCharacterLinkBonusNotification(packet, notification,
                                                   prepared) &&
           FinalizeCharacterLinkBonusNotification(packet);
}

// DNF12 NOTI295 handler 0x00B6AD10 consumes exactly one u8.  The target
// client proves the transport width only; no authoritative 0828 game owner
// for the value or send timing has been recovered, so production must not
// call this writer until that owner is bound.
template <typename Packet>
bool WriteDisconnectLowLevelLinkCharacterNotification(Packet& packet,
                                                       uint8_t client_value) {
    packet.clear();
    if (packet.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DISCONNECT_LOW_LEVEL_LINK_CHARAC) != 1 ||
        packet.put_byte(client_value) != 1) {
        return false;
    }
    packet.finalize(true);
    return packet.is_finallized() && packet.getLastError() == 0;
}

// Production, failure-atomic NOTI295 boundary.  The template above remains a
// fixture/preflight primitive; runtime callers must use this out-of-line
// owner so the provider is unique in the link map and independently auditable.
bool BuildDisconnectLowLevelLinkCharacterNotification(
    PacketGuard& destination,
    uint8_t client_value);

}  // namespace character_link_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_LINK_NOTIFICATION_PROTOCOL_H_
