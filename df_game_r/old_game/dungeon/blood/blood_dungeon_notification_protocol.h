#ifndef OLDSRV_OLD_GAME_DUNGEON_BLOOD_BLOOD_DUNGEON_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_BLOOD_BLOOD_DUNGEON_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace blood_dungeon_notification_protocol {

enum {
    kBloodDungeonRewardGroupCount = 4,
    kMaximumBloodDungeonRewardItemsPerGroup = 255,
    kMaximumStartBloodMapEntries = 255,
};

struct BloodDungeonRewardItem {
    int32_t item_id;
    int32_t add_info;
};

struct BloodDungeonRewardGroup {
    const BloodDungeonRewardItem* items;
    size_t item_count;
};

struct BloodMonsterSpawnEntry {
    uint8_t blood_variant;
    uint16_t monster_unique_id;
    int32_t monster_id;
    uint8_t monster_type;
    uint8_t monster_level;
    uint16_t spawn_rate_per_mille;
    uint16_t blood_system_value_08;
    uint16_t blood_system_value_0c;
    uint16_t blood_system_value_10;
};

// The target client proves the widths and order of this record, but its
// private object constructor does not expose stable gameplay names for the
// first seven values.  Keep those values neutral instead of inventing policy.
struct StartBloodMapMonsterEntry {
    uint16_t value_u16_00;
    uint8_t value_u8_02;
    uint8_t value_u8_03;
    uint16_t value_u16_04;
    uint16_t value_u16_06;
    uint16_t value_u16_08;
    uint8_t value_u8_0a;
    uint16_t monster_unique_id;
    int32_t monster_id;
    uint8_t monster_level;
    uint8_t monster_type;
    uint8_t packet_value;
    uint8_t stage_monster_type;
};

struct StartBloodMapItemEntry {
    uint8_t packet_kind;
    uint16_t unique_id;
    int32_t item_id;
    int32_t add_info;
    uint16_t avatar_select;
    uint8_t amplify_type;
    uint16_t amplify_value;
    uint16_t origin_monster_type;
};

bool BuildBloodDungeonStateRankingNotification(
    PacketBuf& packet,
    int32_t play_time_msec,
    int32_t current_blood_round,
    int32_t best_time_msec,
    int32_t best_blood_round,
    int32_t maximum_blood_round,
    int32_t reward_experience);

bool BuildBloodDungeonStateRewardNotification(
    PacketBuf& packet,
    uint8_t current_blood_round,
    uint8_t maximum_blood_round,
    const BloodDungeonRewardGroup* reward_groups);

bool BuildBloodMonsterSpawnNotification(
    PacketBuf& packet,
    const BloodMonsterSpawnEntry* monsters,
    size_t monster_count,
    int16_t phase_time_msec);

bool BuildStartBloodMapNotification(
    PacketBuf& packet,
    uint8_t map_position_x,
    uint8_t map_position_y,
    int32_t random_map_seed,
    uint8_t entry_flag,
    uint8_t detail_state,
    uint16_t map_index,
    const StartBloodMapMonsterEntry* monsters,
    size_t monster_count,
    const StartBloodMapItemEntry* items,
    size_t item_count,
    uint8_t tail_flag);

bool BuildBloodInfoNotification(PacketBuf& packet,
                                uint16_t dungeon_index,
                                uint8_t dungeon_difficulty,
                                uint8_t selected_maze_index,
                                uint8_t boss_position_x,
                                uint8_t boss_position_y,
                                uint8_t quest_stage_position_x,
                                uint8_t quest_stage_position_y,
                                uint8_t instance_dungeon_mode,
                                uint8_t random_buff_type);

bool BuildBloodCrazyMonsterSpawnNotification(PacketBuf& packet,
                                             int32_t monster_id,
                                             uint8_t blood_variant);

bool BuildBloodRoundMaxTimeNotification(PacketBuf& packet,
                                        uint8_t maximum_time_state,
                                        uint8_t blood_round,
                                        int32_t time_value_primary_msec,
                                        int32_t time_value_secondary_msec);

bool BuildBloodRoundIntervalTimeNotification(PacketBuf& packet,
                                             uint8_t blood_round,
                                             int32_t interval_time_msec);

bool BuildPowerUpNotification(PacketBuf& packet,
                              uint8_t activate_type,
                              const uint16_t* user_unique_ids,
                              size_t user_count);

bool BuildBloodDungeonClearCountNotification(PacketBuf& packet,
                                             uint16_t clear_count);

}  // namespace blood_dungeon_notification_protocol

#endif
