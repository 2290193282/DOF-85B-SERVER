#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBERSHIP_WIRE_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBERSHIP_WIRE_H_

#include <stddef.h>
#include <string.h>

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace oldsrv {
namespace guild_membership_wire {

// Client request strings are an i32 byte length followed by raw CP936 bytes.
// Keep the terminating zero local-only: it is required by legacy filters and
// guild-proxy builders but is not part of the client packet body.
inline bool ReadLengthPrefixedText(PacketBuf& packet,
                                   char* text,
                                   size_t text_capacity,
                                   bool allow_empty,
                                   int* text_length) {
    if (!text || text_capacity == 0u || !text_length) {
        return false;
    }

    int length = 0;
    // Several guild-server ABI packets copy the complete fixed-width name
    // field after this reader returns.  Clear the whole destination first so
    // a short client string cannot expose uninitialised stack tail bytes on
    // the inter-server wire.
    ::memset(text, 0, text_capacity);
    if (packet.get_int(length) != 1 || length < 0 ||
        static_cast<size_t>(length) >= text_capacity ||
        (!allow_empty && length == 0)) {
        return false;
    }
    if (length != 0) {
        if (packet.get_str(text, static_cast<int>(text_capacity), length) != 1 ||
            ::memchr(text, 0, static_cast<size_t>(length)) != 0) {
            return false;
        }
    }
    text[length] = '\0';
    *text_length = length;
    return packet.is_business_read_complete();
}

inline int BoundedTextLength(const char* text,
                             size_t storage_size,
                             bool allow_empty) {
    if (!text || storage_size == 0u) {
        return -1;
    }
    const char* const terminator = static_cast<const char*>(
        ::memchr(text, 0, storage_size));
    if (!terminator) {
        return -1;
    }
    const int length = static_cast<int>(terminator - text);
    return (allow_empty || length != 0) ? length : -1;
}

inline bool PutLengthPrefixedText(PacketGuard& packet,
                                  const char* text,
                                  size_t storage_size,
                                  bool allow_empty) {
    const int length = BoundedTextLength(text, storage_size, allow_empty);
    return length >= 0 && packet.put_int(length) != 0 &&
           (length == 0 || packet.put_str(text, length) != 0);
}

inline bool PutCommandStatus(PacketGuard& packet,
                             int command_id,
                             bool success,
                             unsigned char error_code) {
    return packet.put_header(1, command_id) != 0 &&
           packet.put_byte(success ? 1 : 0) != 0 &&
           (success || packet.put_byte(error_code) != 0);
}

inline bool PutNotificationHeader(PacketGuard& packet, int notification_id) {
    return packet.put_header(0, notification_id) != 0;
}

inline bool Finalize(PacketGuard& packet) {
    return packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace guild_membership_wire
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBERSHIP_WIRE_H_
