#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_JOIN_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_JOIN_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace oldsrv {
namespace guild_join_protocol {

enum ProtocolLimit {
    kGuildNameMinimumBytes = 1,
    kGuildNameMaximumBytes = 14,
    kJoinMemoMaximumBytes = 24,
    kCharacterNameMaximumBytes = 29,
    kClientLengthPrefixedStringMaximumBytes = 511,
    kJoinRequestMaximumCount = 50
};

// Each reader is transactional: on failure both the PacketBuf cursor and all
// caller-owned outputs retain their entry values.
bool ReadCheckJoinGuildRequest(PacketBuf& packet,
                               char* guild_name,
                               size_t guild_name_capacity,
                               uint32_t* guild_name_length);

bool ReadRequestJoinGuildRequest(PacketBuf& packet,
                                 char* guild_name,
                                 size_t guild_name_capacity,
                                 uint32_t* guild_name_length,
                                 char* memo,
                                 size_t memo_capacity,
                                 uint32_t* memo_length);

bool ReadApproveJoinGuildRequest(PacketBuf& packet,
                                 uint32_t* applicant_charac_no);

bool ReadGuildJoinListRequest(PacketBuf& packet);

// Inter/guild-service payloads are accepted only at their proved exact ABI
// extent. Builders stage a complete finalized client packet before replacing
// destination, so failure never exposes a partial frame.
bool BuildCheckJoinGuildResponse(PacketGuard& destination,
                                 const char* payload,
                                 int payload_size);

bool BuildRequestJoinGuildResponse(PacketGuard& destination,
                                   const char* payload,
                                   int payload_size);

bool BuildApproveJoinGuildResponse(PacketGuard& destination,
                                   const char* payload,
                                   int payload_size,
                                   uint32_t expected_approver_charac_no);

bool BuildGuildJoinListResponse(PacketGuard& destination,
                                const char* payload,
                                int payload_size);

bool BuildJoinGuildInfoNotification(PacketGuard& destination,
                                    const char* payload,
                                    int payload_size);

// CMD75 is response-only in the target client registry.  These builders
// encode its proved S2C envelopes, but no inbound dispatcher or success
// producer is installed until the authoritative Guild/Monitor owner is
// recovered.
bool BuildRequestGuildEnterFailureResponse(PacketGuard& destination,
                                           uint8_t error_code);

bool BuildRequestGuildEnterSuccessResponse(PacketGuard& destination,
                                           uint16_t display_selector,
                                           int32_t context_value,
                                           const char* guild_name,
                                           size_t guild_name_length);

// NOTI884/887 only expose presentation-side effects in the target client.
// Keep their exact codecs separate from producer policy: callers must not
// publish either packet until the official trigger, recipient and lifecycle
// owner are restored.
bool BuildGuildJoinToUserNotification(PacketGuard& destination,
                                      bool show_join_explanation);

bool BuildBeginnerGuildJoinRejectNotification(PacketGuard& destination);

}  // namespace guild_join_protocol
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_JOIN_PROTOCOL_H_
