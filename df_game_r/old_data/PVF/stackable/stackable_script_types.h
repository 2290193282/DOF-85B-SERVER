#ifndef OLDSRV_OLD_DATA_PVF_STACKABLE_STACKABLE_SCRIPT_TYPES_H_
#define OLDSRV_OLD_DATA_PVF_STACKABLE_STACKABLE_SCRIPT_TYPES_H_

#include <stddef.h>
#include <stdint.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "old_game/economy/equipment/enchant_system_data.h"
#include "common/manager/striker_public_abi.h"

// IDA unit: 99_misc_global/CountinuousItemOption.
struct CountinuousItemOption {
    CountinuousItemOption();
    CountinuousItemOption* clear();

    uint8_t option_type;
    uint8_t option_value;
    uint8_t enabled;
};

// IDA unit: 99_misc_global/STStatChange.
struct STStatChange {
    STStatChange();
    ~STStatChange();
    STStatChange* clear();

    int32_t stat_type;
    int32_t value;
    uint8_t enabled;
    uint8_t reserved_09[3];
    int32_t duration;
};

// IDA unit: 99_misc_global/STStatChangeVector.
struct STStatChangeVector {
    STStatChangeVector();
    ~STStatChangeVector();
    STStatChangeVector& operator=(const STStatChangeVector& other);
    STStatChangeVector* clear();

    std::vector<STStatChange> values;
    int32_t value_0c;
    int32_t value_10;
    uint8_t enabled;
    uint8_t reserved_15[3];
};

// IDA unit: 99_misc_global/STStatusGenerate.
struct STStatusGenerate {
    STStatusGenerate();
    ~STStatusGenerate();
    STStatusGenerate& operator=(const STStatusGenerate& other);
    STStatusGenerate* clear();

    std::vector<float> values;
    int32_t value_0c;
    int32_t value_10;
    uint8_t enabled;
    uint8_t reserved_15[3];
};

// IDA unit: 99_misc_global/CRabbitBox.
class CRabbitBox {
public:
    CRabbitBox();
    CRabbitBox(const CRabbitBox& other);
    virtual ~CRabbitBox();

    CRabbitBox& operator=(const CRabbitBox& other);
    int getItemIndex() const;
    int getItemCount() const;
    CRabbitBox* setItemIndex(int item_index);
    CRabbitBox* SetItemCount(int item_count);
    CRabbitBox* SetDropRate(int drop_rate);

private:
    int32_t option_type_;
    int32_t item_index_;
    int32_t item_count_;
    int32_t drop_rate_;
};

// IDA unit: 99_misc_global/stLimitCubeResult.
struct stLimitCubeResult {
    stLimitCubeResult();
    ~stLimitCubeResult();

    int32_t item_index;
    int32_t item_count;
    int32_t probability;
};

// IDA unit: 99_misc_global/stLimitCubeInfo.
struct stLimitCubeInfo {
    stLimitCubeInfo();
    ~stLimitCubeInfo();
    stLimitCubeInfo& operator=(const stLimitCubeInfo& other);

    std::vector<std::pair<int, int> > condition_items;
    int32_t value_0c;
    int32_t value_10;
    std::vector<stLimitCubeResult> results;
};

// IDA unit: 99_misc_global/BoosterSelectInfo.
struct BoosterSelectInfo {
    BoosterSelectInfo();
    ~BoosterSelectInfo();
    BoosterSelectInfo& operator=(const BoosterSelectInfo& other);

    int32_t value_00;
    int32_t value_04;
    int32_t value_08;
    std::vector<std::string> filenames;
    uint8_t enabled;
    uint8_t reserved_19[3];
};

// IDA unit: 06_userinfo_stat_inventory/AvatarOptionChangeType.
struct AvatarOptionChangeType {
    AvatarOptionChangeType();
    AvatarOptionChangeType* clear();

    int8_t option_0;
    int8_t option_1;
    int8_t option_2;
};

// IDA unit: 05_world_enter_village/STEnchantSystemMapKey.
struct STEnchantSystemMapKey : STEnchantSystemData {
    STEnchantSystemMapKey();
    ~STEnchantSystemMapKey();
    bool operator<(const STEnchantSystemMapKey& other) const;

    uint8_t job;
    uint8_t reserved_0d[3];
};

// IDA unit: 05_world_enter_village/STEnchantSystemMapData.
struct STEnchantSystemMapData {
    STEnchantSystemMapData();
    STEnchantSystemMapData(const STEnchantSystemMapData& other);
    ~STEnchantSystemMapData();

    std::vector<EquipmentSkillDataUp> skill_data;
    std::string skill_explain;
};

enum StackableBoosterCategory {
    STACKABLE_BOOSTER_AVATAR = 0,
    STACKABLE_BOOSTER_SPECIAL_AVATAR = 1,
    STACKABLE_BOOSTER_CERA = 2,
    STACKABLE_BOOSTER_CREATURE = 3,
    STACKABLE_BOOSTER_EQUIPMENT = 4,
    STACKABLE_BOOSTER_STACKABLE = 5,
    STACKABLE_BOOSTER_ETC = 6,
    STACKABLE_BOOSTER_SPECIAL_CREATURE = 7,
    STACKABLE_BOOSTER_EMBLEM = 8,
    STACKABLE_BOOSTER_BROADCAST = 9,
    STACKABLE_BOOSTER_CHARACTER = 10,
    STACKABLE_BOOSTER_CATEGORY_COUNT = 11,
    STACKABLE_BOOSTER_INVALID = 11
};

// The client reuses the fourth dword of one booster reward row by category.
// Selection/avatar rows address its bytes individually; DNF12 `[broadcast]`
// addresses the same +0x0c storage as one signed policy value.
union StackableBoosterCategoryData {
    struct SelectionFlags {
        uint8_t recommended;
        uint8_t avatar_option_0d;
        uint8_t avatar_option_0e;
        uint8_t reserved_0f;
    } selection;
    int32_t broadcast_policy;
};

// IDA unit: 99_misc_global/stStackableBoosterItemInfo_t.
struct stStackableBoosterItemInfo_t {
    stStackableBoosterItemInfo_t();
    stStackableBoosterItemInfo_t(
        const stStackableBoosterItemInfo_t& other);
    ~stStackableBoosterItemInfo_t();
    stStackableBoosterItemInfo_t& operator=(
        const stStackableBoosterItemInfo_t& other);

    int32_t item_index;
    int32_t accumulated_rate;
    uint16_t item_count;
    uint8_t equipment_upgrade;
    uint8_t default_selected;
    StackableBoosterCategoryData category_data;
    // CLIENT_EA: ImportStackableScript_ParseBoosterSelectRandomProbabilityPairs
    // @ 0x0156B500. The first value is the resulting reinforcement level and
    // the second value is its selection weight.
    std::vector<std::pair<int, int> > reinforcement_level_weights;
    // CLIENT_EA:
    // ImportStackableScript_ParseBoosterSelectForceInsertAvatarOptionPairs
    // @ 0x0156B5AC and wrapper construction @ 0x0060AB60. Each pair is
    // {reward avatar item id, forced avatar ability number}; the sender uses
    // the forced value instead of the UI choice for the matching wrapper.
    std::vector<std::pair<int, int> > forced_avatar_options;
    // DNF12 server-safe extension.  Keep every official 0828 server member
    // at its existing offset and append the two target-client equipment-row
    // bytes only at the tail.
    uint8_t equipment_separate;
    uint8_t equipment_grade;
    uint8_t reserved_2a[2];
};

// IDA unit: 99_misc_global/stStackableBoosterElement_t.
struct stStackableBoosterElement_t {
    stStackableBoosterElement_t();
    stStackableBoosterElement_t(const stStackableBoosterElement_t& other);
    ~stStackableBoosterElement_t();
    stStackableBoosterElement_t& operator=(
        const stStackableBoosterElement_t& other);

    int32_t category;
    int32_t item_count;
    int32_t total_rate;
    std::vector<stStackableBoosterItemInfo_t> items;
    // DNF12 `[charactor]` (official spelling) selects one playable job and a
    // closed character-level interval before its ordinary probability rows.
    int32_t character_job;
    uint16_t minimum_character_level;
    uint16_t maximum_character_level;
};

// IDA unit: 99_misc_global/stStackableBooster_t.
struct stStackableBooster_t {
    stStackableBooster_t();
    ~stStackableBooster_t();
    stStackableBooster_t& operator=(const stStackableBooster_t& other);
    int tag2Type(const char* tag);
    int tag2EndType(const char* tag);
    stStackableBooster_t* clear();

    std::vector<stStackableBoosterElement_t> elements;
    std::map<std::pair<char, char>, std::vector<stStackableBoosterItemInfo_t> >
        category_items;
};

static_assert(sizeof(CountinuousItemOption) == 0x03u,
              "CountinuousItemOption IDA ABI size must stay 0x03");
static_assert(sizeof(STStatChange) == 0x10u,
              "STStatChange IDA ABI size must stay 0x10");
static_assert(sizeof(STStatChangeVector) == 0x18u,
              "STStatChangeVector IDA ABI size must stay 0x18");
static_assert(sizeof(STStatusGenerate) == 0x18u,
              "STStatusGenerate IDA ABI size must stay 0x18");
static_assert(sizeof(CRabbitBox) == 0x14u,
              "CRabbitBox IDA ABI size must stay 0x14");
static_assert(sizeof(stLimitCubeResult) == 0x0cu,
              "stLimitCubeResult IDA ABI size must stay 0x0c");
static_assert(sizeof(stLimitCubeInfo) == 0x20u,
              "stLimitCubeInfo IDA ABI size must stay 0x20");
static_assert(sizeof(BoosterSelectInfo) == 0x1cu,
              "BoosterSelectInfo IDA ABI size must stay 0x1c");
static_assert(sizeof(AvatarOptionChangeType) == 0x03u,
              "AvatarOptionChangeType IDA ABI size must stay 0x03");
static_assert(sizeof(STEnchantSystemMapKey) == 0x10u,
              "STEnchantSystemMapKey IDA ABI size must stay 0x10");
static_assert(sizeof(STEnchantSystemMapData) == 0x10u,
              "STEnchantSystemMapData IDA ABI size must stay 0x10");
static_assert(sizeof(StackableBoosterCategoryData) == 0x04u,
              "StackableBoosterCategoryData client row slot must stay 0x04");
static_assert(
    offsetof(stStackableBoosterItemInfo_t, reinforcement_level_weights) ==
        0x10u &&
        offsetof(stStackableBoosterItemInfo_t, forced_avatar_options) ==
            0x1cu &&
        offsetof(stStackableBoosterItemInfo_t, category_data) == 0x0cu &&
        offsetof(stStackableBoosterItemInfo_t, equipment_separate) == 0x28u &&
        offsetof(stStackableBoosterItemInfo_t, equipment_grade) == 0x29u &&
        sizeof(stStackableBoosterItemInfo_t) == 0x2Cu,
    "stStackableBoosterItemInfo_t DNF12 row ABI must stay 0x2C");
static_assert(offsetof(stStackableBoosterElement_t, character_job) == 0x18u &&
                  offsetof(stStackableBoosterElement_t,
                           minimum_character_level) == 0x1Cu &&
                  sizeof(stStackableBoosterElement_t) == 0x20u,
              "stStackableBoosterElement_t DNF12 ABI size must stay 0x20");
static_assert(sizeof(stStackableBooster_t) == 0x24u,
              "stStackableBooster_t IDA ABI size must stay 0x24");

#endif  // OLDSRV_OLD_DATA_PVF_STACKABLE_STACKABLE_SCRIPT_TYPES_H_
