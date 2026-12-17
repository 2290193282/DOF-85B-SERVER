#ifndef OLDSRV_OLD_GAME_DUNGEON_TOWER_BOSS_TOWER_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_TOWER_BOSS_TOWER_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace boss_tower_notification_protocol {

enum {
    kBossTowerRewardGroupCount = 8,
};

struct StageMonsterFields {
    int32_t spawn_sequence;
    uint16_t unique_id;
    uint16_t monster_id;
    uint8_t monster_level;
    uint8_t monster_kind;
    uint8_t packet_value_13;
    uint8_t stage_monster_type;
};

struct StageItemFields {
    uint8_t packet_kind;
    uint16_t unique_id;
    int32_t item_id;
    int32_t add_info;
    uint16_t avatar_select;
    uint8_t amplify_type;
    uint16_t amplify_value;
    uint16_t origin_monster_type;
};

struct RewardItemFields {
    int32_t item_id;
    int32_t add_info;
};

struct RewardGroupFields {
    const RewardItemFields* items;
    size_t item_count;
};

bool BuildBossTowerInfoNotification(PacketBuf& packet,
                                    int32_t dungeon_index,
                                    uint16_t maximum_stage,
                                    uint8_t dungeon_mode,
                                    uint8_t member_count_class);

bool BuildStartBossTowerMapNotification(
    PacketBuf& packet,
    uint16_t current_stage,
    int32_t random_map_seed,
    uint16_t stage_map_index,
    const StageMonsterFields* monsters,
    size_t monster_count,
    const StageItemFields* items,
    size_t item_count);

bool BuildBossTowerStateRewardNotification(
    PacketBuf& packet,
    int32_t reward_exp,
    const RewardGroupFields groups[kBossTowerRewardGroupCount]);

bool BuildBossTowerStateEplpNotification(PacketBuf& packet,
                                         uint8_t can_start);

}  // namespace boss_tower_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_TOWER_BOSS_TOWER_NOTIFICATION_PROTOCOL_H_
