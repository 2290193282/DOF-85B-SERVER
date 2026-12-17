#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_FIGHT_DOLL_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_FIGHT_DOLL_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace fight_doll_notification_protocol {

enum {
    kMaximumFightDollRows = 255,
    kMaximumFightDollValuesPerRow = 255,
};

struct FightDollListRow {
    uint16_t catalog_key;
    const int32_t* candidate_values;
    size_t candidate_value_count;
};

bool BuildGiveFightDollTicketNotification(PacketGuard& destination);

bool BuildFightDollListNotification(PacketGuard& destination,
                                    const FightDollListRow* rows,
                                    size_t row_count);

}  // namespace fight_doll_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_FIGHT_DOLL_NOTIFICATION_PROTOCOL_H_
