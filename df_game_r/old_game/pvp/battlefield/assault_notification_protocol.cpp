#include "old_game/pvp/battlefield/assault_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace assault_notification_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kByteWireBytes = 1,
    kUInt16WireBytes = 2,
    kInt32WireBytes = 4,
};

static_assert(sizeof(int) == 4, "PacketBuf i32 writer requires 32-bit int");
static_assert(ENUM_NOTIPACKET_MOVE_ASSAULT_PLACE == 128,
              "MOVE_ASSAULT_PLACE notification id changed");
static_assert(ENUM_NOTIPACKET_COMPLETE_LOAD_ASSAULT == 129,
              "COMPLETE_LOAD_ASSAULT notification id changed");
static_assert(ENUM_NOTIPACKET_START_ASSAULT == 130,
              "START_ASSAULT notification id changed");
static_assert(ENUM_NOTIPACKET_DIE_ASSAULT_PLAYER == 131,
              "DIE_ASSAULT_PLAYER notification id changed");
static_assert(ENUM_NOTIPACKET_REVIVAL_ASSAULT_PLAYER == 133,
              "REVIVAL_ASSAULT_PLAYER notification id changed");
static_assert(ENUM_NOTIPACKET_VIEW_ASSAULT_ICON == 134,
              "VIEW_ASSAULT_ICON notification id changed");
static_assert(ENUM_NOTIPACKET_LEAVE_ASSAULT_PLACE == 135,
              "LEAVE_ASSAULT_PLACE notification id changed");
static_assert(ENUM_NOTIPACKET_CHANGE_HP == 136,
              "CHANGE_HP notification id changed");
static_assert(ENUM_NOTIPACKET_CLOSE_ASSAULT == 137,
              "CLOSE_ASSAULT notification id changed");
static_assert(ENUM_NOTIPACKET_TELEPORT == 138,
              "TELEPORT notification id changed");
static_assert(ENUM_NOTIPACKET_GIVE_ALARM == 139,
              "GIVE_ALARM notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool AddBodyBytes(size_t* body_size, size_t byte_count) {
    if (!body_size || *body_size > MaximumBodySize() ||
        byte_count > MaximumBodySize() - *body_size) {
        return false;
    }
    *body_size += byte_count;
    return true;
}

bool HasAppendCapacity(PacketBuf& packet, size_t byte_count) {
    const int index = packet.get_index();
    return index >= 0 &&
           index <= PacketBuf::PACKET_BUFFER_LIMIT -
                        kPacketIntegrityReserveBytes &&
           byte_count <= static_cast<size_t>(
                             PacketBuf::PACKET_BUFFER_LIMIT - index -
                             kPacketIntegrityReserveBytes);
}

bool BeginNotification(PacketBuf& candidate,
                       int packet_id,
                       size_t body_size) {
    return body_size <= MaximumBodySize() && candidate.clear() != 0 &&
           candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

bool FinalizeCandidate(PacketBuf& candidate, size_t expected_body_size) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE +
                   static_cast<int>(expected_body_size) &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, PacketBuf* candidate) {
    if (!candidate) {
        return false;
    }
    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildEmptyNotification(PacketBuf& packet, int packet_id) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built = BeginNotification(*candidate, packet_id, 0u) &&
                       FinalizeCandidate(*candidate, 0u);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

bool BuildUInt16Notification(PacketBuf& packet,
                             int packet_id,
                             uint16_t value) {
    const size_t body_size = kUInt16WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate, packet_id, body_size) &&
        candidate->put_short(static_cast<int>(value)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

bool BuildTwoUInt16Notification(PacketBuf& packet,
                                int packet_id,
                                uint16_t first_value,
                                uint16_t second_value) {
    const size_t body_size = 2u * kUInt16WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate, packet_id, body_size) &&
        candidate->put_short(static_cast<int>(first_value)) == 1 &&
        candidate->put_short(static_cast<int>(second_value)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

bool BuildByteNotification(PacketBuf& packet,
                           int packet_id,
                           uint8_t value) {
    const size_t body_size = kByteWireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built = BeginNotification(*candidate, packet_id, body_size) &&
                       candidate->put_byte(static_cast<int>(value)) == 1 &&
                       FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

bool BuildUInt16Int32Notification(PacketBuf& packet,
                                  int packet_id,
                                  uint16_t first_value,
                                  int32_t second_value) {
    const size_t body_size = kUInt16WireBytes + kInt32WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate, packet_id, body_size) &&
        candidate->put_short(static_cast<int>(first_value)) == 1 &&
        candidate->put_int(static_cast<int>(second_value)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: handler 0x00B3F360 reads i32,u8,u8,u16,u16,
// u8 participant count, count*(u8,u8,u16), u8 viewer count, count*u16.
bool BuildMoveAssaultPlaceNotification(
    PacketBuf& packet,
    int32_t assault_place_id,
    uint8_t village,
    uint8_t area,
    uint16_t request_user_unique_id,
    uint16_t assaulted_user_unique_id,
    const AssaultParticipantEntry* participants,
    size_t participant_count,
    const uint16_t* area_viewer_unique_ids,
    size_t area_viewer_count) {
    if (participant_count > kMaximumAssaultParticipants ||
        area_viewer_count > kMaximumAssaultAreaViewers ||
        (participant_count != 0u && !participants) ||
        (area_viewer_count != 0u && !area_viewer_unique_ids)) {
        return false;
    }
    size_t body_size = kInt32WireBytes + 2u * kByteWireBytes +
                       2u * kUInt16WireBytes + kByteWireBytes;
    if (!AddBodyBytes(&body_size, participant_count * 4u) ||
        !AddBodyBytes(&body_size, kByteWireBytes) ||
        !AddBodyBytes(&body_size,
                      area_viewer_count * kUInt16WireBytes)) {
        return false;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_MOVE_ASSAULT_PLACE,
                     body_size) &&
                 candidate->put_int(static_cast<int>(assault_place_id)) == 1 &&
                 candidate->put_byte(static_cast<int>(village)) == 1 &&
                 candidate->put_byte(static_cast<int>(area)) == 1 &&
                 candidate->put_short(
                     static_cast<int>(request_user_unique_id)) == 1 &&
                 candidate->put_short(
                     static_cast<int>(assaulted_user_unique_id)) == 1 &&
                 candidate->put_byte(
                     static_cast<int>(participant_count)) == 1;
    for (size_t index = 0; built && index < participant_count; ++index) {
        built = candidate->put_byte(
                    static_cast<int>(participants[index].slot_index)) == 1 &&
                candidate->put_byte(
                    static_cast<int>(participants[index].team)) == 1 &&
                candidate->put_short(
                    static_cast<int>(participants[index].unique_id)) == 1;
    }
    if (built) {
        built = candidate->put_byte(
                    static_cast<int>(area_viewer_count)) == 1;
    }
    for (size_t index = 0; built && index < area_viewer_count; ++index) {
        built = candidate->put_short(
                    static_cast<int>(area_viewer_unique_ids[index])) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2E1F0 reads one u16.
bool BuildCompleteLoadAssaultNotification(PacketBuf& packet,
                                          uint16_t user_unique_id) {
    return BuildUInt16Notification(
        packet, ENUM_NOTIPACKET_COMPLETE_LOAD_ASSAULT, user_unique_id);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2E230 reads exactly two u16 values.
bool BuildStartAssaultNotification(PacketBuf& packet,
                                   uint16_t request_user_unique_id,
                                   uint16_t assaulted_user_unique_id) {
    return BuildTwoUInt16Notification(
        packet,
        ENUM_NOTIPACKET_START_ASSAULT,
        request_user_unique_id,
        assaulted_user_unique_id);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2E340 reads one u16.
bool BuildDieAssaultPlayerNotification(PacketBuf& packet,
                                       uint16_t user_unique_id) {
    return BuildUInt16Notification(
        packet, ENUM_NOTIPACKET_DIE_ASSAULT_PLAYER, user_unique_id);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B31C10 reads one u16.
bool BuildRevivalAssaultPlayerNotification(PacketBuf& packet,
                                           uint16_t user_unique_id) {
    return BuildUInt16Notification(
        packet, ENUM_NOTIPACKET_REVIVAL_ASSAULT_PLAYER, user_unique_id);
}

bool AppendAssaultIconRecordBody(PacketBuf& packet,
                                 const AssaultIconRecord& record) {
    if (record.member_count > kMaximumAssaultIconMembers) {
        return false;
    }
    size_t body_size = kInt32WireBytes + kByteWireBytes;
    if (record.visible != 0u &&
        (!AddBodyBytes(&body_size,
                       2u * kUInt16WireBytes + kInt32WireBytes +
                           kUInt16WireBytes) ||
         !AddBodyBytes(&body_size,
                       static_cast<size_t>(record.member_count) * 3u))) {
        return false;
    }
    if (!HasAppendCapacity(packet, body_size) ||
        packet.put_int(static_cast<int>(record.assault_place_id)) != 1 ||
        packet.put_byte(static_cast<int>(record.visible)) != 1) {
        return false;
    }
    if (record.visible == 0u) {
        return true;
    }
    if (packet.put_short(static_cast<int>(record.position_x)) != 1 ||
        packet.put_short(static_cast<int>(record.position_y)) != 1 ||
        packet.put_int(static_cast<int>(record.assault_start_second)) != 1 ||
        packet.put_short(static_cast<int>(record.member_count)) != 1) {
        return false;
    }
    for (size_t index = 0; index < record.member_count; ++index) {
        if (packet.put_short(
                static_cast<int>(record.members[index].unique_id)) != 1 ||
            packet.put_byte(
                static_cast<int>(record.members[index].direction)) != 1) {
            return false;
        }
    }
    return true;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2E3A0 reads u16 record count; each
// record is i32 place id,u8 visible and, when visible, u16 x,u16 y,
// i32 assault-start second,u16 member count,count*(u16 id,u8 direction).
bool BuildViewAssaultIconNotification(PacketBuf& packet,
                                      const AssaultIconRecord* records,
                                      size_t record_count) {
    if (record_count > 65535u || (record_count != 0u && !records)) {
        return false;
    }
    size_t body_size = kUInt16WireBytes;
    for (size_t index = 0; index < record_count; ++index) {
        if (records[index].member_count > kMaximumAssaultIconMembers ||
            !AddBodyBytes(&body_size,
                          kInt32WireBytes + kByteWireBytes)) {
            return false;
        }
        if (records[index].visible != 0u &&
            (!AddBodyBytes(&body_size,
                           2u * kUInt16WireBytes + kInt32WireBytes +
                               kUInt16WireBytes) ||
             !AddBodyBytes(
                 &body_size,
                 static_cast<size_t>(records[index].member_count) * 3u))) {
            return false;
        }
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_VIEW_ASSAULT_ICON,
                     body_size) &&
                 candidate->put_short(static_cast<int>(record_count)) == 1;
    for (size_t index = 0; built && index < record_count; ++index) {
        built = AppendAssaultIconRecordBody(*candidate, records[index]);
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2E4E0 reads one u16.
bool BuildLeaveAssaultPlaceNotification(PacketBuf& packet,
                                        uint16_t user_unique_id) {
    return BuildUInt16Notification(
        packet, ENUM_NOTIPACKET_LEAVE_ASSAULT_PLACE, user_unique_id);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2E520 reads u16 then i32.
bool BuildChangeAssaultHpNotification(PacketBuf& packet,
                                      uint16_t user_unique_id,
                                      int32_t hp) {
    return BuildUInt16Int32Notification(
        packet, ENUM_NOTIPACKET_CHANGE_HP, user_unique_id, hp);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2FCF0 reads one u8.
bool BuildCloseAssaultNotification(PacketBuf& packet,
                                   uint8_t hp_value) {
    return BuildByteNotification(
        packet, ENUM_NOTIPACKET_CLOSE_ASSAULT, hp_value);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B44AE0 reads u16,u16,u16,u8.
bool BuildAssaultTeleportNotification(PacketBuf& packet,
                                      uint16_t user_unique_id,
                                      uint16_t position_x,
                                      uint16_t position_y,
                                      uint8_t direction) {
    const size_t body_size = 3u * kUInt16WireBytes + kByteWireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(
            *candidate, ENUM_NOTIPACKET_TELEPORT, body_size) &&
        candidate->put_short(static_cast<int>(user_unique_id)) == 1 &&
        candidate->put_short(static_cast<int>(position_x)) == 1 &&
        candidate->put_short(static_cast<int>(position_y)) == 1 &&
        candidate->put_byte(static_cast<int>(direction)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B44B70 performs no packet read.
bool BuildGiveAssaultAlarmNotification(PacketBuf& packet) {
    return BuildEmptyNotification(packet, ENUM_NOTIPACKET_GIVE_ALARM);
}

}  // namespace assault_notification_protocol
