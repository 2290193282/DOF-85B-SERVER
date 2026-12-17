#ifndef OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_DUNGEON_ACCOUNT_EVENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_DUNGEON_ACCOUNT_EVENT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace dungeon {
namespace account_event {

enum {
    kMaximumDungeonEnterCountRecords = 255,
};

struct DungeonEnterCountRecord {
    int32_t dungeon_index;
    int16_t value_04;
    int16_t value_06;
};

bool BuildHellPartyBoosterGaugeNotification(
    PacketGuard& destination,
    uint32_t value_00,
    uint32_t value_04);

bool BuildDungeonEnterCountInfoInAccountNotification(
    PacketGuard& destination,
    const DungeonEnterCountRecord* records,
    size_t record_count);

}  // namespace account_event
}  // namespace dungeon

#endif  // OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_DUNGEON_ACCOUNT_EVENT_NOTIFICATION_PROTOCOL_H_
