#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_ACHIEVEMENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_ACHIEVEMENT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace achievement_notification_protocol {

enum { kMaximumAchievementEntries = 512 };

struct AchievementListEntry {
    int32_t achievement_id;
    uint16_t progress[4];
};

struct AchievementCompleteInfo {
    int32_t achievement_id;
    int32_t title_category;
    int32_t title_slot;
    int32_t title_reward_id;
    uint16_t title_avatar_word;
};

bool BuildAchievementListNotification(PacketGuard& destination,
                                      const AchievementListEntry* entries,
                                      size_t entry_count);
bool BuildAchievementCompleteNotification(
    PacketGuard& destination,
    const AchievementCompleteInfo& info);

}  // namespace achievement_notification_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_ACHIEVEMENT_NOTIFICATION_PROTOCOL_H_
