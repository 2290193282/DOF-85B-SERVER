#ifndef OLDSRV_OLD_GAME_SOCIAL_FRIEND_BLACKLIST_RESPONSE_WIRE_H_
#define OLDSRV_OLD_GAME_SOCIAL_FRIEND_BLACKLIST_RESPONSE_WIRE_H_

#include <stddef.h>
#include <stdint.h>

namespace blacklist_wire {

enum {
    // Packet_ReadLengthPrefixedStringToWide receives 0x1f as its byte
    // capacity in all three target blacklist response handlers and accepts
    // only encoded lengths strictly smaller than that value.
    kClientNameCapacityBytes = 0x1f,
    kMaximumBlacklistEntries = 10,
};

// Target-client CMD120 row recovered from
// HandleCmdRequestBlacklistResponse @ 0x00B12F70.
struct BlacklistEntry {
    const char* name;
    int name_length;
    uint8_t year_since_1900;
    uint8_t month_zero_based;
    uint8_t day_of_month;
};

// One fixed monitor row begins after the response prefix at +0x0f and is
// exactly 40 bytes: u32 character number, char name[32], u32 timestamp.
// Keeping this parser beside the production writer lets the focused harness
// exercise the same bounds logic used by the real Inter owner.
struct MonitorBlacklistRowView {
    uint32_t character_number;
    const char* name;
    int name_length;
    uint32_t timestamp;
};

inline int BoundedStringLength(const char* text, int capacity) {
    if (!text || capacity < 0)
        return -1;

    int length = 0;
    while (length < capacity && text[length] != '\0')
        ++length;
    return length;
}

inline int BoundedTerminatedStringLength(const char* text, int capacity) {
    const int length = BoundedStringLength(text, capacity);
    return length >= 0 && length < capacity ? length : -1;
}

inline bool IsClientNameLengthValid(const char* text, int length) {
    return length >= 0 && length < kClientNameCapacityBytes &&
           (length == 0 || text != 0);
}

inline uint32_t ReadLittleEndianU32(const char* source) {
    const unsigned char* bytes =
        reinterpret_cast<const unsigned char*>(source);
    return static_cast<uint32_t>(bytes[0]) |
           (static_cast<uint32_t>(bytes[1]) << 8) |
           (static_cast<uint32_t>(bytes[2]) << 16) |
           (static_cast<uint32_t>(bytes[3]) << 24);
}

inline bool ParseMonitorBlacklistRows(const char* payload,
                                      int payload_size,
                                      MonitorBlacklistRowView* rows,
                                      size_t row_capacity,
                                      size_t& row_count) {
    row_count = 0;
    if (!payload || payload_size < 15)
        return false;

    const size_t count = static_cast<unsigned char>(payload[14]);
    if (count > kMaximumBlacklistEntries || count > row_capacity ||
        (count != 0u && !rows)) {
        return false;
    }

    const size_t required_size = 15u + 40u * count;
    if (static_cast<size_t>(payload_size) < required_size)
        return false;

    for (size_t index = 0; index < count; ++index) {
        const size_t row_offset = 15u + 40u * index;
        const char* const name = payload + row_offset + 4u;
        const int name_length = BoundedTerminatedStringLength(
            name, kClientNameCapacityBytes);
        if (!IsClientNameLengthValid(name, name_length))
            return false;

        rows[index].character_number =
            ReadLittleEndianU32(payload + row_offset);
        rows[index].name = name;
        rows[index].name_length = name_length;
        rows[index].timestamp =
            ReadLittleEndianU32(payload + row_offset + 36u);
    }
    row_count = count;
    return true;
}

template <typename Packet>
bool PutLengthPrefixedString(Packet& packet,
                             const char* text,
                             int length) {
    if (length < 0 || (length > 0 && !text))
        return false;
    if (packet.put_int(length) != 1)
        return false;
    return length == 0 || packet.put_str(text, length) == 1;
}

// CMD118/CMD119 success: u8 success=1, then exactly one LP name.
template <typename Packet>
bool WriteNameSuccessResponse(Packet& packet,
                              int command_id,
                              const char* name,
                              int name_length) {
    if (!IsClientNameLengthValid(name, name_length))
        return false;
    return packet.put_header(1, command_id) == 1 &&
           packet.put_byte(1) == 1 &&
           PutLengthPrefixedString(packet, name, name_length) &&
           packet.finalize(true) != 0;
}

// CMD118/CMD119 failure: u8 success=0, u8 error_code, exact tail.
template <typename Packet>
bool WriteErrorResponse(Packet& packet,
                        int command_id,
                        uint8_t error_code) {
    return packet.put_header(1, command_id) == 1 &&
           packet.put_byte(0) == 1 &&
           packet.put_byte(error_code) == 1 &&
           packet.finalize(true) != 0;
}

// CMD120 success: u8 success=1, u8 count, then count target rows.
template <typename Packet>
bool WriteListSuccessResponse(Packet& packet,
                              int command_id,
                              const BlacklistEntry* entries,
                              size_t entry_count) {
    if (entry_count > kMaximumBlacklistEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    for (size_t index = 0; index < entry_count; ++index) {
        if (!IsClientNameLengthValid(entries[index].name,
                                     entries[index].name_length)) {
            return false;
        }
    }
    if (packet.put_header(1, command_id) != 1 ||
        packet.put_byte(1) != 1 ||
        packet.put_byte(static_cast<int>(entry_count)) != 1) {
        return false;
    }

    for (size_t index = 0; index < entry_count; ++index) {
        const BlacklistEntry& entry = entries[index];
        if (!PutLengthPrefixedString(packet,
                                     entry.name,
                                     entry.name_length) ||
            packet.put_byte(entry.year_since_1900) != 1 ||
            packet.put_byte(entry.month_zero_based) != 1 ||
            packet.put_byte(entry.day_of_month) != 1) {
            return false;
        }
    }
    return packet.finalize(true) != 0;
}

// NOTI236: i32 problem-child start time, i32 authoritative blacklist count.
template <typename Packet>
bool WriteProblemChildTimeNotification(Packet& packet,
                                       int notification_id,
                                       uint32_t problem_child_started_at,
                                       uint32_t blacklist_count) {
    return packet.put_header(0, notification_id) == 1 &&
           packet.put_int(static_cast<int>(problem_child_started_at)) == 1 &&
           packet.put_int(static_cast<int>(blacklist_count)) == 1 &&
           packet.finalize(true) != 0;
}

}  // namespace blacklist_wire

#endif  // OLDSRV_OLD_GAME_SOCIAL_FRIEND_BLACKLIST_RESPONSE_WIRE_H_
