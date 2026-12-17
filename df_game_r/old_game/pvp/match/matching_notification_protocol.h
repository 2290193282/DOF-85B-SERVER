#ifndef OLDSRV_OLD_GAME_PVP_MATCH_MATCHING_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_MATCH_MATCHING_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace matching_notification_protocol {

struct ReadyUserRecord {
    uint32_t ready_key;
    const char* character_name_cp936;
    size_t character_name_length;
    uint8_t lobby_side;
    uint8_t job;
    uint8_t packed_grow_type;
    uint16_t level;
};

// NOTI713 exact target-client body: u8 + four little-endian u32 values.
// endpoint_port_like is carried as u32 on the wire even though the recovered
// consumer only accepts the TCP/UDP port range.
struct ChannelMoveForMatchingNotification {
    uint8_t field0;
    uint32_t cohort_id;
    uint32_t endpoint_key;
    uint32_t endpoint_port_like;
    uint32_t handoff_id;
};

// NOTI508 exact target-client body.  client_ignored_header is consumed from
// the wire but never referenced by the downstream guide-panel method.  The
// first record value controls presentation timing; only the second value is
// stored as the authoritative per-mode queued-player count.
struct IntegratedMatchingUserCountRecord {
    uint32_t ui_animation_numerator;
    uint32_t queued_player_count;
};

// NOTI459: u8 matching_bound; u16 matching_mode.
bool BuildMatchingCompleteNotification(PacketGuard& destination,
                                       uint8_t matching_bound,
                                       uint16_t matching_mode);

// NOTI508: u32 ignored_header; u8 count; count * {u32,u32}.
bool BuildIntegratedMatchingUserCountNotification(
    PacketGuard& destination,
    uint32_t client_ignored_header,
    const IntegratedMatchingUserCountRecord* records,
    size_t record_count);

// NOTI704: u8 count; count * {
//   u32 ready_key; LP CP936 name; u8 side; u8 job; u8 grow; u16 level
// }.
bool BuildReadyUserInfoNotification(PacketGuard& destination,
                                    const ReadyUserRecord* records,
                                    size_t record_count);

// NOTI705: u32 ready_key.
bool BuildCancelUserNotification(PacketGuard& destination,
                                 uint32_t ready_key);

bool BuildChannelMoveForMatchingNotification(
    PacketGuard& destination,
    const ChannelMoveForMatchingNotification& notification);

}  // namespace matching_notification_protocol

#endif  // OLDSRV_OLD_GAME_PVP_MATCH_MATCHING_NOTIFICATION_PROTOCOL_H_
