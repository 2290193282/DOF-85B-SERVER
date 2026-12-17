#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_ATTENDANCE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_ATTENDANCE_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

// Reads the complete packet-specific body of target-client CMD355.  The two
// observed client writers emit selector 0 or selector 1; their business
// meanings are intentionally not assigned here.  On failure both the input
// cursor and the caller's output remain unchanged.
bool ReadGuildAttendanceRequest(PacketBuf& packet, uint8_t* selector);

// Builds the target CMD355 success response from the complete Inter541 frame.
// The service values remain positional because the external guild-service
// semantics have not been recovered.  On failure destination is unchanged.
bool BuildGuildAttendanceInfoResponse(PacketGuard& destination,
                                      const char* payload,
                                      int payload_size,
                                      uint32_t expected_routing_uid,
                                      uint32_t expected_requester_charac_no);

// Builds target NOTI311 from the complete Inter542 frame.  Both dwords retain
// positional names until the external service semantics are recovered.
bool BuildAchieveGuildAttendanceNotification(
    PacketGuard& destination,
    const char* payload,
    int payload_size,
    uint32_t expected_routing_uid,
    uint32_t expected_requester_charac_no);

// Builds target NOTI307 from the complete Inter533 frame.  The Inter533 opcode
// is deliberately not validated because no authoritative producer/router was
// recovered; its exact frame size and all three routing identities are still
// required.  authoritative_self_member is assigned only after a complete,
// finalized packet has been committed to destination.
bool BuildTodayGuildMemberNotification(
    PacketGuard& destination,
    const char* payload,
    int payload_size,
    uint32_t expected_routing_uid,
    uint32_t expected_requester_charac_no,
    uint32_t expected_guild_key,
    bool* authoritative_self_member);

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_ATTENDANCE_PROTOCOL_H_
