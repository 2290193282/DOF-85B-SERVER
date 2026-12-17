#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_DISJOINT_MACHINE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_DISJOINT_MACHINE_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"

namespace expert_job {
namespace disjoint_protocol {

static_assert(ENUM_CMDPACKET_CREATE_DISJOINT_STORE == 234,
              "CREATE_DISJOINT_STORE command id drift");
static_assert(ENUM_CMDPACKET_REQUEST_DISJOINT_ITEM == 235,
              "REQUEST_DISJOINT_ITEM command id drift");
static_assert(ENUM_CMDPACKET_REPAIR_DISJOINT_MACHINE == 236,
              "REPAIR_DISJOINT_MACHINE command id drift");
static_assert(ENUM_CMDPACKET_UPGRADE_DISJOINT_MACHINE == 240,
              "UPGRADE_DISJOINT_MACHINE command id drift");
static_assert(ENUM_CMDPACKET_ENTER_DISJOINT_STORE == 241,
              "ENTER_DISJOINT_STORE command id drift");
static_assert(ENUM_NOTIPACKET_REQUEST_DISJOINT_ITEM == 203,
              "REQUEST_DISJOINT_ITEM notification id drift");
static_assert(ENUM_NOTIPACKET_CREATE_DISJOINT_STORE == 206,
              "CREATE_DISJOINT_STORE notification id drift");

enum {
    kMaximumDisjointStoreTitleBytes = 255,
    kMaximumDisjointResultEntries = 5,
};

struct DisjointItemResultEntry {
    DisjointItemResultEntry()
        : inventory_slot(0), item_id(0), item_count(0) {}

    int16_t inventory_slot;
    int32_t item_id;
    int32_t item_count;
};

template <typename Packet>
bool IsExactEmptyCommandRequest(Packet& packet, uint16_t command_id) {
    if (packet.get_index() != static_cast<int>(sizeof(CS_Header)) ||
        !packet.is_business_read_complete()) {
        return false;
    }
    const CS_Header* const header =
        reinterpret_cast<const CS_Header*>(packet.get_packet(0));
    return header && header->cmd == ENUM_PACKETCLASS_CMDPACKET &&
           header->type == command_id && header->length == sizeof(CS_Header);
}

template <typename Packet>
bool FinalizePacket(Packet& packet) {
    if (!packet.finalize(true)) {
        return false;
    }
    return packet.is_finallized() && packet.getLastError() == 0;
}

template <typename Packet>
bool BeginCommandSuccess(Packet& packet, uint16_t command_id) {
    return packet.clear() != 0 &&
           packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) == 1 &&
           packet.put_byte(1) == 1;
}

template <typename Packet>
bool BuildCreateDisjointStoreSuccess(Packet& packet) {
    return BeginCommandSuccess(
               packet, ENUM_CMDPACKET_CREATE_DISJOINT_STORE) &&
           FinalizePacket(packet);
}

// Handler 0x00B0C5C0 consumes money then machine endurance after success.
template <typename Packet>
bool BuildRepairDisjointMachineSuccess(Packet& packet,
                                       int32_t remaining_money,
                                       int32_t machine_endurance) {
    return BeginCommandSuccess(
               packet, ENUM_CMDPACKET_REPAIR_DISJOINT_MACHINE) &&
           packet.put_int(static_cast<int>(remaining_money)) == 1 &&
           packet.put_int(static_cast<int>(machine_endurance)) == 1 &&
           FinalizePacket(packet);
}

// Handler 0x00B15830 consumes money, one-based grade, then endurance.
template <typename Packet>
bool BuildUpgradeDisjointMachineSuccess(Packet& packet,
                                        int32_t remaining_money,
                                        int32_t one_based_machine_grade,
                                        int32_t machine_endurance) {
    return BeginCommandSuccess(
               packet, ENUM_CMDPACKET_UPGRADE_DISJOINT_MACHINE) &&
           packet.put_int(static_cast<int>(remaining_money)) == 1 &&
           packet.put_int(static_cast<int>(one_based_machine_grade)) == 1 &&
           packet.put_int(static_cast<int>(machine_endurance)) == 1 &&
           FinalizePacket(packet);
}

// Handler 0x00B1E710 consumes one-based grade, store cost, then endurance.
template <typename Packet>
bool BuildEnterDisjointStoreSuccess(Packet& packet,
                                    uint8_t one_based_machine_grade,
                                    int32_t disjoint_cost,
                                    int32_t machine_endurance) {
    return BeginCommandSuccess(
               packet, ENUM_CMDPACKET_ENTER_DISJOINT_STORE) &&
           packet.put_byte(one_based_machine_grade) == 1 &&
           packet.put_int(static_cast<int>(disjoint_cost)) == 1 &&
           packet.put_int(static_cast<int>(machine_endurance)) == 1 &&
           FinalizePacket(packet);
}

// Handler 0x00B24040 consumes the source identity, a bounded result list,
// remaining requester money, and owner-machine endurance.
template <typename Packet>
bool BuildRequestDisjointItemSuccess(
    Packet& packet,
    int16_t source_item_slot,
    uint8_t source_item_space,
    const DisjointItemResultEntry* entries,
    size_t entry_count,
    int32_t remaining_money,
    int32_t machine_endurance) {
    if ((!entries && entry_count != 0u) ||
        entry_count > static_cast<size_t>(kMaximumDisjointResultEntries)) {
        return false;
    }
    if (!BeginCommandSuccess(
            packet, ENUM_CMDPACKET_REQUEST_DISJOINT_ITEM) ||
        packet.put_short(source_item_slot) != 1 ||
        packet.put_byte(source_item_space) != 1 ||
        packet.put_byte(static_cast<uint8_t>(entry_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (packet.put_short(entries[index].inventory_slot) != 1 ||
            packet.put_int(static_cast<int>(entries[index].item_id)) != 1 ||
            packet.put_int(static_cast<int>(entries[index].item_count)) != 1) {
            return false;
        }
    }
    return packet.put_int(static_cast<int>(remaining_money)) == 1 &&
           packet.put_int(static_cast<int>(machine_endurance)) == 1 &&
           FinalizePacket(packet);
}

// NOTI203 has a one-byte success discriminator.  Its success and failure
// branches are both owned by the restored CDisjointer state machine.
template <typename Packet>
bool BuildRequestDisjointItemSuccessNotification(
    Packet& packet,
    int32_t owner_money,
    int32_t machine_endurance) {
    return packet.clear() != 0 &&
           packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_REQUEST_DISJOINT_ITEM) == 1 &&
           packet.put_byte(1) == 1 &&
           packet.put_int(static_cast<int>(owner_money)) == 1 &&
           packet.put_int(static_cast<int>(machine_endurance)) == 1 &&
           FinalizePacket(packet);
}

template <typename Packet>
bool BuildRequestDisjointItemFailureNotification(Packet& packet,
                                                  uint8_t error_code) {
    return packet.clear() != 0 &&
           packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_REQUEST_DISJOINT_ITEM) == 1 &&
           packet.put_byte(0) == 1 && packet.put_byte(error_code) == 1 &&
           FinalizePacket(packet);
}

// Handler 0x00B662C0 consumes owner id, LP32 CP936 title, location, and cost.
template <typename Packet>
bool BuildCreateDisjointStoreNotification(
    Packet& packet,
    uint16_t owner_unique_id,
    const char* title_cp936,
    size_t title_length,
    uint8_t village,
    uint8_t area,
    uint16_t position_x,
    uint16_t position_y,
    int32_t disjoint_cost) {
    if ((!title_cp936 && title_length != 0u) ||
        title_length >
            static_cast<size_t>(kMaximumDisjointStoreTitleBytes)) {
        return false;
    }
    if (packet.clear() == 0 ||
        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_CREATE_DISJOINT_STORE) != 1 ||
        packet.put_short(owner_unique_id) != 1 ||
        packet.put_int(static_cast<int>(title_length)) != 1 ||
        (title_length != 0u &&
         packet.put_str(title_cp936, static_cast<int>(title_length)) != 1) ||
        packet.put_byte(village) != 1 || packet.put_byte(area) != 1 ||
        packet.put_short(position_x) != 1 ||
        packet.put_short(position_y) != 1 ||
        packet.put_int(static_cast<int>(disjoint_cost)) != 1) {
        return false;
    }
    return FinalizePacket(packet);
}

}  // namespace disjoint_protocol
}  // namespace expert_job

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_DISJOINT_MACHINE_PROTOCOL_H_
