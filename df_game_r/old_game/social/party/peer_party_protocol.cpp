#include "old_game/social/party/peer_party_protocol.h"

#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/party.h"

#include <cstring>
#include <new>

namespace peer_party_protocol {
namespace {

PacketBuf* BeginPeerNotification(ENUM_NOTIPACKET packet_id) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate || candidate->clear() == 0 ||
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1) {
        delete candidate;
        return 0;
    }
    return candidate;
}

bool FinishPeerNotification(PacketGuard& destination,
                            PacketBuf* candidate,
                            int expected_body_size,
                            bool fields_written) {
    bool built = candidate && fields_written &&
                 candidate->get_index() ==
                     PacketBuf::PACKET_HEADER_SIZE + expected_body_size &&
                 candidate->getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE &&
                 candidate->finalize(true) != 0 &&
                 candidate->is_finallized() &&
                 candidate->getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE;
    PacketBuf* const output = destination.get();
    if (built && output) {
        destination.clear();
        output->copy(*candidate);
        built = destination.is_finallized() &&
                destination.getLastError() ==
                    PacketBuf::PACKETBUF_ERROR_NONE;
    } else {
        built = false;
    }
    delete candidate;
    return built;
}

}  // namespace

void InitializePartyInfoRecord(PartyInfoRecord* record,
                               uint16_t party_index,
                               uint8_t info_type) {
    if (!record) return;

    std::memset(record, 0, sizeof(*record));
    record->party_index = party_index;
    record->info_type = info_type;
    record->title = "";
    for (int slot = 0; slot < kPartyInfoWireSlotCount; ++slot) {
        record->members[slot].unique_id = 0xffffu;
        record->members[slot].reserved_status = 0u;
        record->members[slot].sex = 0xffu;
    }
}

bool AppendPartyInfoRecord(PacketGuard& packet,
                           const PartyInfoRecord& record) {
    if (packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    if (record.info_type > 5u) return false;
    if ((record.info_type == 0u || record.info_type == 2u) &&
        record.manager_seat >= kPartyInfoWireSlotCount) return false;
    if (record.info_type <= 1u && !record.title) return false;
    if (record.info_type <= 2u && record.has_member_extra_records != 0u) {
        // The client format of the variable extension is known, but the
        // restored server has no authoritative business producer for it yet.
        // Reject instead of advertising records that are not appended.
        return false;
    }

    if (packet.put_short(record.party_index) != 1 ||
        packet.put_byte(record.info_type) != 1) {
        return false;
    }

    if (record.info_type <= 1u) {
        if (packet.put_byte(record.title_index) != 1) {
            return false;
        }
        if (record.title_index == 0u) {
            const int title_length =
                static_cast<int>(std::strlen(record.title));
            if (packet.put_int(title_length) != 1 ||
                packet.put_str(record.title, title_length) != 1) {
                return false;
            }
        }

        // Target CN HandleNotiPartyInfo@0x00B52A90 consumes exactly two
        // bytes between the optional title and dungeon_index.  The 0828
        // user-event summary byte no longer exists at this position.
        if (packet.put_byte(record.return_user_party) != 1 ||
            packet.put_byte(record.member_limit) != 1 ||
            packet.put_short(record.dungeon_index) != 1 ||
            packet.put_byte(record.dungeon_difficulty) != 1 ||
            packet.put_byte(record.event_character_party) != 1) {
            return false;
        }
    }

    if (record.info_type == 0u || record.info_type == 2u) {
        for (int slot = 0; slot < kPartyInfoWireSlotCount; ++slot) {
            if (packet.put_short(record.members[slot].unique_id) != 1 ||
                packet.put_byte(record.members[slot].reserved_status) != 1 ||
                packet.put_byte(record.members[slot].sex) != 1) {
                return false;
            }
        }

        // HandleNotiPartyInfo@B52A90 stores this middle byte in the party
        // record and passes it to sub_12C8B90, which writes manager seat +56.
        // NOTI26 only changes the UDP host; it cannot replace this field.
        if (packet.put_byte(record.return_user_party) != 1 ||
            packet.put_byte(record.manager_seat) != 1 ||
            packet.put_byte(record.event_character_party) != 1) {
            return false;
        }
    }

    if (record.info_type == 5u) {
        if (packet.put_byte(record.type5_state) != 1) {
            return false;
        }
    }

    if (record.info_type <= 2u) {
        if (packet.put_byte(record.has_member_extra_records) != 1) {
            return false;
        }
    }
    return packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

void InitializePeerRequestNotification(
    PeerRequestNotification* notification) {
    if (notification) std::memset(notification, 0, sizeof(*notification));
}

void InitializePeerResponseNotification(
    PeerResponseNotification* notification) {
    if (notification) std::memset(notification, 0, sizeof(*notification));
}

bool BuildPeerRequestNotification(
    PacketGuard& destination,
    const PeerRequestNotification& notification) {
    int expected_body_size = 7;
    if (notification.request_type == 0u || notification.request_type == 10u) {
        expected_body_size += 6;
    } else if (notification.request_type == 1u) {
        expected_body_size += 4;
    } else if (notification.request_type == 4u) {
        expected_body_size += 3;
    }

    PacketBuf* const candidate =
        BeginPeerNotification(ENUM_NOTIPACKET_REQUEST_PEER);
    bool written = candidate &&
                   candidate->put_short(notification.requester_unique_id) ==
                       1 &&
                   candidate->put_byte(notification.request_type) == 1 &&
                   candidate->put_int(
                       static_cast<int>(notification.input_value)) == 1;
    if (written &&
        (notification.request_type == 0u || notification.request_type == 10u)) {
        written =
            candidate->put_short(notification.type0_or_10_value0) == 1 &&
            candidate->put_short(notification.type0_or_10_value1) == 1 &&
            candidate->put_short(notification.type0_or_10_value2) == 1;
    } else if (written && notification.request_type == 1u) {
        written = candidate->put_int(
                      static_cast<int>(notification.type1_create_time)) == 1;
    } else if (written && notification.request_type == 4u) {
        written = candidate->put_short(notification.type4_value) == 1 &&
                  candidate->put_byte(notification.type4_option) == 1;
    }
    return FinishPeerNotification(
        destination, candidate, expected_body_size, written);
}

bool BuildPeerResponseNotification(
    PacketGuard& destination,
    const PeerResponseNotification& notification) {
    int expected_body_size = 7;
    if (notification.response_type == 1u) {
        expected_body_size += 5;
    } else if (notification.response_type == 4u) {
        expected_body_size += 3 * kPartyInfoWireSlotCount;
    }

    PacketBuf* const candidate =
        BeginPeerNotification(ENUM_NOTIPACKET_RESPONSE_PEER);
    bool written = candidate &&
                   candidate->put_short(notification.peer_unique_id) == 1 &&
                   candidate->put_byte(notification.response_type) == 1 &&
                   candidate->put_int(
                       static_cast<int>(notification.input_value)) == 1;
    if (written && notification.response_type == 1u) {
        written = candidate->put_byte(notification.type1_reliability) == 1 &&
                  candidate->put_int(
                      static_cast<int>(notification.type1_create_time)) == 1;
    } else if (written && notification.response_type == 4u) {
        for (int slot = 0; slot < kPartyInfoWireSlotCount && written; ++slot) {
            written = candidate->put_short(
                          notification.type4_members[slot].unique_id) == 1 &&
                      candidate->put_byte(
                          notification.type4_members[slot].accepted) == 1;
        }
    }
    return FinishPeerNotification(
        destination, candidate, expected_body_size, written);
}

bool AppendPartyInfoRecord(PacketGuard& packet,
                           CParty* party,
                           uint8_t info_type) {
    if (!party) return false;

    PartyInfoRecord record;
    InitializePartyInfoRecord(
        &record, static_cast<uint16_t>(party->GetPartyIndex()), info_type);
    record.title_index = static_cast<uint8_t>(party->getTitleIndex());
    record.title = party->getTitle();
    record.return_user_party =
        static_cast<uint8_t>(party->IsReturnUserParty() ? 1 : 0);
    record.member_limit = static_cast<uint8_t>(party->getUserMax());
    record.dungeon_index = static_cast<uint16_t>(party->getDungIndex());
    record.dungeon_difficulty =
        static_cast<uint8_t>(party->getDungDiffi());
    record.event_character_party =
        static_cast<uint8_t>(party->IsEventCharacParty() ? 1 : 0);
    if (info_type == 0u || info_type == 2u) {
        const int manager_seat = party->GetMemberSlotNo(party->getManager());
        if (manager_seat < 0 || manager_seat >= kPartyRuntimeSlotCount ||
            !party->getManager() ||
            party->get_user(manager_seat) != party->getManager()) return false;
        record.manager_seat = static_cast<uint8_t>(manager_seat);
    }

    for (int slot = 0; slot < kPartyRuntimeSlotCount; ++slot) {
        CUser* const member = party->get_user(slot);
        if (!member) continue;

        record.members[slot].unique_id =
            static_cast<uint16_t>(member->get_unique_id());
        record.members[slot].reserved_status = 0u;
        const int sex = member->getSex();
        record.members[slot].sex =
            static_cast<uint8_t>(sex < 0 ? 1 : sex);
    }

    return AppendPartyInfoRecord(packet, record);
}

void AppendPeerResponseType4Members(
    PacketGuard& packet,
    const PeerResponseMemberRecord
        members[kPartyInfoWireSlotCount]) {
    for (int slot = 0; slot < kPartyInfoWireSlotCount; ++slot) {
        packet.put_short(members[slot].unique_id);
        packet.put_byte(members[slot].accepted);
    }
}

void AppendUserUdpEndpoint(PacketGuard& packet, CUser* user) {
    if (!user) return;

    CNetwork4096_450000& network = user->network_;
    packet.put_short(static_cast<uint16_t>(user->get_unique_id()));
    packet.put_int(static_cast<int>(network.get_inner_ip()));
    packet.put_int(static_cast<int>(network.get_ip()));
    packet.put_short(static_cast<uint16_t>(network.get_port()));
    packet.put_int(user->get_acc_id());
    packet.put_byte(network.get_nat_type());
    packet.put_int(static_cast<int>(network.get_mtu()));
    packet.put_byte(user->getCurCharacR()
                        ? user->getCurCharacStamina()
                        : 0);
}

int BuildWalkoutNotification(PacketGuard& packet,
                             uint8_t member_slot,
                             uint8_t walkout_reason) {
    if (member_slot >= kPartyRuntimeSlotCount ||
        packet.clear() != 1 ||
        packet.put_header(0, ENUM_NOTIPACKET_WALKOUT) != 1 ||
        packet.put_byte(member_slot) != 1 ||
        packet.put_byte(walkout_reason) != 1 ||
        packet.finalize(true) == 0) {
        return 0;
    }
    return packet.is_finallized() &&
                   packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE
               ? 1
               : 0;
}

}  // namespace peer_party_protocol
