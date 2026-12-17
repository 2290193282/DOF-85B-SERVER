#include "old_game/social/group/group_chat_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace group_chat_notification_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kLengthPrefixBytes = 4,
    kCreateGroupStatusBodySize = 1,
    kCreateGroupFullFixedBodySize = 6,
    kInviteMemberStatusBodySize = 1,
    kInviteMemberFullFixedBodySize = 7,
    kMemberListFixedBodySize = 5,
    kLeaveUserFixedBodySize = 8,
    kMessageGroupChatFixedBodySize = 12,
    kGroupChatUserStateFixedBodySize = 5,
    kGroupChatUserStateEntryFixedBodySize = 5,
};

static_assert(ENUM_NOTIPACKET_CREATE_GROUP == 362,
              "create-group notification id changed");
static_assert(ENUM_NOTIPACKET_INVITE_MEMBER == 363,
              "invite-member notification id changed");
static_assert(ENUM_NOTIPACKET_INVITE_MEMBER_LIST == 364,
              "invite-member-list notification id changed");
static_assert(ENUM_NOTIPACKET_GROUP_MEMBER_LIST == 365,
              "group-member-list notification id changed");
static_assert(ENUM_NOTIPACKET_LEAVE_USER_FROM_GROUP == 366,
              "leave-user-from-group notification id changed");
static_assert(ENUM_NOTIPACKET_MESSAGE_GROUP_CHAT == 367,
              "message-group-chat notification id changed");
static_assert(ENUM_NOTIPACKET_GROUP_CHAT_USER_STATE == 368,
              "group-chat-user-state notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kIntegrityReserveBytes);
}

bool AddBodySize(size_t addition, size_t* total) {
    if (!total || addition > MaximumBodySize() - *total) {
        return false;
    }
    *total += addition;
    return true;
}

bool IsValidEncodedString(const EncodedStringView& value,
                          size_t maximum_length,
                          bool allow_empty) {
    if ((!allow_empty && value.length == 0u) ||
        value.length > maximum_length ||
        (value.length != 0u && !value.data)) {
        return false;
    }
    for (size_t index = 0u; index < value.length; ++index) {
        if (value.data[index] == '\0') {
            return false;
        }
    }
    return true;
}

bool CalculateMemberListSize(const EncodedStringView* member_names,
                             size_t member_count,
                             size_t* body_size) {
    if (!body_size || member_count > kMaximumGroupMemberCount ||
        (member_count != 0u && !member_names)) {
        return false;
    }
    for (size_t index = 0u; index < member_count; ++index) {
        if (!IsValidEncodedString(
                member_names[index],
                kMaximumEncodedGroupMemberNameLength,
                false) ||
            !AddBodySize(kLengthPrefixBytes + member_names[index].length,
                         body_size)) {
            return false;
        }
    }
    return true;
}

bool PutEncodedString(PacketBuf& packet, const EncodedStringView& value) {
    if (packet.put_int(static_cast<int>(value.length)) != 1) {
        return false;
    }
    return value.length == 0u ||
           packet.put_str(value.data, static_cast<int>(value.length)) == 1;
}

bool PutMemberList(PacketBuf& packet,
                   const EncodedStringView* member_names,
                   size_t member_count) {
    if (packet.put_byte(static_cast<int>(member_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < member_count; ++index) {
        if (!PutEncodedString(packet, member_names[index])) {
            return false;
        }
    }
    return true;
}

PacketBuf* BeginNotificationCandidate(int packet_id) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return 0;
    }
    if (candidate->clear() == 0 ||
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1) {
        delete candidate;
        return 0;
    }
    return candidate;
}

bool FinalizeAndCommit(PacketBuf& destination,
                       PacketBuf* candidate,
                       size_t expected_body_size) {
    if (!candidate ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        expected_body_size > MaximumBodySize() ||
        candidate->get_index() !=
            PacketBuf::PACKET_HEADER_SIZE +
                static_cast<int>(expected_body_size) ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate->finalize(true) == 0 || !candidate->is_finallized() ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsCreateGroupStatusOnly(uint8_t result_code) {
    return result_code == 77u || result_code == 100u ||
           result_code == 101u;
}

bool IsInviteMemberStatusOnly(uint8_t result_code) {
    return result_code == 100u || result_code == 102u;
}

bool BuildStatusOnlyNotification(PacketBuf& destination,
                                 int packet_id,
                                 uint8_t result_code,
                                 size_t expected_body_size) {
    PacketBuf* const candidate = BeginNotificationCandidate(packet_id);
    if (!candidate) {
        return false;
    }
    bool built = candidate->put_byte(result_code) == 1;
    if (built) {
        built = FinalizeAndCommit(
            destination, candidate, expected_body_size);
    }
    delete candidate;
    return built;
}

bool BuildMemberListNotification(PacketBuf& destination,
                                 int packet_id,
                                 uint32_t group_id,
                                 const EncodedStringView* member_names,
                                 size_t member_count) {
    size_t body_size = kMemberListFixedBodySize;
    if (!CalculateMemberListSize(member_names, member_count, &body_size)) {
        return false;
    }
    PacketBuf* const candidate = BeginNotificationCandidate(packet_id);
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_int(static_cast<int32_t>(group_id)) == 1 &&
        PutMemberList(*candidate, member_names, member_count);
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiCreateGroup @0x01C5C240 reads result:u8.
// Results 77/100/101 return before any tail read; every other value reads
// group_id:u32 + member_count:u8 + member_name:dstr[count].
bool BuildCreateGroupStatusNotification(PacketBuf& destination,
                                        uint8_t result_code) {
    if (!IsCreateGroupStatusOnly(result_code)) {
        return false;
    }
    return BuildStatusOnlyNotification(
        destination,
        ENUM_NOTIPACKET_CREATE_GROUP,
        result_code,
        kCreateGroupStatusBodySize);
}

bool BuildCreateGroupNotification(PacketBuf& destination,
                                  uint8_t result_code,
                                  uint32_t group_id,
                                  const EncodedStringView* member_names,
                                  size_t member_count) {
    size_t body_size = kCreateGroupFullFixedBodySize;
    if (IsCreateGroupStatusOnly(result_code) ||
        !CalculateMemberListSize(member_names, member_count, &body_size)) {
        return false;
    }
    PacketBuf* const candidate =
        BeginNotificationCandidate(ENUM_NOTIPACKET_CREATE_GROUP);
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_byte(result_code) == 1 &&
        candidate->put_int(static_cast<int32_t>(group_id)) == 1 &&
        PutMemberList(*candidate, member_names, member_count);
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: HandleNotiInviteGroupMember @0x01C5CB50 reads
// status-only result 100/102, otherwise result:u8 + group_id:u32 followed by
// two independent u8-counted dstr lists.
bool BuildInviteMemberStatusNotification(PacketBuf& destination,
                                          uint8_t result_code) {
    if (!IsInviteMemberStatusOnly(result_code)) {
        return false;
    }
    return BuildStatusOnlyNotification(
        destination,
        ENUM_NOTIPACKET_INVITE_MEMBER,
        result_code,
        kInviteMemberStatusBodySize);
}

bool BuildInviteMemberNotification(
    PacketBuf& destination,
    uint8_t result_code,
    uint32_t group_id,
    const EncodedStringView* primary_member_names,
    size_t primary_member_count,
    const EncodedStringView* secondary_member_names,
    size_t secondary_member_count) {
    size_t body_size = kInviteMemberFullFixedBodySize;
    if (IsInviteMemberStatusOnly(result_code) ||
        !CalculateMemberListSize(
            primary_member_names, primary_member_count, &body_size) ||
        !CalculateMemberListSize(
            secondary_member_names, secondary_member_count, &body_size)) {
        return false;
    }
    PacketBuf* const candidate =
        BeginNotificationCandidate(ENUM_NOTIPACKET_INVITE_MEMBER);
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_byte(result_code) == 1 &&
        candidate->put_int(static_cast<int32_t>(group_id)) == 1 &&
        PutMemberList(
            *candidate, primary_member_names, primary_member_count) &&
        PutMemberList(
            *candidate, secondary_member_names, secondary_member_count);
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: HandleNotiInviteGroupMemberList @0x01C5C620 and
// HandleNotiGroupMemberList @0x01C5D090 each read group_id:u32 followed by a
// u8-counted sequence of member_name:dstr records.
bool BuildInviteMemberListNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const EncodedStringView* member_names,
    size_t member_count) {
    return BuildMemberListNotification(
        destination,
        ENUM_NOTIPACKET_INVITE_MEMBER_LIST,
        group_id,
        member_names,
        member_count);
}

bool BuildGroupMemberListNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const EncodedStringView* member_names,
    size_t member_count) {
    return BuildMemberListNotification(
        destination,
        ENUM_NOTIPACKET_GROUP_MEMBER_LIST,
        group_id,
        member_names,
        member_count);
}

// CLIENT_IDA_EVIDENCE: HandleNotiLeaveUserFromGroup @0x01C5B8B0 reads
// group_id:u32 + leaving_member_name:dstr.
bool BuildLeaveUserFromGroupNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const EncodedStringView& leaving_member_name) {
    if (!IsValidEncodedString(
            leaving_member_name,
            kMaximumEncodedGroupMemberNameLength,
            false)) {
        return false;
    }
    const size_t body_size =
        kLeaveUserFixedBodySize + leaving_member_name.length;
    PacketBuf* const candidate =
        BeginNotificationCandidate(ENUM_NOTIPACKET_LEAVE_USER_FROM_GROUP);
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_int(static_cast<int32_t>(group_id)) == 1 &&
        PutEncodedString(*candidate, leaving_member_name);
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: HandleNotiMessageGroupChat @0x01C5B9D0 reads
// group_id:u32 + sender_name:dstr + message:dstr.
bool BuildMessageGroupChatNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const EncodedStringView& sender_name,
    const EncodedStringView& message) {
    if (!IsValidEncodedString(
            sender_name,
            kMaximumEncodedGroupMemberNameLength,
            false) ||
        !IsValidEncodedString(
            message,
            kMaximumEncodedGroupChatMessageLength,
            true)) {
        return false;
    }
    const size_t body_size = kMessageGroupChatFixedBodySize +
                             sender_name.length + message.length;
    PacketBuf* const candidate =
        BeginNotificationCandidate(ENUM_NOTIPACKET_MESSAGE_GROUP_CHAT);
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_int(static_cast<int32_t>(group_id)) == 1 &&
        PutEncodedString(*candidate, sender_name) &&
        PutEncodedString(*candidate, message);
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: HandleNotiGroupChatUserState @0x01C5BB80 reads
// group_id:u32 + member_count:u8 + (member_name:dstr + state:u8)[count].
bool BuildGroupChatUserStateNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const GroupChatUserStateEntry* entries,
    size_t entry_count) {
    if (entry_count > kMaximumGroupMemberCount ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    size_t body_size = kGroupChatUserStateFixedBodySize;
    for (size_t index = 0u; index < entry_count; ++index) {
        if (!IsValidEncodedString(
                entries[index].member_name,
                kMaximumEncodedGroupMemberNameLength,
                false) ||
            !AddBodySize(kGroupChatUserStateEntryFixedBodySize +
                             entries[index].member_name.length,
                         &body_size)) {
            return false;
        }
    }
    PacketBuf* const candidate =
        BeginNotificationCandidate(ENUM_NOTIPACKET_GROUP_CHAT_USER_STATE);
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_int(static_cast<int32_t>(group_id)) == 1 &&
        candidate->put_byte(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = PutEncodedString(*candidate, entries[index].member_name) &&
                candidate->put_byte(entries[index].state) == 1;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace group_chat_notification_protocol
