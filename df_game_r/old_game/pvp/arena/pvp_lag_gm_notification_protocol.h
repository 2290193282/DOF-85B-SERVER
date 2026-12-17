#ifndef OLDSRV_OLD_GAME_PVP_ARENA_PVP_LAG_GM_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_ARENA_PVP_LAG_GM_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace pvp {
namespace arena {

// Transport-only writer for registered target NOTI418.  The notification has
// no packet-specific body.  The target client subsequently sends empty
// CMD482, but challenge selection and correlation remain outside this codec.
// Failure leaves packet unchanged.
bool BuildVerifyPvpLagUserNotification(PacketBuf& packet);

// Transport-only writer for registered target NOTI419:
//   u8 wire_byte_0;
//   u16 wire_short_1;
//   if (optional_value_gate_enabled) i32 wire_optional_int_2;
//
// The caller must resolve the optional-field gate explicitly.  This codec
// does not infer punishment policy, challenge correlation, or the business
// meaning of any field.  Failure leaves packet unchanged.
bool BuildPvpLagUserPenaltyNotification(
    PacketBuf& packet,
    uint8_t wire_byte_0,
    uint16_t wire_short_1,
    bool optional_value_gate_enabled,
    int32_t wire_optional_int_2);

// Transport-only writer for registered target NOTI502.  The body is exactly
// one u16 value.  The authoritative GM matching-rating owner is intentionally
// not selected here.  Failure leaves packet unchanged.
bool BuildGmPvpMatchingRatingNotification(PacketBuf& packet,
                                          uint16_t matching_rating);

}  // namespace arena
}  // namespace pvp

#endif  // OLDSRV_OLD_GAME_PVP_ARENA_PVP_LAG_GM_NOTIFICATION_PROTOCOL_H_
