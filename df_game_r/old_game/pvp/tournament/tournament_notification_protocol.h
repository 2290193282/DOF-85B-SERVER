#ifndef OLDSRV_OLD_GAME_PVP_TOURNAMENT_TOURNAMENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_TOURNAMENT_TOURNAMENT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace tournament_notification_protocol {

enum {
    kTournamentGroupCount = 4,
    kMaximumTournamentCount = 255,
};

struct TournamentMatrixValue {
    int32_t value_i32;
    uint16_t value_u16;
};

struct TournamentMatrixParticipant {
    uint8_t participant_state;
    const TournamentMatrixValue* values;
};

struct TournamentMatrixGroup {
    uint8_t group_state;
    const TournamentMatrixParticipant* participants;
    size_t participant_count;
};

struct TournamentDetailRecord {
    uint16_t value_u16;
    int32_t value_i32;
    uint8_t value_u8_0;
    uint8_t value_u8_1;
};

struct TournamentDetailGroup {
    uint8_t group_state;
    const TournamentDetailRecord* records;
};

struct TournamentMapMonsterEntry {
    uint16_t monster_unique_id;
    int32_t monster_id;
    uint16_t value_u16_0;
    uint16_t value_u16_1;
    uint8_t value_u8_0;
    uint8_t value_u8_1;
    uint8_t value_u8_2;
    uint8_t value_u8_3;
};

struct TournamentMapItemEntry {
    uint8_t packet_kind;
    uint16_t unique_id;
    int32_t item_id;
    int32_t add_info;
    uint16_t avatar_select;
    uint8_t amplify_type;
    uint16_t amplify_value;
    uint16_t origin_monster_type;
};

struct TournamentWinnerNotification {
    int32_t opaque_value;
    int32_t winner_display_slot;
};

// Exact NOTI387/388 transports.  The retained official tree has no producer
// for either target packet, so both codecs intentionally have zero call sites.
bool BuildTournamentInfoNotification(
    PacketGuard& destination,
    uint16_t tournament_index,
    uint8_t tournament_state,
    const TournamentMatrixGroup groups[kTournamentGroupCount],
    const TournamentDetailGroup detail_groups[kTournamentGroupCount],
    size_t value_count);

bool BuildTournamentMapInfoNotification(
    PacketGuard& destination,
    uint8_t map_position_x,
    uint8_t map_position_y,
    int32_t random_map_seed,
    uint8_t entry_flag,
    uint8_t detail_state,
    uint16_t map_index,
    const TournamentMapMonsterEntry* monsters,
    size_t monster_count,
    const TournamentMapItemEntry* items,
    size_t item_count,
    uint8_t tail_flag);

// Target-exact lifecycle transports.  NOTI684-687 have empty bodies;
// NOTI689 carries two i32 values.
bool BuildTournamentJoinBeginNotification(PacketGuard& destination);
bool BuildTournamentJoinEndNotification(PacketGuard& destination);
bool BuildTournamentBeginNotification(PacketGuard& destination);
bool BuildTournamentEndNotification(PacketGuard& destination);
bool BuildTournamentWinnerNotification(
    PacketGuard& destination,
    const TournamentWinnerNotification& notification);

}  // namespace tournament_notification_protocol

#endif  // OLDSRV_OLD_GAME_PVP_TOURNAMENT_TOURNAMENT_NOTIFICATION_PROTOCOL_H_
