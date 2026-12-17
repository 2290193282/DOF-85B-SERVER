#ifndef OLDSRV_OLD_GAME_SOCIAL_FRIEND_FRIEND_WIRE_H_
#define OLDSRV_OLD_GAME_SOCIAL_FRIEND_FRIEND_WIRE_H_

#include <stddef.h>
#include <stdint.h>
#include <cstring>

namespace friend_wire {

enum {
    // The restored request ABI stores the encoded name in char[30].  The
    // local terminator is server-owned and is never present on the wire.
    kCharacterNameCapacity = 30,
    kMaximumBuddyConnectionCount = 32,
    kBuddyConnectionRecordSize = 0x2a,
};

inline int BoundedTerminatedStringLength(const char* text, size_t capacity) {
    if (!text)
        return -1;
    const void* const terminator = std::memchr(text, 0, capacity);
    if (!terminator)
        return -1;
    return static_cast<int>(
        static_cast<const char*>(terminator) - text);
}

inline bool IsCharacterNameLengthValid(const char* name, int length) {
    return name && length > 0 && length < kCharacterNameCapacity &&
           std::memchr(name, 0, static_cast<size_t>(length)) == 0;
}

// CMD60/CMD61 target senders write one i32 LP field and no tail.  Read the
// raw declared bytes instead of PacketBuf::get_str: the legacy get_str stops
// at an embedded NUL without consuming the rest of the declared field.
template <typename Packet>
bool ReadStrictCharacterName(Packet& packet,
                             int32_t& encoded_length,
                             char (&name)[kCharacterNameCapacity]) {
    std::memset(name, 0, sizeof(name));
    encoded_length = 0;

    int wire_length = 0;
    if (packet.get_int(wire_length) != 1 ||
        wire_length <= 0 || wire_length >= kCharacterNameCapacity ||
        packet.get_binary(name, wire_length) != 1 ||
        std::memchr(name, 0, static_cast<size_t>(wire_length)) != 0 ||
        !packet.is_business_read_complete()) {
        std::memset(name, 0, sizeof(name));
        return false;
    }

    name[wire_length] = 0;
    encoded_length = wire_length;
    return true;
}

template <typename Packet>
bool PutLengthPrefixedString(Packet& packet,
                             const char* text,
                             int length) {
    return IsCharacterNameLengthValid(text, length) &&
           packet.put_int(length) == 1 &&
           packet.put_str(text, length) == 1;
}

template <typename Packet>
bool WriteCommandError(Packet& packet,
                       int command_id,
                       uint8_t error_code) {
    return packet.put_header(1, command_id) == 1 &&
           packet.put_byte(0) == 1 &&
           packet.put_byte(error_code) == 1 &&
           packet.finalize(true) != 0;
}

struct AddFriendResult {
    const char* character_name;
    int character_name_length;
    uint8_t level;
    uint8_t job;
    uint8_t grow_type;
    uint32_t character_no;
    uint8_t channel;
    uint8_t relation_type;
};

// CMD60 success body recovered from HandleCmdAddFriendResponse @ 0x00B12B80.
template <typename Packet>
bool WriteAddFriendSuccess(Packet& packet,
                           int command_id,
                           const AddFriendResult& result) {
    return packet.put_header(1, command_id) == 1 &&
           packet.put_byte(1) == 1 &&
           PutLengthPrefixedString(packet,
                                   result.character_name,
                                   result.character_name_length) &&
           packet.put_byte(result.level) == 1 &&
           packet.put_byte(result.job) == 1 &&
           packet.put_byte(result.grow_type) == 1 &&
           packet.put_int(static_cast<int>(result.character_no)) == 1 &&
           packet.put_byte(result.channel) == 1 &&
           packet.put_byte(result.relation_type) == 1 &&
           packet.finalize(true) != 0;
}

// CMD61 success body recovered from HandleCmdRemoveFriendResponse @
// 0x00B0B4C0.
template <typename Packet>
bool WriteRemoveFriendSuccess(Packet& packet,
                              int command_id,
                              const char* character_name,
                              int character_name_length) {
    return packet.put_header(1, command_id) == 1 &&
           packet.put_byte(1) == 1 &&
           PutLengthPrefixedString(packet,
                                   character_name,
                                   character_name_length) &&
           packet.finalize(true) != 0;
}

// NOTI54/55: state, character number, LP name, relation type.
template <typename Packet>
bool WriteBuddyInOutNotification(Packet& packet,
                                 int notification_id,
                                 uint8_t buddy_state,
                                 uint32_t buddy_character_no,
                                 const char* buddy_name,
                                 int buddy_name_length,
                                 uint8_t relation_type) {
    return packet.put_header(0, notification_id) == 1 &&
           packet.put_byte(buddy_state) == 1 &&
           packet.put_int(static_cast<int>(buddy_character_no)) == 1 &&
           PutLengthPrefixedString(packet,
                                   buddy_name,
                                   buddy_name_length) &&
           packet.put_byte(relation_type) == 1 &&
           packet.finalize(true) != 0;
}

inline bool ValidateBuddyConnectionRecords(const void* records, int count) {
    if (count < 0 || count > kMaximumBuddyConnectionCount ||
        (count != 0 && !records)) {
        return false;
    }
    const unsigned char* const record_bytes =
        static_cast<const unsigned char*>(records);
    for (int index = 0; index < count; ++index) {
        const char* const character_name = reinterpret_cast<const char*>(
            record_bytes + index * kBuddyConnectionRecordSize + 3);
        const int character_name_length = BoundedTerminatedStringLength(
            character_name, kCharacterNameCapacity);
        if (!IsCharacterNameLengthValid(character_name,
                                        character_name_length)) {
            return false;
        }
    }
    return true;
}

// NOTI56: u8 count followed by count complete 0x2a-byte monitor records.
template <typename Packet>
bool WriteBuddyConnectionList(Packet& packet,
                              int notification_id,
                              const void* records,
                              int count) {
    if (!ValidateBuddyConnectionRecords(records, count))
        return false;
    if (packet.put_header(0, notification_id) != 1 ||
        packet.put_byte(count) != 1) {
        return false;
    }
    if (count != 0 &&
        packet.put_binary(
            static_cast<const char*>(records),
            count * kBuddyConnectionRecordSize) != 1) {
        return false;
    }
    return packet.finalize(true) != 0;
}

}  // namespace friend_wire

#endif  // OLDSRV_OLD_GAME_SOCIAL_FRIEND_FRIEND_WIRE_H_
