#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_CLIENT_BASIC_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_CLIENT_BASIC_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace client_basic_notification_protocol {

struct DungeonPermissionEntry {
    uint16_t dungeon_index;
    uint8_t permission_level;
};

struct MonitorGmRequestMidReplyView {
    int32_t member_database_id;
    const char* encoded_character_name;
    size_t encoded_character_name_length;
};

// Registered NOTI0 has an empty body.  The client answers it with CMD0.
bool BuildCheckConnectionNotification(PacketBuf& destination);

// Registered NOTI124 is the client world-ready barrier and has an exact empty
// packet-specific body.
bool BuildEnterGameWorldCompleteNotification(PacketBuf& destination);

// NOTI228 is the one-shot expiration signal for the alchemist revival-item
// timer and has an exact empty packet-specific body.
bool BuildRevivalCharacterTimeoutNotification(PacketBuf& destination);

bool BuildStaminaNotification(PacketBuf& destination,
                              uint8_t stamina_value);

// The ordinary counted form reserves 0xffff for the client's sentinel branch.
bool BuildDungeonPermissionNotification(
    PacketBuf& destination,
    const DungeonPermissionEntry* entries,
    size_t entry_count);

bool BuildDungeonPermissionSentinelNotification(PacketBuf& destination);

// Text is encoded with the configured client code page.  The registered
// reader's 256-byte scratch boundary accepts encoded lengths 0 through 255.
bool BuildMessageNotification(PacketBuf& destination,
                              uint8_t message_type,
                              uint16_t sender_unique_id,
                              uint8_t server_group,
                              const char* encoded_text,
                              size_t encoded_text_length);

// The Monitor code-211 reply is an exact 0x34-byte legacy packet.  Its +0x0e
// DBID is the DNF12-visible MID; +0x12 is a legacy unique-character number and
// must not be projected onto the DNF12 wire.
bool ParseMonitorGmRequestMidReply(
    const char* source,
    size_t source_size,
    MonitorGmRequestMidReplyView& reply);

// Registered NOTI126 consumes i32 DBID and, unless it is -1, one
// length-prefixed encoded character name.  Failure leaves destination intact.
bool BuildGmRequestMidNotification(PacketBuf& destination,
                                   int32_t member_database_id,
                                   const char* encoded_character_name,
                                   size_t encoded_character_name_length);

}  // namespace client_basic_notification_protocol

#endif
