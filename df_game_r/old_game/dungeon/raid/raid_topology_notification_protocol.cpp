#include "old_game/dungeon/raid/raid_topology_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "old_data/PVF/etc/raid/raid_script.h"

#include <limits.h>
#include <new>
#include <set>

namespace raid {
namespace {

const size_t kWireByteSize = 1u;
const size_t kWireInt16Size = 2u;
const size_t kWireInt32Size = 4u;
const size_t kMemberFixedWireSize = 26u;
const size_t kRaidObjectFixedWireSize = 24u;
const size_t kMaximumEncodedNameLength = 255u;

PacketBuf* BeginNotification(ENUM_NOTIPACKET packet_id) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate || candidate->clear() == 0 ||
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1) {
        delete candidate;
        return 0;
    }
    return candidate;
}

bool BodySizeFits(size_t body_size) {
    return body_size <=
           static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT -
                               PacketBuf::PACKET_HEADER_SIZE);
}

bool AddWireSize(size_t* body_size, size_t additional_size) {
    if (!body_size ||
        additional_size >
            static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT) -
                *body_size) {
        return false;
    }
    *body_size += additional_size;
    return BodySizeFits(*body_size);
}

bool FinishNotification(PacketBuf& destination,
                        PacketBuf* candidate,
                        size_t expected_body_size,
                        bool fields_written) {
    bool built = destination.getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE &&
                 candidate && fields_written &&
                 BodySizeFits(expected_body_size) &&
                 candidate->get_index() ==
                     PacketBuf::PACKET_HEADER_SIZE +
                         static_cast<int>(expected_body_size) &&
                 candidate->getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE &&
                 candidate->finalize(true) != 0 &&
                 candidate->is_finallized() &&
                 candidate->getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE;
    if (built) {
        destination.copy(*candidate);
        built = destination.is_finallized() &&
                destination.getLastError() ==
                    PacketBuf::PACKETBUF_ERROR_NONE;
    }
    delete candidate;
    return built;
}

bool HasEmbeddedNull(const std::string& value) {
    return value.find('\0') != std::string::npos;
}

bool ValidateMember(const RaidTopologyMember& member,
                    size_t* wire_size) {
    if (!wire_size || member.user_id == 0u || member.character_id == 0u ||
        member.character_name_cp936.empty() ||
        member.character_name_cp936.size() > kMaximumEncodedNameLength ||
        member.character_name_cp936.size() >
            static_cast<size_t>(INT_MAX) ||
        HasEmbeddedNull(member.character_name_cp936) ||
        member.reserved_value_00 != 0u ||
        member.reserved_value_01 != 0u || member.reserved_state != 0u) {
        return false;
    }
    *wire_size = kMemberFixedWireSize +
                 member.character_name_cp936.size();
    return BodySizeFits(*wire_size);
}

bool ValidateRaid(const RaidTopologySnapshot& raid,
                  bool include_members,
                  size_t* wire_size) {
    if (!wire_size || raid.raid_id <= 0 ||
        raid.raid_name_cp936.empty() ||
        raid.raid_name_cp936.size() > kMaximumEncodedNameLength ||
        raid.raid_name_cp936.size() > static_cast<size_t>(INT_MAX) ||
        HasEmbeddedNull(raid.raid_name_cp936) ||
        raid.reserved_value_00 != 0 || raid.reserved_value_01 != 0) {
        return false;
    }

    size_t leader_size = 0u;
    if (!ValidateMember(raid.leader, &leader_size)) {
        return false;
    }
    size_t total = kRaidObjectFixedWireSize +
                   raid.raid_name_cp936.size();
    if (!AddWireSize(&total, leader_size)) {
        return false;
    }
    if (!include_members) {
        *wire_size = total;
        return true;
    }
    if (raid.members.empty() ||
        raid.members.size() > static_cast<size_t>(kMaximumMemberCount) ||
        raid.members.size() > static_cast<size_t>(UCHAR_MAX) ||
        !AddWireSize(&total, kWireByteSize)) {
        return false;
    }

    std::set<uint16_t> user_ids;
    std::set<uint32_t> character_ids;
    bool leader_present = false;
    try {
        for (size_t index = 0u; index < raid.members.size(); ++index) {
            const RaidTopologyMember& member = raid.members[index];
            size_t member_size = 0u;
            if (!ValidateMember(member, &member_size) ||
                !user_ids.insert(member.user_id).second ||
                !character_ids.insert(member.character_id).second ||
                !AddWireSize(&total, member_size)) {
                return false;
            }
            if (member.user_id == raid.leader.user_id &&
                member.character_id == raid.leader.character_id) {
                leader_present = true;
            }
        }
    } catch (const std::bad_alloc&) {
        return false;
    }
    if (!leader_present) {
        return false;
    }
    *wire_size = total;
    return true;
}

bool WriteLengthPrefixedString(PacketBuf* packet,
                               const std::string& value) {
    return packet &&
           packet->put_int(static_cast<int>(value.size())) == 1 &&
           packet->put_str(value.data(), static_cast<int>(value.size())) == 1;
}

bool WriteMember(PacketBuf* packet, const RaidTopologyMember& member) {
    return packet &&
           packet->put_short(static_cast<int>(member.user_id)) == 1 &&
           packet->put_int(static_cast<int>(member.character_id)) == 1 &&
           WriteLengthPrefixedString(packet,
                                     member.character_name_cp936) &&
           packet->put_int(static_cast<int>(member.job)) == 1 &&
           packet->put_byte(static_cast<int>(member.grow_type)) == 1 &&
           packet->put_short(static_cast<int>(member.party_group)) == 1 &&
           packet->put_int(static_cast<int>(member.reserved_value_00)) == 1 &&
           packet->put_int(static_cast<int>(member.reserved_value_01)) == 1 &&
           packet->put_byte(static_cast<int>(member.reserved_state)) == 1;
}

bool WriteRaidObject(PacketBuf* packet,
                     const RaidTopologySnapshot& raid) {
    return packet && packet->put_int(raid.raid_id) == 1 &&
           WriteLengthPrefixedString(packet, raid.raid_name_cp936) &&
           packet->put_int(raid.reserved_value_00) == 1 &&
           packet->put_int(raid.raid_state) == 1 &&
           packet->put_int(raid.state_argument) == 1 &&
           packet->put_int(raid.reserved_value_01) == 1 &&
           WriteMember(packet, raid.leader);
}

bool WriteMemberList(PacketBuf* packet,
                     const std::vector<RaidTopologyMember>& members) {
    bool written = packet &&
                   packet->put_byte(static_cast<int>(members.size())) == 1;
    for (size_t index = 0u; written && index < members.size(); ++index) {
        written = WriteMember(packet, members[index]);
    }
    return written;
}

}  // namespace

RaidTopologyMember::RaidTopologyMember()
    : user_id(0u),
      character_id(0u),
      character_name_cp936(),
      job(0u),
      grow_type(0u),
      party_group(0u),
      reserved_value_00(0u),
      reserved_value_01(0u),
      reserved_state(0u) {}

RaidTopologySnapshot::RaidTopologySnapshot()
    : raid_id(0),
      raid_name_cp936(),
      reserved_value_00(0),
      raid_state(0),
      state_argument(0),
      reserved_value_01(0),
      leader(),
      members() {}

RaidWaitingMember::RaidWaitingMember() : user_id(0u), party_group(0) {}

static_assert(sizeof(int32_t) == kWireInt32Size,
              "Raid topology int32 wire width changed");
static_assert(sizeof(uint16_t) == kWireInt16Size,
              "Raid topology uint16 wire width changed");
static_assert(sizeof(uint8_t) == kWireByteSize,
              "Raid topology byte wire width changed");
static_assert(ENUM_NOTIPACKET_RAID_LIST == 589,
              "Raid list notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_MODIFY == 590,
              "Raid modify notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_WAITING_LIST == 591,
              "Raid waiting-list notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_WAITING_MODIFY == 592,
              "Raid waiting-modify notification id changed");
static_assert(ENUM_NOTIPACKET_PREPARE_START_RAID == 593,
              "Raid prepare-start notification id changed");
static_assert(ENUM_NOTIPACKET_START_RAID == 594,
              "Raid start enum tombstone id changed");

bool BuildRaidListNotification(PacketBuf& destination,
                               const RaidTopologySnapshot* raids,
                               size_t raid_count) {
    size_t body_size = kWireInt32Size;
    if ((raid_count != 0u && !raids) ||
        raid_count > static_cast<size_t>(INT_MAX)) {
        return false;
    }
    for (size_t index = 0u; index < raid_count; ++index) {
        size_t raid_size = 0u;
        if (!ValidateRaid(raids[index], true, &raid_size) ||
            !AddWireSize(&body_size, raid_size)) {
            return false;
        }
    }

    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_LIST);
    bool written = candidate &&
                   candidate->put_int(static_cast<int>(raid_count)) == 1;
    for (size_t index = 0u; written && index < raid_count; ++index) {
        written = WriteRaidObject(candidate, raids[index]) &&
                  WriteMemberList(candidate, raids[index].members);
    }
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidModifyNotification(PacketBuf& destination,
                                 int32_t raid_id,
                                 RaidTopologyModifyOperation operation,
                                 const RaidTopologySnapshot* raid) {
    if (raid_id <= 0 ||
        operation < RAID_TOPOLOGY_CREATE_OR_REFRESH ||
        operation > RAID_TOPOLOGY_UPDATE_MEMBERS ||
        (operation != RAID_TOPOLOGY_REMOVE && !raid) ||
        (raid && raid->raid_id != raid_id)) {
        return false;
    }

    size_t body_size = 2u * kWireInt32Size;
    if (operation == RAID_TOPOLOGY_CREATE_OR_REFRESH ||
        operation == RAID_TOPOLOGY_UPDATE_OBJECT) {
        size_t raid_size = 0u;
        if (!ValidateRaid(*raid,
                          operation == RAID_TOPOLOGY_CREATE_OR_REFRESH,
                          &raid_size) ||
            !AddWireSize(&body_size, raid_size)) {
            return false;
        }
        if (operation == RAID_TOPOLOGY_CREATE_OR_REFRESH) {
            // ValidateRaid already included the member-list byte and rows.
        }
    } else if (operation == RAID_TOPOLOGY_UPDATE_MEMBERS) {
        size_t complete_size = 0u;
        size_t object_size = 0u;
        if (!ValidateRaid(*raid, true, &complete_size) ||
            !ValidateRaid(*raid, false, &object_size) ||
            complete_size < object_size ||
            !AddWireSize(&body_size, complete_size - object_size)) {
            return false;
        }
    }

    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_MODIFY);
    bool written = candidate && candidate->put_int(raid_id) == 1 &&
                   candidate->put_int(static_cast<int>(operation)) == 1;
    if (written && (operation == RAID_TOPOLOGY_CREATE_OR_REFRESH ||
                    operation == RAID_TOPOLOGY_UPDATE_OBJECT)) {
        written = WriteRaidObject(candidate, *raid);
    }
    if (written && (operation == RAID_TOPOLOGY_CREATE_OR_REFRESH ||
                    operation == RAID_TOPOLOGY_UPDATE_MEMBERS)) {
        written = WriteMemberList(candidate, raid->members);
    }
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidWaitingListNotification(PacketBuf& destination,
                                      const RaidWaitingMember* members,
                                      size_t member_count) {
    size_t body_size = kWireInt32Size;
    if ((member_count != 0u && !members) ||
        member_count > static_cast<size_t>(INT_MAX) ||
        member_count > static_cast<size_t>(kMaximumMemberCount) ||
        !AddWireSize(&body_size,
                     member_count * (kWireInt16Size + kWireInt32Size))) {
        return false;
    }
    for (size_t index = 0u; index < member_count; ++index) {
        if (members[index].user_id == 0u) {
            return false;
        }
    }

    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_WAITING_LIST);
    bool written = candidate &&
                   candidate->put_int(static_cast<int>(member_count)) == 1;
    for (size_t index = 0u; written && index < member_count; ++index) {
        written = candidate->put_short(
                      static_cast<int>(members[index].user_id)) == 1 &&
                  candidate->put_int(members[index].party_group) == 1;
    }
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidWaitingModifyNotification(
    PacketBuf& destination,
    RaidWaitingModifyOperation operation,
    const RaidWaitingMember& member) {
    if ((operation != RAID_WAITING_ADD &&
         operation != RAID_WAITING_REMOVE) ||
        member.user_id == 0u) {
        return false;
    }
    const size_t body_size = kWireByteSize + kWireInt16Size +
                             (operation == RAID_WAITING_ADD
                                  ? kWireInt32Size
                                  : 0u);
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_WAITING_MODIFY);
    bool written = candidate &&
                   candidate->put_byte(static_cast<int>(operation)) == 1 &&
                   candidate->put_short(static_cast<int>(member.user_id)) == 1;
    if (written && operation == RAID_WAITING_ADD) {
        written = candidate->put_int(member.party_group) == 1;
    }
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildPrepareStartRaidNotification(PacketBuf& destination) {
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_PREPARE_START_RAID);
    return FinishNotification(destination, candidate, 0u,
                              candidate != 0);
}

}  // namespace raid
