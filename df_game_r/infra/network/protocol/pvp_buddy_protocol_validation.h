#ifndef OLDSRV_INFRA_NETWORK_PROTOCOL_PVP_BUDDY_PROTOCOL_VALIDATION_H_
#define OLDSRV_INFRA_NETWORK_PROTOCOL_PVP_BUDDY_PROTOCOL_VALIDATION_H_

#include <stddef.h>
#include <stdint.h>

#include <cstring>

namespace pvp_buddy_protocol {

enum {
    kNameByteCapacity = 30,
    kClientNameBufferSize = kNameByteCapacity + 1,
    kConnectionRecordCountLimit = 32,
    kConnectionRecordSize = 41,
    kConnectionRecordNameOffset = 7,
    kInterCharacterNumberOffset = 10,
    kInterRequestAddPayloadSize = 49,
    kInterRequestAddNameOffset = 19,
    kInterAddResultPayloadSize = 51,
    kInterAddResultNameOffset = 20,
    kInterAddResultErrorOffset = 50,
    kInterRemoveResultPayloadSize = 50,
    kInterRemoveResultNameOffset = 19,
    kInterRemoveResultErrorOffset = 49,
    kInterNoticeInOutPayloadSize = 51,
    kInterNoticeInOutNameOffset = 21,
    kInterConnectionListHeaderSize = 22,
    kInterConnectionListCountOffset = 18,
};

// Client LP names are byte strings in the client's runtime code page.  Do
// not reinterpret them as UTF-8 or count code points: the wire length is the
// exact byte count, and a wire NUL would change the fixed Community field's
// string meaning.
inline bool IsValidRuntimeCodePageName(const char* name, int byte_length) {
    return name != 0 && byte_length > 0 &&
           byte_length <= kNameByteCapacity &&
           std::memchr(name, 0, static_cast<size_t>(byte_length)) == 0;
}

template <typename PacketReader>
bool ReadClientName(PacketReader& packet,
                    char (&name)[kClientNameBufferSize],
                    int& byte_length) {
    byte_length = 0;
    if (packet.get_int(byte_length) != 1 || byte_length <= 0 ||
        byte_length > kNameByteCapacity) {
        return false;
    }
    if (packet.get_binary(name, byte_length) != 1 ||
        !IsValidRuntimeCodePageName(name, byte_length) ||
        !packet.is_business_read_complete()) {
        return false;
    }
    name[byte_length] = 0;
    return true;
}

inline bool HasExactPayloadSize(const char* payload,
                                int payload_size,
                                int expected_size) {
    return payload != 0 && payload_size == expected_size;
}

inline bool ReadLittleEndianInt32(const char* payload,
                                  int payload_size,
                                  int offset,
                                  int& value) {
    value = 0;
    if (payload == 0 || payload_size < 0 || offset < 0 ||
        offset > payload_size - 4) {
        return false;
    }
    const unsigned char* bytes =
        reinterpret_cast<const unsigned char*>(payload + offset);
    const uint32_t raw = static_cast<uint32_t>(bytes[0]) |
                         (static_cast<uint32_t>(bytes[1]) << 8) |
                         (static_cast<uint32_t>(bytes[2]) << 16) |
                         (static_cast<uint32_t>(bytes[3]) << 24);
    value = static_cast<int32_t>(raw);
    return true;
}

inline bool FindTerminatedNameLength(const char* payload,
                                     int payload_size,
                                     int name_offset,
                                     int& byte_length) {
    byte_length = 0;
    if (payload == 0 || payload_size < 0 || name_offset < 0 ||
        name_offset > payload_size - kNameByteCapacity) {
        return false;
    }
    const char* name = payload + name_offset;
    const void* terminator =
        std::memchr(name, 0, static_cast<size_t>(kNameByteCapacity));
    if (terminator == 0) {
        return false;
    }
    byte_length = static_cast<int>(
        static_cast<const char*>(terminator) - name);
    return true;
}

inline bool ValidateConnectionListPayload(const char* payload,
                                          int payload_size,
                                          int& record_count) {
    record_count = 0;
    if (payload == 0 || payload_size < kInterConnectionListHeaderSize ||
        !ReadLittleEndianInt32(payload,
                               payload_size,
                               kInterConnectionListCountOffset,
                               record_count) ||
        record_count < 0 || record_count > kConnectionRecordCountLimit) {
        return false;
    }

    const int expected_size =
        kInterConnectionListHeaderSize +
        record_count * kConnectionRecordSize;
    if (payload_size != expected_size) {
        return false;
    }

    for (int index = 0; index < record_count; ++index) {
        const int record_offset =
            kInterConnectionListHeaderSize + index * kConnectionRecordSize;
        const char* name =
            payload + record_offset + kConnectionRecordNameOffset;
        if (std::memchr(name, 0, static_cast<size_t>(kNameByteCapacity)) == 0) {
            return false;
        }
    }
    return true;
}

}  // namespace pvp_buddy_protocol

#endif  // OLDSRV_INFRA_NETWORK_PROTOCOL_PVP_BUDDY_PROTOCOL_VALIDATION_H_
