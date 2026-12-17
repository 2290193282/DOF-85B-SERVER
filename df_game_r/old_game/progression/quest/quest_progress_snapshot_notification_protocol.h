#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_PROGRESS_SNAPSHOT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_PROGRESS_SNAPSHOT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace quest_progress_snapshot_notification_protocol {

enum {
    kMaximumQuestDungeonClearRecords = 255,
};

struct AcceptedQuestRecord {
    uint16_t quest_id;
    int32_t progress_value;
};

struct QuestDungeonClearCountRecord {
    int32_t value_00;
    int32_t value_04;
};

bool BuildAcceptedQuestNotification(PacketGuard& destination,
                                    const AcceptedQuestRecord* records,
                                    size_t record_count);

bool BuildQuestDungeonClearCountNotification(
    PacketGuard& destination,
    const QuestDungeonClearCountRecord* records,
    size_t record_count);

}  // namespace quest_progress_snapshot_notification_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_PROGRESS_SNAPSHOT_NOTIFICATION_PROTOCOL_H_
