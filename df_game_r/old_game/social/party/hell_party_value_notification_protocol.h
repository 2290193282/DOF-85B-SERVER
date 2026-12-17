#ifndef OLDSRV_OLD_GAME_SOCIAL_PARTY_HELL_PARTY_VALUE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_PARTY_HELL_PARTY_VALUE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace hell_party_value_notification_protocol {

enum {
    kMinimumProgressPercent = 0,
    kMaximumProgressPercent = 100,
};

// Converts the authoritative accumulated value into the integer percentage
// consumed by DNF12 NOTI207.  The target client treats the field as a signed
// i32 percentage; invalid maxima, NaN/negative totals and totals above the
// maximum fail without changing percentage_out.
bool ComputeHellPartyProgressPercent(float accumulated_value,
                                     int maximum_value,
                                     int32_t* percentage_out);

// Builds the complete NOTI207 frame as {hell_party_progress_percent:i32}.
// The frame is finalized in private storage and committed only on success;
// every failure leaves destination unchanged.
bool BuildHellPartyValueNotification(PacketGuard& destination,
                                     float accumulated_value,
                                     int maximum_value);

}  // namespace hell_party_value_notification_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_PARTY_HELL_PARTY_VALUE_NOTIFICATION_PROTOCOL_H_
