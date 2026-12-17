#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_CREATE_WIRE_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_CREATE_WIRE_H_

#include <stddef.h>
#include <string.h>

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace oldsrv {
namespace guild_create_wire {

enum TextRequestReadResult {
    TEXT_REQUEST_READ_OK = 1,
    TEXT_REQUEST_READ_MISSING_LENGTH = 0,
    TEXT_REQUEST_READ_INVALID_LENGTH = -1,
    TEXT_REQUEST_READ_INVALID_BODY = -2
};

// CMD156/CMD157 requests use an i32 byte count followed by active-client-
// codepage bytes.  The NUL is local storage only and the request must end
// exactly after the declared text.
inline TextRequestReadResult ReadTextRequest(PacketBuf& packet,
                                             char* text,
                                             size_t capacity,
                                             int* text_length) {
    if (!text || capacity < 2u || !text_length) {
        return TEXT_REQUEST_READ_INVALID_BODY;
    }

    int length = 0;
    ::memset(text, 0, capacity);
    if (packet.get_int(length) != 1) {
        return TEXT_REQUEST_READ_MISSING_LENGTH;
    }
    if (length < 0 || static_cast<size_t>(length) >= capacity) {
        return TEXT_REQUEST_READ_INVALID_LENGTH;
    }
    if (length != 0 &&
        (packet.get_str(text, static_cast<int>(capacity), length) != 1 ||
         ::memchr(text, 0, static_cast<size_t>(length)) != 0)) {
        return TEXT_REQUEST_READ_INVALID_BODY;
    }
    if (!packet.is_business_read_complete()) {
        return TEXT_REQUEST_READ_INVALID_BODY;
    }
    text[length] = '\0';
    *text_length = length;
    return TEXT_REQUEST_READ_OK;
}

inline bool PutCommandStatus(PacketGuard& packet,
                             int command_id,
                             bool success,
                             unsigned char error_code) {
    return packet.put_header(1, command_id) != 0 &&
           packet.put_byte(success ? 1 : 0) != 0 &&
           (success || packet.put_byte(error_code) != 0);
}

inline bool Finalize(PacketGuard& packet) {
    return packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace guild_create_wire
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_CREATE_WIRE_H_
