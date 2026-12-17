#ifndef OLDSRV_OLD_GAME_WORLD_BROADCAST_SERVER_MESSAGE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_WORLD_BROADCAST_SERVER_MESSAGE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace server_message_notification_protocol {

struct ServerMessageEntry {
    uint8_t message_index;
    const char* encoded_message;
    size_t encoded_message_length;
    const char* encoded_character_name;
    size_t encoded_character_name_length;
};

// Both strings use the configured client code page.  The registered reader's
// 256-byte scratch boundary accepts each encoded length from 0 through 255.
bool BuildServerMessageInfoNotification(PacketBuf& destination,
                                        uint8_t operation_flag,
                                        const ServerMessageEntry* entries,
                                        size_t entry_count);

}  // namespace server_message_notification_protocol

#endif
