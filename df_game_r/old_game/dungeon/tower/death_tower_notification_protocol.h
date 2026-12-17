#ifndef OLDSRV_OLD_GAME_DUNGEON_TOWER_DEATH_TOWER_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_TOWER_DEATH_TOWER_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace death_tower_notification_protocol {

enum {
    kDeathTowerRankingMemberSlotCount = 8,
    kDeathTowerTopRankingRecordCount = 5,
    kDeathTowerRewardGroupCount = 4,
};

struct ByteString {
    const char* data;
    size_t size;
};

struct StageMonsterFields {
    int32_t spawn_sequence;
    uint16_t unique_id;
    int32_t monster_id;
    uint8_t level;
    uint8_t kind;
    uint8_t box_monster;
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

struct RankingMemberFields {
    ByteString character_name;
    uint8_t job;
    uint8_t grow_type;
};

struct RankingRecordFields {
    RankingMemberFields members[kDeathTowerRankingMemberSlotCount];
    uint16_t stage;
    int32_t play_time;
    int32_t virtual_rank;
};

struct RankingNotificationFields {
    uint8_t presentation_flag;
    int32_t play_time;
    int32_t current_stage;
    uint8_t renewed_my_record;
    int32_t virtual_rank;
    bool has_personal_record;
    RankingRecordFields personal_record;
    RankingRecordFields top_records[kDeathTowerTopRankingRecordCount];
};

struct RewardItemFields {
    int32_t item_id;
    int32_t add_info;
};

struct RewardGroupFields {
    const RewardItemFields* items;
    size_t item_count;
};

bool BuildDeathTowerInfoNotification(PacketBuf& packet,
                                     int32_t dungeon_index,
                                     uint16_t end_stage,
                                     uint8_t tower_info_mode,
                                     uint8_t random_buff_type);

bool BuildStartDeathTowerMapNotification(
    PacketBuf& packet,
    uint16_t current_stage,
    int32_t random_seed,
    uint16_t stage_map_index,
    const StageMonsterFields* monsters,
    size_t monster_count,
    const StageItemFields* items,
    size_t item_count);

bool BuildDeathTowerStateRankingNotification(
    PacketBuf& packet,
    const RankingNotificationFields& fields);

bool BuildDeathTowerStateRewardNotification(
    PacketBuf& packet,
    int32_t reward_exp,
    const RewardGroupFields groups[kDeathTowerRewardGroupCount]);

bool BuildDeathTowerStateEplpNotification(PacketBuf& packet,
                                          uint8_t selected);

}  // namespace death_tower_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_TOWER_DEATH_TOWER_NOTIFICATION_PROTOCOL_H_
