#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_STATE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_STATE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace quest_state_notification_protocol {

enum { kClearedQuestBlobBytes = 30000 };

bool BuildClearQuestListNotification(PacketGuard& destination,
                                     const void* cleared_quest_blob,
                                     size_t blob_size);

// Exact NOTI361 transport.  No authoritative event-server reward producer is
// present in the retained tree, so this codec intentionally has no caller.
bool BuildEventServerAutoQuestClearRewardDataNotification(
    PacketGuard& destination,
    int32_t reward_value_0,
    int32_t reward_value_1,
    uint16_t reward_value_2);

}  // namespace quest_state_notification_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_STATE_NOTIFICATION_PROTOCOL_H_
