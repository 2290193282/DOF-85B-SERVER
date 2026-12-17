#ifndef OLDSRV_OLD_GAME_PVP_TOURNAMENT_TOURNAMENT_REWARD_RANKING_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_TOURNAMENT_TOURNAMENT_REWARD_RANKING_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace tournament {

enum {
    kTournamentRewardValueCount = 12,
    kMaximumTournamentRewardRankingRecords = 255,
    kMaximumTournamentCharacterNameBytes = 255,
};

struct RewardCharacterRankingRecord {
    uint8_t ranking_slot;
    const char* character_name_cp936;
    size_t character_name_length;
    uint8_t opaque_value_0;
    uint8_t opaque_value_1;
    uint8_t opaque_value_2;
    uint8_t opaque_value_3;
    int32_t reward_values[kTournamentRewardValueCount];
};

// NOTI688: u8 record_count; record_count * {
//   u8 ranking_slot; u32 name_bytes; byte name[name_bytes];
//   4*u8 opaque values; 12*i32 reward values
// }.
bool BuildTournamentRewardCharacterRankingNotification(
    PacketGuard& destination,
    const RewardCharacterRankingRecord* records,
    size_t record_count);

}  // namespace tournament

#endif  // OLDSRV_OLD_GAME_PVP_TOURNAMENT_TOURNAMENT_REWARD_RANKING_NOTIFICATION_PROTOCOL_H_
