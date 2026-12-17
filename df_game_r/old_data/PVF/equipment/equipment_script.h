#ifndef OLDSRV_DATAMANAGER_EQUIPMENT_SCRIPT_H_
#define OLDSRV_DATAMANAGER_EQUIPMENT_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <set>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "common/config.h"
#include "common/types/item_daily_purchase_policy.h"
#include "old_game/economy/inventory/avatar_type_select_runtime.h"
#include "old_game/progression/quest/quest_skill_value_types.h"
#include "common/manager/change_status_data.h"
#include "old_game/economy/equipment/enchant_system_data.h"
#include "old_game/economy/equipment/equipment_ani_script.h"
#include "common/manager/striker_public_abi.h"

enum ENUM_CHARACTERJOB : int;

namespace ItemUpgradeType {
enum T : int;
}

// CLIENT_EA: GetGrowAvatarTypeByName @0x14DFB60.
// These values identify class-specific appearance parts hidden by an equipped
// avatar.  Value 37 is the client sentinel for an unrecognized PVF name.
enum ENUM_GROW_AVATAR_TYPE {
    GROW_AVATAR_WEAPON_MASTER_GLOVES = 0,
    GROW_AVATAR_SOUL_BRINGER_AURA = 1,
    GROW_AVATAR_BERSERKER_RED_EYE = 2,
    GROW_AVATAR_ASURA_RED_EYE_PATCH = 3,
    GROW_AVATAR_DEMONIC_SWORDMAN_BLACK_HAND = 4,
    GROW_AVATAR_NEN_MASTER_AURA = 5,
    GROW_AVATAR_STRIKER_WRIST_WRAP = 6,
    GROW_AVATAR_STREET_FIGHTER_BAND = 7,
    GROW_AVATAR_GRAPPLER_HAIR_BAND = 8,
    GROW_AVATAR_RANGER_CIGARETTE = 9,
    GROW_AVATAR_LAUNCHER_HEAVY_WEAPON = 10,
    GROW_AVATAR_MECHANIC_ROBOT = 11,
    GROW_AVATAR_SPITFIRE_MAGAZINE = 12,
    GROW_AVATAR_RANGER_NECKLACE = 13,
    GROW_AVATAR_CRUSADER_AURA = 14,
    GROW_AVATAR_INFIGHTER_AURA = 15,
    GROW_AVATAR_EXORCIST_GHOST = 16,
    GROW_AVATAR_AVENGER_AURA = 17,
    GROW_AVATAR_ELEMENTAL_MASTER_AURA = 18,
    GROW_AVATAR_SUMMONER_BOOK = 19,
    GROW_AVATAR_SUMMONER_FLOOR_MARK = 20,
    GROW_AVATAR_BATTLE_MAGE_GLOVES = 21,
    GROW_AVATAR_WITCH_AID_KIT = 22,
    GROW_AVATAR_CREATOR_COORDINATION = 23,
    GROW_AVATAR_ROGUE_WHITE_EYE = 24,
    GROW_AVATAR_NECROMANCER_AURA = 25,
    GROW_AVATAR_ELEMENTAL_BOMBER_ELEMENTAL = 26,
    GROW_AVATAR_GLACIAL_MASTER_BREATH = 27,
    GROW_AVATAR_SWORD_MASTER_LIGHT = 28,
    GROW_AVATAR_DEMON_SLAYER_AURA = 29,
    GROW_AVATAR_JIANSHEN_BLUE_EYE = 30,
    GROW_AVATAR_JIANSHEN_SWORD = 31,
    GROW_AVATAR_DARKLORD_AURA = 32,
    GROW_AVATAR_BLOOD_EVIL_INJURY = 33,
    GROW_AVATAR_BLOOD_EVIL_BLOOD = 34,
    GROW_AVATAR_INDARATIAN_TATTOO = 35,
    GROW_AVATAR_INDARATIAN_POWER = 36,
    GROW_AVATAR_TYPE_INVALID = 37
};

struct ItemAuraInfo {
    int32_t active_status_type;
    uint8_t use_percent;
    uint8_t reserved_05;
    uint8_t reserved_06;
    uint8_t reserved_07;
    float value;
    int32_t duration;
};

struct STChangeStatusRate {
    ~STChangeStatusRate();

    int32_t active_status_type;
    float values_04[4];
};

struct Position {
    Position();

    int32_t x;
    int32_t y;
    int32_t z;
};

struct WpBonusPointData {
    WpBonusPointData();
    WpBonusPointData* clear();

    int32_t type;
    int32_t value;
};

struct ExpBonusPointData {
    ExpBonusPointData();
    ExpBonusPointData* clear();

    int32_t type;
    int32_t value;
};

struct stSetItemBackImageInfo {
    ~stSetItemBackImageInfo();

    int32_t values_00[3];
};

namespace effect {
struct STEffect {
    uint8_t attach_target;
    uint8_t type;
    uint8_t attach_position;
    uint8_t reserved_03;
    int32_t z_revision;
    int32_t index;
    uint8_t options;
    uint8_t reserved_0d;
    uint8_t reserved_0e;
    uint8_t reserved_0f;
    int32_t module_type;
    std::string effect_name;

    STEffect();
    STEffect(const STEffect& other);
    ~STEffect();

    STEffect& operator=(const STEffect& other);
    STEffect* clear();
};
}  // namespace effect

struct STKeyCommandUnit {
    std::vector<int> keys;
    int32_t command;
    int32_t interval;

    STKeyCommandUnit();
    STKeyCommandUnit(const STKeyCommandUnit& rhs);
    ~STKeyCommandUnit();
    STKeyCommandUnit& operator=(const STKeyCommandUnit& rhs);
    STKeyCommandUnit* clear();
};

struct STKeyCommand {
    std::vector<STKeyCommandUnit> key_commands;
    std::vector<int> command_states;
    int32_t type;
    int32_t value_1c;
    uint8_t enabled;
    uint8_t reserved_21;
    uint8_t reserved_22;
    uint8_t reserved_23;

    STKeyCommand();
    ~STKeyCommand();
    STKeyCommand* clear();
};

union EquipmentParameterValue {
    int32_t integer;
    float real;
    char bytes[4];
};

struct STAvatarAbilityVariation {
    // IDA_EA: 0x89C2D82
    // IDA_NAME: _ZN24STAvatarAbilityVariationC2Ev
    // DEMANGLED: STAvatarAbilityVariation::STAvatarAbilityVariation(void)
    STAvatarAbilityVariation();

    // IDA_EA: 0x89D2AF0
    // IDA_NAME: _ZN24STAvatarAbilityVariationD2Ev
    // DEMANGLED: STAvatarAbilityVariation::~STAvatarAbilityVariation()
    ~STAvatarAbilityVariation();

    // IDA_EA: 0x89C2DA4
    // IDA_NAME: _ZN24STAvatarAbilityVariation5clearEv
    // DEMANGLED: STAvatarAbilityVariation::clear(void)
    LevelUpSkill* clear();

    int32_t ability_index;
    int32_t sign_type;
    float value;
    LevelUpSkill level_up_skill;
};

static_assert(sizeof(STAvatarAbilityVariation) == 0x18u,
              "STAvatarAbilityVariation IDA ABI size must stay 0x18");

struct EquipmentParameterInfo {
    enum ENUM_SKILL_UP_VECTOR_INDEX {
        SKILL_UP_VECTOR_INDEX_0 = 0,
        SKILL_UP_VECTOR_INDEX_1 = 1
    };

    struct EquipmentAuraAppendageData {
        ~EquipmentAuraAppendageData();

        int32_t type;
        int32_t value_04;
        int32_t value_08;
        int32_t value_0c;
        int32_t value_10;
    };

    struct SASPROPERTY {
        int32_t item_growtype;
        int32_t item_id;
        int32_t skill_group;
        int32_t lower_bound_level;
        int32_t upper_bound_level;
        int32_t value;
        int32_t extra_condition;
        int32_t skill_phase;
        std::vector<float> values;
        std::string text;

        SASPROPERTY();
        SASPROPERTY(const SASPROPERTY& rhs);
        ~SASPROPERTY();
        SASPROPERTY& operator=(const SASPROPERTY& rhs);
    };

    struct RebirthAppendageinfo {
        RebirthAppendageinfo();
        RebirthAppendageinfo* clear();

        int32_t probability;
        int32_t consume_item;
        int32_t consume_item_count;
        int32_t hp_recovery;
        int32_t mp_recovery;
        int32_t cooltime;
    };

    EquipmentParameterInfo();
    EquipmentParameterInfo(const EquipmentParameterInfo& rhs);
    ~EquipmentParameterInfo();
    EquipmentParameterInfo& operator=(const EquipmentParameterInfo& rhs);
    EquipmentParameterInfo* clear();
    char* getEquipmentPhysicalAttack(int index);
    char* getEquipmentPhysicalDefense(int index);
    char* getEquipmentMagicalAttack(int index);
    char* getEquipmentMagicalDefense(int index);
    int addString(std::string value);

    EquipmentParameterValue values_000[80];
    EquipmentParameterValue values_140[4];
    uint8_t value_150;
    uint8_t reserved_151;
    uint8_t reserved_152;
    uint8_t reserved_153;
    EquipmentParameterValue value_154;
    std::vector<int> values_158;
    EquipmentParameterValue value_164;
    EquipmentParameterValue value_168;
    EquipmentParameterValue value_16c;
    EquipmentParameterValue value_170;
    uint8_t value_174;
    uint8_t reserved_175;
    uint8_t reserved_176;
    uint8_t reserved_177;
    EquipmentParameterValue value_178;
    std::vector<int> values_17c;
    std::vector<ItemAuraInfo> aura_infos_188;
    std::vector<int> values_194;
    EquipmentParameterValue values_1a0[6];
    std::vector<EquipmentSkillDataUp> skill_data_up_1b8;
    std::map<int, std::string> strings_1c4;
    std::vector<EquipmentSkillDataUp> skill_data_up_1dc;
    std::vector<std::vector<EquipmentSkillDataUp> > skill_data_up_1e8;
    std::vector<std::string> strings_1f4;
    std::vector<EquipmentAuraAppendageData> aura_appendages_200;
    EquipmentParameterValue value_20c;
    EquipmentParameterValue value_210;
    std::vector<int> hardcoding_parameters_214;
    EquipmentParameterValue values_220[3];
    uint8_t value_22c;
    uint8_t reserved_22d;
    uint8_t reserved_22e;
    uint8_t reserved_22f;
    EquipmentParameterValue value_230;
    EquipmentParameterValue value_234;
    EquipmentParameterValue value_238;
    uint8_t value_23c;
    uint8_t value_23d;
    uint16_t reserved_23e;
    std::vector<std::vector<float> > recovery_statuses_240;
    std::vector<LevelUpSkill> skill_levelups_24c;
    std::vector<LevelUpSkill> skill_levelups_258;
    std::vector<STAvatarAbilityVariation> avatar_select_abilities_264;
    EquipmentParameterValue value_270;
    EquipmentParameterValue value_274;
    std::string value_278;
    std::string value_27c;
    EquipmentParameterValue values_280[102];
    std::vector<SASPROPERTY> all_skill_items_418;
    uint8_t item_overpower_enabled_424;
    uint8_t item_overpower_ready_425;
    uint16_t reserved_426;
    std::vector<std::vector<float> > item_overpower_stats_428;
    EquipmentParameterValue values_434[3];
    uint8_t value_440;
    uint8_t reserved_441;
    uint8_t reserved_442;
    uint8_t reserved_443;
    EquipmentParameterValue values_444[3];
    RebirthAppendageinfo rebirth_450;
    std::vector<std::pair<int, int> > conditional_values_468;
    std::vector<VariableStat> variable_stats_474;
};

// Condition/action bytecode that belongs to one imported equipment parameter
// record.  The official 0828 server EquipmentParameterInfo prefix remains
// exactly 0x480 bytes; DNF12-only owners append this typed sidecar instead of
// shifting every STEquipmentScript member that embeds the legacy record.
struct EquipmentParameterScriptData {
    EquipmentParameterScriptData()
        : condition_sequences(), action_sequences() {}

    EquipmentParameterScriptData* clear() {
        condition_sequences.clear();
        action_sequences.clear();
        return this;
    }

    std::vector<std::vector<int> > condition_sequences;
    std::vector<std::vector<float> > action_sequences;
};

struct SkillCooltimeSetItemRate {
    int32_t lower_bound_level;
    int32_t upper_bound_level;
    float cooltime_rate;
};

static_assert(sizeof(SkillCooltimeSetItemRate) == 0x0Cu,
              "SkillCooltimeSetItemRate ABI size must stay 0x0C");

// IDA unit: 12_pvf_datamanager_scripts/STItemScript.  This is the shared
// i386 layout used as the base of STEquipmentScript and STStackableScript.
// Every non-trivial member offset is confirmed by STItemScript C2/D2/aS.
struct STSpecialMonsterDrop {
    STSpecialMonsterDrop();
    void* clear();

    uint8_t enabled;
    uint8_t extra_drop_easy;
    uint8_t extra_drop_medium;
    uint8_t extra_drop_hard;
    uint8_t extra_drop_ultimate;
    uint8_t extra_drop_hero;
    uint8_t dungeon_normal;
    uint8_t dungeon_ancient;
    uint8_t dungeon_dimension;
};

struct DyeInfo {
    DyeInfo();
    ~DyeInfo();
    DyeInfo& operator=(const DyeInfo& rhs);
    int clear();
    int getDyeColorIndex();

    int32_t type;
    std::vector<std::pair<int, int> > colors;
};

struct STItemScript {
    enum ENUM_ITEM_CATEGORY {
        ITEM_CATEGORY_NONE = 0,
        ITEM_CATEGORY_MONSTER_CARD = 1,
        ITEM_CATEGORY_CANNOT_BIND = 2,
        ITEM_CATEGORY_BOSS_DROP = 3,
        ITEM_CATEGORY_EXPERT_JOB = 4,
        ITEM_CATEGORY_RECIPE = 5,
        // Value 6 is intentionally absent from the client registry.
        ITEM_CATEGORY_LEGACY = 7,
        ITEM_CATEGORY_EVENT = 8,
        ITEM_CATEGORY_COLOSSEUM_EQUIPMENT = 9,
        ITEM_CATEGORY_UNUPGRADABLE = 10
    };

    struct SEXPERTJOB {
        struct stExpertCompoundResultVariation {
            stExpertCompoundResultVariation();

            float value_00;
            float value_04;
        };

        struct stExpertJobAdditionalExp {
            stExpertJobAdditionalExp();

            float value_00;
            int32_t value_04;
        };

        struct SUSABLE {
            ~SUSABLE();

            int32_t type;
            int32_t value;
        };

        SEXPERTJOB();
        ~SEXPERTJOB();
        SEXPERTJOB& operator=(const SEXPERTJOB& rhs);

        stExpertCompoundResultVariation result_variation;
        stExpertJobAdditionalExp additional_exp;
        float disjoint_big_win_rate;
        float disjoint_result_variation;
        float material_variation;
        float compound_rate;
        std::vector<SUSABLE> usable;
    };

    STItemScript();
    ~STItemScript();
    STItemScript& operator=(const STItemScript& rhs);
    STItemScript* Clear();
    bool hasCategory(ENUM_ITEM_CATEGORY category) const;

    int32_t index;
    int32_t grade;
    int32_t values_08[7];
    int32_t value_24;
    int32_t value_28;
    int32_t value_2c;
    uint8_t value_30;
    uint8_t value_31;
    uint16_t value_32;
    int32_t value_34;
    uint8_t usable_job_flags[oldsrv::config::kCharacterJobCount];
    std::set<int> usable_jobs;
    int32_t values_60[4];
    std::string icon;
    int32_t icon_index;
    std::string field_image;
    int32_t field_image_index;
    std::string tarotcard_view;
    int32_t tarotcard_view_index;
    std::string name;
    std::vector<int> int_data;
    std::vector<std::string> string_data;
    uint8_t value_a4;
    uint8_t value_a5;
    uint8_t value_a6;
    uint8_t value_a7;
    int32_t values_a8[2];
    std::string strings_b0[6];
    int32_t values_c8[3];
    uint8_t value_d4;
    uint8_t value_d5;
    uint8_t value_d6;
    uint8_t value_d7;
    int32_t value_d8;
    uint8_t value_dc;
    uint8_t value_dd;
    uint8_t value_de;
    uint8_t value_df;
    std::set<int> usable_worlds;
    int32_t values_f8[2];
    uint8_t value_100;
    uint8_t value_101;
    uint8_t value_102;
    uint8_t value_103;
    int32_t value_104;
    uint8_t value_108;
    STSpecialMonsterDrop special_monster_drop;
    uint8_t value_112;
    uint8_t value_113;
    std::vector<std::pair<int, int> > special_drop_items;
    std::set<int> item_categories;
    uint16_t usable_upgrade_character_level;
    uint16_t value_13a;
    SEXPERTJOB expert_job;
    DyeInfo dye_info;
    std::string value_178;
};

static_assert(sizeof(STSpecialMonsterDrop) == 0x09u,
               "STSpecialMonsterDrop IDA ABI size must stay 0x09");
static_assert(sizeof(ItemAuraInfo) == 0x10u,
              "ItemAuraInfo IDA ABI size must stay 0x10");
static_assert(offsetof(ItemAuraInfo, value) == 0x08u,
              "ItemAuraInfo value offset must stay 0x08");
static_assert(sizeof(STChangeStatusRate) == 0x14u,
              "STChangeStatusRate IDA ABI size must stay 0x14");
static_assert(sizeof(Position) == 0x0Cu,
              "Position IDA ABI size must stay 0x0C");
static_assert(sizeof(WpBonusPointData) == 0x08u,
              "WpBonusPointData IDA ABI size must stay 0x08");
static_assert(sizeof(ExpBonusPointData) == 0x08u,
              "ExpBonusPointData IDA ABI size must stay 0x08");
static_assert(sizeof(stSetItemBackImageInfo) == 0x0Cu,
              "stSetItemBackImageInfo IDA ABI size must stay 0x0C");
static_assert(sizeof(effect::STEffect) == 0x18u,
              "effect::STEffect IDA ABI size must stay 0x18");
static_assert(sizeof(STKeyCommand) == 0x24u,
              "STKeyCommand IDA ABI size must stay 0x24");
static_assert(sizeof(EquipmentParameterValue) == 0x04u,
              "EquipmentParameterValue must stay a 32-bit old ABI word");
static_assert(sizeof(EquipmentParameterInfo::EquipmentAuraAppendageData) ==
                  0x14u,
              "EquipmentAuraAppendageData IDA ABI size must stay 0x14");
static_assert(sizeof(EquipmentParameterInfo::SASPROPERTY) == 0x30u,
              "SASPROPERTY IDA ABI size must stay 0x30");
static_assert(sizeof(EquipmentParameterInfo::RebirthAppendageinfo) == 0x18u,
              "RebirthAppendageinfo IDA ABI size must stay 0x18");
static_assert(sizeof(EquipmentParameterInfo) == 0x480u,
              "EquipmentParameterInfo IDA ABI size must stay 0x480");
static_assert(sizeof(EquipmentParameterScriptData) == 0x18u,
              "equipment parameter condition/action sidecar must stay 0x18");
static_assert(offsetof(EquipmentParameterInfo, values_158) == 0x158u,
              "EquipmentParameterInfo values_158 offset must stay 0x158");
static_assert(offsetof(EquipmentParameterInfo, skill_data_up_1b8) == 0x1B8u,
              "EquipmentParameterInfo skill_data_up_1b8 offset must stay 0x1B8");
static_assert(offsetof(EquipmentParameterInfo, recovery_statuses_240) ==
                  0x240u,
              "EquipmentParameterInfo recovery_statuses_240 offset must stay 0x240");
static_assert(offsetof(EquipmentParameterInfo, all_skill_items_418) == 0x418u,
              "EquipmentParameterInfo all_skill_items_418 offset must stay 0x418");
static_assert(offsetof(EquipmentParameterInfo, rebirth_450) == 0x450u,
              "EquipmentParameterInfo rebirth_450 offset must stay 0x450");
static_assert(offsetof(EquipmentParameterInfo, values_444) == 0x444u,
              "EquipmentParameterInfo values_444 offset must stay 0x444");
static_assert(offsetof(EquipmentParameterInfo, variable_stats_474) == 0x474u,
              "EquipmentParameterInfo variable_stats_474 offset must stay 0x474");
static_assert(sizeof(DyeInfo) == 0x10u,
              "DyeInfo IDA ABI size must stay 0x10");
static_assert(sizeof(STItemScript::SEXPERTJOB) == 0x2Cu,
              "STItemScript::SEXPERTJOB IDA ABI size must stay 0x2C");
// Thirteen one-byte job flags occupy +0x38..+0x44.  The following i386 STL
// object therefore starts at the next four-byte boundary, +0x48.  This is the
// direct DNF12 job-table expansion; every suffix member moves with the native
// object instead of being mirrored in compatibility storage.
static_assert(oldsrv::config::kCharacterJobCount == 13,
              "the DNF12 item ABI requires thirteen playable jobs");
static_assert(sizeof(STItemScript) == 0x17Cu,
              "STItemScript thirteen-job ABI size must stay 0x17C");
static_assert(offsetof(STItemScript, usable_jobs) == 0x48u,
              "STItemScript usable_jobs offset must stay 0x48");
static_assert(offsetof(STItemScript, icon) == 0x70u,
              "STItemScript icon offset must stay 0x70");
static_assert(offsetof(STItemScript, usable_worlds) == 0xE0u,
              "STItemScript usable_worlds offset must stay 0xE0");
static_assert(offsetof(STItemScript, special_drop_items) == 0x114u,
              "STItemScript special_drop_items offset must stay 0x114");
static_assert(offsetof(STItemScript, item_categories) == 0x120u,
              "STItemScript item_categories offset must stay 0x120");
static_assert(offsetof(STItemScript, expert_job) == 0x13Cu,
              "STItemScript expert_job offset must stay 0x13C");
static_assert(offsetof(STItemScript, dye_info) == 0x168u,
              "STItemScript dye_info offset must stay 0x168");

struct STEquipmentScript {
    static int priceTable_[3000];

    struct artifact_info {
        artifact_info();
        int isUsable() const;

        int32_t usable_type;
        int32_t grade;
        int32_t rarity;
        float physical_attack;
        float magical_attack;
        float physical_defense;
        float magical_defense;
        float strength;
        float vitality;
        float spirit;
        int32_t item_index;
    };

    // Rewards produced when a colosseum item is disjointed.  The client
    // importer owns this as one nested [colosseum disjoint info] record:
    // exactly one [add rate] scalar and zero or more [item] id/count pairs.
    // Keeping the pair list on the equipment prototype lets the registered
    // colosseum disjoint transaction consume authoritative PVF data.
    struct ColosseumDisjointInfo {
        ColosseumDisjointInfo() : add_rate(0), reward_items() {}

        void clear() {
            add_rate = 0;
            reward_items.clear();
        }

        int32_t add_rate;
        std::vector<std::pair<int, int> > reward_items;
    };

    STEquipmentScript();
    ~STEquipmentScript();
    int Clear();
    EquipmentAniInfoScript* addAniInfo(ENUM_CHARACTERJOB job);
    EquipmentAniInfoScript* getAniInfo(ENUM_CHARACTERJOB job);
    bool isUpgradableLevel(ItemUpgradeType::T upgrade_type, int level);
    bool isExistUpgradableLevel();

    STItemScript item;
    int32_t values_17c[5];
    std::vector<std::string> strings_190;
    std::vector<int> values_19c;
    std::string string_1a8;
    std::vector<std::string> strings_1ac;
    int32_t values_1b8[3];
    EquipmentParameterInfo parameter_1c4;
    std::map<ENUM_CHARACTERJOB, EquipmentAniInfoScript> animation_infos_644;
    std::vector<std::string> strings_65c;
    std::string directory_668;
    std::string set_name_66c;
    std::vector<int> values_670;
    std::map<int, EquipmentParameterInfo> set_parameters_67c;
    std::vector<EquipmentParameterInfo> level_parameters_694;
    uint8_t value_6a0;
    uint8_t reserved_6a1;
    uint8_t reserved_6a2;
    uint8_t reserved_6a3;
    int32_t value_6a4;
    std::string strings_6a8[6];
    int32_t value_6c0;
    std::vector<stAvatarTypeSelect_t> avatar_type_select_6c4;
    std::vector<unsigned short> avatar_emblems_6d0;
    int32_t value_6dc;
    int32_t value_6e0;
    int32_t value_6e4;
    int32_t value_6e8;
    std::vector<STChangeStatusRate> change_status_rates_6ec;
    uint8_t impossible_upgrade_6f8;
    uint8_t impossible_amplify_6f9;
    uint8_t impossible_disjoint_6fa;
    uint8_t reserved_6fb;
    int32_t value_6fc;
    std::map<ItemUpgradeType::T, std::pair<int, int> > upgradable_levels_700;
    std::set<int> usable_modules_718;
    uint8_t value_730;
    uint8_t value_731;
    uint16_t reserved_732;
    int32_t value_734;
    int32_t value_738;
    artifact_info artifact_73c;
    int32_t value_768;
    std::vector<int> values_76c;
    std::vector<int> values_778;
    std::vector<int> values_784;
    uint8_t value_790;
    uint8_t reserved_791;
    uint8_t reserved_792;
    uint8_t reserved_793;
    int32_t value_794;
    int32_t value_798;
    int32_t value_79c;
    int32_t value_7a0;
    std::vector<int> values_7a4;
    uint8_t clear_avatar_7b0;
    uint8_t reserved_7b1;
    uint8_t reserved_7b2;
    uint8_t reserved_7b3;
    std::vector<std::string> strings_7b4;
    uint8_t value_7c0;
    uint8_t reserved_7c1;
    uint8_t reserved_7c2;
    uint8_t reserved_7c3;
    int32_t value_7c4;
    int32_t value_7c8;
    uint8_t value_7cc;
    uint8_t reserved_7cd;
    uint8_t reserved_7ce;
    uint8_t reserved_7cf;
    std::vector<STEnchantSystemData> enchant_data_7d0;
    std::vector<std::pair<int, int> > pairs_7dc;
    std::vector<std::pair<int, int> > pairs_7e8;
    std::string string_7f4;
    std::string string_7f8;
    Position position_7fc;
    STKeyCommand* key_command_808;
    int32_t value_80c;
    uint16_t character_name_x_810;
    uint16_t character_name_y_812;
    int32_t value_814;
    uint8_t value_818;
    uint8_t reserved_819;
    uint8_t reserved_81a;
    uint8_t reserved_81b;
    int32_t value_81c;
    WpBonusPointData wp_bonus_820;
    ExpBonusPointData exp_bonus_828;
    uint8_t value_830;
    uint8_t reserved_831;
    uint8_t reserved_832;
    uint8_t reserved_833;
    std::vector<int> values_834;
    std::string string_840;
    std::vector<stSetItemBackImageInfo> back_images_844;
    std::vector<effect::STEffect> effects_850;
    std::vector<std::string> strings_85c;
    std::vector<bool> values_868;
    std::string string_87c;
    int32_t value_880;
    uint8_t value_884;
    uint8_t reserved_885;
    uint8_t reserved_886;
    uint8_t reserved_887;
    int32_t value_888;
    uint8_t value_88c;
    uint8_t value_88d;
    uint8_t value_88e;
    uint8_t value_88f;
    int32_t value_890;
    int32_t value_894;
    // Native PVF classification flag for the valueless [full avatar] tag.
    // USERINFO derives the emitted Equipment.lst item id from this flag.
    uint8_t full_avatar_flag;
    // Client importer evidence: ImportEquipmentScript @0x1572840 parses
    // [rental service] as an integer category in the closed range 1..3.
    // All 559 target-PVF uses are equipment scripts, so the upgraded server
    // keeps the field in the appended equipment extension after the native
    // thirteen-job prefix.
    uint8_t rental_service_type;
    // CLIENT_EA: ImportEquipmentScript handler @0x157510C. The valueless
    // [skin emblem socket] tag enables emblem sockets on a skin avatar.
    uint8_t skin_emblem_socket_enabled;
    uint8_t reserved_89b;
    // CLIENT_EA: ImportEquipmentScript parser @0x157B032, client storage
    // STEquipmentScript+0x1210. This is separate from numeric
    // [hide growtype avatar] data at values_784.
    std::vector<ENUM_GROW_AVATAR_TYPE> hidden_grow_avatar_types;
    // CLIENT_EA: ImportEquipmentScript_ReadDictionaryText @0x1574290.
    std::string dictionary_text;
    // CLIENT_EA: ImportEquipmentScript_ReadUpgradeLimitTableName @0x157464C.
    std::string upgrade_limit_table_name;
    // CLIENT_EA: ImportEquipmentScript_SetEquipmentGradeTextId @0x157B0F1.
    int32_t equipment_grade_text_id;
    // CLIENT_EA: ImportEquipmentScript_ReadSeedCorrectionIndex @0x1579C86.
    int32_t seed_correction_index;
    // CLIENT_EA: ImportEquipmentScript_ReadEquipmentGrowthTypeAndStage
    // @0x1579B89. Both values are truncated to one byte by the client.
    uint8_t equipment_growth_type;
    uint8_t equipment_growth_stage;
    uint16_t reserved_8ba;
    // CLIENT_EA: ImportEquipmentScript_ReadSpectrumAvatarParameters
    // @0x1574404. The first four values form little-endian RGBA. Client
    // runtime consumers copy the remaining values into the character model,
    // but their narrower visual meaning is not yet proven.
    uint32_t spectrum_avatar_rgba;
    int32_t spectrum_avatar_parameter_5;
    int32_t spectrum_avatar_parameter_6;
    // CLIENT_EA: EquipmentParameterInfo_ImportWeaponOverspecPerItem
    // @0x1554470 stores these on the enlarged client parameter object. All
    // 424 target-PVF blocks are in the main equipment parameter scope, so the
    // restored server keeps them in its appended equipment extension.  The
    // embedded EquipmentParameterInfo itself retains its 0x480-byte ABI.
    std::vector<std::vector<float> > weapon_overspec_stats;
    std::set<int> weapon_overspec_item_categories;
    // CLIENT_EA: ImportEquipmentScript @0x2041ED0.
    ColosseumDisjointInfo colosseum_disjoint_info;
    // CLIENT_EA: ImportEquipmentScript @0x2041ED0.  Registered DNF12
    // equipment stores [required job skill] as a closed sequence of
    // character-job/skill-index pairs.  This is distinct from the legacy
    // all-job [required skill] scalar at values_17c[3].
    std::map<int, int> required_job_skills;
    // Target equipment metadata that cannot be projected into the frozen
    // 0828 physical-slot domain.  In particular, [name tag] and [charm]
    // belong to the expanded client EquipmentType vocabulary, while the old
    // values_1b8[0] storage remains fail-closed until the separate
    // vocabulary/storage migration is complete.
    int32_t pvp_revision_grade;
    int32_t special_equipment_type;
    std::string extended_equipment_type;
    int32_t emancipate_type;
    // ABI-preserving tombstone for a previously inferred string-set owner.
    // CLIENT_EA: handler 0x0204568D owns only a client/UI presence flag at
    // target-client +0x1F8; no server gameplay consumer exists.  Keep the
    // downstream extension offsets stable without exposing fabricated state.
    uint8_t reserved_impossible_equip_module_924[0x18];
    float physical_back_attack_critical_hit;
    int32_t exp_advantage;
    // DNF12 registered prototype metadata.  These remain after the frozen
    // 0828 prefix and preserve exact PVF payloads; client-appearance values
    // deliberately have no fabricated server calculation effect.
    std::vector<int> upgrade_exclusive_materials;
    std::set<int> preload_appendages;
    int32_t name_tag_bar_height_rate;
    int32_t name_tag_bar_alpha;
    int32_t name_tag_bar_offset[3];
    int32_t name_tag_offset[3];
    std::string name_tag_image;
    int32_t name_tag_image_frames[3];
    int32_t creature_food_consume_rate;
    int32_t title_expiry_date;
    std::string icon_animation;
    int32_t icon_animation_index;
    std::vector<int> usable_creature_indexes;
    std::vector<std::string> usable_creature_names;
    int32_t creature_costume_base_visible;
    std::vector<std::string> creature_costume_random_motions;
    std::vector<std::pair<int, std::string> >
        creature_costume_additional_animations;
    int32_t zodiac_type;
    int32_t charm_decrease_rate;
    uint8_t heraldry_item;
    uint8_t creature_costume_enabled;
    uint16_t reserved_9e6;
    int32_t custom_upgrade_type;
    // CLIENT_EA: ImportEquipmentScript_ParseDailyPurchaseLimit
    // @0x020461B1.  This remains prototype policy; a purchase-state consumer
    // must use the existing official limit-NPC/Inter chain rather than a
    // process-global counter.
    int32_t daily_purchase_limit;
    ItemDailyPurchaseScope daily_purchase_scope;
    // CLIENT_EA: ImportEquipmentScript @0x020462C4 sets this valueless
    // [usable expired item] marker at client STEquipmentScript+0x14A8.
    // Equipment and stackable scripts own separate fields in the client;
    // keep the same distinction in the server's formal prototype ABI.
    uint8_t usable_expired_item;
    uint8_t reserved_9f5[3];
    // DNF12 Helix part sets index one level-range cooldown modifier by the
    // active piece-set count.  This additive tail keeps every legacy
    // EquipmentParameterInfo and STEquipmentScript offset unchanged.
    std::map<int, SkillCooltimeSetItemRate>
        skill_cooltime_set_item_rates;
};

static_assert(sizeof(STEquipmentScript::artifact_info) == 0x2Cu,
              "STEquipmentScript::artifact_info IDA ABI size must stay 0x2C");

static_assert(offsetof(STEquipmentScript, full_avatar_flag) == 0x898u,
              "STEquipmentScript full-avatar flag must stay at +0x898");
static_assert(offsetof(STEquipmentScript, rental_service_type) == 0x899u,
              "STEquipmentScript rental-service type must stay at +0x899");
static_assert(offsetof(STEquipmentScript, skin_emblem_socket_enabled) ==
                  0x89Au,
              "STEquipmentScript skin-emblem flag must stay at +0x89A");
static_assert(offsetof(STEquipmentScript, hidden_grow_avatar_types) == 0x89Cu,
              "STEquipmentScript hidden grow-avatar list must stay at +0x89C");
static_assert(offsetof(STEquipmentScript, dictionary_text) == 0x8A8u,
              "STEquipmentScript dictionary text must stay at +0x8A8");
static_assert(offsetof(STEquipmentScript, upgrade_limit_table_name) == 0x8ACu,
              "STEquipmentScript upgrade-limit table must stay at +0x8AC");
static_assert(offsetof(STEquipmentScript, equipment_grade_text_id) == 0x8B0u,
              "STEquipmentScript grade text id must stay at +0x8B0");
static_assert(offsetof(STEquipmentScript, seed_correction_index) == 0x8B4u,
              "STEquipmentScript seed-correction index must stay at +0x8B4");
static_assert(offsetof(STEquipmentScript, equipment_growth_type) == 0x8B8u,
              "STEquipmentScript growth type must stay at +0x8B8");
static_assert(offsetof(STEquipmentScript, equipment_growth_stage) == 0x8B9u,
              "STEquipmentScript growth stage must stay at +0x8B9");
static_assert(offsetof(STEquipmentScript, spectrum_avatar_rgba) == 0x8BCu,
              "STEquipmentScript spectrum RGBA must stay at +0x8BC");
static_assert(offsetof(STEquipmentScript, spectrum_avatar_parameter_5) ==
                  0x8C0u,
              "STEquipmentScript spectrum parameter 5 must stay at +0x8C0");
static_assert(offsetof(STEquipmentScript, spectrum_avatar_parameter_6) ==
                  0x8C4u,
              "STEquipmentScript spectrum parameter 6 must stay at +0x8C4");
static_assert(offsetof(STEquipmentScript, weapon_overspec_stats) == 0x8C8u,
              "STEquipmentScript weapon overspec stats must stay at +0x8C8");
static_assert(offsetof(STEquipmentScript, weapon_overspec_item_categories) ==
                  0x8D4u,
               "STEquipmentScript weapon overspec categories must stay at +0x8D4");
static_assert(offsetof(STEquipmentScript, colosseum_disjoint_info) == 0x8ECu,
              "STEquipmentScript old prefix must end at +0x8EC");
static_assert(offsetof(STEquipmentScript, required_job_skills) == 0x8FCu,
              "STEquipmentScript required-job skills must stay at +0x8FC");
static_assert(offsetof(STEquipmentScript, pvp_revision_grade) == 0x914u,
              "STEquipmentScript PvP revision grade must stay at +0x914");
static_assert(offsetof(STEquipmentScript, special_equipment_type) == 0x918u,
              "STEquipmentScript special-equipment type must stay at +0x918");
static_assert(offsetof(STEquipmentScript, extended_equipment_type) == 0x91Cu,
              "STEquipmentScript extended equipment type must stay at +0x91C");
static_assert(offsetof(STEquipmentScript, emancipate_type) == 0x920u,
              "STEquipmentScript emancipate type must stay at +0x920");
static_assert(offsetof(STEquipmentScript,
                       reserved_impossible_equip_module_924) == 0x924u,
              "STEquipmentScript reserved client-only metadata must stay at +0x924");
static_assert(offsetof(STEquipmentScript,
                       physical_back_attack_critical_hit) == 0x93Cu,
              "STEquipmentScript back-critical value must stay at +0x93C");
static_assert(offsetof(STEquipmentScript, exp_advantage) == 0x940u,
              "STEquipmentScript experience advantage must stay at +0x940");
static_assert(offsetof(STEquipmentScript, upgrade_exclusive_materials) ==
                  0x944u &&
              offsetof(STEquipmentScript, preload_appendages) == 0x950u,
              "STEquipmentScript upgrade/preload metadata drifted");
static_assert(offsetof(STEquipmentScript, name_tag_bar_height_rate) == 0x968u &&
              offsetof(STEquipmentScript, name_tag_bar_offset) == 0x970u &&
              offsetof(STEquipmentScript, name_tag_image) == 0x988u,
              "STEquipmentScript name-tag appearance metadata drifted");
static_assert(offsetof(STEquipmentScript, creature_food_consume_rate) ==
                  0x998u &&
              offsetof(STEquipmentScript, icon_animation) == 0x9A0u,
              "STEquipmentScript creature/title/icon metadata drifted");
static_assert(offsetof(STEquipmentScript, usable_creature_indexes) == 0x9A8u &&
              offsetof(STEquipmentScript, usable_creature_names) == 0x9B4u &&
              offsetof(STEquipmentScript,
                       creature_costume_additional_animations) == 0x9D0u,
              "STEquipmentScript creature-costume metadata drifted");
static_assert(offsetof(STEquipmentScript, zodiac_type) == 0x9DCu &&
              offsetof(STEquipmentScript, heraldry_item) == 0x9E4u &&
              offsetof(STEquipmentScript, custom_upgrade_type) == 0x9E8u &&
              offsetof(STEquipmentScript, daily_purchase_limit) == 0x9ECu &&
              offsetof(STEquipmentScript, daily_purchase_scope) == 0x9F0u &&
              offsetof(STEquipmentScript, usable_expired_item) == 0x9F4u &&
              offsetof(STEquipmentScript, skill_cooltime_set_item_rates) ==
                  0x9F8u &&
              sizeof(STEquipmentScript) == 0xA10u,
              "STEquipmentScript official metadata tail drifted");
static_assert(offsetof(STEquipmentScript, parameter_1c4) == 0x1C4u,
              "STEquipmentScript parameter offset must stay 0x1C4");
static_assert(offsetof(STEquipmentScript, animation_infos_644) == 0x644u,
              "STEquipmentScript animation-info offset must stay 0x644");
static_assert(offsetof(STEquipmentScript, set_parameters_67c) == 0x67Cu,
              "STEquipmentScript set-parameter offset must stay 0x67C");
static_assert(offsetof(STEquipmentScript, level_parameters_694) == 0x694u,
              "STEquipmentScript level-parameter offset must stay 0x694");
static_assert(offsetof(STEquipmentScript, key_command_808) == 0x808u,
              "STEquipmentScript key-command offset must stay 0x808");
static_assert(offsetof(STEquipmentScript, value_80c) == 0x80Cu,
              "STEquipmentScript module-result offset must stay 0x80C");
static_assert(offsetof(STEquipmentScript, effects_850) == 0x850u,
              "STEquipmentScript effect offset must stay 0x850");

int importCommand(STKeyCommand* command);
int isEndModuleTag(std::string* tag, int module_index);

// IDA_EA: 0x8990F66
// IDA_NAME: _Z19getAvatarEmblemTypePKc
// DEMANGLED: getAvatarEmblemType(char const*)
int getAvatarEmblemType(const char* text);

// IDA_EA: 0x8990F1F
// IDA_NAME: _Z16GetEquipmentTypePKc
// DEMANGLED: GetEquipmentType(char const*)
int GetEquipmentType(const char* text);

// CLIENT_EA: 0x14DFB60
// CLIENT_NAME: GetGrowAvatarTypeByName
ENUM_GROW_AVATAR_TYPE GetGrowAvatarTypeByName(const char* text);

// CLIENT_EA: 0x154DFF0
// CLIENT_NAME: GetEquipmentGradeTextIdByName
int GetEquipmentGradeTextIdByName(const char* text);

// CLIENT_EA: 0x154CBE0
// CLIENT_NAME: ReadItemCategoryList
int ReadItemCategoryList(std::set<int>* categories);

// IDA_EA: 0x89A75EA
// IDA_NAME: _Z28importEquipmentParameterInfoP22EquipmentParameterInfoRSsPKcRiS4_
// DEMANGLED: importEquipmentParameterInfo(EquipmentParameterInfo *,std::string &,char const*,int &,int &)
int importEquipmentParameterInfo(EquipmentParameterInfo* info,
                                 std::string& tag,
                                 const char* filename,
                                 int& first,
                                 int& second);

// DNF12 stackable enchant-table records use the same formal parameter parser
// while retaining the condition/action sequences proven in the target client.
int importEquipmentParameterInfoWithScriptData(
    EquipmentParameterInfo* info,
    EquipmentParameterScriptData* script_data,
    std::string& tag,
    const char* filename,
    int& first,
    int& second);

// IDA_EA: 0x8991229
// IDA_NAME: _Z21GetApplyStatusInRangePSt6vectorIfSaIfEE
int GetApplyStatusInRange(std::vector<float>* values);

// IDA_EA: 0x8991384
// IDA_NAME: _Z18GetStatByConditionPSt6vectorIfSaIfEE
int GetStatByCondition(std::vector<float>* values);

// IDA_EA: 0x89915D4
// IDA_NAME: _Z7GetStatPSt6vectorIfSaIfEE
int GetStat(std::vector<float>* values);

// IDA_EA: 0x8991086
// IDA_NAME: _Z15GetSkillLevelUpPSt6vectorIfSaIfEE
bool GetSkillLevelUp(std::vector<float>* values);

// IDA_EA: 0x899CD6C
// IDA_NAME: _Z6scanIfP22EquipmentParameterInfoi
void scanIf(EquipmentParameterInfo* info, int unused);

// IDA_EA: 0x899CE3B
// IDA_NAME: _Z12readCondtionP22EquipmentParameterInfoRSsRSt6vectorIiSaIiEE
void readCondtion(EquipmentParameterInfo* info,
                  std::string& tag,
                  std::vector<int>& values);

// IDA_EA: 0x89A123C
// IDA_NAME: _Z8scanThenSsP22EquipmentParameterInfoi
int scanThen(std::string filename, EquipmentParameterInfo* info, int unused);

// IDA_EA: 0x89A13E5
// IDA_NAME: _Z10readActionRKSsP22EquipmentParameterInfoRSsRSt6vectorIfSaIfEEi
int readAction(const std::string& filename,
               EquipmentParameterInfo* info,
               std::string& tag,
               std::vector<float>& values,
               int unused);

int scanIfWithScriptData(EquipmentParameterInfo* info,
                         EquipmentParameterScriptData* script_data,
                         int unused);
int scanThenWithScriptData(std::string filename,
                           EquipmentParameterInfo* info,
                           EquipmentParameterScriptData* script_data,
                           int unused);

// IDA_EA: 0x89BF67F
// IDA_NAME: _Z21scanRandomOptionValueP22EquipmentParameterInfoRSs
int scanRandomOptionValue(EquipmentParameterInfo* info, std::string& tag);

// IDA_EA: 0x89BD079
// IDA_NAME: _Z18importArtifactInfoRN17STEquipmentScript13artifact_infoESs
// DEMANGLED: importArtifactInfo(STEquipmentScript::artifact_info &,std::string)
int importArtifactInfo(STEquipmentScript::artifact_info& info,
                       std::string tag);

// IDA_EA: 0x8991AEB
// IDA_NAME: _Z21ImportEquipmentScriptP17STEquipmentScriptPKcbii
// DEMANGLED: ImportEquipmentScript(STEquipmentScript *,char const*,bool,int,int)
int ImportEquipmentScript(STEquipmentScript* script,
                          const char* filename,
                          bool unknown,
                          int module_type,
                          int set_id);

int EquipmentScriptSpecialMonsterDrop(STEquipmentScript* script,
                                      std::string tag,
                                      const char* filename);

// IDA_EA: 0x8A97637
// IDA_NAME: _Z19processModuleTagSetRiS_PSsib
// DEMANGLED: processModuleTagSet(int &,int &,std::string *,int,bool)
// Returns 1 for an admitted module start, 0 for a closing/skipped module, and
// -1 when the module request or skipped-section grammar is invalid.
int processModuleTagSet(int& tag_index,
                        int& parsed_module_type,
                        std::string* tag,
                        int module_type,
                        bool parse_equipment);

#endif  // OLDSRV_DATAMANAGER_EQUIPMENT_SCRIPT_H_
