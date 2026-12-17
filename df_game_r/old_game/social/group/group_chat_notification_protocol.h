#ifndef OLDSRV_OLD_GAME_SOCIAL_GROUP_GROUP_CHAT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GROUP_GROUP_CHAT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace group_chat_notification_protocol {

enum {
    // Packet_ReadLengthPrefixedStringToWide receives capacity 0x80 for every
    // group-member name and accepts only 0 < encoded_length < capacity.
    kMaximumEncodedGroupMemberNameLength = 0x7f,
    // NOTI367 gives the message reader a 0x400-byte scratch boundary.
    kMaximumEncodedGroupChatMessageLength = 0x3ff,
    kMaximumGroupMemberCount = 0xff,
};

struct EncodedStringView {
    // PacketBuf::put_str stops at NUL.  Builders therefore reject embedded
    // NUL whenever the promised encoded length is non-zero.
    const char* data;
    size_t length;
};

struct GroupChatUserStateEntry {
    EncodedStringView member_name;
    uint8_t state;
};

// NOTI362 has two mutually exclusive reader shapes.  Result 77, 100 and 101
// are status-only.  Every other result consumes the complete group snapshot.
bool BuildCreateGroupStatusNotification(PacketBuf& destination,
                                        uint8_t result_code);
bool BuildCreateGroupNotification(PacketBuf& destination,
                                  uint8_t result_code,
                                  uint32_t group_id,
                                  const EncodedStringView* member_names,
                                  size_t member_count);

// NOTI363 status 100/102 is status-only.  All other values consume group_id
// followed by two independently counted member-name lists.  The second list
// is retained as a neutral wire list because the client consumes it without
// projecting it into the local group object.
bool BuildInviteMemberStatusNotification(PacketBuf& destination,
                                          uint8_t result_code);
bool BuildInviteMemberNotification(
    PacketBuf& destination,
    uint8_t result_code,
    uint32_t group_id,
    const EncodedStringView* primary_member_names,
    size_t primary_member_count,
    const EncodedStringView* secondary_member_names,
    size_t secondary_member_count);

// NOTI364 and NOTI365 share a wire shape but retain separate functional entry
// points so an eventual Group owner cannot accidentally publish the wrong
// transition.
bool BuildInviteMemberListNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const EncodedStringView* member_names,
    size_t member_count);
bool BuildGroupMemberListNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const EncodedStringView* member_names,
    size_t member_count);

bool BuildLeaveUserFromGroupNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const EncodedStringView& leaving_member_name);

bool BuildMessageGroupChatNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const EncodedStringView& sender_name,
    const EncodedStringView& message);

bool BuildGroupChatUserStateNotification(
    PacketBuf& destination,
    uint32_t group_id,
    const GroupChatUserStateEntry* entries,
    size_t entry_count);

}  // namespace group_chat_notification_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_GROUP_GROUP_CHAT_NOTIFICATION_PROTOCOL_H_
