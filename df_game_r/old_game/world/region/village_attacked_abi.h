#ifndef OLDSRV_GLOBAL_VILLAGE_ATTACKED_ABI_H_
#define OLDSRV_GLOBAL_VILLAGE_ATTACKED_ABI_H_

#include <stdint.h>

#include <vector>

// IDA unit: 05_world_enter_village/stAttackedMapInfo_t.
struct stAttackedMapInfo_t {
    ~stAttackedMapInfo_t();

    uint32_t village;
    uint32_t area;
    uint32_t monster_group;
    uint32_t reward_group;
};

// VillageAttacked.etc groups added after the original map table.  The names
// deliberately follow the PVF tags.  Fields whose original business labels
// are not present in the script are retained as ordered parameters instead
// of being discarded or assigned guessed semantics.
struct STSpecificAttackedGroupInfo {
    int32_t group_index;
    int32_t parameters[4];
};

struct STSpecificAttackedGroupReward {
    int32_t group_index;
    int32_t parameters[3];
};

struct STUnusualSpecificMonsterRewardItem {
    int32_t item_index;
    int32_t weight;
};

struct STUnusualSpecificMonsterReward {
    int32_t monster_index;
    std::vector<STUnusualSpecificMonsterRewardItem> rewards;
};

struct STBossMonsterKillRewardMail {
    int32_t condition_index;
    int32_t item_index;
    int32_t item_count;
};

struct STVillageAttackedPoppingDropItem {
    int32_t parameters[4];
};

struct STDungeonClearCountReward {
    int32_t clear_count;
    int32_t item_index;
    int32_t item_count;
};

struct STTimeEventAttackedMonster {
    int32_t parameters[9];
};

struct STTimeEventAttackedMonsterList {
    int32_t event_index;
    std::vector<STTimeEventAttackedMonster> monsters;
};

struct STTimeEventAttackedMonsterMapLink {
    int32_t monster_index;
    int32_t village;
    int32_t area;
    int32_t dungeon_index;
};

struct STTimeEventAttackedMonsterMapLinkList {
    int32_t event_index;
    std::vector<STTimeEventAttackedMonsterMapLink> links;
};

// Typed A/public declaration for the C-owned village-attacked value.
// IDA_EA: 0x837CF1E
// IDA_NAME: _ZN19stVillageAttacked_tC2Ev
// IDA_EA: 0x837CF32
// IDA_NAME: _ZN19stVillageAttacked_tD2Ev
// CDataManager embeds this object at old offset +0x61A0.
struct stVillageAttacked_t : public std::vector<stAttackedMapInfo_t> {
    stVillageAttacked_t();
    ~stVillageAttacked_t();

    void clear_script_data();

    std::vector<STSpecificAttackedGroupInfo> specific_attacked_group_info;
    std::vector<STSpecificAttackedGroupReward> specific_attacked_group_rewards;
    std::vector<STUnusualSpecificMonsterReward>
        unusual_specific_monster_rewards;
    std::vector<STBossMonsterKillRewardMail> boss_monster_kill_reward_mail;
    std::vector<STVillageAttackedPoppingDropItem> popping_drop_items;
    std::vector<STDungeonClearCountReward> dungeon_clear_count_rewards;
    std::vector<STTimeEventAttackedMonsterList>
        time_event_attacked_monster_lists;
    std::vector<STTimeEventAttackedMonsterMapLinkList>
        time_event_attacked_monster_map_links;
};

#if defined(__i386__)
static_assert(sizeof(stAttackedMapInfo_t) == 0x10u,
              "village-attacked map row ABI size drift");
static_assert(sizeof(STSpecificAttackedGroupInfo) == 0x14u,
              "specific attacked group row ABI size drift");
static_assert(sizeof(STSpecificAttackedGroupReward) == 0x10u,
              "specific attacked reward row ABI size drift");
static_assert(sizeof(STUnusualSpecificMonsterRewardItem) == 0x08u,
              "unusual monster reward item ABI size drift");
static_assert(sizeof(STUnusualSpecificMonsterReward) == 0x10u,
              "unusual monster reward group ABI size drift");
static_assert(sizeof(STBossMonsterKillRewardMail) == 0x0cu,
              "boss kill reward-mail row ABI size drift");
static_assert(sizeof(STVillageAttackedPoppingDropItem) == 0x10u,
              "popping drop-item row ABI size drift");
static_assert(sizeof(STDungeonClearCountReward) == 0x0cu,
              "dungeon-clear reward row ABI size drift");
static_assert(sizeof(STTimeEventAttackedMonster) == 0x24u,
              "time-event monster row ABI size drift");
static_assert(sizeof(STTimeEventAttackedMonsterList) == 0x10u,
              "time-event monster list ABI size drift");
static_assert(sizeof(STTimeEventAttackedMonsterMapLink) == 0x10u,
              "time-event map-link row ABI size drift");
static_assert(sizeof(STTimeEventAttackedMonsterMapLinkList) == 0x10u,
              "time-event map-link list ABI size drift");
static_assert(sizeof(stVillageAttacked_t) == 0x6cu,
              "village-attacked expanded ABI size drift");
#endif


#endif  // OLDSRV_GLOBAL_VILLAGE_ATTACKED_ABI_H_
