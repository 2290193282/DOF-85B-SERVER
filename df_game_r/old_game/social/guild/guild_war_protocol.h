#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_WAR_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_WAR_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace guild_war_protocol {

enum {
    kGuildWarRankMaximum = 10,
    kGuildWarRankNameStorageBytes = 23,
};

// The current client has one CMD109 writer and it finalizes immediately after
// BeginCommand.  Reject any packet-specific tail instead of accepting a future
// layout under the retained packet id.
bool ReadGuildWarInfoRequest(PacketBuf& packet);

// CMD109 uses the common command-result prefix.  The failure and success
// builders construct complete scratch frames and commit once, so destination
// remains unchanged on validation, capacity, put or finalization failure.
bool BuildGuildWarInfoFailure(PacketGuard& destination, uint8_t error_code);

bool BuildGuildWarInfoResponse(PacketGuard& destination,
                               const char* service_payload,
                               int service_payload_size,
                               uint32_t expected_uid,
                               uint32_t expected_charac_no);

// Both retained notifications have exactly one packet-specific byte.  The end
// phase is produced by TimerScheduleGuildWarEnd's official 10,5,4,3,2,1
// countdown sequence.
bool BuildGuildWarEndNotification(PacketGuard& destination,
                                  uint8_t end_phase);

// The target NOTI110 reader branches on the byte with signed int8 semantics.
bool BuildGuildWarResultNotification(PacketGuard& destination,
                                     int8_t point_change);

}  // namespace guild_war_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_WAR_PROTOCOL_H_
