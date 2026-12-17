#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_BREAK_AWAY_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_BREAK_AWAY_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace break_away {

// Builds the complete ENUM_NOTIPACKET_BREAK_AWAY_REWARD frame:
//   u8 reward_reason
// Failure leaves packet unchanged.
bool BuildBreakAwayRewardNotification(PacketGuard& packet,
                                      uint8_t reward_reason);

// Builds the complete ENUM_NOTIPACKET_BREAK_AWAY_QUEST_DATA frame:
//   i32 remaining_seconds; u8 cleared_dungeon_count
// Failure leaves packet unchanged.
bool BuildBreakAwayQuestDataNotification(PacketGuard& packet,
                                         int32_t remaining_seconds,
                                         uint8_t cleared_dungeon_count);

}  // namespace break_away

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_BREAK_AWAY_NOTIFICATION_PROTOCOL_H_
